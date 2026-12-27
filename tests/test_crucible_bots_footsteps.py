# SPDX-License-Identifier: GPL-2.0-or-later
"""The bots go where you went (lab/crucible-bots/bodylab/footsteps.py), when their walking map knows no way. Offline, on made-up walks and maps."""
import json
import math
import sys
import tempfile
import unittest
from pathlib import Path

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import brain
    import footsteps
    import navmesh  # noqa: F401 (brain.py loads it when it needs it)
finally:
    sys.path.remove(str(BODYLAB))


CLOCK = [100.0]


def walk(steps, *corners, hz=20):
    """Somebody walks from corner to corner at 6 m/s, looked at so often a second."""
    for a, b in zip(corners, corners[1:]):
        n = max(1, int(math.dist(a, b) / 6.0 * hz))
        for k in range(n + 1):
            steps.add(tuple(a[c] + (b[c] - a[c]) * k / n for c in range(3)), CLOCK[0])
            CLOCK[0] += 1 / hz


def run_off(steps, deep, hz):
    """Somebody runs along x and at x = 8 off something so deep, and on down there."""
    x, z, fast = 0.0, float(deep), 0.0
    while x < 40:
        steps.add((x, 0.0, z), CLOCK[0])
        CLOCK[0] += 1 / hz
        x += 7 / hz
        if x > 8 and z > 0:
            fast += 10 / hz
            z = max(0.0, z - fast / hz)


class Walks(unittest.TestCase):
    def test_there_and_back(self):
        s = footsteps.Footsteps()
        walk(s, (0, 0, 0), (20, 0, 0), (20, 20, 0))
        there = s.way((1, 1, 0), (20, 18, 0))
        self.assertEqual((there[0], there[-1]), ((1, 1, 0), (20, 18, 0)))
        self.assertAlmostEqual(footsteps.length(there), 37, delta=3)
        self.assertTrue(any(footsteps.math.dist(p[:2], (20, 0)) < 1.5 for p in there), 'round the corner, not across')
        self.assertAlmostEqual(footsteps.length(s.way((20, 18, 0), (1, 1, 0))), 37, delta=3)
        self.assertIsNone(s.way((1, 9, 0), (20, 18, 0)), 'nobody walked there')
        self.assertIsNone(s.way((1, 1, 5), (20, 18, 0)), 'a storey up')

    def test_a_drop_is_taken_down_only(self):
        for hz in (10, 20, 30, 45, 60):
            s = footsteps.Footsteps()
            run_off(s, 2.3, hz)
            self.assertIsNotNone(s.way((1, 0, 2.3), (19, 0, 0)), hz)
            self.assertIsNone(s.way((19, 0, 0), (1, 0, 2.3)), hz)

    def test_a_cliff_is_no_way(self):
        for hz in (10, 20, 30, 45, 60):
            for deep in (4, 5, 12, 30):
                s = footsteps.Footsteps()
                run_off(s, deep, hz)
                self.assertIsNone(s.way((1, 0, deep), (38, 0, 0)), (hz, deep))
                self.assertIsNone(s.way((38, 0, 0), (1, 0, deep)), (hz, deep))
                self.assertIsNotNone(s.way((1, 0, deep), (6, 0, deep)), 'the way up there stays')
                self.assertIsNotNone(s.way((28, 0, 0), (38, 0, 0)), 'and the one down there')

    def test_stairs_both_ways(self):
        s = footsteps.Footsteps()
        walk(s, (0, 0, 0), (5, 0, 0), (15, 0, 7), (20, 0, 7), (15, 0, 7), (5, 0, 0))
        self.assertIsNotNone(s.way((1, 0, 0), (19, 0, 7)))
        self.assertIsNotNone(s.way((19, 0, 7), (1, 0, 0)))

    def test_round_and_round_a_room_is_one_circle(self):
        s = footsteps.Footsteps()
        for k in range(4000):
            a = k * 0.16
            s.add((5 * math.cos(a) + 0.3 * math.sin(a * 7.3), 5 * math.sin(a), 0.0), CLOCK[0])
            CLOCK[0] += 0.133
        self.assertLess(footsteps.length(s.way((5, 0, 0), (-5, 0, 0))), 25)
        self.assertLess(len(s._net()[0]), 200, 'one circle, however often')
        self.assertLessEqual(sum(map(len, s.walks)), footsteps.KEPT + footsteps.LONG)

    def test_a_respawn_is_no_step(self):
        s = footsteps.Footsteps()
        walk(s, (0, 0, 0), (10, 0, 0))
        walk(s, (100, 0, 0), (110, 0, 0))
        self.assertIsNone(s.way((1, 0, 0), (109, 0, 0)))
        s.add(None, CLOCK[0])
        walk(s, (110, 0, 0), (111, 0, 0))
        self.assertEqual(len(s.walks), 3)

    def test_the_shorter_way_when_you_came_by_twice(self):
        s = footsteps.Footsteps()
        walk(s, (0, 0, 0), (10, 0, 0), (10, 40, 0), (30, 40, 0), (30, 0, 0), (12, 0, 0))
        self.assertLess(footsteps.length(s.way((0, 0, 0), (12, 0, 0))), 20)

    def test_kept_for_the_next_visit(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp, 'walked-x.json'))
            s = footsteps.Footsteps(path)
            s.save()
            self.assertFalse(Path(path).exists(), 'nothing walked, nothing kept')
            walk(s, (0, 0, 0), (10, 0, 0))
            s.save()
            self.assertIsNotNone(footsteps.Footsteps(path).way((0, 0, 0), (9, 0, 0)))
            Path(path).write_text('{"walks": 3}', encoding='utf-8')
            self.assertEqual(footsteps.Footsteps(path).walks, [])


