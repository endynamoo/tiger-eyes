# SPDX-License-Identifier: GPL-2.0-or-later
"""Where vendors and terminals stand (lab/crucible-bots/bodylab/stands.py), and how the Tower's people use them (strollers.py). Offline: made-up packages, a
made-up floor."""
import json
import math
import random
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import navmesh
    import people
    import stands
    import strollers
finally:
    sys.path.remove(str(BODYLAB))

DT = 1.0 / strollers.HZ
SHOP, OTHER, NOBODY = 0x1111AAAA, 0x2222BBBB, 0xFFFFFFFF
LEFT = (0.0, 0.0, math.sqrt(0.5), math.sqrt(0.5))        # a quarter turn: looks along +y


def u32s(*v):
    return struct.pack(f'<{len(v)}I', *v)


class Made:
    """Made-up tags in the game's layouts: a list is a count and an offset, and has a 16-byte head with the class of its elements."""

    def __init__(self):
        self.tags, self.next = {}, 0x80A00001

    def add(self, data):
        tag, self.next = self.next, self.next + 1
        self.tags[tag] = bytes(data)
        return tag

    @staticmethod
    def put(d, at, elements, cls=0):
        """The list of `elements` behind what is in `d` already. Returns where they begin."""
        d += b'\0' * (-len(d) % 16)
        first = len(d) + 16
        struct.pack_into('<QQ', d, at, len(elements), first - 16 - (at + 8))
        d += struct.pack('<QII', len(elements), cls, 0) + b''.join(elements)
        return first

    def template(self, vendor=None, reach=2.5, angle=2 * math.pi):
        part = bytearray(0x400)
        struct.pack_into('<qq', part, 0x10, 0x40 - 0x10, 0x100 - 0x18)
        struct.pack_into('<I', part, 0x3C, stands.KIND if vendor else 0x80801234)
        struct.pack_into('<I', part, 0xFC, stands.OFFER)
        struct.pack_into('<f', part, 0x100 + 0x74, reach)
        struct.pack_into('<f', part, 0x100 + 0xB8, angle)
        struct.pack_into('<I', part, 0x100 + 0x280, vendor or SHOP)
        d = bytearray(0x40)
        self.put(d, 0x20, [u32s(NOBODY, 0, 0), u32s(self.add(b'\0' * 0x30), 0, 0), u32s(self.add(part), 0, 0)])
        return self.add(d)

    def placements(self, *things):
        """things: (template, place, turn)"""
        out = []
        for template, place, turned in things:
            t = bytearray(0x90)
            struct.pack_into('<I', t, 0, template)
            struct.pack_into('<4f3f', t, 0x20, *turned, *place)
            out.append(bytes(t))
        d = bytearray(0x20)
        self.put(d, 8, out, stands.PLACEMENT)
        return self.add(d)

    def bubble(self, *sets):
        li, d = bytearray(0x30), bytearray(0x20)
        self.put(li, 0x18, [u32s(s) for s in sets])
        self.put(d, 8, [u32s(self.add(li))])
        return self.add(d)

    def root(self, *bubbles):
        d = bytearray(0x28)
        self.put(d, 0x10, [u32s(b) for b in bubbles])
        return self.add(d)

    def bundle(self, group, squad, members, points):
        """members: [(name, template)]; points: [(place, turn, the member's number)]"""
        rows = [(1, squad)] + [(stands.MEMBER, f'{squad}__{name}') for name, _ in members]
        q, sets = bytearray(0x60), []
        first = self.put(q, 0x20, [struct.pack('<I', stands.fnv1(name)) + b'\0' * 0x34 for name, _ in members])
        for i, (_, template) in enumerate(members):
            sets.append(self.put(q, first + 0x38 * i + 8, [b'\0' * 16]))
        for at, (_, template) in zip(sets, members):
            struct.pack_into('<q', q, at, len(q) - at)
            q += u32s(template, 0, 0, 0)
        self.put(q, 0x30, [struct.pack('<3fI4f4I', *place, NOBODY, *turned, stands.NONE[2], stands.NONE[2], who, 0) for place, turned, who in points])
        host = bytearray(0x200)
        struct.pack_into('<q', host, 0x18, 0x100 - 0x18)
        struct.pack_into('<IBxH', host, 0x140, group, 1, 0)
        struct.pack_into('<I', host, 0x168, self.add(q))
        wrapper = bytearray(88)
        struct.pack_into('<I', wrapper, 0x0C, self.add(host))
        struct.pack_into('<I', wrapper, 0x20, stands.SQUAD)
        d = bytearray(0x50)
        struct.pack_into('<I', d, 0x0C, group)
        struct.pack_into('<I', d, 0x40, self.add(wrapper))
        first = self.put(d, 0x18, [b'\0' * 16] * len(rows), 0x808007D3)
        for i, (kind, name) in enumerate(rows):
            struct.pack_into('<Qq', d, first + 16 * i, kind, len(d) - (first + 16 * i + 8))
            d += name.encode() + b'\0'
        return self.add(d)

    def places(self):
        return stands.Places(self.tags.get)


