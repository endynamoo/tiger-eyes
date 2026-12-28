# SPDX-License-Identifier: GPL-2.0-or-later
"""What a launcher may choose for the bots without changing a file of theirs: CB_SETTINGS (matchbots.mod_cfg), CB_PEOPLE_MIX (people.mix) and the
friends list as JSON. Offline: no game, no private input."""
import collections
import contextlib
import io
import json
import os
import random
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

LAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots'
BODYLAB = LAB / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import friends
    import matchbots
    import people
finally:
    sys.path.remove(str(BODYLAB))


class Chosen(unittest.TestCase):
    def cfg(self, text):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / 'players.json'
            path.write_text(text, encoding='utf-8')
            with mock.patch.dict(os.environ, {'CB_SETTINGS': str(path)}):
                return matchbots.mod_cfg()

    def test_without_it_mod_json_alone(self):
        own = json.loads((LAB / 'mod.json').read_text(encoding='utf-8'))
        with mock.patch.dict(os.environ):
            os.environ.pop('CB_SETTINGS', None)
            self.assertEqual(matchbots.mod_cfg(), own)
        self.assertEqual(self.cfg('not json'), own)
        self.assertEqual(self.cfg('[1, 2]'), own)

    def test_only_what_is_meant_to_be_chosen(self):
        own = json.loads((LAB / 'mod.json').read_text(encoding='utf-8'))
        got = self.cfg('{"crew": 4, "match_people": 5, "tower_people": 0, "patrol_strangers": 3, "shared_bots": true, "d1reimagined_app": "elsewhere"}')
        self.assertEqual((got['crew'], got['match_people'], got['tower_people'], got['patrol_strangers']), (4, 5, 0, 3))
        self.assertEqual((got['shared_bots'], got['d1reimagined_app']), (own['shared_bots'], own['d1reimagined_app']))


class Mix(unittest.TestCase):
    def kinds(self, wish, seed=3):
        with mock.patch.dict(os.environ, {'CB_PEOPLE_MIX': wish}):
            roster, rng, out = people.Roster(), random.Random(seed), collections.Counter()
            for _ in range(20):
                out.update(p.p.kind for p in roster.cast(range(1, 12), lambda i: i % 2, now=1e9, rng=rng).values())
            return out

    def test_unset_is_as_it_was(self):
        with mock.patch.dict(os.environ, {'CB_PEOPLE_MIX': ''}):
            for mode, usual in people.MIX.items():
                self.assertEqual(people.mix(mode), usual)

    def test_more_and_fewer(self):
        usual, hard, calm = self.kinds(''), self.kinds('sweat:4,casual:0.2'), self.kinds('sweat:0,casual:3')
        self.assertGreater(hard['sweat'], usual['sweat'])
        self.assertLess(hard['casual'], usual['casual'])
        self.assertGreater(calm['casual'], usual['casual'])
        self.assertLessEqual(calm['sweat'], 1)

    def test_nonsense_changes_nothing(self):
        for wish in ('sweat', 'sweat:x', ':3', 'nobody:4', 'sweat:0,casual:0,grinder:0,sherpa:0'):
            with self.subTest(wish=wish), mock.patch.dict(os.environ, {'CB_PEOPLE_MIX': wish}):
                self.assertEqual(people.mix('pvp'), people.MIX['pvp'])


class Listed(unittest.TestCase):
    def test_the_friends_as_json_are_the_friends_as_text(self):
        with tempfile.TemporaryDirectory() as d, mock.patch.dict(os.environ, {'CB_PEOPLE_FILE': str(Path(d) / 'people.json')}), \
                mock.patch.object(friends, 'server_file', return_value=None):
            said = []
            for words in (['json'], []):
                with contextlib.redirect_stdout(io.StringIO()) as out:
                    self.assertEqual(friends.main(words), 0)
                said.append(out.getvalue())
        rows = json.loads(said[0])['friends']
        self.assertEqual(len(rows), people.FRIENDS)
        self.assertEqual(sum(r['crew'] for r in rows), people.CREW)
        self.assertEqual([line.split(' (')[0] for line in said[1].splitlines()], [r['name'] for r in rows])
        self.assertEqual({'name', 'kind', 'guardian', 'crew', 'with_you', 'doing'}, set(rows[0]))


if __name__ == '__main__':
    unittest.main()
