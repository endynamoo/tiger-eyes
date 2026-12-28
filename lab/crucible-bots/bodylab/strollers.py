# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: no eboot addresses of its own; the words of a control action are brain.py's (its provenance note holds for them).
"""Guardians with nothing to do: in the Tower they walk about, stop somewhere, look round, and turn to you when you come close.

    strollers.py SECS N         N bots that bodylab.py has added (`bots:N`), on the walking map of CB_MAP_KEY, until you leave or SECS are over

Who they are comes from people.py (CB_PEOPLE), and with it how they do this: a sweat runs and hops from one errand to the next, a casual strolls and
stands about, a sherpa stops where others are, and whoever knows you stays nearer to you. Their errands are places on the floor that can be
walked to, most of them in front of a vendor, a vault or a kiosk (stands-<CB_MAP_KEY>.json, which stands.py reads from your packages): they face it
for a while, and look round before they go. Without that file they meet at a few places with enough room.

With CB_MIND=1 your crew decides by the same goals as in a strike (mind.py): with you while you walk, round you while you stand, to a counter nearby when you are
at one for long. The others have nothing to weigh up, only errands, and go on as before.

The numbers are ours, not measurements of players. Stroller itself reads and writes no game: it is told where everybody is and says what to press."""
import json
import math
import os
import random
import sys
import time

import gaze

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
SMOOTH = 11.0, 3.2, 30.0                   # what the game's own loop makes of the views given here (hand.py)
IN_TOWN = 110.0                            # m from you: as far as people shop
WALKS_BY = 14.0                            # m: who walks by nearer than this may catch their eye
CLOSE, MEET = 1.2, 4.5                     # m: a corner is passed; you have come up to somebody
STUCK_S = 1.5
ON_WAY, STEPS = 0.15, (0.5, 1.0)           # rad, m: who walks elsewhere than along their way, a turn, has floor so far ahead or stands
AT_STANDS = 0.8                            # of the errands that are not to you lead to a vendor or a terminal
AT_HUBS = 0.6                              # ... or, where none is known, to a place where people meet
LEAST, BEYOND = 1.2, 1.0                   # m: how near one stands to a vendor; and how far past the reach, for the walking map ends before a counter does
APART, THERE = 1.4, 0.4                    # m between two who shop; how exactly one goes to one's place
ROOM = 3                                   # people at one vendor at a time; one at a terminal
CREW_FAR, CREW_BY = 14.0, 5.0              # m: your crew comes after you from here on; and so near they stand to you
MET_M, MET_S = 12.0, 60.0                  # who was so near to you for so long in all has met you: they remember that


