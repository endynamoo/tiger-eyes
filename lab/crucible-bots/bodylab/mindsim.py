# SPDX-License-Identifier: GPL-2.0-or-later
"""Offline: you walk through rooms with enemies, stop, fight, go down and get up, and your fireteam plays along, with CB_MIND 0 and 1 and the same dice.

What you do is a script and the same in every run (PLOT). The bots are brain.Brain.step() and brain.mind_tick() as in the game, in the mock world of fightsim.py.
NOT a model of Destiny: everything fightsim.py leaves out is left out here too. New here: enemies sleep until they have somebody in sight or are hit, they shoot
at you as well, and you shoot back but only go down where the script says so. One pack stands in a side room beside your way: nobody needs to go there.
And on one spot, where you stop for a while, something kills every few seconds that no picture shows: no enemy, no hit (LASER).
So the numbers say what the choices do, one way against the other, not how it will go in the game.

  python3 mindsim.py [--runs 3] [--seed 1] [--bots 4] [--foes 1.0] [--jobs 3]       both ways, a table. --foes: how much more they take and deal out
  python3 mindsim.py --mind 0|1 [--log | --json] [--seed 1] [--bots 4] [--foes 1.0]  one run, with everything that was said, or as numbers"""
import argparse
import json
import math
import os
import random
import struct
import subprocess
import sys
import time
import types

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fightsim                  # noqa: E402
import gaze                      # noqa: E402
import people                    # noqa: E402

DT, FOE_HEALTH, FOE_DAMAGE = fightsim.DT, fightsim.FOE_HEALTH, fightsim.FOE_DAMAGE
FLOOR = (-14, -22, 150, 22)
# four rooms in a row and one beside the corridor: x0, y0, x1, y1
WALLS = [(20, -22, 22, -2), (20, 4, 22, 22),                        # a door from the first room to the second
         (34, 6, 38, 12), (40, -16, 44, -10),                       # cover
         (60, -22, 84, -4), (60, 4, 62, 22), (66, 4, 84, 6), (82, 6, 84, 22),      # a corridor, and the side room with its door
         (92, -8, 96, -2), (98, 12, 102, 16),
         (116, -22, 118, -12), (116, -4, 118, 22),                  # a door to the last room
         (126, 2, 130, 6)]
PACKS = [((48, -5), 4), ((78, 17), 4), ((107, 7), 5), ((105, -17), 3), ((140, 2), 5)]         # where, how many
STRONG = {4: 2.5}                                                   # which pack: how much more each of it can take
SIDE_ROOM = (62, 6, 82, 22)                                         # where it stands
LASER = ((47.0, 1.0), 3.5, 5.0)                                     # where; m round it; s from one time to the next. You it does not touch
START = (0.0, 0.0)
# what you do. go: walk there, fight: shoot whoever is in sight until nobody is (so many seconds at most), wait, down: fall in the middle of the next fight
PLOT = [('wait', 10), ('go', (12, 0)), ('go', (25, 1)), ('fight', 40), ('go', (42, 0)), ('wait', 50), ('go', (58, 0)), ('go', (80, 0)), ('go', (89, 2)),
        ('down', 6), ('fight', 45), ('wait', 6), ('go', (100, -8)), ('fight', 30), ('go', (112, -8)), ('go', (121, -8)), ('fight', 50), ('wait', 15), ('go', (100, -7))]
YOUR_PACE, YOUR_SHOTS, YOUR_AIM = 5.5, 3.0, 0.45                    # m/s; a second; how often you hit
SLEEPS_M, WAKES_S = 32.0, 0.7                                       # they notice whom they have in sight this near for so long
GET_UP_S, BY_YOURSELF_S = 2.0, 30.0                                 # held by a bot beside you; else
KINDS = ('sherpa', 'grinder', 'sweat', 'casual', 'grinder')
APART = 25.0


