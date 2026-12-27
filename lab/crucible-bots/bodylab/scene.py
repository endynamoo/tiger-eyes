# SPDX-License-Identifier: GPL-2.0-or-later
"""What is going on, one picture for all the bots: where we are, which ways lead on, who is about, where the enemies stand, and what YOU are doing.

The brains read the game for their own steps, each for itself. Here the same readings become one picture, renewed a few times a second (EVERY), and
mind.py decides by it what everybody wants.

  Scene(where, floor)     one for a run. where: Where, floor: Floor (the walking map) or None
  .renew(now, look)       look: Look, what the brains have read
  .you                    where you are, what you are doing (DOING), since when, which way you go
  .people                 {number: Person}: near you or not, down, moving, idle, how much they have been hurt
  .packs                  the enemies as groups: where, how many, how strong, awake or not, seen by whom and when
  .ways                   the ways on from where you are, the one you came by and those nobody has walked yet
  .dangers                places where somebody died, or is hit, and nobody has seen by what
  .quiet                  so many seconds nothing has happened

The numbers are ours, not measurements. Nothing here reads or writes the game."""
import heapq
import math

EVERY = 0.25                           # s between two pictures
# what you can be doing. looking: to and fro over the same place. using: the game offers you something to use
DOING = ('gone', 'down', 'fighting', 'using', 'shopping', 'going', 'looking', 'waiting')

TRAIL_S = 90.0                         # s your way is remembered
CARRIED_M = 12.0                       # m from one picture to the next: no step, but a respawn or a lift
GOES_M, STANDS_M, LOOK_BACK_S = 4.0, 1.5, 2.5      # m in that time: from here on you go somewhere; under that you stand
SURE_S = 0.6                           # s something new must last before it is what you do (a hit, a fall and a shot count at once)
ROUND_S, ROUND_M, ROUND_NET = 12.0, 20.0, 0.35     # so far walked in that time, and hardly away from where it began: you look for something
SHOT_S = 4.0                           # s after your last shot the fight still goes on
SHOP_M = 4.0                           # m from a counter

LINK_M, LINK_Z = 9.0, 5.0              # m between two of one pack
NOTICE_M, NOTICE_S = 35.0, 1.5         # who has one of us in sight this near for so long has noticed
RUNS = 3.0                             # m/s: nobody on guard moves like that
CALM_S = 12.0                          # s without a sign before a pack counts as asleep again
FRESH_S = 0.8                          # s the game's answer to "is he in sight" holds

KNOWN_S = 12.0                         # s after somebody saw them last, all of us know where they are (as brain.SPOTTED_S has it)
HEARD_M, HEARD_Z = 18.0, 3.5           # m: so near on the same floor one hears them

# a danger: what kills there does not show. (Seen on patrol: most who died without a hit that could be read stood alone, far from any enemy; and
# six of them who stood together fell in the same second, unhurt until then)
JUDGE_S = 1.2                          # s after a death before it is judged: whoever falls in that time as well fell with it
CAUSE_S, CAUSE_M = 4.0, 25.0           # a hit by somebody known so long before, or an enemy so near, is cause enough
BLOW_M = 10.0                          # m: who falls so near to another one at the same moment was hit by the same blow
FALL_M = 5.0                           # m down in the last moments: they fell, and edges.py knows about that
WIDE_M, MORE_M = 8.0, 15.0             # m kept away from such a place; and another one so near to it is the same
ONCE_S, AGAIN_S, BLOW_S = 90.0, 600.0, 45.0       # s it is kept: after the first one, after a second, after one blow that took several
STANDS_THERE_S = 8.0                   # s you stand in the middle of it, and it was none

LOOK_M = 28.0                          # m of walking the ways on are looked for
DOOR_M = 10.0                          # m: that part of a way is what one watches
APART_M = 12.0                         # m between two ways
WALL_M = 2.0                           # m without floor on a line: a wall
HOP_M = 4.0                            # m over the floor at most: more is a fall


