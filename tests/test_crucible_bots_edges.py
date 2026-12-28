# SPDX-License-Identifier: GPL-2.0-or-later
"""Bots that don't walk off cliffs, and learn from who did (lab/crucible-bots/bodylab/edges.py, brain.py edge_guard). Offline."""
import json
import math
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import brain
    import edges
    import navmesh  # noqa: F401 (brain.py loads it when it needs it)
finally:
    sys.path.remove(str(BODYLAB))


class Looking(unittest.TestCase):
    def test_what_to_do(self):
        self.assertEqual(edges.look((0.1, 0.4), 6.0), 'go')
        self.assertEqual(edges.look((0.9, 2.2), 6.0), 'go', 'stairs')
        self.assertEqual(edges.look((0.1, None), 6.0), 'slow')
        self.assertEqual(edges.look((None, None), 6.0), 'back')
        self.assertEqual(edges.look((None, None), 0.5), 'stop')
        self.assertEqual(edges.look((0.0, 0.0), 0.5, known=True), 'stop')


class Falling(unittest.TestCase):
    def fall(self, falls, i=1, start=(0.0, 0.0, 10.0), deep=20.0, t=0.0):
        """Somebody runs 6 m along x, and then there is no floor."""
        x, z, v = start[0], start[2], 0.0
        while z > start[2] - deep:
            falls.see(i, t, (x, start[1], z))
            x, t = x + 0.2, t + 1 / 30
            if x > start[0] + 6:
                v -= 10 / 30
                z += v / 30
        return falls.died(i)

    def test_the_edge_is_learnt_and_kept(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp, 'falls-x.json'))
            edge = self.fall(edges.Falls(path))
            self.assertAlmostEqual(edge[0], 7.5, delta=2.0)
            self.assertGreater(edge[2], 8.0)
            known = edges.Falls(path)
            self.assertTrue(known.ahead((5.0, 0.0, 10.0), (1.0, 0.0)))
            self.assertFalse(known.ahead((5.0, 0.0, 10.0), (-1.0, 0.0)), 'away from it is fine')
            self.assertFalse(known.ahead((5.0, 0.0, 2.0), (1.0, 0.0)), 'another storey')
            self.assertEqual(len(known.avoid((0, 0, 0))), 1)
            self.assertEqual(known.avoid((500, 0, 0)), [])

    def test_a_death_in_a_fight_is_no_edge(self):
        f = edges.Falls()
        for k in range(40):
            f.see(1, k / 10, (k * 0.5, 0.0, 10.0 - k * 0.2))       # down a slope
        self.assertIsNone(f.died(1))
        self.assertIsNone(f.died(1), 'nor one of nobody')

    def test_put_somewhere_else_is_no_fall(self):
        f = edges.Falls()
        f.see(1, 0.0, (0.0, 0.0, 10.0))
        f.see(1, 0.2, (0.0, 0.0, -200.0))                           # (a body cleared away)
        self.assertIsNone(f.died(1))

    def test_a_place_that_kills_is_learnt(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp, 'falls-x.json'))
            f = edges.Falls(path)
            self.assertEqual(f.of_nothing((10.0, 0.0, 5.0)), 1)
            self.assertEqual(f.avoid((40.0, 0.0, 5.0))[0][:2], (10.0, 0.0), 'ways go round it from the first on')
            self.assertFalse(f.ahead((4.0, 0.0, 5.0), (1.0, 0.0)), 'one may have been something else')
            self.assertEqual(f.of_nothing((13.0, 2.0, 5.5)), 2)
            f = edges.Falls(path)
            self.assertEqual(len(f.zones), 1)
            self.assertTrue(f.ahead((4.0, 0.0, 5.0), (1.0, 0.0)))
            self.assertFalse(f.ahead((4.0, 0.0, 5.0), (-1.0, 0.0)), 'out of it one may go')
            self.assertFalse(f.ahead((4.0, 0.0, 12.0), (1.0, 0.0)), 'on another floor it is no matter')
            self.assertEqual(f.avoid((12.0, 0.0, 5.0)), [], 'who is in it has to find a way out')
            self.assertEqual(f.of_nothing((60.0, 0.0, 5.0)), 1, 'another place')

    def test_where_you_stand_alive_it_was_something_else(self):
        f = edges.Falls()
        f.of_nothing((10.0, 0.0, 5.0)), f.of_nothing((90.0, 0.0, 5.0))
        for now in (100.0, 101.0, 102.0):
            f.harmless((11.0, 0.0, 5.0), now)
        self.assertEqual(len(f.zones), 2, 'not at once')
        f.harmless((40.0, 0.0, 5.0), 103.0), f.harmless((11.0, 0.0, 5.0), 104.0)
        self.assertEqual(len(f.zones), 2, 'and not in passing')
        f.harmless((11.0, 0.0, 5.0), 107.5)
        self.assertEqual([z[0] for z in f.zones], [90.0])

    def test_an_old_file_without_zones_is_read(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, 'falls-x.json')
            path.write_text('{"edges": [[1.0, 2.0, 3.0]]}', encoding='utf-8')
            f = edges.Falls(str(path))
            self.assertEqual((f.edges, f.zones), ([(1.0, 2.0, 3.0)], []))

    def test_what_kind_of_death_it_was(self):
        """No hit, no fall and not all at once: the place."""
        for hits, fell, with_, zones in (([], False, 1, 1), ([(99.0, 30.0, None, 7, None)], False, 1, 0), ([], True, 1, 0), ([], False, 9, 0)):
            b = types.SimpleNamespace(i=3, died=(100.0, (10.0, 0.0, 5.0)), pve_taken=hits)
            falls, said = edges.Falls(), []
            with mock.patch.object(brain, 'FALLS', [falls]), mock.patch.object(brain, 'FELL', {3: 100.2} if fell else {}):
                brain.place_that_kills(b, with_, 11, said.append)
            self.assertEqual((len(falls.zones), len(said)), (zones, zones), (hits, fell, with_))

    def test_a_file_nobody_can_write_ends_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            f = edges.Falls(str(Path(tmp, 'no such folder', 'falls.json')))
            f.see(1, 100.0, (0, 0, 20)), f.see(1, 100.2, (1, 0, 20)), f.see(1, 101.0, (2, 0, 5))
            self.assertEqual(f.died(1), (1.0, 0.0, 20.0))
            self.assertEqual(len(f.edges), 1)

    def test_the_same_edge_once(self):
        f = edges.Falls()
        self.fall(f)
        self.fall(f, i=2)
        self.assertEqual(len(f.edges), 1)


