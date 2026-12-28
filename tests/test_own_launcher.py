# SPDX-License-Identifier: GPL-2.0-or-later
"""launcher/: that it starts a session as tools/ps4_setup/d1-native-run.py does, reads a log for the same texts, hands on only settings that somebody
reads, has no way to other servers or to the network, and knows its name from one file. Offline. What needs the built self-tests looks for them in
OWN_LAUNCHER_BIN (launcher/build/bin) and says so when it skips."""
import importlib.util
import os
import re
import subprocess
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
LAUNCHER = REPO / "launcher"
BIN = Path(os.environ.get("OWN_LAUNCHER_BIN", LAUNCHER / "build" / "bin"))
spec = importlib.util.spec_from_file_location("d1_native_run", REPO / "tools" / "ps4_setup" / "d1-native-run.py")
R = importlib.util.module_from_spec(spec)
spec.loader.exec_module(R)


def text(name):
    return (LAUNCHER / name).read_text(encoding="utf-8")


def ours():
    return [p for p in LAUNCHER.rglob("*") if p.is_file() and "build" not in p.relative_to(LAUNCHER).parts[:1]]


def said(program, *words):
    exe = BIN / f"{program}.exe"
    if not exe.is_file():
        raise unittest.SkipTest(f"{program} is not built (cmake --build launcher/build; or OWN_LAUNCHER_BIN)")
    return subprocess.run([str(exe), *words], capture_output=True, check=True).stdout.decode("utf-8").replace("\r\n", "\n")


class SameAsTheDevelopersTool(unittest.TestCase):
    def test_the_settings_file(self):
        quiet = ["D1_LAUNCHER_DISCORD=0"]            # the one thing this launcher does not leave as it is
        for mode, vr in (("monitor", 0), ("cinema", 1), ("stereo", 2)):
            with self.subTest(mode=mode):
                self.assertEqual(said("plan_selftest", "--settings", f"play.mode={mode}"), R.settings_text(vr, quiet))
        self.assertEqual(said("plan_selftest", "--settings", "graphics.rate=120", "graphics.overlay=on"), R.settings_text(0, ["D1_FPS=120", "D1_OVERLAY=1", *quiet]))

    def test_the_profile(self):
        for who in ("own", "geared", "new"):
            for choice, bots in (("off", None), ("all", "all"), ("friends", "all")):
                for begin, session in (("orbit", "orbit"), ("tower", "tower")):
                    with self.subTest(who=who, bots=choice, session=session):
                        mine = said("plan_selftest", "--profile", f"guardian.who={who}", f"players.who={choice}", f"play.begin={begin}")
                        self.assertEqual(mine, R.guardian_profile(who, session, "play-1", bots))

    def test_the_texts_in_a_log(self):
        rows = [line.split("\t") for line in said("runlog_selftest", "--marks").splitlines()]
        marks = {name: [t for t in has if t] for kind, name, *has in rows if kind == "mark"}
        theirs = R.MILESTONES + R.VR_MILESTONES[1] + R.VR_MILESTONES[2]
        self.assertEqual(set(marks), {name for name, _ in theirs})
        for name, pattern in theirs:                 # each of our texts is one that their pattern finds, once the parts a pattern leaves open are filled
            filled = [t if t.startswith(("[", "D1", "Enter")) else "[vk] a card" + t for t in marks[name]]
            self.assertTrue(any(re.search(pattern, t) for t in filled), f"{name}: {filled} against {pattern}")
        trouble = {name: has[0] for kind, name, *has in rows if kind == "trouble"}
        self.assertEqual(set(trouble), {name for name, _ in R.TROUBLE})
        for name, pattern in R.TROUBLE:
            self.assertRegex(trouble[name], pattern)

    def test_the_words_that_start_the_ai_players(self):
        words, env = R.bots_command("py", "all", "runs", "log.txt", Path("release"))
        plan = text("src/Plan.h")
        for word in words[2:]:
            self.assertIn(f'"{word}"', plan)
        for name in env:
            self.assertIn(f'"{name}"', plan)