def turn(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


def bearing(a, b):
    return math.atan2(b[1] - a[1], b[0] - a[0])


def far(a, b):
    """Metres between two places as somebody on foot sees it: another floor is further than it looks."""
    up = abs(a[2] - b[2])
    return math.dist(a[:2], b[:2]) + (1.5 * up if up > 2.5 else 0.0)


def beside(at, yaw, side, along):
    """A place side metres to the left of somebody who looks along yaw, and along metres ahead."""
    c, s = math.cos(yaw), math.sin(yaw)
    return at[0] + c * along - s * side, at[1] + s * along + c * side, at[2]


class Where:
    """The place: what kind of activity (session.kind_of), its name, its world. area: the server's number for the part you are in, when its log has
    it (it has no names for them); part: the piece of floor you stand on; both with since when."""

    def __init__(self, kind=None, name='', world=''):
        self.kind, self.name, self.world = kind, name, world
        self.area = self.part = None
        self.since = 0.0

    def __str__(self):
        return ', '.join(str(v) for v in (self.name or self.world, self.kind, self.area is not None and f'area {self.area}') if v)


class Look:
    """What the brains have read, as Scene.renew wants it. Places are (x, y, z), None for who is not there."""

    def __init__(self, poses, enemies=None, sees=None, hits=None, struck=None, strangers=(), down=None, fired=-99.0, aims=None, hands=False, shops=(), area=None,
                 spotted=None, rounds=None, things=(), uses=None):
        self.poses = poses                 # {number: place}, 0 is you
        self.enemies = enemies or {}       # {enemy: {'pos', and if known 'vel', 'strong' (1 is an ordinary one), 'wanted' (the script waits until he falls)}}
        self.sees = sees or {}             # {number: {enemy: (0 or 1, when the game said so)}}
        self.spotted = spotted or {}       # {enemy: when one of us saw him last}
        self.hits = hits or {}             # {number: (when it was hit last, by whom or None, share of its health that is gone[, from which way])}
        self.rounds = rounds or {}         # {number: (share of the magazine that is left or None, has it any rounds at all)}
        self.things = things               # what lies about to be picked up or opened: [{'at', 'what'}] ('ammo', 'chest' ...)
        self.uses = uses or {}             # {number: place}: who is to use something there that the script waits for
        self.struck = struck or {}         # {enemy: when one of us hit it}
        self.strangers = strangers         # who is about, but not with you
        self.down = down                   # where you lie, None: you stand
        self.fired, self.aims = fired, aims    # when you last shot, and which way you look (radians) or None
        self.hands = hands                 # the game offers you something to use, or you are at it
        self.shops, self.area = shops, area


class You:
    def __init__(self):
        self.at, self.doing, self.since = None, 'gone', None
        self.heading, self.speed, self.fights = None, 0.0, None      # fights: the pack you are at (its key)
        self.trail = []                    # (when, where), the oldest first
        self.maybe = None                  # (what you seem to be doing now, since when)

    def back(self, metres):
        """Where you were so many metres of your way ago; None when nobody knows that far back."""
        left = metres
        for (_, a), (_, b) in zip(self.trail[::-1], self.trail[-2::-1]):
            step = math.dist(a, b)
            if step >= left:
                k = left / max(step, 1e-6)
                return tuple(a[n] + (b[n] - a[n]) * k for n in range(3))
            left -= step
        return None


class Person:
    def __init__(self, i):
        self.i, self.at, self.doing, self.with_you = i, None, 'down', True
        self.since, self.speed, self.near = 0.0, 0.0, 0.0            # near: metres from you
        self.hurt, self.hit_t, self.hit_by, self.hit_way, self.sees = 0.0, -99.0, None, None, ()
        self.magazine, self.rounds = None, True                      # the share that is left of it; has it any rounds at all
        self.was = None                    # (when, where) a moment ago
        self.heights = []                  # [(when, z)] of the last moments
        self.last = None                   # where it stood last


class Pack:
    """Enemies who stand together. key: the same pack keeps it while some of it are left."""

    def __init__(self, key):
        self.key, self.who, self.at, self.places = key, (), None, {}
        self.strong, self.seen_by = 0.0, ()
        self.awake, self.sign_t, self.seen_since = False, -99.0, None
        self.fought_t = self.hit_t = self.seen_t = -99.0              # when one of us hit one of them, the other way round, and saw one of them
        self.known = self.wanted = False                             # do we know that they are there; does the script wait until they fall

    def __len__(self):
        return len(self.who)

    def far(self, at):
        """Metres from there to the nearest of them."""
        return min(far(p, at) for p in self.places.values())

    def nearest(self, at):
        return min(self.places.values(), key=lambda p: far(p, at))


class Danger:
    """Somebody died here, or is hit, and nobody has seen by what. blow: several at once."""

    def __init__(self, key, at, r, until, why, blow=False):
        self.key, self.at, self.r, self.until, self.why, self.blow = key, at, r, until, why, blow
        self.died, self.yours = 1, 0.0                               # yours: s you have stood there unharmed

    def holds(self, at, more=0.0):
        return math.dist(at[:2], self.at[:2]) < self.r + more and abs(at[2] - self.at[2]) < 8.0


class Way:
    """A way on: at, some 28 m of walking away; door, the part of it one can watch from here. came: you came by it. trod: you have been there."""

    def __init__(self, at, door):
        self.at, self.door, self.came, self.trod = at, door, False, False


class Floor:
    """What the picture asks of the walking map (navmesh.NavMesh)."""

    def __init__(self, nm):
        self.nm = nm

    def on(self, at, snap=0.6):
        """That place on the floor, or None: nobody can stand there."""
        got = self.nm.locate_all(at[0], at[1], at[2], snap, 1)
        return tuple(float(v) for v in got[0][1][:3]) if got else None

    def under(self, at):
        """The floor under somebody who hops; None where the map has none."""
        got = [p for _, p in self.nm.locate_all(at[0], at[1], None, 0.3, 8) if at[2] - HOP_M <= p[2] <= at[2] + 0.6]
        return tuple(float(v) for v in max(got, key=lambda p: p[2])[:3]) if got else None

    def part(self, at):
        got = self.nm.locate_all(at[0], at[1], at[2], 1.5, 1)
        return self.nm.islands[got[0][0]] if got else None

    def open(self, a, b):
        """Is the straight way from a to b floor all along, without a step nobody could walk up?"""
        n, z = max(1, int(math.dist(a[:2], b[:2]) / 0.7)), a[2]
        for k in range(1, n + 1):
            got = self.nm.locate_all(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n, z, 0.35, 1)
            if not got or abs(got[0][1][2] - z) > 1.0:
                return False
            z = got[0][1][2]
        return True

    def gap(self, a, b):
        """The longest piece without floor on the line from a to b, metres: the map knows walls only as that."""
        d = math.dist(a[:2], b[:2])
        n, most, some = max(2, int(d / 0.7)), 0, 0
        for k in range(1, n):
            some = 0 if self.nm.locate_all(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n, None, 0.35, 1) else some + 1
            most = max(most, some)
        return most * d / n

    def sees(self, a, b):
        """Could one see from a to b? More than two metres without floor are taken for a wall (as brain.clear_shot has it)."""
        return self.gap(a, b) <= WALL_M

    def ways(self, at):
        """[Way] that lead on from there: one for each place some 28 m of walking away, no two of them close together."""
        nm, got = self.nm, self.nm.locate_all(at[0], at[1], at[2], 2.0, 1)
        if not got:
            return []
        first, d = got[0][0], {got[0][0]: 0.0}
        came, todo, done, edge = {}, [(0.0, first)], set(), []
        while todo:
            m, i = heapq.heappop(todo)
            if i in done:
                continue
            done.add(i)
            if m > LOOK_M:
                edge.append((m, i))
                continue
            for j in [w[0] for w in nm.adj[i]] + [w[0] for w in nm.jump[i]]:
                step = m + math.dist(nm.cent[i], nm.cent[j])
                if j not in done and step < d.get(j, 1e9):
                    d[j], came[j] = step, i
                    heapq.heappush(todo, (step, j))
        out = []
        for _, i in sorted(edge):
            p = tuple(float(v) for v in nm.cent[i])
            if any(math.dist(p, w.at) < APART_M for w in out):
                continue
            k = i
            while k in came and d[k] > DOOR_M:
                k = came[k]
            out.append(Way(p, tuple(float(v) for v in nm.cent[k])))
        return out


class Scene:
    def __init__(self, where=None, floor=None, road=()):
        """road: a walk through this place that is known already (your recording of it), as places in order."""
        self.where, self.floor, self.road = where or Where(), floor, [tuple(p[:3]) for p in road]
        self.now, self.you, self.people, self.packs, self.ways = 0.0, You(), {}, [], []
        self.looked, self.trod, self.keys = None, set(), 0           # looked: (when, where) the ways were looked for
        self.dangers, self.news, self.fallen, self.nowhere = [], [], [], []      # news: what the log should hear; fallen: [(when, Person, where, what it was hit by)]
        self.stir_t, self.blow_t = -99.0, -99.0                      # when something happened last; when one blow took several

    # -- the picture --
    def renew(self, now, look):
        """The next picture. Who is asked every step of a brain gets the last one."""
        self.now, self.look = now, look
        self._packs(now, look)
        self._people(now, look)
        self._you(now, look)
        self._where(now, look)
        self._dangers(now, look)
        y = self.you
        if y.doing in ('gone', 'down', 'fighting', 'going') or any(p.awake and p.far(y.at) < 60.0 for p in self.packs) \
                or any(now - p.hit_t < 1.0 or p.at is None for p in self.people.values()):
            self.stir_t = now
        self.packs.sort(key=lambda p: (p.far(self.you.at) if self.you.at else 0.0, p.key))
        return self

    @property
    def quiet(self):
        return self.now - max(self.stir_t, self.you.since or 0.0)

    def danger(self, at, more=0.0):
        """The danger that place is in, or None."""
        return next((d for d in self.dangers if d.holds(at, more)), None)

    def crosses(self, a, b):
        """Does the straight way from a to b lead through a danger, or close by one, that neither of them is in?"""
        n = max(1, int(math.dist(a[:2], b[:2]) / 2.0))
        for d in self.dangers:
            if not d.holds(a) and not d.holds(b) and any(d.holds((a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n, a[2]), 1.0) for k in range(n + 1)):
                return True
        return False

    def pack(self, key):
        return next((p for p in self.packs if p.key == key), None)

    def pack_of(self, enemy):
        return next((p for p in self.packs if enemy in p.places), None)

    def _packs(self, now, look):
        at = {e: tuple(v['pos'][:3]) for e, v in sorted(look.enemies.items(), key=lambda kv: str(kv[0])) if v.get('pos')}
        left, groups = list(at), []
        while left:
            some, todo = [], [left.pop(0)]
            while todo:
                a = todo.pop()
                some.append(a)
                for b in [b for b in left if math.dist(at[a][:2], at[b][:2]) < LINK_M and abs(at[a][2] - at[b][2]) < LINK_Z]:
                    left.remove(b)
                    todo.append(b)
            groups.append(some)
        # the same pack as before is the one it has most of its people from
        old, out = {p.key: p for p in self.packs}, []
        same = sorted(((sum(e in p.places for e in some), -p.key, n) for n, some in enumerate(groups) for p in old.values()), reverse=True)
        taken = {}
        for n_same, key, n in same:
            if n_same and n not in taken and -key in old:
                taken[n] = old.pop(-key)
        for n, some in enumerate(groups):
            p = taken.get(n)
            if p is None:
                self.keys += 1
                p = Pack(self.keys)
            p.who, p.places = tuple(some), {e: at[e] for e in some}
            p.at = tuple(sum(v[k] for v in p.places.values()) / len(some) for k in range(3))
            p.strong = sum(look.enemies[e].get('strong') or 1.0 for e in some)
            self._awake(now, look, p)
            p.wanted = any(look.enemies[e].get('wanted') for e in some)
            p.seen_t = max([p.seen_t, *(look.spotted.get(e, -99.0) for e in some), now if p.seen_by else -99.0])
            heard = any(q and math.dist(q[:2], v[:2]) < HEARD_M and abs(q[2] - v[2]) < HEARD_Z for q in look.poses.values() for v in p.places.values())
            p.known = heard or now - max(p.seen_t, p.fought_t, p.hit_t) < KNOWN_S
            out.append(p)
        self.packs = out

    def _awake(self, now, look, p):
        """Do they know of us? They hit somebody, were hit, run about, or have had one of us in sight for a while."""
        seen = [i for i, by in look.sees.items() if any(e in p.places and v[0] and now - v[1] < FRESH_S for e, v in by.items())]
        p.seen_by = tuple(sorted(seen))
        near = any(look.poses.get(i) and p.far(look.poses[i]) < NOTICE_M for i in seen)
        p.seen_since = (now if p.seen_since is None else p.seen_since) if near else None
        p.fought_t = max([p.fought_t, *(look.struck[e] for e in p.who if e in look.struck)])
        p.hit_t = max([p.hit_t, *(h[0] for h in look.hits.values() if h[1] in p.places)])
        runs = any(math.hypot(*(look.enemies[e].get('vel') or (0.0, 0.0))[:2]) > RUNS for e in p.who)
        sign = max(p.fought_t, p.hit_t, now if runs or p.seen_since is not None and now - p.seen_since >= NOTICE_S else -99.0)
        p.sign_t = max(p.sign_t, sign)
        p.awake = now - p.sign_t < CALM_S

    def _people(self, now, look):
        you = look.poses.get(0) or look.down
        for i, at in look.poses.items():
            if i == 0:
                continue
            p = self.people.setdefault(i, Person(i))
            p.with_you = i not in look.strangers
            was, p.at = p.at, at and tuple(at[:3])
            if p.at is None:
                doing, p.was, p.speed = 'down', None, 0.0
                if was is not None:
                    self.fallen.append((now, p, was, max(z for _, z in p.heights) - was[2] if p.heights else 0.0))
                    p.heights = []
            else:
                p.last, p.heights = p.at, [(t, z) for t, z in p.heights if now - t < 1.5] + [(now, p.at[2])]
                if was is None or p.was is None or math.dist(p.was[1], p.at) > CARRIED_M:
                    p.was, p.speed = (now, p.at), 0.0
                elif now - p.was[0] > 0.45:
                    p.speed, p.was = math.dist(p.was[1][:2], p.at[:2]) / (now - p.was[0]), (now, p.at)
                doing = 'moving' if p.speed > 1.0 else 'idle'
            if doing != p.doing:
                p.doing, p.since = doing, now
            p.near = far(p.at, you) if p.at and you else 99.0
            if p.at is None:                                         # (what it was like when it stood is what tells why it does not)
                continue
            p.hit_t, p.hit_by, p.hurt, p.hit_way = (*look.hits.get(i, (-99.0, None, 0.0)), None)[:4]
            p.magazine, p.rounds = look.rounds.get(i, (None, True))
            p.sees = tuple(e for e, v in look.sees.get(i, {}).items() if v[0] and now - v[1] < FRESH_S)
        for i in [i for i in self.people if i not in look.poses]:
            del self.people[i]

    def _you(self, now, look):
        y = self.you
        y.since = now if y.since is None else y.since
        at = look.poses.get(0) or look.down
        at = at and (self.floor and self.floor.under(at) or tuple(at[:3]))
        if at and y.trail and math.dist(y.trail[-1][1], at) > CARRIED_M:
            y.trail = []
        if at:
            y.trail.append((now, at))
            while now - y.trail[0][0] > TRAIL_S:
                y.trail.pop(0)
        y.at = at
        doing, y.fights = self._doing(now, look)
        if doing != (y.maybe or (None,))[0]:
            y.maybe = (doing, now)
        if doing != y.doing and (doing in ('gone', 'down', 'fighting') or now - y.maybe[1] >= SURE_S):
            y.doing, y.since = doing, y.maybe[1]

    def _doing(self, now, look):
        """(what you seem to be doing, the pack you are at or None)"""
        y = self.you
        if y.at is None:
            return 'gone', None
        then = [p for t, p in y.trail if now - t <= LOOK_BACK_S]
        net = math.dist(then[0][:2], y.at[:2])
        lately = [(t, p) for t, p in y.trail if now - t <= 1.0]
        y.speed = sum(math.dist(a[1][:2], b[1][:2]) for a, b in zip(lately, lately[1:])) / max(0.25, now - lately[0][0])
        b = y.back(5.0)
        if b is not None and net > STANDS_M:
            y.heading = bearing(b, y.at)
        fights = self._your_fight(now, look)
        if look.down is not None and look.poses.get(0) is None:
            return 'down', fights
        if fights is not None:
            return 'fighting', fights
        if look.hands and net < STANDS_M:
            return 'using', None
        if net < STANDS_M and any(math.dist(s[:2], y.at[:2]) < SHOP_M for s in look.shops):
            return 'shopping', None
        way = [p for t, p in y.trail if now - t <= ROUND_S]
        long = sum(math.dist(a[:2], b[:2]) for a, b in zip(way, way[1:]))
        if long > ROUND_M and math.dist(way[0][:2], y.at[:2]) < ROUND_NET * long:
            return 'looking', None
        if net >= GOES_M:
            return 'going', None
        if net < STANDS_M:
            return 'waiting', None
        return y.maybe[0] if y.maybe and y.maybe[0] in ('going', 'waiting', 'looking') else 'waiting', None

    def _your_fight(self, now, look):
        """The pack you are at: where you shoot, for a while after the last shot, or who is awake close by and you don't run from it."""
        y = self.you
        about = [p for p in self.packs if p.far(y.at) < 70.0]
        if now - look.fired < 2.0 * EVERY:                       # (whoever cannot be seen from where you stand is not whom you shoot at)
            seen = [p for p in about if p.awake or p.seen_by or self.floor is None or self.floor.gap(y.at, p.nearest(y.at)) < 0.6 * WALL_M]
            if look.aims is not None:
                aside = lambda p: min(abs(turn(bearing(y.at, q) - look.aims)) for q in p.places.values())
                ahead = [p for p in seen if aside(p) < 0.5]
                if ahead:
                    return min(ahead, key=lambda p: (p.key != y.fights, aside(p) + p.far(y.at) / 60.0)).key
            if seen:
                return min(seen, key=lambda p: (not p.awake, p.far(y.at))).key
        elif now - look.fired < SHOT_S and any(p.key == y.fights for p in about):
            return y.fights
        close = [p for p in about if p.awake and p.far(y.at) < 25.0 and p.seen_by]
        if close and y.speed < 4.0:
            return min(close, key=lambda p: p.far(y.at)).key
        return None

    def _dangers(self, now, look):
        """What kills without being seen: whoever fell a moment ago is judged when it is clear who fell with them."""
        ripe = [f for f in self.fallen if now - f[0] >= JUDGE_S]
        if ripe and not any(p.at for p in self.people.values()):
            self.fallen, ripe = [], []                               # (all of them at once: the world is gone, or this fight is over)
        while ripe:
            _, _, at, _ = ripe[0]
            same = [f for f in self.fallen if math.dist(f[2], at) < BLOW_M]
            ripe = [f for f in ripe if f not in same]
            self.fallen = [f for f in self.fallen if f not in same]
            stood = [f for f in same if f[3] < FALL_M]               # (who fell off something: edges.py)
            whole = [f for f in stood if f[1].hurt < 0.5]
            mid = tuple(sum(f[2][k] for f in stood) / len(stood) for k in range(3)) if stood else at
            wide = max((math.dist(f[2], mid) for f in stood), default=0.0)
            if len(whole) >= 2:
                self.blow_t = now
                self._danger(now, mid, wide + WIDE_M, BLOW_S, f'{len(stood)} died there at once, unhurt until then', len(stood), True)
            else:
                for t, p, q, _ in stood:
                    hit = t - p.hit_t < CAUSE_S and p.hit_by is not None
                    near = any(k.far(q) < CAUSE_M or any(e in k.places for e in p.sees) for k in self.packs)
                    if not hit and not near:
                        self._danger(now, q, WIDE_M, ONCE_S, 'somebody died there, and nobody saw by what', 1)
        # hit again and again on one spot, and nobody knows by whom
        self.nowhere = [h for h in self.nowhere if now - h[0] < CAUSE_S]
        for p in self.people.values():
            if p.at and p.hit_by is None and now - p.hit_t < EVERY + 0.05 and not p.sees and p.hit_t not in [h[0] for h in self.nowhere]:
                self.nowhere.append((p.hit_t, p.at))
        for t, at in list(self.nowhere):
            if sum(math.dist(at, q) < WIDE_M for _, q in self.nowhere) >= 3 and not self.danger(at):
                self._danger(now, at, WIDE_M, BLOW_S, 'whoever stands there is hit, and nobody sees by what', 0)
        y = self.you
        for d in self.dangers:
            if y.at and y.doing != 'down' and math.dist(y.at, d.at) < 0.5 * d.r:
                d.yours += EVERY
        for d in [d for d in self.dangers if now > d.until or d.yours > STANDS_THERE_S]:
            self.dangers.remove(d)
            self.news.append(f'danger: the place at ({d.at[0]:.0f}, {d.at[1]:.0f}, {d.at[2]:.0f}) is open again: ' + ('you stand there, and nothing happens' if d.yours > STANDS_THERE_S else 'nothing more has happened there'))

    def _danger(self, now, at, r, secs, why, died, blow=False):
        old = next((d for d in self.dangers if math.dist(d.at, at) < MORE_M), None)
        if old is None:
            self.keys += 1
            old = Danger(self.keys, at, r, now + secs, why, blow)
            old.died = died
            self.dangers.append(old)
        else:                                                        # it is the same thing, and it is wider than we thought
            mid = tuple((old.at[k] + at[k]) / 2.0 for k in range(3))
            old.r = min(25.0, max(old.r, r) + math.dist(old.at, at) / 2.0)
            old.at, old.until, old.yours, old.blow = mid, now + max(secs, AGAIN_S if old.died + died >= 2 and not blow else secs), 0.0, old.blow or blow
            old.died += died
            old.why = f'{old.died} have died there, and nobody saw by what'
        self.news.append(f'danger at ({old.at[0]:.0f}, {old.at[1]:.0f}, {old.at[2]:.0f}): {old.why}; everybody keeps {old.r:.0f} m away for {old.until - now:.0f} s')

    def _where(self, now, look):
        w, y = self.where, self.you
        if look.area is not None and look.area != w.area:
            w.area, w.since, self.looked = look.area, now, None
        if y.at is None:
            return
        self.trod.add((int(y.at[0] // 6), int(y.at[1] // 6), int(y.at[2] // 5)))
        if self.floor is None or self.looked and now - self.looked[0] < 6.0 and math.dist(self.looked[1], y.at) < 6.0:
            return
        self.looked = (now, y.at)
        w.part = self.floor.part(y.at) if w.part is None or self.ways == [] or now - w.since > 1.0 else w.part
        self.ways = self.floor.ways(y.at)
        behind = [p for t, p in y.trail if now - t < 60.0]
        for v in self.ways:
            v.trod = (int(v.at[0] // 6), int(v.at[1] // 6), int(v.at[2] // 5)) in self.trod
            v.came = any(math.dist(v.at, p) < 6.0 for p in behind)

    # -- what follows from it --
    def ahead(self, metres):
        """A place so far on from you: along the road if there is one, else on the way you are going, or by the only one nobody has walked. None: who knows."""
        y = self.you
        if y.at is None:
            return None
        if self.road:
            k = min(range(len(self.road)), key=lambda n: far(self.road[n], y.at))
            if far(self.road[k], y.at) < 12.0:
                left = metres
                while k + 1 < len(self.road) and left > 0:
                    left -= math.dist(self.road[k], self.road[k + 1])
                    k += 1
                return self.road[k]
        new = [w for w in self.ways if not w.came and not w.trod]
        fits = [w for w in new if y.heading is not None and abs(turn(bearing(y.at, w.door) - y.heading)) < 0.8]
        if fits:
            w = min(fits, key=lambda w: abs(turn(bearing(y.at, w.door) - y.heading)))
        elif len(new) == 1:
            w = new[0]
        else:
            return None
        to = w.door if metres <= DOOR_M + 2.0 else w.at
        return to if math.dist(y.at, to) <= 1.5 * metres else None

    def line(self):
        """The picture in one line, for the log."""
        y = self.you
        packs = ', '.join(f'{len(p)} {"awake" if p.awake else "asleep"} {p.far(y.at):.0f} m off{"" if p.known else " (nobody has seen them)"}' for p in self.packs[:4]) if y.at else ''
        people = {}
        for p in self.people.values():
            people[p.doing] = people.get(p.doing, 0) + 1
        bad = f'; {len(self.dangers)} dangers' if self.dangers else ''
        return f'{self.where}: you are {y.doing} for {self.now - y.since:.0f} s; {packs or "no enemies"}; {len(self.ways)} ways on; people {people}{bad}'