class Guard(unittest.TestCase):
    """brain.Brain.edge_guard, with the floor ending at x = 10."""

    def setUp(self):
        self.addCleanup(brain.FALLS.__setitem__, 0, brain.FALLS[0])
        brain.FALLS[0] = None
        B = brain.Brain
        self.b = types.SimpleNamespace(yaw=0.0, strafe_sign=1.0, trail=[], unstick_until=0.0, i=1)
        self.b.on_way, self.b.off_map = types.MethodType(B.on_way, self.b), types.MethodType(B.off_map, self.b)
        self.guard = types.MethodType(B.edge_guard, self.b)

    def run_at_it(self, over, secs=6.0, way=0.0, jump=0):
        x, y, t, vx, vy, flags = 0.0, 0.0, 100.0, 0.0, 0.0, 0
        while t < 100.0 + secs and x < 12.0:
            d = getattr(self.b, 'edge_dir', None)
            if d and int(t * 30) % 5 == 0:                         # the answers of the rays, six times a second
                self.b.ground_ahead = (t, tuple(0.0 if x + p * d[0] < 10.0 else None for p in edges.PROBES), math.atan2(d[1], d[0]))
            out = list(over)
            flags = self.guard((x, y, 0.0), out, brain.JUMP if jump else 0, t)
            mv = dict(out)
            f, s = mv[0x20], mv[0x24]
            ax, ay = f * math.cos(way) - s * math.sin(way), f * math.sin(way) + s * math.cos(way)
            vx, vy = vx + (ax * 7.0 - vx) * 0.25, vy + (ay * 7.0 - vy) * 0.25         # (a body has weight)
            x, y, t = x + vx / 30, y + vy / 30, t + 1 / 30
            self.b.trail = [*self.b.trail, (t, (x, y))][-60:]
        return x, flags

    def test_who_sprints_at_a_cliff_stays_up(self):
        x, flags = self.run_at_it([(0x20, 1.0), (0x24, 0.0), (0x38, 1)])
        self.assertLess(x, 10.0)
        self.assertGreater(x, 5.0, 'but goes near')

    def test_sideways_in_a_fight_too(self):
        self.b.yaw = -math.pi / 2                                     # looks along -y, slides along x
        x, _ = self.run_at_it([(0x20, 0.0), (0x24, 1.0)], way=-math.pi / 2)
        self.assertLess(x, 10.0)

    def test_no_hop_at_the_edge(self):
        _, flags = self.run_at_it([(0x20, 1.0), (0x24, 0.0)], jump=1)
        self.assertFalse(flags & brain.JUMP)

    def test_without_the_guard_they_go_over(self):
        self.addCleanup(setattr, brain, 'RAY_CLIFF', brain.RAY_CLIFF)
        brain.RAY_CLIFF = False
        self.assertGreater(self.run_at_it([(0x20, 1.0), (0x24, 0.0)])[0], 10.0)

    def test_a_way_that_leads_down_is_taken(self):
        self.b.path_used, self.b.navt_path = ('navt', 1e9), [(0.0, 0.0, 0.0), (12.0, 0.0, -3.0)]
        self.b.on_way = lambda me, way, now: True
        self.assertGreater(self.run_at_it([(0x20, 1.0), (0x24, 0.0)])[0], 10.0)

    def test_a_way_that_leads_elsewhere_is_no_leave_to_fall(self):
        self.b.path_used = ('navt', 1e9)
        self.b.navt_path = [(0.0, 4.0, 0.0), (0.0, 30.0, 0.0)]         # its way leads along y, the fight pushes it along x
        self.assertLess(self.run_at_it([(0x20, 1.0), (0x24, 0.0)])[0], 10.0)
        for way, on in ((math.pi / 2, True), (math.pi / 2 + 0.4, True), (0.0, False), (math.pi, False), (-math.pi / 2, False)):
            self.assertEqual(self.b.on_way((0.0, 0.0, 0.0), way, 100.0), on, way)


