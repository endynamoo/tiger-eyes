# SPDX-License-Identifier: GPL-2.0-or-later
"""Where somebody looks, and how their view gets there.

They used to draw a new direction every few seconds and swing round to it at one speed, which looked like a radar. A person looks AT something:

  a focus    one thing at a time, held for a while: who talks to them, you when you come up, somebody who walks by. What is behind them they don't see, only
             hear when it is close; what they have just looked at does not interest them again at once. With nothing to look at the view rests, and drifts a little
  a hit      whoever is hit turns to where it came from, after their reaction, whatever they were looking at
  the body   a glance to the side is the head's: up to GLANCE from where the body rests, and back. For more the body has to turn, and it only does that
             for something that matters. A large turn is walked, not spun on the spot (Gaze.steps)
  the turn   starts and ends softly (a damped spring): slow for a glance, quicker after a hit. A hand on a stick has a top speed, and in a fight too:
             a casual comes round to an enemy behind them in more than a second, a sweat in little more than half of one (Gaze.aim)

The numbers are ours, not measurements of players. Nothing here reads or writes the game."""
import math

GLANCE = math.radians(48)             # as far as one looks aside without turning round
SEES = math.radians(105)              # to each side: further round nothing is seen
HEARS = 4.0                           # m: steps behind one are heard
WIDE = math.radians(70)               # a turn of the body from here on is walked
HIT_S = 2.2                           # so long somebody looks where a hit came from
BORED_S = 14.0                        # what was looked at is of no interest again for so long
CALM_S = (4.0, 11.0)                   # after a look at somebody they look ahead for a while: in a crowd there is always somebody
SWAY, CORNER = math.radians(14), math.radians(55)      # the walk sways by so much, and the view does not; from here on it is a corner
DRIFT = math.radians(2.5)
SOFT = {'glance': (3.2, 1.2, 6.0), 'turn': (4.0, 2.3, 9.0), 'hit': (8.0, 4.2, 30.0)}      # how: (1/s, stiffness; rad/s at most; rad/s2 to get going)
AIM = (7.0, 2.4, 18.0), (12.0, 4.5, 45.0)          # the same for an aim: the worst hand there is, and the best
ON_IT = math.radians(6)               # nearer than this an aim is held on its target, and no longer brought there