class OnTheMap(unittest.TestCase):
    """Two rooms whose map ends at the door between them."""

    def setUp(self):
        room = lambda y: [(0, y, 0), (20, y, 0), (20, y + 9, 0), (0, y + 9, 0)]
        doc = {'tiles': [{'tag': '1', 'layers': [{'verts': room(0) + room(16), 'polys': [(0, 1, 2, 3), (4, 5, 6, 7)]}]}], 'bridge': 0}
        with tempfile.TemporaryDirectory() as tmp:
            Path(tmp, 'm.json').write_text(json.dumps(doc), encoding='utf-8')
            self.nav = brain.GameNav(str(Path(tmp, 'm.json')))
        self.addCleanup(brain.STEPS.__setitem__, 0, None)

    def test_after_you_through_the_door(self):
        self.assertIsNone(self.nav.path((3, 4, 0), (16, 18, 0)))
        brain.STEPS[0] = footsteps.Footsteps()
        walk(brain.STEPS[0], (3, 4, 0), (16, 8, 0), (16, 18, 0))
        way = self.nav.path((3, 4, 0), (16, 18, 0))
        self.assertTrue(any(14 < p[0] < 18 and 9 < p[1] < 16 for p in way))

    def test_to_an_enemy_beyond_you_by_way_of_you(self):
        brain.STEPS[0] = footsteps.Footsteps()
        walk(brain.STEPS[0], (3, 4, 0), (16, 8, 0), (16, 18, 0))
        way = self.nav.path((3, 4, 0), (10, 24, 0))
        self.assertEqual(tuple(round(v) for v in way[-1]), (16, 18, 0))
        self.assertIsNone(brain.STEPS[0].toward((16, 17, 0), (2, 24, 0)), 'they are with you already')
        self.assertIsNone(brain.STEPS[0].toward((3, 4, 0), (3, -30, 0)), 'the other way from here')

    def test_back_to_your_steps_first(self):
        brain.STEPS[0] = footsteps.Footsteps()
        walk(brain.STEPS[0], (14, 2, 0), (16, 8, 0), (16, 18, 0))
        way = self.nav.path((5, 4, 0), (16, 18, 0))                     # nine metres off them
        self.assertTrue(any(15 < p[0] < 17 and 9 < p[1] < 16 for p in way))
        self.assertLess(footsteps.length(way), 40)

    def test_a_way_the_map_knows_is_the_maps(self):
        brain.STEPS[0] = footsteps.Footsteps()
        walk(brain.STEPS[0], (3, 4, 0), (3, 8, 0), (18, 8, 0), (18, 1, 0))
        self.assertLess(len(self.nav.path((3, 4, 0), (18, 1, 0))), 5)


if __name__ == '__main__':
    unittest.main()
