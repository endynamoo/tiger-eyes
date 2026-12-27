# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: build 56578. Every address and layout here was read in the executable itself (scripts/d1_eboot_ps4.py);
# tests/test_crucible_bots_objective.py runs the game's own functions on made-up memory and compares. Not seen in a running game yet.
"""What you are to do next, and where, as your own screen has it: the objective's text and the marker the Ghost shows. Only reads.

    now(game)                          what is asked of you at the moment, first what the Ghost leads to; [] when there is nothing, or nothing to read
    python objective.py now            the same, in words
    python objective.py watch [SECS]   a line whenever it changes (60 s)

One entry of now():
    text, hash     the title ("Fight through the Fallen", in the game's language) and its number (the same in all), None and 0 without one
    more           the sentence below it
    kind           'mission' (a strike's too), 'public event', 'patrol', 'event', 'court', or the game's number for it
    place          (x, y, z) where the marker stands, or None: there is none, or its place is not known
    places         all of them, when an objective has several markers
    next           (x, y, z) where the way there goes first, when it leads through another area: what the Ghost shows then in place of the goal. Or None
    since          time.time() when this module first saw it (it may have been there before that)
    done, of       the counter ("2 of 5"), or None, None     counts     its word ("Enemies Killed"; a public event has its short name there), or None
    left           seconds on its clock, or None
    leads          this is the one the Ghost leads to
    id             the game's own number: the bundle's hash + the row's index, as in the activity host's D1_AH_STATUS_FILE (row 0xHASH/0x20/INDEX)
    marker, mode   the marker's kind (1 a mission's, 4 a public event's) and the objective's state (1 announced, 3 on), for whoever looks for a fault

How the game has it (56578). Every objective of an activity is a component; when its state comes from the host (0x40A8D0), each of its up to ten waypoints is put into a
list, "activity_hud" (0x3D77A0; [0x26ADA50]): how many, and from +0x10 on 0x4C0 bytes for each of the 8 at most:
    +0 a number of its own, +8 and +0x10 where its waypoint is (a tag, and how far in), +0x20 how many places, +0x4B4 it is one of those the Ghost leads to,
    and from +0x30 on 0x90 bytes a place: +0 it counts, +8 the marker's kind, +0x20 x y z w, +0x30 how far from you, squared.
Every 30 ticks a place is looked up again (0x3D87B0): a nav point's own (0x109880), or where the object is that the marker hangs on, and that is followed. Of those
the Ghost leads to, the nearest is taken to +0x2610 (0x3D7C50), with the next turn of the way there in place of the goal when that lies in another area.
The texts are in "activity_interface_state" (0x3DA420; [0x26ADB30]): three objectives of 0x300 bytes, two of your own and one for events (filled in 0x40AE20):
    +0 the id, +4 the sentence, +0xC the counter's word, +0x14 the title (each the tag of its texts and its hash), +0x24 it has a counter, +0x25 state, +0x27 kind,
    +0x28 and +0x2C the counter, +0x110 seconds left or -1. +0x5830 of the whole: it is kept up to date.
Both lists are filled whether the Ghost is out or not. The words are looked up as the game does it (0x8D5220, 0x8D5370)."""
import math
import os
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
EVERY = 0.5                                                  # s: asked more often, the last answer is given again
MARKERS, HUD = 0x26ADA50, 0x26ADB30                          # 56578: the pointers to the two lists
CODE = {0x3D7630: bytes.fromhex('488d0519642d02488b00c3'),   # 56578: the two functions that give them out, or this is not the program that was read
        0x3DB3E0: bytes.fromhex('488d0549272d02488b00c3')}
