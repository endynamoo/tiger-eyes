# SPDX-License-Identifier: GPL-2.0-or-later
"""What you are to do next (lab/crucible-bots/bodylab/objective.py), read from made-up memory. Offline.

TheGamesOwn runs the functions of your own 56578 executable (D1_EBOOT; unicorn and capstone) on the same made-up memory: from the state the host sends to the two
lists and the words, and the module reads what they wrote. Every name, text and place here is invented."""
import importlib.util
import math
import os
import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
BODYLAB, TOOLS = ROOT / 'lab' / 'crucible-bots' / 'bodylab', ROOT / 'tools' / 'ps4_setup'
sys.path[:0] = [str(BODYLAB), str(TOOLS)]
try:
    import d1_squad_tracking
    import objective as ob
finally:
    sys.path.remove(str(BODYLAB))
    sys.path.remove(str(TOOLS))

BASE, PAGE = 0x400000, 0x1000
HUD, MARKERS, CONTENT, REGISTRY, HEAP = 0x10000000, 0x10010000, 0x10100000, 0x10200000, 0x10400000
BUNDLE, BANK, WORDS, BLOCK, NAVS = 0xB0B0B0B0, 0x80900001, 0x80900002, 0x47FA2002, 0x80900010        # (tags of packages there are, and one of the game's own)
NOWHERE = struct.pack('<IBBh', ob.NO_HASH, 0xFF, 0, -1)
GOTO, KILL = 5, 9                                            # two objectives' rows
SPOT = (141.5, -609.0, 4.25)


