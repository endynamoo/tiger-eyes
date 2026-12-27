# SPDX-License-Identifier: GPL-2.0-or-later
"""What everybody wants to do now, and why.

A goal is no place to walk to. Something is the case, the shared picture (scene.py) sees it, and that raises the goal; it ends when it is done, when what
raised it is gone, or when it is given up. For every kind there is one Rule that says these five things:

  when      what raises it: for whom, about what, and why
  worth     what it matters now, weighed with who somebody is (people.TRAITS: near and care pull them to you, nerve into a fight, cool keeps them at it)
  place     what doing it means: where to be and how exactly, which way to look, whether to run
  done      they have what they wanted
  given_up  it does not work out, and why

Several things are the case at once. All goals that are raised stay open, the one that matters most is done, and the one that was interrupted is taken up
again when it still stands. The one somebody is at has a start (STICK), so nobody flickers.

  leave   out of a place where people die and nobody sees by what          stay    with you while you walk, each in a place of their own
  dodge   hit, and nobody knows from where: out of there                   guard   near you while you stand: each looks another way
  help    somebody is down                                                 ahead   a little ahead, to see what comes next
  hold    the script wants a place held (holds.py says which)              look    it has been quiet for a while: a look round the place
  use     the script waits for somebody to use something                   chat    ... or over to you
  rest    hurt, or out of rounds: out of their sight                       visit   an errand of one's own, a counter in the Tower
  back    this fight is being lost: back together                          take    something to pick up lies near
  clear   a group of enemies we know of, near you and awake                wait    nothing of all that

  Mind(scene, who, say)       scene: scene.Scene, who: {number: people.Player}
  .tick(now, ...)             after Scene.renew: {number: Goal} for whoever stands. A change is one line in the log: what, why, what came second, and what
                              became of the goal before
  .foe(i, me, enemy)          may this bot fight that one now? None: no. Else the metres he counts further off (under 0: nearer)
  .finish(i)                  it has what it wanted (for goals somebody else works off: a counter in the Tower)

How one walks, aims, takes cover and stops at edges stays with the brain (brain.py).

skills: what knows one activity. A skill may have .rules, [Rule] of its own, and .weigh(mind, i, goal), another worth for any goal.

The numbers are ours, not measurements of players. Nothing here reads or writes the game."""
import itertools
import math
import random

import people
import scene as picture
from scene import beside, bearing, far, turn

STICK = 0.12                         # what the goal somebody is at is worth more, times 0.6 to 1.4 by how cool they are
LEAST_S, MUST = 1.5, 0.5             # s a goal is kept at least, unless another one is worth so much more

HANDLES = 3.0                        # ordinary enemies one person can take on
LEASH = (26.0, 16.0)                 # m from you at most to fight from: who likes it least and most near you
LEAST_M, SHOOTS = 9.0, 32.0          # m from the nearest enemy: nobody goes nearer than that, nor shoots from further off when there is a choice
STEP = (-3.0, 5.0)                   # m nearer to them than you: who has least nerve and most. Who only stands behind you leaves you all of their fire
IN_LINE = 1.2                        # m: who stands so near to the line of fire is in it
BLIND_S = 2.5                        # s at such a place without seeing one of them, and it was the wrong one
CROWD = 3.5                          # m between two places
CLOSE = 12.0                         # m: who is so near and in sight is fought, whatever one wanted
RUN_M = 10.0                         # m from one's place: from here on one runs there and fights later
LOSING, FINE = 1.2, 0.8              # so many of them for each of us, as many as we can handle being 1: it is being lost; it is over

# where they walk while you walk: metres to the left of you and ahead, the first places first
SLOTS = ((3.0, -1.0), (-3.0, -1.0), (3.8, -5.5), (-3.8, -5.5), (0.0, -8.5), (5.5, -9.0), (-5.5, -9.0), (2.5, -12.5), (-2.5, -12.5), (0.0, -15.5), (4.5, -17.0))
NEW_POST = 4.5                       # m you may step about before they take other posts
STOOD_S = 1.5                        # s you stand before they spread
WIDER, WIDER_S = 1.7, 90.0           # so much further apart they keep, for so long after one blow has taken several
AWAY = 2                             # so many at a time look round, or are at counters of their own
BORED = (16.0, 50.0)                 # s without anything happening before somebody looks round: the least cool and the coolest

between = people.lerp


class Goal:
    def __init__(self, kind, about, why):
        self.kind, self.about, self.why = kind, about, why          # about: whom or what (a pack's key, a danger's, a person)
        self.worth, self.raised, self.begun, self.spent = 0.0, 0.0, None, 0.0        # since when it stands, since when they are at it, s they were before
        self.at, self.reach, self.look, self.hurry = None, 2.5, None, False          # where to be, how exactly, which way to look (or None), run
        self.mem = {}                                               # what the rule keeps with it, also while something else is done

    @property
    def key(self):
        return self.kind, self.about

    @property
    def pack(self):
        return self.about if self.kind == 'clear' else None

    def at_it(self, now):
        """Seconds they have been at it in all."""
        return self.spent + (now - self.begun if self.begun is not None else 0.0)

    def __repr__(self):
        return f'{self.kind} {self.worth:.2f}: {self.why}'


class Nature:
    """Who somebody is at this moment. Nobody in particular plays like a grinder: to play with you."""

    def __init__(self, who, now):
        plain = dict(zip(people.TRAITS, people.KINDS['grinder']))
        self.skill, self.nerve = (who.skill(now), who.nerve(now)) if who else (plain['skill'], plain['nerve'])
        self.care, self.cool = (who.p.care, who.p.cool) if who else (plain['care'], plain['cool'])
        self.near = who.near if who else plain['near']
        self.follow = who.follow_m() if who else 7.0