class World(fightsim.World):
    def __init__(self, brain, seed, bots):
        super().__init__(brain, seed, bots)
        self.men[0].pos = [*START, 0.0]
        self.pack = {}
        k = 0
        for n, (_, many) in enumerate(PACKS):
            for _ in range(many):
                e = ('e', 100 + k)
                self.pack[e], k = n, k + 1
                self.foes[e]['health'] *= STRONG.get(n, 1.0)
        self.awake, self.seen_for = {}, {}                          # pack: who woke it; (pack, man): since when he is in sight
        self.plot, self.step_t, self.quiet_t = list(PLOT), self.now, None
        self.falls, self.fell, self.held, self.lay = None, None, 0.0, []
        self.your_shot, self.your_hits, self.your_kills = 0.0, 0, 0
        self.laser_t, self.lasered = self.now + LASER[2], 0
        self.sums = dict.fromkeys(('men', 'far', 'apart', 'heels', 'near', 'stand', 'stood', 'strayed'), 0.0)
        self.on, self.turns, self.said, self.fired, self.by = {}, 0, [], -99.0, {}

    def read(self, at, n):
        """The view, up and down as well: the lock-on has it at the height it aims at."""
        i = (at >> 16) - 0x100
        man, b = self.men.get(i), self.by.get(i)
        if man is None or n != 12:
            return bytes(n)
        up = 0.0
        if b is not None and b.target and self.now - man.locked < 0.1:
            up = (b.target[1][2] + 1.1 - man.pos[2] - self.brain.GOD_EYE[0]) / max(0.5, math.dist(man.pos[:2], b.target[1][:2]))
        return struct.pack('<3f', math.cos(man.look), math.sin(man.look), up)

    # -- you --
    def path_to(self, to):
        if getattr(self, 'way_to', None) != to:
            self.way_to, self.way = to, [tuple(p[:2]) for p in self.brain.NAV.path(tuple(self.men[0].pos), (*to, 0.0))[1:]]
        return self.way

    def you_play(self, bots):
        """One step of the script."""
        you, now = self.men[0], self.now
        self.doing = 'end' if not self.plot else self.plot[0][0]
        if self.fell is not None:
            self.doing = 'lies'
            by = [b for b in bots if self.men[b.i].dead_t is None and math.dist(self.men[b.i].pos[:2], you.pos[:2]) < self.brain.REVIVE_NEAR
                  and self.men[b.i].action.get(0x04, 0) & self.brain.INTERACT]
            self.held = self.held + DT if by else 0.0
            if self.held >= GET_UP_S or now - self.fell > BY_YOURSELF_S:
                self.lay.append((now - self.fell, self.held >= GET_UP_S))
                self.fell, self.step_t, self.quiet_t = None, now, None
            return
        if not self.plot:
            return
        what, much = self.plot[0]
        done, you.v = False, (0.0, 0.0)
        if what == 'down':
            self.falls = much
            done = True
        elif what == 'wait':
            done = now - self.step_t > much
        elif what == 'go':
            way = self.path_to(much)
            while way and math.dist(way[0], you.pos[:2]) < 0.4:
                way.pop(0)
            done = not way
            if way:
                a = math.atan2(way[0][1] - you.pos[1], way[0][0] - you.pos[0])
                you.look, you.v = a, (math.cos(a) * YOUR_PACE, math.sin(a) * YOUR_PACE)
                you.pos[0], you.pos[1] = you.pos[0] + you.v[0] * DT, you.pos[1] + you.v[1] * DT
            self.shoot_back(18.0)
        elif what == 'fight':
            if self.shoot_back(45.0):
                self.quiet_t = None
            elif self.quiet_t is None:
                self.quiet_t = now
            if self.falls is not None and now - self.step_t > self.falls:
                self.fell, self.falls, self.held = now, None, 0.0
                return
            done = self.quiet_t is not None and now - self.quiet_t > 3.0 or now - self.step_t > much
        if done:
            self.plot.pop(0)
            self.step_t, self.quiet_t = now, None

    def shoot_back(self, reach):
        """You shoot at the nearest one in sight. Is there one?"""
        you = self.men[0]
        by = [(math.dist(you.pos[:2], self.brain.ENEMIES[e]['pos'][:2]), e) for e in self.foes]
        by = [(d, e) for d, e in sorted(by) if d < reach and not fightsim.crosses(you.pos, self.brain.ENEMIES[e]['pos'])]
        if not by:
            return False
        at = self.brain.ENEMIES[by[0][1]]['pos']
        you.look, self.fired = math.atan2(at[1] - you.pos[1], at[0] - you.pos[0]), self.now
        if self.now >= self.your_shot:
            self.your_shot = self.now + 1.0 / YOUR_SHOTS
            if self.dice.random() < YOUR_AIM:
                self.wake(self.pack[by[0][1]], 0)
                self.foes[by[0][1]]['health'] -= fightsim.BOT_DAMAGE
                if self.foes[by[0][1]]['health'] <= 0:
                    del self.foes[by[0][1]], self.brain.ENEMIES[by[0][1]]
                    self.your_kills += 1
        return True

    # -- them --
    def wake(self, pack, by):
        """by: who was seen or shot first. Did you know of them then?"""
        if pack not in self.awake:
            you = self.men[0].pos
            self.awake[pack] = (by, by == 0 or any(math.dist(you[:2], self.brain.ENEMIES[e]['pos'][:2]) < 45.0 and not fightsim.crosses(you, self.brain.ENEMIES[e]['pos'])
                                                  for e in self.foes if self.pack[e] == pack))

    def shot_at(self, bots):
        by, there = {b.i: b for b in bots}, [i for i, m in self.men.items() if m.dead_t is None and not (i == 0 and self.fell is not None)]
        for e, foe in list(self.foes.items()):
            at, n = self.brain.ENEMIES[e]['pos'], self.pack[e]
            reach = fightsim.FOE_SEES if n in self.awake else SLEEPS_M
            for i in self.men:
                if i in there and math.dist(at[:2], self.men[i].pos[:2]) < reach and not fightsim.crosses(at, self.men[i].pos):
                    foe['sees'].setdefault(i, self.now)
                else:
                    foe['sees'].pop(i, None)
            seen = [i for i, t in foe['sees'].items() if self.now - t > (0.5 if n in self.awake else WAKES_S)]
            if not seen:
                continue
            i = min(seen, key=lambda j: math.dist(at[:2], self.men[j].pos[:2]))
            self.wake(n, i)
            if self.now < foe['next']:
                continue
            man, foe['next'] = self.men[i], self.now + self.dice.uniform(0.7, 1.3) / fightsim.FOE_SHOTS
            d, a = math.dist(at[:2], man.pos[:2]), math.atan2(man.pos[1] - at[1], man.pos[0] - at[0])
            across = abs(-math.sin(a) * man.v[0] + math.cos(a) * man.v[1])
            if self.dice.random() < max(0.08, 0.75 - 0.013 * d) * max(0.35, 1.0 - 0.11 * across):
                if i == 0:
                    self.your_hits += 1
                else:
                    self.hurt(by[i], man, e)

    def laser(self, bots):
        if self.now < self.laser_t:
            return
        self.laser_t = self.now + LASER[2]
        for b in bots:
            man = self.men[b.i]
            if man.dead_t is None and math.dist(man.pos[:2], LASER[0]) < LASER[1]:
                man.dead_t = self.now
                self.lasered += 1

    def shoot(self, b, man, run):
        was = self.hits
        super().shoot(b, man, run)
        if self.hits > was and b.last_dmg[0] in self.pack:
            self.wake(self.pack[b.last_dmg[0]], b.i)

    # -- one step of it, in the order of run_team --
    def step(self, bots):
        fightsim.CLOCK[0] += DT
        brain, now, you = self.brain, self.now, self.men[0]
        self.you_play(bots)
        for b in bots:
            man = self.men[b.i]
            if man.dead_t is not None and now - man.dead_t > 6.0 and self.fell is None:         # (back beside you, as run_team has it: only while you stand)
                spots = [(you.pos[0] + x, you.pos[1] + y) for x in (-3, 3, -5, 5, 0) for y in (-3, 3, 0)]
                spots = [p for p in spots if not fightsim.solid(*p) and not fightsim.crosses(you.pos, p)] or [tuple(you.pos[:2])]
                self.men[b.i] = fightsim.Body(self.dice.choice(spots))
                b.trail, b.dmg_taken, b.state = [], [], 'roam'
            elif man.dead_t is None and now - man.hit_t > fightsim.BACK_AFTER:
                man.health = min(fightsim.HEALTH[0], man.health + fightsim.BACK_RATE * DT)
        for e in brain.ENEMIES.values():
            e['pos_t'] = now
        brain.POSES.clear()
        brain.POSES.update({i: tuple(m.pos) if m.dead_t is None else None for i, m in self.men.items()})
        if self.fell is not None:
            brain.POSES[0] = None
        brain.YOU_FIRED[0] = self.fired
        brain.P0_AIM[0] = (brain.POSES[0], (math.cos(you.look), math.sin(you.look), 0.0), 1.6)
        brain.you_down_update(now, dict(brain.POSES), [b.i for b in bots], self.said.append)
        self.sight(bots)
        brain.mind_tick(bots, now, self.said.append)
        for b in bots:
            man = self.men[b.i]
            if man.dead_t is not None:
                continue
            try:
                b.step(now)
            except Exception as e_:  # noqa: BLE001
                said = f'{type(e_).__name__}: {e_}'
                self.errors[said] = self.errors.get(said, 0) + 1
                if os.environ.get('SIM_TB') and self.errors[said] == 1:
                    import traceback
                    traceback.print_exc()
                continue
            was = tuple(man.pos)
            self.shoot(b, man, self.move(b, man))
            self.note(b, man, math.dist(was, man.pos))
        self.shot_at(bots)
        self.laser(bots)

    def note(self, b, man, walked):
        s, d = self.sums, math.dist(man.pos[:2], self.men[0].pos[:2])
        s['men'] += DT
        s['far'] += d * DT
        s['apart'] += DT * (d > APART)
        s['heels'] += DT * (d < 1.6)
        s['strayed'] += DT * (SIDE_ROOM[0] < man.pos[0] < SIDE_ROOM[2] and SIDE_ROOM[1] < man.pos[1] < SIDE_ROOM[3])
        s['near'] += DT * any(i not in (0, b.i) and m.dead_t is None and math.dist(m.pos[:2], man.pos[:2]) < 1.6 for i, m in self.men.items())
        if self.doing == 'wait' and self.now - self.step_t > 4.0:
            s['stand'] += DT
            s['stood'] += walked
        on = b.target[0] if b.target else None
        if on is not None and self.on.get(b.i) not in (None, on):
            self.turns += 1
        if on is not None:
            self.on[b.i] = on


