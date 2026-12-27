# SPDX-License-Identifier: GPL-2.0-or-later
"""The Tower's people (lab/crucible-bots/bodylab/strollers.py): how they walk, stop and greet. Offline, on a made-up floor."""
import math
import random
import sys
import unittest
from pathlib import Path

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import navmesh
    import people
    import strollers
finally:
    sys.path.remove(str(BODYLAB))

DT = 1.0 / strollers.HZ


def somebody(kind, seed=1):
    return people.Player(people.Person(people.NAMES[kind][0], kind), random.Random(seed))


def live(who, secs, you=None, at=(0.0, 0.0, 0.0), wall=None, seed=2):
    """One of them on an endless floor: [(time, place, what was pressed)]."""
    rng = random.Random(seed)
    spot = lambda near, reach: (near[0] + rng.uniform(-10, 10), near[1] + rng.uniform(-10, 10), 0.0)
    s, out, now = strollers.Stroller(who, random.Random(seed), 0.0, spot), [], 0.0
    while now < secs:
        b = s.step(now, DT, at, you, [], lambda a, z: [z])
        x, y = at[0] + math.cos(b['yaw']) * b['push'] * 6 * DT, at[1] + math.sin(b['yaw']) * b['push'] * 6 * DT
        if wall is None or x < wall:
            at = (x, y, 0.0)
        out.append((now, at, b))
        now += DT
    return s, out


class Strollers(unittest.TestCase):
    def test_everybody_walks_and_everybody_stops(self):
        for kind in people.KINDS:
            s, out = live(somebody(kind), 240)
            self.assertGreater(s.walked, 10, kind)
            self.assertTrue(any(b['push'] == 0 for _, _, b in out[200:]), kind)

    def test_a_sweat_gets_about_more_than_a_casual(self):
        far = lambda kind: sum(live(somebody(kind, n), 300, seed=n)[0].walked for n in range(6))
        self.assertGreater(far('sweat'), 1.5 * far('casual'))

    def test_they_turn_to_you_after_a_moment_and_then_go_on(self):
        you = (3.0, 0.0, 0.0)                       # as when they are added: you stand right beside them
        for kind in people.KINDS:
            who = somebody(kind)
            s = strollers.Stroller(who, random.Random(4), 0.0, lambda near, reach: (0.0, 30.0, 0.0))
            s.until = 4.0
            early = s.step(0.0, DT, (0.0, 0.0, 0.0), you, [], lambda a, z: [z])
            self.assertEqual(early['push'], 0.0)
            self.assertGreater(s.greet[0], 0.1, 'nobody sees you at once')
            at, now, looked, left = (0.0, 0.0, 0.0), DT, False, False
            while now < 90 and not left:
                b = s.step(now, DT, at, you, [], lambda a, z: [z])
                looked = looked or (not s.path and abs(b['yaw']) < 0.05)
                left = b['push'] > 0
                now += DT
            self.assertTrue(looked and left, kind)

    def test_people_gather_where_people_meet(self):
        hubs, rng = [(40.0, 0.0, 0.0), (-40.0, 0.0, 0.0)], random.Random(6)
        spot = lambda near, reach: (near[0] + rng.uniform(-reach, reach) * 0.7, near[1] + rng.uniform(-reach, reach) * 0.7, 0.0)

        def close(hubs):
            s, at, now, n = strollers.Stroller(somebody('grinder'), random.Random(9), 0.0, spot, hubs), (0.0, 0.0, 0.0), 0.0, 0
            for _ in range(int(900 / DT)):
                b = s.step(now, DT, at, None, [], lambda a, z: [z])
                at, now = (at[0] + math.cos(b['yaw']) * b['push'] * 6 * DT, at[1] + math.sin(b['yaw']) * b['push'] * 6 * DT, 0.0), now + DT
                n += any(math.dist(at, h) < 8 for h in [(40.0, 0.0, 0.0), (-40.0, 0.0, 0.0)])
            return n * DT / 900
        self.assertGreater(close(hubs), 0.4)
        self.assertGreater(close(hubs), 2 * close([]))

    def test_nobody_runs_against_a_wall_for_long(self):
        s, out = live(somebody('grinder'), 300, wall=2.0)
        at_wall = longest = 0
        for (_, a, b), (_, c, _) in zip(out, out[1:]):
            at_wall = at_wall + 1 if b['push'] and a == c else 0
            longest = max(longest, at_wall)
        self.assertLess(longest * DT, 3 * strollers.STUCK_S + 1)

    def test_the_view_turns_no_faster_than_a_hand_does(self):
        _, out = live(somebody('sweat'), 60)
        for (_, _, a), (_, _, b) in zip(out, out[1:]):
            self.assertLessEqual(abs(strollers.wrap(b['yaw'] - a['yaw'])), strollers.TURN * DT + 1e-6)