class Rule:
    kind, says = '', ''
    ended = 'over'                   # what it is called when what raised it is gone
    rest = 0.0                       # s it is not raised again after it was done; and after it was given up:
    again = 10.0

    def when(self, m, i, me):
        """[(about, why)]: what raises it for this one now."""
        return ()

    def worth(self, m, i, me, g):
        return 0.0

    def place(self, m, i, me, g):
        """Say where to be (g.at, None: somebody else says that), and how."""

    def done(self, m, i, me, g):
        return False

    def given_up(self, m, i, me, g):
        """Why, or None."""
        return None

    def end(self, m, i, g):
        """What became of it when it is no longer raised."""
        return self.ended


# ---- what cannot wait ----

class Leave(Rule):
    kind, says, ended = 'leave', 'gets out of there', 'out of it'

    def when(self, m, i, me):
        d = m.scene.danger(me.at, 1.0 if m.at_goal(i, 'leave') else 0.0)          # (once out of it a step further: not in and out at its edge)
        if d and not (i in m.helps and d.holds(m.fallen_at(m.helps[i]) or me.at)):         # (who gets somebody up in there goes through with it)
            yield d.key, d.why

    def worth(self, m, i, me, g):
        return 2.2

    def place(self, m, i, me, g):
        g.reach, g.hurry = 0.8, True
        d, y = m.scene.danger(me.at, 1.0), m.scene.you
        if d is None or g.at is not None and not m.scene.danger(g.at) and m.now - g.mem.get('t', -9.0) < 3.0:
            return
        out, got = bearing(d.at, me.at) if math.dist(d.at[:2], me.at[:2]) > 0.3 else 0.0, []
        for a in (0.0, 0.5, -0.5, 1.0, -1.0, 1.7, -1.7, 2.6, -2.6):
            at = m.on(beside(d.at, turn(out + a), 0.0, d.r + 2.5), me.at[2])
            if at and not m.scene.danger(at):
                got.append((far(me.at, at) + (0.3 * far(at, y.at) if y.at and me.with_you else 0.0), at))
        g.mem['t'] = m.now
        g.at = min(got)[1] if got else beside(d.at, out, 0.0, d.r + 2.5)


class Dodge(Rule):
    kind, says = 'dodge', 'gets out of the fire'
    LASTS, ENOUGH = 3.0, 9.0         # s after the last hit; s in all

    def when(self, m, i, me):
        if m.now - me.hit_t < self.LASTS and me.hit_by is None and not me.sees:
            yield None, 'hit, and nobody sees by whom'

    def worth(self, m, i, me, g):
        return 1.70 + 0.2 * me.hurt

    def place(self, m, i, me, g):
        g.reach, g.hurry = 1.0, True
        if g.mem.get('hit') == me.hit_t and g.at is not None:
            return
        g.mem['hit'], y = me.hit_t, m.scene.you
        got = []
        for k in range(8):                                       # to the side of where it came from, when that is known; and rather towards you
            a = k * math.pi / 4.0
            at = m.on(beside(me.at, a, 0.0, 7.0), me.at[2])
            if at and not m.scene.danger(at, 1.0) and m.open(me.at, at):
                aside = abs(math.cos(a - me.hit_way)) if me.hit_way is not None else 0.0
                got.append((3.0 * aside + (0.3 * far(at, y.at) if y.at and me.with_you else 0.0), at))
        g.at = min(got)[1] if got else y.at if y.at and me.with_you else me.at

    def given_up(self, m, i, me, g):
        return 'it does not stop there either' if g.at_it(m.now) > self.ENOUGH else None

    def end(self, m, i, g):
        return 'done'


class Help(Rule):
    kind, says, ended = 'help', 'gets somebody up', 'done'

    def when(self, m, i, me):
        if i in m.helps and m.fallen_at(m.helps[i]):
            who = m.helps[i]
            yield who, 'you are down' if who == 0 else f'{m.name(who)} is down'

    def worth(self, m, i, me, g):
        """With a crowd standing there that crowd goes first, or there are two to get up. Who is beside them already goes through with it."""
        s, at = m.scene, m.fallen_at(g.about)
        there = sum(p.strong * sum(far(q, at) < 12.0 for q in p.places.values()) / len(p) for p in s.packs if p.awake)
        up = sum(p.at is not None and p.with_you and far(p.at, at) < 40.0 for p in s.people.values())
        danger = max(0.0, min(1.0, there / (HANDLES * max(1, up)) - 0.4)) + (0.4 * (1.0 - m.nature[i].nerve) if s.danger(at) else 0.0)
        return 1.5 + 0.35 * m.nature[i].care + (0.4 if far(me.at, at) < 3.0 else 0.0) - 1.2 * danger


class Hold(Rule):
    kind, says = 'hold', 'holds a place'

    def when(self, m, i, me):
        if i in m.holds:
            yield None, 'the script wants it held'

    def worth(self, m, i, me, g):
        return 2.0


class Use(Rule):
    kind, says, ended = 'use', 'uses something', 'done'

    def when(self, m, i, me):
        if i in m.scene.look.uses:
            yield None, 'the script waits for it'

    def worth(self, m, i, me, g):
        return 1.60

    def place(self, m, i, me, g):
        g.at, g.reach = tuple(m.scene.look.uses[i][:3]), 0.9