def wrap(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


def gait(aside):
    """How much of their pace they walk with, so far off their way: a turn is walked, slowly, and nobody stops and spins first."""
    return max(0.22, min(1.0, 1.35 - abs(aside) / 1.1))


class Stroller:
    def __init__(self, player, rng, now, spot, hubs=(), stands=None, floor=None):
        """player: people.Player. spot(near, reach): a place to go to about there, or None. hubs: where people meet. stands: Stands, the same for all.
        floor(place): can one stand there? Without it nobody looks where they step when they walk a turn."""
        self.who, self.rng, self.spot, self.hubs, self.stands = player, rng, spot, list(hubs), stands
        self.stand, self.busy = None, 0.0                        # where they shop, or are on the way to; until when they look at it
        self.push, self.least, self.most, hops, self.company = WAYS[player.p.kind]
        self.hop_every = 60.0 / hops
        self.floor = floor or (lambda at: True)
        self.path, self.gaze, self.past = [], gaze.Gaze(rng), {}      # past: where each of the others was a moment ago
        self.until = now + rng.uniform(0.5, 6.0)                 # (they don't all set off at once)
        self.hop_t = now + rng.expovariate(1.0 / self.hop_every)
        self.jump_until, self.moved, self.tries, self.walked = 0.0, None, 0, 0.0
        self.met, self.greet = False, None                       # greet: (from, to), when they look at you
        self.called, self.beside = now, 0.0                      # your crew: when they last looked where you are. How long they were near you, s
        self.goal, self.done, self.visits = None, lambda: None, False      # what they want (mind.Goal), whom they tell that they have it; are they at a counter for that

    def plan(self, now, me, you, others, route):
        """A new errand: near you as often as they care to be, to a stand or where people meet, where somebody stands, or anywhere. Your crew only
        goes to stands near you, and else where you are."""
        r, to = self.rng.random(), None
        self.go()
        if you and self.who.crew:
            far = math.dist(me, you) > CREW_FAR
            if not far and self.stands and r < 0.5 and (got := self.stands.visit(self, me, you, others, CREW_FAR)):
                self.stand, to = got
            else:
                about, reach = you, CREW_BY
        elif you and r < 0.5 * self.who.near:
            about, reach = you, 18.0
        elif self.stands and self.rng.random() < AT_STANDS and (got := self.stands.visit(self, me, you, others)):
            self.stand, to = got
        elif self.hubs and self.rng.random() < AT_HUBS:
            about, reach = self.rng.choice(self.hubs), 5.0
        elif others and self.rng.random() < self.company:
            about, reach = self.rng.choice(others), 5.0
        else:
            about, reach = me, 60.0
        to = to or self.spot(about, reach)
        self.path = (to and route(me, to)) or []
        self.moved, self.tries = (now, me), 0
        if not self.path:
            self.go()
            self.until = now + self.rng.uniform(1.0, 4.0)

    def go(self):
        """Their place at a stand is free again."""
        if self.stands and self.stand:
            self.stands.leave(self)
        self.stand = None

    def stop(self, now):
        """They are where they wanted to be."""
        self.path, stay = [], self.rng.uniform(self.least, self.most)
        self.until = now + stay
        if self.stand:
            self.busy = now + stay * self.rng.uniform(0.6, 0.95)

    def as_wanted(self, now, me, you, others, route):
        """Their goal says where to: its place and no further, or a counter near you, and back when they are done there."""
        g = self.goal
        if g.kind == 'visit' and not self.visits:
            got = self.stands.visit(self, me, you, others, CREW_FAR) if self.stands else None
            self.path = got and route(me, got[1]) or []
            if self.path:
                self.stand, self.visits, self.moved, self.tries = got[0], True, (now, me), 0
            else:
                self.go()
                self.done()
        elif g.kind == 'visit':
            if not self.path and now >= self.until:
                self.visits = False
                self.go()
                self.done()
        else:
            if self.visits:
                self.visits, self.path = False, []
                self.go()
            if g.at is not None and math.dist(me, g.at) > g.reach and now - self.called > 0.5 and not (self.path and math.dist(self.path[-1], g.at) < 1.5):
                self.called, self.path = now, route(me, g.at) or []
                self.moved, self.tries = (now, me), 0

    def step(self, now, dt, me, you, others, route):
        """What to press now: {'yaw', 'push', 'jump'}. me, you, others: (x, y, z), None for one who is not there (the others always in the same order)."""
        push, eyes = 0.0, self.gaze
        everybody, others = others, [p for p in others if p]
        if you and math.dist(me, you) < MET_M:
            self.beside += dt
        if self.goal is not None:
            self.as_wanted(now, me, you, others, route)
        elif you and self.who.crew and now - self.called > 1.0 and math.dist(me, you) > CREW_FAR and not (self.path and math.dist(self.path[-1], you) < CREW_FAR):
            self.called = now                                    # you have gone on: so do they
            self.plan(now, me, you, others, route)
        near = you is not None and math.dist(me, you) < MEET
        if near and not self.met:                                 # it takes them a moment to see you there, and it doesn't last
            seen = now + self.who.reaction(now) + self.rng.uniform(0.1, 0.8)
            self.greet = (seen, seen + self.rng.uniform(2.0, 6.0), self.rng.random() < 0.3 + 0.5 * self.who.p.bond)
        self.met = near
        if self.path:
            while self.path and math.dist(me[:2], self.path[0][:2]) < (THERE if self.stand and len(self.path) == 1 else CLOSE):
                self.path.pop(0)
            if not self.path:
                self.stop(now)
        if self.path:
            to = self.path[0]
            left = math.dist(me[:2], self.path[-1][:2]) if self.stand else 99.0
            last = left < 2.5                                     # (no running or hopping up to a counter)
            eyes.ahead(math.atan2(to[1] - me[1], to[0] - me[0]))
            pace = 1.0 if you and self.who.crew and math.dist(me, you) > CREW_FAR else self.push      # (your crew runs to catch up)
            if self.goal is not None and self.goal.kind == 'stay':
                pace = 1.0                                        # (and keeps up with you)
            push = (min(pace, 0.5) if last else pace) * gait(wrap(eyes.want - eyes.yaw))
            if now >= self.hop_t and not last:
                self.jump_until, self.hop_t = now + 0.15, now + self.rng.expovariate(1.0 / self.hop_every)
            if self.moved is None or math.dist(me[:2], self.moved[1][:2]) > 0.5:
                if self.moved:
                    self.walked += math.dist(me[:2], self.moved[1][:2])
                self.moved = (now, me)
            elif now - self.moved[0] > STUCK_S and left < 1.5:    # somebody is in the way: near enough
                self.stop(now)
                push = 0.0
            elif now - self.moved[0] > STUCK_S:                   # something is in the way: over it, and then somewhere else
                self.tries += 1
                self.jump_until, self.moved = now + 0.3, (now, me)
                if self.tries >= 3:
                    self.path, self.until = [], now + self.rng.uniform(0.5, 2.0)
                    self.go()
        elif self.stand and now < self.busy:                      # (with a vendor's screen open nobody sees you)
            eyes.fixed(self.stand['at'], me)
        else:
            greets = near and self.greet and self.greet[0] <= now < self.greet[1]
            eyes.around(now, me, self.sights(now, me, you, everybody, greets))
            if greets and self.greet[2]:
                self.jump_until, self.greet = now + 0.15, (*self.greet[:2], False)      # hello
            push = eyes.steps(now) if not self.stand else 0.0
            if now >= self.until and self.goal is None:
                self.plan(now, me, you, others, route)
        yaw = eyes.turn(now, dt)
        if push and not (self.path and abs(wrap(eyes.want - yaw)) < ON_WAY) and self.floor(me) \
                and not all(self.floor((me[0] + d * math.cos(yaw), me[1] + d * math.sin(yaw), me[2])) for d in STEPS):
            push = 0.0                                            # (a turn is walked, but not over an edge: only their way is known to have floor)
        return {'yaw': yaw, 'push': push, 'jump': now < self.jump_until}

    def sights(self, now, me, you, others, greets):
        """What there is to look at from where they stand: you while they greet you, whoever stands with them, who walks by."""
        out = [gaze.Thing('you', you, 3.0, (1.0, 2.0))] if greets else []
        for n, p in enumerate([you, *others]):
            if p is None or n == 0 and greets:
                continue
            t, was, speed = self.past.get(n, (now - 1.0, p, 0.0))
            if now - t > 0.3:
                speed = math.dist(p[:2], was[:2]) / (now - t) if now - t < 2.0 else 0.0
                self.past[n] = (now, p, speed)
            far, key = math.dist(p, me), 'you' if n == 0 else n
            if speed > 1.0 and far < WALKS_BY:
                out.append(gaze.Thing(key, p, 1.0, (1.0, 3.0)))
            elif speed < 0.5 and far < MEET:
                out.append(gaze.Thing(key, p, 2.2, (4.0, 11.0)))         # (who stand together look at each other)
        return out


class Stands:
    """The vendors, vaults and kiosks that can be walked up to, and who is at which: they don't go to the same one twice in a row, rather
    to where fewer are, and rather to one near you and near them. Who needs what from whom is not known here."""

    def __init__(self, stands, before, rng):
        """stands: stands.py's. before(stand): where people can stand at it."""
        self.rng, self.at, self.last = rng, {}, {}               # at: who -> (which stand, where)
        self.stands = [s for s in ({**s, 'floor': before(s)} for s in stands) if s['floor']]

    def __len__(self):
        return len(self.stands)

    def leave(self, who):
        self.at.pop(who, None)

    def visit(self, who, me, you, people, within=None):
        """(a stand, a place in front of it that nobody has), or None. Only in the area you are in (the one whose stands you are nearest to): whether the floor of
        the others is loaded then is not known."""
        area = you and min(self.stands, key=lambda s: math.dist(s['at'], you))['area']
        there, shops = [n for n, _ in self.at.values()], {}
        for n, s in enumerate(self.stands):
            if you and (area is not None and s['area'] not in (None, area) or math.dist(s['at'], you) > (within or IN_TOWN)):
                continue
            if s['vendor'] != self.last.get(who):
                shops.setdefault(s['vendor'], []).append((n, s, there.count(n)))
        shops = [some for some in shops.values() if any(k < (1 if s['terminal'] else ROOM) for _, s, k in some)]
        if not shops:
            return None
        far = lambda some, p: 1.0 + min(math.dist(s['at'], p) for _, s, _ in some) / 20.0
        some = self.rng.choices(shops, [1.0 / far(some, me) / far(some, you or me) / (1.0 + sum(k for _, _, k in some) / len(some)) for some in shops])[0]
        n, s, _ = self.rng.choice([x for x in some if x[2] < (1 if x[1]['terminal'] else ROOM)])
        busy = [at for _, at in self.at.values()] + list(people) + ([you] if you else [])
        free = [p for p in s['floor'] if all(math.dist(p, q) >= APART for q in busy)]
        if not free:
            return None
        at = self.rng.choice(free)
        self.at[who], self.last[who] = (n, at), s['vendor']
        return s, at


class Fireteam:
    """Strangers on patrol who play together, or one alone: one goal for all of them, in a part of the world where no other team is. They go somewhere, stay a moment,
    go somewhere else, and fight what they meet (the brain does that part). Where you are is nothing to them: the world is theirs as far as the game has it loaded,
    and when you go on they stay.

    What they are out for is their leader's nature: a sweat looks for enemies nobody else has gone for, a grinder too, and gets about, a sherpa goes
    where others fight, a casual sees the world."""
    ROUND = 110.0                    # m: a new goal is this near to them, mostly
    APART = 45.0                     # m between two teams' goals, where there is room for it
    SHY = 35.0                       # m: so far they keep from you, unless there are enemies
    COMES, ALIVE = 60.0, 120.0       # m: who comes (back) into the world does so further than this from you, and where enemies are as near as that
    CLOSE, FORM = 11.0, 5.0          # m: who is further from the leader comes after them; to a place so near them
    HUNTS = {'sweat': 0.8, 'grinder': 0.6, 'sherpa': 0.5, 'casual': 0.25}

    def __init__(self, players, rng, spot, teams, foes=lambda: (), solid=lambda places: next(iter(places), None)):
        """players: {bot: people.Player}. spot(near, reach): a place on the floor there, or None. teams: all teams, this one is added. foes(): where enemies are.
        solid(places): the first of them where the game has its floor loaded now, or None."""
        self.who, self.rng, self.spot, self.teams, self.foes, self.solid = players, rng, spot, teams, foes, solid
        teams.append(self)
        self.at = {}                                             # bot -> (when, where)
        self.to, self.since, self.until, self.why = None, 0.0, None, 'came'
        self.been, self.beside, self.now = [], {}, 0.0

    def leader(self, now):
        """Who leads: of those who are up the one who knows best (a sherpa before all); None when nobody is."""
        up = [i for i, (t, _) in self.at.items() if now - t < 3.0]
        return max(up, key=lambda i: (self.who[i].p.kind == 'sherpa', self.who[i].p.skill, -i), default=None)

    def place(self, now):
        """Where they are, by their leader, or where they were going."""
        lead = self.leader(now)
        return self.at[lead][1] if lead is not None else self.to

    def back(self, now, you):
        """Where one of them comes back after a death: to the others; when none is up, somewhere else in the world, not near you, and only where there is something to
        do. None: nowhere now (you are in a part of the world where nothing happens: nobody follows you there)."""
        lead = self.leader(now)
        if lead is not None:
            return self.at[lead][1]
        far = lambda p: p is not None and (you is None or math.dist(p[:2], you[:2]) > self.COMES)
        foes = self.foes()
        some = [p for f in foes for p in (self.spot(f, self.ALIVE * 0.7) for _ in range(4)) if far(p)]
        some.sort(key=lambda p: -self.free(p) - self.rng.uniform(0.0, 40.0))
        got = self.solid(some[:12])
        if got is not None:
            self.to, self.until = None, None
        return got

    def free(self, p):
        """How far that place is from where the other teams are and go."""
        return min([math.dist(p[:2], q[:2]) for t in self.teams if t is not self for q in (t.to, t.place(self.now)) if q] + [2 * self.APART])

    def goal(self, i, now, me, you):
        """Where bot i is going, or None while it stays where it is."""
        self.now, self.at[i] = now, (now, tuple(me[:3]))
        lead = self.leader(now)
        if i == lead:
            return self.lead(now, me, you)
        with_, (when, to, by) = self.at[lead][1], self.beside.get(i, (0.0, None, None))
        if math.dist(me[:2], with_[:2]) < (self.CLOSE if to is None else self.FORM + 1.0) and abs(me[2] - with_[2]) < 4.0:
            self.beside.pop(i, None)
            return None                                          # near enough
        if to is None or math.dist(by[:2], with_[:2]) > self.FORM or now - when > 12.0:
            to = self.spot(with_, self.FORM) or with_
            self.beside[i] = (now, to, with_)
        return to

    def lead(self, now, me, you):
        if self.to is not None:
            there = math.dist(me[:2], self.to[:2]) < 4.0 and abs(me[2] - self.to[2]) < 3.0
            if not there and now - self.since < 60.0:
                return self.to
            _, least, most, _, _ = WAYS[self.who[self.leader(now)].p.kind]
            self.been = [*self.been, self.to][-5:]
            self.to, self.until = None, now + (self.rng.uniform(least / 3.0, most / 3.0) if there else 0.5)
        if self.until is not None and now < self.until:
            return None
        self.to, self.since, self.until = self.next(now, me, you), now, now + 3.0
        return self.to

    def next(self, now, me, you):
        """The next goal: of some places the one furthest from where the other teams are and go, from where they have just been, and from you."""
        kind = self.who[self.leader(now)].p.kind
        if self.rng.random() < self.HUNTS[kind]:
            foes = [f for f in self.foes() if self.free(f) > self.APART]
            if foes:
                near = min(foes, key=lambda f: math.dist(f[:2], me[:2]) + 0.6 * self.rng.uniform(0.0, 60.0))
                to = self.solid([p for p in (self.spot(near, 22.0) for _ in range(5)) if p])       # (to where they are, not in among them: the rest is the brain's)
                if to is not None:
                    self.why = 'hunts'
                    return to
        some = [p for p in (self.spot(me, self.ROUND * (1.0 if k < 12 else 2.5)) for k in range(16)) if p]
        worth = {p: min(self.free(p), 2 * self.APART) + 0.5 * min([math.dist(p[:2], q[:2]) for q in self.been] + [60.0]) + self.rng.uniform(0.0, 12.0)
                 - (60.0 if you is not None and math.dist(p[:2], you[:2]) < self.SHY else 0.0) for p in some}
        self.why = 'looks round'
        return self.solid(sorted(worth, key=worth.get, reverse=True)[:12])


def fireteams(bots, rng, at=None):
    """The bots in teams of three, two and one, as people come: [[bot, ...], ...]. at: {bot: where they are}: who is near each other goes together."""
    left, out = list(bots), []
    rng.shuffle(left)
    while left:
        first, n = left.pop(), rng.choices((3, 2, 1), (4, 3, 3))[0]
        if at and first in at:
            left.sort(key=lambda b: -math.dist(at[b], at[first]) if b in at else -1e9)
        out.append(sorted([first, *(left.pop() for _ in range(min(n - 1, len(left))))]))
    return out


class Errand:
    """One of a Fireteam, as the brain asks for it."""

    def __init__(self, team, i):
        self.team, self.i = team, i

    def goal(self, now, me, you):
        """Where they are going, or None while they stay where they are."""
        return self.team.goal(self.i, now, me, you)

    def back(self, now, you):
        """Where they come back after a death, or None: not now."""
        return self.team.back(now, you)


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
        self.on = seen
        self.places = [tuple(float(v) for v in nm.cent[i]) for i in sorted(seen) if self.wide(nm.polys[i])]

    @staticmethod
    def wide(poly, least=1.2):
        xs, ys = [v[0] for v in poly], [v[1] for v in poly]
        return min(max(xs) - min(xs), max(ys) - min(ys)) >= least     # (room to stand, not the edge of something)

    def floor(self, at):
        """Is there floor at that place that can be walked to?"""
        return any(i in self.on for i, _ in self.nm.locate_all(*at, 0.0, 4))

    def spot(self, near, reach):
        got = [p for p in self.places if math.dist(p, near) < reach]
        return self.rng.choice(got) if got else None

    def hubs(self, you, n=4, near=6.0, far=38.0, apart=13.0):
        """Where people meet when nobody knows of a stand here: a few places round where you came in, each with room for some."""
        room = [p for p in self.places if near < math.dist(p, you) < far and abs(p[2] - you[2]) < 4.0]
        self.rng.shuffle(room)
        out = []
        for p in room:
            if len(out) < n and all(math.dist(p, q) > apart for q in out) and sum(math.dist(p, q) < 5.0 for q in self.places) >= 4:
                out.append(p)
        return out

    def before(self, stand):
        """Where people stand who use a stand: on the floor in front of it, or as far round as it can be used from where the front is a table. Not further off
        than its reach, but when a counter keeps them away, right before that."""
        (x, y, z), got = stand['at'], []
        for k in range(-11, 13):
            off = math.radians(15 * k)
            if abs(off) > stand['angle'] / 2 + 0.01:
                continue
            for step in range(int((stand['reach'] + BEYOND - LEAST) / 0.3 + 0.01) + 1):
                d = LEAST + 0.3 * step
                on = self.nm.locate_all(x + d * math.cos(stand['yaw'] + off), y + d * math.sin(stand['yaw'] + off), z, 0.0, 4)
                got += [(abs(off), d, at) for i, at in on if i in self.on][:1]
        for wide in (60, 110, 180):
            here = [(d, at) for off, d, at in got if off <= math.radians(wide) + 0.01]
            if here:
                most = max(stand['reach'], min(d for d, _ in here) + 0.6)
                return [at for d, at in here if d <= most]
        return []

    def route(self, a, b):
        try:
            return [tuple(float(v) for v in p) for p in self.nm.route(a, b).points[1:]]
        except Exception:  # noqa: BLE001 (navmesh.NoRoute, or somebody in the air)
            return None


def known(key):
    """The stands of a world as stands.py wrote them; [] without them."""
    try:
        with open(os.path.join(HERE, f'stands-{key}.json'), encoding='utf-8') as f:
            return [s for s in json.load(f)['stands'] if len(s['at']) == 3 and s['reach'] > 0]
    except (OSError, ValueError, KeyError, TypeError):
        return []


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
    stands, hubs = Stands(known(os.environ['CB_MAP_KEY']), ground.before, rng), []
    if stands:
        say('strollers: they go to ' + ', '.join(sorted({s['name'] for s in stands.stands})))
    else:
        hubs = ground.hubs(tuple(here[0][0][:3]))
        say('strollers: no vendors are known here; they meet at ' + ', '.join('(%.0f, %.0f)' % p[:2] for p in hubs))
    act = actions.Actions(game, bots)
    for i in bots:
        act.set(i, [(0x70, 0.0)])
    act.install()
    act.p.write(act.data, b'\x01')
    start = last = checked = told = time.time()
    came = brain._game_log()[2]
    them, gone = {i: Stroller(who[i], rng, start, ground.spot, hubs, stands, ground.floor) for i in bots}, None
    crew, thinks = [i for i in bots if who[i].crew], None
    if brain.MIND_ON and crew:
        import mind
        import scene
        thinks, thought = mind.of(scene.Where('social', '', os.environ['CB_MAP_KEY']), scene.Floor(nm), {i: who[i] for i in crew}, say), 0.0
        for i in crew:
            them[i].done = lambda i=i: thinks.finish(i)
        say('mind: on for your crew')
    try:
        while time.time() - start < secs:
            now = time.time()
            at = {i: p and tuple(p[0][:3]) for i, p in ((i, body(game, i)) for i in [0] + bots)}
            if thinks and now - thought > scene.EVERY:
                thought = now
                thinks.scene.renew(now, scene.Look({i: at[i] for i in [0] + crew}, shops=[s['at'] for s in stands.stands]))
                wanted = thinks.tick(now)
                for i in crew:
                    them[i].goal = wanted.get(i)
            for i in bots:
                if at[i]:
                    others = [at[j] for j in bots if j != i]
                    act.set(i, press(them[i].step(now, now - last, at[i], at[0], others, ground.route)))
                    if act.hand and act.hand.take(i):            # (this loop says 20 times a second where to, the game brings it there)
                        act.hand.spring(i, SMOOTH)
            last = now
            if now - checked > 2.0:                   # you left: nobody is moved any more
                checked = now
                if act.hand:
                    act.hand.tune()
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
                say('strollers: ' + '; '.join(f'{who[i].p.name} {"walks" if them[i].path else "stands"}' + (f' ({them[i].stand["name"]})' if them[i].stand else '')
                                              + f', {them[i].walked:.0f} m so far' for i in bots))
            time.sleep(max(0.0, 1.0 / HZ - (time.time() - now)))
    except OSError as e:
        say(f'strollers: the game does not answer ({e})')
    finally:
        try:
            act.off()
            act.uninstall()
        except OSError:
            pass
        met = {i: who[i] for i in bots if them[i].beside >= MET_S}
        if met:
            roster.remember(met, lambda i: 0)
            say('strollers: they remember you now: ' + ', '.join(p.p.name for p in met.values()))
    return 0


if __name__ == '__main__':
    sys.exit(main(float(sys.argv[1]), int(sys.argv[2])))
