# SPDX-License-Identifier: GPL-2.0-or-later
"""A walking map made from a level's own geometry, for the places the game has none for.

Most Crucible maps ship an empty nav mesh: the game's enemies never walked there. The level itself is in the packages, though, and
tools/ps4_setup/d1-sandbox-geometry.py writes it as a GLB. From that:

  1. probes straight down through the level, one each CELL metres: every surface they meet
  2. a floor is a surface that is not too steep, with room to stand above it and no wall beside it
  3. two floors next to each other are one way when the step between them is no higher than a Guardian walks up
  4. kept is what somebody can get to from the places given (spawn points) and back from: on foot, by a drop, by a jump. That leaves out the
     scenery under a cliff, and pits
  5. level floor is put together into rectangles; out comes what navmesh.py plans on, as navmesh-<world>.json

The level is what is drawn, not what stops you: an invisible wall is not in it, and a decoration one walks through is.
The sizes are a Guardian's as the bots have them (brain.py), not read from the game."""
import concurrent.futures
import heapq
import json
import math
import os
import struct

import numpy as np

CELL = 0.4               # m between probes
STEP = 0.6               # m walked up without a jump
ROOM = 1.9               # m over a floor to stand in
SLOPE = math.cos(math.radians(50))
JUMP_UP, JUMP_FAR = 2.3, 5        # m up, cells across. (Five bots' double jumps gained 2.2 to 3.0 m on average, brain-memory '_jumps', 27 Dec)
JUMP_HARD = 3.2          # m up where there is no other way out (a 3.0 m rim: they got up it, not every time)
DROP = 8.0               # m down
LEDGE = 0.5              # m2 a piece of floor has at least
FLAT = 0.20              # m the cells of one rectangle may be off its plane


# -- the level ------------------------------------------------------------------------------------------------------------
def _matrix(node):
    if 'matrix' in node:
        return np.array(node['matrix'], float).reshape(4, 4).T
    m = np.eye(4)
    m[:3, :3] = _rotation(np.array([node.get('rotation', (0, 0, 0, 1))], float))[0] * np.array(node.get('scale', (1, 1, 1)), float)
    m[:3, 3] = node.get('translation', (0, 0, 0))
    return m


def _rotation(q):
    """(n, 4) xyzw -> (n, 3, 3)"""
    q = q / np.linalg.norm(q, axis=1, keepdims=True)
    x, y, z, w = q.T
    return np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
                     2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                     2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], 1).reshape(-1, 3, 3)


def _near(lo, hi, boxes):
    """Which of these extents touch one of the boxes (x0, y0, x1, y1)."""
    got = np.zeros(len(lo), bool)
    for x0, y0, x1, y1 in boxes:
        got |= (hi[:, 0] >= x0) & (lo[:, 0] <= x1) & (hi[:, 1] >= y0) & (lo[:, 1] <= y1)
    return got


