# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/ps4_setup/d1-native-run.py: the settings it writes, the swap of the build, how it waits, and what it reads out of a log.
Offline: a made-up release folder and made-up logs. The run itself needs the game."""
import importlib.util
import json
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("d1_native_run", REPO / "tools" / "ps4_setup" / "d1-native-run.py")
R = importlib.util.module_from_spec(spec)
spec.loader.exec_module(R)

GOOD = """D1 contained network: 10.77.0.2 -> 127.77.0.2
[vk] a card: Vulkan ready, window 1920x1080 UNORM, mailbox present
[shadnet] signed in as D1Guardian (user 1, 0 friends, 0 online)
[vk] first frame drawn by the renderer is on screen
Entering state 'bootflow:start' for player 0
Entering state 'setup:orbit' for player 0
[rate] last 10 s: 59.8 frames/s, the engine at 60 ticks/s took 60.0 a second, game time 1.00x real (0 s slower than real)
[rate] last 10 s: 41.2 frames/s, the engine at 60 ticks/s took 60.0 a second, game time 1.00x real (0 s slower than real)
[auto] PASS in 92 s
"""


class Settings(unittest.TestCase):
    def test_always_the_servers_on_this_pc(self):
        self.assertIn("D1_SERVERS=local\n", R.settings_text(0, []))
        for key in ("D1_SERVERS=hosted", "D1_RELAY_URL=wss://x", "D1_LOCAL_RELAY_URL=ws://127.0.0.1:1"):
            with self.assertRaises(ValueError):
                R.settings_text(0, [key])

    def test_vr_and_other_settings(self):
        self.assertNotIn("D1_VR", R.settings_text(0, []))
        self.assertIn("D1_VR=1\n", R.settings_text(1, []))
        stereo = R.settings_text(2, ["D1_FPS=90", "D1_VR_TURN=60"])
        self.assertIn("D1_VR=2\n", stereo)
        self.assertIn("D1_FPS=90\n", stereo)       # the player's own wins
        self.assertNotIn("D1_FPS=0\n", stereo)
        for bad in ("D1_FPS", "PATH=x", "d1_fps=1"):
            with self.assertRaises(ValueError):
                R.settings_text(0, [bad])


class Guardians(unittest.TestCase):
    def test_the_players_own_save_is_left_alone(self):
        own = R.guardian_profile("own", "orbit", "native-1")
        self.assertEqual(own, "@include session-base.env\n\n[server]\n?D1_MISSION1_SHIP_GRANT=1\n?D1_MESSAGES_SEEN=1\n",
                         "a first ship for who has none, no welcome windows, and nothing else")
        for who in ("geared", "new"):
            lines = R.guardian_profile(who, "orbit", "native-1").splitlines()
            self.assertIn("?D1_STORE_DIR=${STAGING}/player-store-native-1", lines)
            self.assertGreater(lines.index("?D1_STORE_DIR=${STAGING}/player-store-native-1"), lines.index("[server]"))

    def test_who_is_there(self):
        self.assertIn("?D1_CREATE_IF_NEW=\n", R.guardian_profile("geared", "orbit", "native-1"))
        self.assertIn("?D1_CREATE_IF_NEW=1\n", R.guardian_profile("new", "orbit", "native-1"))

    def test_matchmaking_with_bots_starts_with_you_alone(self):
        own = R.guardian_profile("own", "orbit", "native-1", "pvp")
        self.assertIn("?D1_MM_MIN_PLAYERS=1\n", own)
        self.assertNotIn("D1_STORE_DIR", own)
        self.assertNotIn("D1_MM_", R.guardian_profile("geared", "orbit", "native-1"))
        self.assertNotIn("AMBIENT", own)
        self.assertIn("?D1_AH_PUBLIC_AMBIENT=1\n", R.guardian_profile("own", "orbit", "native-1", "all"))

    def test_only_the_geared_one_may_go_to_the_tower_at_once(self):
        self.assertIn("?D1_STORE_SEED_COMPLETED=164,165,229\n", R.guardian_profile("geared", "orbit", "native-1"))
        self.assertNotIn("SEED_COMPLETED", R.guardian_profile("new", "orbit", "native-1") + R.guardian_profile("own", "orbit", "native-1", "all"))

    def test_it_goes_on_top_of_the_sessions_own_profile(self):
        for session in ("orbit", "tower"):
            base = R.guardian_profile("geared", session, "native-1").splitlines()[0].removeprefix("@include ")
            self.assertTrue((REPO / "tools" / "launcher" / base).is_file(), base)


class Scripts(unittest.TestCase):
    def test_a_name_a_file_and_neither(self):
        self.assertEqual(R.auto_script("orbit").name, "orbit.txt")
        self.assertTrue(R.auto_script(str(REPO / "native" / "tools" / "auto" / "orbit.txt")).is_file())
        with self.assertRaisesRegex(ValueError, "orbit"):   # it says which there are
            R.auto_script("no-such")
        with self.assertRaises(ValueError):
            R.auto_script("./nowhere.txt")


class Live(unittest.TestCase):
    def test_only_a_script_that_ends_with_it_and_always_empty(self):
        auto = REPO / "native" / "tools" / "auto"
        with tempfile.TemporaryDirectory() as tmp:
            self.assertIsNone(R.live_folder(tmp, auto / "orbit.txt", {}))
            folder = R.live_folder(tmp, auto / "live.txt", {"name": "a"})
            (folder / "answers.txt").write_text("0 ok ready\n")
            self.assertEqual(R.live_folder(tmp, auto / "live-title.txt", {"name": "b"}), folder)
            self.assertEqual([p.name for p in folder.iterdir()], ["run.json"])
            self.assertEqual(json.loads((folder / "run.json").read_text())["name"], "b")


class Bots(unittest.TestCase):
    def test_what_starts_them(self):
        words, env = R.bots_command("py", "pvp", "runs", "log.txt")
        self.assertTrue(Path(words[1]).is_file())
        maps = {k: env.pop(k) for k in ("D1_SERVER_BIN", "D1_NODE", "D1_UNPACKER")}
        self.assertEqual(env, {"D1_RUN_STAGING": "runs", "D1_SHAD_LOG": "log.txt", "CB_NO_PVE_BOTS": "1"})
        self.assertTrue(all(v.startswith(("bin", "tools")) for v in maps.values()), "the release's own")
        own = R.bots_command("py", "pvp", "runs", "log.txt", Path("release"), Path("mine"))[1]
        self.assertEqual((own["D1_SERVER_BIN"], Path(own["D1_NODE"]).parts[0]), ("mine", "release"))
        self.assertEqual(R.bots_command("py", "all", "runs", "log.txt")[1]["CB_PVE_BOTS"], "1")
        watcher = Path(words[1]).read_text(encoding="utf-8")
        for name in ("CB_PVE_BOTS", "CB_NO_PVE_BOTS"):
            self.assertIn(name, watcher)
        self.assertIn("keys", words, "without a key of its own no bot scores")
        for word in words[2:]:
            self.assertIn(f"'{word}' in sys.argv", watcher, "a word the watcher of this tree knows")


class Swap(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.release = Path(tmp.name) / "release"
        self.native = self.release / "bin" / "native"
        self.native.mkdir(parents=True)
        (self.native / R.EXE).write_text("theirs")
        self.exe, self.loader = Path(tmp.name) / "d1native.exe", Path(tmp.name) / "openxr_loader.dll"
        self.exe.write_text("ours")
        self.loader.write_text("loader")

    def names(self):
        return sorted(p.name for p in self.native.iterdir())

    def test_ours_during_the_run_and_theirs_after_it(self):
        with R.Borrowed(self.release, self.exe, self.loader):
            self.assertEqual((self.native / R.EXE).read_text(), "ours")
            self.assertTrue((self.native / "openxr_loader.dll").is_file())
        self.assertEqual((self.native / R.EXE).read_text(), "theirs")
        self.assertEqual(self.names(), [R.EXE])

    def test_theirs_is_back_after_an_error_in_the_run(self):
        with self.assertRaises(RuntimeError), R.Borrowed(self.release, self.exe):
            raise RuntimeError
        self.assertEqual((self.native / R.EXE).read_text(), "theirs")

    def test_a_run_that_was_cut_off_does_not_cost_the_release_its_own(self):
        R.Borrowed(self.release, self.exe).__enter__()      # and never left
        with R.Borrowed(self.release, self.exe):
            self.assertEqual((self.native / R.KEPT).read_text(), "theirs")
        self.assertEqual((self.native / R.EXE).read_text(), "theirs")

    def test_a_build_that_is_missing_changes_nothing(self):
        with self.assertRaises(OSError):
            R.Borrowed(self.release, self.exe.with_name("gone.exe")).__enter__()
        self.assertEqual((self.native / R.EXE).read_text(), "theirs")
        self.assertEqual(self.names(), [R.EXE])


class Waiting(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.boot = Path(tmp.name)
        self.t = 0.0

    def wait(self, limit, at=None, receipt=None):
        def sleep(s):
            self.t += s
            if at is not None and self.t >= at:
                (self.boot / "receipt.json").write_text(json.dumps(receipt), encoding="utf-8-sig")
        return R.wait_for_end(self.boot, limit, sleep, lambda: self.t)

    def test_over_by_itself(self):
        self.assertEqual(self.wait(100, 30, {"endedUtc": "x", "a": 1})["a"], 1)
        self.assertFalse((self.boot / "stop").exists())

    def test_a_receipt_without_an_end_is_a_run_that_goes_on(self):
        self.assertIsNone(self.wait(10, 3, {"started": 1}))
        self.assertTrue((self.boot / "stop").exists())       # asked to stop at the limit

    def test_stopped_at_the_limit(self):
        self.assertIsNotNone(self.wait(10, 40, {"endedUtc": "x"}))
        self.assertTrue((self.boot / "stop").exists())


class Report(unittest.TestCase):
    def test_a_good_run(self):
        r = R.report(GOOD, auto=True)
        self.assertTrue(r["good"])
        self.assertTrue(all(r["reached"].values()))
        self.assertEqual(r["fps"], {"average": 50.5, "lowest": 41.2, "readings": 2})
        self.assertIn("GOOD", R.told(r))

    def test_nothing_is_no_good_run(self):
        self.assertFalse(R.report("")["good"])
        self.assertFalse(R.report("", auto=True)["good"])

    def test_the_script_decides_when_there_is_one(self):
        self.assertFalse(R.report(GOOD.replace("[auto] PASS in 92 s", "[auto] FAIL at line 3 after 900 s"), auto=True)["good"])
        unended = GOOD.replace("[auto] PASS in 92 s", "")
        self.assertFalse(R.report(unended, auto=True)["good"])
        self.assertTrue(R.report(unended)["good"])

    def test_what_the_script_waits_for_is_not_yet_reached(self):
        waiting = GOOD.replace("Entering state 'setup:orbit' for player 0", "[auto] line 4: pressing until \"Entering state 'setup:orbit'\", up to 900 s")
        reached = R.report(waiting, auto=True)["reached"]
        self.assertFalse(reached["orbit"])
        self.assertTrue(reached["title"])

    def test_trouble(self):
        for line in ("[vk] the graphics card stopped responding (x, VkResult -4): closing", "halt information: x", "[interp] disabled: unexpected bytes"):
            self.assertFalse(R.report(GOOD + line, auto=True)["good"], line)
        self.assertFalse(R.report(GOOD, receipt={"emulatorExitCode": 134, "emulatorExitedByItself": True})["good"])
        self.assertTrue(R.report(GOOD, receipt={"emulatorExitCode": -1, "emulatorExitedByItself": False})["good"])  # stopped at the time limit

    def test_vr_has_more_to_reach(self):
        self.assertFalse(R.report(GOOD, vr=2, auto=True)["good"])
        there = "[xr] the headset is showing the game\n[xr] the game is in stereo in the headset\n"
        self.assertTrue(R.report(GOOD + there, vr=2, auto=True)["good"])

    def test_the_log_lines_it_looks_for_are_in_the_code(self):
        code = "".join((REPO / "native" / "src" / f).read_text(encoding="utf-8") for f in ("vk.c", "shadnet.c", "loader.c", "d1xr.c", "d1vr.c", "d1interp.c", "d1rate.c", "d1auto.c"))
        for text in ("D1 contained network: %s -> %s", "Vulkan ready, window", "[shadnet] signed in as", "[vk] first frame drawn by the renderer is on screen",
                     "[xr] the game's picture is on the headset's screen", "[xr] the headset is showing the game", "[xr] the game is in stereo in the headset",
                     "the graphics card stopped responding", "[interp] disabled", "[vr] no stereo", "[xr] no VR", "[auto] PASS", "[auto] FAIL", "frames/s"):
            self.assertIn(text, code)


if __name__ == "__main__":
    unittest.main()
