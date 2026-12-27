# SPDX-License-Identifier: GPL-2.0-or-later
"""Where the bots look (lab/crucible-bots/bodylab/gaze.py): at something, and not round and round. Offline."""
import math
import random
import sys
import unittest
from pathlib import Path

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import gaze
finally:
    sys.path.remove(str(BODYLAB))

DT, ME = 1 / 20, (0.0, 0.0, 0.0)


def place(deg, far):
    return far * math.cos(math.radians(deg)), far * math.sin(math.radians(deg)), 0.0


def watch(g, secs, things=lambda t: [], start=100.0):
    """[(time, view in degrees, degrees a second)] of somebody who stands at the origin."""
    out, now = [], start
    while now < start + secs:
        g.around(now, ME, things(now - start))
        was = g.yaw
        out.append((now - start, math.degrees(g.turn(now, DT)), math.degrees(abs(gaze.wrap(g.yaw - was))) / DT))
        now += DT
    return out


class Eyes(unittest.TestCase):
    def gaze(self, seed=1, yaw=0.0):
        return gaze.Gaze(random.Random(seed), yaw)

    def test_with_nothing_to_see_nobody_looks_round(self):
        for seed in range(20):
            out = watch(self.gaze(seed), 120)
            self.assertLess(max(abs(v) for _, v, _ in out), 5.0)
            self.assertLess(max(s for *_, s in out), 8.0, 'and what moves is hardly to be seen')

    def test_who_walks_by_is_followed_and_let_go(self):
        g = self.gaze()
        by = lambda t: [gaze.Thing(1, (6.0, 1.5 * (t - 4.0), 0.0))] if t < 8 else []           # from the right to the left, 6 m ahead
        out = watch(g, 16, by)
        self.assertGreater(max(abs(v) for t, v, _ in out if t < 8), 10.0)
        self.assertLess(max(abs(v) for t, v, _ in out if t > 12), 5.0, 'the view comes back to where the body rests')

    def test_the_same_passer_by_does_not_hold_the_eye_for_ever(self):
        out = watch(self.gaze(), 12, lambda t: [gaze.Thing(1, place(30, 8))])
        at = [abs(v - 30) < 8 for _, v, _ in out]
        self.assertTrue(any(at))
        self.assertLess(sum(at) / len(at), 0.5)

    def test_for_a_passer_by_the_body_stays(self):
        self.assertLess(max(abs(v) for _, v, _ in watch(self.gaze(), 10, lambda t: [gaze.Thing(1, place(85, 6))])), 5.0)

    def test_behind_one_nothing_is_seen_but_near_steps_are_heard(self):
        behind = lambda far: lambda t: [gaze.Thing(1, place(170, far), 2.5)]
        self.assertLess(max(abs(v) for _, v, _ in watch(self.gaze(), 6, behind(9))), 5.0)
        self.assertGreater(max(abs(v) for _, v, _ in watch(self.gaze(), 6, behind(3))), 150)

    def test_who_talks_to_them_is_looked_at(self):
        out = watch(self.gaze(), 6, lambda t: [gaze.Thing(1, place(100, 2), 2.2, (4.0, 11.0)), gaze.Thing(2, place(-20, 8))])
        self.assertAlmostEqual(out[int(3 / DT)][1], 100, delta=4)

    def test_a_hit_turns_them_to_where_it_came_from(self):
        for deg in (150, -90, 30):
            g = self.gaze()
            g.hit(100.0, ME, place(deg, 30)[:2], reaction=0.25)
            out = watch(g, 5)
            self.assertLess(abs([v for t, v, _ in out if t < 0.24][-1]), 3.0, 'not before they can have noticed')
            self.assertAlmostEqual([v for t, v, _ in out if t < 1.0][-1], deg, delta=6)
            self.assertLess(abs(out[-1][1]), 8.0, 'and when nothing more comes they are back')

    def test_a_turn_begins_and_ends_softly(self):
        g = self.gaze()
        out = watch(g, 4, lambda t: [gaze.Thing(1, place(100, 2), 2.5, (9.0, 9.0))])
        speeds = [s for *_, s in out]
        self.assertLess(speeds[0], 0.4 * max(speeds))
        self.assertLess(max(speeds), 270)
        self.assertLess(max(v for _, v, _ in out), 103, 'no swinging past it')

    def test_a_large_turn_is_walked(self):
        g = self.gaze()
        g.around(100.0, ME, [gaze.Thing(1, place(100, 2), 2.5)])
        self.assertGreater(g.steps(100.0), 0.0)
        g.around(100.0, ME, [])
        g = self.gaze()
        g.around(100.0, ME, [gaze.Thing(1, place(30, 6))])
        self.assertEqual(g.steps(100.0), 0.0, 'a glance is not')

    def test_a_slow_loop_does_not_make_it_swing(self):
        g, now = self.gaze(), 100.0
        g.hit(now, ME, place(120, 30)[:2], 0.0)
        views = []
        for _ in range(12):
            g.around(now, ME, [])
            views.append(math.degrees(g.turn(now, 0.15)))
            now += 0.15
        self.assertLess(max(views), 126)
        self.assertGreater(views[6], 110)


if __name__ == '__main__':
    unittest.main()
