# SPDX-License-Identifier: GPL-2.0-or-later
"""Where the bots look (lab/crucible-bots/bodylab/gaze.py): at something, and not round and round. Offline."""
import math
import os
import random
import sys
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import brain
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

    def test_in_a_crowd_they_do_not_look_from_one_to_the_next(self):
        g = self.gaze()
        out = watch(g, 60, lambda t: [gaze.Thing(k, place(-45 + 10 * k, 6)) for k in range(10)])
        self.assertLess(sum(s > 15 for *_, s in out) / len(out), 0.25)
        self.assertGreater(max(abs(v) for _, v, _ in out), 15, 'but now and then at somebody')

    def test_the_view_does_not_sway_with_the_walk(self):
        g, now, views = self.gaze(), 100.0, []
        for n in range(600):
            g.along(math.radians(13 * math.copysign(1, math.sin(n / 30))), DT)
            g.around(now, ME, [])
            views.append(math.degrees(g.turn(now, DT)))
            now += DT
        self.assertLess(max(map(abs, views)), 6)
        for deg in (40, 90):
            for _ in range(80):
                g.along(math.radians(deg), DT)
                g.around(now, ME, [])
                g.turn(now, DT)
                now += DT
            self.assertAlmostEqual(math.degrees(g.yaw), deg, delta=19)

    def test_you_are_somebody_too(self):
        """Player 0."""
        out = watch(self.gaze(), 6, lambda t: [gaze.Thing(0, place(30, 8))] if t < 3 else [])
        self.assertGreater(max(v for t, v, _ in out if t < 3), 25)
        self.assertLess(abs(out[-1][1]), 6)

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
            self.assertAlmostEqual([v for t, v, _ in out if t < 1.5][-1], deg, delta=6)
            self.assertLess(abs(out[-1][1]), 8.0, 'and when nothing more comes they are back')

    def test_a_turn_begins_and_ends_softly(self):
        g = self.gaze()
        out = watch(g, 4, lambda t: [gaze.Thing(1, place(100, 2), 2.5, (9.0, 9.0))])
        speeds = [s for *_, s in out]
        self.assertLess(speeds[0], 0.4 * max(speeds))
        self.assertLess(max(speeds), 135)
        self.assertLess(max(v for _, v, _ in out), 103, 'no swinging past it')

    def test_a_large_turn_is_walked(self):
        g = self.gaze()
        g.around(100.0, ME, [gaze.Thing(1, place(100, 2), 2.5)])
        self.assertGreater(g.steps(100.0), 0.0)
        g.around(100.0, ME, [])
        g = self.gaze()
        g.around(100.0, ME, [gaze.Thing(1, place(30, 6))])
        self.assertEqual(g.steps(100.0), 0.0, 'a glance is not')

    def test_a_hand_on_a_stick(self):
        """Half round to somebody behind them, and how long that takes; then the aim is held on who moves."""
        took = {}
        for skill in (0.0, 0.5, 1.0):
            g, now, fastest = self.gaze(), 0.0, 0.0
            while abs(gaze.wrap(math.radians(170) - g.yaw)) > math.radians(1):
                was = g.yaw
                g.aim(math.radians(170), 1 / 45, skill)
                fastest, now = max(fastest, abs(gaze.wrap(g.yaw - was)) * 45), now + 1 / 45
                self.assertLess(now, 3.0)
            took[skill] = now
            self.assertLess(math.degrees(fastest), 330)
            for k in range(90):                                       # he runs across, 40 degrees a second
                want = math.radians(170 + 40 * k / 45)
                g.aim(want, 1 / 45, skill)
                self.assertLess(abs(gaze.wrap(want - g.yaw)), math.radians(1.0))
        self.assertGreater(took[0.0], took[0.5])
        self.assertGreater(took[0.5], took[1.0])
        self.assertGreater(took[1.0], 0.55)
        self.assertLess(took[0.0], 1.8)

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


