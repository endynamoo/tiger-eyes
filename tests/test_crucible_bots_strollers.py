# SPDX-License-Identifier: GPL-2.0-or-later
"""The Tower's people (lab/crucible-bots/bodylab/strollers.py): how they walk, stop and greet. Offline, on a made-up floor."""
import contextlib
import io
import json
import math
import os
import random
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import brain  # noqa: F401 (floorspot.py loads it when it needs it)
    import floorspot
    import matchbots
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
    spot = lambda near, reach: tuple(v + rng.uniform(-1, 1) * min(10, 0.7 * reach) for v in near[:2]) + (0.0,)
    where = you if callable(you) else lambda t: you
    s, out, now = strollers.Stroller(who, random.Random(seed), 0.0, spot), [], 0.0
    while now < secs:
        b = s.step(now, DT, at, where(now), [], lambda a, z: [z])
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
            self.assertLessEqual(early['push'], 0.35)
            self.assertGreater(s.greet[0], 0.1, 'nobody sees you at once')
            at, now, looked, left = (0.0, 0.0, 0.0), DT, False, False
            while now < 90 and not left:
                b = s.step(now, DT, at, you, [], lambda a, z: [z])
                looked = looked or (not s.path and abs(b['yaw']) < 0.05)
                left = b['push'] > 0.35             # (a large turn is walked, slowly)
                now += DT
            self.assertTrue(looked and left, kind)

    def test_your_crew_comes_after_you(self):
        """You stand, and after a minute you are forty metres on."""
        far = {}
        for crew in (True, False):
            who = somebody('sweat')
            who.crew = crew
            _, out = live(who, 180.0, you=lambda t: (0.0, 0.0, 0.0) if t < 60 else (40.0, 0.0, 0.0))
            far[crew] = [math.dist(at[:2], (0.0, 0.0) if t < 60 else (40.0, 0.0)) for t, at, _ in out if 10 < t < 60 or t > 75]
        self.assertLess(max(far[True]), strollers.CREW_FAR + 4.0)
        self.assertGreater(max(far[False]), strollers.CREW_FAR + 8.0, 'a sweat who is nobody of yours goes their own way')

    def test_a_turn_is_walked_and_nobody_spins_first(self):
        self.assertEqual(strollers.gait(0.2), 1.0)
        self.assertGreater(strollers.gait(0.8), strollers.gait(1.2))
        self.assertGreater(strollers.gait(math.pi), 0.0)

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
            self.assertLessEqual(abs(strollers.wrap(b['yaw'] - a['yaw'])), 2.3 * DT + 1e-6)

    def test_who_stands_about_does_not_scan(self):
        """Alone, or with somebody: seconds in which the view goes on turning while they stand are few."""
        for you in (None, (60.0, 0.0, 0.0), (3.0, 0.0, 0.0)):
            _, out = live(somebody('casual'), 240, you)
            stood = [abs(strollers.wrap(b['yaw'] - a['yaw'])) / DT for (_, p, a), (_, q, b) in zip(out, out[1:]) if p == q]
            self.assertGreater(len(stood), 1000)
            self.assertLess(sum(v > math.radians(12) for v in stood) / len(stood), 0.10, you)