class Packages(unittest.TestCase):
    def test_what_opens_a_vendor_is_a_stand_and_nothing_else(self):
        m = Made()
        kiosk, crate = m.template(SHOP, 1.9, math.pi), m.template()
        root = m.root(m.bubble(m.placements((crate, (9, 9, 9), LEFT))), m.bubble(m.placements((crate, (1, 1, 1), LEFT), (kiosk, (4, 5, 6), LEFT))))
        got = m.places().level(root)
        self.assertEqual([(s['vendor'], s['at'], s['terminal'], s['area'], s['reach']) for s in got], [(SHOP, [4, 5, 6], True, 1, 1.9)])
        self.assertAlmostEqual(got[0]['yaw'], math.pi / 2, places=2)
        self.assertAlmostEqual(got[0]['angle'], math.pi, places=2)

    def test_the_one_who_sells_and_not_the_guard_beside_them(self):
        m = Made()
        tag = m.bundle(7, 'sq_shop', [('guard', m.template()), ('keeper', m.template(SHOP))], [((1, 0, 0), LEFT, 0), ((5, 6, 7), (0, 0, 1, 0), 1)])
        got = m.places().activity(tag, 3, {})
        self.assertEqual([(s['vendor'], s['at'], s['terminal'], s['area']) for s in got], [(SHOP, [5, 6, 7], False, 3)])
        self.assertAlmostEqual(abs(got[0]['yaw']), math.pi, places=2)

    def test_who_has_several_places_is_where_the_recording_had_them_or_nowhere(self):
        m = Made()
        t = m.template(SHOP)
        tag = m.bundle(7, 'sq_mask', [('a', t), ('b', t)], [((1, 0, 0), LEFT, 0), ((2, 0, 0), LEFT, 1)])
        self.assertEqual(m.places().activity(tag, 0, {}), [])
        self.assertEqual([s['at'][0] for s in m.places().activity(tag, 0, {(7, 1): False, (7, 2): True})], [2])
        self.assertEqual(m.places().activity(tag, 0, {(7, 1): False, (7, 2): False}), [])

    def test_what_does_not_read_is_left_out(self):
        m = Made()
        for tag in (m.add(b''), m.add(b'\xff' * 0x60), m.placements((0, (0, 0, 0), LEFT)), 0x80123456):
            self.assertEqual(m.places().level(tag) + m.places().terminals(tag, 0) + m.places().activity(tag, 0, {}), [])
        skewed = m.placements((m.template(SHOP), (0, 0, 0), (0, 0, 0, 0)))
        self.assertEqual(m.places().terminals(skewed, 0), [], 'no turn at all')

    def test_the_recorded_tower(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, 'people.tsv')
            path.write_text('# made up\n0x07\t0x1\t0\tsq\t0x1\tc5\t2\t2\n0x07\t0x2\t1\tsq__a\t0x1\t0000\t2\t2\n0x07\t0x2\t2\tsq__b\t0x1\t0100\t2\t2\n', encoding='utf-8')
            self.assertEqual(stands.recorded(path), {(7, 1): False, (7, 2): True})
            self.assertEqual(stands.recorded(Path(tmp, 'none')), {})
        self.assertGreater(len(stands.recorded()), 20, 'the table in the repository')

    def test_a_package_names_its_map(self):
        head, entry = bytearray(0x110), lambda tag, name: struct.pack('<II', tag, 0) + name.encode().ljust(60, b'\0')
        struct.pack_into('<II', head, 0xEC, 2, 0x110)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, 'ps4_moon_destination_0002_0.pkg')
            path.write_bytes(head + entry(5, 'map:moon:unused') + entry(6, 'map:moon:000000aa:root'))
            self.assertEqual(stands.named(path), {'map:moon:unused': 5, 'map:moon:000000aa:root': 6})

    def test_who_comes_and_goes_is_not_waited_for(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, 'vendors.tsv')
            path.write_text('vendor\thash\tevent\tname\n1\t0x1111aaaa\t0\tBaker\n2\t0x2222bbbb\t5\tStranger\n3\t0x3333cccc\t0\t?\n', encoding='utf-8')
            with mock.patch.object(stands, 'NAMES', str(path)):
                got = stands.names()
        self.assertEqual((got[SHOP], got[OTHER], got[0x3333CCCC]), ('Baker', None, None))


