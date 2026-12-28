# SPDX-License-Identifier: GPL-2.0-or-later
"""Offline fight simulator: brain.Brain.step() of a few bots on patrol against packs of standing enemies, in a mock game. It compares
two ways to behave (--careful 0 and 1, or --brain with another copy of brain.py) with the same dice, and finds broken code paths while the
game is not running. NOT a model of Destiny. Every number of the fight below (health, damage, how often a shot hits, when health comes
back) is ours, picked so that a bot that stands among a pack dies in several seconds. What it leaves out:
  heights, jumps, edges and falls; armour (--health: how much a bot has); cover lower than a wall; enemies that walk, charge, throw grenades or call for more;
  grenades, supers, melee and heavy weapons of the bots; you, who stands at the start and does nothing; revives;
  and above all: here every hit on a bot is reported. The game reports an enemy's hits on a bot too (patrol, 27 Dec); whether all of them, nobody has counted.
So: fewer deaths here says that the choices do what they are meant to do, not how many fewer there will be in the game.

  python3 fightsim.py [--careful 0|1] [--brain PATH] [--runs 6] [--secs 60] [--bots 6] [--seed 1]
                      [--health 200] [--json]"""
import argparse, importlib.util, json, math, os, random, struct, sys, time, types

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import actions, firetest, godaim, goto, navmesh      # noqa: E402

DT = 1 / 25.0
CLOCK = [1000.0]
WALLS = [(18, -14, 21, -5), (20, 6, 23, 15), (33, -4, 36, 4), (30, -22, 38, -19), (44, 16, 52, 19), (52, -18, 55, -8), (58, 2, 61, 10)]    # x0, y0, x1, y1
PACKS = [((44, -8), 4), ((47, 9), 4), ((72, -2), 5)]
FLOOR = (-12, -30, 90, 30)
HEALTH, BACK_AFTER, BACK_RATE = [200.0], 5.0, 60.0            # health of a bot; seconds without a hit before it comes back; how much a second
BOT_DAMAGE, BOT_SHOTS, MAGAZINE, RELOAD = 25.0, 5.0, 24, 1.8  # a hit; shots a second; rounds; seconds
FOE_HEALTH, FOE_DAMAGE, FOE_SHOTS, FOE_SEES = 150.0, 16.0, 1.1, 45.0
WALK, SPRINT, TURN = 5.0, 7.5, 9.0                            # m/s, m/s, rad/s


def crosses(a, b):
    """Is there a wall between two places?"""
    for x0, y0, x1, y1 in WALLS:
        t0, t1 = 0.0, 1.0
        for p, d, lo, hi in ((a[0], b[0] - a[0], x0, x1), (a[1], b[1] - a[1], y0, y1)):
            if abs(d) < 1e-9:
                if not lo <= p <= hi:
                    t0, t1 = 1.0, 0.0
                continue
            u, v = sorted(((lo - p) / d, (hi - p) / d))
            t0, t1 = max(t0, u), min(t1, v)
        if t0 < t1:
            return True
    return False


def solid(x, y):
    return any(x0 < x < x1 and y0 < y < y1 for x0, y0, x1, y1 in WALLS) or not (FLOOR[0] < x < FLOOR[2] and FLOOR[1] < y < FLOOR[3])


def walking_map(brain):
    """The floor in squares of 1 m, joined to strips, with holes where the walls are, as the bots get it from the game's own map."""
    verts, polys, at = [], [], {}

    def corner(x, y):
        if (x, y) not in at:
            at[(x, y)] = len(verts)
            verts.append((float(x), float(y), 0.0))
        return at[(x, y)]
    for x in range(FLOOR[0], FLOOR[2], 2):
        for y in range(FLOOR[1], FLOOR[3], 2):
            if not solid(x + 1, y + 1):
                polys.append((corner(x, y), corner(x + 2, y), corner(x + 2, y + 2), corner(x, y + 2)))
    nav = brain.GameNav.__new__(brain.GameNav)
    nav.nm = navmesh.NavMesh([navmesh.Tile('floor', verts, polys)])
    nav.NoRoute, nav.CELL, nav.c, nav.areas, nav.let_down_done, nav.complete, nav.cells = navmesh.NoRoute, navmesh.CELL, nav.nm.polys, {}, set(), True, {}
    return nav


class Body:
    def __init__(self, at):
        self.pos, self.yaw, self.look, self.action, self.locked = [*at, 0.0], 0.0, 0.0, {}, -9.0
        self.health, self.hit_t, self.mag, self.reload_t, self.shot_t, self.dead_t, self.v = HEALTH[0], -99.0, MAGAZINE, None, 0.0, None, (0.0, 0.0)
        self.seen_t = {}