MOST, FIRST, ENTRY, PLACES, PLACE = 8, 0x10, 0x4C0, 0x30, 0x90
ROUTE, SHOWN, MARKERS_SIZE = 0x2610, 0x2620, 0x26B8          # whose way it is, and where the Ghost's marker stands
TURN = 3                                                     # its kind while that is a turn of the way and not the goal
TEXTS, TEXT, KEPT = 3, 0x300, 0x5830
DONE, HIDDEN = 4, 6                                          # states in which nothing is asked of you any more
KINDS = {0: 'mission', 1: 'public event', 2: 'patrol', 3: 'event', 5: 'court'}      # (by the names of all 1581 objectives in the content; 4 is not in it)
WAYPOINTS, WAYPOINT, TEN = 0x1F0, 0x40, 10                   # in an objective's component
DEFINITION, OBJECTIVE = 0x80802993, 0x20                     # what a component says its definition is; a row's kind
NO_HASH, NONE = 0x811C9DC5, 0xFFFFFFFF
LANGUAGE, PLAYERS_LANGUAGE, WHICH, LANGUAGES = 0x18DC828, 0x25D9DD0 + 0x310, 0x26CF430, 12        # 56578: 0x752A40


def _reader(game):
    """The project's reader of loaded tags and of the activity's rows (tools/ps4_setup/d1_squad_tracking.py)."""
    if getattr(game, 'tracker', None) is not None:
        return game.tracker
    if HERE not in sys.path:
        sys.path.insert(0, HERE)
    import session
    tools = os.path.join(session.app_dir(), 'tools', 'ps4_setup')
    if tools not in sys.path:
        sys.path.insert(0, tools)
    import d1_squad_tracking
    return d1_squad_tracking.SquadReader(game.p, game.base)


def _spot(raw, at):
    """(x, y, z), or None. The game shows only finite ones whose fourth number is 1 (0x3D8360); at the world's origin stands what the host sent without a place."""
    v = struct.unpack_from('<4f', raw, at)
    return tuple(round(c, 2) for c in v[:3]) if all(map(math.isfinite, v)) and v[3] == 1.0 and any(v[:3]) else None