def floor(x0, y0, x1, y1, z=0.0, hole=lambda x, y: False):
    """A made-up walking map: pieces of 2 x 2 m, but not where one's middle is in the hole."""
    verts, polys = [], []
    for x in range(x0, x1, 2):
        for y in range(y0, y1, 2):
            if not hole(x + 1, y + 1):
                polys.append(tuple(range(len(verts), len(verts) + 4)))
                verts += [(x, y, z), (x + 2, y, z), (x + 2, y + 2, z), (x, y + 2, z)]
    return navmesh.Tile(f'{x0},{y0},{z}', verts, polys)


def shop(at, yaw=0.0, vendor=SHOP, reach=2.7, angle=2 * math.pi, terminal=False, area=0):
    return {'name': f'{vendor:x}', 'vendor': vendor, 'at': list(at), 'yaw': yaw, 'reach': reach, 'angle': angle, 'terminal': terminal, 'area': area}


def ground(*tiles, start=(1.5, 1.5, 0.0)):
    return strollers.Ground(navmesh.NavMesh(list(tiles), bridge=0), start, random.Random(1))


def off(s, p):
    """How far from straight in front of a stand a place is, in degrees."""
    return abs(math.degrees(strollers.wrap(math.atan2(p[1] - s['at'][1], p[0] - s['at'][0]) - s['yaw'])))


