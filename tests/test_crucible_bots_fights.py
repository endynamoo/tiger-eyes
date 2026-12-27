# SPDX-License-Identifier: GPL-2.0-or-later
"""How the crucible bots fight the game's own enemies on patrol without dying of it (lab/crucible-bots/bodylab/brain.py, Brain.careful),
and that nothing of it reaches the Crucible or a raid. Offline: made-up hits and places, and the mock fight of fightsim.py, which is no
model of the game. Nothing here shows that the game reports an enemy's hit on a bot; the bots count that themselves in a run."""
import json
import math
import struct
import subprocess
import sys
import types
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import brain
    import fightsim
finally:
    sys.path.remove(str(BODYLAB))

HANDLE = {0: 0x9000, 1: 0x9001, 2: 0x9002}              # player -> the handle of its body
FOE = 0x5007


def event(victim=0, attacker=0, at=(0.0, 0.0, 0.0), pools=(0.0, 0.0, 0.0, 0.0)):
    """A damage event as dmghook copies it: (as whole numbers, as floats)."""
    raw = bytearray(0x100)
    struct.pack_into('<3f', raw, 0x10, *at)
    struct.pack_into('<4f', raw, 0x30, *pools)            # health and shield before the hit, and what it took of each
    struct.pack_into('<2I', raw, 0x78, victim, attacker)
    return struct.unpack('<64I', raw), struct.unpack('<64f', raw)


class Setting(unittest.TestCase):
    """One bot (1, on your side) on patrol; enemies where a test puts them."""

    def setUp(self):
        self.now = 1000.0
        for name, value in (('PVE', True), ('PVE_ONLY', True), ('PVE_CARE', True), ('FOLLOW', True), ('RAID', None), ('NAV', None), ('COACH', None),
                            ('OBJECTIVE', None), ('ENEMIES', {}), ('POSES', {}), ('PVE_HITS', {}), ('STRIKE_ROUTE', []), ('YOU_DOWN', {}), ('BOT_DOWN', {}),
                            ('HOLD_JOB', {'spots': {}, 'sig': None}), ('time', types.SimpleNamespace(time=lambda: self.now))):
            p = mock.patch.object(brain, name, value)
            p.start()
            self.addCleanup(p.stop)
        self.bot = brain.Brain(None, 1, None, {})
        self.bot.yaw, self.bot.mag_cap, self.bot._mag_prev = 0.0, 30, 20
        self.me = (0.0, 0.0, 0.0)
        brain.POSES.update({0: (-30.0, 0.0, 0.0), 1: self.me})

    def foe(self, k, at, seen=None):
        brain.ENEMIES[('e', k)] = {'pos': [*at, 0.0], 'type': 'pack', 'th': 0x5000 + k}
        if seen is not None:
            self.bot.los_seen[('e', k)] = (int(seen), self.now)

    def crucible(self):
        return mock.patch.multiple(brain, PVE=False, PVE_ONLY=False, FOLLOW=False)

    def hit(self, damage, ago=0.0):
        self.bot.dmg_taken.append((self.now - ago, damage))

    def decide(self, k=7, hidden=False, secs=0.0):
        """The state it picks and the way it goes in the world, with enemy k as its target."""
        self.now += secs
        at = brain.ENEMIES[('e', k)]['pos'] if ('e', k) in brain.ENEMIES else [k, 0.0, 0.0]
        tgt = (('e', k), at) if ('e', k) in brain.ENEMIES else None
        fwd, side = self.bot.decide_state(tgt, self.me, math.dist(at[:2], self.me[:2]), hidden, False, 0.3, 0.0, self.now)
        c, s = math.cos(self.bot.yaw), math.sin(self.bot.yaw)
        return self.bot.state, (c * fwd - s * side, s * fwd + c * side)


class OwnSide(Setting):
    def test_their_blasts_spare_their_own_where_no_players_are_fought(self):
        for wish, only_enemies, raid, spared in (('', True, None, True), ('', False, None, False), ('', False, object(), True), ('0', True, None, False), ('1', False, None, True)):
            with mock.patch.multiple(brain, DAMAGE_TEAMS=wish, PVE_ONLY=only_enemies, RAID=raid):
                self.assertIs(brain.damage_teams(), spared, (wish, only_enemies, raid))


