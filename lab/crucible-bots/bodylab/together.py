# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: build 56578 (the 01.33 eboot), read from the client's own code. The session's part is run against that code
# on made-up sessions (tests/test_crucible_bots_together.py); all of it was used in a running game by one person, without a second one.
"""Bots every player sees: they join the fireteam's session as players of the console that holds it.

  python together.py 3      three bots play along with the fireteam (in an activity, on the PC of whoever holds the session)
  python together.py 0      they leave
  python together.py look   who is on the session's list
  python together.py people how many people are in the session, and whether it is held here (matchbots.py asks)
  python together.py join   on a friend's PC, once in each start of the game: it lets the bots in
  python together.py orbit NAME=NUMBER ...   in orbit: these bots are in your fireteam's own session, by name; nobody: out of it

phantom.add_bot makes a player inside one game, whom no other game knows. Here two things happen instead:

1. The activity host lists the bots as members of the activity (`fireteam-bots N` in its control file). No game makes a
   player of somebody it does not list.
2. The console that holds the session puts them on the session's player list (together.c). The game sends the list to the
   others by itself, and every game makes the players; the responder tells them what the bots wear. Every game needs let_in for that.

The brains (brainsrun.py) drive them like the others: they are players of this game too, and their bodies move here.

`orbit` is for the roster (matchbots.py, mod.json "friends_in_orbit"): in orbit there is no world and nobody has a body, only the list of the fireteam's
session, which the game's own roster shows as your fireteam. NOT TRIED IN A RUNNING GAME: the list and what the roster reads of it were run
offline (the test below), and what a launch does with a second player of this console is not known. So whoever puts them in takes them out before one."""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import phantom  # noqa: E402

MAKE = 0xB82FB0                                              # (the list, the list + 8, what the other has, the message)
SITES = (0xB71E29, 0xB71E6A)                                 # the two calls of it (0xB71C70 sends the message)
PUT = 0x90EE70                                               # puts a player into this game's world: (index, record, update)
PUT_SITES = (0xBA9E8F, 0x9067BD)                             # the calls of it: for a player on the list; and again from the game's own copy
# A game takes one player of a console and no more: "player control collision" if the machine and the seat, or the controller,
# are somebody's already (0xBA973A), and the watcher waits with one whose controller another of his console has (0xBA6EFB).
ONE_EACH = (0xBA96F1, '0f85de040000', 'e9df04000090'), (0xBA6EFB, '7414', '9090')
GUARDS = 'guard7d', 'guard829', 'guardbe10', 'guard65b', 'guard5f5', 'guard65c', 'guard7de', 'guard82b', 'guard2fa', 'guard13d', 'guardcac', 'yourprompts'
TRAMP = 0x18D4740                                            # code padding behind the guards' (guardcac.py has 0x18D4700)
ADD, OUT, LOOK, MOST = 1, 2, 3, 20
MANY = 11                                                    # bots of one console (together.c: BOTS)
WHY = {0: 'done', 1: 'there is no session: load into an activity first', 2: 'another console holds the session: run this on the PC of whoever does',
       3: 'you are not in the activity yet', 4: 'the activity is full'}
