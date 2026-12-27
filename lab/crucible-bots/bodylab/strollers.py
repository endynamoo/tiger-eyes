# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: no eboot addresses of its own; the words of a control action are brain.py's (its provenance note holds for them).
"""Guardians with nothing to do: in the Tower they walk about, stop somewhere, look round, and turn to you when you come close.

    strollers.py SECS N         N bots that bodylab.py has added (`bots:N`), on the walking map of CB_MAP_KEY, until you leave or SECS are over

Who they are comes from people.py (CB_PEOPLE), and with it how they do this: a sweat runs and hops from one errand to the next, a casual strolls and
stands about, a sherpa stops where others are, and whoever knows you stays nearer to you. Their errands are places on the floor that can be
walked to; where the vendors stand is not known here yet.

The numbers are ours, not measurements of players. Stroller itself reads and writes no game: it is told where everybody is and says what to press."""
import math
import os
import random
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
HZ = 20.0
JUMP = 0x30                                # brain.JUMP | brain.JUMP2
# kind: (how hard the stick is pushed, seconds at a stop from .. to, hops a minute on the way, how often a stop is where somebody already stands)
WAYS = {
    'sweat': (1.0, 3.0, 12.0, 9.0, 0.1),
    'grinder': (1.0, 6.0, 25.0, 3.0, 0.3),
    'sherpa': (0.8, 12.0, 45.0, 1.0, 0.7),
    'casual': (0.55, 15.0, 70.0, 2.0, 0.4),
}
TURN = math.radians(240)                   # a second, at most
CLOSE, MEET = 1.2, 4.5                     # m: a corner is passed; you have come up to somebody
STUCK_S = 1.5
AT_HUBS = 0.6                              # of the errands that are not to you lead to a place where people meet