class Edges(unittest.TestCase):
    """A turn is walked. That leads where nobody has asked the walking map, so there they look at the floor."""

    def goes(self, kind, seed, floor, path=None, secs=300.0, others=lambda now, at: [], yaw=0.0):
        """Where they were, step by step; without a path they only stand there."""
        s = strollers.Stroller(somebody(kind, seed), random.Random(seed), 0.0, lambda near, reach: None, floor=floor)
        at, now, out = (0.0, 0.0, 0.0), 0.0, []
        s.hop_t, s.moved = 1e9, (0.0, at)
        if path:
            s.path, s.gaze.yaw = list(path), yaw
        while now < secs and (s.path or not path):
            b = s.step(now, DT, at, None, others(now, at), lambda a, z: None)
            at = (at[0] + math.cos(b['yaw']) * b['push'] * 6 * DT, at[1] + math.sin(b['yaw']) * b['push'] * 6 * DT, 0.0)
            out.append(at)
            now += DT
        return out

    def test_who_stands_on_a_ledge_stays_on_it(self):
        ledge = lambda p: abs(p[0]) < 1.1 and abs(p[1]) < 1.1

        def round_about(now, at):
            """Somebody comes and stands beside them, every twenty seconds on another side."""
            a = 2.4 * int(now / 20)
            return [(at[0] + 2 * math.cos(a), at[1] + 2 * math.sin(a), 0.0)]
        off = 0
        for kind in people.KINDS:
            for seed in range(4):
                self.assertTrue(all(map(ledge, self.goes(kind, seed, ledge, others=round_about))), (kind, seed))
                off += not all(map(ledge, self.goes(kind, seed, None, others=round_about)))
        self.assertGreater(off, 8, 'without the floor they walk off it')

    def test_a_way_with_corners_on_a_narrow_bridge(self):
        bridge = lambda p: -1.2 < p[0] < 13.2 and abs(p[1]) < 1.2 or 10.8 < p[0] < 13.2 and -1.2 < p[1] < 13.2
        for kind in people.KINDS:
            for yaw in (0.0, 1.6, math.pi):                      # (how they stand when they set off)
                there = self.goes(kind, 1, bridge, [(12.0, 0.0, 0.0), (12.0, 12.0, 0.0)], 60.0, yaw=yaw)
                self.assertTrue(all(map(bridge, there)), (kind, yaw))
                self.assertLess(math.dist(there[-1], (12.0, 12.0, 0.0)), strollers.CLOSE + 0.1, 'and they get there')