# together.c, compiled as it says; tell at 0, enter at ENTER, together at ENTRY.
CODE = bytes.fromhex(
    '41544989f94989f24989d3554989cc538bbf0c5d000083ff13775d4863c7498db1541c0000498d91641c00004869c068010000498d9c018c01000031c08b2b908b0e0fa3c173'
    '098b0a39f9750389039083c0014881c2e800000083f81475e14c89e14c89da4c89d64c89cf41ffd0892b5b5d415cc30f1f005b4c89cf5d415c41ffe066662e0f1f8400000000'
    '000f1f004c8b56284189f94989c8664183fa01740f4489cf41ffe0660f1f840000000000498d820000f9f4483dffff130077e24881ecf80000004989e3488dbc24e80000004c'
    '89d80f1f40000fb60e4883c0014883c6018848ff4839f875ed49c1ea1031c00fb77c24124c89de4488d0b44031c766897c24124489cf41ffd04881c4f8000000c366662e0f1f'
    '84000000000066904157415641554154554889f5534881ec28010000488b06448b86540200004889442410488b801815800248c7842490000000000000004585c00f85780200'
    '004885c0743748639080b1050083faff742b4869d258820100488d8410882a0100488b38488b442410480530f17500ffd04989c64885c00f856c0200004531f6c7451cffffff'
    'ff660f76c0488d5d70488d453048c74514ffffffff0f1145200f11004883c0200f1140f04839d875f04d85f60f843d020000418bbe0c5d0000498d86541c000048890424897d'
    '18418b86541c0000894514498d86641c0000418b8e541c000048894424484889c231c0eb149083c0014881c2e800000083f8140f841a0200000fa3c173e88b3239f775e2488b'
    '72f86683fe010f84e801000089451cc7451000000000418b962886000083fa057f1fba02000000b8020000008955104881c4280100005b5d415c415d415e415fc3418b962886'
    '000083fa097fd583ff1377d083f8ff0f84e60400004c63e0498d865c1c00004c8dbd580200004531ed4d69e4e80000004889442408488d4424604889442428c7442438000000'
    '004d01f44c89e74c29e048f7df488944243048897c24400f1f440000488b0424488b3b31f68b10488b4424080f1f8400000000000fa3f2730c488b084839cf0f844f01000083'
    'c6014805e800000083fe1475e1837d0801beffffffff0f8472010000428974ad204983c5014883c3184983c7364983fd1475a348634518488b4c24484889c64869c068010000'
    '498dbc068c010000488b04248b1031c0eb19660f1f44000083c0014881c1e800000083f8140f84cf0300000fa3c273e8448b014439c675e04c8b41f8664183f8010f849a0300'
    '008b5424388907498d86245d00004981c62462000085d2741f660f1f840000000000c700ffffffff4883e880c740c0ffffffff4c39f075ea488b04248b008945148b4510e988'
    'feffff488b44241031ff488db42490000000480550277700ffd084c00f84a5fdffff4c8bb424900000004d85f60f8494fdffff4981c620060000e98bfdffffc7451001000000'
    'b801000000e93bfeffff4881ee0000070b4881feffff13000f8704feffffe9d3fdffffb8ffffffffe9f5fdffff660f1f8400000000008b450883f801743883f8030f84bdfeff'
    'ff4885ff0f84b4feffff488b4424104c89f74805402ab800ffd0c744243801000000e99cfeffff660f1f8400000000008b85500200004589eb85c00f84de010000440fa3e80f'
    '83bd0100004885ff0f846afeffff83feff0f8561feffff488b04248b003dffff0f000f8497020000488b742430498d8424a01c0000498d8c24d01c00000f1f440000488b1048'
    '89940660e3ffff4883c0084839c175ec488b7c24404c8d942490000000498d8424781c0000498db424081d0000498d0c3a0f1f000fb61088940188e3ffff4883c0014839c675'
    'ed41803f000f8572010000488b43084c895424204889d944895c241c48898424f8000000488b43104889842400010000498b8424301d00004889442450498b8424381d000045'
    '0fb78c24d01c00004889442458486345184869c068010000498d84068c0100008b38c700ffffffff410fb69424701c0000488b442410897c243c8b75184c89f7524489ca4805'
    '7026b80066c1ea0383e201524489ca66c1ea0283e201524489ca4183e10166c1ea0483e2015231d24c8b442448ffd0448b5c243c4c8b54244089c64883c42085c00f88470100'
    '004489d8bfabaaaaaa4883ec084489d9480fafc7488d7c24584d89d1418b9424581c000041b8ff01000048c1e8218d044029c1488b44241857bfffffffff5783c1014c89f76a'
    '004805602bb8008974243cffd04883c4208b74241ce9bafcffff0f1f40004885ff0f84adfcffff83feff0f85f0fdffffe99ffcffff443b6d0c73e34983fd0a77dd4885ff7409'
    '83feff0f8424feffff428974ad204883c3184983c5014983c736e929fcffff488b4424104c895424204c89fe44895c241c488b7c2428480580852b00ffd0488b442428448b5c'
    '241c488d9424b80000004c8b5424200f1f00488b084883c0084883c20848894af84c39d075ec498d57144c89d0488db424b20000000f1f4400000fb70a4883c0024883c20266'
    '8948fe4839f075ece914feffff4981e80000070b4981f8ffff13000f8752fcffffe91efcffffb8ffffffffe943fcffff486345188b5c243c4869c068010000498d84068c0100'
    '008918c7451004000000e9c4fbffffba03000000b803000000e9dcfaffff')
ENTER, ENTRY = 0x90, 0x120


def bot_ids(n):
    """(player, account, character) of bot n, as the servers have them (d1_mp::identity::bot_ids)."""
    return tuple(first + (n << 16) for first in (0x0B070001, 0xD1B0700000001001, 0xD1B0700000001501))