def triangles(path, boxes=None):
    """The level of a GLB of d1-world-geometry's: (n, 3, 3) metres, z up (its root turns that to glTF's y up, which is left out).
    boxes: only what touches one of these (x0, y0, x1, y1); a whole destination is some 70 million triangles."""
    b = np.memmap(path, np.uint8, 'r')                  # (not read: several processes look into the same one)
    n = struct.unpack_from('<I', b, 12)[0]
    j, data = json.loads(b[20:20 + n].tobytes()), b[20 + n + 8:]
    kinds = {5120: 'i1', 5121: 'u1', 5122: '<i2', 5123: '<u2', 5125: '<u4', 5126: '<f4'}
    wide = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}

    def read(i):
        a = j['accessors'][i]
        v = j['bufferViews'][a['bufferView']]
        t, w = np.dtype(kinds[a['componentType']]), wide[a['type']]
        at, step = v.get('byteOffset', 0) + a.get('byteOffset', 0), v.get('byteStride', 0) or t.itemsize * w
        raw = np.frombuffer(data, np.uint8, count=step * (a['count'] - 1) + t.itemsize * w, offset=at)
        rows = np.lib.stride_tricks.as_strided(raw, (a['count'], t.itemsize * w), (step, 1))
        out = np.ascontiguousarray(rows).view(t).reshape(a['count'], w)
        return np.maximum(out / float(np.iinfo(t).max), -1.0) if a.get('normalized') else out

    out, todo = [], [(i, None) for i in reversed(j['scenes'][j.get('scene', 0)]['nodes'])]
    while todo:                                         # (no function that calls itself: it would keep all of this alive after the return)
        i, above = todo.pop()
        node = j['nodes'][i]
        m = above @ _matrix(node) if above is not None else np.eye(4)
        if 'mesh' in node:
            inst = node.get('extensions', {}).get('EXT_mesh_gpu_instancing', {}).get('attributes')
            if inst:
                count = j['accessors'][next(iter(inst.values()))]['count']
                r = _rotation(read(inst['ROTATION']).astype(float)) if 'ROTATION' in inst else np.repeat(np.eye(3)[None], count, 0)
                s = read(inst['SCALE']).astype(float) if 'SCALE' in inst else np.ones((count, 3))
                t = read(inst['TRANSLATION']).astype(float) if 'TRANSLATION' in inst else np.zeros((count, 3))
            else:
                r, s, t = np.eye(3)[None], np.ones((1, 3)), np.zeros((1, 3))
            for prim in j['meshes'][node['mesh']]['primitives']:
                if prim.get('mode', 4) != 4:
                    continue
                v = read(prim['attributes']['POSITION']).astype(float)
                f = read(prim['indices']).reshape(-1, 3).astype(int) if 'indices' in prim else np.arange(len(v)).reshape(-1, 3)
                unseen = 'material' in prim and j['materials'][prim['material']].get('name') == 'untextured'
                rr, ss, tt = r, s, t
                if boxes is not None:
                    at = tt @ m[:3, :3].T + m[:3, 3]
                    size = np.abs(ss).max(1) * np.linalg.norm(v, axis=1).max() * np.linalg.norm(m[:3, :3], 2)
                    mine = _near(at - size[:, None], at + size[:, None], boxes)
                    rr, ss, tt = rr[mine], ss[mine], tt[mine]
                    if not len(tt):
                        continue
                p = np.einsum('nij,nvj->nvi', rr, v[None] * ss[:, None]) + tt[:, None]
                p = (p @ m[:3, :3].T + m[:3, 3])[:, f].reshape(-1, 3, 3).astype(np.float32)
                if unseen:                                  # no wall: it cuts through rooms and doorways
                    n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
                    p = p[np.abs(n[:, 2]) >= SLOPE * np.linalg.norm(n, axis=1)]
                out.append(p if boxes is None else p[_near(p.min(1), p.max(1), boxes)])
        todo += [(k, m) for k in reversed(node.get('children', ()))]
    return np.concatenate(out) if out else np.zeros((0, 3, 3), np.float32)


# -- floors ---------------------------------------------------------------------------------------------------------------
def _spread(counts):
    """For items with these counts: which item each of all the pieces belongs to, and its number in it."""
    item = np.repeat(np.arange(len(counts)), counts)
    return item, np.arange(len(item)) - np.repeat(np.cumsum(counts) - counts, counts)


AT_ONCE = 1_000_000      # points worked on together, some 200 bytes each while it lasts


def _portions(counts):
    """The items one after the other, in portions of about AT_ONCE pieces: by their pieces, not by their number (a few large triangles have most of them)."""
    total = np.cumsum(counts)
    ends = np.searchsorted(total, np.arange(AT_ONCE, int(total[-1]) if len(total) else 0, AT_ONCE)) + 1
    return np.split(np.arange(len(counts)), np.unique(ends))


def _probe(tri, x0, y0, nx, ny):
    """Every meeting of a probe with a triangle: (column, height, how level the surface is)."""
    e1, e2 = tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]
    nrm = np.cross(e1, e2)
    size = np.linalg.norm(nrm, axis=1)
    keep = np.abs(nrm[:, 2]) > 1e-3 * np.maximum(size, 1e-9)
    tri, nrm, size = tri[keep], nrm[keep], size[keep]
    lo = np.ceil((tri[:, :, :2].min(1) - (x0, y0)) / CELL).astype(int).clip(0)
    hi = np.floor((tri[:, :, :2].max(1) - (x0, y0)) / CELL).astype(int)
    hi = np.minimum(hi, (nx - 1, ny - 1))
    w = np.maximum(hi - lo + 1, 0)
    many = w[:, 0] * w[:, 1]
    out = []
    order = np.flatnonzero(many)
    for part in _portions(many[order]):
        part = order[part]
        t, k = _spread(many[part])
        t = part[t]
        cx, cy = lo[t, 0] + k % w[t, 0], lo[t, 1] + k // w[t, 0]
        px, py = x0 + cx * CELL, y0 + cy * CELL
        a, b, c = tri[t, 0], tri[t, 1], tri[t, 2]
        d = nrm[t, 2]
        u = ((b[:, 0] - px) * (c[:, 1] - py) - (b[:, 1] - py) * (c[:, 0] - px)) / d
        v = ((c[:, 0] - px) * (a[:, 1] - py) - (c[:, 1] - py) * (a[:, 0] - px)) / d
        inside = (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6)
        z = u * a[:, 2] + v * b[:, 2] + (1 - u - v) * c[:, 2]
        out.append((np.stack([cx * ny + cy], 1)[inside, 0], z[inside], (np.abs(d) / size[t])[inside]))
    return tuple(np.concatenate(x) for x in zip(*out))


