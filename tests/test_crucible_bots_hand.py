# SPDX-License-Identifier: GPL-2.0-or-later
"""The bots' hand in the game's loop (lab/crucible-bots/bodylab/hand.c, hand.py): its machine code runs here, in this process, on made-up actions. No game."""
import ctypes
import math
import mmap
import platform
import random
import struct
import sys
import types
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import gaze
    import goto
    import hand
    import phantom
finally:
    sys.path.remove(str(BODYLAB))

HERE = platform.machine().lower() in ('amd64', 'x86_64') and sys.platform in ('win32', 'linux')
TICK, ACTIONS, WALK = 1 / 60, 0x26C7100, (0.8, 0.3)


def page(n):
    """Memory that may be run."""
    if sys.platform == 'win32':
        k = ctypes.WinDLL('kernel32')
        k.VirtualAlloc.restype, k.VirtualAlloc.argtypes = ctypes.c_void_p, [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_uint32, ctypes.c_uint32]
        return k.VirtualAlloc(None, n, 0x3000, 0x40)
    libc = ctypes.CDLL(None, use_errno=True)
    libc.mmap.restype, libc.mmap.argtypes = ctypes.c_void_p, [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_long]
    return libc.mmap(None, n, 7, mmap.MAP_PRIVATE | mmap.MAP_ANONYMOUS, -1, 0)


class Process:
    """This process as if it were the game's: hand.Hand puts its code here, and tick() goes through its cave as the game's chain does."""

    def __init__(self):
        self.actions = page(0x2000)
        self.base = self.actions - ACTIONS                      # (so that the actions are where the code looks for them)
        self.looks, self.bodies = {}, {}
        self.after = page(0x1000)                               # what comes after the cave: says that it was reached, and with what
        self.write(self.after + 0x100, bytes(0x40))
        self.write(self.after, b'\x48\xB8' + struct.pack('<Q', self.after + 0x100) + bytes.fromhex('48890848895008488970104889781848ff4020' '0f114030' 'c3'))
        self.hand = hand.Hand(types.SimpleNamespace(p=self, base=self.base), self.after)
        if sys.platform == 'win32':
            keep = [bytes([0x0F, 0x11, 0x44 | (r & 7) << 3, 0x24]) if r < 8 else bytes([0x44, 0x0F, 0x11, 0x44 | (r & 7) << 3, 0x24]) for r in range(6, 13)]
            save = b''.join(k + bytes([0x10 * n]) for n, k in enumerate(keep))
            code = bytes.fromhex('5756' '4881ec88000000') + save + bytes.fromhex('48b9') + struct.pack('<Q', 0x1111) + bytes.fromhex('48ba') + struct.pack('<Q', 0x2222) \
                + bytes.fromhex('48be') + struct.pack('<Q', 0x3333) + bytes.fromhex('48bf') + struct.pack('<Q', 0x4444) + b'\x48\xB8' + struct.pack('<Q', self.hand.cave) + b'\xFF\xD0' \
                + save.replace(b'\x0F\x11', b'\x0F\x10') + bytes.fromhex('4881c488000000' '5e5f' 'c3')
        else:
            code = bytes.fromhex('4883ec08' '48b9') + struct.pack('<Q', 0x1111) + bytes.fromhex('48ba') + struct.pack('<Q', 0x2222) + bytes.fromhex('48be') + struct.pack('<Q', 0x3333) \
                + bytes.fromhex('48bf') + struct.pack('<Q', 0x4444) + b'\x48\xB8' + struct.pack('<Q', self.hand.cave) + b'\xFF\xD0' + bytes.fromhex('4883c408' 'c3')
        at = page(0x1000)
        self.write(at, code)
        self.tick = ctypes.CFUNCTYPE(None)(at)

    read = staticmethod(ctypes.string_at)

    def write(self, at, data):
        ctypes.memmove(at, bytes(data), len(data))

    def alloc(self, n, code=False):
        return page(n)

    def u(self, at, form):
        if at in self.bodies:
            return self.bodies[at]
        return struct.unpack('<' + form, self.read(at, struct.calcsize(form)))[0]

    def body(self, i, handle, yaw=0.0, pitch=0.0):
        """Player i has that body, and it looks there."""
        self.bodies[i * phantom.STRIDE + 0x644] = handle
        look = ctypes.create_string_buffer(struct.pack('<3f', math.cos(yaw) * math.cos(pitch), math.sin(yaw) * math.cos(pitch), -math.sin(pitch)))
        self.looks[handle] = look

    def order(self, i, yaw, pitch=0.0, walk=WALK, sprint=1):
        """What a step (and the lock-on after it) wrote; the action after a tick: (yaw, pitch, forward, aside, sprint)."""
        at = self.actions + i * 0xE0
        self.write(at + 8, struct.pack('<2f', yaw, pitch))
        self.write(at + 0x20, struct.pack('<2f', *walk))
        self.write(at + 0x38, struct.pack('<I', sprint))
        self.tick()
        return (*struct.unpack('<2f', self.read(at + 8, 8)), *struct.unpack('<2f', self.read(at + 0x20, 8)), self.u(at + 0x38, 'I'))