class InFront(unittest.TestCase):
    def test_on_the_floor_within_reach_and_in_front(self):
        g, s = ground(floor(0, 0, 20, 20)), shop((10.0, 10.0, 0.3))
        got = g.before(s)
        self.assertGreater(len(got), 10)
        for p in got:
            self.assertTrue(strollers.LEAST - 0.01 <= math.dist(p[:2], s['at'][:2]) <= s['reach'] + 0.01)
            self.assertLessEqual(off(s, p), 60.1)
            self.assertAlmostEqual(p[2], 0.0)

    def test_a_vault_is_used_from_where_its_screen_can_be_seen(self):
        s = shop((10.0, 10.0, 1.2), reach=2.0, angle=math.radians(60), terminal=True)
        got = ground(floor(0, 0, 20, 20)).before(s)
        self.assertTrue(got)
        self.assertLessEqual(max(off(s, p) for p in got), 30.1)
        self.assertEqual(ground(floor(0, 0, 10, 20)).before(s), [], 'floor behind it only')

    def test_a_counter_keeps_them_away_and_a_table_sends_them_round(self):
        s = shop((10.0, 10.0, 0.0))
        got = ground(floor(0, 0, 20, 20, hole=lambda x, y: 10 < x < 12 and 4 < y < 16)).before(s)
        self.assertGreaterEqual(min(p[0] for p in got), 12.0)
        self.assertLessEqual(max(math.dist(p[:2], s['at'][:2]) for p in got), s['reach'] + strollers.BEYOND)
        wide = shop((9.2, 10.0, 0.0))                       # nothing within its reach, but right behind the counter there is
        got = ground(floor(0, 0, 20, 20, hole=lambda x, y: 8 < x < 12 and 4 < y < 16)).before(wide)
        self.assertTrue(got and all(wide['reach'] < math.dist(p[:2], wide['at'][:2]) <= wide['reach'] + strollers.BEYOND for p in got))
        got = ground(floor(0, 0, 20, 20, hole=lambda x, y: x > 10)).before(s)
        self.assertTrue(got and all(off(s, p) >= 85 for p in got))
        self.assertEqual(ground(floor(0, 0, 20, 20, hole=lambda x, y: math.dist((x, y), (10, 10)) < 6)).before(s), [], 'nobody gets there')

    def test_only_the_floor_they_can_walk_to(self):
        s = shop((10.0, 10.0, 0.0))
        self.assertEqual(ground(floor(0, 0, 4, 4), floor(8, 0, 20, 20)).before(s), [], 'another island')
        self.assertEqual(ground(floor(0, 0, 20, 20, z=-6.0), start=(1.5, 1.5, -6.0)).before(s), [], 'the cellar below')


def somebody(kind, seed=1):
    return people.Player(people.Person(people.NAMES[kind][seed % len(people.NAMES[kind])], kind), random.Random(seed))


def tower(shops, kinds, secs, you=None, seed=3):
    """People on a made-up square with shops: yields (time, them, where they are, what they pressed)."""
    rng, g = random.Random(seed), ground(floor(0, 0, 40, 40))
    all_ = strollers.Stands(shops, g.before, rng)
    them = [strollers.Stroller(somebody(k, i), rng, 0.0, g.spot, (), all_) for i, k in enumerate(kinds)]
    at, now = [g.spot((20, 20, 0), 25) for _ in kinds], 0.0
    while now < secs:
        did = []
        for i, s in enumerate(them):
            b = s.step(now, DT, at[i], you, [p for j, p in enumerate(at) if j != i], g.route)
            at[i] = (min(39.9, max(0.1, at[i][0] + math.cos(b['yaw']) * b['push'] * 6 * DT)), min(39.9, max(0.1, at[i][1] + math.sin(b['yaw']) * b['push'] * 6 * DT)), 0.0)
            did.append(b)
        yield now, them, list(at), did
        now += DT


SHOPS = [shop((2.0, 10.0 * k, 0.0), 0.0, 100 + k) for k in (1, 2, 3)] + [shop((20.0, 3.0 * k, 1.2), 0.0, 200, 2.0, math.radians(60), True) for k in range(3, 9)]