class HitsFromEnemies(Setting):
    def read(self, ev, pending=None, damage=0.0):
        return brain.enemy_hit_on(*ev, pending, damage, {h: i for i, h in HANDLE.items()}, {0: (50.0, 0.0, 0.0), 1: (4.0, 0.0, 2.0), 2: None})

    def test_whoever_is_hit_is_found(self):
        pools = (100.0, 60.0, 10.0, 60.0)
        for name, ev, pending, how in (('named', event(HANDLE[1], FOE, pools=pools), None, 'handle'),
                                       ('only the one who shot is named', event(0, FOE, (4.3, 0.2, 3.4), pools), None, 'place'),
                                       ('after a hit on some thing', event(0, FOE, (4.3, 0.2, 3.4), pools), (None, (9.0, 9.0, 9.0), False), 'place')):
            with self.subTest(name):
                self.assertEqual(self.read(ev, pending), (1, 70.0, (160.0, 90.0), how))
        who, damage, _, how = self.read(event(0, FOE), (1, (4.0, 0.0, 3.0), False), 25.0)
        self.assertEqual((who, damage, how), (1, 25.0, 'pair'), 'two halves: the first one says how much')

    def test_what_a_player_did_is_left_to_run_team(self):
        self.assertIsNone(self.read(event(0, HANDLE[2]), (1, (4.0, 0.0, 3.0), False), 25.0))
        self.assertIsNone(self.read(event(0, HANDLE[1], (4.3, 0.2, 3.4))))

    def test_a_hit_on_nobody_is_counted_and_dropped(self):
        for at in ((20.0, 20.0, 0.0), (0.0, 0.0, 0.0), (math.nan, 0.0, 0.0)):
            self.assertIsNone(self.read(event(0, FOE, at)))
        self.assertEqual(brain.PVE_HITS, {'nobody': 3})

    def test_the_bot_knows_of_it_and_who_it_was(self):
        self.foe(7, (20.0, 0.0))
        brain.hit_taken(self.bot, (1, 30.0, (200.0, 170.0), 'place'), FOE, self.now)
        self.assertEqual(self.bot.dmg_taken, [(self.now, 30.0)])
        self.assertEqual(self.bot.hurt_by, (('e', 7), self.now))

    def test_not_in_the_crucible_not_in_a_raid_not_switched_off(self):
        self.foe(7, (20.0, 0.0))
        for name, how in (('crucible', self.crucible()), ('raid', mock.patch.object(brain, 'RAID', types.SimpleNamespace(on=True))),
                          ('off', mock.patch.object(brain, 'PVE_CARE', False))):
            with self.subTest(name), how:
                brain.hit_taken(self.bot, (1, 30.0, None, 'place'), FOE, self.now)
                self.assertEqual(self.bot.dmg_taken, [])
                self.assertFalse(hasattr(self.bot, 'hurt_by'))

    def test_who_hit_it_is_the_first_to_get_away_from(self):
        self.foe(7, (30.0, 0.0))                              # (the game was not asked about this one)
        self.foe(8, (20.0, 0.0), True)
        self.foe(9, (0.0, 25.0), True)
        self.assertEqual(self.bot.threats(self.me, None, self.now), [(20.0, 0.0, 0.0), (0.0, 25.0, 0.0)])
        brain.hit_taken(self.bot, (1, 30.0, None, 'place'), FOE, self.now)
        self.assertEqual(self.bot.threats(self.me, None, self.now), [(30.0, 0.0, 0.0), (20.0, 0.0, 0.0)])


