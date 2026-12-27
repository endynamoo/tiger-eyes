# SPDX-License-Identifier: GPL-2.0-or-later
"""Where you have walked. Whatever a map says of a doorway or a staircase, where somebody went is a way.

The brains ask it when the walking map has no way to a place, or only a long detour (brain.py GameNav.path). It is kept for each world, in
walked-<world>.json beside the maps: yours, never in the repository.

Reads and writes no game: it is told where you are."""
import heapq
import json
import math
import os

APART = 0.8              # m between two points of a walk
TORN = 6.0               # m from one look to the next: no step but a respawn, or somebody carried
NEAR, FLOOR = 3.0, 1.6   # m beside a walk, and above or below it, from where it is joined
FALL = -5.5              # m/s: nobody runs down stairs that fast; and STEADY: on the ground again, or not off it yet
STEADY = -2.0
HOP = 2.5                # m down at once: a hop all can follow, but not back up. More than that is no way: whether one gets down alive is not known
KEPT = 4000              # points in all; the oldest go first
LONG = 400               # points in one walk; then the next begins where it ends
ROOM = 1.6               # m: who comes by the same place again has walked in a circle, which leads nowhere new


class Footsteps:
    def __init__(self, path=None):
        self.path, self.walks, self.fresh, self.new, self.net = path, [], None, 0, None
        self.air, self.edge, self.seen = False, 0, None
        try:
            with open(path, encoding='utf-8') as f:
                self.walks = [[tuple(map(float, p)) for p in w] for w in json.load(f)['walks'] if len(w) > 1]
        except (OSError, TypeError, ValueError, KeyError):
            pass

    def add(self, at, now):
        """You are here now (None: nowhere). A fall is no walk: the walk ends at the edge, and another begins where you land."""
        if at is None:
            self.fresh = self.seen = None
            self.air = False
            return
        at = tuple(round(float(v), 2) for v in at[:3])
        was = self.seen
        if was and now - was[0] < 0.05:
            return
        self.seen = (now, at)
        speed = (at[2] - was[1][2]) / (now - was[0]) if was else 0.0
        if self.fresh is None or was is None or now - was[0] > 1.0 or math.dist(was[1], at) > max(TORN, 40.0 * (now - was[0])):
            self._begin(at)                          # a respawn, or somebody carried
            return
        if self.air:
            if speed < STEADY:
                return
            self.air = False                         # you stand again
            if self.fresh[-1][2] - at[2] > HOP:
                self._begin(at)
                return
        elif speed < FALL:
            del self.fresh[self.edge + 1:]           # (what was noted since you left the ground)
            self.air = True
            return
        if math.dist(self.fresh[-1], at) >= APART:
            self.fresh.append(at)
            self.new += 1
        if speed > STEADY:
            self.edge = len(self.fresh) - 1
        if len(self.fresh) >= LONG:
            self._begin(at)

    def _begin(self, at):
        self.air, self.fresh, self.edge = False, [at], 0
        self.walks.append(self.fresh)
        while sum(map(len, self.walks)) > KEPT and len(self.walks) > 1:
            self.walks.pop(0)

    def way(self, a, b):
        """From a to b over where you walked: [(x, y, z)], or None. The walks are one net: where one comes by another (or itself) one may change over, so
        a circle walked a hundred times is one circle."""
        spots, near = self._net()
        start, goal = self._beside(near, a), self._beside(near, b)
        if not start or not goal:
            return None
        far, came, todo, done = {}, {}, [], set()
        for k in start:
            far[k] = math.dist(spots[k][0], a[:3])
            heapq.heappush(todo, (far[k], k))
        while todo:
            d, k = heapq.heappop(todo)
            if k in done:
                continue
            done.add(k)
            if k in goal:
                out = [tuple(b[:3])]
                while k is not None:
                    out.append(spots[k][0])
                    k = came.get(k)
                return [tuple(a[:3]), *out[::-1]]
            for n in spots[k][1]:
                step = d + math.dist(spots[k][0], spots[n][0])
                if step < far.get(n, 1e9):
                    far[n], came[n] = step, k
                    heapq.heappush(todo, (step, n))
        return None

    def _net(self):
        """({place: [point, places one gets to from there]}, {cell: places}): the walks with what lies close together made one. Kept until you have
        walked on."""
        stamp = (len(self.walks), sum(map(len, self.walks)), id(self.fresh))
        if self.net and self.net[0] == stamp:
            return self.net[1:]
        spots, near = {}, {}

        def place(p):
            c = (int(p[0] // ROOM), int(p[1] // ROOM))
            for dx in (0, -1, 1):
                for dy in (0, -1, 1):
                    for k in near.get((c[0] + dx, c[1] + dy), ()):
                        q = spots[k][0]
                        if math.dist(p[:2], q[:2]) < ROOM / 2 and abs(p[2] - q[2]) < 0.8:
                            return k
            k = len(spots)
            spots[k] = [p, set()]
            near.setdefault(c, []).append(k)
            return k
        for walk in self.walks:
            before = None
            for p in walk:
                k = place(p)
                if before is not None and k != before:
                    spots[before][1].add(k)
                    if spots[before][0][2] - spots[k][0][2] < 1.3:          # (a hop down is not taken the other way round)
                        spots[k][1].add(before)
                before = k
        self.net = (stamp, spots, near)
        return spots, near

    def _beside(self, near, at):
        """The places one can step on to from there."""
        spots, n = self.net[1], int(NEAR // ROOM) + 1
        cx, cy = int(at[0] // ROOM), int(at[1] // ROOM)
        return {k for dx in range(-n, n + 1) for dy in range(-n, n + 1) for k in near.get((cx + dx, cy + dy), ())
                if math.dist(spots[k][0][:2], at[:2]) < NEAR and abs(spots[k][0][2] - at[2]) < FLOOR}

    def toward(self, a, b):
        """Along your steps to where you are now, when that is nearer to b, where you have not been."""
        last = self.fresh and self.fresh[-1]
        if not last or math.dist(last, b) > math.dist(a, b) - 5.0 or math.dist(last, a) < NEAR:
            return None
        return self.way(a, last)

    def beside(self, a, reach=15.0, most=4):
        """The nearest places of your walks on the same floor, some way apart from each other."""
        out = []
        for d, p in sorted((math.dist(p[:2], a[:2]), p) for w in self.walks for p in w if abs(p[2] - a[2]) < FLOOR and math.dist(p[:2], a[:2]) < reach):
            if all(math.dist(p, q) > NEAR for q in out):
                out.append(p)
                if len(out) == most:
                    break
        return out

    def save(self):
        if not self.path or not self.new:
            return
        self.new = 0
        with open(self.path + '.new', 'w', encoding='utf-8') as f:
            json.dump({'walks': [w for w in self.walks if len(w) > 1]}, f, separators=(',', ':'))
        os.replace(self.path + '.new', self.path)


def length(points):
    return sum(math.dist(p[:2], q[:2]) for p, q in zip(points, points[1:]))
