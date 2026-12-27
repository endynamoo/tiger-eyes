# SPDX-License-Identifier: GPL-2.0-or-later
"""Where you have walked. Whatever a map says of a doorway or a staircase, where somebody went is a way.

The brains ask it when the walking map has no way to a place, or only a long detour (brain.py GameNav.path). It is kept for each world, in
walked-<world>.json beside the maps: yours, never in the repository.

Reads and writes no game: it is told where you are."""
import json
import math
import os

APART = 0.8              # m between two points of a walk
TORN = 6.0               # m from one look to the next: no step but a respawn, or somebody carried
NEAR, FLOOR = 3.0, 1.6   # m beside a walk, and above or below it, from where it is joined
STEEP = 2.0              # m down at once on a walk: not taken the other way round
KEPT = 4000              # points in all; the oldest walks go first


class Footsteps:
    def __init__(self, path=None):
        self.path, self.walks, self.fresh, self.new = path, [], None, 0
        try:
            with open(path, encoding='utf-8') as f:
                self.walks = [[tuple(map(float, p)) for p in w] for w in json.load(f)['walks'] if len(w) > 1]
        except (OSError, TypeError, ValueError, KeyError):
            pass
        self.fresh = self.walks[-1] if self.walks else None      # (you may be where you were a moment ago)

    def add(self, at):
        """You are here now (None: nowhere)."""
        if at is None:
            self.fresh = None
            return
        at = tuple(round(float(v), 2) for v in at[:3])
        if self.fresh is None or math.dist(self.fresh[-1], at) > TORN:
            self.fresh = [at]
            self.walks.append(self.fresh)
        elif math.dist(self.fresh[-1], at) >= APART:
            self.fresh.append(at)
            self.new += 1
        while sum(map(len, self.walks)) > KEPT and len(self.walks) > 1:
            self.walks.pop(0)

    @staticmethod
    def _joins(walk, at):
        """The places of a walk one can step on to from there, the nearest of each time it came by."""
        out, best = [], None
        for k, p in enumerate(walk):
            d = math.dist(p[:2], at[:2])
            if d < NEAR and abs(p[2] - at[2]) < FLOOR:
                if best is None or d < best[0]:
                    best = (d, k)
            elif best:
                out.append(best[1])
                best = None
        return out + ([best[1]] if best else [])

    def way(self, a, b):
        """From a to b along the shortest stretch of a walk that comes by both: [(x, y, z)], or None."""
        found = None
        for walk in self.walks:
            ends = self._joins(walk, b)
            for i in self._joins(walk, a) if ends else ():
                for j in ends:
                    part = walk[i:j + 1] if i <= j else walk[j:i + 1][::-1]
                    if i > j and any(q[2] - p[2] > STEEP for p, q in zip(part, part[1:])):
                        continue
                    far = length(part)
                    if part and (found is None or far < found[0]):
                        found = (far, part)
        return [tuple(a[:3]), *found[1], tuple(b[:3])] if found else None

    def toward(self, a, b):
        """Along your steps to where you are now, when that is nearer to b, where you have not been."""
        last = self.fresh and self.fresh[-1]
        if not last or math.dist(last, b) > math.dist(a, b) - 5.0 or math.dist(last, a) < NEAR:
            return None
        return self.way(a, last)

    def beside(self, a, reach=15.0, most=4):
        """The nearest places of your walks on the same floor, some way apart from each other."""
        out = []
        for d, p in sorted((math.dist(p[:2], a[:2]), p) for w in self.walks for p in w if abs(p[2] - a[2]) < FLOOR and math.dist(p[:2], a[:2]) < reach):
            if all(math.dist(p, q) > NEAR for q in out):
                out.append(p)
                if len(out) == most:
                    break
        return out

    def save(self):
        if not self.path or not self.new:
            return
        self.new = 0
        with open(self.path + '.new', 'w', encoding='utf-8') as f:
            json.dump({'walks': [w for w in self.walks if len(w) > 1]}, f, separators=(',', ':'))
        os.replace(self.path + '.new', self.path)


def length(points):
    return sum(math.dist(p[:2], q[:2]) for p, q in zip(points, points[1:]))