def order(base, what, count, who=None):
    """The page together.c works on: what to do, room for its answer, and the bots' ids. who: {number: name} of those who are to be in the fireteam's own
    session, instead of `count` in the activity's."""
    names = [(who or {}).get(n, '') for n in range(MOST)]
    return struct.pack('<QII', base, what, count) + struct.pack('<4i', 0, 0, -1, -1) + struct.pack(f'<{MOST}i', *[-1] * MOST) \
        + b''.join(struct.pack('<3Q', *bot_ids(n)) for n in range(MOST)) + struct.pack('<II', sum(1 << n for n in who or ()), who is not None) \
        + b''.join(struct.pack('<20s34s', n.encode('ascii')[:16], n.encode('utf-16-le')[:32]) for n in names)


def answer(page):
    """{why, players (a bit each), console, me, bots: [player index]} out of the page."""
    why, there, console, me = struct.unpack_from('<iIii', page, 16)
    return {'why': why, 'players': there, 'console': console, 'me': me, 'bots': [i for i in struct.unpack_from(f'<{MOST}i', page, 32) if i >= 0]}


def call_to(site, target):
    return b'\xe8' + struct.pack('<i', target - (site + 5))


def way(ours, theirs, fifth):
    """What the patched calls reach: on to our function, with the game's own as its argument behind the others (r8, or rcx: the fourth)."""
    return (b'\x49\xb8' if fifth else b'\x48\xb9') + struct.pack('<Q', theirs) + b'\x48\xb8' + struct.pack('<Q', ours) + b'\xff\xe0'