def _walls(tri, x0, y0, nx, ny, z0, nz, dz):
    """The boxes (column, dz high) a steep surface goes through, as sorted numbers: column * nz + height."""
    nrm = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    size = np.linalg.norm(nrm, axis=1)
    tri = tri[(np.abs(nrm[:, 2]) < SLOPE * size) & (size > 1e-6)]
    full = [np.zeros(0, np.int64)]
    # points on it no further apart than the boxes are wide, along its two edges
    n, m = (np.ceil(np.linalg.norm(tri[:, c] - tri[:, 0], axis=1) / (0.9 * min(CELL, dz))).astype(int).clip(1, 800) for c in (1, 2))
    for part in _portions((n + 1) * (m + 1)):
        t, k = _spread((n[part] + 1) * (m[part] + 1))
        t = part[t]
        u, v = (k % (n[t] + 1)) / n[t], (k // (n[t] + 1)) / m[t]
        ok = u + v <= 1 + 1e-9
        t, u, v = t[ok], u[ok, None], v[ok, None]
        p = tri[t, 0] * (1 - u - v) + tri[t, 1] * u + tri[t, 2] * v
        i = np.rint((p[:, 0] - x0) / CELL).astype(int)
        j = np.rint((p[:, 1] - y0) / CELL).astype(int)
        h = np.floor((p[:, 2] - z0) / dz).astype(int)
        ok = (i >= 0) & (i < nx) & (j >= 0) & (j < ny) & (h >= 0) & (h < nz)
        full.append(np.unique((i[ok] * ny + j[ok]) * nz + h[ok]))
    return np.unique(np.concatenate(full))


def floors(tri, box):
    """The places to stand inside box (x0, y0, x1, y1, z0, z1): (cell x, cell y, height), sorted by cell and height; the grid; clear(cell x,
    cell y, from, to): is there no wall in these cells between these heights; and how high the ceiling is over each place."""
    x0, y0, x1, y1, z0, z1 = box
    nx, ny = int((x1 - x0) / CELL) + 1, int((y1 - y0) / CELL) + 1
    lo, hi = tri.min(1), tri.max(1)
    tri = tri[(hi[:, 0] >= x0) & (lo[:, 0] <= x1) & (hi[:, 1] >= y0) & (lo[:, 1] <= y1) & (hi[:, 2] >= z0) & (lo[:, 2] <= z1 + ROOM)].astype(float)
    col, z, level = _probe(tri, x0, y0, nx, ny)
    if not len(z):
        return col, col, z, (x0, y0, nx, ny), None, z
    order = np.lexsort((z, col))
    col, z, level = col[order], z[order], level[order]
    # the same surface drawn twice, or a thin plate: its top counts
    last = np.r_[(col[1:] != col[:-1]) | (z[1:] - z[:-1] > 0.12), True]
    group = np.cumsum(np.r_[0, last[:-1]])
    flat = np.zeros(group[-1] + 1)
    np.maximum.at(flat, group, level)
    col, z, level = col[last], z[last], flat
    above = np.r_[np.where(col[1:] == col[:-1], z[1:] - z[:-1], np.inf), np.inf]
    stand = (level >= SLOPE) & (above >= ROOM) & (z >= z0) & (z <= z1)
    col, z, ceiling = col[stand], z[stand], (z + above)[stand]
    # a wall between knee and head, here or right beside
    dz = 0.25
    nz = int((z1 + ROOM - z0) / dz) + 2
    wall = _walls(tri, x0, y0, nx, ny, z0, nz, dz)
    i, j = col // ny, col % ny

    def clear(a, b, low, high):
        at = (a.clip(0, nx - 1) * ny + b.clip(0, ny - 1)) * nz
        h0, h1 = np.ceil((low - z0) / dz).astype(int), np.floor((high - z0) / dz).astype(int)
        return np.searchsorted(wall, at + h1.clip(0, nz - 1)) <= np.searchsorted(wall, at + h0.clip(0, nz - 1))
    free = np.ones(len(z), bool)
    for di, dj in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)):
        free &= clear(i + di, j + dj, z + STEP, z + ROOM - 0.2)
    return i[free], j[free], z[free], (x0, y0, nx, ny), clear, ceiling[free]