def wrap(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


class Thing:
    """Something one could look at. pull: how much it matters, 1 is somebody who walks by; from 2 on the body turns for it."""

    def __init__(self, key, at, pull=1.0, hold=(1.5, 4.0)):
        self.key, self.at, self.pull, self.hold = key, at, pull, hold


class Gaze:
    def __init__(self, rng, yaw=None):
        self.rng = rng
        self.yaw = rng.uniform(-math.pi, math.pi) if yaw is None else yaw
        self.rest = self.yaw                         # where the body stands to
        self.speed, self.how, self.want = 0.0, 'glance', self.yaw
        self.focus, self.until, self.seen = None, 0.0, {}          # what they look at, how long; what they have looked at: until when it bores them
        self.calm = 0.0                              # until when nobody who merely walks by catches their eye
        self.shot = None                             # (from when, until when, where to) after a hit
        self.phase = rng.uniform(0.0, 60.0)

    def hit(self, now, me, source, reaction=0.25):
        """They were hit from there: (x, y)."""
        if not self.shot or now > self.shot[0]:
            self.shot = (now + reaction, now + reaction + HIT_S, math.atan2(source[1] - me[1], source[0] - me[0]))

    def under_fire(self, now):
        """The direction they look because of a hit, or None."""
        return self.shot[2] if self.shot and self.shot[0] <= now < self.shot[1] else None

    def ahead(self, way):
        """They walk that way: they look where they go, and will stand like that."""
        self.focus, self.want, self.how, self.rest = None, way, 'turn', way

    def along(self, way, dt):
        """They walk that way and may look about meanwhile: the body faces where they go, not every sway of the walk."""
        off = wrap(way - self.rest)
        if abs(off) > CORNER:
            self.rest = way
        elif abs(off) > SWAY:
            self.rest = wrap(self.rest + (off - math.copysign(SWAY, off)) * min(1.0, dt / 0.5))

    def fixed(self, at, me):
        """They have something in front of them, a counter: that is where the body faces."""
        self.focus, self.how, self.rest = None, 'turn', math.atan2(at[1] - me[1], at[0] - me[0])
        self.want = self.rest

    def around(self, now, me, things):
        """They stand somewhere. things: what there is to look at now."""
        by = {t.key: t for t in things}
        towards = lambda t: math.atan2(t.at[1] - me[1], t.at[0] - me[0])
        if self.focus is not None and (self.focus not in by or now >= self.until):      # (0 is somebody: you)
            self.seen[self.focus] = now + BORED_S * self.rng.uniform(0.6, 1.4)
            self.focus, self.calm = None, now + self.rng.uniform(*CALM_S)
        best = None
        for t in things:
            if t.key == self.focus or t.pull <= 0.0 or now < self.seen.get(t.key, 0.0) and t.pull < 3.0 or now < self.calm and t.pull < 2.0:
                continue
            aside, far = abs(wrap(towards(t) - self.yaw)), math.dist(t.at[:2], me[:2])
            if aside > SEES and far > HEARS or abs(wrap(towards(t) - self.rest)) > GLANCE and t.pull < 2.0:
                continue                             # (not seen; or not worth turning round for)
            worth = t.pull / (1.0 + far / 12.0)
            if best is None or worth > best[0]:
                best = (worth, t)
        if best and (self.focus is None or best[1].pull > by[self.focus].pull + 0.5):
            t = best[1]
            self.focus, self.until = t.key, now + self.rng.uniform(*t.hold)
            if abs(wrap(towards(t) - self.rest)) > GLANCE:
                self.rest = towards(t)               # the body goes with it
        if self.focus is not None:
            self.want = towards(by[self.focus])
            self.how = 'turn' if abs(wrap(self.want - self.yaw)) > GLANCE else 'glance'
        else:
            if self.how != 'turn' or abs(wrap(self.rest - self.yaw)) < 0.1:
                self.how = 'glance'
            slow = now + self.phase
            self.want = self.rest + DRIFT * (math.sin(slow * 0.37) + 0.5 * math.sin(slow * 0.91))

    def turn(self, now, dt):
        """The view now, on its way to what they want to look at."""
        want, spring = self.order(now)
        return self._bring(want, dt, *spring)

    def order(self, now):
        """(where they want to look, the spring that brings them there), for who turns the view themselves (hand.py)."""
        fire = self.under_fire(now)
        return (self.want, SOFT[self.how]) if fire is None else (fire, SOFT['hit'])

    @staticmethod
    def aiming(skill):
        """The spring of an aim. skill: 0 to 1."""
        return tuple(a + (b - a) * max(0.0, min(1.0, skill)) for a, b in zip(*AIM))

    def aim(self, want, dt, skill=0.6):
        """The view now, on its way to where they aim."""
        stiff, most, go = self.aiming(skill)
        self.focus, left = None, wrap(want - self.yaw)
        if abs(left) > ON_IT:
            self._bring(want, dt, stiff, most, go)
        else:
            step = max(-most * dt, min(most * dt, left))
            self.yaw, self.speed = wrap(self.yaw + step), step / dt if dt > 0 else 0.0
        self.rest = self.want = self.yaw
        return self.yaw

    def _bring(self, want, dt, stiff, most, go):
        for _ in range(max(1, math.ceil(dt * 60))):  # (small steps: a slow loop must not make it swing)
            h = dt / max(1, math.ceil(dt * 60))
            push = stiff * stiff * wrap(want - self.yaw) - 2.0 * stiff * self.speed
            self.speed += (max(-go, min(go, push)) if push * self.speed >= 0.0 else push) * h       # (it may brake as it likes)
            self.speed = max(-most, min(most, self.speed))
            self.yaw = wrap(self.yaw + self.speed * h)
        return self.yaw

    def steps(self, now):
        """How much they walk (0 to 1) while the body turns far round: nobody spins on the spot."""
        left = abs(wrap(self.want - self.yaw))
        return 0.35 if self.how == 'turn' and left > WIDE and self.under_fire(now) is None else 0.0
