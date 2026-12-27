# SPDX-License-Identifier: GPL-2.0-or-later
"""Run a d1native build against the servers on this PC, by hand or by itself, and say how it went.

    python tools/ps4_setup/d1-native-run.py --release <tester release folder> [--exe native/d1native.exe] [--auto orbit]

No internet, no tester key, no emulator. It needs an unpacked Windows tester release whose Setup has been run once for "This PC"
(that finds your game and prepares its data); the release's own PowerShell, servers and start script do the rest. For the run,
the build takes the place of the release's native runner (bin/native/shadPS4.exe). The release's own is put back afterwards, or at
the next run if this one was cut off.

  --auto NAME|FILE   the game plays a script (native/tools/auto/NAME.txt, or a file; the steps are in native/src/d1auto.c). Without it the
                     game is yours, and the report still says what the run reached. A script that ends with "live" (live, live-title) goes on
                     with the steps d1-pilot.py sends.
  --bots pvp|all     AI players (lab/crucible-bots) for as long as the game runs: they fill Crucible matches, and with "all" strikes, raids,
                     missions and patrols beside you too. Each has a name of its own. Only ever against the servers on this PC. Needs numpy (--python names a Python with it).
  --vr N             D1_VR: 0 flat (default), 1 the flat screen in a headset, 2 stereo.
  --guardian WHO     own: your own save (default). geared: the servers' stock Guardian, with gear and the Director open (default with --auto).
                     new: no Guardian yet, so the game opens character creation. geared and new are made for this run and saved in
                     its folder: your own save is neither read nor written.
  --servers FOLDER   servers of your own instead of the release's: a copy of its bin/servers with your builds in it.
  --set KEY=VALUE    any other setting of the game (D1_FPS=60).

Exit code: 0 the run was good, 1 it was not, 2 it could not start. The run's folder, with report.json, the logs and the
screenshots, is named at the end.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
EXE, KEPT = "shadPS4.exe", "shadPS4.exe.release"

# What a run reaches, in order: (name, what the log says then)
MILESTONES = [
    ("private network", r"D1 contained network: 10\.77\.0\.2 -> 127\.77\.0\.2"),
    ("graphics", r"\[vk\] .*: Vulkan ready"),
    ("servers", r"\[shadnet\] signed in"),
    ("first picture", r"\[vk\] first frame drawn by the renderer is on screen"),
    ("title", r"Entering state 'bootflow:(?:start|intro_screen_display)'"),
    ("orbit", r"Entering state 'setup:orbit'"),
]
VR_MILESTONES = {
    1: [("headset", r"\[xr\] the game's picture is on the headset's screen")],
    2: [("headset", r"\[xr\] the headset is showing the game"), ("stereo", r"\[xr\] the game is in stereo in the headset")],
}
TROUBLE = [
    ("the graphics card stopped", r"the graphics card stopped responding"),
    ("the game stopped itself", r"halt information"),
    ("the camera hooks don't fit this game", r"\[interp\] disabled"),
    ("no stereo", r"\[vr\] no stereo"),
    ("no VR", r"\[xr\] no VR"),
]


def settings_text(vr, extra):
    """The settings file the start script reads. local: the servers on this PC, never the project's."""
    values = {"D1_SERVERS": "local", "D1_LAUNCHER_WIDTH": "1920", "D1_LAUNCHER_HEIGHT": "1080"}
    if vr:
        values["D1_VR"] = str(vr)
    if vr == 2:
        values["D1_FPS"] = "0"
    for item in extra:
        key, eq, value = item.partition("=")
        if not eq or not re.fullmatch(r"D1_[A-Z0-9_]+", key):
            raise ValueError(f"--set {item}: not D1_KEY=VALUE")
        if key in ("D1_SERVERS", "D1_RELAY_URL", "D1_LOCAL_RELAY_URL"):
            raise ValueError(f"--set {key}: this tool only plays against the servers on this PC")
        values[key] = value
    return "".join(f"{k}={v}\n" for k, v in values.items())


