# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/ps4_setup/d1-pilot.py: how it writes steps, reads answers, and turns pixels into places. The game's side is native/tools/auto_test.c."""
import contextlib
import importlib.util
import json
import re
import struct
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("d1_pilot", REPO / "tools" / "ps4_setup" / "d1-pilot.py")
P = importlib.util.module_from_spec(spec)
spec.loader.exec_module(P)


@contextlib.contextmanager
def log(*lines):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp, "log.txt")
        path.write_bytes("".join(line + "\n" for line in lines).encode())
        yield path


class Steps(unittest.TestCase):
    def test_pixels_of_the_picture_and_fractions(self):
        self.assertEqual(P.translate("click 640 180", (1280, 720)), ["point 0.5000 0.2500", "press cross"])
        self.assertEqual(P.translate("click 0.5 0.25 triangle", None), ["point 0.5000 0.2500", "press triangle"])
        self.assertEqual(P.translate("point 1280 0", (1280, 720)), ["point 1.0000 0.0000"])
        self.assertEqual(P.translate("  press l1+r1 2 ", None), ["press l1+r1 2"])

    def test_a_window_of_another_shape_has_black_bars(self):
        self.assertEqual(P.translate("point 617 693", (1234, 1386)), ["point 0.5000 0.5000"])
        self.assertEqual(P.translate("point 1000 0", (2000, 900)), ["point 0.5000 0.0000"])
        with self.assertRaises(ValueError):
            P.translate("point 617 100", (1234, 1386))

    def test_what_is_no_step(self):
        for step, size in (("click 640 180", None), ("click 1300 10", (1280, 720)), ("click 1", (1280, 720)), ("point 1 2 cross", (1280, 720)), ("", None),
                           ("press cross\n9 end", None)):
            with self.assertRaises(ValueError, msg=step):
                P.translate(step, size)

    def test_how_long_a_step_may_take(self):
        self.assertEqual(P.patience("until 300 some text"), 310)
        self.assertEqual(P.patience("tap cross 5 60 some text"), 70)
        self.assertEqual(P.patience("walk 1 2 30"), 40)
        self.assertEqual(P.patience("press cross"), 10)
        self.assertEqual(P.patience("wait soon"), 10)

    def test_a_pictures_size(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "a.png"
            path.write_bytes(b"\x89PNG\r\n\x1a\n" + struct.pack(">I4sII", 13, b"IHDR", 1280, 720))
            self.assertEqual(P.picture_size(path), (1280, 720))
            path.write_bytes(b"not one")
            with self.assertRaises(ValueError):
                P.picture_size(path)


class Channel(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.game = P.Game(tmp.name)
        self.t = 0.0

    def play(self, *answers):
        """A game that gives one of these answers at every look."""
        left = list(answers)

        def sleep(s):
            self.t += s
            if left:
                with open(self.game.folder / "answers.txt", "a", newline="\n") as f:
                    f.write(left.pop(0))
        return dict(sleep=sleep, clock=lambda: self.t)

    def test_it_takes_steps_from_ready_to_the_end(self):
        self.assertFalse(self.game.takes_steps())
        self.game.keep(name="a")
        self.assertFalse(self.game.takes_steps())
        (self.game.folder / "answers.txt").write_text("0 ok ready\n")
        self.assertTrue(self.game.takes_steps())
        self.game.keep(ended=True)
        self.assertFalse(self.game.takes_steps())

    def test_steps_and_their_answers(self):
        got = self.game.send(["press cross", "shot"], **self.play("1 ok\n2 o", "k a b.png\n"))
        self.assertEqual(got, [("press cross", True, ""), ("shot", True, "a b.png")])
        got = self.game.send(["turn 5 0", "where"], **self.play("3 no the view did not get there\n4 no skipped\n"))
        self.assertEqual(got, [("turn 5 0", False, "the view did not get there"), ("where", False, "skipped")])
        self.assertEqual((self.game.folder / "steps.txt").read_text(), "1 press cross\n2 shot\n3 turn 5 0\n4 where\n")
        self.assertEqual(json.loads((self.game.folder / "run.json").read_text())["sent"], 4)

    def test_no_answer(self):
        got = self.game.send(["wait 3"], **self.play())
        self.assertFalse(got[0][1])
        self.assertGreaterEqual(self.t, 13)
        self.t = 0
        self.game.send(["wait 3"], alive=lambda: False, **self.play())
        self.assertEqual(self.t, 0)

    def test_more_than_the_game_takes_at_once(self):
        code = (REPO / "native" / "src" / "d1auto.c").read_text(encoding="utf-8")
        self.assertIn(f"MAX_LIVE = {P.LIMIT + 2},", code)
        with self.assertRaises(ValueError):
            self.game.send(["wait 1"] * (P.LIMIT + 1))


class Going(unittest.TestCase):
    def test_what_where_says(self):
        self.assertEqual(P.place("menu none, at 409.35 -401.06 7.71, facing 173.6 up 0.0"), ((409.35, -401.06, 6.61), 173.6))
        self.assertIsNone(P.place("menu none, facing 173.6 up 0.0"))
        with log("x successfully changed world to: orbit", "x successfully changed world to: cosmo_portal_1", "y") as path:
            self.assertEqual(P.world_of(path), "cosmo_portal_1")

    def test_a_route_in_steps(self):
        steps = P.legs([(0, 0, 0), (60, 0, 0), (60, 4, 1), (60, 9, 1)], jumps={1})
        self.assertEqual([s.split()[0] for s in steps], ["walk", "walk", "walk", "pad", "walk", "walk"])
        self.assertTrue(steps[0].startswith("walk 20.00 0.00") and steps[2].startswith("walk 60.00 0.00"))


class Popups(unittest.TestCase):
    def run_through(self, *screens):
        """Orbit behind these screens: (what `where` says, the button that closes it)."""
        left, pressed = list(screens), []

        def send(lines):
            if lines == ["where"]:
                return [("where", True, left[0][0] if left else "menu cursor, cursor 0.500 0.500")]
            pressed.append(lines[0])
            if left and lines[0] == f"press {left[0][1]}":
                left.pop(0)
            return [(line, True, "") for line in lines]
        return P.clear_popups(send), pressed, left

    def test_popups_and_a_page_with_a_cursor(self):
        done, _, left = self.run_through(("menu popup", "cross"), ("menu cursor, cursor 0.5 0.5", "circle"), ("menu popup", "cross"))
        self.assertTrue(done)
        self.assertEqual(left, [])

    def test_orbit_alone(self):
        self.assertEqual(self.run_through(), (True, ["press circle"], []))

    def test_one_that_never_closes(self):
        self.assertFalse(self.run_through(("menu popup", "square"))[0])


class Names(unittest.TestCase):
    def test_every_program_these_tools_name_is_in_this_tree(self):
        for tool in ("d1-native-run.py", "d1-pilot.py"):
            text = (REPO / "tools" / "ps4_setup" / tool).read_text(encoding="utf-8")
            for name in sorted(set(re.findall(r"[\w-]+\.py\b", text)) - {"people.py"}):          # (asked for before it is used)
                with self.subTest(tool=tool, name=name):
                    self.assertTrue([f for p in ("tools/ps4_setup", "lab/crucible-bots") for f in (REPO / p).rglob(name)])


class Log(unittest.TestCase):
    def test_what_the_game_is_doing(self):
        lines = ["world_controller:state_manager: Entering state 'setup:orbit' for reason 'normal_flow'.", "networking:signon: Entering state _success",
                 "[rate] last 10 s: 59.8 frames/s, the engine"]
        with log(*lines) as path:
            self.assertEqual(P.doing(path), "state setup:orbit, 59.8 frames a second")
        with log() as path:
            self.assertEqual(P.doing(path), "state unknown")
        self.assertEqual(P.doing(path), "state unknown", "no log at all")

    def test_however_much_was_written_since(self):
        state = "state_manager: Entering state 'activity:in_world' for player 0"
        with log("x successfully changed world to: cosmo_portal_1", state, *["[draw] this and that"] * 300_000) as path:       # (six megabytes)
            self.assertEqual(P.doing(path), "state activity:in_world")
            self.assertEqual(P.world_of(path), "cosmo_portal_1")

    def test_wherever_the_parts_it_is_read_in_begin(self):
        with log("a", "Entering state 'one' x", "b" * 40, "Entering state 'two' x", "c" * 40) as path, open(path, "ab") as f:
            f.write(b"Entering state 'thr")                                    # (the game is writing this)
            f.flush()
            for part in range(1, 200):
                self.assertEqual(P.last_said(path, "Entering state '", part, 64), "two' x", part)
            self.assertIsNone(P.last_said(path, "nobody said this", 7, 64))


if __name__ == "__main__":
    unittest.main()