class Objectives:
    def __init__(self, game):
        self.p, self.base = game.p, game.base
        self.tags = _reader(game)
        self.right = None                                    # is it the program that was read?
        self.last, self.asked, self.shape = [], None, None
        self.first = {}                                      # key -> when it was first seen
        self.words, self.owners = {}, {}                     # (tag, hash) -> text; a marker -> its objective
        self.why = None                                      # what went wrong last, for whoever asks

    # -- the two lists ---------------------------------------------------------------------------------------------------------------------
    def _markers(self):
        """([markers], where the Ghost's marker stands, or None)"""
        at = self.p.u(self.base + MARKERS, 'Q')
        if not at:
            return [], None
        raw, out = self.p.read(at, MARKERS_SIZE), []
        n = struct.unpack_from('<i', raw)[0]
        leads = struct.unpack_from('<I4xQ', raw, ROUTE) if raw[SHOWN] else None
        for r in range(FIRST, FIRST + (n if 0 < n <= MOST else 0) * ENTRY, ENTRY):
            serial, tag, offset, count = struct.unpack_from('<i4xI4xQ8xi', raw, r)
            spots, kind = [], None
            for t in range(r + PLACES, r + PLACES + (count if 0 < count <= MOST else 0) * PLACE, PLACE):
                if not raw[t]:                               # (its object is gone)
                    continue
                kind = struct.unpack_from('<i', raw, t + 8)[0]
                spot, far = _spot(raw, t + 0x20), struct.unpack_from('<f', raw, t + 0x30)[0]
                if spot:
                    spots.append((far if raw[r + 0x4B4] and math.isfinite(far) else 0.0, spot))
            spots.sort(key=lambda s: s[0])                   # (the nearest first, where the game keeps how far they are)
            out.append({'serial': serial, 'tag': tag, 'offset': offset, 'marker': kind, 'places': [s for _, s in spots], 'leads': leads == (tag, offset)})
        turn = leads and struct.unpack_from('<i', raw, SHOWN + 8)[0] == TURN
        return out, _spot(raw, SHOWN + 0x20) if turn else None

    def _texts(self):
        at = self.p.u(self.base + HUD, 'Q')
        if not at or not self.p.read(at + KEPT, 1)[0]:
            return []
        raw, out = self.p.read(at, TEXTS * TEXT), []
        for r in range(0, len(raw), TEXT):
            number, *refs = struct.unpack_from('<7I', raw, r)
            mode, _, kind = struct.unpack_from('<3b', raw, r + 0x25)
            if number:
                done, of = struct.unpack_from('<2f', raw, r + 0x28)
                left = struct.unpack_from('<i', raw, r + 0x110)[0]
                counts = raw[r + 0x24] and math.isfinite(done) and math.isfinite(of) and of > 0
                out.append({'id': number, 'mode': mode, 'kind': kind, 'more': tuple(refs[0:2]), 'counts': tuple(refs[2:4]), 'title': tuple(refs[4:6]),
                            'done': int(done) if counts else None, 'of': int(of) if counts else None, 'left': left if left >= 0 else None})
        return out

    def _both(self):
        """Both lists. The game empties and refills them; one that was read in between looks changed, so whatever changed is read again."""
        shape = lambda got: ([(m['serial'], len(m['places'])) for m in got[0][0]], [(t['id'], t['mode'], t['title']) for t in got[1]])
        got = self._markers(), self._texts()
        for _ in range(3):
            if shape(got) == self.shape:
                break
            again = self._markers(), self._texts()
            same, got = shape(again) == shape(got), again
            if same:
                break
        self.shape = shape(got)
        return got

    # -- what belongs together -------------------------------------------------------------------------------------------------------------
    def _owner(self, m):
        """The objective a marker belongs to, from its definition: the waypoint lies in its component."""
        key = m['serial'], m['tag'], m['offset']
        if key not in self.owners:
            self.owners = {k: v for k, v in self.owners.items() if k[0] > m['serial'] - 64}
            self.owners[key] = self._quiet(self._component, m['tag'], m['offset'])
        return self.owners[key]

    def _component(self, tag, offset):
        at = self.tags.resolve(tag) + offset - WAYPOINTS
        for c in range(at, at - TEN * WAYPOINT, -WAYPOINT):
            definition, inside, what = struct.unpack('<I4xQI', self.p.read(c, 0x14))
            if what != DEFINITION:
                continue
            d = self.tags.resolve(definition) + inside
            bundle, row, index = struct.unpack('<IBxh', self.p.read(d + 0x40, 8))
            if row != OBJECTIVE:
                continue
            step = self.p.u(c + 0x1BC, 'i')                  # which of its texts (0x40AE6D): 20 bytes each, the sentence first, the title at +8
            t = d + 0x70 + self.p.u(d + 0x70, 'q') + 0x10 + 20 * step
            texts = struct.unpack('<3I', self.p.read(t, 12)) if 0 <= step < 256 else (NO_HASH,) * 3
            bank = self._quiet(self._bank, bundle) or NONE
            return {'id': (bundle + index) & 0xFFFFFFFF, 'mode': self.p.u(c + 0x1B0, 'b'), 'kind': self.p.u(d + 0x78, 'b'),
                    'more': (bank, texts[0]), 'counts': (bank, texts[1]), 'title': (bank, texts[2]), 'done': None, 'of': None, 'left': None}
        return None

    def _bank(self, bundle):
        """The tag with a bundle's texts (0x1074F0)."""
        _, content = self.tags.content()
        n = self.p.u(content + 8, 'i')
        rows = struct.unpack(f'<{5 * n}I', self.p.read(content + 0x10, 20 * n)) if 0 < n <= 4096 else ()
        return next((rows[i + 3] for i in range(0, len(rows), 5) if rows[i + 1] == bundle), None)

    def _quiet(self, what, *args):
        try:
            return what(*args)
        except Exception as why:  # noqa: BLE001 (a tag that is not loaded, a pointer that went stale while we read: any number may come out as an address)
            self.why = f'{what.__name__}: {type(why).__name__}: {why}'
            return None

    # -- words -----------------------------------------------------------------------------------------------------------------------------
    def word(self, ref):
        """The text a {tag, hash} stands for, or None."""
        if ref[0] in (0, NONE) or ref[1] in (0, NO_HASH):
            return None
        if ref not in self.words:
            text = self._quiet(self._look_up, *ref)
            if text is None:
                return None                                  # (perhaps not loaded yet: asked again)
            self.words[ref] = text
        return self.words[ref] or None

    def _list(self, at):
        """(how many, where the first is) of a list in a tag: its size, and how far off it lies from there."""
        n, off = struct.unpack('<2q', self.p.read(at, 16))
        return (n, at + 8 + off + 0x10) if 0 < n <= 100_000 else (0, 0)

    def _look_up(self, tag, number):
        texts = self.tags.resolve(tag)
        n, at = self._list(texts + 8)
        hashes = struct.unpack(f'<{n}I', self.p.read(at, 4 * n)) if n else ()
        if number not in hashes:
            return ''
        own = self.p.u(self.base + (PLAYERS_LANGUAGE if self.p.u(self.base + WHICH, 'i') == 3 else LANGUAGE), 'i')
        in_each = struct.unpack(f'<{LANGUAGES}I', self.p.read(texts + 0x18, 4 * LANGUAGES))
        for language in sorted(range(LANGUAGES), key=lambda k: k != own):
            text = self._quiet(self._put_together, in_each[language], n, hashes.index(number)) if in_each[language] != NONE else None
            if text is not None:
                return text
        return None

    def _put_together(self, tag, n, i):
        many, at = self._list(self.tags.resolve(tag) + 0x48)
        if many != n:
            return None                                      # (that language is not loaded)
        at += 0x10 * i
        off, parts = struct.unpack('<qI', self.p.read(at, 12))
        out = ''
        for part in range(at + off, at + off + 0x20 * min(parts, 32), 0x20):
            raw = self.p.read(part, 0x20)
            size, shift = struct.unpack_from('<HxxH', raw, 0x14)
            chars = part + 8 + struct.unpack_from('<q', raw, 8)[0]
            narrow = raw[0x1B] & 4
            text = self.p.read(chars, size if narrow else 2 * size).decode('utf-8' if narrow else 'utf-16-le', 'replace')
            out += ''.join(chr((ord(c) + shift) & 0xFFFF) for c in text)
        return out.strip()

    # -- the answer ------------------------------------------------------------------------------------------------------------------------
    def now(self, clock=time.time):
        t = clock()
        if self.asked is None or not 0 <= t - self.asked < EVERY:
            self.asked, self.why = t, None
            self.last = self._quiet(self._now, t) or []
        return [dict(o) for o in self.last]

    def _now(self, t):
        if self.right is None:
            self.right = all(self.p.read(self.base + at, len(code)) == code for at, code in CODE.items())
        if not self.right:
            self.why = 'not the program that was read (56578)'
            return []
        (markers, turn), texts = self._both()
        known, out = {o['id']: {**o, 'markers': []} for o in texts}, []
        for m in markers:
            o = self._owner(m)
            if o and o['id'] not in known:                   # (the screen has no text for it: its state and its text are read here)
                o = self._quiet(self._component, m['tag'], m['offset'])
            key = o['id'] if o else ('marker', m['serial'])
            nobody = {'id': None, 'mode': None, 'kind': None, 'more': (0, 0), 'counts': (0, 0), 'title': (0, 0), 'done': None, 'of': None, 'left': None}
            known.setdefault(key, {**(o or nobody), 'markers': []})['markers'].append(m)
        known = {k: o for k, o in known.items() if o['mode'] not in (DONE, HIDDEN)}
        self.first = {k: self.first.get(k, t) for k in known}
        for key, o in known.items():
            ours = sorted(o['markers'], key=lambda m: not m['leads'])
            places, leads = [s for m in ours for s in m['places']], any(m['leads'] for m in ours)
            out.append({'text': self.word(o['title']), 'hash': 0 if o['title'][1] == NO_HASH else o['title'][1], 'more': self.word(o['more']),
                        'kind': KINDS.get(o['kind'], o['kind']), 'place': places[0] if places else None, 'places': places, 'next': turn if leads else None,
                        'since': self.first[key], 'done': o['done'], 'of': o['of'], 'counts': self.word(o['counts']), 'left': o['left'], 'leads': leads, 'id': o['id'],
                        'marker': ours[0]['marker'] if ours else None, 'mode': o['mode']})
        return sorted(out, key=lambda o: (not o['leads'], o['place'] is None))