def stand_in(brain, w):
    """The game's own prompt and the clock on the wall, as far as the script needs them."""
    def interaction(game, i):
        man = w.men.get(i)
        near = i != 0 and w.fell is not None and man is not None and math.dist(man.pos[:2], w.men[0].pos[:2]) < brain.REVIVE_NEAR
        return {'prompt': near, 'held': w.held if near else 0.0, 'count': 0}
    brain.interaction = interaction


def play(mind, seed, bots, foes=1.0, log=False):
    """One run through the plot: a dictionary of what came of it."""
    fightsim.FLOOR, fightsim.WALLS, fightsim.PACKS = FLOOR, WALLS, PACKS
    fightsim.FOE_HEALTH, fightsim.FOE_DAMAGE = foes * FOE_HEALTH, foes * FOE_DAMAGE
    brain = fightsim.load(os.path.join(HERE, 'brain.py'))
    brain.MIND_ON = bool(mind)
    brain.time = types.SimpleNamespace(time=lambda: fightsim.CLOCK[0], sleep=time.sleep, strftime=time.strftime)
    nav = fightsim.walking_map(brain)
    w = World(brain, seed, bots)
    kinds = [KINDS[n % len(KINDS)] for n in range(bots)]
    for n, kind in enumerate(kinds):
        person = people.Person(people.NAMES[kind][n], kind)
        brain.WHO[n + 1] = people.Player(person, random.Random(100 * seed + n), crew=True)
    men = fightsim.wire(brain, nav, w)
    brain.LEASH_M = None                                            # (a strike has none)
    for b in men:
        w.by[b.i], b.eyes = b, gaze.Gaze(random.Random(1000 * seed + b.i), b.yaw)
    stand_in(brain, w)
    brain.mind_start(w.said.append, 'strike', 'a made-up strike')
    if brain.MIND[0]:
        brain.MIND[0].rng = random.Random(seed)
    ends = w.now + 480.0
    while w.plot and w.now < ends:
        w.step(men)
    s, mins = w.sums, max(1e-6, w.sums['men'] / 60.0)
    changes = sum(brain.MIND[0].changes.values()) if brain.MIND[0] else 0
    early = [n for n, (by, known) in w.awake.items() if not known]
    out = {'mind': mind, 'seed': seed, 'secs': round(w.now - 1000.0, 1), 'finished': not w.plot, 'far': s['far'] / s['men'], 'apart': 60.0 * s['apart'] / s['men'],
           'kills': w.kills, 'your_kills': w.your_kills, 'left': len(w.foes), 'deaths': w.deaths, 'lasered': w.lasered, 'your_hits': w.your_hits, 'early': len(early), 'strayed': s['strayed'],
           'lay': [round(t, 1) for t, _ in w.lay], 'got_up': sum(by for _, by in w.lay), 'heels': 100.0 * s['heels'] / s['men'], 'bunched': 100.0 * s['near'] / s['men'],
           'wander': 60.0 * s['stood'] / max(1e-6, s['stand']), 'targets': w.turns / mins, 'goals': changes / mins, 'errors': w.errors}
    if log:
        out['log'] = w.said + w.lines
    return out


