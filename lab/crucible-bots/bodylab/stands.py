# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: no eboot addresses are used here; the one function named below was read in build 56578 (notes/ps4-56578-tower-stay-vendors-2026-10-30.md).
"""Where the vendors, vaults and kiosks of a social place stand, from YOUR packages: stands-<world>.json, which strollers.py goes shopping with.

    stands.py WORLD [KEY]              write the stands of WORLD (as stands-KEY.json); exit code 0 when they could be read, also when there are none

Everything that opens a vendor's screen has a part in its template that says which vendor: a resource of kind 0x80802304 with a definition of class
0x808029A2, the vendor's hash at +0x280. That is where the client's own dialogue action reads it (0x5c5a00). Two things have one:

  - what is placed in the level or by an activity (vaults, kiosks): map root "map:<destination>:<static world>:root" -> areas -> lists -> placement
    sets (0x90 bytes a thing: template, turn at +0x20, place at +0x30), and the placement sets the activity's bundles name;
  - a member of a squad (Eris Morn, the Postmaster). The squad's definition has its members (+0x20) and its spawn points (+0x30), each with a place, a turn
    at +0x10 and the number of the member it is for at +0x28.

A turn of nothing looks along +x. In the Tower, whoever its recordings show in no place is left out, and who has several (the Speaker) is where they had them
(mission/tower-people.tsv, which the served Tower is made of too: a member's value begins with 1 when somebody is there). Elsewhere there are no recordings: who
has several places is left out.

READ AS, NOT PROVEN: +0x74 is how near you must be (2.7 m for most characters, 1.8 for the Vanguard, 1.9 to 2.7 for terminals) and +0xB8 the angle you may come from
(all round; 60 degrees for a vault). Offsets by inspection of 56578. GAME DATA: what it writes stays on your PC (.gitignore)."""
import json
import math
import os
import struct
import sys

import navmaps

HERE = os.path.dirname(os.path.abspath(__file__))
if navmaps.TOOLS not in sys.path:
    sys.path.insert(0, navmaps.TOOLS)
from bundlexport import rows_of, tsv  # noqa: E402
from squadmap import SQUAD, arr, fnv1, u32  # noqa: E402

FIXTURES = os.path.join(navmaps.REPO, 'ps4', 'fixtures', '56578')
SLICES = os.path.join(FIXTURES, 'worlds', 'slice-sets.tsv')
RECORDED = os.path.join(FIXTURES, 'mission', 'tower-people.tsv')
ROLES = os.path.join(FIXTURES, 'vendor', 'vendor-roles.tsv')
NAMES = os.path.join(navmaps.REPO, 'ps4', 'd1-server', 'crates', 'd1-responder', 'data', 'social', 'vendors.tsv')
KIND, OFFER, PLACEMENT = 0x80802304, 0x808029A2, 0x80800406
NONE = (0, 0xFFFFFFFF, 0x811C9DC5)
MEMBER = 2                                 # a row's type


def turn(q):
    """The way something looks, from its turn (x, y, z, w); None when it is no turn."""
    x, y, z, w = q
    if not abs(math.hypot(*q) - 1.0) < 0.02:
        return None
    return math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z))