class BreakingOff(Setting):
    def setUp(self):
        super().setUp()
        self.foe(7, (30.0, 0.0), True)
        self.bot.full_health = 200.0

    def test_small_bites_count_until_it_was_left_alone(self):
        for ago in (12.0, 9.0, 6.0, 3.0, 0.5):
            self.hit(25.0, ago)
        self.assertEqual(self.bot.hurt(self.now), 125.0)
        self.assertEqual(self.bot.hurt(self.now + 4.0), 125.0)
        self.assertEqual(self.bot.hurt(self.now + 4.6), 0.0)

    def test_half_of_its_own_health_whatever_that_is(self):
        for full, damage, state in ((200.0, 90.0, 'fight'), (200.0, 110.0, 'disengage'), (400.0, 110.0, 'fight'), (400.0, 210.0, 'disengage')):
            with self.subTest(full=full, damage=damage):
                self.bot.state, self.bot.dmg_taken, self.bot.full_health = 'roam', [(self.now - 4.0, damage)], full
                self.assertEqual(self.decide()[0], state)

    def test_a_health_that_cannot_be_is_not_believed(self):
        self.assertEqual(self.bot.breaks_at(50.0), 100.0)
        self.bot.full_health = 1.0
        self.assertEqual(self.bot.breaks_at(50.0), brain.SHIELD_BREAK)

    def test_also_when_it_does_not_see_its_target(self):
        self.hit(110.0)
        self.foe(7, (30.0, 0.0), False)
        self.assertEqual(self.decide(hidden=True)[0], 'disengage')

    def test_it_stays_away_until_its_health_is_back(self):
        self.hit(110.0)
        self.assertEqual(self.decide()[0], 'disengage')
        self.assertEqual(self.decide(secs=4.5)[0], 'disengage')
        self.hit(5.0)
        self.assertEqual(self.decide(secs=4.5)[0], 'disengage', 'hit again: from the start')
        self.foe(7, (30.0, 0.0), True)
        self.assertNotEqual(self.decide(secs=0.6)[0], 'disengage')

    def test_away_from_them_and_not_to_the_friend_beside_it(self):
        brain.POSES[2 + 1] = (1.0, 0.5, 0.0)
        self.hit(110.0)
        with mock.patch.object(brain, 'team_of', lambda i: 0):
            state, (x, _) = self.decide()
        self.assertEqual(state, 'disengage')
        self.assertLess(x, -0.9)

    def test_players_are_fought_as_before(self):
        """Damage in small bites, a friend beside it: with players about that is no reason to leave."""
        with self.crucible():
            for ago in (5.0, 3.5, 2.0, 0.5):
                self.hit(40.0, ago)
            brain.POSES[2] = (20.0, 0.0, 0.0)
            fwd, _ = self.bot.decide_state((2, brain.POSES[2]), self.me, 20.0, False, False, 0.3, 0.0, self.now)
        self.assertEqual(self.bot.state, 'fight')

    def test_a_place_the_walls_hide(self):
        nav = fightsim.walking_map(brain)
        with mock.patch.object(brain, 'NAV', nav):
            foe, me = (44.0, 0.0, 0.0), (28.0, 0.0, 0.0)          # a wall between x = 33 and 36
            at = self.bot.way_out(me, [foe])
            self.assertGreater(math.dist(at, foe), math.dist(me, foe) + 2.0)
            foe, me = (33.0, 20.0, 0.0), (26.0, 14.0, 0.0)        # and one from (20, 6) to (23, 15), on the way out
            at = self.bot.way_out(me, [foe])
            self.assertTrue(fightsim.crosses(at, foe), f'{at} is in the open')
            self.assertIsNone(self.bot.way_out(me, []))

    def test_found_there_it_goes_on(self):
        with mock.patch.object(brain, 'NAV', fightsim.walking_map(brain)):
            self.me = (26.0, 14.0, 0.0)
            self.foe(7, (33.0, 20.0), True)
            self.hit(110.0)
            self.decide()
            first = self.me = self.bot.cover
            self.now += 2.0
            self.foe(7, (33.0, 20.0), False)
            self.decide(hidden=True)
            self.assertEqual(self.bot.cover, first, 'nobody sees it: it waits')
            self.now += 1.0
            self.foe(7, (first[0] + 9.0, first[1]), True)
            self.decide()
            self.assertNotEqual(self.bot.cover, first)


class NotAmongThem(Setting):
    def setUp(self):
        super().setUp()
        brain.POSES.update({3: (-3.0, 0.0, 0.0), 5: (-3.0, 2.0, 0.0), 7: (-3.0, -2.0, 0.0), 9: (-4.0, 0.0, 0.0)})      # four friends beside it: 'winning'

    def test_it_stands_and_shoots_at_a_pack(self):
        self.foe(7, (14.0, 0.0), True)
        self.foe(8, (16.0, 4.0), True)
        state, (x, _) = self.decide()
        self.assertEqual((state, x), ('fight', 0.0))
        with mock.patch.object(brain, 'PVE_CARE', False):
            self.assertEqual(self.decide()[1][0], 1.0, 'before, it walked in')

    def test_one_alone_is_finished_and_who_is_far_is_gone_to(self):
        self.foe(7, (14.0, 0.0), True)
        self.assertEqual(self.decide()[1][0], 1.0)
        self.foe(7, (brain.PVE_STAND_M + 4.0, 0.0), True)
        self.foe(8, (brain.PVE_STAND_M + 4.0, 5.0), True)
        self.assertEqual(self.decide()[1][0], 1.0)

    def test_who_holds_the_door_is_still_pushed(self):
        self.foe(7, (11.0, 0.0), True)
        self.foe(8, (11.0, 4.0), True)
        brain.ENEMIES[('e', 7)]['wanted'] = True
        self.assertEqual(self.decide()[1][0], 1.0)

    def test_nobody_asked_about_yet_is_not_in_sight(self):
        self.foe(7, (14.0, 0.0))
        self.foe(8, (16.0, 4.0), False)
        self.assertEqual(self.decide()[0], 'hunt')
        self.bot.state, self.bot.last_seen = 'roam', None
        self.foe(7, (14.0, 0.0), True)
        self.assertEqual(self.decide()[0], 'fight')

    def test_without_any_answers_it_is_as_before(self):
        self.foe(7, (14.0, 0.0))
        self.assertEqual(self.decide()[0], 'fight', 'line of sight is off')