ROWS = (('far', 'metres from you, on average', '{:.1f}'), ('apart', f'further than {APART:.0f} m from you, s a minute', '{:.1f}'), ('kills', 'kills by the bots', '{:.1f}'),
        ('your_kills', 'kills by you', '{:.1f}'), ('left', 'enemies left at the end', '{:.1f}'), ('deaths', 'deaths of bots by enemies', '{:.1f}'),
        ('lasered', 'deaths by what nobody sees', '{:.1f}'), ('your_hits', 'hits you took', '{:.1f}'),
        ('early', 'packs they woke that you did not know of', '{:.1f}'), ('strayed', 's in the side room, all together', '{:.0f}'), ('got_up', 'times a bot got you up (of one)', '{:.1f}'), ('lay_s', 's you lay there', '{:.1f}'),
        ('heels', '% of the time on your heels (1.6 m)', '{:.1f}'), ('bunched', '% of the time in each other (1.6 m)', '{:.1f}'),
        ('wander', 'm a minute they walk while you stand', '{:.0f}'), ('targets', 'changes of target, a minute and bot', '{:.1f}'),
        ('goals', 'changes of goal, a minute and bot', '{:.1f}'), ('secs', 's it took you', '{:.0f}'))


def both(runs, seed, bots, foes, jobs):
    """[runs with CB_MIND 0], [with 1]: each in a process of its own, for the brain keeps its state in its module."""
    todo = [(mind, seed + k) for k in range(runs) for mind in (0, 1)]
    out, going = {}, []
    low = {'creationflags': subprocess.BELOW_NORMAL_PRIORITY_CLASS} if os.name == 'nt' else {'preexec_fn': lambda: os.nice(10)}
    while todo or going:
        while todo and len(going) < max(1, min(4, jobs)):
            k = todo.pop(0)
            going.append((k, subprocess.Popen([sys.executable, os.path.abspath(__file__), '--mind', str(k[0]), '--seed', str(k[1]), '--bots', str(bots), '--foes', str(foes), '--json'],
                                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, **low)))
        k, p = going.pop(0)
        said, wrong = p.communicate()
        if p.returncode:
            raise RuntimeError(wrong[-2000:])
        out[k] = json.loads(said)
    return [out[0, seed + k] for k in range(runs)], [out[1, seed + k] for k in range(runs)]