class OnlyWhatSomebodyReads(unittest.TestCase):
    def test_every_setting_is_read(self):
        native = "\n".join(p.read_text(encoding="utf-8", errors="replace") for p in (REPO / "native" / "src").glob("*.[ch]"))
        script = (REPO / "tools" / "launcher" / "Start-D1Session.ps1").read_text(encoding="utf-8")
        names = set(re.findall(r'(?:say\(Id::\w+, |Put\(&out, )"(D1_[A-Z0-9_]+)"', text("src/Plan.h").split("inline std::string Lines")[0]))
        self.assertGreater(len(names), 20)
        for name in sorted(names):
            with self.subTest(name=name):
                self.assertTrue(f'"{name}"' in native or name in script, "nobody reads it")

    def test_what_waits_still_has_to(self):
        """A row marked `waits` is shown and does nothing. This says when its mark can go, and that nothing else is marked."""
        rows = re.findall(r"\n    \{Id::(\w+), On::\w+,(.*?)\},(?=\n    (?:\{Id::|//|//)|\n\n|\n\};)", text("src/Settings.h"), re.S)
        self.assertGreater(len(rows), 40)
        waiting = {name for name, row in rows if re.search(r"true, (?:true|!kBothEyesAtOnce)$", row)}
        self.assertEqual(waiting, {"Talk", "Eyes"})
        lab = "\n".join(p.read_text(encoding="utf-8") for p in (REPO / "lab" / "crucible-bots" / "bodylab").glob("*.py"))
        self.assertNotIn("CB_TALK", lab, "the AI players can write now: take the mark `waits` off Id::Talk in launcher/src/Settings.h, and see the note there")
        # Id::Eyes waits for a headset, not for code: kBothEyesAtOnce is turned by whoever has seen it.
        self.assertIn('"3"', (REPO / "native" / "src" / "d1vr.c").read_text(encoding="utf-8"))

    def test_what_the_ai_players_are_told(self):
        lab = "\n".join(p.read_text(encoding="utf-8") for p in (REPO / "lab" / "crucible-bots" / "bodylab").glob("*.py"))
        for name in set(re.findall(r'"(CB_[A-Z_]+)"', text("src/Plan.h"))) - {"CB_TALK"}:     # (it waits: above)
            self.assertTrue(name in lab or f"'CB_' + what.upper()" in lab and name == "CB_FRIENDS", name)
        for key in re.findall(r'\\"(\w+)\\": ', text("src/Plan.h")):
            self.assertIn(f"'{key}'", lab.split("CHOICES = (")[1].split(")")[0])


class ThisPcOnly(unittest.TestCase):
    def test_no_way_to_other_servers(self):
        for path in ours():
            if path.suffix not in (".h", ".cpp") or path.parts[-2] == "tests":
                continue
            code = "\n".join(line.split("//")[0] for line in path.read_text(encoding="utf-8").splitlines())
            with self.subTest(file=path.name):
                self.assertNotRegex(code, r"hosted|tester-key|d1-relay|wss?://|WinHttp|InternetOpen|URLDownload")
                if path.name != "Plan.h":            # which names them to refuse them
                    self.assertNotIn("RELAY", code)


class OneNameInOnePlace(unittest.TestCase):
    def test_the_name(self):
        cmake = text("Name.cmake")
        names = {re.search(rf'set\({key} "([^"]+)"\)', cmake).group(1) for key in ("OWN_NAME", "OWN_SHORT")}
        self.assertEqual(len(names), 2)
        for path in ours():
            if path.name == "Name.cmake":
                continue
            body = path.read_text(encoding="utf-8")
            for name in names | {n.upper() for n in names}:
                with self.subTest(file=path.name, name=name):
                    self.assertFalse(name in body or name in path.name, "the name belongs in Name.cmake")

    def test_every_file_says_its_licence(self):
        for path in ours():
            if path.suffix in (".h", ".cpp", ".cmake", ".rc", ".in", ".ps1") and path.name != "Launcher.manifest.in":
                with self.subTest(file=path.name):
                    self.assertRegex(path.read_text(encoding="utf-8")[:200], r"SPDX-License-Identifier: (GPL-2\.0-or-later|MIT)\n")


if __name__ == "__main__":
    unittest.main()