class Shopping(unittest.TestCase):
    @staticmethod
    def shopping(s, now):
        return s.stand is not None and not s.path and now < s.busy

    def test_they_face_the_vendor_and_a_casual_takes_longer(self):
        took = {}
        for kind in ('sweat', 'casual'):
            since, stays = None, []
            for now, (s,), (at,), (b,) in tower(SHOPS, [kind], 600):
                if not self.shopping(s, now):
                    stays += [now - since] if since is not None else []
                    since = None
                    continue
                since = now if since is None else since
                self.assertEqual((b['push'], b['jump']), (0.0, now < s.jump_until))
                self.assertLess(math.dist(at[:2], s.stand['at'][:2]), s.stand['reach'] + strollers.THERE + 0.1)
                if now - since > 2.5:                                 # (they turn to it first)
                    to = math.atan2(s.stand['at'][1] - at[1], s.stand['at'][0] - at[0])
                    self.assertLess(abs(strollers.wrap(to - b['yaw'])), 0.05)
            self.assertGreater(len(stays), 5, kind)
            took[kind] = sum(stays) / len(stays)
        self.assertLess(took['sweat'] * 3, took['casual'])

    def test_a_crowd_spreads_and_nobody_stands_in_another(self):
        seen, most = set(), 0
        for now, them, at, _ in tower(SHOPS, ['sweat', 'grinder', 'sherpa', 'casual', 'casual'] * 3, 200):
            here = [(s, p) for s, p in zip(them, at) if self.shopping(s, now)]
            for i, (s, p) in enumerate(here):
                seen.add((s.stand['vendor'], *s.stand['at']))
                same = sum(o.stand is s.stand for o, _ in here)
                self.assertLessEqual(same, 1 if s.stand['terminal'] else strollers.ROOM)
                for _, q in here[i + 1:]:
                    self.assertGreater(math.dist(p, q), strollers.APART - 2 * strollers.THERE - 0.01)
            most = max(most, len(here))
        self.assertGreater(len(seen), 6, 'of nine')
        self.assertGreater(most, 3)

    def test_not_the_same_one_twice_in_a_row(self):
        went, last = [], None
        for _, (s,), _, _ in tower(SHOPS, ['sweat'], 300):
            if s.stand is not last and s.stand is not None:
                went.append(s.stand['vendor'])
            last = s.stand
        self.assertGreater(len(set(went)), 2)
        self.assertTrue(all(a != b for a, b in zip(went, went[1:])))

    def test_only_in_the_part_you_are_in(self):
        rng, g = random.Random(2), ground(floor(0, 0, 40, 40))
        far = strollers.Stands([shop((5, 5, 0), vendor=1, area=0), shop((35, 35, 0), vendor=2, area=1)], g.before, rng)
        for you, vendor in (((8, 8, 0), 1), ((30, 30, 0), 2)):
            got = {far.visit(object(), (20, 20, 0), you, [])[0]['vendor'] for _ in range(3)}
            self.assertEqual(got, {vendor})
        self.assertIsNone(far.visit(object(), (20, 20, 0), (5, 5, 500), []))

    def test_a_full_place_is_left_alone_and_free_again_afterwards(self):
        one = strollers.Stands([shop((10, 10, 1), terminal=True)], ground(floor(0, 0, 20, 20)).before, random.Random(1))
        a, b = object(), object()
        self.assertIsNotNone(one.visit(a, (1, 1, 0), None, []))
        self.assertIsNone(one.visit(b, (1, 1, 0), None, []))
        one.leave(a)
        self.assertIsNotNone(one.visit(b, (1, 1, 0), None, []))

    def test_without_the_file_it_is_as_it_was(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(strollers, 'HERE', tmp):
            self.assertEqual(strollers.known('x'), [])
            for text in ('', '[]', '{"stands": [{"at": [1]}]}', '{"stands": 3}'):
                Path(tmp, 'stands-x.json').write_text(text, encoding='utf-8')
                self.assertEqual(strollers.known('x'), [])
            Path(tmp, 'stands-x.json').write_text(json.dumps({'stands': SHOPS}), encoding='utf-8')
            self.assertEqual(strollers.known('x'), SHOPS)
        nobody = strollers.Stands([], None, random.Random(1))
        self.assertFalse(nobody)
        g, hubs = ground(floor(0, 0, 40, 40)), [(30.0, 30.0, 0.0)]

        def walk(**more):
            s, at, out = strollers.Stroller(somebody('grinder'), random.Random(5), 0.0, lambda near, reach: near, hubs, **more), (1.5, 1.5, 0.0), []
            for k in range(int(60 / DT)):
                b = s.step(k * DT, DT, at, None, [], g.route)
                at = (at[0] + math.cos(b['yaw']) * b['push'] * 6 * DT, at[1] + math.sin(b['yaw']) * b['push'] * 6 * DT, 0.0)
                out.append((at, b))
            return out
        self.assertEqual(walk(), walk(stands=nobody))


if __name__ == '__main__':
    unittest.main()