def guardian_profile(who, session, name, bots=None):
    """The launch profile for a Guardian made for one run, and for bots, on top of the session's own, in the
    same folder."""
    lines = ["?D1_MISSION1_SHIP_GRANT=1",  # whoever has done the first mission and has no ship gets the first one: without, orbit is empty
             "?D1_MESSAGES_SEEN=1"]  # not the row of welcome windows in orbit, which every new Guardian gets again
    if who != "own":
        create = "1" if who == "new" else ""  # empty: the session's geared Guardian is there from the first sign-on
        lines += [f"?D1_STORE_DIR=${{STAGING}}/player-store-{name}", f"?D1_CREATE_IF_NEW={create}"]
        if who == "geared":  # it has done A Guardian Rises and seen its film, and Hangar Stakes (worlds/activities.tsv): the Director's Tower is
            lines.append("?D1_STORE_SEED_COMPLETED=164,165,229")  # shut before the first, and leads to the last until that is seen
    if bots:  # there are people enough, only not where matchmaking looks: it starts with you alone, soon, and they fill what is free
        lines += ["?D1_MM_MIN_PLAYERS=1", "?D1_MM_START_WAIT_S=5",
                  "?D1_BOT_FRIENDS=${STAGING}/bot-friends.json"]  # some of them are your friends in the roster, where the servers and matchbots.py know that
        if bots == "all":  # enemies on patrol (full-game.env: off until the shared servers have run it), or nobody out there has anything to do
            lines.append("?D1_AH_PUBLIC_AMBIENT=1")
    base = "session-tower.env" if session == "tower" else "session-base.env"
    return "\n".join([f"@include {base}", "", "[server]", *lines, ""])


def auto_script(name):
    """The script a name or a path stands for."""
    if re.fullmatch(r"[A-Za-z0-9_-]+", name):
        path = REPO / "native" / "tools" / "auto" / f"{name}.txt"
        if not path.is_file():
            known = ", ".join(sorted(p.stem for p in path.parent.glob("*.txt")))
            raise ValueError(f"--auto {name}: there is no such script (there are: {known})")
        return path
    path = Path(name).resolve()
    if not path.is_file():
        raise ValueError(f"--auto {name}: no such file")
    return path


def live_folder(staging, script, run):
    """An empty folder for the steps of a script that ends with "live" and their answers, or None."""
    steps = [line.strip() for line in Path(script).read_text(encoding="utf-8").splitlines()]
    if [s for s in steps if s and not s.startswith("#")][-1:] != ["live"]:
        return None
    folder = Path(staging) / "live"
    folder.mkdir(parents=True, exist_ok=True)
    for name in ("steps.txt", "answers.txt", "run.json"):
        (folder / name).unlink(missing_ok=True)
    (folder / "run.json").write_text(json.dumps(run, indent=2) + "\n", encoding="utf-8")
    return folder


class Borrowed:
    """The build in the place of the release's native runner, and the release's own back afterwards."""

    def __init__(self, release, exe, loader=None):
        self.folder = Path(release) / "bin" / "native"
        self.exe, self.loader = Path(exe), Path(loader) if loader else None
        self.put_loader = False

    def restore(self):
        kept = self.folder / KEPT
        if kept.is_file():
            os.replace(kept, self.folder / EXE)

    def __enter__(self):
        self.restore()  # a run that was cut off left it
        os.replace(self.folder / EXE, self.folder / KEPT)
        try:
            shutil.copyfile(self.exe, self.folder / EXE)
            if self.loader and not (self.folder / self.loader.name).exists():
                shutil.copyfile(self.loader, self.folder / self.loader.name)
                self.put_loader = True
        except BaseException:
            self.restore()
            raise
        return self

    def __exit__(self, *_):
        for _try in range(20):  # Windows holds a program's file for a moment after it has ended
            try:
                self.restore()
                if self.put_loader:
                    (self.folder / self.loader.name).unlink(missing_ok=True)
                return
            except PermissionError:
                time.sleep(0.5)
        print(f"note: {self.folder / KEPT} could not be put back yet; the next run does it", file=sys.stderr)


def bots_command(python, kind, staging, log, release=Path(), servers=None):
    """The bots' watcher and its environment: it finds the game by itself and fills each activity as it loads."""
    env = {"D1_RUN_STAGING": str(staging), "D1_SHAD_LOG": str(log)}
    env["CB_PVE_BOTS" if kind == "all" else "CB_NO_PVE_BOTS"] = "1"
    # what walking maps are made with, from your own packages
    env.update(D1_SERVER_BIN=str(servers or release / "bin" / "servers"), D1_NODE=str(release / "bin" / "node" / "node.exe"),
               D1_UNPACKER=str(release / "tools" / "script-host" / "tools" / "unpack.mjs"))
    bodylab = REPO / "lab" / "crucible-bots" / "bodylab"
    # keys: each has a name of its own on the score board; without it they share yours, and nothing scores. people: and each is somebody, in a tree
    # that has them
    words = ["keys"] + (["people"] if (bodylab / "people.py").is_file() else [])
    return [str(python), str(bodylab / "matchbots.py"), *words], env