class Rest(Rule):
    kind, says, ended = 'rest', 'recovers', 'done'

    def when(self, m, i, me):
        close = any(p.awake and p.far(me.at) < 20.0 for p in m.scene.packs)
        if i in m.broken or me.hurt > 0.35 and m.now - me.hit_t < 6.0:
            yield None, f'{100 * me.hurt:.0f}% of their health is gone'
        elif not me.rounds:
            yield None, 'no rounds left'
        elif close and me.magazine is not None and me.magazine <= 0.05:
            yield None, 'the magazine is empty, and they are close'

    def worth(self, m, i, me, g):
        shy = 0.3 * (1.0 - m.nature[i].nerve)
        if i in m.broken:                                        # (their own reflex, brain.py: they are running already)
            return 1.35 + 0.65 * me.hurt
        return 1.6 if not me.rounds else 0.75 + 0.65 * me.hurt + shy

    def place(self, m, i, me, g):
        g.at, g.reach = m.behind(i), 3.0


class Back(Rule):
    kind, says, ended = 'back', 'pulls back', 'done'

    def when(self, m, i, me):
        if m.lost and me.with_you:
            yield None, f'too many of them for who is left ({m.odds:.1f})'

    def worth(self, m, i, me, g):
        return 1.45 + 0.3 * (1.0 - m.nature[i].nerve)

    def place(self, m, i, me, g):
        g.at, g.reach = m.behind(i), 3.0


class Clear(Rule):
    """A group somebody has seen. It is worth fighting when it is awake, near you, and yours. One that has not noticed anybody is left alone until you begin."""
    kind, says, again = 'clear', 'fights', 8.0

    def when(self, m, i, me):
        y = m.scene.you
        for p in m.scene.packs:
            yours = y.fights == p.key
            if me.with_you and y.at:
                d = p.far(y.at)
                waited = p.wanted and p.known and d < 45.0 and y.doing in ('waiting', 'looking') and m.now - y.since > 8.0
                if d <= 60.0 and (yours or p.awake and p.known or waited):
                    yield p.key, self.why(m, p, d, 'from you', yours)
            elif not me.with_you:
                d = p.far(me.at)
                if p.known and d <= (60.0 if p.awake else 40.0):
                    yield p.key, self.why(m, p, d, 'off', False)

    @staticmethod
    def why(m, p, d, where, yours):
        said = [f'{len(p)} of them {d:.0f} m {where}']
        said += ['you are at them'] if yours else []
        said += ['they hit us'] if m.now - p.hit_t < 4.0 else []
        said += ['the script waits for them'] if p.wanted else []
        return ', '.join(said)

    def worth(self, m, i, me, g):
        s, y, n, p = m.scene, m.scene.you, m.nature[i], m.scene.pack(g.about)
        near_you = me.with_you and y.at is not None
        d, yours = p.far(y.at if near_you else me.at), near_you and y.fights == p.key
        worth = 0.15 + 0.45 * (1.0 - max(0.0, min(1.0, (d - 15.0) / 30.0))) + 0.15 * n.nerve + (0.25 if p.awake else 0.0)
        worth += (0.35 if yours else 0.0) + (0.15 if m.now - p.hit_t < 4.0 else 0.0) + (0.0 if not p.wanted else 0.2 if p.awake else 0.45)
        if near_you and y.doing == 'going' and not yours:
            ahead = y.heading is not None and d < 40.0 and abs(turn(bearing(y.at, p.nearest(y.at)) - y.heading)) < 0.6
            worth *= 1.0 if ahead else 0.6                       # (you go on, and so do they; who stands in your way is another matter)
        # their strength against ours
        ours = 1.0 + sum(q.at is not None and q.with_you and q is not me for q in s.people.values()) * me.with_you
        over = p.strong / (HANDLES * ours) - 1.0
        return worth - (0.4 * min(1.0, over) * (1.0 - n.nerve) if over > 0.0 else 0.0)

    def place(self, m, i, me, g):
        g.reach = 4.0
        g.at = m.stand_for(i, g, me)
        g.hurry = far(me.at, g.at) > 8.0

    def given_up(self, m, i, me, g):
        return 'no place to shoot at them from' if g.mem.get('tried', 0) >= 5 else None

    def end(self, m, i, g):
        p = m.scene.pack(g.about)
        return 'done' if p is None else 'nobody sees them any more' if not p.known else 'over'


# ---- with you ----

class Stay(Rule):
    """The further off you are, the more it is worth: that is the leash."""
    kind, says = 'stay', 'stays with you'
    ABOUT = {'waiting': 'you stand about', 'shopping': 'you are at a counter', 'using': 'you are busy', 'looking': 'you look for something'}

    @classmethod
    def stands(cls, m, i, me):
        """You stand somewhere, and they are with you."""
        y = m.scene.you
        return y.doing in cls.ABOUT and m.now - y.since >= STOOD_S and me.near < m.nature[i].follow + 8.0

    def when(self, m, i, me):
        y, n = m.scene.you, m.nature[i]
        if me.with_you and y.at and not self.stands(m, i, me):
            yield None, f'you are {me.near:.0f} m off' if me.near > n.follow + 3.0 else 'you go on' if y.doing == 'going' else 'you are here'

    def worth(self, m, i, me, g):
        y, n = m.scene.you, m.nature[i]
        return 0.40 + 0.25 * n.near + (0.15 if y.doing == 'going' else 0.0) + 0.6 * max(0.0, min(1.0, (me.near - n.follow) / 25.0))

    def place(self, m, i, me, g):
        g.at, g.reach = m.slot(i), 2.0
        g.hurry = far(me.at, g.at) > 5.0