def now(game):
    """What is asked of you at the moment. Cheap: five reads of the game's memory, at most twice a second."""
    own = getattr(game, '_objectives', None)
    if own is None or own.p is not game.p:
        own = game._objectives = Objectives(game)
    return own.now()


# -- by hand -------------------------------------------------------------------------------------------------------------------------------------
def line(o, me=None):
    at = lambda p: '%.1f %.1f %.1f' % p + (' (%.0f m from you)' % math.dist(p, me) if me else '')
    count = ' '.join(filter(None, [str(o['done']), 'of', str(o['of']), o['counts']])) + ';' if o['of'] else f"({o['counts']})" if o['counts'] else ''
    return ' '.join(filter(None, [
        '->' if o['leads'] else '  ', repr(o['text']) if o['text'] else 'no title', f"({o['hash']:#010x})", f"{o['kind']}{'' if o['mode'] == 3 else ', state %s' % o['mode']};",
        count, f"{o['left']} s left;" if o['left'] is not None else '',
        f"at {at(o['place'])}" if o['place'] else 'no place', f"and {len(o['places']) - 1} more" if len(o['places']) > 1 else '',
        f"first by {at(o['next'])}" if o['next'] else '', f"[marker {o['marker']}, id {o['id'] or 0:#010x}, since {time.strftime('%H:%M:%S', time.localtime(o['since']))}]"]))


