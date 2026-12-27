# SPDX-License-Identifier: GPL-2.0-or-later
"""What the bots make of where they are and what they want (lab/crucible-bots/bodylab/scene.py and mind.py), how brain.py and strollers.py follow it, and that
nothing changes without CB_MIND=1. Offline: made-up rooms, and the mock world of mindsim.py, which is no model of the game."""
import json
import math
import os
import random
import subprocess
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
    import mind
    import navmesh
    import people
    import scene
    import session
    import strollers
finally:
    sys.path.remove(str(BODYLAB))

STEP = scene.EVERY


def floor(*rooms, size=2.0):
    """A walking map of rectangles (x0, y0, x1, y1), in squares. Where two touch one can walk through."""
    verts, polys, at = [], [], {}

    def corner(x, y):
        if (x, y) not in at:
            at[(x, y)] = len(verts)
            verts.append((float(x), float(y), 0.0))
        return at[(x, y)]
    squares = {(x * size, y * size) for x0, y0, x1, y1 in rooms for x in range(int(x0 // size), int(x1 // size)) for y in range(int(y0 // size), int(y1 // size))}
    for x, y in sorted(squares):
        polys.append((corner(x, y), corner(x + size, y), corner(x + size, y + size), corner(x, y + size)))
    return scene.Floor(navmesh.NavMesh([navmesh.Tile('floor', verts, polys)], bridge=0))


def person(kind, crew=True, seed=1, **traits):
    p = people.Person(people.NAMES[kind][seed], kind)
    p.__dict__.update(traits)
    return people.Player(p, random.Random(seed), crew=crew)


class World:
    """You, some bots and enemies, and the time that goes by."""

    def __init__(self, bots=2, kinds=(), rooms=None, kind='strike', crew=True, **more):
        self.now, self.at = 100.0, {0: (0.0, 0.0, 0.0), **{i: (-3.0, 1.5 * i, 0.0) for i in range(1, bots + 1)}}
        self.foes, self.more, self.said = {}, {}, []
        self.who = {i: person(k, crew, i) for i, k in enumerate(kinds, 1)}
        self.mind = mind.of(scene.Where(kind, 'a place', 'world'), floor(*rooms) if rooms else None, self.who, self.said.append, **more)
        self.scene, self.jobs = self.mind.scene, {}

    def pack(self, x, y, n=3, first=0, **more):
        for k in range(n):
            self.foes[('e', first + k)] = {'pos': (x + 3.0 * (k % 3), y + 3.0 * (k // 3), 0.0), **more}
        return [('e', first + k) for k in range(n)]

    def sees(self, i, enemies, yes=True):
        self.more.setdefault('sees', {}).setdefault(i, {}).update({e: (int(yes), 1e9) for e in enemies})

    def live(self, secs, you=None, fired=False, follow=False):
        """you: where you are going, at 5 m/s. follow: the bots stand where they want to be at once."""
        end, goals = self.now + secs, {}
        while self.now < end - 1e-6:
            self.now += STEP
            if you is not None and self.at[0]:
                d = math.dist(self.at[0][:2], you)
                k = min(1.0, 5.0 * STEP / d) if d else 0.0
                self.at[0] = (*(self.at[0][n] + (you[n] - self.at[0][n]) * k for n in (0, 1)), 0.0)
            more = {**self.more, 'sees': {i: {e: (v[0], self.now) for e, v in by.items() if e in self.foes} for i, by in self.more.get('sees', {}).items()}}
            if fired:
                more['fired'] = self.now
            self.scene.renew(self.now, scene.Look(dict(self.at), self.foes, **more))
            goals = self.mind.tick(self.now, **self.jobs)
            if follow:
                self.at.update({i: tuple(g.at) for i, g in goals.items() if g.at})
        return goals


class Picture(unittest.TestCase):
    def test_what_you_are_doing(self):
        w = World(0)
        w.live(3.0)
        self.assertEqual(w.scene.you.doing, 'waiting')
        w.live(4.0, you=(60, 0))
        self.assertEqual(w.scene.you.doing, 'going')
        self.assertAlmostEqual(w.scene.you.heading, 0.0, delta=0.05)
        self.assertAlmostEqual(w.scene.you.speed, 5.0, delta=1.5)
        since = w.now
        w.live(5.0)
        self.assertEqual(w.scene.you.doing, 'waiting')
        self.assertLess(w.scene.you.since - since, 3.5)
        w.at[0], w.more['down'] = None, (20.0, 0.0, 0.0)
        w.live(STEP)
        self.assertEqual(w.scene.you.doing, 'down', 'at once')
        self.assertEqual(w.scene.you.at, (20.0, 0.0, 0.0))

    def test_to_and_fro_is_looking_for_something(self):
        w = World(0)
        for k in range(8):
            w.live(2.0, you=(8 * (k % 2), 0))
        self.assertEqual(w.scene.you.doing, 'looking')

    def test_what_you_are_doing_does_not_flicker(self):
        w, seen = World(0), []
        for k in range(24):                                  # a step now and then is no walk
            w.live(0.5, you=(0.8 * (k % 2), 0))
            seen.append(w.scene.you.doing)
        self.assertEqual(set(seen[4:]), {'waiting'})

    def test_at_a_counter_and_at_a_console(self):
        for more, doing in (({'shops': [(2.0, 0.0, 0.0)]}, 'shopping'), ({'hands': True}, 'using')):
            w = World(0)
            w.more = more
            w.live(3.0)
            self.assertEqual(w.scene.you.doing, doing)

    def test_enemies_who_stand_together_are_one_pack_and_stay_the_same_one(self):
        w = World(0)
        a, b = w.pack(30, 0, 4), w.pack(60, 0, 3, 10)
        w.live(STEP)
        self.assertEqual([len(p) for p in w.scene.packs], [4, 3], 'the nearest first')
        keys = [p.key for p in w.scene.packs]
        for e in a[:2]:
            del w.foes[e]
        for e in b:
            w.foes[e]['pos'] = (20.0, w.foes[e]['pos'][1] - 20.0, 0.0)              # they come nearer than the others
        w.live(STEP)
        self.assertEqual({p.key: len(p) for p in w.scene.packs}, {keys[0]: 2, keys[1]: 3})
        self.assertEqual(w.scene.packs[0].key, keys[1])

    def test_a_pack_sleeps_until_it_can_know(self):
        w = World(1)
        w.at[1] = (10.0, 0.0, 0.0)
        a = w.pack(30, 0)
        w.live(5.0)
        self.assertFalse(w.scene.packs[0].awake)
        w.sees(1, a[:1])
        w.live(1.0)
        self.assertFalse(w.scene.packs[0].awake, 'a glance is not enough')
        w.live(1.0)
        self.assertTrue(w.scene.packs[0].awake)
        self.assertEqual(w.scene.packs[0].seen_by, (1,))
        w.sees(1, a[:1], False)
        w.live(scene.CALM_S + 1.0)
        self.assertFalse(w.scene.packs[0].awake)
        for more in ({'struck': {a[1]: 0.0}}, {'hits': {1: (0.0, a[1], 0.2)}}):
            w.more = {k: {n: (w.now, *v[1:]) if isinstance(v, tuple) else w.now for n, v in some.items()} for k, some in more.items()}
            w.live(STEP)
            self.assertTrue(w.scene.packs[0].awake, more)
            w.more = {}
            w.live(scene.CALM_S + 1.0)

    def test_your_fight_is_with_those_you_can_see(self):
        w = World(0, rooms=[(-10, -10, 30, 10), (40, -10, 70, 10)])                 # a wall ten metres thick
        a = w.pack(16, 0)
        w.pack(50, 0, 3, 10)
        w.more['aims'] = 0.0
        w.live(2.0, fired=True)
        self.assertEqual((w.scene.you.doing, w.scene.pack(w.scene.you.fights).who[0]), ('fighting', a[0]))
        for e in a:
            del w.foes[e]
        w.live(STEP, fired=True)                            # your last shot; you look that way, and behind the wall there are others
        self.assertIsNone(w.scene.you.fights)

    def test_the_ways_on(self):
        rooms = [(-6, -6, 6, 6), (6, -2, 40, 2), (-2, 6, 2, 40), (-40, -2, -6, 2)]
        w = World(0, rooms=rooms)
        w.at[0] = (-30.0, 0.0, 0.0)
        w.live(8.0, you=(0, 0))
        ways = w.scene.ways
        self.assertEqual(len(ways), 3)
        self.assertEqual([round(v / 28) for way in ways if way.came for v in way.at[:2]], [-1, 0], 'the one you came by')
        for way in ways:
            self.assertLess(math.dist(way.door, (0, 0, 0)), scene.DOOR_M + 4.0)
        self.assertGreater(w.scene.ahead(12.0)[0], 4.0, 'straight on, not to the side')

    def test_a_recorded_walk_says_where_it_goes_on(self):
        w = World(0, road=[(3.0 * k, 0.0, 0.0) for k in range(5)] + [(12.0, 3.0 * k, 0.0) for k in range(1, 8)])
        w.at[0] = (11.0, 0.0, 0.0)
        w.live(STEP)
        self.assertEqual(w.scene.ahead(9.0), (12.0, 9.0, 0.0))

    def test_your_place_is_on_the_floor_while_you_hop(self):
        w = World(0, rooms=[(-10, -10, 10, 10)])
        w.at[0] = (0.0, 0.0, 2.4)
        w.live(STEP)
        self.assertEqual(w.scene.you.at[2], 0.0)

    def test_the_area_is_in_the_servers_log(self):
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / 'activity-host.log'
            log.write_bytes(b'INFO state: client is now in slice set 160 (hash 0x1, was None)\nINFO x\n')
            area = session.Area(str(log))
            self.assertEqual(area.read(0.0), 20)
            with log.open('ab') as f:
                f.write(b'\x1b[32mINFO\x1b[0m client targets slice set 9')
            self.assertEqual(area.read(3.0), 20, 'half a line')
            with log.open('ab') as f:
                f.write(b'6: region record 160 -> 96\n')
            self.assertEqual(area.read(4.0), 20, 'not looked at every time')
            self.assertEqual(area.read(6.0), 12)
        self.assertIsNone(session.Area(str(log)).read(0.0))


class WithYou(unittest.TestCase):
    def test_everybody_has_a_place_and_nobody_is_on_your_heels(self):
        w = World(4, ('sherpa', 'grinder', 'sweat', 'casual'))
        goals = w.live(6.0, you=(100, 0), follow=True)
        self.assertEqual({g.kind for g in goals.values()}, {'stay'})
        you, places = w.at[0], [g.at for g in goals.values()]
        for n, p in enumerate(places):
            self.assertGreater(math.dist(p, you), 2.0)
            self.assertLess(math.dist(p, you), 12.0)
            self.assertLess(p[0], you[0] + 3.0, 'nobody runs before you')
            self.assertTrue(all(math.dist(p, q) > 2.5 for q in places[:n]))
        self.assertTrue({p[1] > 1.0 for p in places} == {True, False}, 'on both sides')

    def test_in_a_corridor_they_come_after_you_on_your_own_way(self):
        w = World(3, rooms=[(-40, -1, 40, 1)])
        f = floor((-40, -1, 40, 1), size=1.0)
        w.scene.floor = f
        w.at.update({0: (-20.0, 0.0, 0.0), 1: (-23.0, 0.0, 0.0), 2: (-25.0, 0.0, 0.0), 3: (-27.0, 0.0, 0.0)})
        goals = w.live(5.0, you=(30, 0), follow=True)
        for g in goals.values():
            self.assertIsNotNone(f.on(g.at, 0.3), g.at)
            self.assertLess(g.at[0], w.at[0][0] + 1.0)
        xs = sorted(g.at[0] for g in goals.values())
        self.assertTrue(all(b - a > 1.0 for a, b in zip(xs, xs[1:])), xs)

    def test_while_you_stand_they_look_different_ways_and_stay(self):
        w = World(4, ('sherpa', 'grinder', 'sweat', 'casual'), rooms=[(-6, -6, 6, 6), (6, -2, 40, 2), (-2, 6, 2, 40)])
        goals = w.live(6.0, follow=True)
        self.assertEqual({g.kind for g in goals.values()}, {'guard'})
        looks = [g.look for g in goals.values()]
        for n, a in enumerate(looks):
            self.assertTrue(all(abs(scene.turn(a - b)) > 0.6 for b in looks[:n]), looks)
        self.assertTrue(any(abs(a) < 0.3 for a in looks) and any(abs(a - math.pi / 2) < 0.3 for a in looks), 'the two ways in are watched')
        places = {i: g.at for i, g in goals.items()}
        after = w.live(20.0, follow=True)
        self.assertEqual({i: g.at for i, g in after.items()}, places, 'and nobody wanders off')
        w.live(2.0, you=(2.0, 1.0))
        self.assertEqual({i: g.at for i, g in w.live(3.0).items()}, places, 'nor for a step of yours')

    def test_you_go_on_and_so_do_they(self):
        w = World(2)
        a = w.pack(25, 0)
        w.sees(1, a)
        w.live(3.0, fired=True)
        self.assertEqual({g.kind for g in w.mind.goals.values()}, {'clear'})
        w.live(8.0, you=(-60, 0))
        self.assertEqual({g.kind for g in w.mind.goals.values()}, {'stay'})
        self.assertIsNone(w.mind.foe(1, w.at[1], a[0]), 'far behind you one runs, and does not walk backwards shooting')

    def test_who_likes_to_go_ahead_does_and_your_crew_does_not(self):
        rooms = [(-20, -6, 6, 6), (6, -2, 60, 2)]
        for kind, crew, goal in (('sweat', False, 'ahead'), ('sweat', True, 'stay'), ('sherpa', False, 'stay')):
            w = World(1, (kind,), rooms=rooms, crew=crew)
            w.at[0] = (-18.0, 0.0, 0.0)
            goals = w.live(3.5, you=(0, 0))
            self.assertEqual(goals[1].kind, goal, (kind, crew))
        w = World(1, ('sweat',), rooms=rooms, crew=False)
        w.at[0] = (-18.0, 0.0, 0.0)
        w.pack(30, 0)
        self.assertEqual(w.live(3.5, you=(0, 0))[1].kind, 'stay', 'not up to enemies nobody has woken')


class Fighting(unittest.TestCase):
    def test_nobody_runs_into_a_pack_that_sleeps(self):
        w = World(2, ('sweat', 'sweat'))
        a = w.pack(40, 0)
        goals = w.live(4.0)
        self.assertEqual({g.kind for g in goals.values()}, {'guard'})
        self.assertIsNone(w.mind.foe(1, w.at[1], a[0]))
        w.more['spotted'] = {a[0]: w.now}
        w.live(2.0)
        self.assertTrue(w.scene.packs[0].known)
        self.assertNotIn('clear', {k for k, _ in w.mind.stand[1]}, 'that somebody has seen them raises nothing either')
        w.more['aims'] = 0.0
        goals = w.live(2.0, fired=True)
        self.assertEqual({(g.kind, g.pack) for g in goals.values()}, {('clear', w.scene.packs[0].key)}, 'you begin')
        self.assertLess(w.mind.foe(1, w.at[1], a[0]), 0.0)

    def test_they_fight_beside_you_and_not_through_you(self):
        w = World(2, ('sweat', 'casual'))
        w.at.update({1: (-6.0, 0.0, 0.0), 2: (-9.0, 0.0, 0.0)})                     # both right behind you
        a = w.pack(28, -1, 2)
        for i in (1, 2):
            w.sees(i, a)
        w.more['aims'] = 0.0
        goals = w.live(5.0, fired=True, follow=True)
        near = lambda p: min(math.dist(p[:2], w.foes[e]['pos'][:2]) for e in a)
        for g in goals.values():
            self.assertEqual(g.kind, 'clear')
            self.assertGreater(abs(g.at[1]), 1.8)
            self.assertGreaterEqual(near(g.at), mind.LEAST_M)
            self.assertLess(math.dist(g.at, w.at[0]), 16.0)
        self.assertGreater(math.dist(goals[1].at, goals[2].at), mind.CROWD)
        self.assertLess(near(goals[1].at), near(goals[2].at), 'the brave one stands nearer to them')

    def test_nobody_shoots_past_the_back_of_another_one(self):
        w = World(2, ('grinder', 'grinder'))
        w.at.update({0: (0.0, -7.0, 0.0), 1: (6.0, 0.0, 0.0), 2: (1.0, 0.0, 0.0)})
        a = w.pack(24, 0, 1)
        w.sees(1, a)
        w.sees(2, a)
        w.more['aims'] = 0.3
        goals = w.live(1.0, fired=True)
        self.assertGreater(abs(goals[2].at[1]), 1.5, 'he sees him, over the shoulder of the first')
        self.assertEqual(goals[1].at, w.at[1], 'who stands well stays')

    def test_a_place_without_a_view_is_left(self):
        w = World(1, ('grinder',))
        w.pack(28, 0, 2)
        w.more['aims'] = 0.0
        first = w.live(3.0, fired=True, follow=True)[1].at
        after = w.live(4.0, fired=True, follow=True)[1].at
        self.assertGreater(math.dist(first, after), mind.CROWD)

    def test_who_hits_you_from_close_by_is_fought_whatever_you_wanted(self):
        w = World(1)
        a = w.pack(40, 0, 1)
        w.live(3.0, you=(-30, 0), follow=True)
        self.assertIsNone(w.mind.foe(1, w.at[1], a[0]))
        w.more['hits'] = {1: (w.now, a[0], 0.1)}
        w.live(STEP, you=(-30, 0))
        self.assertLess(w.mind.foe(1, w.at[1], a[0]), 0.0)

    def test_you_are_down(self):
        w = World(2, ('sherpa', 'grinder'))
        a = w.pack(25, 0)
        w.sees(1, a)
        w.live(2.0, fired=True)
        w.at[0], w.more['down'], w.jobs = None, (0.0, 0.0, 0.0), {'helps': {1: 0}}
        goals = w.live(1.0)
        self.assertEqual((goals[1].kind, goals[2].kind), ('help', 'clear'), 'one comes, the other keeps them busy')
        w.foes.clear()
        w.sees(2, w.pack(-3, -3, 7, 20))                    # seven of them stand on you
        self.assertEqual(w.live(3.0)[1].kind, 'clear')

    def test_who_is_beside_you_already_goes_through_with_it(self):
        for away, goal in ((1.0, 'help'), (12.0, 'rest')):
            w = World(1, ('casual',))
            w.at.update({0: None, 1: (away, 0.0, 0.0)})
            w.more, w.jobs = {'down': (0.0, 0.0, 0.0), 'hits': {1: (100.0, ('e', 5), 0.6)}}, {'helps': {1: 0}, 'broken': (1,)}
            self.assertEqual(w.live(2.0)[1].kind, goal)

    def test_a_lost_fight_is_left_together_and_taken_up_again(self):
        rooms = [(-60, -10, 60, 10)]
        w = World(3, ('grinder', 'casual', 'sherpa'), rooms=rooms)
        w.at[0] = (-40.0, 0.0, 0.0)
        w.live(9.0, you=(0, 0), follow=True)
        a = w.pack(20, -6, 12)
        for i in (1, 2, 3):
            w.sees(i, a)
        w.live(3.0, fired=True)
        self.assertEqual({g.kind for g in w.mind.goals.values()}, {'clear'})
        w.at[3] = None
        w.more['hits'] = {i: (w.now, None, 0.5) for i in (1, 2)}
        goals = w.live(3.0, fired=True)
        self.assertEqual({g.kind for g in goals.values()}, {'back'})
        self.assertLess(math.dist(goals[1].at, goals[2].at), 5.0)
        self.assertTrue(all(g.at[0] < w.at[0][0] for g in goals.values()), 'the way you came')
        w.more['hits'] = {}
        self.assertEqual({g.kind for g in w.live(3.0, fired=True).values()}, {'clear'}, 'they have recovered')

    def test_a_stranger_has_errands_and_fights_what_he_meets(self):
        w = World(1, ('grinder',), crew=False, kind='patrol', errands={1: lambda now, me, you: (50.0, 50.0, 0.0)})
        w.more['strangers'] = (1,)
        self.assertEqual((w.live(2.0)[1].kind, w.mind.goals[1].at), ('visit', (50.0, 50.0, 0.0)))
        w.at[1] = (100.0, 0.0, 0.0)
        a = w.pack(115, 0, 2)
        self.assertEqual(w.live(2.0)[1].kind, 'clear', 'nobody has to begin for him')
        self.assertLess(w.mind.foe(1, w.at[1], a[0]), 0.0)


class Deciding(unittest.TestCase):
    def script(self, worths):
        """A bot with two goals, 'a' and 'b', that are worth what the script says, one pair for each look (None: nothing raises it): what it is at."""
        w, now, out = World(1, ('grinder',)), [None], []

        class Made(mind.Rule):
            def __init__(self, kind, n):
                self.kind, self.n, self.says = kind, n, f'does {kind}'

            def when(self, m, i, me):
                return [(None, 'said so')] if now[0][self.n] is not None else []

            def worth(self, m, i, me, g):
                return now[0][self.n]
        w.mind.rules.update({k: Made(k, n) for n, k in enumerate('ab')})
        for now[0] in worths:
            out.append(w.live(STEP)[1].kind)
        return w, out

    def test_nobody_flickers(self):
        w, out = self.script([(3.0, 3.0 + 0.1 * (-1) ** k) for k in range(80)])
        self.assertEqual(len(set(out)), 1)
        self.assertEqual(w.mind.changes, {1: 1})

    def test_what_matters_much_more_wins_at_once_and_what_matters_more_soon(self):
        self.assertEqual(self.script([(3.0, 1.0)] * 2 + [(3.0, 4.0)])[1], ['a', 'a', 'b'])
        out = self.script([(3.0, 1.0)] * 2 + [(3.0, 3.3)] * 10)[1]
        self.assertEqual((out[2], out[-1]), ('a', 'b'))

    def test_what_was_interrupted_is_taken_up_again(self):
        w, out = self.script([(3.0, None)] * 8 + [(3.0, 5.0)] * 8 + [(3.0, None)] * 8)
        self.assertEqual((out[7], out[8], out[-1]), ('a', 'b', 'a'))
        self.assertIn('; a waits after 2 s', w.said[-2])
        self.assertRegex(w.said[-1], r'again does a: .*; b over after 2 s')
        self.assertGreater(w.mind.goals[1].at_it(w.now), 3.0, 'the time before counts')

    def test_when_nothing_raises_it_any_more_it_is_over(self):
        w, out = self.script([(3.0, None)] * 4 + [(None, None)] * 2 + [(3.0, None)] * 2)
        self.assertEqual(out, ['a'] * 4 + ['stay' if k == 'stay' else k for k in out[4:6]] + ['a'] * 2)
        self.assertNotIn('a', out[4:6])
        self.assertNotIn('again', w.said[-1], 'a new one, not the old one')

    def test_every_change_is_one_line_with_the_reason(self):
        w = World(1, ('grinder',))
        w.live(1.0)
        w.live(10.0, you=(100, 0), follow=True)
        lines = [ln for ln in w.said if 'you go on' in ln or 'you are' in ln]
        self.assertEqual(len(w.said), w.mind.changes[1])
        self.assertIn(f'mind: {w.who[1].p.name} (bot 1) stays with you: ', lines[-1])
        self.assertRegex(lines[-1], r'\(\d\.\d\d, wait 0\.05\)')

    def test_a_skill_adds_goals_and_changes_worths(self):
        w = World(1)
        w.mind.skills.append(types.SimpleNamespace(weigh=lambda m, i, g: 5.0 if g.kind == 'wait' else g.worth))
        self.assertEqual(w.live(1.0)[1].kind, 'wait')

        class Dance(mind.Rule):
            kind, says = 'dance', 'dances'
            when = lambda self, m, i, me: [(None, 'why not')]
            worth = lambda self, m, i, me, g: 3.0
        m = mind.Mind(w.scene, say=w.said.append, skills=[types.SimpleNamespace(rules=[Dance()])])
        self.assertEqual(m.tick(w.now)[1].kind, 'dance')

    def test_nerve_care_and_near_weigh(self):
        w = World(0)
        y = w.scene.you
        w.live(3.0)
        p = scene.Pack(1)
        p.who, p.places, p.strong, p.awake = tuple(range(9)), {k: (20.0, k, 0.0) for k in range(9)}, 9.0, True
        me = scene.Person(1)
        me.at, me.near, y.fights = (0.0, 0.0, 0.0), 12.0, 1
        w.scene.packs, w.scene.people[1] = [p], me
        y.at = (0.0, 0.0, 0.0)

        def worth(kind, about=None, **traits):
            w.mind.nature, w.mind.helps = {1: mind.Nature(person('grinder', **traits), 0.0)}, {1: 0}
            return w.mind.rules[kind].worth(w.mind, 1, me, mind.Goal(kind, about, ''))
        self.assertGreater(worth('clear', 1, nerve=0.9), worth('clear', 1, nerve=0.1) + 0.1)
        self.assertGreater(worth('help', 0, care=0.9), worth('help', 0, care=0.1) + 0.2)
        self.assertGreater(worth('stay', near=0.98), worth('stay', near=0.80))

    def test_every_goal_says_what_it_is(self):
        for rule in mind.RULES:
            self.assertRegex(mind.__doc__, rf'\b{rule.kind}   *\S', rule)
            self.assertTrue(rule.says)
        self.assertEqual(len({r.kind for r in mind.RULES}), len(mind.RULES))


class Conditions(unittest.TestCase):
    """What raises a goal, and what ends it."""

    def quiet(self, bots=3, kinds=('casual', 'casual', 'grinder'), secs=0.0, **more):
        w = World(bots, kinds, rooms=[(-20, -20, 20, 20)], rng=random.Random(5), **more)
        w.live(4.0, follow=True)
        if secs:
            w.live(secs, follow=True)
        return w

    def test_enemies_nobody_has_seen_raise_nothing(self):
        w = World(2)
        a = w.pack(25, 0)
        for e in a:
            w.foes[e]['vel'] = (5.0, 0.0, 0.0)                   # (awake, they run about; but behind a wall)
        w.live(2.0)
        self.assertTrue(w.scene.packs[0].awake)
        self.assertFalse(w.scene.packs[0].known)
        self.assertNotIn('clear', {g.kind for g in w.mind.goals.values()})
        w.more['spotted'] = {a[0]: w.now}                        # one of us saw him: now everybody knows
        w.live(2.0)
        self.assertEqual({g.kind for g in w.mind.goals.values()}, {'clear'})
        w.live(scene.KNOWN_S + 1.0)
        self.assertNotIn('clear', {g.kind for g in w.mind.goals.values()})
        self.assertIn('clear nobody sees them any more', ' '.join(w.said))

    def test_a_fight_is_done_when_they_are(self):
        w = World(1)
        w.sees(1, w.pack(25, 0))
        w.live(3.0, fired=True)
        w.foes.clear()
        self.assertIn(w.live(STEP)[1].kind, ('stay', 'guard'))
        self.assertIn('; clear done after', w.said[-1])

    def test_a_fight_without_a_place_to_shoot_from_is_given_up(self):
        w = World(1)
        w.pack(25, 0, 2)
        w.more['aims'], kinds = 0.0, []
        for _ in range(40):
            kinds.append(w.live(1.0, fired=True, follow=True)[1].kind)
        self.assertIn('clear given up: no place to shoot at them from', ' '.join(w.said))
        self.assertIn('clear', kinds[kinds.index('stay'):] if 'stay' in kinds else kinds[kinds.index('guard'):], 'and tried again later')

    def test_hit_and_nobody_knows_from_where(self):
        w = World(1, ('grinder',))
        w.live(3.0, follow=True)
        was = w.at[1]
        w.more['hits'] = {1: (w.now, None, 0.2, 0.0)}            # out of the east
        goals = w.live(STEP)
        self.assertEqual(goals[1].kind, 'dodge')
        self.assertGreater(math.dist(goals[1].at, was), 5.0)
        self.assertGreater(abs(goals[1].at[1] - was[1]), abs(goals[1].at[0] - was[0]), 'to the side of where it came from')
        self.assertTrue(goals[1].hurry)
        self.assertNotEqual(w.live(4.0)[1].kind, 'dodge')
        self.assertIn('dodge done', w.said[-1])
        w.more['hits'] = {1: (w.now, ('e', 9), 0.2, 0.0)}
        self.assertNotEqual(w.live(STEP)[1].kind, 'dodge', 'by whom is known: that is a fight')

    def test_out_of_rounds_and_an_empty_magazine(self):
        w = World(1, ('grinder',))
        w.live(2.0)
        w.more['rounds'] = {1: (0.0, False)}
        self.assertEqual(w.live(1.0)[1].kind, 'rest')
        w.more['rounds'] = {1: (0.0, True)}
        self.assertNotEqual(w.live(1.0)[1].kind, 'rest', 'nobody is near: a reload needs no goal')
        self.assertIn('rest done', ' '.join(w.said))

    def test_when_nothing_happens_somebody_has_a_look_round_or_comes_over(self):
        w = self.quiet(5, ('casual',) * 4 + ('grinder',))
        self.assertEqual({g.kind for g in w.mind.goals.values()}, {'guard'})
        most, kinds, far, looks, was = 0, set(), 0.0, {}, {}
        for _ in range(int(220 / STEP)):
            goals = w.live(STEP, follow=True)
            for i, g in goals.items():
                if g.kind == 'look' and was.get(i) != 'look':
                    looks.setdefault(i, []).append(w.now)
            was = {i: g.kind for i, g in goals.items()}
            now = [g.kind for g in goals.values() if g.kind != 'guard']
            most, kinds = max(most, len(now)), kinds | set(now)
            far = max(far, *(math.dist(g.at, w.at[0]) for g in goals.values()))
        self.assertEqual(kinds, {'look', 'chat'})
        self.assertLessEqual(most, mind.AWAY)
        self.assertLess(far, 15.0, 'nobody wanders off')
        self.assertTrue(any(len(ts) > 1 for ts in looks.values()))
        self.assertTrue(all(b - a > mind.Look.rest for ts in looks.values() for a, b in zip(ts, ts[1:])), 'nor is one of them for ever on the way')
        said = ' '.join(w.said)
        self.assertIn('look done after', said)
        self.assertIn('chat done after', said)
        self.assertRegex(said, r'has a look round: nothing has happened for \d\d s')

    def test_they_come_back_from_that_when_something_happens(self):
        for what in ('you go on', 'enemies'):
            w = self.quiet(secs=20.0)
            while 'look' not in {g.kind for g in w.mind.goals.values()}:
                w.live(STEP)
                self.assertLess(w.now, 300.0)
            if what == 'enemies':
                w.sees(1, w.pack(18, 0))
                w.live(3.0)
            else:
                w.live(3.0, you=(19, 0))
            self.assertNotIn('look', {g.kind for g in w.mind.goals.values()}, what)

    def test_a_post_waits_for_who_is_away(self):
        w = self.quiet(secs=5.0)
        posts = w.mind.posts[2]
        while 'look' not in {g.kind for g in w.mind.goals.values()}:
            w.live(STEP, follow=True)
        w.live(1.0, follow=True)
        self.assertEqual(w.mind.posts[2], posts, 'the others stay where they were')

    def test_something_to_pick_up(self):
        w = self.quiet(2, ('grinder', 'grinder'))
        w.more['things'] = [{'at': (6.0, 6.0, 0.0), 'what': 'ammo'}]
        goals = w.live(1.0)
        self.assertEqual(sorted(g.kind for g in goals.values()), ['guard', 'take'], 'one goes')
        self.assertEqual(next(g.at for g in goals.values() if g.kind == 'take'), (6.0, 6.0, 0.0))
        w.more['things'] = []
        w.live(STEP)
        self.assertIn('take done', w.said[-1])
        w.more['things'] = [{'at': (6.0, 6.0, 0.0), 'what': 'ammo'}]
        w.live(12.0)
        self.assertIn('take given up: it cannot be got at', ' '.join(w.said))

    def test_in_a_fight_only_what_is_needed(self):
        w = self.quiet(1, ('grinder',))
        w.sees(1, w.pack(15, 0))
        w.more['things'] = [{'at': (6.0, 6.0, 0.0), 'what': 'ammo'}]
        w.live(3.0)
        self.assertNotIn(('take', (6, 6, 0)), w.mind.stand[1])
        w.more['rounds'] = {1: (0.1, True)}
        w.live(1.0)
        self.assertIn('needed', w.mind.stand[1]['take', (6, 6, 0)].why)

    def test_what_the_script_waits_for(self):
        w = self.quiet(2, ('grinder', 'grinder'))
        w.more['uses'], w.jobs = {1: (8.0, 0.0, 0.0)}, {'holds': (2,)}
        goals = w.live(1.0)
        self.assertEqual((goals[1].kind, goals[1].at, goals[2].kind, goals[2].at), ('use', (8.0, 0.0, 0.0), 'hold', None), 'where to hold says holds.py')
        w.more['uses'], w.jobs = {}, {}
        w.live(1.0)
        self.assertIn('use done', ' '.join(w.said))

    def test_a_group_the_script_waits_for_is_not_left_asleep(self):
        for wanted, kind in ((False, 'guard'), (True, 'clear')):
            w = World(1, ('sherpa',))
            a = w.pack(35, 0, wanted=wanted)
            w.more['spotted'] = {a[0]: 1e9}
            self.assertEqual(w.live(12.0)[1].kind, kind, wanted)

    def test_somebody_else_is_down(self):
        w = self.quiet(2, ('grinder', 'sherpa'))
        w.at[1], w.jobs = None, {'helps': {2: 1}}
        self.assertEqual(w.live(STEP)[2].kind, 'help')
        self.assertIn(w.who[1].p.name, w.mind.goals[2].why)


class Dangers(unittest.TestCase):
    """Somebody dies, and nobody has seen by what."""

    def world(self, bots=4, enemies=None):
        w = World(bots, rooms=[(-40, -40, 40, 40)])
        w.at.update({i: (10.0 + 6.0 * i, 0.0, 0.0) for i in range(1, bots + 1)})
        if enemies:
            w.pack(*enemies)
        w.live(3.0)
        return w

    def test_a_death_without_a_cause_makes_a_place_to_keep_away_from(self):
        w = self.world(2)
        w.at[1] = None
        w.live(2.0)
        d = w.scene.dangers[0]
        self.assertEqual(d.at, (16.0, 0.0, 0.0))
        self.assertIn('mind: danger at (16, 0, 0): somebody died there, and nobody saw by what', ' '.join(w.said), 'the others are told')
        w.at[2] = (18.0, 1.0, 0.0)
        goals = w.live(STEP)
        self.assertEqual(goals[2].kind, 'leave')
        self.assertGreater(math.dist(goals[2].at, d.at), d.r)
        w.at[2] = goals[2].at
        self.assertNotEqual(w.live(1.0)[2].kind, 'leave')
        self.assertIn('leave out of it', w.said[-1])

    def test_nobody_is_sent_there_any_more_and_the_way_goes_round(self):
        w = self.world(2)
        w.at[1] = None
        w.live(2.0)
        d = w.scene.dangers[0]
        w.at[1] = (0.0, 4.0, 0.0)
        for you in ((26, 0), (16, 0), (10, 0)):
            for _ in range(12):
                for g in w.live(STEP, you=you, follow=True).values():
                    self.assertFalse(d.holds(g.at), (you, g))
        w.at[1], w.at[2] = (30.0, 1.0, 0.0), (30.0, -1.0, 0.0)
        a, b = (g.at for g in w.live(STEP, you=(16, 0)).values())
        self.assertGreater(math.dist(a, b), 1.9, 'nor all to the same place at its edge')
        self.assertTrue(w.scene.crosses((0.0, 0.0, 0.0), (30.0, 0.0, 0.0)))
        self.assertFalse(w.scene.crosses((0.0, 20.0, 0.0), (30.0, 20.0, 0.0)))

    def test_who_stands_on_guard_beside_one_finds_a_place_of_their_own(self):
        w = self.world(4)
        w.scene.dangers.append(scene.Danger(99, (4.6, -1.0, 0.0), 8.0, w.now + 99.0, ''))          # (it leaves a third of the ring round you)
        w.at.update({i: (-4.0, 0.3 * i, 0.0) for i in range(1, 5)})
        goals = w.live(5.0, follow=True)
        self.assertEqual({g.kind for g in goals.values()}, {'guard'})
        places = [g.at for g in goals.values()]
        self.assertTrue(all(math.dist(a, b) > 1.7 for n, a in enumerate(places) for b in places[:n]), places)
        self.assertTrue(all(w.scene.danger(a) is None for a in places))

    def test_with_a_cause_it_is_none(self):
        def enemies_near(w):
            pass

        def hit_by_somebody(w):
            w.more['hits'] = {1: (w.now, ('e', 77), 0.6)}

        def fell(w):
            w.at[1] = (16.0, 0.0, -9.0)
        for name, enemies, before in (('enemies near', (20.0, 6.0), enemies_near), ('hit by somebody', None, hit_by_somebody), ('fell off an edge', None, fell)):
            w = self.world(2, enemies)
            before(w)
            w.live(STEP)
            w.at[1] = None
            w.live(2.0)
            self.assertEqual(w.scene.dangers, [], name)

    def test_when_all_of_them_are_gone_at_once_the_world_is(self):
        w = self.world(4)
        w.at.update({i: None for i in range(5)})
        w.live(3.0)
        self.assertEqual((w.scene.dangers, w.scene.fallen), ([], []))

    def test_one_blow_that_takes_several_sets_them_apart(self):
        w = self.world(4, (20.0, 12.0))                          # with enemies near: the blow is what is strange about it
        w.at.update({1: (10.0, 0.0, 0.0), 2: (13.0, 2.0, 0.0), 3: (11.0, 3.0, 0.0)})
        w.live(1.0)
        apart = lambda w: min(math.dist(a.at, b.at) for a in w.mind.goals.values() for b in w.mind.goals.values() if a is not b)
        for i in (1, 2, 3):
            w.at[i] = None
        w.live(2.0)
        d = w.scene.dangers[0]
        self.assertTrue(d.blow)
        self.assertIn('3 died there at once, unhurt until then', d.why)
        self.assertGreater(d.r, scene.WIDE_M)
        other = World(4)
        w.foes.clear()
        w.at.update({0: (-30.0, 0.0, 0.0), **{i: (-33.0, 2.0 * i, 0.0) for i in range(1, 5)}})
        for v in (w, other):
            v.live(6.0, you=(v.at[0][0], 28), follow=True)
        self.assertGreater(apart(w), 1.4 * apart(other))

    def test_a_second_death_makes_it_last_and_time_lets_it_go(self):
        w = self.world(3)
        w.at[1] = None
        w.live(2.0)
        r = w.scene.dangers[0].r
        w.at[2] = (20.0, 4.0, 0.0)
        w.live(STEP)
        w.at[2] = None
        w.live(2.0)
        self.assertEqual(len(w.scene.dangers), 1)
        self.assertGreater(w.scene.dangers[0].r, r)
        w.at[0] = (0.0, 30.0, 0.0)
        w.live(scene.ONCE_S + 5.0)
        self.assertEqual(len(w.scene.dangers), 1, 'two of them: that is no chance')
        w.live(scene.AGAIN_S)
        self.assertEqual(w.scene.dangers, [])

    def test_you_stand_there_and_nothing_happens(self):
        w = self.world(2)
        w.at[1] = None
        w.live(2.0)
        w.live(6.0, you=(16, 0))
        self.assertEqual(len(w.scene.dangers), 1, 'not at once')
        w.live(scene.STANDS_THERE_S)
        self.assertEqual(w.scene.dangers, [])
        self.assertIn('is open again: you stand there, and nothing happens', ' '.join(w.said))

    def test_hit_again_and_again_on_one_spot(self):
        w = self.world(1)
        for _ in range(4):
            w.more['hits'] = {1: (w.now + STEP, None, 0.2)}
            w.live(0.5)
        self.assertEqual(len(w.scene.dangers), 1, 'before anybody has died of it')

    def test_who_gets_you_up_in_there_goes_through_with_it(self):
        w = self.world(2)
        w.at[1] = None
        w.live(2.0)
        w.at.update({0: None, 2: (17.0, 0.0, 0.0)})
        w.more['down'], w.jobs = (16.0, 0.0, 0.0), {'helps': {2: 0}}
        self.assertEqual(w.live(1.0)[2].kind, 'help')


class InTheBrain(unittest.TestCase):
    """The hooks in brain.py, with one bot in a room."""

    def setUp(self):
        self.now, self.said = 1000.0, []
        nav = brain.GameNav.__new__(brain.GameNav)
        nav.nm = floor((-40, -20, 60, 20)).nm
        nav.NoRoute, nav.c, nav.areas, nav.let_down_done, nav.complete, nav.cells = navmesh.NoRoute, nav.nm.polys, {}, set(), True, {}
        for name, value in (('PVE', True), ('PVE_ONLY', True), ('FOLLOW', True), ('RAID', None), ('NAV', nav), ('COACH', None), ('OBJECTIVE', None), ('ENEMIES', {}), ('POSES', {}),
                            ('STRIKE_ROUTE', []), ('YOU_DOWN', {}), ('BOT_DOWN', {}), ('LEASH_M', None), ('HOLD_JOB', {'spots': {}, 'sig': None}), ('WHO', {}), ('ERRANDS', {}),
                            ('MIND', [None]), ('MIND_ON', True), ('MIND_ROAD', []), ('MAP_KEY', 'nowhere'), ('YOU_FIRED', [0.0]), ('P0_AIM', [None]), ('SPOTTED', {}), ('USE_JOB', {}),
                            ('interaction', lambda g, i: None), ('time', types.SimpleNamespace(time=lambda: self.now))):
            p = mock.patch.object(brain, name, value)
            p.start()
            self.addCleanup(p.stop)
        p = mock.patch.object(session.Area, 'read', lambda s, now: 7)
        p.start()
        self.addCleanup(p.stop)
        self.bot = brain.Brain(None, 1, None, {})
        self.bot.yaw = 0.0

    def start(self, kind='strike'):
        brain.mind_start(self.said.append, kind, 'a strike')
        return brain.MIND[0]

    def look(self, secs=3.0, you=(0.0, 0.0, 0.0), bot=(-4.0, 0.0, 0.0)):
        for _ in range(int(secs / STEP)):
            self.now += STEP + 0.01
            brain.POSES.update({0: you, 1: bot})
            brain.mind_tick([self.bot], self.now, self.said.append)
        return self.bot.goal

    def foe(self, k, x, y):
        brain.ENEMIES[('e', k)] = {'pos': [x, y, 0.0], 'type': 'pack', 'th': 0x5000 + k, 'bursts': False}

    def test_only_where_it_is_asked_for(self):
        for kind, on in (('strike', True), ('story', True), ('patrol', True), ('raid', False), ('arena', False), ('crucible', False), ('social', False)):
            self.assertEqual(self.start(kind) is not None, on, kind)
        for name, value in (('MIND_ON', False), ('RAID', types.SimpleNamespace(on=False)), ('PVE_ONLY', False), ('FOLLOW', False), ('LEASH_M', 30.0), ('STRIKE_ROUTE', [(0, 0, 0)])):
            with mock.patch.object(brain, name, value):
                self.assertIsNone(self.start(), name)

    def test_it_is_off_unless_somebody_turns_it_on(self):
        env = {k: v for k, v in os.environ.items() if k != 'CB_MIND'}
        for value, on in ((None, False), ('0', False), ('1', True)):
            out = subprocess.run([sys.executable, '-c', 'import brain; print(brain.MIND_ON)'], cwd=BODYLAB, env={**env, **({'CB_MIND': value} if value else {})},
                                 capture_output=True, text=True, check=True)
            self.assertEqual(out.stdout.strip(), str(on))

    def test_enemies_two_rooms_on_are_no_targets(self):
        self.foe(1, 55.0, 0.0)
        me = (-4.0, 0.0, 0.0)
        brain.SPOTTED[0, ('e', 1)] = self.now + 10.0
        self.assertEqual(self.bot.targets(me)[0][0], ('e', 1), 'without a goal: whoever there is, at any distance')
        self.start()
        self.look()
        self.assertIsNone(self.bot.targets(me)[0])
        self.foe(2, 5.0, 0.0)
        self.now += STEP
        self.bot.los_seen[('e', 2)] = (1, self.now)
        brain.SPOTTED[0, ('e', 2)] = self.now
        self.look(STEP)
        self.assertEqual(self.bot.targets(me)[0][0], ('e', 2), 'who stands before it is')

    def move(self, me, tgt=None):
        """The way it goes in the world."""
        fwd, side = self.bot.decide_state(tgt, me, 20.0 if tgt else 1e9, False, False, 1.0, 0.0, self.now)
        return (math.cos(self.bot.yaw) * fwd - math.sin(self.bot.yaw) * side, math.sin(self.bot.yaw) * fwd + math.cos(self.bot.yaw) * side)

    def test_it_goes_to_its_place_and_stands_there(self):
        self.start()
        me = (-15.0, 3.0, 0.0)
        goal = self.look(bot=me)
        self.assertEqual(goal.kind, 'stay')
        x, y = self.move(me)
        way = math.atan2(goal.at[1] - me[1], goal.at[0] - me[0])
        self.assertLess(abs(scene.turn(math.atan2(y, x) - way)), 0.3)
        self.assertEqual(self.bot.nav_goal(me), goal.at)
        there = tuple(goal.at)
        self.assertEqual(self.move(there), (0.0, 0.0))
        self.assertIsNone(self.bot.nav_goal(there))

    def test_a_fight_does_not_lead_it_out_of_its_place(self):
        self.start()
        self.foe(1, 30.0, 0.0)
        self.bot.los_seen[('e', 1)] = (1, self.now)
        goal = self.look()
        goal.at, goal.reach = (0.0, 5.0, 0.0), 4.0
        self.bot.los_seen[('e', 1)] = (1, self.now)
        tgt = (('e', 1), [30.0, 5.0, 0.0])
        with mock.patch.object(brain, 'slot_dps', lambda s, d, k: -d):          # (a gun that is better from nearer: it pushes)
            self.assertGreater(self.move((0.0, 5.0, 0.0), tgt)[0], 0.5)
            self.assertLess(self.move((3.0, 5.0, 0.0), tgt)[0], 0.01)

    def test_you_are_got_up_when_it_wants_to(self):
        brain.YOU_DOWN.update(pos=(0.0, 0.0, 0.0), since=self.now, reviver=1)
        self.assertTrue(self.bot.gets_you_up())
        self.bot.goal = mind.Goal('clear', 1, '')
        self.assertFalse(self.bot.gets_you_up())
        self.bot.goal = mind.Goal('help', 0, '')
        self.assertTrue(self.bot.gets_you_up())

    def test_who_recovers_before_it_comes_to_you_is_not_stuck(self):
        """It stood 3 m from you for a while; that was taken for as near as the walking map goes, and it held the use from there, too far off."""
        poses = {0: None, 1: (3.0, 0.0, 0.0)}
        for kind, walk in (('rest', False), ('help', True)):
            brain.YOU_DOWN.clear()
            brain.YOU_AT.update(last=(0.0, 0.0, 0.0), floor=(0.0, 0.0, 0.0), floor_t=self.now)
            self.bot.goal = mind.Goal(kind, None, '')
            with mock.patch.object(brain, 'BRAINS', [self.bot]):
                for _ in range(16):
                    self.now += 0.2
                    brain.you_down_update(self.now, poses, [1], self.said.append)
            self.assertEqual(bool(brain.YOU_DOWN.get('walk')), walk, kind)
        brain.YOU_AT.update(last=None, floor=None)

    def test_who_recovers_is_not_the_first_to_come(self):
        other = brain.Brain(None, 2, None, {})
        other.goal, self.bot.goal = mind.Goal('clear', 1, ''), mind.Goal('rest', None, '')
        brain.YOU_AT.update(last=(0.0, 0.0, 0.0), floor=(0.0, 0.0, 0.0), floor_t=self.now)
        with mock.patch.object(brain, 'BRAINS', [self.bot, other]):
            for _ in range(6):
                self.now += 0.2
                brain.you_down_update(self.now, {0: None, 1: (3.0, 0.0, 0.0), 2: (8.0, 0.0, 0.0)}, [1, 2], self.said.append)
        self.assertEqual(brain.YOU_DOWN['reviver'], 2)
        brain.YOU_AT.update(last=None, floor=None)

    def test_a_plate_and_a_revive_have_their_own_steps(self):
        self.start()
        self.look()
        self.assertIsNotNone(self.bot.minded())
        brain.HOLD_JOB['spots'] = {1: (5.0, 5.0, 0.0)}
        self.assertIsNone(self.bot.minded())
        self.assertEqual(self.look(STEP).kind, 'hold')
        self.assertEqual(self.bot.nav_goal((-4.0, 0.0, 0.0)), (5.0, 5.0, 0.0))

    def test_what_the_brains_read_is_in_the_picture(self):
        self.foe(1, 25.0, 0.0)
        brain.SPOTTED[0, ('e', 1)] = self.now
        brain.USE_JOB.update(bot=1, spot=(9.0, 9.0, 0.0))
        self.bot.dmg_taken, self.bot.full_health = [(self.now, 60.0)], 200.0
        self.bot.hurt_by, self.bot.mag_caps, self.bot._mag_prev = (('e', 1), self.now), {0: 30}, 3
        self.bot.ammo_seen = {0: (0, 0), 1: (0, 0)}
        self.bot.eyes.hit(self.now, (0.0, 0.0), (0.0, 9.0), 0.0)
        with mock.patch.object(brain, 'UNLIMITED', False), mock.patch.object(brain, 'wanted_types', lambda: {'pack'}):
            look = brain.mind_look([self.bot], self.now)
        self.assertEqual(look.hits[1][1], ('e', 1))
        self.assertAlmostEqual(look.hits[1][2], 0.3, delta=0.01)
        self.assertAlmostEqual(look.hits[1][3], math.pi / 2)
        self.assertEqual((look.rounds[1], look.uses, look.enemies[('e', 1)]['wanted']), ((0.1, False), {1: (9.0, 9.0, 0.0)}, True))
        brain.SPOTTED[2, ('e', 7)] = self.now
        self.assertEqual(brain.mind_look([self.bot], self.now).spotted, {('e', 1): self.now}, 'what another fireteam saw is not ours')

    def test_a_friend_who_plays_along_is_no_bot(self):
        self.start()
        brain.POSES[2] = (3.0, 3.0, 0.0)
        self.look()
        self.assertEqual(set(brain.MIND[0].goals), {1})

    def test_the_way_leads_round_a_danger(self):
        m = self.start()
        self.look()
        a, b = (-20.0, 0.0, 0.0), (20.0, 0.0, 0.0)
        self.assertIsNone(self.bot.nav_waypoint_to(a, b, self.now), 'straight on')
        m.scene.dangers.append(scene.Danger(1, (0.0, 0.0, 0.0), 6.0, self.now + 99.0, ''))
        self.now += 3.0
        self.assertIsNotNone(self.bot.nav_waypoint_to(a, b, self.now))
        way = brain.NAV.path(a, b)
        near = min(math.dist((p[0] + (q[0] - p[0]) * k / 20, p[1] + (q[1] - p[1]) * k / 20), (0.0, 0.0)) for p, q in zip(way, way[1:]) for k in range(21))
        self.assertGreater(near, 5.0)

    def test_out_of_a_danger_comes_before_cover(self):
        self.start()
        self.look()
        me = (-4.0, 0.0, 0.0)
        self.bot.dmg_taken, self.bot.full_health = [(self.now, 150.0)], 200.0
        self.foe(1, 20.0, 0.0)
        for kind, way in (('leave', math.pi / 2), ('stay', None)):
            self.bot.goal, self.bot.cover, self.bot.cover_t, self.bot.state = mind.Goal(kind, None, ''), (-9.0, 0.0, 0.0), self.now, 'disengage'
            self.bot.goal.at, self.bot.goal.reach = (-4.0, 10.0, 0.0), 1.0
            x, y = self.move(me)
            self.assertEqual(self.bot.state, 'disengage')
            (self.assertGreater if way else self.assertLess)(y, 0.7, kind)

    def test_when_it_goes_wrong_they_play_as_before(self):
        m = self.start()
        self.look()
        self.assertIsNotNone(self.bot.goal)
        with mock.patch.object(m, 'tick', side_effect=ValueError('no')):
            self.look()
        self.assertIsNone(self.bot.goal)
        self.assertEqual(sum('went wrong' in ln for ln in self.said), 3, 'and it says so, but not for ever')

    def test_the_view_of_who_stands_on_guard(self):
        self.start()
        goal = self.look()
        self.bot.eyes.yaw = self.bot.eyes.rest = 0.0
        goal.look, me = 1.2, tuple(goal.at)
        self.bot._aims, brain.POSES[0] = (False, False), None
        for _ in range(60):
            self.now += 0.05
            mv = {0x08: 0.0, 0x20: 0.0, 0x24: 0.0}
            self.bot.look_about(me, mv, 0, self.now)
        self.assertAlmostEqual(mv[0x08], 1.2, delta=0.15)


class InTheTower(unittest.TestCase):
    def test_your_crew_does_what_the_goal_says(self):
        s = strollers.Stroller(person('sweat'), random.Random(1), 0.0, lambda near, reach: (50.0, 50.0, 0.0))
        s.goal, at, now, you = mind.Goal('stay', None, ''), (0.0, 0.0, 0.0), 0.0, (10.0, 0.0, 0.0)
        s.goal.at = (8.0, 0.0, 0.0)
        places = []
        while now < 60.0:
            b = s.step(now, 0.05, at, you, [], lambda a, z: [z])
            at = (at[0] + math.cos(b['yaw']) * b['push'] * 0.25, at[1] + math.sin(b['yaw']) * b['push'] * 0.25, 0.0)
            places.append(at)
            now += 0.05
        self.assertLess(math.dist(places[120], (8.0, 0.0)[:2] + (0.0,)), 2.6)
        self.assertLess(max(math.dist(p, (8.0, 0.0, 0.0)) for p in places[120:]), 3.0, 'no errand of its own takes it away')

    def test_they_go_to_a_counter_when_you_stand_for_long_and_not_all_at_once(self):
        w = World(5, ('grinder', 'casual', 'sweat', 'sherpa', 'grinder'), kind='social')
        w.more['shops'] = [(2.0, 0.0, 0.0)]
        w.live(5.0, follow=True)
        self.assertNotIn('visit', {g.kind for g in w.mind.goals.values()})
        most = 0
        for _ in range(300):
            most = max(most, sum(g.kind == 'visit' for g in w.live(STEP, follow=True).values()))
        self.assertTrue(0 < most <= mind.AWAY, most)
        i = next(i for i, g in w.mind.goals.items() if g.kind == 'visit')
        w.mind.finish(i)
        self.assertEqual(w.live(STEP)[i].kind, 'guard', 'and is back when it is done')
        self.assertTrue(any(f'(bot {i})' in ln and '; visit done after' in ln for ln in w.said[-3:]), w.said[-3:])

    def test_a_visit_ends_with_the_counter(self):
        counter = {'at': (6.0, 0.0, 0.0), 'yaw': math.pi, 'angle': 1.0, 'reach': 2.0, 'terminal': False, 'vendor': 1, 'area': None, 'name': 'x'}
        stands = strollers.Stands([counter], lambda s: [(4.0, 0.0, 0.0)], random.Random(1))
        s = strollers.Stroller(person('sweat'), random.Random(1), 0.0, lambda near, reach: None, (), stands)
        done, at, now = [], (0.0, 0.0, 0.0), 0.0
        s.goal, s.done = mind.Goal('visit', None, ''), lambda: done.append(now)
        while now < 40.0 and not done:
            b = s.step(now, 0.05, at, (0.0, 1.0, 0.0), [], lambda a, z: [z])
            at = (at[0] + math.cos(b['yaw']) * b['push'] * 0.25, at[1] + math.sin(b['yaw']) * b['push'] * 0.25, 0.0)
            now += 0.05
        self.assertTrue(done)
        self.assertGreater(done[0], 3.0)
        self.assertLess(math.dist(at, (4.0, 0.0, 0.0)), 1.0)
        self.assertEqual(stands.at, {}, 'its place there is free again')


class Played(unittest.TestCase):
    def test_the_whole_thing_twice(self):
        """One run of mindsim.py as before and two with a mind, one of them with other hashes: the same result to the last digit, and the difference it is there for."""
        go = lambda m, seed: subprocess.Popen([sys.executable, str(BODYLAB / 'mindsim.py'), '--mind', str(m), '--bots', '3', '--foes', '1.5', '--json'], stdout=subprocess.PIPE,
                                              stderr=subprocess.PIPE, text=True, env={**os.environ, 'PYTHONHASHSEED': seed})
        runs = [go(0, '1'), go(1, '1'), go(1, '2')]
        said = [r.communicate(timeout=120) for r in runs]
        for (_, wrong), r in zip(said, runs):
            self.assertEqual(r.returncode, 0, wrong[-1500:])
        old, new, again = (json.loads(out) for out, _ in said)
        self.assertEqual(new, again)
        for r in (old, new):
            self.assertEqual((r['errors'], r['finished']), ({}, True))
        self.assertLess(new['far'], 0.7 * old['far'])
        self.assertLess(new['wander'], 0.3 * old['wander'])
        self.assertLess(new['targets'], 0.7 * old['targets'])
        self.assertLess(new['early'], old['early'])
        self.assertGreater(old['strayed'], 5.0)
        self.assertEqual(new['strayed'], 0.0, 'nobody goes into a room you walk past')
        self.assertEqual(new['got_up'], 1)
        self.assertLessEqual(new['lasered'], 3, 'what nobody sees kills on that spot every five seconds, for fifty')
        self.assertTrue(0.0 < new['goals'] < 12.0, new['goals'])


if __name__ == '__main__':
    unittest.main()