def let_in(game):
    """This game takes several players of one console. Every game of the fireteam needs it, the friends' as well."""
    p, base = game.p, game.base
    for at, was, new in ONE_EACH:
        now = p.read(base + at, len(was) // 2).hex()
        if now == was:
            game.g['patch_code'](p, base + at, bytes.fromhex(new))
        elif now != new:
            raise OSError(f'the game\'s code at {at:#x} is not as expected ({now})')


def guards(game, say):
    """The crash guards that everything with a bot's body in it needs (brain.py puts in the same)."""
    import importlib
    for name in GUARDS:
        importlib.import_module(name).install(game, say)


class Together:
    def __init__(self, game, say=print):
        self.game, self.say, self.p, self.base = game, say, game.p, game.base
        self.code = self._installed() or self._install()

    def _installed(self):
        """Our code from an earlier call in this game: the two calls go to the padding, and that names it."""
        if any(self.p.read(self.base + s, 5) != call_to(s, TRAMP) for s in SITES) or \
                any(self.p.read(self.base + s, 5) != call_to(s, TRAMP + 0x20) for s in PUT_SITES):
            return 0
        code = struct.unpack('<Q', self.p.read(self.base + TRAMP, 22)[12:20])[0]
        return code if self.p.read(code, len(CODE)) == CODE else 0

    def _install(self):
        p, base = self.p, self.base
        theirs = {**dict.fromkeys(SITES, MAKE), **dict.fromkeys(PUT_SITES, PUT)}
        if any(p.read(base + s, 5) != call_to(s, f) for s, f in theirs.items()) or any(p.read(base + TRAMP, 0x40)):
            raise OSError('the game\'s code is not as expected (another version of this tool ran in this game?); nothing changed')
        code = p.alloc(0x1000, code=True)
        if not code:
            raise OSError('no memory in the game')
        p.write(code, CODE)
        patch = self.game.g['patch_code']
        patch(p, base + TRAMP, way(code, base + MAKE, True))
        patch(p, base + TRAMP + 0x20, way(code + ENTER, base + PUT, False))
        for s in theirs:
            patch(p, base + s, call_to(s, TRAMP + 0x20 * (s in PUT_SITES)))
        return code

    def ask(self, what, count=0, who=None):
        """Have the game do it, once, on the thread that owns the session."""
        page = self.p.alloc(0x1000)
        if not page:
            raise OSError('no memory in the game')
        blank = order(self.base, what, count, who)
        self.p.write(page, blank)
        phantom.call_live(self.game, self.code + ENTRY, 0, self.say, rsi=page, absolute=True)
        return answer(self.p.read(page, len(blank)))


def tell_host(control, seats, wait=60.0):
    """Has the server list them: `seats` in the fireteam in all, people and bots (0: no bots), so that a player who joins
    takes a bot's place. It takes the file when it gets to it (that can be many seconds), and a game puts nobody in its
    world whom the server does not list."""
    if control is None:  # the server already assigned these seats through the session status
        return
    import session
    session.order(control, f'fireteam-bots {seats}\n')
    end = time.time() + wait
    while os.path.exists(control):
        if time.time() > end:
            raise OSError('the server did not take the order')
        time.sleep(0.2)
    time.sleep(3)                                        # and the games are told by it


def bodies(game, indices):
    """{player index: has a body} of those players."""
    there = {r['i']: r for r in phantom.players(game)['players']}
    return {i: i in there and there[i]['active'] and there[i]['unit_644'] not in (0, 0xFFFFFFFF) for i in indices}


def people(game, say=print):
    """(how many people the session has, does this console hold it)."""
    got = Together(game, say).ask(LOOK)
    if got['why'] not in (0, 2):
        raise OSError(WHY.get(got['why'], got['why']))
    return bin(got['players'] & 0xFFFFF).count('1') - len(got['bots']), got['why'] == 0


def play_along(game, control, count, say=print, wait=6.0, at=None):
    """`count` bots in the fireteam. Returns their player indices. The game makes them players of the world by itself, and here
    they get their bodies, like phantom's bots (at: {player index: a spot on the floor}); the others are sent them."""
    count = min(count, MANY)
    if not count:
        tell_host(control, 0)
    t = Together(game, say)
    now = t.ask(LOOK)
    if now['why']:
        raise OSError(WHY.get(now['why'], now['why']))
    if count:
        let_in(game)
        guards(game, say)
        tell_host(control, bin(now['players'] & 0xFFFFF).count('1') - len(now['bots']) + count)
    got = t.ask(ADD if count else OUT, count)
    say(f"{len(got['bots'])} bots on the session's list (players {got['players']:#b}, you are {got['me']}): {WHY.get(got['why'], got['why'])}")
    end = time.time() + wait
    while time.time() < end:
        there = {r['i'] for r in phantom.players(game)['players'] if r['active']}
        if there.issuperset(got['bots']):
            break
        time.sleep(0.5)
    has = bodies(game, got['bots'])
    for i in got['bots']:
        if has[i]:
            continue
        if i not in there:
            say(f'  player {i} did not come into the world')
            continue
        phantom.dress(game, i, say)
        phantom.spawn_body(game, i, say, at=(at or {}).get(i), offset=(2.0 + i % 3, (i - 3) * 1.2))
    return got['bots']


def in_orbit(game, who, say=print):
    """who: {number: name}, the bots who are in the fireteam's session from now on, and no others ({}: nobody). Only for a player who is alone: raises OSError
    with somebody else in the fireteam, whose game would be sent them."""
    t = Together(game, say)
    now = t.ask(LOOK, who={})
    if now['why']:
        raise OSError(WHY.get(now['why'], now['why']))
    if bin(now['players'] & 0xFFFFF).count('1') - len(now['bots']) > 1:
        raise OSError('there are other people in your fireteam')
    got = t.ask(ADD if who else OUT, who=who)
    say(f"orbit: {len(got['bots'])} in your fireteam's session (players {got['players']:#b}, you are {got['me']}): {WHY.get(got['why'], got['why'])}")
    return got


def named(words):
    """{number: name} of NAME=NUMBER words; None when one is not that."""
    out = {}
    for word in words:
        name, _, number = word.partition('=')
        if not (number.isdigit() and int(number) < MOST and 0 < len(name) <= 16 and name.isascii()):
            return None
        out[int(number)] = name
    return out


def main():
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lab'))
    import lab
    what = sys.argv[1] if len(sys.argv) > 1 else 'look'
    who = named(sys.argv[2:])
    if what not in ('look', 'join', 'people', 'orbit', 'release') and not (what.isdigit() and int(what) <= MANY) or who is None:
        sys.exit(__doc__)
    try:
        game = lab.Game()
        if what == 'look':
            got = Together(game).ask(LOOK)
            print(WHY.get(got['why'], got['why']), got)
        elif what == 'people':
            print('people %d held %d' % people(game))
        elif what == 'release':
            play_along(game, None, 0)
        elif what == 'join':
            let_in(game)
            print('this game lets the bots in')
        elif what == 'orbit':
            in_orbit(game, who)
        else:
            play_along(game, lab.run_folder()[1], int(what))
    except OSError as e:
        sys.exit(f'bots: {e}')


if __name__ == '__main__':
    main()
