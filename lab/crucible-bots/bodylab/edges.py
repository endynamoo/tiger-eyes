# SPDX-License-Identifier: GPL-2.0-or-later
"""Not walking off cliffs: what a bot does at an edge, and what everybody learns from somebody's fall.

  look(...)   from what the rays say of the ground ahead: go, slow down, or stop
  Falls       where somebody went over an edge and died: kept for each world (falls-<world>.json, yours, never in the repository). Nobody walks
              toward such a place again without a way over the map that leads there, and ways are found round it. The same for places that kill without
              anybody or anything to be seen: the game has such zones, and on patrol two bots died in one in the same second

The numbers are ours. Nothing here reads or writes the game: it is told where everybody is."""
import json
import math
import os

PROBES = (1.5, 3.5)           # m ahead where the ground is looked for: one step, and as far as a sprint gets before the answer is in
STEP_DOWN, DEEP = 2.5, 5.0    # m: more than this at the next step is an edge; more than this further on is one to slow down for
FAST = 3.0                    # m/s: from here on a stop needs a push back


def look(drops, speed, known=False):
    """'go', 'slow', 'stop' or 'back'. drops: how far down the ground is at each of PROBES, None for none found. known: somebody fell to their death
    right ahead."""
    at_step, further = drops
    if known or at_step is None or at_step > STEP_DOWN:
        return 'back' if speed > FAST else 'stop'
    if further is None or further > DEEP:
        return 'slow'
    return 'go'


class Falls:
    HEIGHT = 5.0              # m below the last step on the ground: they did not die up there
    AIR = -4.0                # m/s: faster down than any stairs
    WIDE = 3.5                # m from such a place
    KEPT = 200
    ZONE = 7.0                # m round a place that killed
    SURE = 2                  # deaths there: from then on nobody steps in, before that ways only go round it

    def __init__(self, path=None):
        self.path, self.edges, self.zones, self.seen, self.foot = path, [], [], {}, {}      # zones: [x, y, z, how many died]
        self.you = None                                  # since when you stand in one
        try:
            with open(path, encoding='utf-8') as f:
                kept = json.load(f)
            self.edges = [tuple(map(float, p[:3])) for p in kept['edges']]
            self.zones = [[*map(float, z[:3]), int(z[3])] for z in kept.get('zones', ())]
        except (OSError, TypeError, ValueError, KeyError, IndexError, AttributeError):
            pass

    def _keep(self):
        if self.path:
            try:
                with open(self.path + '.new', 'w', encoding='utf-8') as f:
                    json.dump({'edges': self.edges, 'zones': self.zones}, f, separators=(',', ':'))
                os.replace(self.path + '.new', self.path)
            except OSError:                      # (somebody else has it open: it is known for now, and written with the next one)
                pass

    def of_nothing(self, at):
        """Somebody died there, and nobody hit them and they did not fall. How many have, there."""
        for z in self.zones:
            if math.dist(z[:2], at[:2]) < self.ZONE and abs(z[2] - at[2]) < 4.0:
                z[:] = [*(round((v * z[3] + a) / (z[3] + 1), 1) for v, a in zip(z, at)), z[3] + 1]
                break
        else:
            z = [*(round(float(v), 1) for v in at[:3]), 1]
            self.zones = [*self.zones, z][-self.KEPT:]
        self._keep()
        return z[3]

    def harmless(self, at, now):
        """You stand there. After a few seconds, alive: it was something else that killed them."""
        left = [z for z in self.zones if at is None or math.dist(z[:2], at[:2]) > 0.6 * self.ZONE or abs(z[2] - at[2]) > 3.0]
        if len(left) == len(self.zones):
            self.you = None
        elif self.you is None:
            self.you = now
        elif now - self.you > 3.0:
            self.zones, self.you = left, None
            self._keep()

    def see(self, i, now, at):
        """Somebody is there now."""
        last = self.seen.get(i)
        if last and now - last[0] < 0.1:
            return
        at = tuple(float(v) for v in at[:3])
        fresh = not last or now - last[0] > 1.0 or math.dist(last[1], at) > 45.0 * (now - last[0])       # (just come, or put somewhere else)
        if fresh or (at[2] - last[1][2]) / (now - last[0]) > self.AIR:
            self.foot[i] = at
        self.seen[i] = (now, at)

    def died(self, i):
        """Somebody is dead: the edge they went over, now known to all; None when it was no fall."""
        last, foot = self.seen.pop(i, None), self.foot.pop(i, None)
        if not last or not foot or foot[2] - last[1][2] < self.HEIGHT:
            return None
        edge = tuple(round(v, 1) for v in foot)
        if not any(math.dist(edge, p) < 1.5 for p in self.edges):
            self.edges = [*self.edges, edge][-self.KEPT:]
            self._keep()
        return edge

    def ahead(self, at, way):
        """Is there one that way? way: (x, y), one long."""
        for p in self.edges:
            dx, dy = p[0] - at[0], p[1] - at[1]
            if abs(p[2] - at[2]) < 3.0 and math.hypot(dx, dy) < self.WIDE and dx * way[0] + dy * way[1] > -0.5:
                return True
        for x, y, z, n in self.zones:
            dx, dy = x - at[0], y - at[1]
            if n >= self.SURE and abs(z - at[2]) < 4.0 and math.hypot(dx, dy) < self.ZONE + 2.0 and dx * way[0] + dy * way[1] > 0.0:
                return True                      # (out of it, and past it, one may go)
        return False

    def avoid(self, a, reach=80.0):
        """Those round a place, as the planner takes them."""
        return [(p[0], p[1], 2.0) for p in self.edges if math.dist(p[:2], a[:2]) < reach] \
            + [(x, y, 0.7 * self.ZONE) for x, y, _, _ in self.zones if self.ZONE < math.dist((x, y), a[:2]) < reach]      # (who is in one has to get out)