def _changed(a, b):
    """Is there something new to say? What moves (a marker on an object) only counts from 5 m on, and a clock that runs does not."""
    if len(a) != len(b):
        return True
    for x, y in zip(a, b):
        if any(x[k] != y[k] for k in ('hash', 'text', 'id', 'kind', 'mode', 'done', 'of', 'leads', 'marker')) or len(x['places']) != len(y['places']):
            return True
        if any((x[k] is None) != (y[k] is None) or x[k] and math.dist(x[k], y[k]) > 5.0 for k in ('place', 'next')):
            return True
    return False


def main(argv):
    from types import SimpleNamespace
    sys.path.insert(0, HERE)
    import goto
    import guest
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(errors='replace')             # (the game's texts are in its language, a Windows console in another)
    try:
        p, base = guest.attach()
    except guest.GuestError as why:
        sys.exit(str(why))
    game = SimpleNamespace(p=p, base=base)
    end, said = time.time() + (float(argv[1]) if len(argv) > 1 else 60.0 if argv[:1] == ['watch'] else 0.0), None
    while True:
        got = now(game)
        if said is None or _changed(said, got):
            try:
                me = goto.player_body(game)[2]
            except OSError:
                me = None
            why = game._objectives.why
            print(time.strftime('%H:%M:%S'), '' if got else 'nothing is asked of you' + (f' (last not read: {why})' if why else ''), flush=True)
            for o in got:
                print('  ', line(o, me), *(['\n        ' + o['more']] if o['more'] else []), flush=True)
            said = got
        if time.time() >= end or not p.alive():
            return
        time.sleep(EVERY)


if __name__ == '__main__':
    if sys.argv[1:2] not in (['now'], ['watch']):
        sys.exit(__doc__.split('\n\n')[1])
    main(sys.argv[1:])
