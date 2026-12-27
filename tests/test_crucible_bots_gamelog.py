# SPDX-License-Identifier: GPL-2.0-or-later
"""What the game's log says of where you are (lab/crucible-bots/bodylab/gamelog.py). Offline."""
import sys
import tempfile
import unittest
from pathlib import Path

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import gamelog
finally:
    sys.path.remove(str(BODYLAB))


class TheLog(unittest.TestCase):
    def test_where_you_are_whatever_else_is_written(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, 'log.txt')
            log = gamelog.GameLog(str(path))
            self.assertEqual(log.read(), (None, None, 0))
            line = "world_controller: successfully changed world to: city\nx: Entering state 'activity:in_world' for reason\n"
            path.write_text(line, encoding='utf-8', newline='\n')
            self.assertEqual(log.read(), ('activity:in_world', 'city', 1))
            with open(path, 'a', encoding='utf-8', newline='\n') as f:
                f.write('[draw] a lot\n' * 60000 + "x: Entering state 'setup:or")
            self.assertEqual(log.read(), ('activity:in_world', 'city', 1), 'half a line waits for its other half')
            with open(path, 'a', encoding='utf-8', newline='\n') as f:
                f.write("bit' for\n" + line)
            self.assertEqual(log.read(), ('activity:in_world', 'city', 2), 'away and back in no time')
            path.write_text("x: Entering state 'bootflow:start' for\n", encoding='utf-8', newline='\n')
            self.assertEqual(log.read()[0], 'bootflow:start', 'another game')


if __name__ == '__main__':
    unittest.main()