@unittest.skipUnless(HERE, 'the code is for x86-64 (Windows, Linux)')
class InTheLoop(unittest.TestCase):
    def setUp(self):
        self.p = Process()
        for what, name, value in ((phantom, 'player0', lambda game: 0), (goto, '_object', lambda p, base, h: ctypes.addressof(self.p.looks[h]) - hand.LOOK)):
            patched = mock.patch.object(what, name, value)
            patched.start()
            self.addCleanup(patched.stop)

    def taken(self, i=3, yaw=0.0, spring=gaze.Gaze.aiming(1.0), side=1.0, pitch=0.0):
        self.p.body(i, 0x1000 + i, yaw, pitch)
        self.assertTrue(self.p.hand.take(i))
        self.p.hand.spring(i, spring, side)

    def test_until_it_is_taken_everything_passes(self):
        self.assertEqual(self.p.order(3, 2.0, 0.5), tuple(struct.unpack('<4f', struct.pack('<4f', 2.0, 0.5, *WALK))) + (1,))
        self.taken()
        self.assertLess(self.p.order(3, 2.0)[0], 0.1)
        self.assertAlmostEqual(self.p.order(4, 2.0)[0], 2.0, places=6, msg='the others too')
        self.p.hand.leave(3)
        self.assertAlmostEqual(self.p.order(3, 2.0)[0], 2.0, places=6)

    def test_nothing_turns_faster_than_the_hand(self):
        """Orders as a lock-on gives them that changes its target all the time."""
        rng = random.Random(4)
        for skill in (0.0, 0.5, 1.0):
            spring = gaze.Gaze.aiming(skill)
            self.p = Process()
            self.taken(spring=spring)
            was, now, fastest = (0.0, 0.0), (0.0, 0.0), 0.0
            for n in range(1200):
                if n % 9 == 0:
                    now = rng.uniform(-math.pi, math.pi), rng.uniform(-1.2, 1.2)
                got = self.p.order(3, *now)[:2]
                fastest = max(fastest, abs(gaze.wrap(got[0] - was[0])) / TICK, abs(got[1] - was[1]) / TICK)
                was = got
            self.assertLessEqual(fastest, spring[1] * 1.001)
            self.assertGreater(fastest, 0.8 * spring[1], 'and it does turn')

    def test_a_turn_is_soft_and_gets_there(self):
        self.taken()
        views = [self.p.order(3, 2.8)[0] for _ in range(120)]
        speeds = [(b - a) / TICK for a, b in zip([0.0] + views, views)]
        self.assertLess(speeds[0], 1.0)
        self.assertLess(max(b - a for a, b in zip(speeds, speeds[1:])), 45.0 * TICK * 1.01)
        self.assertLess(max(views), 2.83, 'not past it')
        self.assertAlmostEqual(views[-1], 2.8, places=3)

    def test_what_moves_is_followed_without_lagging(self):
        self.taken()
        for speed in (0.3, 1.0, 2.0):
            view = [self.p.order(3, gaze.wrap(speed * n * TICK))[0] for n in range(240)]
            self.assertLess(abs(gaze.wrap(view[-1] - speed * 239 * TICK)), math.radians(0.6), speed)

    def test_the_walk_leads_where_it_led(self):
        for side in (1.0, -1.0):
            self.p = Process()
            self.taken(side=side)
            way = 2.5 + math.atan2(WALK[1] * side, WALK[0])
            for n in range(90):
                yaw, _, f, s, sprint = self.p.order(3, 2.5)
                self.assertAlmostEqual(gaze.wrap(yaw + math.atan2(s * side, f) - way), 0.0, places=4)
                self.assertAlmostEqual(math.hypot(f, s), math.hypot(*WALK), places=4)
                self.assertEqual(sprint, int(abs(gaze.wrap(2.5 - yaw)) <= hand.BACK), 'nobody sprints backwards')

    def test_round_the_back_it_takes_the_short_way(self):
        self.taken(yaw=3.0)
        views = [self.p.order(3, -3.0)[0] for _ in range(60)]
        self.assertGreater(min(abs(v) for v in views), 2.9)
        self.assertAlmostEqual(views[-1], -3.0, places=2)

    def test_a_new_body_begins_where_it_looks(self):
        self.taken(yaw=1.0)
        self.assertAlmostEqual(self.p.order(3, 1.0)[0], 1.0, places=4)
        self.p.body(3, 0x2000, yaw=-2.0, pitch=0.3)
        self.assertTrue(self.p.hand.take(3))
        self.p.hand.spring(3, gaze.Gaze.aiming(1.0))
        got = self.p.order(3, -2.0, 0.3)
        self.assertAlmostEqual(got[0], -2.0, places=4)
        self.assertAlmostEqual(got[1], 0.3, places=4)
        self.assertAlmostEqual(self.p.hand.view(3), -2.0, places=4)
        self.p.body(3, 0xFFFFFFFF)
        self.assertFalse(self.p.hand.take(3))
        self.p.body(3, 0x3000)
        with mock.patch.object(goto, '_object', side_effect=OSError('stale object handle')):
            self.assertFalse(self.p.hand.take(3), 'one that has just died ends nothing')

    def test_no_number_passes_and_does_no_harm(self):
        self.taken()
        for bad in (float('nan'), float('inf'), 1e9):
            self.p.order(3, bad)
        self.assertTrue(all(map(math.isfinite, self.p.order(3, 0.5)[:4])))
        self.assertAlmostEqual([self.p.order(3, 0.5) for _ in range(90)][-1][0], 0.5, places=3)

    def test_the_game_goes_on_with_what_it_had(self):
        self.taken()
        self.p.order(3, 2.0)
        self.assertEqual(struct.unpack('<5Q', self.p.read(self.p.after + 0x100, 40)), (0x1111, 0x2222, 0x3333, 0x4444, 1))

    def test_it_finds_out_how_long_a_tick_is(self):
        for rate in (30, 60):
            self.p = Process()
            self.p.hand.tune(10.0)
            for _ in range(2 * rate):
                self.p.tick()
            self.p.hand.tune(12.0)
            self.assertAlmostEqual(self.p.u(self.p.hand.data + 8, 'f'), 1 / rate, places=5)


if __name__ == '__main__':
    unittest.main()