def table(old, new):
    mean = lambda rs, key: sum(sum(r['lay']) if key == 'lay_s' else r[key] for r in rs) / len(rs)
    lines = [f'{"":46} {"CB_MIND=0":>10} {"CB_MIND=1":>10}   each run']
    for key, said, how in ROWS:
        one = lambda r: how.format(sum(r['lay']) if key == 'lay_s' else r[key])
        lines.append(f'{said:46} {how.format(mean(old, key)):>10} {how.format(mean(new, key)):>10}   {" ".join(map(one, old))} | {" ".join(map(one, new))}')
    wrong = {k: v for r in old + new for k, v in r['errors'].items()}
    lines.append(f'errors: {wrong or "none"}; went through to the end: {sum(r["finished"] for r in old)} and {sum(r["finished"] for r in new)} of {len(old)}')
    return '\n'.join(lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mind', type=int, choices=(0, 1)); ap.add_argument('--runs', type=int, default=3); ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--bots', type=int, default=4); ap.add_argument('--foes', type=float, default=1.0); ap.add_argument('--jobs', type=int, default=3)
    ap.add_argument('--json', action='store_true'); ap.add_argument('--log', action='store_true')
    a = ap.parse_args()
    if a.mind is not None:
        r = play(a.mind, a.seed, a.bots, a.foes, a.log)
        if a.json:
            print(json.dumps(r))
        else:
            for line in r.pop('log', ()):
                print(line)
            print(r)
        return
    t = time.time()
    old, new = both(a.runs, a.seed, a.bots, a.foes, a.jobs)
    print(table(old, new))
    print(f'{a.runs} runs each way, {a.bots} bots, enemies x {a.foes:g}, seeds {a.seed} to {a.seed + a.runs - 1}; {time.time() - t:.0f} s to work out')


if __name__ == '__main__':
    main()