def ways(i, j, z, ny, up=STEP):
    """(from, to) of floors next to each other with a step of at most `up` between them, each pair once."""
    key = i * ny + j
    pairs = []
    for di, dj in ((1, 0), (0, 1)):
        want = (i + di) * ny + j + dj
        a, b = np.searchsorted(key, want, 'left'), np.searchsorted(key, want, 'right')
        if dj:
            b = np.where(j + 1 < ny, b, a)
        k, n = _spread(b - a)
        to = a[k] + n
        near = np.abs(z[to] - z[k]) <= up
        k, to = k[near], to[near]
        # at most one each way: the nearest in height
        best = np.lexsort((np.abs(z[to] - z[k]), k))
        first = np.r_[True, k[best][1:] != k[best][:-1]] if len(k) else np.zeros(0, bool)
        pairs.append(np.stack([k[best][first], to[best][first]], 1))
    return np.concatenate(pairs) if pairs else np.zeros((0, 2), int)


def pieces(n, pairs):
    """For each floor the number of the connected piece it is in."""
    up = np.arange(n)
    while True:
        a, b = up[pairs[:, 0]], up[pairs[:, 1]]
        lo = np.minimum(a, b)
        new = up.copy()
        np.minimum.at(new, a, lo)
        np.minimum.at(new, b, lo)
        new = new[new]
        if (new == up).all():
            return up
        up = new