def wrap(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


class Stroller:
    def __init__(self, player, rng, now, spot, hubs=()):
        """player: people.Player. spot(near, reach): a place to go to about there, or None. hubs: where people meet."""
        self.who, self.rng, self.spot, self.hubs = player, rng, spot, list(hubs)
        self.push, self.least, self.most, hops, self.company = WAYS[player.p.kind]
        self.hop_every = 60.0 / hops
        self.path, self.yaw, self.look, self.look_t = [], None, None, 0.0
        self.until = now + rng.uniform(0.5, 6.0)                 # (they don't all set off at once)
        self.hop_t = now + rng.expovariate(1.0 / self.hop_every)
        self.jump_until, self.moved, self.tries, self.walked = 0.0, None, 0, 0.0
        self.met, self.greet = False, None                       # greet: (from, to), when they look at you

    def plan(self, now, me, you, others, route):
        """A new errand: near you as often as they care to be, where people meet, where somebody stands, or anywhere."""
        r = self.rng.random()
        if you and r < 0.5 * self.who.near:
            about, reach = you, 18.0
        elif self.hubs and self.rng.random() < AT_HUBS:
            about, reach = self.rng.choice(self.hubs), 5.0
        elif others and self.rng.random() < self.company:
            about, reach = self.rng.choice(others), 5.0
        else:
            about, reach = me, 60.0
        to = self.spot(about, reach)
        self.path = (to and route(me, to)) or []
        self.moved, self.tries = (now, me), 0
        if not self.path:
            self.until = now + self.rng.uniform(1.0, 4.0)

    def step(self, now, dt, me, you, others, route):
        """What to press now: {'yaw', 'push', 'jump'}. me, you, others: (x, y, z)."""
        if self.yaw is None:
            self.yaw = self.rng.uniform(-math.pi, math.pi)
        want, push = self.yaw, 0.0
        near = you is not None and math.dist(me, you) < MEET
        if near and not self.met:                                 # it takes them a moment to see you there, and it doesn't last
            seen = now + self.who.reaction(now) + self.rng.uniform(0.1, 0.8)
            self.greet = (seen, seen + self.rng.uniform(2.0, 6.0), self.rng.random() < 0.3 + 0.5 * self.who.p.bond)
        self.met = near
        if self.path:
            while self.path and math.dist(me[:2], self.path[0][:2]) < CLOSE:
                self.path.pop(0)
            if not self.path:
                self.until = now + self.rng.uniform(self.least, self.most)
        if self.path:
            to = self.path[0]
            want = math.atan2(to[1] - me[1], to[0] - me[0])
            push = self.push if abs(wrap(want - self.yaw)) < 0.9 else 0.0
            if now >= self.hop_t:
                self.jump_until, self.hop_t = now + 0.15, now + self.rng.expovariate(1.0 / self.hop_every)
            if self.moved is None or math.dist(me[:2], self.moved[1][:2]) > 0.5:
                if self.moved:
                    self.walked += math.dist(me[:2], self.moved[1][:2])
                self.moved = (now, me)
            elif now - self.moved[0] > STUCK_S:                   # something is in the way: over it, and then somewhere else
                self.tries += 1
                self.jump_until, self.moved = now + 0.3, (now, me)
                if self.tries >= 3:
                    self.path, self.until = [], now + self.rng.uniform(0.5, 2.0)
        elif near and self.greet and self.greet[0] <= now < self.greet[1]:
            want = math.atan2(you[1] - me[1], you[0] - me[0])
            if self.greet[2]:
                self.jump_until, self.greet = now + 0.15, (*self.greet[:2], False)      # hello
        else:
            if self.look is None or now >= self.look_t:
                with_ = min(others, key=lambda p: math.dist(p, me), default=None)
                if with_ and math.dist(with_, me) < MEET and self.rng.random() < 0.7:         # (who stand together look at each other)
                    self.look = math.atan2(with_[1] - me[1], with_[0] - me[0])
                else:
                    self.look = wrap(self.yaw + self.rng.gauss(0.0, 0.9))
                self.look_t = now + self.rng.uniform(1.5, 7.0)
            want = self.look
            if now >= self.until:
                self.look = None
                self.plan(now, me, you, others, route)
        self.yaw = wrap(self.yaw + max(-TURN * dt, min(TURN * dt, wrap(want - self.yaw))))
        return {'yaw': self.yaw, 'push': push, 'jump': now < self.jump_until}


class Errand:
    """A stranger on patrol: they go somewhere, stay a moment, go somewhere else, and fight what they meet (the brain does that part). Not on your
    heels, but in the part of the world that is loaded, which is round you."""
    AWAY, ROUND = 110.0, 70.0        # m from you at most; a new errand is this near to them, or to you when they are far off

    def __init__(self, player, rng, spot):
        self.who, self.rng, self.spot = player, rng, spot
        _, least, most, _, _ = WAYS[player.p.kind]
        self.least, self.most = least / 3.0, most / 3.0
        self.to, self.since, self.until = None, 0.0, None

    def goal(self, now, me, you):
        """Where they are going, or None while they stay where they are."""
        lost = you is not None and math.dist(me[:2], you[:2]) > self.AWAY
        if self.to is not None:
            there = math.dist(me[:2], self.to[:2]) < 4.0 and abs(me[2] - self.to[2]) < 3.0
            wrong = you is not None and math.dist(self.to[:2], you[:2]) > self.AWAY
            if not there and not wrong and now - self.since < 45.0:
                return self.to
            self.to, self.until = None, now + (self.rng.uniform(self.least, self.most) if there else 0.5)
        if self.until is not None and now < self.until and not lost:
            return None
        self.to, self.since, self.until = self.spot(you if lost else me, self.ROUND), now, now + 3.0
        if self.to is not None and you is not None and math.dist(self.to[:2], you[:2]) > self.AWAY:
            self.to = self.spot(you, self.ROUND)
        return self.to


class Ground:
    """The floor that can be walked to from a place, and ways over it. On foot all the way: the Tower's map has floors under the plaza that only a guess
    or a drop leads to, and somebody put there was dead at once (27 Dec)."""

    def __init__(self, nm, start, rng):
        self.nm, self.rng = nm, rng
        first = nm.locate_all(*start, 8.0, 1) or nm.locate_all(*start, 30.0, 1)      # (where you land on patrol no enemy walks: it has no map)
        seen, todo = ({first[0][0]}, [first[0][0]]) if first else (set(), [])
        while todo:
            i = todo.pop()
            for way in nm.adj[i]:
                if way[0] not in seen:
                    seen.add(way[0])
                    todo.append(way[0])
        self.places = [tuple(float(v) for v in nm.cent[i]) for i in sorted(seen) if self.wide(nm.polys[i])]

    @staticmethod
    def wide(poly, least=1.2):
        xs, ys = [v[0] for v in poly], [v[1] for v in poly]
        return min(max(xs) - min(xs), max(ys) - min(ys)) >= least     # (room to stand, not the edge of something)

    def spot(self, near, reach):
        got = [p for p in self.places if math.dist(p, near) < reach]
        return self.rng.choice(got) if got else None

    def hubs(self, you, n=4, near=6.0, far=38.0, apart=13.0):
        """Where people meet: a few places round where you came in, each with room for some. Where the vendors stand is not known here."""
        room = [p for p in self.places if near < math.dist(p, you) < far and abs(p[2] - you[2]) < 4.0]
        self.rng.shuffle(room)
        out = []
        for p in room:
            if len(out) < n and all(math.dist(p, q) > apart for q in out) and sum(math.dist(p, q) < 5.0 for q in self.places) >= 4:
                out.append(p)
        return out

    def route(self, a, b):
        try:
            return [tuple(float(v) for v in p) for p in self.nm.route(a, b).points[1:]]
        except Exception:  # noqa: BLE001 (navmesh.NoRoute, or somebody in the air)
            return None


def press(b, hop=JUMP):
    """A step's answer as words of the game's control action (brain.py: view +0x08 and +0x0C, stick +0x20 and +0x24, buttons +0x04)."""
    return [(0x04, hop if b['jump'] else 0), (0x08, b['yaw']), (0x0C, 0.0), (0x20, b['push']), (0x24, 0.0), (0x34, 0), (0x38, 0), (0x70, 1.0)]


def body(game, i):
    """actions.pose, but None for who has just died, too: their old body's handle is still there then (goto.py says so with an OSError), and one who fell off the
    Tower, or you, would end the walk of all."""
    import actions
    try:
        return actions.pose(game, i)
    except OSError:
        return None


def main(secs, n):
    sys.path[:0] = [HERE, os.path.join(os.path.dirname(HERE), 'lab'), os.path.join(os.path.dirname(HERE), 'director')]
    import actions
    import brain
    import lab
    import people

    def say(text):
        print(time.strftime('%H:%M:%S'), text, flush=True)
    game, bots, rng = lab.Game(), list(range(1, n + 1)), random.Random()
    roster = people.Roster(people.home())
    who = roster.seat(people.seated()) or roster.cast(bots, lambda i: 0, 'pve')
    nm = brain.game_nav(os.path.join(HERE, f'navmesh-{os.environ["CB_MAP_KEY"]}.json')).nm
    here = {i: body(game, i) for i in [0] + bots}
    bots = [i for i in bots if here[i] and i in who]
    if not bots or not here[0]:
        say('strollers: nobody is there')
        return 1
    ground = Ground(nm, tuple(here[0][0][:3]), rng)
    say(f'strollers: {len(ground.places)} places to go to; ' + ', '.join(f'{who[i].p.name} ({who[i].p.kind})' for i in bots))
    hubs = ground.hubs(tuple(here[0][0][:3]))
    say('strollers: they meet at ' + ', '.join('(%.0f, %.0f)' % p[:2] for p in hubs))
    act = actions.Actions(game, bots)
    for i in bots:
        act.set(i, [(0x70, 0.0)])
    act.install()
    act.p.write(act.data, b'\x01')
    start = last = checked = told = time.time()
    came = brain._game_log()[2]
    them, gone = {i: Stroller(who[i], rng, start, ground.spot, hubs) for i in bots}, None
    try:
        while time.time() - start < secs:
            now = time.time()
            at = {i: p and tuple(p[0][:3]) for i, p in ((i, body(game, i)) for i in [0] + bots)}
            for i in bots:
                if at[i]:
                    others = [at[j] for j in bots if j != i and at[j]]
                    act.set(i, press(them[i].step(now, now - last, at[i], at[0], others, ground.route)))
            last = now
            if now - checked > 2.0:                   # you left: nobody is moved any more
                checked = now
                state, _, loads = brain._game_log()
                if loads != came:
                    say('strollers: you left, and are in another world (or back)')
                    break
                if at[0] is None or state not in (None, 'activity:in_world'):
                    gone = gone or now
                    if now - gone > 6.0:
                        say(f'strollers: you left ({state})')
                        break
                else:
                    gone = None
            if now - told > 30.0:
                told = now
                say('strollers: ' + '; '.join(f'{who[i].p.name} {"walks" if them[i].path else "stands"}, {them[i].walked:.0f} m so far' for i in bots))
            time.sleep(max(0.0, 1.0 / HZ - (time.time() - now)))
    except OSError as e:
        say(f'strollers: the game does not answer ({e})')
    finally:
        try:
            act.off()
            act.uninstall()
        except OSError:
            pass
    return 0


if __name__ == '__main__':
    sys.exit(main(float(sys.argv[1]), int(sys.argv[2])))