def report(log, vr=0, auto=False, receipt=None):
    """What a run's log says: the milestones, the trouble, the frame rate, and whether the run was good."""
    lines = log.splitlines()
    # Not in the script's own lines: they quote the texts it waits for, which the game may never have logged.
    first = lambda pattern: next((i for i, line in enumerate(lines) if not line.startswith("[auto]") and re.search(pattern, line)), None)
    reached = {name: first(pattern) is not None for name, pattern in MILESTONES + VR_MILESTONES.get(vr, [])}
    trouble = [name for name, pattern in TROUBLE if first(pattern) is not None]
    rates = [float(m.group(1)) for line in lines if (m := re.search(r"\[rate\] last \d+ s: ([\d.]+) frames/s", line))]
    played = None
    if auto:
        said = [line for line in lines if re.match(r"\[auto\] (?:PASS|FAIL)", line)]
        played = said[-1] if said else "[auto] the script did not come to an end"
    code = (receipt or {}).get("emulatorExitCode")
    if code not in (None, 0) and (receipt or {}).get("emulatorExitedByItself"):
        trouble.append(f"the game ended with exit code {code}")
    need = ["private network", "graphics", "first picture"] + [name for name, _ in VR_MILESTONES.get(vr, [])]
    good = not trouble and all(reached[n] for n in need) and (not auto or played.startswith("[auto] PASS"))
    return {"good": good, "reached": reached, "trouble": trouble, "script": played,
            "fps": {"average": round(sum(rates) / len(rates), 1), "lowest": min(rates), "readings": len(rates)} if rates else None}


def told(result):
    """The report as text."""
    out = ["GOOD" if result["good"] else "NOT GOOD"]
    out += [f"  {'yes' if ok else 'no ':3}  {name}" for name, ok in result["reached"].items()]
    out += [f"  trouble: {t}" for t in result["trouble"]]
    if result["script"]:
        out.append(f"  script: {result['script']}")
    if result["fps"]:
        out.append(f"  frames a second: {result['fps']['average']} on average, {result['fps']['lowest']} at the lowest ({result['fps']['readings']} readings)")
    return "\n".join(out)


def ended(boot):
    """The receipt of a run that is over, else None."""
    try:
        receipt = json.loads((boot / "receipt.json").read_text(encoding="utf-8-sig"))
    except (OSError, ValueError):
        return None
    return receipt if receipt.get("endedUtc") else None


