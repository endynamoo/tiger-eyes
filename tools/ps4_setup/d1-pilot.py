# SPDX-License-Identifier: GPL-2.0-or-later
"""Play a running d1native step by step: from a terminal, or from a program (an AI) that looks at the screenshots and decides.

    python tools/ps4_setup/d1-pilot.py start --release <tester release folder> [--exe native/d1native.exe] [d1-native-run.py's other options]
    python tools/ps4_setup/d1-pilot.py do "press cross" "wait 1" shot
    python tools/ps4_setup/d1-pilot.py stop

start   runs d1-native-run.py in the background (--auto live unless you name another script that ends with "live") and comes back when the game
        takes steps: in orbit, or with --auto live-title at the first picture.
do      sends steps, done one after the other. Each is answered: what it did, or why not (the steps after it are then skipped). The steps are d1auto.c's
        (press, hold, pad, point, turn, walk, where, until, tap, wait, shot), and
            click X Y [BUTTONS]   point there and press (cross unless you say otherwise)
        where X and Y, as for point, may be pixels of the last screenshot. A shot is answered with the picture's path. Some pages (the
        Crucible's) slide against the cursor: point, take another shot, and point again where the thing is then.
go      go X Y [Z]: to a place on the ground, along the bots' walking map of the world you are in (bodylab/navmesh-<world>.json, made when they join): round
        walls, over steps; as far as it gets, and it says where that is. go AHEAD RIGHT m: from where you stand and look, in metres.
orbit   answers whatever popups orbit begins with, until orbit itself is on the screen.
to      from orbit into an activity, whatever popups are in the way: to match (a Private Match, the lobby's own game and map), to devils-lair, to
        patrol-earth, to tower (not with a new Guardian, who may not go there yet). match alone is to match. Bots: lab/crucible-bots.
leave   from an activity back to orbit, by the Ghost's screen.
state   what the game is doing: its state, the menu and the Guardian's place, the frame rate, and the log's last lines.
stop    ends the run; its report is written as for any other.

Only for the servers on this PC, as d1-native-run.py. Exit code: 0 all steps were done, 1 one was not, 2 no game is taking steps.
"""
import argparse
import json
import math
import os
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d1paths

HERE = Path(__file__).resolve().parent
LIMIT = 30  # steps at once: d1auto.c takes 32


def picture_size(path):
    """The width and height of a PNG."""
    with open(path, "rb") as f:
        head = f.read(24)
    if head[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path} is not a PNG")
    return struct.unpack(">II", head[16:24])


def spans(size):
    """Where the game's 16:9 picture lies in a screenshot, which has the window's shape: (start, length) across and down."""
    wide, high = size
    across = min(wide, high * 16 / 9)
    down = across * 9 / 16
    return ((wide - across) / 2, across), ((high - down) / 2, down)


def fraction(word, span):
    """A place across or down the game's picture: a pixel of the last screenshot, or already 0 to 1 when it has a decimal point."""
    value = float(word)
    if "." not in word:
        if not span:
            raise ValueError("pixels need a screenshot first: take one, or say 0.0 to 1.0")
        value = (value - span[0]) / span[1]
    if not 0 <= value <= 1:
        raise ValueError(f"{word} is outside the picture")
    return f"{value:.4f}"


def translate(step, size):
    """A step as d1auto.c reads it: one or more lines."""
    words = step.split()
    if not words:
        raise ValueError("an empty step")
    if "\n" in step or "\r" in step:
        raise ValueError("one step is one line")
    if words[0] not in ("click", "point"):
        return [step.strip()]
    if not (len(words) == 3 or (words[0] == "click" and len(words) == 4)):
        raise ValueError(f"{words[0]} X Y{' [BUTTONS]' if words[0] == 'click' else ''}")
    across, down = spans(size) if size else (None, None)
    out = [f"point {fraction(words[1], across)} {fraction(words[2], down)}"]
    if words[0] == "click":
        out.append(f"press {words[3] if len(words) == 4 else 'cross'}")
    return out


def patience(line):
    """The longest a step can take, seconds."""
    w = line.split()
    at = {"until": 1, "tap": 3, "wait": 1, "press": 2, "hold": 4, "pad": 1, "walk": 3}.get(w[0])
    try:
        return float(w[at]) + 10 if at and len(w) > at else 10.0
    except ValueError:
        return 10.0  # it will be answered with what is wrong