class InTheBrain(unittest.TestCase):
    """brain.Brain.look_about: the view turns, the walk goes on as it was."""

    def setUp(self):
        for name, value in (('POSES', {}), ('ENEMIES', {}), ('RAID', None), ('SC', {}), ('SPOTTED', {})):
            p = mock.patch.object(brain, name, value)
            p.start()
            self.addCleanup(p.stop)
        self.b = brain.Brain(None, 1, None, {})
        self.b.yaw, self.b._aims, self.b.eyes = 0.0, (False, False), gaze.Gaze(random.Random(1), 0.0)
        self.now = 100.0

    def walk(self, secs, yaw=0.0, push=1.0, side=0.0):
        """Steps with the same order to walk: [(view, direction it really walks, how fast, sprint)], in degrees."""
        out = []
        for _ in range(int(secs * 30)):
            mv = {0x08: yaw, 0x20: push, 0x24: side * self.b.strafe_sign, 0x38: 1}
            self.b.look_about(ME, mv, 0, self.now)
            f, s = mv[0x20], mv[0x24] * self.b.strafe_sign
            out.append((math.degrees(mv[0x08]), math.degrees(gaze.wrap(mv[0x08] + math.atan2(s, f))), math.hypot(f, s), mv[0x38]))
            self.now += 1 / 30
        return out

    def test_a_hit_from_behind_is_looked_at_while_it_walks_on(self):
        self.walk(1.0)
        self.b.hit_from(self.now, ME, place(160, 25))
        out = self.walk(1.5)
        self.assertGreater(max(v for v, *_ in out), 150)
        for _, way, fast, _ in out:
            self.assertAlmostEqual(way, 0.0, delta=0.01)
            self.assertAlmostEqual(fast, 1.0, places=6)
        self.assertEqual({sprint for v, *_, sprint in out if v > 60}, {0}, 'nobody sprints backwards')

    def test_without_anything_it_looks_where_it_goes(self):
        out = self.walk(30.0)
        self.assertLess(max(abs(v) for v, *_ in out), 6.0)

    def test_who_aims_turns_with_a_hand_too_and_walks_where_it_would(self):
        self.walk(1.0)
        self.b.hit_from(self.now, ME, place(160, 25))
        self.b._aims = (True, True)                                    # it sees whom it aims at: the hit has to wait
        out = self.walk(2.0, yaw=math.radians(-120))
        views = [v for v, *_ in out]
        self.assertLess(max(abs(gaze.wrap(math.radians(b - a))) for a, b in zip(views, views[1:])), 5.5 / 30, 'no snapping')
        self.assertAlmostEqual(views[-1], -120, delta=0.1)
        for _, way, *_ in out:
            self.assertAlmostEqual(abs(way), 120, delta=0.01)

    def test_in_a_raid_and_switched_off_too(self):
        for name, value in (('RAID', mock.Mock(on=True)), ('LOOK_ABOUT', False)):
            with mock.patch.object(brain, name, value):
                self.b.hit_from(self.now, ME, place(160, 25))
                self.assertEqual({v for v, *_ in self.walk(1.0)}, {0.0}, name)

    def test_the_switch_is_what_the_environment_says(self):
        self.assertIs(brain.LOOK_ABOUT, os.environ.get('CB_EYES', '1') != '0', 'no other thing of that name')

    def test_an_enemy_it_sees_is_looked_at_and_one_behind_a_wall_is_not(self):
        brain.ENEMIES['e'] = {'pos': place(60, 20)}
        for seen, least, most in ((1, 50, 70), (0, -6, 6)):
            self.b.eyes = gaze.Gaze(random.Random(1), 0.0)
            out = []
            for _ in range(60):
                self.b.los_seen['e'] = (seen, self.now)
                out += self.walk(1 / 30)
            self.assertTrue(least < max(out)[0] < most, (seen, max(out)))

    def test_with_a_hand_in_the_game_it_only_says_where_to(self):
        """hand.py turns the view, once per tick: a step gives the order and the spring, and the walk is written for the order."""
        hand = mock.Mock()
        hand.take.return_value, hand.view.return_value = True, 0.4
        self.b.act = mock.Mock(hand=hand)
        mv = {0x08: 2.0, 0x20: 1.0, 0x24: 0.0, 0x38: 1}
        self.b._aims = (True, True)
        self.b.look_about(ME, mv, 0, self.now)
        self.assertEqual((mv[0x08], mv[0x20]), (2.0, 1.0))
        self.assertEqual(hand.spring.call_args[0][:2], (1, gaze.Gaze.aiming(0.7)))
        self.assertEqual(self.b.eyes.yaw, 0.4, 'and it knows where it really looks')
        self.b._aims = (False, False)
        self.b.hit_from(self.now, ME, place(160, 25))
        mv = {0x08: 0.0, 0x20: 1.0, 0x24: 0.0, 0x38: 1}
        self.b.look_about(ME, mv, 0, self.now + 0.5)
        self.assertAlmostEqual(math.degrees(mv[0x08]), 160, places=3)
        self.assertEqual(hand.spring.call_args[0][1], gaze.SOFT['hit'])
        with mock.patch.object(brain, 'RAID', mock.Mock(on=True)):
            mv = {0x08: 1.0, 0x20: 1.0, 0x24: 0.0, 0x38: 1}
            self.b.look_about(ME, mv, 0, self.now + 1.0)
        self.assertEqual(mv[0x08], 1.0)
        hand.leave.assert_called_with(1)

    def whom(self, foes, secs=12.0):
        """Whom it is after, step by step; foes: {name: (place, in sight?)}. The game is asked about its target and one of the others by turns, as in play."""
        out = []
        with mock.patch.object(brain.time, 'time', lambda: self.now), mock.patch.object(self.b, 'careful', return_value=True), \
                mock.patch.multiple(brain, PVE=True, PVE_ONLY=True, LEASH_M=0, STRIKE_ROUTE=[], FOLLOW=False, name_of=lambda e: ''):
            for name, (at, _) in foes.items():
                brain.ENEMIES[('e', name)] = {'pos': list(at), 'pos_t': self.now, 'vel': (0, 0, 0), 'type': 1, 'body': 1, 'bursts': False}
            for _ in range(int(secs * 30)):
                was = self.b.target
                self.b.target = self.b.targets(ME)[0]
                if self.b.target and (was is None or was[0] != self.b.target[0]):
                    self.b.on_since = self.now
                out.append(self.b.target and self.b.target[0][1])
                on = self.b.target and self.b.target[0]
                others = sorted(e for e in brain.ENEMIES if e != on)
                for eid in [on] + others[_ % max(1, len(others)):][:1]:
                    if eid:
                        self.b.los_seen[eid] = (int(foes[eid[1]][1]), self.now)
                        if foes[eid[1]][1]:
                            brain.SPOTTED[0, eid] = self.now
                self.now += 1 / 30
        return out

    def test_behind_walls_it_does_not_go_from_one_to_the_next_and_back(self):
        brain.SPOTTED.update({(0, ('e', k)): 1e9 for k in 'abcd'})                     # (somebody has just seen them all)
        out = self.whom({'a': (place(0, 60), False), 'b': (place(80, 64), False), 'c': (place(-90, 66), False), 'd': (place(170, 68), False)})
        self.assertLessEqual(sum(a != b for a, b in zip(out, out[1:])), 6)

    def test_who_comes_in_sight_is_taken_at_once(self):
        foes = {'a': (place(0, 40), False), 'b': (place(80, 45), False)}
        self.whom(foes, 0.5)
        foes['b'] = (place(80, 45), True)
        self.assertEqual(self.whom(foes, 1.0)[-1], 'b')

    def test_nobody_hunts_whom_nobody_has_seen(self):
        far, below, near = place(0, 60), (1.0, 0.0, -6.0), place(40, 12)
        for at, seen, hunted in ((far, False, False), (below, False, False), (near, False, True), (far, True, True)):
            brain.ENEMIES.clear(), brain.SPOTTED.clear(), self.b.los_seen.clear()
            self.b.target = None
            self.assertEqual(self.whom({'a': (at, seen)}, 2.0)[-1], 'a' if hunted else None, (at, seen))
        self.assertIsNone(self.whom({'a': (far, False)}, 13.0)[-1], 'and after a while it is forgotten')
        self.b.hurt_by = (('e', 'a'), self.now)
        self.assertEqual(self.whom({'a': (far, False)}, 1.0)[-1], 'a', 'unless he shoots')

    def test_what_another_fireteam_has_seen_it_does_not_know(self):
        brain.ENEMIES[('e', 'a')] = {'pos': list(place(0, 60))}
        for mine, knows in ((2, True), (1, False)):
            with mock.patch.object(brain, 'FIRETEAM', {1: mine, 5: 2}), mock.patch.object(brain.time, 'time', lambda: self.now):
                brain.SPOTTED[2, ('e', 'a')] = self.now
                self.assertIs(self.b.knows_of(('e', 'a'), brain.ENEMIES[('e', 'a')], ME, 60.0), knows)

    def test_your_crew_does_not_leave_you_for_an_enemy(self):
        """You are 40 m behind it: one 60 m ahead of it is too far from you, unless he shoots at it; a stranger on patrol goes."""
        brain.POSES[0] = place(180, 40)
        foes = {'a': (place(0, 60), True)}
        self.assertIsNone(self.whom(foes, 1.0)[-1])
        self.b.hurt_by = (('e', 'a'), self.now)
        self.assertEqual(self.whom(foes, 1.0)[-1], 'a')
        self.b.hurt_by = None
        with mock.patch.object(brain, 'ERRANDS', {1: None}):
            self.assertEqual(self.whom(foes, 1.0)[-1], 'a')

    def test_enemies_make_camps(self):
        for k, at in enumerate(((0, 0), (3, 4), (80, 0), (84, 2), (-60, 5))):
            brain.ENEMIES[k] = {'pos': [*at, 0.0]}
        self.assertEqual(len(brain.camps()), 3)

    def test_a_hit_says_where_from(self):
        """By where the enemy is, or, not knowing that, by the side of the body it lies on."""
        self.b.hit_from = mock.Mock()
        with mock.patch.object(self.b, 'careful', return_value=True):
            brain.hit_taken(self.b, (1, 10.0, None, 'place'), 7, self.now, (0.0, 0.3, 1.0), ME)
            self.assertAlmostEqual(math.degrees(math.atan2(*self.b.hit_from.call_args[0][2][1::-1])), 90)
            brain.ENEMIES['e'] = {'pos': (-9.0, 0.0, 0.0), 'th': 7}
            brain.hit_taken(self.b, (1, 10.0, None, 'place'), 7, self.now, (0.0, 0.3, 1.0), ME)
            self.assertEqual(self.b.hit_from.call_args[0][2], (-9.0, 0.0, 0.0))


if __name__ == '__main__':
    unittest.main()
