# SPDX-License-Identifier: GPL-2.0-or-later
"""The bots' hand on the stick, in the game's own loop (hand.c, compiled below).

The brains say 10 to 45 times a second where a bot looks, and the lock-on (godaim.py) puts the view on its target at once: either is a jerk on the screen.
This is the last thing before the players update takes the actions, behind both, once per tick: the view goes to where it was told to on a damped spring
with a top speed, and the walk is written for the view as it is, so that it leads where it led. Nothing that sets a view gets past it.

  hand = Hand(game, target)       made by actions.Actions, whose chain ends in it. Until a bot's hand is taken its actions pass as they are
  hand.take(i)                    from now on, beginning with where its body really looks; a new body begins anew. False: it has no body
  hand.spring(i, spring, side)    (1/s stiffness, rad/s at most, rad/s2 to get going), as gaze.py has them; the sign of its strafe
  hand.view(i)                    where it looks now                                            hand.leave(i)   its actions pass as they are"""
import math
import struct
import time

import phantom

HANDS, FIRST, SIZE = 20, 0x40, 0x40                         # hand.c
LOOK = 0x150                                                # a body's real view, a vector (56578; read by brain.god_look_ok too)
JUMP, BACK, FAR, SOFT = 3.5, 0.7, 300.0, 0.25               # rad/s, rad, rad, a share: see struct page
CODE = bytes.fromhex(
    '448b074585c00f8404050000834704014c8d8600716c02488d4740488db740050000660fefff662e0f1f8400000000008b1085d20f84660400008b500483fa130f875a040000'
    '4883ec084869d2e0000000f30f1047184c01c2f30f104a080f2fc10f86f90300000f28d7f30f5cd00f2fca0f86e9030000f30f106a0cf30f10470c0f2fc50f86d60300000f28'
    'e7f30f5ce00f2fec0f86c6030000f30f107708b908000000660f1f44000066662e0f1f84000000000066662e0f1f8400000000000f2fc876100f28d0f30f58d0f30f5cca83e9'
    '0175ebb908000000660f1f4400000f2fe176100f28d0f30f58d0f30f58ca83e90175eb8b48083b480c0f84ff03000089480c488b48100f28d9c7403c000000004889482848c7'
    '4030000000000f28d1b908000000f30f5cd366662e0f1f84000000000066662e0f1f8400000000000f2fd076100f28d8f30f58d8f30f5cd383e90175ebb908000000660f1f44'
    '00000f2fe276100f28d8f30f58d8f30f58d383e90175ebf30f5ed6f30f114838f3440f104710410f2fd00f8702030000660fefdbf3410f5cd8f30f5fda0f2ed30f8aec020000'
    '0f85e6020000f30f10583cf3440f106028b908000000f3440f105830f30f5cd3f30f59571cf30f58d30f28d9f3410f5cdcf30f11503c660f1f4400000f2fd87613440f28c0f3'
    '440f58c0f3410f5cd883e90175e8b9080000000f1f000f2fe37613440f28c0f3440f58c0f3410f58d883e90175e8440f28caf3440f104018f3440f59ce450f28d0f3450f59d0'
    'f3450f58c0f3410f5cd9450f28cbf3440f5ccaf3410f59da410f28d1f3410f59d0f30f5cda410f28d3f30f59d30f2fd77211f30f1050200f2fda0f86700200000f28daf30f59'
    'def3440f10481c410f28d1f3410f58db410f2fd9771266450fefdbf3450f5cd9410f28d3f30f5fd3f30f115030f30f59d6b908000000f3410f58d40f1f400066662e0f1f8400'
    '000000000f2fd076100f28d8f30f58d8f30f5cd383e90175ebb908000000660f1f4400000f2fe276100f28d8f30f58d8f30f58d383e90175ebf30f10582cf3440f105834f30f'
    '115028f30f5cebf3450f59c3f3410f59eaf3410f5ce8450f28c3f3440f59c5440f2fc77214f3440f104020410f2fe80f8689010000410f28e8f30f59eef3410f58eb410f2fe9'
    '771366450fefc0f3450f5cc1450f28c8f3440f5fcdf3410f59f1f3440f114834b908000000f30f58f3f30f11702cf30f115208f30f10502cf30f11520cf30f5c482866662e0f'
    '1f84000000000066662e0f1f8400000000000f2fc876100f28d0f30f58d0f30f5cca83e90175ebb908000000660f1f4400000f2fe176100f28d0f30f58d0f30f58ca83e90175'
    'ebf30f105a24f30f595824660fefc0660fefd2f30f5ac1f20f110424660fefc0dd0424d9fbdd1c24f30f106a20f20f5a0424dd1c240f28e0f20f5a1424f30f59e50f28f2f30f'
    '59f3f30f59d5f30f59c3f30f5ce6f30f58d0f30f116220f30f595024f30f115224f30f1057140f2fca776b660fefc0f30f5cc2f30f5fc10f2ec17a5a75580f1f840000000000'
    '4883c0404839c6741b8b0885c974f18b500483fa130f86cffbffff4883c0404839c675e54883c408c30f1f8000000000660fefd2e911fdffff0f1f80000000004883c0404839'
    'c60f8583fbffffc36690836238feebaa662e0f1f840000000000440f28d7f3450f5cd0f3440f5fd5410f28eae964feffff660f1f840000000000440f28cff3440f5cca410f28'
    'd1f30f5fd30f28dae97afdffff0f1f8000000000f30f105838e914fcffff660f1f440000c3')