def named(path):
    """{name: tag} of a package's own names."""
    with open(path, 'rb') as f:
        count, at = struct.unpack_from('<II', f.read(0x110), 0xEC)
        f.seek(at)
        table = f.read(68 * count)
    return {table[68 * i + 8:68 * i + 68].split(b'\0')[0].decode('latin-1'): u32(table, 68 * i) for i in range(len(table) // 68)}


def items(d, at, size):
    """Where the elements of the list at `at` begin; [] when it does not read as one."""
    if not d or at + 16 > len(d):
        return []
    n, first = arr(d, at)
    return [first + size * i for i in range(n)] if n and first + size * n <= len(d) else []


class Places:
    """What a world's packages say of its stands. read(tag) -> its bytes, or None."""

    def __init__(self, read):
        self.read, self.offers = read, {}

    def offer(self, template):
        """What a template sells: (vendor, reach in m, angle), or None."""
        if template not in self.offers:
            self.offers[template] = None if template in NONE else self._offer(self.read(template))
        return self.offers[template]

    def _offer(self, d):
        for at in items(d, 0x20, 12):
            part = u32(d, at)
            r = None if part in NONE else self.read(part)
            if not r or len(r) < 0x20:
                continue
            kind, data = (o + struct.unpack_from('<q', r, o)[0] for o in (0x10, 0x18))
            if 4 <= kind <= len(r) and 4 <= data <= len(r) - 0x284 and u32(r, kind - 4) == KIND and u32(r, data - 4) == OFFER:
                return u32(r, data + 0x280), *(struct.unpack_from('<f', r, data + o)[0] for o in (0x74, 0xB8))
        return None

    @staticmethod
    def stand(d, place, turned, offer, terminal, area):
        yaw = turn(struct.unpack_from('<4f', d, turned))
        return None if yaw is None else {'vendor': offer[0], 'at': [round(v, 3) for v in struct.unpack_from('<3f', d, place)], 'yaw': round(yaw, 3),
                                         'reach': round(offer[1], 2), 'angle': round(offer[2], 3), 'terminal': terminal, 'area': area}

    def terminals(self, tag, area):
        """The stands of a placement set."""
        d = self.read(tag)
        found = items(d, 8, 0x90)
        if not found or u32(d, found[0] - 8) != PLACEMENT:
            return []
        got = [(at, self.offer(u32(d, at))) for at in found]
        return [s for s in (self.stand(d, at + 0x30, at + 0x20, o, True, area) for at, o in got if o) if s]

    def level(self, root):
        """The stands that are part of a level, from its map root."""
        out, r = [], self.read(root)
        for area, at in enumerate(items(r, 0x10, 4)):
            bubble, sets = self.read(u32(r, at)), {}
            for b in items(bubble, 8, 4):
                li = self.read(u32(bubble, b))
                sets.update(dict.fromkeys(u32(li, s) for s in items(li, 0x18, 4)))
            for tag in sets:
                out += self.terminals(tag, area)
        return out

    def activity(self, tag, area, there):
        """The stands an activity's bundle brings. there: {(bundle, row): is that member there?} as far as that is known."""
        d, out = self.read(tag), []
        if not d or len(d) < 0x40:
            return out
        for at in items(d, 0x30, 0x28):
            if u32(d, at + 0x10) not in NONE:
                out += self.terminals(u32(d, at + 0x10), area)
        try:
            rows = rows_of(d)
        except (ValueError, struct.error):
            return out
        for t in dict.fromkeys(u32(d, i) for i in range(0, len(d) - 3, 4)):
            w = self.read(t) if t >> 24 in (0x80, 0x81) and t >> 16 != 0x8080 and t not in NONE and t != tag else None
            if w and len(w) == 88 and u32(w, 0x20) == SQUAD:
                out += self.squad(self.read(u32(w, 0x0C)), u32(d, 0x0C), rows, area, there)
        return out

    def squad(self, host, bundle, rows, area, there):
        """The members of a squad who sell something, where each comes in."""
        at = 0x18 + struct.unpack_from('<q', host, 0x18)[0] if host and len(host) > 0x20 else 0
        if not at or at + 0x6C > len(host):
            return []
        index, d = struct.unpack_from('<H', host, at + 0x46)[0], self.read(u32(host, at + 0x68))
        if index >= len(rows) or not d:
            return []
        row = {r['nameHash']: r['typeIndex'] for r in rows if r['typeId'] == MEMBER}
        sells = {}
        for i, m in enumerate(items(d, 0x20, 0x38)):
            who = [e + struct.unpack_from('<q', d, e)[0] for f in (8, 0x18, 0x28) for e in items(d, m + f, 0x10)]
            offer = next((o for o in (self.offer(u32(d, w)) for w in who if 0 < w <= len(d) - 4) if o), None)
            if offer:
                name = next((r['name'] for r in rows if r['typeId'] == MEMBER and r['name'].startswith(rows[index]['name'] + '__')
                             and fnv1(r['name'][len(rows[index]['name']) + 2:]) == u32(d, m)), None)
                sells[i] = offer, there.get((bundle, row.get(name and fnv1(name))))
        out = []
        for i, (offer, here) in sells.items():
            at = [p for p in items(d, 0x30, 0x30) if u32(d, p + 0x28) == i]
            if here is False or len(at) != 1 or here is None and sum(o[0] == offer[0] for o, _ in sells.values()) > 1:
                continue                   # (not there, or nobody knows at which of the places)
            out.append(self.stand(d, at[0], at[0] + 0x10, offer, False, area))
        return [s for s in out if s]


def recorded(path=RECORDED):
    """{(bundle, row): was that member there} from the recordings of the Tower."""
    out = {}
    try:
        with open(path, encoding='utf-8') as f:
            for line in f:
                row = line.rstrip('\n').split('\t')
                if not line.startswith('#') and len(row) > 5 and int(row[1], 16) == MEMBER:
                    out[int(row[0], 16), int(row[2])] = not row[5].startswith('00')
    except OSError:
        pass
    return out


def names():
    """{vendor's hash: what it is called}, from the project's own tables; None for one people don't go to: it belongs to an event that comes and goes (Xur),
    or Bungie's last manifest has no name for it (one of those is placed in the Tower and in the Reef: what it is, nobody knows)."""
    out = {}
    try:
        for r in tsv(NAMES):
            out[int(r['hash'], 16)] = r['name'] if r['name'] != '?' and r['event'] == '0' else None
        out.update({int(r['hash']): r['role'] for r in tsv(ROLES)})
    except (OSError, ValueError, KeyError):
        pass
    return out


def of_world(world, folders, read):
    """All stands of a world: [{'vendor', 'name', 'at', 'yaw', 'reach', 'angle', 'terminal', 'area'}]."""
    dest, areas, places = navmaps.destination(world), [r for r in tsv(SLICES) if r['world'] == world], Places(read)
    found, there, called, out = {}, recorded(), names(), []
    for r in areas:
        for tag in (t for column in ('global', 'authoritative', 'private') for t in r[column].split(',') if t not in ('-', '')):
            found.setdefault(int(tag, 16), set()).add(int(r['static_bubble']))
    for static in {r['static_world'] for r in areas}:
        roots = [named(path).get(f'map:{dest}:{int(static, 16):08x}:root') for _, path in navmaps.newest(folders, dest)]
        for root in filter(None, roots):
            out += places.level(root)
    for tag, of in found.items():
        out += places.activity(tag, of.pop() if len(of) == 1 else None, there)
    kept = {(s['vendor'], *s['at']): s for s in out}               # (a set can stand in several lists)
    named_ = [{'name': called.get(s['vendor'], f'{s["vendor"]:#010x}'), **s} for s in kept.values()]
    return [s for s in named_ if s['name']]


def path_of(key):
    return os.path.join(HERE, f'stands-{key}.json')


def main(world, key=None):
    path = path_of(key or world)
    sources = [p for p in (os.path.abspath(__file__), SLICES, RECORDED) if os.path.exists(p)]
    if os.path.exists(path) and os.path.getmtime(path) > max(map(os.path.getmtime, sources)):
        print(f'{world}: its stands are known already')
        return 0
    if not navmaps.destination(world):
        print(f'{world}: not in worlds.tsv')
        return 1
    folders = navmaps.package_folders()
    with navmaps.reader(folders) as oracle:
        stands = of_world(world, folders, oracle.tag)
    navmaps.write(path, {'world': world, 'stands': stands})
    print(f'{world}: {len(stands)} stands' + (': ' + ', '.join(sorted({s['name'] for s in stands})) if stands else ', nobody sells anything there'))
    return 0


if __name__ == '__main__':
    sys.path.insert(0, navmaps.SETUP)
    sys.exit(main(*sys.argv[1:3]))