class Guard(Stay):
    kind, says = 'guard', 'keeps watch'

    def when(self, m, i, me):
        if me.with_you and m.scene.you.at and self.stands(m, i, me):
            yield None, self.ABOUT[m.scene.you.doing]

    def place(self, m, i, me, g):
        g.at, g.look = m.post(i, me)
        g.reach, g.hurry = 1.5, far(me.at, g.at) > 8.0


class Ahead(Rule):
    """Who does not need to be beside you has a look at what comes next: never up to enemies nobody has woken, and not in a fight."""
    kind, says, rest = 'ahead', 'looks ahead', 25.0

    def when(self, m, i, me):
        s, y, n = m.scene, m.scene.you, m.nature[i]
        if not me.with_you or s.where.kind == 'social' or y.doing not in ('going', 'looking', 'waiting') or 0.45 * (1.0 - n.near) + 0.15 * n.nerve < 0.2:
            return                                               # (it would never win: no need to look for a way)
        if any(p.awake and p.far(y.at) < 60.0 for p in s.packs):
            return
        to = s.ahead(12.0)
        if to is not None and not s.danger(to, 2.0) and not any(p.far(to) < 30.0 for p in s.packs):
            yield None, 'it is quiet, and the way on is new'

    def worth(self, m, i, me, g):
        n = m.nature[i]
        return 0.20 + 0.45 * (1.0 - n.near) + 0.15 * n.nerve + (0.1 if m.scene.you.doing == 'looking' else 0.0)

    def place(self, m, i, me, g):
        y = m.scene.you
        g.at = m.scene.ahead(12.0) or g.at or me.at
        g.look = bearing(y.at, g.at) if y.at and far(y.at, g.at) > 1.0 else None
        g.hurry = far(me.at, g.at) > 8.0
        if far(me.at, g.at) < 3.0:
            g.mem.setdefault('there', m.now)

    def done(self, m, i, me, g):
        return 'there' in g.mem and m.now - g.mem['there'] > 6.0


# ---- nothing happens ----

class Look(Rule):
    """It has been quiet for a while: somebody has a look round, a few steps off, and comes back."""
    kind, says, rest, again = 'look', 'has a look round', 40.0, 20.0

    def when(self, m, i, me):
        s = m.scene
        if me.with_you and s.where.kind != 'social' and s.you.at and Stay.stands(m, i, me) and s.you.doing in ('waiting', 'using') \
                and s.quiet > m.patience(i) and (m.at_goal(i, 'look') or m.many('look', 'chat', but=i) < AWAY):
            yield None, f'nothing has happened for {s.quiet:.0f} s'

    def worth(self, m, i, me, g):
        return 0.65 + 0.25 * m.nature[i].near

    def place(self, m, i, me, g):
        y = m.scene.you
        g.reach = 1.5
        if g.at is None:
            to = [w.door for w in m.scene.ways if not any(p.far(w.door) < 30.0 for p in m.scene.packs)]
            to += [beside(y.at, m.rng.uniform(-math.pi, math.pi), 0.0, m.rng.uniform(6.0, 11.0)) for _ in range(4)]
            m.rng.shuffle(to)
            g.at = me.at
            for at in to:
                at = m.on(at, y.at[2])
                if at and 4.0 < math.dist(at[:2], y.at[:2]) < 14.0 and not m.scene.danger(at, 1.0) and m.open(y.at, at):
                    g.at, g.look = at, bearing(y.at, at)
                    break
            g.mem['stays'] = m.rng.uniform(4.0, 9.0)
        if far(me.at, g.at) < 2.5:
            g.mem.setdefault('there', m.now)

    def done(self, m, i, me, g):
        return 'there' in g.mem and m.now - g.mem['there'] > g.mem['stays']

    def given_up(self, m, i, me, g):
        return 'no way there' if 'there' not in g.mem and g.at_it(m.now) > 12.0 else None


class Chat(Rule):
    """... or they come over to you, one at a time, and stand there for a moment."""
    kind, says, rest = 'chat', 'comes over to you', 60.0

    def when(self, m, i, me):
        s = m.scene
        if me.with_you and s.you.at and Stay.stands(m, i, me) and s.you.doing == 'waiting' and s.quiet > 1.3 * m.patience(i) and m.nature[i].near > 0.5 \
                and (m.at_goal(i, 'chat') or not m.many('chat', but=i) and m.many('look', 'chat', but=i) < AWAY):
            yield 0, f'nothing has happened for {s.quiet:.0f} s'

    def worth(self, m, i, me, g):
        return 0.55 + 0.40 * m.nature[i].near

    def place(self, m, i, me, g):
        y = m.scene.you
        g.reach = 0.8
        if g.at is None or math.dist(g.mem['you'], y.at[:2]) > 1.5:
            at = beside(y.at, bearing(y.at, me.at), 0.0, 2.2)
            g.at, g.mem['you'] = at if m.open(y.at, at) else me.at, y.at[:2]
            g.mem.setdefault('stays', m.rng.uniform(7.0, 18.0))
        g.look = bearing(g.at, y.at)
        if far(me.at, g.at) < 1.5:
            g.mem.setdefault('there', m.now)

    def done(self, m, i, me, g):
        return 'there' in g.mem and m.now - g.mem['there'] > g.mem['stays']