class Memory:
    """Pages that were written to can be read; anything else is an error, as in the game."""

    def __init__(self):
        self.pages, self.reads = {}, 0

    def write(self, at, data):
        for k in range(0, len(data), 1):
            self.pages.setdefault((at + k) // PAGE, bytearray(PAGE))[(at + k) % PAGE] = data[k]

    def read(self, at, n):
        self.reads += 1
        out = bytearray()
        while len(out) < n:
            page = self.pages.get((at + len(out)) // PAGE)
            if page is None:
                raise OSError(f'read {at:#x}')
            off = (at + len(out)) % PAGE
            out += page[off:off + n - len(out)]
        return bytes(out)

    def u(self, at, fmt):
        return struct.unpack('<' + fmt, self.read(at, struct.calcsize('<' + fmt)))[0]


class World:
    """An activity with two objectives and a nav point, laid out as 56578 has it."""

    def __init__(self, memory):
        self.m, self.heap, self.slots = memory, HEAP, {}
        m = memory
        for at, code in ob.CODE.items():
            m.write(BASE + at, code)
        self.put(BASE + ob.WHICH, 'i', 0)
        self.put(BASE + ob.LANGUAGE, 'i', 1)
        # loaded tags: [[registry]] + 0x40 a package: +0x10 its entries, +0x30 their size, +0x34 a mask; an entry's +8 says how far before it the data is
        self.put(BASE + d1_squad_tracking.REGISTRY, 'Q', REGISTRY)
        self.put(REGISTRY, 'Q', REGISTRY + 0x1000)
        # the activity: groups of rows by the bundle's hash, rows of 0x38 bytes, and the rows of each kind
        self.put(BASE + d1_squad_tracking.CURRENT_CONTENT, 'H', 2)
        self.put(BASE + d1_squad_tracking.LIFETIME_TABLE, 'QQQ', 0x100, 0, 0x40)
        self.put(BASE + d1_squad_tracking.LIFETIME_TABLE + 0x100 + 2 * 0x40 + 0x30, 'Q', CONTENT)
        m.write(CONTENT, bytes(0x2BE00))
        self.put(CONTENT + 8, 'i', 2)
        m.write(CONTENT + 0x10, struct.pack('<5I', 0, 0x01020304, 0, 0xFFFFFFFF, 3) + struct.pack('<5I', 3, BUNDLE, 0, BANK, 20))
        self.put(BASE + ob.HUD, 'Q', HUD)
        self.put(BASE + ob.MARKERS, 'Q', MARKERS)
        m.write(HUD, bytes(0x5838))
        m.write(HUD + ob.KEPT, b'\1')
        m.write(MARKERS, bytes(0x2850))
        self.words({0x111: 'Go to the Gate', 0x112: 'Your Ghost needs the old gate.', 0x221: 'Kill the Captain', 0x222: 'Make an end of it.', 0x223: 'Guards Killed'})
        self.block = self.room(0x4000)
        self.tag(BLOCK, self.block)                          # both components lie in it, as in a live 56578 session
        self.component = {GOTO: self.objective(GOTO, 0x40, [(0x112, 0x111, 0)]), KILL: self.objective(KILL, 0x1040, [(0x112, 0x111, 0), (0x222, 0x221, 0x223)])}
        navs = self.room(0x200)
        m.write(navs + 0x40, struct.pack('<4I4f4f', 0x777, 12, 0, 0, 0, 0, 0, 1, *SPOT, 1))
        self.tag(NAVS, navs)
        self.row(12, 1, NAVS, 0x40)
        self.row(13, 1, 0xFFFFFFFF, 0)                       # (one whose area is not loaded)
        kinds = [(0x20, [3 + GOTO, 3 + KILL])]
        for kind, rows in kinds:
            self.put(CONTENT + 0x2BD1C + 4 * kind, 'hh', 0, len(rows))
            m.write(CONTENT + 0x2A51C, struct.pack(f'<{len(rows)}H', *rows))

    def put(self, at, fmt, *values):
        self.m.write(at, struct.pack('<' + fmt, *values))

    def room(self, n):
        at, self.heap = self.heap, self.heap + (n + 0xFFF & ~0xFFF)
        self.m.write(at, bytes(n))
        return at

    def tag(self, tag, data):
        signed = struct.unpack('<i', struct.pack('<I', tag))[0] >> 13
        slot = (((signed & 0xFFFFFFFF) >> 18) | 0x3FF) & signed & 0xFFFFFFFF
        entries = self.slots.get(slot)
        if entries is None:
            entries = self.slots[slot] = self.room(0x20000)
            self.put(REGISTRY + 0x1000 + 0x40 * slot + 0x10, 'Q', entries)
            self.put(REGISTRY + 0x1000 + 0x40 * slot + 0x30, 'ii', 0x10, -1)
        entry = entries + 0x10 * (tag & 0x1FFF)
        self.put(entry, 'Qq', 0, entry - data)

    def row(self, index, which, tag, offset):
        self.put(CONTENT + 0x510 + 0x38 * (3 + index) + 0x10 + 0x18 * which, 'I4xQI', tag, offset, 0)
        self.put(CONTENT + 0x510 + 0x38 * (3 + index) + 0x10 + 0x18 * (1 - which), 'I', 0xFFFFFFFF)

    def words(self, texts, bank=BANK, words=WORDS, language=1):
        """A bank of texts (its hashes in order) and the one language that is loaded; each letter is moved by a number of the piece's own."""
        order = sorted(texts)
        at, data = self.room(0x100 + 4 * len(texts)), self.room(0x1000)
        self.m.write(at + 0x18, struct.pack('<12I', *[words if k == language else words + 1 + k for k in range(12)]))
        self.put(at + 8, 'qq', len(order), 0x40)             # (from +0x10: a head of 0x10 bytes at +0x50, then the hashes)
        self.m.write(at + 0x60, struct.pack(f'<{len(order)}I', *order))
        self.put(data + 0x48, 'qq', len(order), 0x10)
        first, part, chars = data + 0x70, data + 0x200, data + 0x800
        for i, h in enumerate(order):
            pieces = [texts[h][:4], texts[h][4:]]
            self.put(first + 0x10 * i, 'qq', part - (first + 0x10 * i), len(pieces))
            for k, piece in enumerate(pieces):
                raw = ''.join(chr(ord(c) - k) for c in piece).encode()
                self.m.write(part, struct.pack('<QqIHHHxB4x', 0, chars - (part + 8), ob.NO_HASH, len(raw), 0, k, 4))
                self.m.write(chars, raw)
                part, chars = part + 0x20, chars + len(raw)
        self.tag(bank, at)
        self.tag(words, data)

    def objective(self, index, inside, texts, kind=0):
        """Its definition and its component; the component's address."""
        definition, tag = self.room(0x800), 0x80900100 + index
        self.tag(tag, definition)
        d = definition + 0x538
        self.put(d + 0x40, 'IBxhI', BUNDLE, 0x20, index, 0xFFFFFFFF)
        self.put(d + 0x68, 'qq', len(texts), 0x48)
        self.m.write(d + 0x78, bytes([kind]))
        self.put(d + 0x90, 'IIII', 0xFFFFFFFF, 0, ob.NO_HASH, 0)
        for k, (more, title, count) in enumerate(texts):
            self.put(d + 0x70 + 0x48 + 0x10 + 20 * k, 'IIIIBBBB', more, count or ob.NO_HASH, title, ob.NO_HASH, 0, 0, 2 if count else 0, 0)
        c = self.block + inside
        self.put(c, 'I4xQI', tag, 0x538, ob.DEFINITION)
        self.m.write(c + 0x1B0, self.state(0))
        self.row(index, 0, BLOCK, inside)
        return c

    @staticmethod
    def state(mode, nav=None, place=(0.0, 0.0, 0.0), step=0, counter=(0, 0), marker=1, second=None):
        """The 0x2F0 bytes the host sends of an objective."""
        s = bytearray(0x2F0)
        struct.pack_into('<B3x', s, 0, mode)
        s[4:12] = NOWHERE
        struct.pack_into('<i', s, 0xC, step)
        struct.pack_into('<2i', s, 0x30, *counter)
        s[0x38:0x40] = NOWHERE
        for k in range(ob.TEN):
            w = 0x40 + 0x40 * k
            struct.pack_into('<I', s, w + 0xC, 0xFFFFFFFF)
            struct.pack_into('<4f', s, w + 0x10, *(place if k == 0 else (0, 0, 0)), 1.0)
            ref = {0: nav, 1: second}.get(k)
            s[w + 4:w + 12] = NOWHERE
            s[w + 0x20:w + 0x28] = struct.pack('<IBxh', BUNDLE, *ref) if ref else NOWHERE
            s[w] = marker if ref else 0
        struct.pack_into('<i', s, 0x2C0, -1)
        struct.pack_into('<4I', s, 0x2CC, 0, 0, ob.NO_HASH, ob.NO_HASH)
        s[0x2D4:0x2DC] = NOWHERE
        struct.pack_into('<I', s, 0x2E0, ob.NO_HASH)
        return bytes(s)

    # -- the two lists, written by hand ----------------------------------------------------------------------------------------------------
    def text(self, slot, index, more, title, mode=3, kind=0, count=None, left=-1):
        t = bytearray(ob.TEXT)
        struct.pack_into('<7I', t, 0, (BUNDLE + index) & 0xFFFFFFFF, BANK, more, 0xFFFFFFFF, ob.NO_HASH, BANK, title)
        t[0x24], t[0x25], t[0x27] = bool(count), mode, kind
        struct.pack_into('<2f', t, 0x28, *(count or (0, 0)))
        struct.pack_into('<i', t, 0x110, left)
        self.m.write(HUD + ob.TEXT * slot, bytes(t))

    def marker(self, n, serial, index, places, waypoint=0, leads=False, turn=None, kind=1, far=None):
        r = MARKERS + ob.FIRST + ob.ENTRY * n
        self.put(MARKERS, 'i', n + 1)
        tag, offset = BLOCK, self.component[index] + ob.WAYPOINTS + ob.WAYPOINT * waypoint - self.block
        self.m.write(r, bytes(ob.ENTRY))
        self.put(r, 'i4xI4xQ8xi', serial, tag, offset, len(places))
        for k, at in enumerate(places):
            t = r + ob.PLACES + ob.PLACE * k
            self.put(t, 'Bxxxiii', 1, serial << 8 | k + 1, kind, 0)
            self.put(t + 0x20, '5f', *at, *([1.0] if len(at) == 3 else []), far[k] if far else 0.0)
        self.m.write(r + 0x4B4, bytes([far is not None]))
        if leads:
            self.put(MARKERS + ob.ROUTE, 'I4xQ', tag, offset)
            self.put(MARKERS + ob.SHOWN, 'Bxxxii', 1, 0, ob.TURN if turn else kind)
            self.put(MARKERS + ob.SHOWN + 0x20, '4f', *(turn or places[0]), 1.0)


def game_of(memory):
    return SimpleNamespace(p=memory, base=BASE, tracker=d1_squad_tracking.SquadReader(memory, BASE))


class Clock:
    def __init__(self):
        self.t = 1000.0

    def __call__(self):
        return self.t


class Objective(unittest.TestCase):
    def setUp(self):
        self.m = Memory()
        self.w = World(self.m)
        self.game, self.clock = game_of(self.m), Clock()
        self.own = ob.Objectives(self.game)

    def now(self, later=1.0):
        self.clock.t += later
        return self.own.now(self.clock)

    def going(self):
        self.w.text(0, GOTO, 0x112, 0x111)
        self.w.marker(0, 7, GOTO, [SPOT], leads=True)

    def test_text_and_place_belong_together(self):
        self.going()
        got, = self.now()
        self.assertEqual((got['text'], got['hash'], got['more']), ('Go to the Gate', 0x111, 'Your Ghost needs the old gate.'))
        self.assertEqual((got['kind'], got['place'], got['next'], got['marker'], got['mode']), ('mission', SPOT, None, 1, 3))
        self.assertEqual((got['id'], got['since'], got['leads']), (BUNDLE + GOTO, self.clock.t, True))
        self.assertEqual((got['done'], got['of'], got['left']), (None, None, None))
        self.assertIsNone(self.own.why)

    def test_nothing_to_do(self):
        self.assertEqual(self.now(), [])
        for at in (ob.HUD, ob.MARKERS):                      # (in orbit, and while a world loads)
            self.w.put(BASE + at, 'Q', 0)
        self.assertEqual(self.now(), [])
        self.assertIsNone(self.own.why)

    def test_another_program_is_left_alone(self):
        self.going()
        self.m.write(BASE + 0x3D7631, b'\x90')
        self.assertEqual(self.now(), [])
        self.assertIn('56578', self.own.why)

    def test_a_screen_that_is_not_kept_has_no_text(self):
        self.going()
        self.m.write(HUD + ob.KEPT, b'\0')
        got, = self.now()
        self.assertEqual((got['text'], got['place']), ('Go to the Gate', SPOT), 'but the marker knows whose it is')

    def test_a_marker_the_screen_has_no_text_for(self):
        self.w.put(self.w.component[KILL] + 0x1BC, 'i', 1)
        self.m.write(self.w.component[KILL] + 0x1B0, b'\3')
        self.w.marker(0, 7, KILL, [SPOT], waypoint=1)        # (its second waypoint)
        got, = self.now()
        self.assertEqual((got['text'], got['more'], got['id'], got['mode']), ('Kill the Captain', 'Make an end of it.', BUNDLE + KILL, 3))
        self.m.write(self.w.component[KILL] + 0x1B0, bytes([ob.DONE]))
        self.assertEqual(self.now(), [], 'its state is read each time')

    def test_an_objective_without_a_marker(self):
        self.w.text(0, KILL, 0x222, 0x221, count=(2, 5), left=93)
        got, = self.now()
        self.assertEqual((got['text'], got['place'], got['places'], got['leads']), ('Kill the Captain', None, [], False))
        self.assertEqual((got['done'], got['of'], got['left']), (2, 5, 93))

    def test_first_what_the_ghost_leads_to(self):
        self.w.text(0, GOTO, 0x112, 0x111)
        self.w.text(1, KILL, 0x222, 0x221)
        self.w.marker(0, 7, GOTO, [(1, 2, 3)])
        self.w.marker(1, 8, KILL, [(90, 0, 0), (10, 0, 0)], leads=True, turn=(5, 5, 1), far=[8100.0, 100.0])
        first, then = self.now()
        self.assertEqual((first['text'], first['place'], first['next']), ('Kill the Captain', (10, 0, 0), (5, 5, 1)))
        self.assertEqual(first['places'], [(10, 0, 0), (90, 0, 0)], 'the nearest first')
        self.assertEqual((then['text'], then['place'], then['next']), ('Go to the Gate', (1, 2, 3), None))

    def test_what_is_done_is_not_asked(self):
        for mode in (ob.DONE, ob.HIDDEN):
            self.going()
            self.w.text(0, GOTO, 0x112, 0x111, mode=mode)
            self.assertEqual(self.now(), [], mode)

    def test_kinds(self):
        for kind, word in {**ob.KINDS, 4: 4}.items():
            self.w.text(2, KILL, 0x222, 0x221, kind=kind)
            self.assertEqual([o['kind'] for o in self.now()], [word])

    def test_a_place_that_is_none(self):
        self.w.text(0, GOTO, 0x112, 0x111)
        for at in ((0, 0, 0), (math.nan, 1, 2), (math.inf, 1, 2), (1, 2, 3, 0.0)):
            self.w.marker(0, 7, GOTO, [at])
            got, = self.now()
            self.assertEqual((got['text'], got['place'], got['marker']), ('Go to the Gate', None, 1), at)

    def test_words_that_are_not_loaded(self):
        self.going()
        self.w.words({0x111: 'x'}, bank=BANK, words=WORDS, language=3)          # the language of the game is not there
        self.w.tag(BANK, HEAP + 0x10000000)
        got, = self.now()
        self.assertEqual((got['text'], got['hash'], got['place']), (None, 0x111, SPOT))
        self.w.words({0x111: 'There it is', 0x112: 'Now'})
        self.assertEqual(self.now()[0]['text'], 'There it is', 'asked again until it is there')

    def test_since(self):
        self.going()
        start = self.now()[0]['since']
        self.w.marker(0, 7, GOTO, [(3, 3, 3)], leads=True)
        self.assertEqual(self.now(30.0)[0]['since'], start, 'the same one, whose marker moved')
        self.w.text(1, KILL, 0x222, 0x221)
        self.assertEqual({o['text']: o['since'] for o in self.now(10.0)}, {'Go to the Gate': start, 'Kill the Captain': start + 40.0})

    def test_it_costs_little(self):
        self.going()
        self.now()
        self.m.reads = 0
        for _ in range(100):
            self.now(0.01)
        self.assertLessEqual(self.m.reads, 2 * 5, 'one second, asked a hundred times')
        self.assertGreater(self.m.reads, 0)

    def test_a_list_that_is_just_being_filled(self):
        """The game empties both lists and fills them again, and we do not wait for each other."""
        self.going()
        start = self.now()[0]['since']
        for at, n in ((HUD, 0x900), (MARKERS, 4)):
            real, left = self.m.read, [1]

            def read(a, k):
                if a == at and left[0]:
                    left[0] -= 1
                    return bytes(n) + real(a, k)[n:]
                return real(a, k)
            self.m.read = read
            got, = self.now()
            self.assertEqual(left, [0])
            self.assertEqual((got['text'], got['place'], got['since']), ('Go to the Gate', SPOT, start))
            self.m.read = real

    def test_any_pointer_may_be_missing(self):
        """Every page away, one after the other; and every eight bytes of what is read, a number that leads nowhere."""
        self.going()
        self.w.text(1, KILL, 0x222, 0x221)
        for page in list(self.m.pages):
            kept = self.m.pages.pop(page)
            self.assertIsInstance(ob.Objectives(self.game).now(self.clock), list)
            self.m.pages[page] = kept
        starts = [BASE + ob.HUD, BASE + ob.MARKERS, BASE + d1_squad_tracking.REGISTRY, BASE + d1_squad_tracking.LIFETIME_TABLE, HUD, MARKERS, CONTENT, REGISTRY,
                  REGISTRY + 0x1000, self.w.component[GOTO], *self.w.slots.values()]
        for bad in (0xFFFFFFFFFFFFFFFF, 0x7FFFFFFFFFFFFFFF, 0x8000000000000000, 0x20202020, 1):
            for at in (s + k for s in starts for k in range(0, 0x60, 8)):
                if at // PAGE not in self.m.pages:
                    continue
                was = self.m.read(at, 8)
                self.w.put(at, 'Q', bad)
                self.assertIsInstance(ob.Objectives(self.game).now(self.clock), list)
                self.m.write(at, was)
        self.assertEqual(len(ob.Objectives(self.game).now(self.clock)), 2)

    def test_now_keeps_what_it_knows_of_a_game(self):
        self.going()
        a, b = ob.now(self.game), ob.now(self.game)
        self.assertEqual(a, b)
        a[0]['text'] = 'mine'
        self.assertEqual(ob.now(self.game), b, 'and nobody can change it')

    def test_what_is_said(self):
        self.going()
        self.w.text(1, KILL, 0x222, 0x221, count=(2, 5), left=93)
        both = self.now()
        said = [ob.line(o, (141.5, -600.0, 4.25)) for o in both]
        self.assertIn("-> 'Go to the Gate' (0x00000111) mission; at 141.5 -609.0 4.2 (9 m from you)", said[0])
        self.assertIn('2 of 5; 93 s left; no place', said[1])
        later = [{**o, 'left': 80, 'since': 0} for o in both]
        self.assertFalse(ob._changed(both, later), 'a clock that runs is no news')
        self.assertTrue(ob._changed(both, [later[0], {**later[1], 'done': 3}]))
        self.assertFalse(ob._changed(both, [{**both[0], 'place': (143.0, -609.0, 4.25)}, both[1]]))
        self.assertTrue(ob._changed(both, [{**both[0], 'place': (150.0, -609.0, 4.25)}, both[1]]))
        self.assertTrue(ob._changed(both, both[:1]))


class Machine:
    """Your own executable's functions, one call at a time, on the world above."""
    STACK, STOP, GUARD = 0x20000000, 0x30000000, 0x30001000

    def __init__(self, program):
        import unicorn
        from unicorn import x86_const as x
        self.x, self.uc = x, unicorn.Uc(unicorn.UC_ARCH_X86, unicorn.UC_MODE_64)
        self.error, self.instead = unicorn.UcError, {}
        self.uc.mem_map(BASE, 0x2C00000)
        for start, size in ((HUD, 0x1000000), (self.STACK, 0x100000), (self.STOP, 0x2000)):
            self.uc.mem_map(start, size)
        for at, _, size, _ in program.segments:
            self.uc.mem_write(BASE + at, bytes(program.read(at, size)))
        self.write(BASE + 0x1A1F100, struct.pack('<Q', self.GUARD))             # (the stack guard, which the loader would put there)
        self.uc.hook_add(unicorn.UC_HOOK_CODE, self._stub)
        # what the loader would link: memset, memcpy, memmove
        self.instead.update({0x12AA980: lambda to, value, n: self.write(to, bytes([value & 0xFF]) * n) or to,
                             0x12AA7C0: lambda to, of, n: self.write(to, self.read(of, n)) or to, 0x12AAAB0: lambda to, of, n: self.write(to, self.read(of, n)) or to})

    def write(self, at, data):
        self.uc.mem_write(at, bytes(data))

    def read(self, at, n):
        try:
            return bytes(self.uc.mem_read(at, n))
        except (self.error, OverflowError) as why:
            raise OSError(f'read {at:#x}: {why}') from None

    def u(self, at, fmt):
        return struct.unpack('<' + fmt, self.read(at, struct.calcsize('<' + fmt)))[0]

    def _stub(self, uc, at, size, _):
        do = self.instead.get(at - BASE)
        if do:
            x, sp = self.x, uc.reg_read(self.x.UC_X86_REG_RSP)
            answer = do(*(uc.reg_read(r) for r in (x.UC_X86_REG_RDI, x.UC_X86_REG_RSI, x.UC_X86_REG_RDX)[:do.__code__.co_argcount]))
            uc.reg_write(x.UC_X86_REG_RAX, answer or 0)
            uc.reg_write(x.UC_X86_REG_RSP, sp + 8)
            uc.reg_write(x.UC_X86_REG_RIP, self.u(sp, 'Q'))

    def call(self, at, *args):
        x, sp = self.x, self.STACK + 0xF0000 - 8
        self.write(sp, struct.pack('<Q', self.STOP))
        self.uc.reg_write(x.UC_X86_REG_RSP, sp)
        for reg, value in zip((x.UC_X86_REG_RDI, x.UC_X86_REG_RSI, x.UC_X86_REG_RDX, x.UC_X86_REG_RCX), args):
            self.uc.reg_write(reg, value)
        try:
            self.uc.emu_start(BASE + at, self.STOP, count=2_000_000)
        except self.error as why:
            raise AssertionError(f'{at:#x} stopped at {self.uc.reg_read(x.UC_X86_REG_RIP) - BASE:#x}: {why}') from None
        if self.uc.reg_read(x.UC_X86_REG_RIP) != self.STOP:
            raise AssertionError(f'{at:#x} did not come back')
        return self.uc.reg_read(x.UC_X86_REG_RAX)


def program():
    """Your own executable, or why there is none."""
    eboot = os.environ.get('D1_EBOOT')
    if not eboot:
        return None, 'D1_EBOOT (the owned 56578 executable) is not set'
    spec = importlib.util.spec_from_file_location('d1_eboot_ps4', ROOT / 'scripts' / 'd1_eboot_ps4.py')
    reader = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(reader)
    try:
        return reader.Eboot(eboot), None
    except ImportError as why:
        return None, f'the reader of the executable needs {why.name}'


class TheGamesOwn(unittest.TestCase):
    APPLY, STATE, TICK, NEAREST, FILL, LOOK_UP, PUT_TOGETHER = 0x40A8D0, 0x78970, 0x3D7A80, 0x3D7C50, 0x3DA420, 0x8D5220, 0x8D5370
    ENTITY, PLAYERS, SETTINGS, COMPONENTS, IMAGE, NAME = (HEAP + 0x800000 + 0x10000 * k for k in range(6))

    @classmethod
    def setUpClass(cls):
        cls.program, why = program()
        if why:
            raise unittest.SkipTest(why)
        try:
            import unicorn  # noqa: F401
        except ImportError:
            raise unittest.SkipTest('unicorn is not installed') from None

    def setUp(self):
        self.g = Machine(self.program)
        self.w = World(self.g)
        self.game, self.clock = game_of(self.g), Clock()
        g, w = self.g, self.w
        w.put(BASE + 0x19B2AF0, 'Q', self.NAME)              # (the name of the state's kind, which only the function we answer for asks for)
        w.put(BASE + 0x26ADA48, 'Q', self.SETTINGS)          # what each kind of marker is like: ten bytes a kind, the first: the Ghost leads there
        g.write(self.SETTINGS + 0x29 + 10 * 1, b'\1')
        w.put(BASE + 0x273EA80, 'Q', self.PLAYERS)           # you, for how far it is; no object of yours is known: the entity's own place is taken
        w.put(self.PLAYERS + 8, 'Q', self.PLAYERS + 0x100)
        w.put(self.PLAYERS + 0x100 + 0x3C, 'II', 0xFFFFFFFF, 0xFFFFFFFF)
        w.put(BASE + 0x25D9B50 + 0x88, 'QI', self.COMPONENTS, 0x40)            # a component's handle -> the tag its block has (0x108CB0)
        for index, c in w.component.items():
            w.put(c + 0x20, 'I', index)
            w.put(self.COMPONENTS + 0x40 * index + 0x20, 'I', BLOCK)
        g.instead.update({self.STATE: lambda a: self.IMAGE,                    # the state, as it was unpacked from what the host sent
                          0x3430B0: lambda: 0, 0x345620: lambda: 0,             # the area you are in
                          0x10A010: lambda a: 0,                                # no object goes by that name
                          0x346D20: lambda: 0, 0x349C10: lambda a: 2,           # that tag is loaded
                          0x3D8F20: lambda a: 0})                               # whether you see the place from where you stand

    def apply(self, index, *state, **more):
        self.g.write(self.IMAGE, self.w.state(*state, **more))
        self.w.put(self.IMAGE + 0x1000, 'IIQ', 0, 0, 0)
        self.g.call(self.APPLY, self.w.component[index], self.IMAGE + 0x1000)

    def tick(self):
        for k in range(self.g.u(MARKERS, 'i')):
            self.g.call(self.TICK, MARKERS + ob.FIRST + ob.ENTRY * k, self.ENTITY)
        self.g.write(HUD, bytes(0x900))
        self.g.call(self.FILL, 0, HUD)

    def now(self):
        self.clock.t += 1.0
        own = ob.Objectives(self.game)
        got = own.now(self.clock)
        self.assertIsNone(own.why)
        return got

    def test_the_code_we_look_for(self):
        for at, code in ob.CODE.items():
            self.assertEqual(bytes(self.program.read(at, len(code))), code)

    def test_from_the_hosts_state_to_the_answer(self):
        self.apply(GOTO, 3, (0x2C, 12))
        self.tick()
        got, = self.now()
        self.assertEqual((got['text'], got['more'], got['kind'], got['mode']), ('Go to the Gate', 'Your Ghost needs the old gate.', 'mission', 3))
        self.assertEqual((got['place'], got['marker'], got['id']), (SPOT, 1, BUNDLE + GOTO), "the nav point's own place")

    def test_a_nav_point_that_is_not_loaded_stands_where_the_host_says(self):
        self.apply(GOTO, 3, (0x2C, 13), (7.0, 8.0, 9.0))
        self.tick()
        self.assertEqual(self.now()[0]['place'], (7.0, 8.0, 9.0))
        self.apply(GOTO, 3, (0x2C, 13))
        self.g.write(MARKERS + ob.FIRST + 0x4B0, bytes(4))
        self.tick()
        self.assertEqual((self.now()[0]['text'], self.now()[0]['place']), ('Go to the Gate', None), 'nowhere, and not the origin')

    def test_step_and_counter(self):
        self.apply(KILL, 3, step=1, counter=(2, 5))
        self.tick()
        got, = self.now()
        self.assertEqual((got['text'], got['done'], got['of'], got['counts'], got['place']), ('Kill the Captain', 2, 5, 'Guards Killed', None))

    def test_the_definition_says_what_the_screen_says(self):
        """The text of a marker the screen has none for (_component), against the one the game itself chose for the screen."""
        for index, step in ((GOTO, 0), (KILL, 0), (KILL, 1)):
            self.setUp()
            self.apply(index, 3, (0x2C, 12), step=step)
            self.tick()
            alike = 'text', 'hash', 'more', 'counts', 'id', 'kind', 'mode', 'place'
            seen, = self.now()
            self.g.write(HUD + ob.KEPT, b'\0')
            read, = self.now()
            self.assertEqual([read[k] for k in alike], [seen[k] for k in alike])
            self.assertTrue(seen['text'])

    def test_what_the_game_hides(self):
        """+0x4A6 of the component: over for you, though the host still has it on (0x40BCDD): the screen's state is 6 then."""
        self.apply(GOTO, 3, (0x2C, 12))
        self.w.put(self.w.component[GOTO] + 0x4A6, 'B', 1)
        self.tick()
        self.assertEqual(self.g.read(HUD + 0x25, 1), bytes([ob.HIDDEN]))
        self.assertEqual(self.now(), [])

    def test_done_and_gone(self):
        self.apply(GOTO, 3, (0x2C, 12))
        self.apply(KILL, 3, (0x2C, 12), step=1)
        self.tick()
        self.assertEqual({o['text'] for o in self.now()}, {'Go to the Gate', 'Kill the Captain'})
        self.apply(GOTO, 4, (0x2C, 12))
        self.tick()
        self.assertEqual([o['text'] for o in self.now()], ['Kill the Captain'], 'complete: the notice is still on the screen')
        self.apply(GOTO, 0)
        self.tick()
        self.assertEqual(self.g.u(MARKERS, 'i'), 1)
        self.assertEqual([(o['text'], o['place']) for o in self.now()], [('Kill the Captain', SPOT)])

    def test_two_waypoints_of_one_objective(self):
        self.apply(GOTO, 3, (0x2C, 13), (1.0, 2.0, 3.0), second=(0x2C, 12))
        self.tick()
        got, = self.now()
        self.assertEqual(sorted(got['places']), [(1.0, 2.0, 3.0), SPOT])

    def test_the_way_there(self):
        """The nearest is chosen by the game (0x3D7C50); where its way leads first is ours here."""
        self.apply(GOTO, 3, (0x2C, 12))
        self.tick()
        for turns, shown in ((True, (20.0, 30.0, 5.0)), (False, None)):
            self.w.put(MARKERS + 0x26B4, 'I', 0)
            self.g.instead.update({0x3DE6A0: lambda a: 0, 0x3DE570: lambda a, me, to: self.w.put(to, '4f', 20.0, 30.0, 5.0, 1.0) or 1,
                                   0x3DE650: (lambda: 0) if turns else (lambda: 1)})
            self.g.call(self.NEAREST, MARKERS, self.ENTITY)
            got, = self.now()
            self.assertEqual((got['leads'], got['place'], got['next']), (True, SPOT, shown))

    def test_words(self):
        """The game's own look-up and spelling, against ours."""
        reader, own = self.game.tracker, ob.Objectives(self.game)
        self.w.words({5: 'plain', 6: 'Gjallarhorn \u00fcber alles', 7: 'x'}, bank=0x80900020, words=0x80900021)
        out = HEAP + 0x900000
        for number, there in ((5, True), (6, True), (7, True), (8, False)):
            self.w.put(out, 'I', number)
            entry = self.g.call(self.LOOK_UP, reader.resolve(0x80900020), out, 1)
            self.assertEqual(bool(entry), there, number)
            text = None
            if entry:
                self.g.call(self.PUT_TOGETHER, entry, out + 0x100, 0x100)
                text = self.g.read(out + 0x100, 0x200).decode('utf-16-le').split('\0')[0]
            self.assertEqual(own.word((0x80900020, number)), text)


if __name__ == '__main__':
    unittest.main()