def wait_for_end(boot, limit, sleep=time.sleep, clock=time.monotonic):
    """The receipt once the run is over; asks it to stop at the limit (boot/stop), and None when it doesn't."""
    stop_at, give_up = clock() + limit, clock() + limit + 90
    while clock() < give_up:
        if receipt := ended(boot):
            return receipt
        if clock() >= stop_at and boot.is_dir() and not (boot / "stop").exists():
            (boot / "stop").touch()
        sleep(1)
    return None


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--release", required=True, type=Path)
    p.add_argument("--exe", type=Path, default=REPO / "native" / "d1native.exe")
    p.add_argument("--loader", type=Path, help="openxr_loader.dll, for --vr (default: the one beside --exe)")
    p.add_argument("--auto")
    p.add_argument("--bots", choices=("pvp", "all"))
    p.add_argument("--python", default=sys.executable, help="the Python the bots run with (default: this one)")
    p.add_argument("--vr", type=int, choices=(0, 1, 2), default=0)
    p.add_argument("--session", choices=("orbit", "tower"), default="orbit")
    p.add_argument("--servers", type=Path)
    p.add_argument("--guardian", choices=("own", "geared", "new"), help="default: geared with --auto, else own")
    p.add_argument("--minutes", type=int, default=0, help="the longest the run may take (default: 30 with --auto, else no limit)")
    p.add_argument("--set", action="append", default=[], metavar="KEY=VALUE")
    p.add_argument("--dry-run", action="store_true", help="only say what the start script would do")
    a = p.parse_args(argv)
    release = a.release.resolve()
    pwsh = release / "bin" / "pwsh" / "pwsh.exe"
    start = release / "tools" / "launcher" / "Start-D1Session.ps1"
    try:
        for path, what in ((release / "bin" / "native" / EXE, "a release with the native runner"), (pwsh, "the release's PowerShell"),
                           (start, "the release's start script"), (a.exe, "the build to run (--exe)")):
            if not path.is_file() and not (path.name == EXE and path.with_name(KEPT).is_file()):
                raise ValueError(f"{what} is missing: {path}")
        text = settings_text(a.vr, a.set)
        script = auto_script(a.auto) if a.auto else None
        loader = a.loader or (a.exe.parent / "openxr_loader.dll")
        if a.vr and not loader.is_file():
            raise ValueError(f"--vr needs the OpenXR loader: {loader}")
        if a.servers:
            for own in ("d1-responder.exe", "d1-activity-host.exe", "shadnet-server.exe", "d1-oracle.exe"):
                if not (a.servers / own).is_file():
                    raise ValueError(f"--servers needs all the servers, and there is no {own} in {a.servers}")
        if a.bots and subprocess.run([a.python, "-c", "import numpy"], capture_output=True).returncode:
            raise ValueError(f"--bots needs numpy, which {a.python} doesn't have (pip install numpy, or name another with --python)")
    except ValueError as e:
        print(f"d1-native-run: {e}", file=sys.stderr)
        return 2

    minutes = a.minutes or (30 if script else 0)
    name = "native-" + time.strftime("%Y%m%d-%H%M%S")
    env = {k: v for k, v in os.environ.items() if not k.startswith("D1_") or k in ("D1_GAME", "D1_MANIFEST", "D1_WORKSPACE", "D1_STAGING")}
    env.update(D1_LAUNCHER_NATIVE="1", D1_SHADPS4=str(release / "bin" / "native"), D1_LAUNCHER_SERVERS="this-pc", D1_NO_ERROR_BOX="1")
    if script:
        env["D1_AUTO"] = str(script)
    if a.servers:
        env["D1_SERVER_BIN"] = str(a.servers.resolve())
    staging = subprocess.run([str(pwsh), "-NoProfile", "-File", str(release / "tools" / "ps4_setup" / "D1Paths.ps1"), "Staging"],
                             env=env, capture_output=True, text=True)
    if not a.dry_run and staging.returncode:
        print("d1-native-run: this PC isn't set up yet. Run the release's Destiny.exe once: Setup, This PC, Set up everything.", file=sys.stderr)
        return 2
    live = None
    if script and not a.dry_run:
        live = live_folder(staging.stdout.strip(), script, {"name": name, "log": str(release / "bin" / "native" / "user" / "log" / "shad_log.txt")})
        if live:
            env["D1_AUTO_LIVE"] = str(live)
    settings = release / "tools" / "launcher" / f".{name}.env"
    profile = settings.with_name(f".{name}-guardian.env")
    guardian = guardian_profile(a.guardian or ("geared" if script else "own"), a.session, name, a.bots)
    if guardian:
        env["D1_LAUNCHER_PROFILE"] = str(profile)
    began = time.time()
    bots = None
    try:
        settings.write_text(text, encoding="utf-8")
        if guardian:
            profile.write_text(guardian, encoding="utf-8")
        with Borrowed(release, a.exe, loader if a.vr else None):
            cmd = [str(pwsh), "-NoProfile", "-File", str(start), "-Session", a.session, "-Name", name, "-Settings", str(settings),
                   "-Minutes", str(minutes)] + (["-DryRun"] if a.dry_run else [])
            code = subprocess.run(cmd, env=env).returncode
            if a.dry_run:
                return 0 if code == 0 else 2
            runs = sorted((Path(staging.stdout.strip()) / "full-game").glob(f"*-{name}"))
            if code or not runs:
                print("d1-native-run: the start script did not start the game (its reason is above)", file=sys.stderr)
                return 2
            boot = runs[-1] / "boot"
            if a.bots:
                words, own = bots_command(a.python, a.bots, staging.stdout.strip(), release / "bin" / "native" / "user" / "log" / "shad_log.txt",
                                          release, a.servers and a.servers.resolve())
                with open(runs[-1] / "bots.log", "w", encoding="utf-8") as out:
                    bots = subprocess.Popen(words, env=env | own, stdout=out, stderr=subprocess.STDOUT, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            receipt = wait_for_end(boot, minutes * 60 + 120 if minutes else 7 * 86400)
            save = Path(staging.stdout.strip()) / f"player-store-{name}"
            if guardian and receipt and save.is_dir():
                shutil.move(save, runs[-1] / "player-store")
    finally:
        if bots and bots.poll() is None:
            bots.terminate()
        settings.unlink(missing_ok=True)
        profile.unlink(missing_ok=True)
        if live:  # nobody takes steps any more: d1-pilot.py sees it by this
            (live / "answers.txt").unlink(missing_ok=True)
    log = boot / "emulator.log"
    result = report(log.read_text(encoding="utf-8", errors="replace") if log.is_file() else "", a.vr, bool(script), receipt)
    if receipt is None:
        result["good"] = False
        result["trouble"].append("the run did not end when asked")
    shots = Path(os.environ.get("LOCALAPPDATA", ".")) / "d1native" / "screenshots"
    result["screenshots"] = []
    for shot in sorted(shots.glob("*.*")) if shots.is_dir() else []:
        if shot.stat().st_mtime >= began:
            shutil.copyfile(shot, runs[-1] / shot.name)
            result["screenshots"].append(shot.name)
    (runs[-1] / "report.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(told(result))
    print(f"  screenshots: {len(result['screenshots'])}\n  everything: {runs[-1]}")
    return 0 if result["good"] else 1


if __name__ == "__main__":
    sys.exit(main())