class Game:
    """The game that takes steps, through its folder."""

    def __init__(self, folder):
        self.folder = Path(folder)

    def run(self):
        try:
            return json.loads((self.folder / "run.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return None

    def keep(self, **more):
        now = {**(self.run() or {}), **more}
        (self.folder / "run.json").write_text(json.dumps(now, indent=2) + "\n", encoding="utf-8")

    def answers(self):
        """{id: (done, what it said)}"""
        try:
            text = (self.folder / "answers.txt").read_text(encoding="utf-8", errors="replace")
        except OSError:
            return {}
        out = {}
        for line in text.splitlines(keepends=True):
            words = line.rstrip("\n").split(" ", 2)
            if line.endswith("\n") and len(words) >= 2:
                out[words[0]] = (words[1] == "ok", words[2] if len(words) == 3 else "")
        return out

    def takes_steps(self):
        """Ready, and not ended."""
        run = self.run()
        return bool(run and "0" in self.answers() and not run.get("ended"))

    def send(self, lines, alive=lambda: True, sleep=time.sleep, clock=time.monotonic):
        """Sends them together. [(line, done, said)], as far as there was an answer."""
        if len(lines) > LIMIT:
            raise ValueError(f"at most {LIMIT} steps at once")
        first = int((self.run() or {}).get("sent", 0)) + 1
        self.keep(sent=first + len(lines) - 1)
        with open(self.folder / "steps.txt", "a", encoding="utf-8", newline="\n") as f:
            f.write("".join(f"{first + i} {line}\n" for i, line in enumerate(lines)))
        ids = [str(first + i) for i in range(len(lines))]
        end = clock() + sum(map(patience, lines))
        while clock() < end:
            have = self.answers()
            if all(i in have for i in ids) or not alive():
                break
            sleep(0.05)
        have = self.answers()
        return [(line, *have.get(i, (False, "no answer: the game has ended or hangs"))) for i, line in zip(ids, lines)]


def game_here():
    return Game(d1paths.staging() / "live")


def pictures():
    return Path(os.environ.get("LOCALAPPDATA", ".")) / "d1native" / "screenshots"


def log_tail(path, size=400_000):
    try:
        with open(path, "rb") as f:
            f.seek(0, os.SEEK_END)
            f.seek(max(0, f.tell() - size))
            return f.read().decode("utf-8", "replace").splitlines()
    except OSError:
        return []


def last_said(path, text, part=4_000_000, longest=4096):
    """What follows that text where the log has it last, to the end of its line; None when it has it nowhere. It looks from the end back through all
    of it: the game may write many megabytes between two states. (A line that isn't whole yet doesn't count.)"""
    text = text.encode()
    try:
        with open(path, "rb") as f:
            end, behind = f.seek(0, os.SEEK_END), None
            while end > 0:
                at = max(0, end - part)
                f.seek(at)
                piece, end = f.read(end - at), at
                if behind is None:
                    if b"\n" not in piece:
                        continue
                    piece, behind = piece[:piece.rfind(b"\n") + 1], b""
                piece += behind
                if (found := piece.rfind(text)) >= 0:
                    return piece[found + len(text):].split(b"\n", 1)[0].replace(b"\0", b"").decode("utf-8", "replace").strip()
                behind = piece[:longest]
    except OSError:
        pass
    return None


def doing(path):
    """What the log says the game is doing: its state, and the latest frame rate."""
    state = (last_said(path, "state_manager: Entering state '") or "unknown").split("'")[0]
    rate = re.match(r"\d+ s: ([\d.]+) frames/s", last_said(path, "[rate] last ") or "")
    return f"state {state}" + (f", {rate[1]} frames a second" if rate else "")


def start(words):
    game = game_here()
    if "--auto" not in words:
        words = ["--auto", "live", *words]
    game.folder.mkdir(parents=True, exist_ok=True)
    for name in ("run.json", "answers.txt"):
        (game.folder / name).unlink(missing_ok=True)
    out = game.folder / "runner.log"
    with open(out, "w", encoding="utf-8") as f:
        runner = subprocess.Popen([sys.executable, "-u", str(HERE / "d1-native-run.py"), *words], stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                  creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0))
    while runner.poll() is None and not game.takes_steps():
        time.sleep(0.5)
    if runner.poll() is not None:
        print(f"the run ended before it took steps (exit code {runner.returncode}). {out} ends with:", file=sys.stderr)
        print("\n".join(out.read_bytes().replace(b"\0", b"").decode("utf-8", "replace").splitlines()[-15:]), file=sys.stderr)
        return 2
    print("the game takes steps now: " + doing(game.run()["log"]))
    return 0


def do(steps):
    game = game_here()
    if not game.takes_steps():
        print("no game is taking steps: d1-pilot.py start", file=sys.stderr)
        return 2
    try:
        size = game.run().get("picture")
        lines = [line for step in steps for line in translate(step, size)]
        done = game.send(lines, alive=game.takes_steps)
    except ValueError as e:
        print(f"d1-pilot: {e}", file=sys.stderr)
        return 1
    for line, ok, said in done:
        if ok and line.split()[0] == "shot":
            path = pictures() / said
            game.keep(picture=picture_size(path))
            said = str(path)
        print(f"{'ok' if ok else 'NO'}  {line}" + (f": {said}" if said else ""))
    print(doing(game.run()["log"]))
    return 0 if all(ok for _, ok, _ in done) else 1


WAIST = 1.1  # m: `where` tells the middle of the body, a walking map the floor (the bots' actions.pose of the same Guardian: 1.1 lower)


def place(said):
    """((x, y, z of the feet), facing in degrees) from what `where` said, or None."""
    m = re.search(r"at (\S+) (\S+) (\S+), facing (\S+)", said)
    return ((float(m[1]), float(m[2]), round(float(m[3]) - WAIST, 2)), float(m[4])) if m else None


def world_of(path):
    return (last_said(path, "successfully changed world to: ") or "").split(" ")[0] or None


def legs(points, jumps=(), longest=25.0):
    """Steps for a route: a walk to each of its corners, none longer than that, and a jump where the map has one."""
    out = []
    for k, (a, b) in enumerate(zip(points, points[1:])):
        if k in jumps:
            out.append("pad 0.5 cross 0 -1 0 0")
        far = math.dist(a[:2], b[:2])
        for n in range(1, max(1, math.ceil(far / longest)) + 1):
            t = n / max(1, math.ceil(far / longest))
            out.append(f"walk {a[0] + (b[0] - a[0]) * t:.2f} {a[1] + (b[1] - a[1]) * t:.2f} {2 + far / 3:.1f} 0.5")  # (a corner is passed, not cut)
    return out


def go(words):
    game = game_here()
    if not game.takes_steps():
        print("no game is taking steps: d1-pilot.py start", file=sys.stderr)
        return 2
    sys.path.insert(0, str(HERE.parents[1] / "lab" / "crucible-bots" / "bodylab"))
    import navmesh
    here = place(game.send(["where"], alive=game.takes_steps)[0][2])
    if not here:
        print("NO  where you stand is not known", file=sys.stderr)
        return 1
    (x, y, z), facing = here
    if words[-1:] == ["m"]:
        ahead, right, turn = float(words[0]), float(words[1]), math.radians(facing)
        to = (x + ahead * math.cos(turn) + right * math.sin(turn), y + ahead * math.sin(turn) - right * math.cos(turn), None)
    else:
        to = tuple(map(float, words[:3])) if len(words) > 2 else (*map(float, words[:2]), None)
    world = world_of(game.run()["log"])
    kept = HERE.parents[1] / "lab" / "crucible-bots" / "bodylab" / f"navmesh-{world}.json"
    if not kept.is_file():
        print(f"NO  there is no walking map of {world} yet: the bots make it when they join", file=sys.stderr)
        return 1
    import brain
    nm = brain.game_nav(str(kept)).nm
    floor = nm.locate_all(*to, 25.0, 1)  # the place itself, or the nearest floor to it
    if floor:
        to = floor[0][1]
    now, left, avoid = here, None, []
    for again in range(6):  # held up by a corner: a step back and aside, and a new way from there
        try:
            route = nm.route(now[0], to if to[2] is not None else to[:2], avoid=avoid)
        except navmesh.NoRoute as e:
            print(f"NO  no way there: {e}", file=sys.stderr)
            return 1
        end = route.points[-1]
        if not again:
            print(f"{route.length:.0f} m, {len(route.points)} corners")
        steps = legs(route.points, route.jumps)
        for k in range(0, len(steps), 8):
            if [1 for _, ok, _ in game.send(steps[k:k + 8], alive=game.takes_steps) if not ok]:
                break
        now = place(game.send(["where"], alive=game.takes_steps)[0][2])
        left = math.dist(now[0][:2], end[:2]) if now else None
        if left is None or left < 3:
            break
        ahead = min(route.points, key=lambda p: abs(math.dist(p[:2], now[0][:2]) - 1.5))  # what is in the way is there, or thereabouts
        avoid.append((ahead[0], ahead[1], navmesh.BLOCKER_R))
        print(f"held up at {now[0][0]:.1f} {now[0][1]:.1f} {now[0][2]:.1f}")
        game.send([f"pad 0.5 {'cross' if again > 2 else '-'} {-0.9 if again % 2 else 0.9} 0.6 0 0"], alive=game.takes_steps)
        now = place(game.send(["where"], alive=game.takes_steps)[0][2]) or now
    print(f"{'there' if left is not None and left < 3 else 'stopped'}: at " + (" ".join(f"{v:.1f}" for v in now[0]) + f", {left:.0f} m left" if now else "no place: down?"))
    return 0 if left is not None and left < 3 else 1


def clear_popups(send, most=40):
    """Answers what a new Guardian is told in orbit. True once orbit itself is on the screen."""
    quiet = 0
    for _ in range(most):
        said = send(["where"])[0][2]
        if said.startswith("menu popup") or said.startswith("menu prompt"):
            quiet = 0
            send(["press cross", "wait 1.5"])
        elif quiet:
            return True  # Circle has nothing left to close
        else:  # orbit, or a page over it that has a cursor too: Circle closes that one, and orbit doesn't mind it
            quiet = 1
            send(["press circle", "wait 1.5"])
    return False


def pick(x, y, wait=3):
    return [f"point {x} {y}", "wait 1", "press cross", f"wait {wait}"]


# From orbit: the Director, a page of it, what is on it, and Launch. Places as seen in 56578, where the page has slid to when the cursor is on them.
DIRECTOR, EARTH, LAUNCH = pick(0.1680, 0.7611), pick(0.5, 0.82), ["point 0.8250 0.7611", "wait 0.5", "press cross", "until 240 Entering state 'activity:in_world'"]
TO = {
    "match": DIRECTOR + pick(0.6656, 0.2111) + pick(0.5, 0.6722, 4) + LAUNCH,
    "devils-lair": DIRECTOR + EARTH + pick(0.4336, 0.5194, 4) + LAUNCH,
    "patrol-earth": DIRECTOR + EARTH + pick(0.4609, 0.6681, 4) + LAUNCH,
    "tower": DIRECTOR + pick(0.5, 0.52, 4) + LAUNCH,
}


def orbit():
    game = game_here()
    if not game.takes_steps():
        print("no game is taking steps: d1-pilot.py start", file=sys.stderr)
        return 2
    if not clear_popups(lambda lines: game.send(lines, alive=game.takes_steps)):
        print("NO  the popups in orbit don't end", file=sys.stderr)
        return 1
    print("orbit is on the screen")
    return 0


def leave():
    game = game_here()
    failed = [(line, said) for line, ok, said in game.send(["press circle", "wait 1", "press touchpad", "wait 1.5", "pad 6 triangle 0 0 0 0", "until 90 Entering state 'setup:orbit"],
                                                            alive=game.takes_steps) if not ok]
    print("not left: " + "; ".join(f"{line}: {said}" for line, said in failed) if failed else "in orbit")
    return 1 if failed else 0


def to(name):
    if orbit():
        return 1
    game = game_here()
    failed = [(line, said) for line, ok, said in game.send(TO[name], alive=game.takes_steps) if not ok]
    if failed:
        print("NO  {}: {}".format(*failed[0]), file=sys.stderr)
        return 1
    print("there: " + doing(game.run()["log"]))
    return 0


def state():
    game = game_here()
    if not game.takes_steps():
        print("no game is taking steps: d1-pilot.py start", file=sys.stderr)
        return 2
    print(game.send(["where"])[0][2])
    print(doing(game.run()["log"]))
    print("\n".join("  " + line[:200] for line in log_tail(game.run()["log"])[-12:]))
    return 0


def stop():
    game = game_here()
    if not game.takes_steps():
        print("no game is taking steps", file=sys.stderr)
        return 2
    ok = game.send(["end"])[0][1]
    game.keep(ended=True)
    print("the run is ending" if ok else "the game gave no answer: it may be gone already")
    return 0 if ok else 1


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["start"]:
        return start(argv[1:])  # its options are d1-native-run.py's
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="what", required=True)
    sub.add_parser("start", add_help=False)
    sub.add_parser("do").add_argument("steps", nargs="+", metavar="STEP")
    sub.add_parser("go").add_argument("place", nargs="+", metavar="X Y [Z]")
    sub.add_parser("orbit")
    sub.add_parser("leave")
    sub.add_parser("match")
    sub.add_parser("to").add_argument("where", choices=sorted(TO))
    sub.add_parser("state")
    sub.add_parser("stop")
    if argv[:1] == ["go"]:
        return go(argv[1:])  # (numbers below zero look like options)
    a = p.parse_args(argv)
    return do(a.steps) if a.what == "do" else {"orbit": orbit, "leave": leave, "match": lambda: to("match"), "to": lambda: to(a.where), "state": state, "stop": stop}[a.what]()


if __name__ == "__main__":
    sys.exit(main())