class Visit(Rule):
    """A stranger's errand; or in the Tower, while you stand somewhere for long, a counter nearby: the restless first, and never all at once."""
    kind, says, rest = 'visit', 'goes their own way', 25.0

    def when(self, m, i, me):
        s, y = m.scene, m.scene.you
        if not me.with_you:
            yield None, 'an errand of their own'
        elif s.where.kind == 'social' and y.at and y.doing in ('waiting', 'shopping', 'using') and (m.at_goal(i, 'visit') or m.many('visit', but=i) < AWAY):
            idle = m.now - max(y.since, m.last_done.get((i, 'visit'), -99.0))
            if m.at_goal(i, 'visit') or idle > 0.7 * m.patience(i):
                yield None, 'you will be a while'

    def worth(self, m, i, me, g):
        return 0.5 if not me.with_you else 0.95

    def place(self, m, i, me, g):
        if i in m.errands:                                       # (no errand for the moment: they stay where they are)
            g.at, g.reach = m.errands[i](m.now, me.at, m.scene.you.at) or me.at, 3.0

    def given_up(self, m, i, me, g):
        return 'it took too long' if me.with_you and g.at_it(m.now) > 90.0 else None


class Take(Rule):
    """Something to pick up lies near. Nothing tells the brains of such things yet (brain.mind_look): no reader finds ammunition, engrams, chests or
    materials in the game. As soon as one does, they go."""
    kind, says, ended, again = 'take', 'picks something up', 'done', 30.0

    def when(self, m, i, me):
        s, y = m.scene, m.scene.you
        for t in s.look.things:
            at = tuple(t['at'][:3])
            needs = t.get('what') == 'ammo' and (not me.rounds or me.magazine is not None and me.magazine < 0.3)
            if far(me.at, at) > 15.0 or me.with_you and y.at and far(y.at, at) > 25.0 or s.danger(at, 1.0) or not needs and any(p.awake and p.far(at) < 30.0 for p in s.packs):
                continue
            about = tuple(round(v) for v in at)
            if not any(j != i and g.key == ('take', about) for j, g in m.goals.items()):
                yield about, f'{t.get("what", "something")} lies {far(me.at, at):.0f} m off' + (', and it is needed' if needs else '')

    def worth(self, m, i, me, g):
        return 0.80 + (0.5 if 'needed' in g.why else 0.0)

    def place(self, m, i, me, g):
        g.at, g.reach = tuple(map(float, g.about)), 0.6

    def given_up(self, m, i, me, g):
        return 'it cannot be got at' if g.at_it(m.now) > 10.0 else None


class Wait(Rule):
    kind, says = 'wait', 'waits'

    def when(self, m, i, me):
        yield None, 'nobody to go with' if m.scene.you.at is None else 'nothing to do'

    def worth(self, m, i, me, g):
        return 0.05

    def place(self, m, i, me, g):
        g.at = g.at or me.at


RULES = (Leave, Dodge, Help, Hold, Use, Rest, Back, Clear, Stay, Guard, Ahead, Look, Chat, Visit, Take, Wait)