class Errands(unittest.TestCase):
    """Strangers on patrol."""

    def patrol(self, kind, secs, you=lambda t: (0.0, 0.0, 0.0), stuck=False):
        rng = random.Random(5)
        spot = lambda near, reach: (near[0] + rng.uniform(-reach, reach) * 0.7, near[1] + rng.uniform(-reach, reach) * 0.7, 0.0)
        e, at, now, out = strollers.Errand(somebody(kind), random.Random(3), spot), (20.0, 0.0, 0.0), 1000.0, []
        for _ in range(int(secs / 0.5)):
            to = e.goal(now, at, you(now - 1000.0))
            if to and not stuck:
                d = math.dist(at[:2], to[:2])
                at = tuple(a + (b - a) * min(1.0, 3.0 / max(d, 0.01)) for a, b in zip(at, to))
            out.append((now, at, to))
            now += 0.5
        return out

    def test_they_get_about_and_stay_in_the_world_round_you(self):
        for kind in people.KINDS:
            out = self.patrol(kind, 300)
            self.assertGreater(len({to for _, _, to in out if to}), 4, kind)
            self.assertTrue(any(to is None for _, _, to in out), kind)
            self.assertLess(max(math.hypot(*at[:2]) for _, at, _ in out), strollers.Errand.AWAY + 5, kind)

    def test_when_you_go_far_they_turn_up_there_too(self):
        you = lambda t: (0.0, 0.0, 0.0) if t < 60 else (400.0, 0.0, 0.0)
        out = self.patrol('casual', 200, you)
        self.assertLess(math.dist(out[-1][1][:2], (400.0, 0.0)), strollers.Errand.AWAY + 5)

    def test_what_cannot_be_reached_is_given_up(self):
        self.assertGreater(len({to for _, _, to in self.patrol('sweat', 200, stuck=True) if to}), 2)

    def test_nowhere_to_go(self):
        e = strollers.Errand(somebody('grinder'), random.Random(1), lambda near, reach: None)
        self.assertIsNone(e.goal(1.0, (0, 0, 0), (0, 0, 0)))
        self.assertIsNone(e.goal(2.0, (0, 0, 0), None))


class Floors(unittest.TestCase):
    def test_only_what_is_reached_on_foot(self):
        square = lambda x, z: [(x, 0, z), (x + 5, 0, z), (x + 5, 5, z), (x, 5, z)]
        tile = navmesh.Tile('t', square(0, 0) + square(5, 0) + square(1, -4) + square(12, 0), [(0, 1, 2, 3), (4, 5, 6, 7), (8, 9, 10, 11), (12, 13, 14, 15)])
        nm = navmesh.NavMesh([tile], bridge=4.0)
        self.assertTrue(any(nm.jump), 'the last one is a guess away')
        ground = strollers.Ground(nm, (1, 1, 0), random.Random(1))
        self.assertEqual([p[0] for p in ground.places], [2.5, 7.5])
        self.assertIsNone(ground.spot((100, 100, 0), 10))


if __name__ == '__main__':
    unittest.main()