def cave(data, base, code, target):
    """Runs hands(data, base), then goes on to `target` as if nothing had been: every register that may carry an argument is kept."""
    q = lambda v: struct.pack('<Q', v)
    keep = b''.join(bytes([0x0F, 0x11, 0x44 | k << 3, 0x24, 0x10 * k]) for k in range(8))      # movups [rsp + 16 k], xmm k
    back = b''.join(bytes([0x0F, 0x10, 0x44 | k << 3, 0x24, 0x10 * k]) for k in range(8))
    return (bytes.fromhex('55' '4889e5' '5051525657' '4150415141524153' '4883e4f0' '4881ec80000000') + keep
            + b'\x48\xBF' + q(data) + b'\x48\xBE' + q(base) + b'\x48\xB8' + q(code) + b'\xFF\xD0'
            + back + bytes.fromhex('488d65b8' '415b415a41594158' '5f5e5a5958' '5d') + b'\x48\xB8' + q(target) + b'\xFF\xE0')


class Hand:
    def __init__(self, game, target):
        self.g, self.p, self.base = game, game.p, game.base
        self.data, code = self.p.alloc(0x1000), self.p.alloc(0x1000, code=True)
        if not self.data or not code:
            raise OSError('no memory in the game')
        self.cave, self.bodies, self.sent, self.ticks = code + 0x800, {}, {}, None
        self.p.write(self.data, struct.pack('<2I6f', 1, 0, 1 / 60, math.pi, JUMP, BACK, FAR, SOFT).ljust(FIRST + HANDS * SIZE, b'\0'))
        self.p.write(code, CODE)
        self.p.write(self.cave, cave(self.data, self.base, code, target))

    def _at(self, i):
        return self.data + FIRST + i * SIZE

    def take(self, i):
        """Is it its hand's? When its body is another than before, the view begins where that one looks."""
        import goto
        h = self.p.u(phantom.player0(self.g) + i * phantom.STRIDE + 0x644, 'I')
        if h in (0, 0xFFFFFFFF):
            return False
        if self.bodies.get(i) != h:
            try:
                x, y, z = struct.unpack('<3f', self.p.read(goto._object(self.p, self.base, h) + LOOK, 12))
            except OSError:                                      # (it has just died: its old body's handle is still there)
                return False
            if not all(math.isfinite(v) for v in (x, y, z)) or abs(x) + abs(y) < 1e-3:
                return False
            begin = self.p.u(self._at(i) + 8, 'I') + 1
            self.p.write(self._at(i) + 0x10, struct.pack('<2f', math.atan2(y, x), -math.atan2(z, math.hypot(x, y))))
            self.p.write(self._at(i), struct.pack('<3I', 0, i, begin))
            self.bodies[i] = h
            self.sent.pop(i, None)
        return True

    def spring(self, i, spring, side=1.0):
        want = struct.pack('<4f', *spring, side)
        if self.sent.get(i) != want:
            self.p.write(self._at(i) + 0x18, want)
            self.p.write(self._at(i), struct.pack('<I', 1))
            self.sent[i] = want

    def view(self, i):
        """Its view now; None before the first tick with it."""
        raw = self.p.read(self._at(i), 0x30)
        begin, begun = struct.unpack_from('<2I', raw, 8)
        return struct.unpack_from('<f', raw, 0x28)[0] if begin == begun and begin else None

    def leave(self, i):
        if self.bodies.pop(i, None) is not None:
            self.p.write(self._at(i), struct.pack('<I', 0))
            self.sent.pop(i, None)

    def tune(self, now=None):
        """The length of a tick, from how many there were (30 or 60 a second). Now and then."""
        now, n = time.time() if now is None else now, self.p.u(self.data + 4, 'I')
        if self.ticks and now - self.ticks[0] > 1.0:
            rate = ((n - self.ticks[1]) & 0xFFFFFFFF) / (now - self.ticks[0])
            if 20.0 < rate < 260.0:
                self.p.write(self.data + 8, struct.pack('<f', 1.0 / rate))
        if not self.ticks or now - self.ticks[0] > 1.0:
            self.ticks = (now, n)