class Mind:
    def __init__(self, scene, who=None, say=print, skills=(), errands=None, rng=None):
        """errands: {number: where that stranger wants to go}, a function (now, me, you) -> place or None."""
        self.scene, self.who, self.say, self.skills, self.errands = scene, who or {}, say, list(skills), errands or {}
        self.rng, self.now = rng or random.Random(), 0.0
        self.rules = {r.kind: r for r in [*(r() for r in RULES), *(r for s in self.skills for r in getattr(s, 'rules', ()))]}
        self.goals, self.stand = {}, {}                              # number: the goal they are at; number: {key: goal} of all that stand
        self.off, self.last_done, self.changes = {}, {}, {}          # (number, *key): until when it is not raised again; (number, kind): when it was done
        self.helps, self.holds, self.broken, self.nature = {}, (), (), {}
        self.lost, self.odds = False, 0.0
        self.slots, self.posts, self.cover = None, None, None

    def name(self, i):
        return f'{self.who[i].p.name} (bot {i})' if self.who.get(i) else f'bot {i}'

    # -- deciding --
    def tick(self, now, helps=None, holds=(), broken=()):
        """helps: {number: whom it is to get up, 0 for you}, holds: who has a place to hold, broken: who has just broken off a fight (their own reflex)."""
        s = self.scene
        self.now, self.helps, self.holds, self.broken = now, helps or {}, holds, broken
        self.nature = {i: Nature(self.who.get(i), now) for i in s.people}
        self._fortunes()
        while s.news:
            self.say('mind: ' + s.news.pop(0))
        for i in [i for i in self.goals if i not in s.people or s.people[i].at is None]:
            del self.goals[i]
            self.stand.pop(i, None)
        for i, me in sorted(s.people.items()):
            if me.at is not None:
                self._decide(i, me)
        given = []
        for i, g in self.goals.items():                          # (places are given out with everybody's goal known)
            self.rules[g.kind].place(self, i, s.people[i], g)
            if g.at is not None and g.kind not in ('leave', 'use'):
                g.at = self.safe(g.at, s.people[i].at, given)
            given += [g.at] if g.at is not None else []
        return dict(self.goals)

    def _decide(self, i, me):
        now, stand, was = self.now, self.stand.setdefault(i, {}), self.goals.get(i)
        became = 'done' if was is not None and stand.get(was.key) is not was else None         # what became of the goal they were at (done: finish())
        for kind, rule in self.rules.items():
            found = {(kind, about): why for about, why in rule.when(self, i, me)}
            for key, why in found.items():
                if key in stand:
                    stand[key].why = why
                elif now >= self.off.get((i, *key), 0.0):
                    stand[key] = Goal(*key, why)
                    stand[key].raised = now
            for key, g in [(k, g) for k, g in stand.items() if k[0] == kind]:
                how, why = None, None
                if key not in found:
                    how = rule.end(self, i, g)
                elif rule.done(self, i, me, g):
                    how, self.off[(i, *key)] = 'done', now + rule.rest
                else:
                    why = rule.given_up(self, i, me, g)
                    if why:
                        how, self.off[(i, *key)] = f'given up: {why}', now + rule.again
                if how:
                    del stand[key]
                    self.last_done[i, kind] = now
                    became = how if g is was else became
                else:
                    g.worth = rule.worth(self, i, me, g)
        for skill in self.skills:
            if hasattr(skill, 'weigh'):
                for g in stand.values():
                    g.worth = skill.weigh(self, i, g)
        wants = sorted(stand.values(), key=lambda g: -g.worth)
        best = wants[0]
        if was is not None and best is not was and stand.get(was.key) is was:
            start = STICK * between(0.6, 1.4, self.nature[i].cool)
            if best.worth < was.worth + start or now - was.begun < LEAST_S and best.worth < was.worth + MUST:
                best = was
        if best is not was:
            self._change(i, was, best, became, next((g for g in wants if g is not best), None))
        self.goals[i] = best

    def _change(self, i, was, g, became, second):
        now, said = self.now, ''
        if was is not None:
            said = f'; {was.kind} {became or "waits"} after {now - was.begun:.0f} s'
            was.spent, was.begun = was.at_it(now), None
        g.begun = now
        self.changes[i] = self.changes.get(i, 0) + 1
        self.say(f'mind: {self.name(i)} {"again " if g.spent else ""}{self.rules[g.kind].says}: {g.why} ({g.worth:.2f}' + (f', {second.kind} {second.worth:.2f}' if second else '')
                 + ')' + said)

    def finish(self, i):
        """Whoever works a goal off says that it is done."""
        g = self.goals.get(i)
        if g and self.stand.get(i, {}).pop(g.key, None):
            self.off[(i, *g.key)] = self.now + self.rules[g.kind].rest
            self.last_done[i, g.kind] = self.now

    def _fortunes(self):
        """Is this fight being lost? Who stands near you, less what they are hurt, against who is awake near you."""
        s, y = self.scene, self.scene.you
        if y.at is None:
            self.lost, self.odds = False, 0.0
            return
        mine = [p for p in s.people.values() if p.with_you]
        up = [p for p in mine if p.at and p.near < 40.0]
        ours = sum(1.0 - min(0.8, p.hurt) for p in up) + (1.0 if y.doing not in ('down', 'gone') else 0.0)
        theirs = sum(p.strong for p in s.packs if p.awake and p.known and p.far(y.at) < 45.0)
        self.odds = theirs / (HANDLES * max(0.5, ours))
        weak = len(mine) - len(up) + (y.doing == 'down') + sum(p.hurt > 0.35 for p in up)
        if self.odds > LOSING and weak * 2 >= len(mine):
            self.lost = True
        elif self.odds < FINE or up and max(p.hurt for p in up) < 0.15:          # (who is left has recovered: another try)
            self.lost = False

    # -- what the rules ask --
    def at_goal(self, i, kind):
        return i in self.goals and self.goals[i].kind == kind

    def many(self, *kinds, but=None):
        return sum(g.kind in kinds for j, g in self.goals.items() if j != but)

    def patience(self, i):
        """Seconds without anything happening that somebody stands still for. (Each has their own, so they don't all set off at once.)"""
        return between(*BORED, self.nature[i].cool) * (1.0 + 0.13 * (i % 5))

    def fallen_at(self, who):
        """Where that one lies: you, or another one by where it stood last."""
        if who == 0:
            return self.scene.you.at
        p = self.scene.people.get(who)
        return p.last if p else None

    @property
    def wide(self):
        """How much further apart than usual they keep."""
        return WIDER if self.now - self.scene.blow_t < WIDER_S else 1.0

    def on(self, at, z):
        f = self.scene.floor
        return (at[0], at[1], z) if f is None else f.on((at[0], at[1], z), 1.0)

    def open(self, a, b):
        f = self.scene.floor
        return f is None or f.open(a, b)

    def safe(self, at, me, given=()):
        """That place, or when it is in a danger the nearest one at its edge that none of the others has been given."""
        d = self.scene.danger(at)
        if d is None:
            return at
        way = bearing(d.at, at) if math.dist(d.at[:2], at[:2]) > 0.5 else bearing(d.at, me)
        for a in (0.0, 0.3, -0.3, 0.6, -0.6, 0.9, -0.9, 1.3, -1.3, 1.8, -1.8, 2.4, -2.4):
            to = self.on(beside(d.at, turn(way + a), 0.0, d.r + 1.5), at[2])
            if to and not self.scene.danger(to) and all(math.dist(to[:2], q[:2]) > 2.0 for q in given):
                return to
        return me

    # -- whom to fight --
    def foe(self, i, me, enemy):
        g, s = self.goals.get(i), self.scene
        if g is None or g.kind == 'hold':
            return 0.0
        who, p = s.people[i], s.pack_of(enemy)
        d = math.dist(me[:2], s.look.enemies[enemy]['pos'][:2]) if enemy in s.look.enemies else 0.0
        if g.kind == 'leave':
            return None                                          # (out of there first)
        if who.hit_by == enemy and self.now - who.hit_t < 3.0:
            return -8.0
        sees = enemy in who.sees
        if d < CLOSE and sees:
            return -8.0
        if g.kind in ('stay', 'back', 'dodge') and g.at is not None and far(me, g.at) > (1.0 if g.kind == 'dodge' else RUN_M):
            return None                                          # (it turns round and runs, and does not walk backwards with its gun up)
        if p is None:                                            # (he came after the last picture)
            return 0.0 if d < SHOOTS else None
        if g.pack == p.key:
            return -6.0
        # on the way, on guard, in another fight: who is awake and in sight, near enough to matter
        if sees and p.awake and d < SHOOTS:
            return 6.0
        return None

    # -- where to be --
    def _mates(self, kinds):
        return tuple(i for i, g in sorted(self.goals.items()) if g.kind in kinds and self.scene.people[i].with_you)

    def share(self, team, places):
        """Who takes which of the places, {number: which}, so that they walk least in all."""
        at = {i: self.scene.people[i].at for i in team}
        cost = lambda i, k: math.dist(at[i][:2], places[k][:2])
        if len(team) <= 5:
            best = min(itertools.permutations(range(len(places)), len(team)), key=lambda ks: sum(cost(i, k) ** 2 for i, k in zip(team, ks)))
            return dict(zip(team, best))
        left, out = list(range(len(places))), {}
        for i in team:
            out[i] = min(left, key=lambda k: cost(i, k))
            left.remove(out[i])
        return out

    def slot(self, i):
        """A place beside or behind you that goes where you go. Where there is no room at your side they come after you on your own way, one behind the other."""
        y, team, w = self.scene.you, self._mates(('stay',)), self.wide
        yaw = y.heading if y.heading is not None else 0.0
        lead = min(3.5, 0.5 * y.speed)
        front = beside(y.at, yaw, 0.0, lead)
        old = self.slots
        if old is None or old[0] != team or abs(turn(old[1] - yaw)) > 1.0:
            old = self.slots = (team, yaw, self.share(team, [beside(front, yaw, w * a, w * b) for a, b in SLOTS[:len(team)]]))
        k = old[2][i]
        side, along = SLOTS[k]
        for a, b in ((w * side, w * along), (side, along), (0.55 * side, along - 1.0)):
            at = beside(front, yaw, a, b)
            if self.open(y.at, at):
                return at
        return y.back(2.5 + 2.0 * w * k) or y.at

    def post(self, i, me):
        """(where to stand while you stand, which way to look): enemies first, then the ways on, the one you came by, and what is left open. Whoever is
        away for a moment finds their post as it was."""
        y, team = self.scene.you, self._mates(('guard', 'look', 'chat', 'visit'))
        old, room = self.posts, NEW_POST if y.doing != 'looking' else 2.0 * NEW_POST          # (nobody runs to and fro with you)
        now = team, (self.wide, len(self.scene.dangers))
        if old is None or old[0] != now or math.dist(old[1], y.at) > room:
            old = self.posts = (now, y.at, self._posts(team))
        at, look = old[2][i]
        if at is None:                                           # (no room there: they stay where they are, or come nearer)
            at = me.at if me.near < 9.0 else y.back(3.0) or y.at
        return at, look

    def _posts(self, team):
        s, y = self.scene, self.scene.you
        social = s.where.kind == 'social'
        looks = []
        if not social:
            to = [(p.nearest(y.at), 0) for p in s.packs if p.known and p.far(y.at) < 60.0] + [(w.door, 2 if w.came else 1 if not w.trod else 3) for w in s.ways]
            for at, first in sorted(to, key=lambda v: (v[1], far(v[0], y.at))):
                yaw = bearing(y.at, at)
                if len(looks) < len(team) and all(abs(turn(yaw - b)) > 0.7 for b, _ in looks):
                    looks.append((yaw, at))
        while len(looks) < len(team):                            # the middle of the widest gap
            if not looks:
                looks.append((y.heading or 0.0, None))
                continue
            round_ = sorted(b for b, _ in looks)
            gap, yaw = max(((b - a) % (2 * math.pi) or 2 * math.pi, a) for a, b in zip(round_, round_[1:] + round_[:1]))
            looks.append((turn(yaw + gap / 2.0), None))
        spots, size = [], 0.55 if social else self.wide
        some = [(5.0, 0.0), (5.0, 0.5), (5.0, -0.5), (3.0, 0.0), (3.0, 0.7), (3.0, -0.7)]
        some += [(r, a) for r in (5.0, 7.5, 10.0) for a in (0.0, 1.0, -1.0, 1.5, -1.5, 2.0, -2.0, 2.5, -2.5, 3.1)]     # (nothing free that way: anywhere round you)
        for yaw, _ in looks:
            spot = None
            for r, aside in some:
                at = beside(y.at, turn(yaw + aside), 0.0, size * r)
                if all(math.dist(at[:2], q[:2]) > 1.8 for q in spots if q) and not s.danger(at, 0.5) and self.open(y.at, at):
                    spot = at
                    break
            spots.append(spot)
        who = self.share(team, [q or beside(y.at, yaw, 0.0, 4.0) for q, (yaw, _) in zip(spots, looks)])
        out = {}
        for i, k in who.items():
            at, (yaw, to) = spots[k], looks[k]
            out[i] = at, None if social else bearing(at or y.at, to) if to and far(at or y.at, to) > 1.0 else yaw
        return out

    def stand_for(self, i, g, me):
        """Where to fight that group from: where one is, when one sees them from there and is near enough to you; else the nearest place that should do.
        g.mem: spot, spot_t (chosen), there (reached), saw (one of them in sight), bad (places without a view), tried (how many since they saw one)."""
        s, y, n, p, now, k = self.scene, self.scene.you, self.nature[i], self.scene.pack(g.about), self.now, g.mem
        home = y.at if me.with_you and y.at else k.setdefault('home', me.at)
        leash = between(*LEASH, n.near) if me.with_you else 40.0
        taken = [q.mem['spot'] for j, q in self.goals.items() if j != i and q.kind == 'clear' and q.mem.get('spot')]
        line = max(p.far(home) + 2.0 - between(0.0, STEP[1], n.nerve), LEAST_M + 5.0)          # (so far from them at most: up with you)
        fits = lambda at: far(at, home) <= leash and LEAST_M <= p.far(at) and not s.danger(at) \
            and (not me.with_you or p.far(at) <= line and math.dist(at[:2], home[:2]) > 1.8)
        apart, spot = CROWD * self.wide, k.get('spot')
        seen = [p.places[e] for e in me.sees if e in p.places]
        if any(not self._in_line(i, me.at, q) for q in seen):
            k['saw'], k['tried'] = now, 0
            if fits(me.at) and p.far(me.at) <= SHOOTS and (spot is None or far(spot, me.at) > g.reach) and all(far(me.at, q) > apart for q in taken):
                k.update(spot=me.at, spot_t=now, there=now)      # it is good enough here
                return me.at
        if spot is not None and fits(spot):
            if k['there'] is None and far(me.at, spot) < 2.5:
                k['there'] = now
            if k['there'] is None and now - k['spot_t'] < 3.0 + far(me.at, spot) / 2.0 or k['there'] is not None and now - max(k['there'], k.get('saw', -99.0)) < BLIND_S:
                return spot
            k['bad'] = (k.get('bad', []) + [spot])[-6:]
            k['tried'] = k.get('tried', 0) + 1
        if spot is not None and now - k.get('asked', -99.0) < 1.0:
            return spot
        new = self._look_for(i, me, p, home, fits, taken, k.get('bad', []), apart)
        if new is None:                                          # (there is none, or none is left to try: near you, and looked for again)
            k['tried'], new = k.get('tried', 0) + 1, self.scene.you.back(2.5) or home
        k.update(asked=now, spot=new, spot_t=now, there=None)
        return new

    def _look_for(self, i, me, p, home, fits, taken, bad, apart):
        """Beside you, a step up or back by their nerve, and round the group on one's own side of you: the shortest walk to where the map says they are in
        sight and nobody is in the way."""
        f, near, step = self.scene.floor, p.nearest(home), between(*STEP, self.nature[i].nerve)
        d = math.dist(near[:2], home[:2])
        base = bearing(home, near) if d > 0.5 else 0.0
        side = 1.0 if turn(bearing(home, me.at) - base) >= 0.0 else -1.0
        r = max(LEAST_M + 1.0, min(SHOOTS - 4.0, d - step))
        some = [beside(home, base, a * side, b) for a in (3.0, 5.5, 8.0, 11.0, -3.0, -5.5, -8.0, -11.0) for b in (min(step, d - LEAST_M - 1.0), 0.0)]
        some += [(near[0] - r * math.cos(base - side * a), near[1] - r * math.sin(base - side * a), home[2]) for a in (0.5, 0.9, -0.5, -0.9)]
        got = []
        for at in some:
            at = self.on(at, home[2])
            if at and fits(at) and all(far(at, q) > apart for q in taken) and all(far(at, q) > CROWD for q in bad):
                got.append((far(me.at, at) + 0.5 * far(at, home) + 6.0 * self._in_line(i, at, near), at))
        got = sorted(got)[:6]
        if got and f is not None:                                # (a wall is not worth a short walk; a doubtful line some of it)
            got = sorted((gap > picture.WALL_M, cost + 4.0 * gap, at) for gap, cost, at in ((f.gap(at, near), cost, at) for cost, at in got))
        return got[0][-1] if got else None

    def _in_line(self, i, at, to):
        """Does somebody of ours stand between there and him?"""
        s, d = self.scene, max(0.1, math.dist(at[:2], to[:2]))
        ux, uy = (to[0] - at[0]) / d, (to[1] - at[1]) / d
        for q in [p.at for j, p in s.people.items() if j != i] + [s.you.at if s.you.doing != 'down' else None]:
            if q is not None:
                along, aside = (q[0] - at[0]) * ux + (q[1] - at[1]) * uy, abs((q[1] - at[1]) * ux - (q[0] - at[0]) * uy)
                if 0.3 < along < d and aside < IN_LINE:
                    return True
        return False

    def behind(self, i):
        """On your own way back, where they don't see it; the same place for everybody who pulls back, a step apart."""
        s, y, now = self.scene, self.scene.you, self.now
        home = y.at or s.people[i].at
        bad = [p for p in s.packs if p.awake and p.far(home) < 60.0]
        if self.cover is None or now - self.cover[0] > 1.0 or far(self.cover[1], home) > 8.0:
            at, best = home, None
            for back in (5.0, 8.0, 12.0, 16.0) if bad else ():
                c = y.back(back)
                if c is None:
                    break
                hidden = s.floor is not None and not any(s.floor.sees(p.nearest(c), c) for p in bad)
                worth = (hidden, min(p.far(c) for p in bad) - 0.5 * back)
                if best is None or worth > best:
                    best, at = worth, c
                if hidden:
                    break
            self.cover = (now, home, at)
        at, aside = self.cover[2], 1.6 * self.wide * ((i % 3) - 1)
        yaw = bearing(bad[0].at, at) if bad else 0.0
        step = beside(at, yaw, aside, 0.0)
        return step if self.open(at, step) else at


def of(where, floor=None, who=None, say=print, road=(), **more):
    """A mind with its picture, for one run."""
    return Mind(picture.Scene(where, floor, road), who, say, **more)