class Fireteams(unittest.TestCase):
    """Strangers on patrol: in teams, each with a goal of its own."""

    def patrol(self, kinds, secs, you=lambda t: (0.0, 0.0, 0.0), stuck=False, foes=(), down=lambda i, t: False, seed=5, solid=lambda p: True):
        """Teams of these kinds ([['sweat', 'casual'], ...]) on an endless field: [(time, {bot: place}, [each team's goal])], and the teams."""
        rng, teams, at, out, errands, n = random.Random(seed), [], {}, [], {}, 3
        spot = lambda near, reach: (near[0] + rng.uniform(-reach, reach) * 0.7, near[1] + rng.uniform(-reach, reach) * 0.7, 0.0)
        for some in kinds:
            team = strollers.Fireteam({n + k: somebody(kind, n + k) for k, kind in enumerate(some)}, rng, spot, teams, lambda: foes, lambda some: next(filter(solid, some), None))
            for i in team.who:
                errands[i], at[i] = strollers.Errand(team, i), (rng.uniform(-30, 30), rng.uniform(-30, 30), 0.0)
            n += len(some)
        for k in range(int(secs / 0.5)):
            now = 1000.0 + 0.5 * k
            for i, e in errands.items():
                if down(i, now - 1000.0):
                    at[i] = None
                    continue
                at[i] = at[i] or e.back(now, you(now - 1000.0)) or (0.0, 0.0, 0.0)
                to = e.goal(now, at[i], you(now - 1000.0))
                if to and not stuck:
                    d = math.dist(at[i][:2], to[:2])
                    at[i] = tuple(a + (b - a) * min(1.0, 3.0 / max(d, 0.01)) for a, b in zip(at[i], to))
            out.append((now - 1000.0, dict(at), [t.to for t in teams]))
        return out, teams

    def test_a_team_stays_together_and_away_from_the_others(self):
        out, teams = self.patrol([['sweat', 'grinder', 'casual'], ['casual', 'sherpa'], ['grinder', 'grinder', 'grinder'], ['casual']], 400)
        inside, between = [], []
        for t, at, _ in out:
            if t > 90:
                for team in teams:
                    mine = [at[i] for i in team.who]
                    inside += [math.dist(a, b) for a in mine for b in mine if a is not b]
                    between += [math.dist(a, at[j]) for a in mine for other in teams if other is not team for j in other.who]
        self.assertLess(sum(d > 25 for d in inside) / len(inside), 0.05)
        self.assertLess(sum(d < 25 for d in between) / len(between), 0.10, 'they are not one crowd')
        self.assertGreater(sum(between) / len(between), 70)

    def test_each_has_goals_of_its_own_and_gets_about(self):
        out, teams = self.patrol([['sweat'], ['casual', 'casual'], ['sherpa', 'grinder']], 400)
        for k, team in enumerate(teams):
            self.assertGreater(len({goals[k] for *_, goals in out if goals[k]}), 4)
            self.assertTrue(any(goals[k] is None for *_, goals in out), 'they stay somewhere too')
        self.assertGreater(max(math.hypot(*p[:2]) for _, at, _ in out for p in at.values()), 150, 'the world is theirs')

    def test_two_teams_do_not_hunt_the_same_enemies(self):
        camps = ((90.0, 0.0, 0.0), (-90.0, 0.0, 0.0))
        out, teams = self.patrol([['sweat', 'sweat'], ['sweat']], 300, foes=camps)
        self.assertEqual({team.why for team in teams} & {'hunts'}, {'hunts'})
        same = [a and b and math.dist(a, b) < 30 for *_, (a, b) in out]
        self.assertLess(sum(map(bool, same)) / len(same), 0.05)
        self.assertTrue(any(a and math.dist(a, c) < 25 for *_, (a, _) in out for c in camps))

    def test_who_comes_back_comes_back_to_their_own_and_somebody_else_leads_meanwhile(self):
        out, (team, _) = self.patrol([['sweat', 'casual'], ['grinder']], 200, down=lambda i, t: i == 3 and 60 < t < 75)
        goals = {g[0] for t, _, g in out if 64 < t < 75}
        self.assertTrue(goals, 'the other one goes on')
        t, at, _ = next(o for o in out if o[0] >= 75.5)
        self.assertLess(math.dist(at[3], at[4]), 8)

    def test_where_you_go_is_nothing_to_them(self):
        """You go far away: they do just what they would have done, and nearer than 35 m to you is no goal of theirs."""
        here, gone = (lambda t: (900.0, 900.0, 0.0)), (lambda t: (900.0, 900.0, 0.0) if t < 60 else (5000.0, 0.0, 0.0))
        self.assertEqual(self.patrol([['casual', 'sweat']], 300, here)[0], self.patrol([['casual', 'sweat']], 300, gone)[0])
        out, _ = self.patrol([['casual', 'sweat'], ['sherpa']], 400)
        near = [g and math.hypot(*g[:2]) < strollers.Fireteam.SHY for *_, goals in out for g in goals]
        self.assertLess(sum(map(bool, near)) / len(near), 0.05)

    def test_they_only_go_where_the_ground_is_loaded(self):
        out, _ = self.patrol([['sweat'], ['casual', 'grinder']], 400, solid=lambda p: abs(p[0]) < 120)
        self.assertTrue(all(abs(g[0]) < 120 for *_, goals in out for g in goals if g))

    def test_who_is_dead_with_all_their_own_comes_back_where_there_is_life(self):
        spot = lambda near, reach: (near[0] + 0.5 * reach, near[1], 0.0)
        for foes, you, where in (((), (0.0, 0.0, 0.0), None), (((10.0, 0.0, 0.0),), (40.0, 0.0, 0.0), None), (((200.0, 0.0, 0.0),), (0.0, 0.0, 0.0), 242.0)):
            team = strollers.Fireteam({3: somebody('casual')}, random.Random(1), spot, [], lambda: foes)
            got = strollers.Errand(team, 3).back(1.0, you)
            self.assertEqual(got and round(got[0]), where and round(where), (foes, you))
            team.goal(3, 2.0, (7.0, 7.0, 0.0), you)
            self.assertEqual(strollers.Errand(team, 4).back(3.0, you), (7.0, 7.0, 0.0), 'with one of their own up: to them')

    def test_what_cannot_be_reached_is_given_up(self):
        out, _ = self.patrol([['sweat']], 260, stuck=True)
        self.assertGreater(len({g[0] for *_, g in out if g[0]}), 2)

    def test_nowhere_to_go(self):
        team = strollers.Fireteam({3: somebody('grinder')}, random.Random(1), lambda near, reach: None, [])
        e = strollers.Errand(team, 3)
        self.assertIsNone(e.goal(1.0, (0, 0, 0), (0, 0, 0)))
        self.assertIsNone(e.goal(9.0, (0, 0, 0), None))

    def test_teams_of_one_to_three_who_stand_near_each_other(self):
        at = {i: (100.0 * (i // 3), float(i), 0.0) for i in range(3, 12)}
        sizes = set()
        for seed in range(40):
            teams = strollers.fireteams(range(3, 12), random.Random(seed), at)
            self.assertEqual(sorted(i for t in teams for i in t), list(range(3, 12)))
            sizes |= {len(t) for t in teams}
        self.assertEqual(sizes, {1, 2, 3})
        self.assertGreater(len(strollers.fireteams(range(3, 12), random.Random(1), at)), 2)


class Floors(unittest.TestCase):
    def test_only_what_is_reached_on_foot(self):
        square = lambda x, z: [(x, 0, z), (x + 5, 0, z), (x + 5, 5, z), (x, 5, z)]
        tile = navmesh.Tile('t', square(0, 0) + square(5, 0) + square(1, -4) + square(12, 0), [(0, 1, 2, 3), (4, 5, 6, 7), (8, 9, 10, 11), (12, 13, 14, 15)])
        nm = navmesh.NavMesh([tile], bridge=4.0)
        self.assertTrue(any(nm.jump), 'the last one is a guess away')
        ground = strollers.Ground(nm, (1, 1, 0), random.Random(1))
        self.assertTrue(ground.floor((1, 1, 0.2)))
        self.assertFalse(ground.floor((-3, -3, 0)))
        self.assertEqual([p[0] for p in ground.places], [2.5, 7.5])
        self.assertIsNone(ground.spot((100, 100, 0), 10))


class TheRun(unittest.TestCase):
    """strollers.main in a made-up game, on a clock that does not wait."""

    def run_it(self, secs, gone, state=lambda now: 'activity:in_world'):
        """{who: when they were last told to walk}, and what was said. gone(i, now): has that one just died?"""
        import actions
        now, last = [1000.0], {}

        def pose(game, i):
            if gone(i, now[0] - 1000.0):
                raise OSError('stale object handle')
            return [2.0 + 3 * i, 5.0, 0.0], [0.0, 0.0, 0.0, 1.0]

        class Hook:
            data, p, hand = 0, mock.Mock(), None

            def __init__(self, game, index):
                pass

            def set(self, i, words):
                last[i] = now[0] - 1000.0

            def install(self):
                pass
            off = uninstall = install
        verts, polys = [], []
        for x in range(0, 60, 4):
            for y in range(0, 12, 4):
                polys.append(tuple(range(len(verts), len(verts) + 4)))
                verts += [(x, y, 0.0), (x + 4, y, 0.0), (x + 4, y + 4, 0.0), (x, y + 4, 0.0)]
        nm = navmesh.NavMesh([navmesh.Tile('t', verts, polys)])
        clock = types.SimpleNamespace(time=lambda: now[0], sleep=lambda s: now.__setitem__(0, now[0] + max(s, 0.001)), strftime=lambda form: '')
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()) as said, mock.patch.object(strollers, 'time', clock), \
                mock.patch.dict(sys.modules, lab=types.SimpleNamespace(Game=lambda: None)), mock.patch.object(sys, 'path', list(sys.path)), \
                mock.patch.dict(os.environ, CB_MAP_KEY='x'), mock.patch.object(people, 'home', return_value=os.path.join(tmp, 'people.json')), \
                mock.patch.object(actions, 'pose', pose), mock.patch.object(actions, 'Actions', Hook), \
                mock.patch.object(brain, 'game_nav', return_value=types.SimpleNamespace(nm=nm)), \
                mock.patch.object(brain, '_game_log', side_effect=lambda: (state(now[0] - 1000.0), 'x', 1)):
            self.assertEqual(strollers.main(secs, 4), 0)
        return last, said.getvalue()

    def test_when_one_of_them_dies_the_others_go_on(self):
        last, _ = self.run_it(20.0, lambda i, now: i == 2 and now > 3.0)
        self.assertLess(last[2], 3.1)
        for i in (1, 3, 4):
            self.assertGreater(last[i], 19.0)

    def test_when_you_die_for_a_moment_too(self):
        last, _ = self.run_it(20.0, lambda i, now: i == 0 and 3.0 < now < 7.0)
        self.assertGreater(min(last.values()), 19.0)

    def test_when_the_game_is_closed_they_stop(self):
        last, said = self.run_it(60.0, lambda i, now: now > 3.0)
        self.assertLess(max(last.values()), 3.1)
        self.assertIn('you left', said)


class WhereTheyArePut(unittest.TestCase):
    """floorspot.about on a map of a few fields, ten metres apart and joined by a strip."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        home = mock.patch.dict(os.environ, LOCALAPPDATA=tmp.name)          # (a map that was built is kept there)
        home.start()
        self.addCleanup(home.stop)
        for module in (floorspot, matchbots):
            patched = mock.patch.object(module, 'HERE', tmp.name)
            patched.start()
            self.addCleanup(patched.stop)

    def fields(self, n):
        verts = [(x, y, 0) for k in range(n + 1) for x in (10 * k,) for y in (0, 10)]
        polys = [(2 * k, 2 * k + 2, 2 * k + 3, 2 * k + 1) for k in range(n)]
        (self.tmp / 'navmesh-w.json').write_text(json.dumps({'tiles': [{'tag': '1', 'layers': [{'verts': verts, 'polys': polys}]}], 'bridge': 0}), encoding='utf-8')
        return lambda p: 0 <= p[0] <= 10 * n and 0 <= p[1] <= 10

    def test_on_the_map_even_when_there_are_fewer_places_than_people(self):
        for n in (2, 4, 12):
            on = self.fields(n)
            for me in ((5.0, 5.0, 0.0), (-9.0, 5.0, 0.0)):               # on it, and on a ledge beside it
                put = floorspot.about(me, 11, 2, 'w')
                self.assertEqual(len(put), 11)
                self.assertTrue(all(map(on, put)), (n, me, put))

    def test_two_of_them_come_with_you(self):
        self.fields(12)
        near = [math.dist(p[:2], (5, 5)) < 6 for p in floorspot.about((5.0, 5.0, 0.0), 11, 2, 'w')]
        self.assertEqual(near[:2], [True, True])
        self.assertFalse(any(near[2:]))
        off = floorspot.about((-9.0, 5.0, 0.0), 11, 2, 'w')
        self.assertEqual([p[0] for p in off[:2]], [5.0, 15.0], 'from the ledge: the nearest there are')

    def social(self, **env):
        ran = []
        with contextlib.redirect_stdout(io.StringIO()), mock.patch.dict(os.environ, env), mock.patch.object(matchbots, 'ensure_mesh'), \
                mock.patch.object(matchbots, 'end_leftovers'), mock.patch.object(matchbots, 'brains_running', return_value=False), mock.patch.object(matchbots, 'invite'), \
                mock.patch.object(matchbots, 'say', ran.append), mock.patch.object(matchbots, 'py', side_effect=lambda *a, **k: (ran.append(a), (0, 'x'))[1]):
            matchbots.one_social('w', 'Tower')
        return ran

    def test_no_more_strangers_than_asked_for(self):
        for most, with_you, strangers in ((None, 2, 9), ('1', 1, 0), ('4', 2, 2), ('30', 2, 9), ('0', 0, 0)):
            with mock.patch.dict(os.environ, {} if most is None else {'CB_MAX_BOTS': most}):
                self.assertEqual(matchbots.strangers_for({}, with_you), strangers, (most, with_you))
        self.assertEqual(matchbots.strangers_for({'patrol_strangers': 20}, 2), 9, 'brainsrun.py plays eleven')

    def test_without_a_map_nobody_comes(self):
        self.assertFalse([a for a in self.social() if isinstance(a, tuple)])
        self.fields(3)
        self.assertEqual([a[-1] for a in self.social(CB_MAX_BOTS='4') if isinstance(a, tuple)], ['bots:4', '4'])


if __name__ == '__main__':
    unittest.main()