class OffTheMap(unittest.TestCase):
    """brain.Brain.pit_guard on patrol: the walking map ends at x = 10, and a ravine begins that no ray was asked about."""

    def setUp(self):
        doc = {'tiles': [{'tag': '1', 'layers': [{'verts': [(-20, -20, 0), (10, -20, 0), (10, 20, 0), (-20, 20, 0)], 'polys': [(0, 1, 2, 3)]}]}], 'bridge': 0}
        with tempfile.TemporaryDirectory() as tmp:
            Path(tmp, 'm.json').write_text(json.dumps(doc), encoding='utf-8')
            nav = brain.GameNav(str(Path(tmp, 'm.json')))
        for name, value in (('NAV', nav), ('PVE', True), ('PVE_ONLY', True), ('RAID', None)):
            p = mock.patch.object(brain, name, value)
            p.start()
            self.addCleanup(p.stop)
        self.b = types.SimpleNamespace(yaw=0.0, strafe_sign=1.0, trail=[], i=1)
        self.guard = types.MethodType(brain.Brain.pit_guard, self.b)

    def go(self, at=(0.0, 0.0), secs=5.0, flags=0):
        x, y, t = *at, 100.0
        while t < 100.0 + secs:
            out = [(0x20, 1.0), (0x24, 0.0), (0x38, 1)]
            self.guard((x, y, 0.0), out, flags, t)
            mv = dict(out)
            x, y, t = x + mv[0x20] * 7.0 / 30, y + mv[0x24] * 7.0 / 30, t + 1 / 30
            self.b.trail = [*self.b.trail, (t, (x, y))][-60:]
            if x > 14:
                break
        return x

    def test_nobody_goes_straight_ahead_where_the_map_ends(self):
        self.assertLess(self.go(), 10.5)                              # (a map ends half a metre before the edge)
        self.assertLess(self.go(flags=brain.JUMP), 10.5, 'nor in a hop')

    def test_nobody_hops_over_the_edge_in_a_fight(self):
        """With a body that flies: in the air (lab_gate: faster than 1.5 m/s up or down) no guard holds anybody, so the hop itself is taken back."""
        for name in ('off_map', 'on_way', 'edge_guard'):
            setattr(self.b, name, types.MethodType(getattr(brain.Brain, name), self.b))
        self.b.unstick_until = 0.0
        x = z = up = 0.0
        with mock.patch.object(brain, 'RAY_CLIFF', True), mock.patch.object(brain, 'FALLS', [None]):
            for k in range(600):
                t, out = 100.0 + k / 30, [(0x20, 1.0), (0x24, 0.0), (0x38, 1)]
                flags = self.guard((x, 0.0, z), out, brain.JUMP if k % 90 < 9 else 0, t)          # (a hop of 0.3 s every three seconds)
                flags = self.b.edge_guard((x, 0.0, z), out, flags, t)
                up = 5.0 if flags & brain.JUMP and z <= 0.0 else up - 10.0 / 30
                x, z = x + dict(out)[0x20] * 6.0 / 30, max(0.0, z + up / 30)
                up = up if z > 0.0 else 0.0
                self.b.air_now = abs(up) > 1.5
                self.b.trail = [*self.b.trail, (t, (x, 0.0))][-60:]
        self.assertLess(x, 10.6)

    def test_after_you_beside_the_map(self):
        self.b.path_used, self.b.nav_path = ('nav', 1e9), [(14.0, 0.0, 0.0), (30.0, 0.0, 0.0)]
        self.assertGreater(self.go(), 12.0)

    def test_who_was_thrown_beside_it_goes_back(self):
        self.assertLess(self.go(at=(13.0, 0.0)), 11.6)                # (as near as the map's edge counts)
        with mock.patch.object(brain, 'RAID', mock.Mock(on=True, orders={})):
            self.assertGreater(self.go(at=(13.0, 0.0)), 14.0, 'in a raid it is left alone, as before')

    def test_beside_the_map_nobody_runs_without_knowing_the_ground(self):
        b = types.SimpleNamespace(yaw=0.0, strafe_sign=1.0, trail=[(99.0 + k / 20, (k / 4, 0.0)) for k in range(20)], i=1, unstick_until=0.0)
        for name in ('off_map', 'on_way', 'edge_guard'):
            setattr(b, name, types.MethodType(getattr(brain.Brain, name), b))
        for beside, push in ((None, 1.0), (100.0, 0.45)):
            b.beside_map, out = beside, [(0x20, 1.0), (0x24, 0.0), (0x38, 1)]
            with mock.patch.object(brain, 'RAY_CLIFF', True), mock.patch.object(brain, 'FALLS', [None]):
                b.edge_guard((13.0, 0.0, 0.0), out, 0, 100.1)
            self.assertAlmostEqual(dict(out)[0x20], push)

    def test_against_players_it_is_as_it_was(self):
        with mock.patch.object(brain, 'PVE_ONLY', False):
            self.assertGreater(self.go(), 12.0)


if __name__ == '__main__':
    unittest.main()