class LockOn:
    """The in-game aim, taken as working: the body turns to its target at its own rate."""
    def __init__(self, world):
        self.w = world

    def aim_at(self, i, *a, **k):
        self.w.men[i].locked = self.w.now
        return True

    def aim(self, *a, **k):
        return False

    def clear(self, i):
        pass

    def eye_only(self, *a):
        pass

    def sane(self, i):
        return True

    def ticks(self, i):
        return 9


class World:
    def __init__(self, brain, seed, bots):
        self.brain, self.dice = brain, random.Random(seed)
        CLOCK[0] = 1000.0
        random.seed(seed)
        self.men = {0: Body((0.0, 0.0))}
        for i in range(1, bots + 1):
            self.men[i] = Body((2.0 + (i % 3) * 2.0, (i - bots / 2) * 1.5))
        self.kills = self.deaths = self.shots = self.hits = 0
        self.lines, self.errors = [], {}
        brain.ENEMIES.clear()
        self.foes = {}
        for (x, y), n in PACKS:
            for k in range(n):
                eid, a = ('e', 100 + len(self.foes)), 2 * math.pi * k / n
                self.foes[eid] = {'health': FOE_HEALTH, 'next': self.now + self.dice.random(), 'sees': {}}
                brain.ENEMIES[eid] = {'pos': [x + 3.0 * math.cos(a), y + 3.0 * math.sin(a), 0.0], 'pos_t': self.now, 'vel': (0.0, 0.0, 0.0), 'seen': self.now,
                                      'type': 'pack', 'th': 0x5000 + eid[1], 'bursts': False}
        self.asked = []

    now = property(lambda self: CLOCK[0])

    # ---- what the brain reads of the game
    def read(self, at, n):
        man = self.men.get((at >> 16) - 0x100)
        if man is not None and n == 12:
            return struct.pack('<3f', math.cos(man.look), math.sin(man.look), 0.0)
        return bytes(n)

    def u(self, at, fmt='I'):
        man = self.men.get((at >> 16) - 0x200)
        return 0 if man is None else man.mag if (at & 0xFFFF) == firetest.MAGAZINE else 150

    def act_set(self, i, over):
        self.men[i].action = dict(over)

    # ---- one step of it
    def sight(self, bots):
        """As run_team asks: the target and the two nearest; the answer comes with the next step."""
        for b, eid in self.asked:
            if eid in self.brain.ENEMIES and self.men[b.i].dead_t is None:
                b.los_seen[eid] = (0 if crosses(self.men[b.i].pos, self.brain.ENEMIES[eid]['pos']) else 1, self.now)
                if b.los_seen[eid][0]:
                    self.brain.SPOTTED[0, eid] = self.now
                if b.los_seen[eid][0] and b.target and b.target[0] == eid:
                    b.seen_t = self.now
        self.asked = []
        for b in bots:
            me, on = self.men[b.i].pos, b.target[0] if b.target else None
            near = sorted((k for k in self.brain.ENEMIES if k != on), key=lambda k: math.dist(me[:2], self.brain.ENEMIES[k]['pos'][:2]))[:2]
            self.asked += [(b, k) for k in ([on] if on in self.brain.ENEMIES else []) + near]

    def move(self, b, man):
        a = man.action
        man.yaw = a.get(0x08, man.yaw)
        turn = self.brain.wrap(man.yaw - man.look)
        man.look = self.brain.wrap(man.look + max(-TURN * DT, min(TURN * DT, turn)))
        fwd, side, run = a.get(0x20, 0.0), a.get(0x24, 0.0), a.get(0x38, 0) & 1 and a.get(0x20, 0.0) > 0.5
        n, speed = max(1.0, math.hypot(fwd, side)), SPRINT if run else WALK
        vx = (math.cos(man.look) * fwd - math.sin(man.look) * side) * speed / n
        vy = (math.sin(man.look) * fwd + math.cos(man.look) * side) * speed / n
        was = tuple(man.pos)
        for dx, dy in ((vx, vy), (vx, 0.0), (0.0, vy)):                  # (along a wall it slides)
            if not solid(man.pos[0] + dx * DT, man.pos[1] + dy * DT):
                man.pos[0] += dx * DT
                man.pos[1] += dy * DT
                break
        man.v = ((man.pos[0] - was[0]) / DT, (man.pos[1] - was[1]) / DT)
        return run

    def shoot(self, b, man, run):
        a = man.action
        if a.get(0x78) and man.reload_t is None and man.mag < MAGAZINE:
            man.reload_t = self.now + RELOAD
        if man.reload_t is not None:
            if self.now >= man.reload_t:
                man.mag, man.reload_t = MAGAZINE, None
            return
        if run or not a.get(0x04, 0) & self.brain.FIRE or man.mag <= 0 or self.now < man.shot_t or not b.target or b.target[0] not in self.foes:
            return
        eid = b.target[0]
        at = self.brain.ENEMIES[eid]['pos']
        d = math.dist(man.pos[:2], at[:2])
        man.mag, man.shot_t, self.shots = man.mag - 1, self.now + 1 / BOT_SHOTS, self.shots + 1
        off = abs(self.brain.wrap(math.atan2(at[1] - man.pos[1], at[0] - man.pos[0]) - man.look))
        if crosses(man.pos, at) or off > 0.15 or self.dice.random() > max(0.05, 0.40 - 0.007 * d) * (0.8 if math.hypot(*man.v) > 3.0 else 1.0):
            return
        self.hits += 1
        b.on_hit(eid)
        b.last_dmg = (eid, self.now)
        b.dmg_pve.append((self.now, BOT_DAMAGE))
        self.foes[eid]['health'] -= BOT_DAMAGE
        if self.foes[eid]['health'] <= 0:
            del self.foes[eid], self.brain.ENEMIES[eid]
            self.kills += 1

    def shot_at(self, bots):
        """Every enemy shoots at the nearest one it has seen for half a second; who runs across is hit less, who is far off too."""
        by = {b.i: b for b in bots}
        for eid, foe in list(self.foes.items()):
            at = self.brain.ENEMIES[eid]['pos']
            for i, man in self.men.items():
                there = i in by and man.dead_t is None and math.dist(at[:2], man.pos[:2]) < FOE_SEES and not crosses(at, man.pos)
                foe['sees'][i] = foe['sees'].get(i, self.now) if there else None
                if not there:
                    foe['sees'].pop(i)
            seen = [i for i, t in foe['sees'].items() if self.now - t > 0.5]
            if not seen or self.now < foe['next']:
                continue
            i = min(seen, key=lambda j: math.dist(at[:2], self.men[j].pos[:2]))
            man, foe['next'] = self.men[i], self.now + self.dice.uniform(0.7, 1.3) / FOE_SHOTS
            d = math.dist(at[:2], man.pos[:2])
            a = math.atan2(man.pos[1] - at[1], man.pos[0] - at[0])
            across = abs(-math.sin(a) * man.v[0] + math.cos(a) * man.v[1])
            if self.dice.random() < max(0.08, 0.75 - 0.013 * d) * max(0.35, 1.0 - 0.11 * across):
                self.hurt(by[i], man, eid)

    def hurt(self, b, man, eid):
        left = man.health
        man.health, man.hit_t = left - FOE_DAMAGE, self.now
        if hasattr(self.brain, 'enemy_hit_on'):          # the way a hit takes in run_team (an older brain.py drops it, as it did in the game)
            record = bytearray(0x100)
            struct.pack_into('<3f', record, 0x10, man.pos[0], man.pos[1], man.pos[2] + 1.2)
            struct.pack_into('<4f', record, 0x30, left, 0.0, FOE_DAMAGE, 0.0)
            struct.pack_into('<2I', record, 0x78, 0x9000 + b.i, self.brain.ENEMIES[eid]['th'])
            u_ = struct.unpack('<64I', record)
            hit = self.brain.enemy_hit_on(u_, struct.unpack('<64f', record), None, 0.0, {0x9000 + i: i for i in self.men}, self.brain.POSES)
            if hit is not None:
                self.brain.hit_taken(b, hit, u_[0x7C // 4], self.now)
        if man.health <= 0:
            self.deaths += 1
            man.dead_t = self.now
            if hasattr(self.brain, 'death_line'):
                self.lines.append(self.brain.death_line(b, tuple(man.pos), 0, self.now))

    def step(self, bots):
        CLOCK[0] += DT
        for b in bots:
            man = self.men[b.i]
            if man.dead_t is not None and self.now - man.dead_t > 6.0:       # back beside you, as run_team does it
                self.men[b.i] = Body((self.dice.uniform(-6, 6), self.dice.uniform(-6, 6)))
            elif man.dead_t is None and self.now - man.hit_t > BACK_AFTER:
                man.health = min(HEALTH[0], man.health + BACK_RATE * DT)
        for e in self.brain.ENEMIES.values():
            e['pos_t'] = self.now
        self.brain.POSES.clear()
        self.brain.POSES.update({i: tuple(m.pos) if m.dead_t is None else None for i, m in self.men.items()})
        self.sight(bots)
        for b in bots:
            man = self.men[b.i]
            if man.dead_t is not None:
                continue
            try:
                b.step(self.now)
            except Exception as e_:  # noqa: BLE001
                said = f'{type(e_).__name__}: {e_}'
                self.errors[said] = self.errors.get(said, 0) + 1
                if os.environ.get('SIM_TB') and self.errors[said] == 1:
                    import traceback
                    traceback.print_exc()
                continue
            self.shoot(b, man, self.move(b, man))
        self.shot_at(bots)


def load(path):
    spec = importlib.util.spec_from_file_location('brain', path)
    brain = importlib.util.module_from_spec(spec)
    sys.modules['brain'] = brain
    spec.loader.exec_module(brain)
    return brain


def wire(brain, nav, w):
    """Put the brains into that world: what they read and write of the game is its. The brains, one for each of its men but you."""
    game = types.SimpleNamespace(p=types.SimpleNamespace(read=w.read, u=w.u, write=lambda a, d: None), base=0, g={})
    actions.pose = lambda g, i: None if i not in w.men or w.men[i].dead_t is not None else (list(w.men[i].pos), [0, 0, 0, 1])
    actions.unit_record = lambda g, i: (0, 0x100 + i)
    goto._object = lambda p, base, h: h << 16
    firetest.held_weapon = lambda g, i: (0x200 + i) << 16
    firetest.held_handle = lambda g, i: 0x77
    brain.body_object = lambda g, i: 0
    godaim.pos_addr = lambda g, i: 1
    brain.FOLLOW = brain.PVE = brain.PVE_ONLY = True
    brain.LEASH_M, brain.NAV, brain.GODAIM = 60.0, nav, LockOn(w)
    brain.Brain.aim_side = (0.0, 0.0)
    brain.Brain.enemy_aim_addr = lambda self, tgt: (1, 1.1)
    brain.Brain.enemy_aim_point = lambda self, tgt: (*tgt[1][:2], tgt[1][2] + 1.1)
    for table in (brain.SC, brain.HOT_CELLS):
        for k in [k for k, v in table.items() if isinstance(v, (int, float))]:
            table[k] = 0
    act = types.SimpleNamespace(set=w.act_set, action=lambda i: bytes(0xE0))
    memory = {}
    brain.WAIM, brain.WRANGE, brain.JUMPS = {}, {}, {}
    brain.KNIFE = {'cd': 30.0}
    brain.WEAP.bind(memory)
    men = [brain.Brain(game, i, act, memory.setdefault(str(i), {})) for i in w.men if i != 0]
    brain.BRAINS[:] = men
    return men


def play(brain, nav, seed, secs, bots):
    """One run: a dictionary of what came of it."""
    w = World(brain, seed, bots)
    men, states = wire(brain, nav, w), {}
    for _ in range(int(secs / DT)):
        w.step(men)
        for b in men:
            states[b.state] = states.get(b.state, 0) + 1
        if not w.foes:
            break
    n = sum(states.values())
    return {'seed': seed, 'secs': round(w.now - 1000.0, 1), 'kills': w.kills, 'deaths': w.deaths, 'shots': w.shots, 'hits': w.hits,
            'states': {k: round(100 * v / n) for k, v in states.items()}, 'errors': w.errors, 'lines': w.lines}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--careful', type=int, default=1); ap.add_argument('--brain', default=os.path.join(HERE, 'brain.py'))
    ap.add_argument('--runs', type=int, default=6); ap.add_argument('--secs', type=float, default=60.0); ap.add_argument('--bots', type=int, default=6)
    ap.add_argument('--health', type=float, default=HEALTH[0])
    ap.add_argument('--seed', type=int, default=1); ap.add_argument('--json', action='store_true')
    a = ap.parse_args()
    HEALTH[0] = a.health
    brain = load(a.brain)
    brain.PVE_CARE = bool(a.careful)
    nav = walking_map(brain)
    brain.time = types.SimpleNamespace(time=lambda: CLOCK[0], sleep=time.sleep, strftime=time.strftime)       # (the brain's clock is the simulator's)
    out = [play(brain, nav, a.seed + k, a.secs, a.bots) for k in range(a.runs)]
    if a.json:
        print(json.dumps(out))
        return
    for r in out:
        print(f"seed {r['seed']}: {r['secs']} s, {r['kills']} kills, {r['deaths']} deaths, {r['hits']} of {r['shots']} shots hit, states {r['states']}, errors {r['errors'] or 'none'}")
        for line in r['lines'][:3]:
            print('   ', line)
    mins = sum(r['secs'] for r in out) / 60
    print(f"careful {a.careful}: {sum(r['kills'] for r in out)} kills, {sum(r['deaths'] for r in out)} deaths in {mins:.1f} min of {a.bots} bots "
          f"({len(out)} runs; {sum(r['deaths'] for r in out) / max(1, sum(r['kills'] for r in out)):.2f} deaths a kill)")


if __name__ == '__main__':
    main()