def leaps(i, j, z, ny, pairs, piece, clear, ceiling):
    """[(from, to)] over an edge: down at most DROP, up at most JUMP_HARD, JUMP_FAR cells across, no wall in the way of somebody who jumps as high as
    JUMP_UP, and no ceiling over the lower place; the best one per pair of pieces and 4 m."""
    key = i * ny + j
    has = np.zeros((len(z), 4), bool)
    dirs = ((1, 0), (0, 1), (-1, 0), (0, -1))
    side = np.where(i[pairs[:, 0]] != i[pairs[:, 1]], 0, 1)
    has[pairs[:, 0], side] = True
    has[pairs[:, 1], side + 2] = True
    found = {}
    for d, (di, dj) in enumerate(dirs):
        edge = np.flatnonzero(~has[:, d])
        for far in range(1, JUMP_FAR + 1):
            jj = j[edge] + dj * far
            want = (i[edge] + di * far) * ny + jj
            a, b = np.searchsorted(key, want, 'left'), np.searchsorted(key, want, 'right')
            b = np.where((jj >= 0) & (jj < ny), b, a)
            k, n = _spread(b - a)
            src, dst = edge[k], a[k] + n
            rise = z[dst] - z[src]
            top = np.maximum(z[src], z[dst])
            ok = (piece[src] != piece[dst]) & (rise <= DROP) & (rise >= -DROP) & (np.minimum(ceiling[src], ceiling[dst]) >= top + ROOM - 0.2)
            src, dst, rise = src[ok], dst[ok], rise[ok]
            top = np.maximum(z[src], z[dst])
            over = np.zeros(len(src), bool)
            for lift in (0.0, 0.75, 1.5, JUMP_UP):         # (over a railing too)
                way = np.ones(len(src), bool)
                for n in range(1, far):
                    way &= clear(i[src] + di * n, j[src] + dj * n, top + lift + 0.2, top + lift + ROOM - 0.2)
                over |= way
            # and back again: the floor below may run on under the edge, and then has no edge of its own there
            for s, t, r in [*zip(src[over], dst[over], rise[over]), *zip(dst[over], src[over], -rise[over])]:
                if not -DROP <= r <= JUMP_HARD:
                    continue
                name = (int(piece[s]), int(piece[t]), int(i[s] * CELL // 4), int(j[s] * CELL // 4))
                price = far * CELL + abs(r)
                if name not in found or price < found[name][0]:
                    found[name] = (price, int(s), int(t))
    return [(s, t) for _, s, t in found.values()]


def rectangles(i, j, z, pairs):
    """Level floor put together: [(i0, j0, i1, j1, plane)], and for each floor the rectangle it is in. plane: (z at i0 j0, dz per i, dz per j)."""
    n = len(z)
    right, ahead = np.full(n, -1), np.full(n, -1)
    across = i[pairs[:, 0]] != i[pairs[:, 1]]
    right[pairs[across, 0]] = pairs[across, 1]
    ahead[pairs[~across, 0]] = pairs[~across, 1]
    of, out = np.full(n, -1), []
    right, ahead, zz = right.tolist(), ahead.tolist(), z.tolist()
    used = [False] * n
    for s in np.lexsort((j, i)).tolist():
        if used[s]:
            continue
        gi = zz[right[s]] - zz[s] if right[s] >= 0 and not used[right[s]] else 0.0
        gj = zz[ahead[s]] - zz[s] if ahead[s] >= 0 and not used[ahead[s]] else 0.0
        row = [s]
        while len(row) < 24:
            c = ahead[row[-1]]
            if c < 0 or used[c] or abs(zz[s] + gj * len(row) - zz[c]) > FLAT:
                break
            row.append(c)
        rows = [row]
        while len(rows) < 24:
            nxt = [right[c] for c in rows[-1]]
            if any(c < 0 or used[c] for c in nxt) or any(ahead[a] != b for a, b in zip(nxt, nxt[1:])):
                break
            if any(abs(zz[s] + gi * len(rows) + gj * k - zz[c]) > FLAT for k, c in enumerate(nxt)):
                break
            rows.append(nxt)
        for r in rows:
            for c in r:
                used[c] = True
                of[c] = len(out)
        out.append((int(i[s]), int(j[s]), int(i[s]) + len(rows) - 1, int(j[s]) + len(row) - 1, (zz[s], gi if len(rows) > 1 else 0.0, gj if len(row) > 1 else 0.0)))
    return out, of


def seams(i, j, z, pairs, of, place):
    """Where rectangles touch: [(rectangle, rectangle, end, end)], a stretch of cells that are one way each; the planner needn't look for them."""
    a, b = pairs[:, 0], pairs[:, 1]
    other = of[a] != of[b]
    a, b = a[other], b[other]
    flat = i[a] != i[b]                                   # the border runs along y (cells side by side in x), else along x
    along = np.where(flat, j[a], i[a])
    order = np.lexsort((along, flat, of[b], of[a]))
    a, b, flat, along = a[order], b[order], flat[order], along[order]
    new = np.r_[True, (of[a][1:] != of[a][:-1]) | (of[b][1:] != of[b][:-1]) | (flat[1:] != flat[:-1]) | (along[1:] != along[:-1] + 1)]
    first = np.flatnonzero(new)
    last = np.r_[first[1:], len(a)] - 1
    out = []
    for p, q in zip(first.tolist(), last.tolist()):
        ends = []
        for k, way in ((p, -0.4), (q, 0.4)):              # (not quite to the corner: a Guardian has shoulders)
            x, y = i[a[k]] + (0.5 if flat[k] else way), j[a[k]] + (way if flat[k] else 0.5)
            ends.append(place(x, y, (z[a[k]] + z[b[k]]) / 2))
        out.append([int(of[a[p]]), int(of[b[p]]), *ends])
    return out


# -- a map in pieces ------------------------------------------------------------------------------------------------------
PATCH, OVER = 40.0, 4.0  # m a patch is wide, and reaches over its neighbours
GAP = 32.0               # m between two parts of a map at most, for a way to be looked for
PART = 60.0              # m2 a part has at least, to be worth a way
BATCH = 8                # patches worked on together: the level near them is in memory at once (The Devils' Lair: 48 million triangles near all 195)


def worthwhile(polys, islands):
    """The islands again, None for those too small to be worth a way."""
    area = {}
    for p, k in zip(polys, islands):
        area[k] = area.get(k, 0.0) + abs(sum(p[n][0] * p[(n + 1) % len(p)][1] - p[(n + 1) % len(p)][0] * p[n][1] for n in range(len(p)))) / 2
    return [k if area[k] >= PART else None for k in islands]


def gaps(polys, islands):
    """The patches (their cell numbers) between parts of a map that come near each other: its enemies never cross from one area to the next, so
    the game's map ends there. polys: [[(x, y, z)]], islands: the part each is in."""
    seen = {}
    cell = 8.0
    for p, k in zip(polys, worthwhile(polys, islands)):
        for x, y, h in p if k is not None else ():
            seen.setdefault((int(x // cell), int(y // cell)), {}).setdefault(k, (x, y, h))      # one point of each part in each cell will do
    reach = int(GAP // cell)
    ring = [(dx, dy) for dx in range(-reach, reach + 1) for dy in range(-reach, reach + 1) if (dx, dy) >= (0, 0) and math.hypot(dx, dy) <= reach]
    best = {}
    for (cx, cy), who in seen.items():
        for dx, dy in ring if who else ():
            for b, q in seen.get((cx + dx, cy + dy), {}).items():
                for a, p in who.items():
                    if a == b:
                        continue
                    far = math.dist(p[:2], q[:2]) + 1.5 * abs(p[2] - q[2])
                    name = (min(a, b), max(a, b), int(p[0] // PATCH), int(p[1] // PATCH))
                    if far <= GAP and far < best.get(name, (1e9,))[0]:
                        best[name] = (far, p, q)
    # two ways between the same two parts are enough: the shortest
    ways_ = {}
    for (a, b, *_), way in sorted(best.items(), key=lambda kv: kv[1][0]):
        if len(ways_.setdefault((a, b), [])) < 2:
            ways_[a, b].append(way)
    found = set()
    for _, p, q in (w for ws in ways_.values() for w in ws):
        for n in range(5):
            found.add((int((p[0] + (q[0] - p[0]) * n / 4) // PATCH), int((p[1] + (q[1] - p[1]) * n / 4) // PATCH)))
    return sorted(found)


def around(cell):
    return (cell[0] * PATCH - OVER, cell[1] * PATCH - OVER, (cell[0] + 1) * PATCH + OVER, (cell[1] + 1) * PATCH + OVER)


def patches(level, polys, islands, cells, workers=None):
    """One tile for each of these patches that joins parts of the map, from the level: the crossings. Several at a time, neighbours together."""
    islands = worthwhile(polys, islands)
    cent = np.array([[sum(v[k] for v in p) / len(p) for k in range(3)] for p in polys])
    jobs = []
    for c in cells:
        x0, y0, x1, y1 = around(c)
        inside = np.flatnonzero((cent[:, 0] > x0) & (cent[:, 0] < x1) & (cent[:, 1] > y0) & (cent[:, 1] < y1))
        if len(inside):
            beside = np.flatnonzero((cent[:, 0] > x0 - 15) & (cent[:, 0] < x1 + 15) & (cent[:, 1] > y0 - 15) & (cent[:, 1] < y1 + 15))
            jobs.append((c, cent[inside[:: max(1, len(inside) // 60)]], [polys[n] for n in beside], [islands[n] for n in beside]))
    # (The Devils' Lair beside the game: with 4 at once 2.7 GB and 161 s, with 8 it was 4.5 GB and 120 s)
    workers = workers or max(1, min(4, (os.cpu_count() or 2) // 2))
    shares = [jobs[k:k + BATCH] for k in range(0, len(jobs), BATCH)]
    if len(shares) < 2:
        return [t for share in shares for t in _patches(level, share)]
    with concurrent.futures.ProcessPoolExecutor(min(workers, len(shares))) as pool:
        return [t for part in pool.map(_patches, [level] * len(shares), shares) for t in part]


def _patches(level, jobs):
    tri = triangles(level, [around(c) for c, *_ in jobs])
    lo, hi = tri.min(1), tri.max(1)
    out = []
    for c, seeds, polys, islands in jobs:
        x0, y0, x1, y1 = around(c)
        made = make(tri[_near(lo, hi, [(x0, y0, x1, y1)])], seeds, box=(x0, y0, x1, y1, seeds[:, 2].min() - 12, seeds[:, 2].max() + 12))
        needed = made and crossings({**made['tiles'][0], 'tag': f'level {c[0]} {c[1]}', 'leaps': made['leaps']}, polys, islands)
        if needed:
            out.append(needed)
    return out


def crossings(tile, polys, islands):
    """What of a patch is needed: the floor along the shortest way from each part of the map to each other one it reaches, and what lies beside
    that. A tile like it, with the leaps on those ways, or None when it joins nothing. islands: as worthwhile() gives them."""
    layer = tile['layers'][0]
    verts, rects, links, joins = layer['verts'], layer['polys'], layer['links'], layer['seams']
    cent = [tuple(sum(verts[v][k] for v in r) / len(r) for k in range(3)) for r in rects]
    cells = {}
    for n, p in enumerate(polys):
        xs, ys = [v[0] for v in p], [v[1] for v in p]
        for cx in range(int(min(xs) // 4), int(max(xs) // 4) + 1):
            for cy in range(int(min(ys) // 4), int(max(ys) // 4) + 1):
                cells.setdefault((cx, cy), []).append(n)

    def on(at):
        for n in cells.get((int(at[0] // 4), int(at[1] // 4)), ()):
            p = polys[n]
            side = [(b[0] - a[0]) * (at[1] - a[1]) - (b[1] - a[1]) * (at[0] - a[0]) for a, b in zip(p, p[1:] + p[:1])]
            if (min(side) >= 0 or max(side) <= 0) and abs(sum(v[2] for v in p) / len(p) - at[2]) < 1.5:
                return islands[n]
        return None
    part = [on(c) for c in cent]
    where = {}
    for n, r in enumerate(rects):
        x0, y0, x1, y1 = verts[r[0]][0], verts[r[0]][1], verts[r[2]][0], verts[r[2]][1]
        for cx in range(int(x0 // 4), int(x1 // 4) + 1):
            for cy in range(int(y0 // 4), int(y1 // 4) + 1):
                where.setdefault((cx, cy), []).append((x0, y0, x1, y1, n))

    def under(at):
        got = [n for x0, y0, x1, y1, n in where.get((int(at[0] // 4), int(at[1] // 4)), ()) if x0 <= at[0] <= x1 and y0 <= at[1] <= y1]
        return min(got, key=lambda n: abs(cent[n][2] - at[2]), default=None)
    beside, ways_ = {}, {}
    for a, b, *_ in joins:
        beside.setdefault(a, set()).add(b)
        beside.setdefault(b, set()).add(a)
        for p, q in ((a, b), (b, a)):
            ways_.setdefault(p, []).append((q, math.dist(cent[p], cent[q]), None))
    for lk in links:
        ways_.setdefault(lk['src'], []).append((lk['dst'], 8.0, None))
    for n, (a, b) in enumerate(tile.get('leaps') or ()):
        p, q = under(a), under(b)
        if p is not None and q is not None:
            ways_.setdefault(p, []).append((q, 12.0, n))
    keep, used = set(), set()
    for first in {k for k in part if k is not None}:
        far = {n: 0.0 for n, k in enumerate(part) if k == first}
        came, todo, met = {}, [(0.0, n) for n in far], set()
        heapq.heapify(todo)
        while todo:
            d, n = heapq.heappop(todo)
            if d > far[n]:
                continue
            if part[n] not in (None, first):
                if part[n] not in met:                      # (the nearest place of that part; and not on through it: that is its own way)
                    met.add(part[n])
                    while True:
                        keep.add(n)
                        if n not in came:
                            break
                        n, leap = came[n]
                        used |= {leap} - {None}
                continue
            for q, cost, leap in ways_.get(n, ()):
                if d + cost < far.get(q, 1e9):
                    far[q], came[q] = d + cost, (n, leap)
                    heapq.heappush(todo, (d + cost, q))
    if not keep:
        return None
    keep |= {q for n in keep for q in beside.get(n, ())}
    order = sorted(keep)
    number = {n: k for k, n in enumerate(order)}
    out = {'origin': layer['origin'], 'max': layer['max'], 'verts': [verts[v] for n in order for v in rects[n]],
           'polys': [[4 * k + c for c in range(4)] for k in range(len(order))],
           'links': [{**lk, 'src': number[lk['src']], 'dst': number[lk['dst']]} for lk in links if lk['src'] in number and lk['dst'] in number],
           'seams': [[number[a], number[b], *ends] for a, b, *ends in joins if a in number and b in number]}
    return {'tag': tile['tag'], 'layers': [out], 'leaps': [tile['leaps'][n] for n in sorted(used)]}


def make(tri, seeds, reach=None, box=None):
    """navmesh-<world>.json's content from a level and places known to be floor in it [(x, y, z)]; or None when none of them stands on any."""
    s = np.array(seeds, float)
    margin = reach or (180.0 if np.ptp(s[:, :2], 0).max() < 40 else 45.0)       # (several places far apart: the map is hardly larger than they are)
    box = box or (s[:, 0].min() - margin, s[:, 1].min() - margin, s[:, 0].max() + margin, s[:, 1].max() + margin, s[:, 2].min() - 15, s[:, 2].max() + 18)
    i, j, z, (x0, y0, nx, ny), clear, ceiling = floors(tri, box)
    if not len(z):
        return None
    order = np.lexsort((z, i * ny + j))
    i, j, z, ceiling = i[order], j[order], z[order], ceiling[order]
    pairs = ways(i, j, z, ny)
    piece = pieces(len(z), pairs)
    # from the seeds: their pieces, then over edges to others
    start = set()
    for x, y, h in s:
        d = np.hypot(x0 + i * CELL - x, y0 + j * CELL - y) + 2 * np.abs(z - h)
        k = int(np.argmin(d))
        if d[k] < 3.0:
            start.add(int(piece[k]))
    if not start:
        return None
    size = np.bincount(piece, minlength=len(z))
    over = [(a, b) for a, b in leaps(i, j, z, ny, pairs, piece, clear, ceiling) if size[piece[b]] * CELL * CELL >= LEDGE]

    def both_ways(over):
        there, back = {}, {}
        for a, b in over:
            there.setdefault(int(piece[a]), []).append(int(piece[b]))
            back.setdefault(int(piece[b]), []).append(int(piece[a]))
        got = []
        for way in (there, back):
            todo, seen = list(start), set(start)
            while todo:
                for b in way.get(todo.pop(), ()):
                    if b not in seen:
                        seen.add(b)
                        todo.append(b)
            got.append(seen)
        return got[0] & got[1]
    hard = {(a, b) for a, b in over if z[b] - z[a] > JUMP_UP}
    easy = both_ways([w for w in over if w not in hard])
    over = [w for w in over if w not in hard or int(piece[w[0]]) not in easy]
    keep = both_ways(over)
    good = np.isin(piece, list(keep))
    number = np.cumsum(good) - 1
    over = [(int(number[a]), int(number[b])) for a, b in over if good[a] and good[b]]
    pairs = number[pairs[good[pairs[:, 0]] & good[pairs[:, 1]]]]
    i, j, z = i[good], j[good], z[good]
    rects, of = rectangles(i, j, z, pairs)
    verts, polys = [], []
    for a, b, c, d, (h, gi, gj) in rects:
        polys.append([len(verts) + k for k in range(4)])
        for p, q in ((a - 0.5, b - 0.5), (c + 0.5, b - 0.5), (c + 0.5, d + 0.5), (a - 0.5, d + 0.5)):
            verts.append((round(x0 + p * CELL, 3), round(y0 + q * CELL, 3), round(h + gi * (p - a) + gj * (q - b), 3)))
    at = lambda k: (round(x0 + int(i[k]) * CELL, 2), round(y0 + int(j[k]) * CELL, 2), round(float(z[k]), 2))
    down = [{'src': int(of[a]), 'dst': int(of[b]), 'a': [at(a), at(a)], 'b': [at(b), at(b)]} for a, b in over if z[b] <= z[a] + 0.5]
    up = [[at(a), at(b)] for a, b in over if z[b] > z[a] + 0.5]
    xs, ys, zs = zip(*verts)
    place = lambda x, y, h: (round(float(x0 + x * CELL), 2), round(float(y0 + y * CELL), 2), round(float(h), 2))
    layer = {'origin': [float(min(q)) for q in (xs, ys, zs)], 'max': [float(max(q)) for q in (xs, ys, zs)], 'verts': verts, 'polys': polys, 'links': down,
             'seams': seams(i, j, z, pairs, of, place)}
    return {'tiles': [{'tag': 'level', 'layers': [layer]}], 'leaps': up, 'complete': True, 'made': 'walkmap.py', 'area': round(float(len(z)) * CELL * CELL)}