class DeathLine(Setting):
    def test_a_shot_from_nobody_on_the_list_is_run_from_too(self):
        self.foe(7, (20.0, 0.0), True)
        tgt = (('e', 7), [20.0, 0.0, 0.0])
        self.assertEqual(self.bot.threats(self.me, tgt, self.now), [(20.0, 0.0, 0.0)])
        with mock.patch.object(brain, 'thing_at', return_value=(3.0, 4.0, 60.0)), mock.patch.object(brain, 'who_is_it') as asked:
            brain.hit_taken(self.bot, (1, 90.0, None, 'place'), 0x99, self.now, (0.0, 0.3, 1.0), self.me)
            brain.hit_taken(self.bot, (1, 90.0, None, 'place'), 0x5007, self.now, (0.0, 0.3, 1.0), self.me)
        self.assertEqual(asked.call_count, 1, 'who is on the list is no stranger')
        self.assertEqual(self.bot.threats(self.me, tgt, self.now)[0], (3.0, 4.0, 60.0))
        self.assertNotIn((3.0, 4.0, 60.0), self.bot.threats(self.me, tgt, self.now + 5.0))

    def test_who_killed_it_is_said_even_when_the_shot_is_read_after_the_death(self):
        self.foe(7, (20.0, 0.0))
        self.assertIn('no hit came in', brain.killer_line(self.bot, self.me, self.now))
        with mock.patch.object(brain, 'thing_at', side_effect=lambda g, h: {0x5007: (20.0, 0.0, 1.0), 0x99: (3.0, 4.0, 60.0)}.get(h)):
            brain.hit_taken(self.bot, (1, 30.0, None, 'place'), 0x5007, self.now - 1.0)
            brain.hit_taken(self.bot, (1, 900.0, None, 'place'), 0x99, self.now + 0.1)
        line = brain.killer_line(self.bot, self.me, self.now)
        self.assertIn('30 damage -1.0 s by 0x5007 (pack), 20 m off and +1 m up', line)
        self.assertIn('900 damage +0.1 s by 0x99 (no enemy on the list), 5 m off and +60 m up at (3, 4, 60)', line)

    def test_what_it_says(self):
        self.foe(7, (11.0, 0.0), True)
        self.foe(8, (60.0, 0.0), False)
        self.bot.state, self.bot.state_since, self.bot._mag_prev = 'fight', self.now - 3.2, 3
        self.bot.trail = [(self.now - 0.4 + k / 10, (k / 5, 0.0)) for k in range(5)]
        for ago, left in ((2.0, 170.0), (0.3, 35.0)):
            brain.hit_taken(self.bot, (1, 40.0, (200.0 if left > 100 else 75.0, left), 'place'), FOE, self.now - ago)
        self.assertEqual(brain.death_line(self.bot, self.me, 4, self.now),
                         'brains: death: bot 1 at (0, 0, 0) in fight for 3.2 s, 2 hits 80 damage in 5 s, 35 of 200 left after the last 0.3 s ago; '
                         '1 saw it, 1 enemies in 25 m, nearest 11 m, 4 friends in 20 m; 2.0 m/s, magazine 3')

    def test_a_bot_nothing_is_known_of(self):
        line = brain.death_line(brain.Brain(None, 1, None, {}), None, 0, self.now)
        self.assertIn('no hit read', line)
        self.assertIn('nearest -', line)


class MockFight(unittest.TestCase):
    """The whole step against packs that stand and shoot (fightsim.py says what it leaves out)."""

    def fight(self, careful):
        got = subprocess.run([sys.executable, str(BODYLAB / 'fightsim.py'), '--careful', str(careful), '--runs', '5', '--secs', '45', '--json'],
                             capture_output=True, text=True, timeout=240)
        self.assertEqual(got.returncode, 0, got.stderr)
        runs = json.loads(got.stdout)
        self.assertEqual([r['errors'] for r in runs], [{}] * len(runs))
        return sum(r['kills'] for r in runs), sum(r['deaths'] for r in runs)

    def test_fewer_die_and_they_still_fight(self):
        kills_before, deaths_before = self.fight(0)
        kills, deaths = self.fight(1)
        self.assertGreater(deaths_before, 10, 'or there is nothing to survive')
        self.assertLess(deaths, 0.5 * deaths_before)
        self.assertGreater(kills, 0.6 * kills_before)


if __name__ == '__main__':
    unittest.main()
