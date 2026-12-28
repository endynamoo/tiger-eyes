# SPDX-License-Identifier: GPL-2.0-or-later
"""py job / session companion (14 Dec): fill every Crucible match with bots, the way matchmaking fills a playlist.

It watches the client (the emulator log's world-controller states). When the client enters a Crucible world it reads
what was launched (the run folder's launched-activity.txt: the Private Match MODE's activity hash), looks the mode up
in the project's Crucible table (ps4/fixtures/56578/activities/crucible.json: teams, team size, players), and fills the
match to that size: two teams with you on Alpha (even players), or everyone alone in a free-for-all. It gets the map's
nav mesh (navscan.py, kept per world), places the bots (bodylab.py --do bots:N) and runs their brains (brainsrun.py)
until the client leaves the world (the brains stop themselves when it does). Then it waits for the next match.

    matchbots.py [once] [keys] [people]
        once    handles one match and exits (tests); without it, it runs for the session
        keys    gives each bot a key of its own: the match host credits and scores each of them
        people  makes each bot somebody (people.py), who comes back another day; with keys. With mod.json "friends" some of them are in the
                game's own friends list, and come when you invite them (friends.py)
Env: CB_MAX_BOTS (cap, default 11), CB_HUMANS (players who are people, default 1), CB_SETTINGS (a JSON file whose "crew", "match_people",
"tower_people", "patrol_strangers", "pve_fill" and "pve_kinds" go over mod.json's: mod_cfg).
Log: bodylab/matchbots.txt

Strikes,
nightfalls, raids, Prison of Elders, story missions and patrols too (mod.json "pve_bots", "pve_kinds", "pve_fill").
When the client enters a world session.kind_of() calls one of those (the app's own world table: the game's activity
types), the fireteam is filled to its size (3, raids 6; "pve_fill": a number instead) with bots that play alongside
you (brainsrun pveonly follow withyou). With a route for that world (routes.py: pinned in routes.json, else your own longest walk
there) they lead along it; without one they follow you. While such an activity runs the recorder keeps your walk
(mod.json "record_pve", default on), so the next run of that strike has a route of your own.
Which activity was launched comes from session.launched(): the run folder's launched-activity.txt, else the activity
host's own log line - an update that drops one still leaves the other."""
import struct
import json, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
APP = os.path.normpath(os.path.join(MOD, json.load(open(os.path.join(MOD, 'mod.json')))['d1reimagined_app']))
SHAD = os.path.join(APP, 'bin', 'shadPS4', 'user', 'log', 'shad_log.txt')   # where a Windows release has it; guest.log_path() knows the others
CRUCIBLE = os.path.join(APP, 'ps4', 'fixtures', '56578', 'activities', 'crucible.json')
OUT = os.path.join(HERE, 'matchbots.txt')
PEOPLE = ['people'] if 'people' in sys.argv[1:] else []      # every bot is somebody (people.py), with a key of its own
FRIENDS = [None]                                             # the game's friends list (friends.Keeper), with `people` and mod.json "friends"
sys.path.insert(0, os.path.join(MOD, 'lab'))
sys.path.insert(0, os.path.join(MOD, 'director'))
import guest  # noqa: E402
from guest import NO_WINDOW  # noqa: E402


def say(m):
    line = time.strftime('%H:%M:%S ') + m
    try:
        print(line, flush=True)
    except (OSError, ValueError, AttributeError):         # (its window is gone, or it never had one: no reason to stop)
        pass
    with open(OUT, 'a', encoding='utf-8') as f:
        f.write(line + '\n')


GAME = {'at': 0.0, 'client': None}


def shad_log():
    """The log the game's own lines go to, in whatever it runs. The list of programs is read again every ten seconds."""
    if time.time() - GAME['at'] > 10:
        GAME.update(at=time.time(), client=guest.find())
    return guest.log_path(GAME['client'], SHAD)


LOG = [None]


def worlds():
    """How many worlds the game has loaded, since this was first asked (gamelog.py)."""
    import gamelog
    path = shad_log()
    if LOG[0] is None or LOG[0].path != path:
        LOG[0] = gamelog.GameLog(path)
    return LOG[0].read()[2]


def client():
    """(last state, last world) from the emulator log's tail."""
    try:
        with open(shad_log(), 'rb') as f:
            f.seek(0, 2); n = f.tell(); f.seek(max(0, n - 12_000_000)); d = f.read().replace(b'\0', b'')
    except OSError:
        return None, None
    i = d.rfind(b"Entering state '")
    st = d[i + 16:d.index(b"'", i + 16)].decode() if i >= 0 else None
    j = d.rfind(b'successfully changed world to: ')
    w = d[j + 31:d.index(b'\n', j)].strip().decode(errors='replace') if j >= 0 else None
    return st, w



def team_pick_refused():
    """The game's team pick refused the players it has (56578 team_picker 0x418360: "Team picker: %i players is
    outside the %i to %i range"), in the newest part of the emulator log."""
    try:
        with open(shad_log(), 'rb') as f:
            f.seek(0, 2); n = f.tell(); f.seek(max(0, n - 400_000)); d = f.read()
    except OSError:
        return False
    i, j = d.rfind(b'players is outside the'), d.rfind(b"Entering state 'setup:matchmaking'")
    return i >= 0 and i > j

def running():
    return guest.find() is not None


def launched():
    """The activity hash the client launched, or None (session.launched: the responder's launched-activity.txt, else
    the activity host's log line)."""
    try:
        import session
        h_, _, why_ = session.launched()
        if h_ is None:
            say(f'which activity was launched is not known: {why_}')
        return h_
    except BaseException:  # noqa: BLE001
        return None


CHOICES = ('crew', 'match_people', 'tower_people', 'patrol_strangers', 'pve_fill', 'pve_kinds')      # what CB_SETTINGS may say


def mod_cfg():
    """mod.json, and over it the file CB_SETTINGS names: what somebody chose in a launcher, for its own sessions. Only CHOICES count in there."""
    def read(path):
        try:
            with open(path, encoding='utf-8') as f:
                return dict(json.load(f))
        except (OSError, ValueError, TypeError):
            return {}
    chosen = read(os.environ.get('CB_SETTINGS') or '')
    return {**read(os.path.join(MOD, 'mod.json')), **{k: chosen[k] for k in CHOICES if k in chosen}}


def map_follow(state):
    """On each new launch of a Crucible game type, read the map the lobby chose (pmmap) and write it beside the
    launched activity (launched-map.txt: "MODE_HASH MAP_INDEX"), for the activity host (server-patch 11)."""
    try:
        import lab
        folder = lab.run_folder()[0]
        la = os.path.join(folder, 'launched-activity.txt')
        mt = os.path.getmtime(la)
    except BaseException:  # noqa: BLE001
        return
    if state.get('mt') == mt:
        return
    state['mt'] = mt
    h = int(open(la).read().split()[0])
    if mode_for(h) is None:
        return
    import pmmap
    t = pmmap.table()
    mode = next((i for i, r in t.items() if r[0] == h), None)
    # 20:50: the lobby's choice only shows in memory at the launch: read it NOW (the regions the lobby copies live in,
    # milliseconds; then a full scan), and only fall back to what the lobby showed earlier. The host waits up to 6 s
    # for this file (server-patch 15).
    maps = [i for i, r in t.items() if r[2].startswith('pvp_')]
    m, votes = None, {}
    try:
        g = state.get('game') or lab.Game()
        if pmmap.LAST_REGIONS:
            v_ = pmmap.lobby(g.p, [mode], maps, regions=list(pmmap.LAST_REGIONS)).get(mode)
            if v_:
                m, votes = pmmap.clear(v_), v_
        if m is None:
            m, votes = pmmap.chosen_map(g.p, mode, maps)
    except BaseException as e:  # noqa: BLE001
        say(f'map follow: could not read the lobby ({e})')
    seen = state.get('lobby', {}).get(mode)
    if m is None and seen and time.time() - seen[1] < 900:
        m, votes = seen[0], seen[2]
    out = os.path.join(folder, 'launched-map.txt')
    if m is None:
        say(f'map follow: launch {h:#010x} (index {mode}): no clear map in the lobby settings {dict(votes)}; the host keeps its world')
        if os.path.exists(out):
            os.replace(out, out + '.old')
        return
    tmp = out + '.tmp'
    with open(tmp, 'w') as f:
        f.write(f'{h} {m}\n')
    os.replace(tmp, out)
    say(f'map follow: launch {h:#010x} (index {mode}) on map {m} = {t[m][1]} ({t[m][2]}); copies {dict(votes)}')


def lobby_watch(state):
    """While the client is in orbit (the Private Match lobby is an orbit screen), read the lobby settings every 15 s and
    keep each game type's clear map choice, for map_follow at the launch."""
    # 17:45: a full scan (~10 s) every 15 s, and between them a re-read of the copies it found every second, so a map
    # changed right before the launch reaches crucible-lobby.txt in time (14:27: Rusted Lands chosen, The Anomaly served)
    full = time.time() - state.get('lobby_at', 0) >= 15
    if not full and time.time() - state.get('quick_at', 0) < 1.0:
        return
    try:
        import lab, pmmap
        t = pmmap.table()
        if 'lobby_sets' not in state:
            d = json.load(open(CRUCIBLE, encoding='utf-8'))
            hashes = {p['hash'] for p in d['playlists']}
            state['lobby_sets'] = ([i for i, r in t.items() if r[0] in hashes], [i for i, r in t.items() if r[2].startswith('pvp_')])
        modes, maps = state['lobby_sets']
        g = state.get('game') or lab.Game()
        state['game'] = g
        if full:
            state['lobby_at'] = time.time()
            votes = pmmap.lobby(g.p, modes, maps)
        else:
            state['quick_at'] = time.time()
            # 20:30: re-scan the regions the copies live in (new copies land there), not only the old addresses
            votes = pmmap.lobby(g.p, modes, maps, regions=list(pmmap.LAST_REGIONS)) if pmmap.LAST_REGIONS else pmmap.reread(g.p, modes, maps)
            lob0 = state.get('lobby', {})
            if not any(pmmap.clear(v) is not None and lob0.get(md, (None,))[0] != pmmap.clear(v) for md, v in votes.items()):
                for md, v in votes.items():            # nothing changed: keep the choices fresh for the host's 10-min age
                    if md in lob0 and pmmap.clear(v) == lob0[md][0]:
                        lob0[md] = (lob0[md][0], time.time()) + tuple(lob0[md][2:])
                return
    except BaseException:  # noqa: BLE001
        state.pop('game', None)
        return
    lob = state.setdefault('lobby', {})
    for md, v in votes.items():
        m = pmmap.clear(v)
        if m is not None:
            lim = (None, None)
            pairs = pmmap.LAST_OPTIONS.get((md, m))
            if pairs:
                if 'options' not in state:
                    state['options'] = pmmap.option_table(g.p)       # content: read once per session
                lim = pmmap.limits(pairs, state['options'])
            if lob.get(md, (None,))[0] != m or lob.get(md, (None,) * 4)[3] != lim:
                say(f'lobby: {t[md][1]} on {t[m][1]} ({t[m][2]}); score limit {lim[0]}, time limit {lim[1]} s')
            lob[md] = (m, time.time(), dict(v), lim)
    # for the activity host (server-patch 11): every game type's map, kept fresh while the lobby is open
    try:
        folder = lab.run_folder()[0]
        out = os.path.join(folder, 'crucible-lobby.txt')
        lines = [f'{t[md][0]} {e[0]}' + (f' score={int(e[3][0])}' if e[3][0] else '') + (f' time={e[3][1]}' if e[3][1] else '')
                 for md, e in lob.items() if time.time() - e[1] < 600]
        with open(out + '.tmp', 'w') as f:
            f.write('\n'.join(lines) + '\n')
        os.replace(out + '.tmp', out)
    except BaseException:  # noqa: BLE001
        pass


def mode_for(hash_):
    """The Crucible mode a launched activity plays: its playlist row's mode in crucible.json."""
    d = json.load(open(CRUCIBLE, encoding='utf-8'))
    pl = next((p for p in d['playlists'] if p['hash'] == hash_), None)
    if pl is None:
        return None
    return next((m for m in d['modes'] if m['id'] == pl['mode']), None)


def py(*a, env=None, timeout=None):
    """(exit code, what it said) of one of the programs here. One that takes longer than the timeout is ended, and its code is None: the match goes on
    without what it was for."""
    try:
        r = subprocess.run([sys.executable, os.path.join(HERE, a[0]), *a[1:]], cwd=MOD, env=env, capture_output=True, text=True,
                           timeout=timeout, **NO_WINDOW)
    except subprocess.TimeoutExpired:
        return None, f'{a[0]} took longer than {timeout:.0f} s'
    return r.returncode, (r.stdout + r.stderr)


def py_beside(*a, wait_s):
    """As py(), but one that takes longer is not ended: it goes on beside the game, and is there for the next match."""
    out = os.path.join(HERE, a[0][:-3] + '.txt')
    with open(out, 'w', encoding='utf-8') as f:
        p = subprocess.Popen([sys.executable, os.path.join(HERE, a[0]), *a[1:]], cwd=MOD, stdout=f, stderr=subprocess.STDOUT, **NO_WINDOW)
    try:
        rc = p.wait(wait_s)
    except subprocess.TimeoutExpired:
        return None, f'{a[0]} takes longer than {wait_s:.0f} s: it goes on while you play, for the next match'
    with open(out, encoding='utf-8', errors='replace') as f:
        return rc, f.read()


def mode_env(mode):
    """The brain's mode settings for a Crucible mode row: CB_MODE (revives are gated by mode) and CB_CONTROL (zone play
    only in Control modes, cleared otherwise so a Control round followed by Clash leaves no zone goals behind)."""
    m = str(mode.get('id', ''))
    return {'CB_MODE': m, 'CB_CONTROL': 'auto' if m in ('control', 'zone_control') else ''}


def nav_tiles(scan):
    """navscan.py's output (a list of tags, or one tag) -> (the tags with layers, their layer count)."""
    tiles = [t for t in (scan if isinstance(scan, list) else [scan]) if isinstance(t, dict) and t.get('layers')]
    return tiles, sum(len(t['layers']) for t in tiles)


# The bots' identities in the activity host's control file (`crucible-bot-join CHARACTER FIRETEAM`): ids the lab makes
# up, not game values. Fireteams: one per team (A for odd bots, E for even), one per bot in a free-for-all.
BOT_CHARACTER, BOT_FIRETEAM_ODD, BOT_FIRETEAM_EVEN, BOT_FIRETEAM_SOLO = (
    0xCB0B000000000000, 0xCB0BE00000000000, 0xCB0BA00000000000, 0xCB0BF00000000000)


def bot_join_lines(n, ffa):
    """The control-file lines that join bots 1..n to the match before they are placed: odd bots first (one team),
    then even (the other)."""
    out = []
    for i in [i for i in range(1, n + 1) if i % 2] + [i for i in range(1, n + 1) if not i % 2]:
        ft = (BOT_FIRETEAM_SOLO | i) if ffa else (BOT_FIRETEAM_ODD if i % 2 else BOT_FIRETEAM_EVEN)
        out.append(f'crucible-bot-join {BOT_CHARACTER | i:#x} {ft:#x}\n')
    return out


def invite(env, n, mode, team_of, crew=None):
    """With `people`: who the n bots of this match are, told to the programs that add and play them (people.seated). Whoever is in your fireteam because
    you invited them in the game (friends.py) comes first. So many of your crew come along, on your side (people.Roster.crew; as many as mod.json's
    "crew" says, 2, where nothing else is asked for; 0 there: never any)."""
    if not PEOPLE or n < 1:
        return
    import people
    most = int(mod_cfg().get('crew', 2))
    invited = FRIENDS[0].fireteam() if FRIENDS[0] else []
    who = people.Roster(people.home()).cast(range(1, n + 1), team_of, mode, crew=most if crew is None else crew if most else 0, invited=invited)
    env['CB_CREW'] = ','.join(str(i) for i in sorted(who) if who[i].crew)
    env['CB_PEOPLE'] = ','.join(who[i].p.name if i in who else '' for i in range(1, n + 1))
    tag = lambda p: ', invited' if p.p.name in invited else ', crew' if p.crew else ''
    say('people: ' + ', '.join(f'{p.p.name} ({p.p.kind}{tag(p)})' for _, p in sorted(who.items())))
    if FRIENDS[0]:
        FRIENDS[0].playing([p.p.name for p in who.values()], activity_index())


def activity_index():
    """The launched activity's row in the game's table (what a friend's card names), or None."""
    try:
        import session
        hash_, index, _ = session.launched()
        return index if index is not None else next((r[0] for r in session.world_table() if r[1] == hash_), None)
    except Exception:  # noqa: BLE001 (their card then names no activity)
        return None


def with_friends(play, *a):
    """play(*a): an activity, during which nobody leaves your fireteam."""
    if FRIENDS[0]:
        FRIENDS[0].playing(())
    try:
        return play(*a)
    finally:
        if FRIENDS[0]:
            FRIENDS[0].playing(None)


def one_match(world):
    h = launched()
    mode = mode_for(h) if h is not None else None
    if mode is None:
        say(f'in {world}: launched {h if h is None else hex(h)} is not a Crucible playlist; no bots')
        return
    humans = int(os.environ.get('CB_HUMANS', '1'))
    n = max(0, min(int(mode['max_players']) - humans, int(os.environ.get('CB_MAX_BOTS', '11')), int(mod_cfg().get('match_people', 11))))
    ffa = int(mode['teams']) == 0
    key = 'default' if world == 'pvp_factory' else world          # Rusted Lands kept its old key (navmesh-factory.json)
    env = dict(os.environ, CB_MAP_KEY=key, CB_TEAM_MODE='ffa' if ffa else 'two')
    env.update(mode_env(mode))                     # 16 Dec: revives by mode; zone play only in Control
    if 'keys' in sys.argv[1:] or PEOPLE:
        env['CB_BOT_KEYS'] = '1'
    # CB_BOT_KEYS=1 (phantom.build_record) gives each bot its own scoreboard key; off: bots stopped fighting with it (14 Dec 11:20)
    invite(env, n, 'pvp', (lambda i: i) if ffa else (lambda i: i % 2))
    say(f'{mode["name"]} on {world}: {mode["max_players"]} players ({"free-for-all" if ffa else str(mode["teams"]) + " teams of " + str(mode["team_size"])}), '
        f'{n} bots')
    ensure_mesh(world, key)
    if os.environ.get('CB_NOAFK', '1') == '1':             # a solo test leaves the player idle: no inactivity kick
        rc, out = py('noafk.py', timeout=120)
        say(f'inactivity kick off ({rc})')
    crucible_join_and_run(world, key, n, ffa, env, mode)


MAP_WAIT_S = 120             # the bots join when the map is there; a large level on a slow disk takes longer


def ensure_mesh(world, key):
    """The world's nav mesh: navmesh-<key>.json if kept, else from your packages (navmaps.py), else a scan of the loaded world (navscan.py)."""
    mesh = os.path.join(HERE, 'navmesh-factory.json' if key == 'default' else f'navmesh-{key}.json')
    if not os.path.exists(mesh):
        rc, out = py_beside('navmaps.py', world, 'factory' if key == 'default' else key, wait_s=MAP_WAIT_S)
        say('walking map: ' + (out.strip().splitlines() or ['nothing said'])[-1][:200])
        if rc is None or rc == 0 and os.path.exists(mesh):       # (still being made: no scan for it either, the match has waited long enough)
            return
    # 16 Dec 01:55 (you, G3: navigation scanning took 78 s of a 125 s match start): navscan finds no nav tags outside
    # Rusted Lands, and an empty scan was not kept, so EVERY match on those maps scanned again before the bots joined.
    # An empty scan now leaves navmesh-<key>.none and is not repeated (the bots route over the learned floor instead;
    # delete the .none file - or set CB_NAVSCAN=1 - to scan again).
    none_ = mesh[:-5] + '.none'
    if not os.path.exists(mesh) and (not os.path.exists(none_) or os.environ.get('CB_NAVSCAN') == '1'):
        rc, out = py('navscan.py', timeout=600)
        live = os.path.join(HERE, 'navmesh-live.json')
        # 16 Dec 07:25 (G3, your 15 Dec notes): navscan writes a LIST of tags, and this read called .get('layers') on it,
        # so even a good scan counted 0 and was never kept. Count every tag's layers and keep the tags with layers as
        # {"tiles": [...]}, the shape GameNav reads for several tiles.
        try:
            tiles_, layers = nav_tiles(json.load(open(live)) if rc == 0 and os.path.exists(live) else [])
        except Exception:
            tiles_, layers = [], 0
        if layers:                                          # an empty scan is not kept: the next match scans again
            json.dump({'tiles': tiles_}, open(mesh, 'w'))
            say(f'nav mesh for {world} saved ({os.path.basename(mesh)}: {len(tiles_)} tags, {layers} layers)')
        else:
            say(f'nav mesh for {world} not found ({out.strip()[-200:]}); bots route over the learned floor; not scanning this map again')
            if rc in (0, None):                             # (None: it took ten minutes and was ended; it would again)
                open(none_, 'w').write(time.strftime('%Y-%m-%d %H:%M:%S') + ' navscan found no nav mesh layers\n')


def find_stands(world):
    """Where the vendors and terminals stand (stands.py), read from your packages beside everything else: some 20 seconds, once for each world. Without them
    people meet at places picked at random."""
    try:
        return subprocess.Popen([sys.executable, os.path.join(HERE, 'stands.py'), world], cwd=HERE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, errors='replace', **NO_WINDOW)
    except OSError as e:
        say(f'stands: {e}')
        return None


def found_stands(run, wait_s=60):
    if run is None:
        return
    try:
        out = run.communicate(timeout=wait_s)[0]
    except subprocess.TimeoutExpired:
        run.kill()                         # (the one started here)
        out = f'not read in {wait_s} s'
    say('stands: ' + ((out or '').strip().splitlines() or ['nothing said'])[-1][:300])


def mend_mesh(world):
    """The ways between the parts of the game's own map (navmaps.py --mend): once for each world, beside the game, for minutes. The brains take it when it
    is done."""
    try:
        with open(os.path.join(HERE, f'navmesh-{world}.json'), encoding='utf-8') as f:
            made = json.load(f)
        if made.get('made') == 'the game' and 'mended' not in made:
            say(f'{world}: looking for the ways between the parts of its walking map, while you play')
            subprocess.Popen([sys.executable, os.path.join(HERE, 'navmaps.py'), '--mend', world], cwd=HERE, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, **NO_WINDOW)
    except (OSError, ValueError):
        pass


def crucible_join_and_run(world, key, n, ffa, env, mode):
    # 14 Dec 21:20: the match starts (and you get a body) only once enough players joined, while bodylab waits for your
    # body before it adds bots - so it waited 3 min, added one bot and gave up. The bots join the host FIRST (as
    # brain.match_join writes it), then bodylab places them once you are in.
    try:
        import lab
        cf = lab.run_folder()[1]
        with open(cf, 'a', encoding='utf-8') as f:
            f.writelines(bot_join_lines(n, ffa))
        say(f'{n} bots joined the match before placement (the match starts once they have)')
    except BaseException as e:  # noqa: BLE001
        say(f'early bot join failed ({e})')
    # the match starts a few seconds after the joins, and bodies built
    # before that were wiped with you at play start (the last body and "play started" came in the same second). Wait
    # for the activity host's "play started" (up to 45 s) and build the bodies after it.
    try:
        import lab
        run_ = lab.run_folder()[0]
        ah_ = next((f for f in (os.path.join(run_, 'boot', 'activity-host.log'), os.path.join(run_, 'activity-host.log')) if os.path.isfile(f)), '')
        n0_ = os.path.getsize(ah_)
        t0_ = time.time()
        while time.time() - t0_ < 45:
            with open(ah_, 'rb') as f_:
                f_.seek(n0_)
                if b'play started' in f_.read():
                    say(f'the match started ({time.time() - t0_:.0f} s after the joins): placing the bots now')
                    time.sleep(3)
                    break
            time.sleep(1)
        else:
            say('no "play started" from the match host in 45 s: placing the bots anyway')
    except BaseException as e:  # noqa: BLE001
        say(f'could not watch for the match start ({e}); placing the bots now')
    rc, out = py('bodylab.py', '--attach', '--do', f'bots:{n}', env=env, timeout=900)
    say(f'bots placed: {out.strip().splitlines()[-1][:200] if out.strip() else rc}')
    secs = int(mode.get('time_limit_s') or 900) + 600       # the brains stop by themselves when the world goes
    rc, out = py('brainsrun.py', str(secs), 'localallies', f'map={key}', *PEOPLE, env=env)   # 17:40: lock-on (godaim) on; CB_GOD=0 turns it off
    say(ended(rc, out))


def ended(rc, out, lines=8):
    """What is said of a brain run that is over: with an error, the last lines it wrote as well."""
    if not rc:
        return 'brains ended (0)'
    last = [ln.rstrip() for ln in (out or '').splitlines() if ln.strip()][-lines:]
    return f'brains ended with an error ({rc})' + ''.join(f'\n    {ln[:300]}' for ln in last)


def py_cmdlines():
    """The command lines of the running Python programs."""
    return [line for _, line, _ in guest.processes()]


def solo_launch(say_=None, team0_hold=None):
    """The bots only join once
    a map has loaded, and with no other players a matchmade search never ends (the project's own finding, notes/ps4-
    56578-blockers-2026-10-14.md: the manager stops searching only when the player count rises). So after the search
    has run solo_launch_after_s seconds (2: the first search has run) with nobody found, this does what the project's own tool does for it
    (tools/ps4_setup/d1-winguest.py goal --session 1 --value 0x24): session 1's goal 0x24 = 'matchmaking finished by
    the host', and the client goes on to the activity, where the bots then join. SYNTHETIC (a memory write, as the
    tool says); mod.json "solo_launch": false turns it off. Returns True when the goal was written."""
    try:
        sys.path.insert(0, os.path.join(MOD, 'unlock'))
        from unlock_crucible import running_emulator, load_winguest
        emu = running_emulator()
        if not emu:
            return False
        os.environ['D1_SHADPS4'] = emu
        g = load_winguest()
        if team0_hold is not None:
            team0_hold(g)               # team 0 first, then the skip (the game latches the team as it loads)
        old = sys.argv
        sys.argv = ['d1-winguest.py', 'goal', '--session', '1', '--value', '0x24', '--confirm']
        try:
            rc = g['main']()
        finally:
            sys.argv = old
        return rc in (0, None)
    except BaseException as e:  # noqa: BLE001 (the tool exits on what it cannot read)
        say(f'solo launch did not happen ({e!r})')
        return False


def team_tool(g):
    """The project's d1-teams.py (tools/ps4_setup, build 56578: session team bytes), imported, so the one
    implementation of the membership and team-byte layout is used: membership(), players(), team_byte()."""
    import importlib.util
    path = os.path.join(os.path.dirname(g['__file__']), 'd1-teams.py')   # beside the winguest g was loaded from
    spec = importlib.util.spec_from_file_location('d1_teams', path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def hold_team0(g, stop, secs=120.0, every=0.25):
    """A two-team playlist cannot pick teams with one player ("Team picker: 1
    players is outside the 2 to 12 range": the mode's own minimum, one per team), and the goal skip alone left you on
    no team (-1) so you never spawned. Keep every assigned player's team byte at 0 in sessions 0 and 1 (the
    project's d1-teams.py layout) from before the skip until you are in the world, so the team is set before the game
    latches it. SYNTHETIC (memory writes). Returns the number of writes."""
    t = team_tool(g)
    p, base = g['open_client']()
    end, n, asked = time.time() + secs, 0, 0.0
    while time.time() < end:
        if time.time() - asked >= 2:                     # stop() reads the emulator log: not every pass
            asked = time.time()
            if stop():
                break
        for i in (0, 1):
            try:
                m = t.membership(p, base, i)
                if m is None:
                    continue
                for peer, state, idx in t.players(p, m):
                    if idx < 0:
                        continue
                    a = t.team_byte(m, idx)
                    if struct.unpack('<b', p.read(a, 1))[0] != 0:
                        p.write(a, struct.pack('<b', 0)); n += 1
            except Exception:  # noqa: BLE001 (a session is being rebuilt: try again next pass)
                pass
        time.sleep(every)
    return n


def recorder_running():
    return any('recorder.py' in l for l in py_cmdlines())


def brains_running():
    """Another brainsrun.py (a lab job from the runner) already drives bots: a second set of brains would fight
    it over the same bots."""
    return any('brainsrun.py' in l for l in py_cmdlines())


def older_runs(game=None):
    """The process ids of this folder's own brain runs that are older than the running game, or all of them when none runs.
    Only the full path py() starts them by counts: a test run, an editor or another copy that names brainsrun.py is not ours."""
    game = game or guest.find()
    since = (game and guest.started(game.pid)) or time.time()
    mine = os.path.join(HERE, 'brainsrun.py').lower()
    return [pid for pid, line, at in guest.processes() if mine in line.lower() and at is not None and at < since]


def end_leftovers(wait_s=12.0):
    """A game that is closed in the middle of an activity leaves its brain run behind (the last state it read stays "in the world"), and the next
    game would have no bots: "another brain run is already going". One that is older than the game that runs now is told to end
    (brain-control.txt); one that has not after wait_s is ended."""
    pids = older_runs()
    if not pids:
        return
    say(f'a brain run of an earlier game is still going ({pids}): it is told to end')
    try:
        with open(os.path.join(HERE, 'brain-control.txt'), 'w', encoding='utf-8') as f:
            f.write('stop')
    except OSError:
        pass
    till = time.time() + wait_s
    while time.time() < till and older_runs():
        time.sleep(1.0)
    for pid in older_runs():
        guest.end(pid)
        say(f'the brain run {pid} did not end by itself: ended')


def people(otherwise, tries=5):
    """With "shared_bots" (mod.json; together.py): (the people in the fireteam's session, does this PC hold it). The game is made to
    let several players of one console in either way."""
    py('together.py', 'join')
    for _ in range(tries):
        rc, out = py('together.py', 'people')
        got = re.search(r'people (\d+) held ([01])', out or '')
        if got:
            return max(1, int(got[1])), got[2] == '1'
        time.sleep(3)
    say(f'the session could not be read ({(out or "").strip()[-120:]}): as if you were {otherwise}')
    return otherwise, True


def strangers_for(cfg, n):
    """How many strangers a patrol has besides the n bots of your fireteam: with them no more than CB_MAX_BOTS, or than brainsrun.py plays."""
    return max(0, min(int(cfg.get('patrol_strangers', 9)), min(11, int(os.environ.get('CB_MAX_BOTS', '11'))) - n))


def one_pve(world, kind, h):
    """A strike / nightfall / raid: fill the fireteam with bots that play alongside you."""
    cfg = mod_cfg()
    import session, routes
    fill = cfg.get('pve_fill', 'fireteam')
    size = session.FIRETEAM.get(kind, 3) if fill == 'fireteam' else int(fill)
    humans = int(os.environ.get('CB_HUMANS', '1'))
    shared = bool(cfg.get('shared_bots'))
    if shared:
        humans, here = people(humans)
        if not here:
            say(f'{kind} on {world}: another PC holds the session and plays the bots; this game lets them in')
            return
    n = max(0, min(size - humans, int(os.environ.get('CB_MAX_BOTS', '11'))))
    name = session.activity_name(world, h)
    if n == 0:
        say(f'{kind} {name} on {world}: the fireteam is full ({humans} of {size}); no bots')
        if shared:
            py('together.py', '0')
        return
    end_leftovers()
    if brains_running():
        say(f'{kind} {name} on {world}: another brain run is already going (a lab job?): no bots added')
        return
    route, why = routes.route_for(world)
    # a recorded walk is a strike's path;
    # in an arena it is everywhere you went, the enemy rooms included. Arenas never lead along a route: the bots stay
    # with you (follow, with the arena leash).
    if kind == 'arena':
        route, why = None, 'an arena: no route, they stay with you'
    # a raid is played the arena way. A recorded raid walk holds the wipes,
    # the Gorgon maze's dead ends and the jump puzzle's falls, so they never lead along it: they stay with you (follow,
    # the raid leash, the catch-up beside you) and take the holds the script needs (brain.py HOLD_JOB: the plates).
    if kind == 'raid' and not cfg.get('raid_route'):
        route, why = None, 'a raid: no route, they stay with you and hold what the script needs held'
    say(f'{kind} {name} on {world}: fireteam of {size}, {n} bot(s); '
        + (f'they lead along your route {route} ({why})' if route else f'they follow you ({why})'))
    env = dict(os.environ, CB_MAP_KEY=world, **({'CB_SHARED_BOTS': '1'} if shared else {}))
    strangers = 0
    if kind == 'patrol' and PEOPLE and not shared:             # others who are out there, as on a server with people on it
        strangers = strangers_for(cfg, n)
        env.update(CB_SPREAD='1', CB_WITH_YOU=str(n), CB_FAR='40,140')
    invite(env, n + strangers, 'social' if strangers else 'pve', lambda i: 0, crew=n)      # (your fireteam is your crew)
    ensure_mesh(world, world)
    rec = None
    if cfg.get('record_pve', True) and not cfg.get('record') and not recorder_running() \
            and os.path.exists(os.path.join(MOD, 'recorder', 'recorder.py')):          # (it is not in the repository)
        try:
            stop_ = os.path.join(MOD, 'training', 'stop')
            if os.path.exists(stop_):
                os.replace(stop_, stop_ + '.old')
            rec = subprocess.Popen([sys.executable, os.path.join(MOD, 'recorder', 'recorder.py')], cwd=MOD,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, **NO_WINDOW)
            say('recorder on for this activity (your walk becomes your own route for it)')
        except OSError as e:
            say(f'recorder not started ({e})')
    try:
        rc, out = py('bodylab.py', '--attach', '--do', f'bots:{n + strangers}', env=env, timeout=900)
        say(f'bots placed: {out.strip().splitlines()[-1][:200] if out.strip() else rc}')
        mend_mesh(world)
        args = ['10800', 'pveonly', 'follow', f'map={world}', 'withyou', 'unlimited', 'nosynth'] + ([f'route={route}'] if route else [])
        # in an arena the bots fight within 30 m of you
        if kind == 'arena':
            args.append(f"leash={cfg.get('arena_leash_m', 30)}")
        elif kind == 'raid':
            args.append(f"leash={cfg.get('raid_leash_m', 40)}")
        if strangers:
            args.append('strangers=' + ','.join(str(i) for i in range(n + 1, n + strangers + 1)))
        rc, out = py('brainsrun.py', *args, *PEOPLE, env=env)
        say(ended(rc, out))
    finally:
        if shared:
            py('together.py', '0')           # nobody waits for them in the next activity
        if rec is not None:
            try:
                open(os.path.join(MOD, 'training', 'stop'), 'w').close()
                rec.wait(timeout=20)
            except Exception:  # noqa: BLE001
                rec.kill()
            try:
                os.remove(os.path.join(MOD, 'training', 'stop'))
            except OSError:
                pass
            say('recorder stopped: your walk is saved in training\\runs')


def one_social(world, name):
    """The Tower and places like it: people who walk about (strollers.py), spread over the place, until you leave."""
    n = max(0, min(int(mod_cfg().get('tower_people', 15)), int(os.environ.get('CB_MAX_BOTS', '15'))))
    if n == 0:
        return
    end_leftovers()
    if brains_running():
        say(f'{name}: another brain run is already going (a lab job?): nobody added')
        return
    ensure_mesh(world, world)
    if not os.path.isfile(os.path.join(HERE, f'navmesh-{world}.json')):
        say(f'{name} on {world}: no walking map, so nobody comes: they would only stand there')
        return
    env = dict(os.environ, CB_MAP_KEY=world, CB_SPREAD='1')
    invite(env, n, 'social', lambda i: 0)
    finding = find_stands(world)
    rc, out = py('bodylab.py', '--attach', '--do', f'bots:{n}', env=env, timeout=900)
    say(f'{name} on {world}: {n} people about: {out.strip().splitlines()[-1][:200] if out.strip() else rc}')
    found_stands(finding)
    rc, out = py('strollers.py', '10800', str(n), env=env)
    told = [ln for ln in out.splitlines() if 'strollers:' in ln][-2:]
    say('they are gone' + (f' ({rc}): {out.strip()[-600:]}' if rc else ': ' + ' | '.join(ln[:300] for ln in told)))


WATCHER_FILE = os.path.join(HERE, 'matchbots.pid')


def newest_watcher(claim=False):
    """One watcher drives the bots: the newest. Each writes its process id at its start; one that finds another's id
    there quits. A game started again within seconds keeps the last session's watcher alive (its launcher never sees
    the game gone), and two watchers placed every bot twice and ran two sets of brains on the same bots."""
    try:
        if claim:
            with open(WATCHER_FILE, 'w', encoding='utf-8') as f:
                f.write(str(os.getpid()))
            return True
        with open(WATCHER_FILE, encoding='utf-8') as f:
            return f.read().strip() in ('', str(os.getpid()))
    except OSError:
        return True


def keep_going(wait_s=5.0):
    """Whatever goes wrong in a round is written to matchbots.txt, and it starts over: a watcher that ends without a word leaves the next game without
    bots. Unless a newer watcher runs by then: main() would claim the bots back from it."""
    import traceback
    while True:
        try:
            return main()
        except KeyboardInterrupt:
            say('matchbots: stopped (Ctrl+C)')
            raise
        except BaseException:  # noqa: BLE001 (SystemExit as well: lab.py exits when it does not find its files)
            say(f'matchbots: this went wrong, and it starts over in {wait_s:.0f} seconds:\n' + traceback.format_exc())
            time.sleep(wait_s)
            if not newest_watcher():
                say('matchbots: a newer watcher is running: this one quits')
                return None


def main():
    newest_watcher(claim=True)
    once = 'once' in sys.argv[1:]
    if not once:
        end_leftovers()
    cfg = mod_cfg()
    pve_on = (cfg.get('pve_bots', False) or os.environ.get('CB_PVE_BOTS') == '1') and os.environ.get('CB_NO_PVE_BOTS') != '1'
    pve_kinds = set(cfg.get('pve_kinds', ['strike', 'raid', 'arena', 'story', 'patrol']))
    # the skip loads the map but leaves the player on no team, so they never spawn: off
    solo_on = cfg.get('solo_launch', False) and os.environ.get('CB_NO_SOLO_LAUNCH') != '1'
    solo_after = float(cfg.get('solo_launch_after_s', 2))      # a mod player plays with no other people
    # a two-team playlist's own team pick refuses one player: skip it and hold you on team 0 ("team_gap")
    team_gap = cfg.get('team_gap', False) and not solo_on and os.environ.get('CB_NO_TEAM_GAP') != '1'
    team_gap_after = float(cfg.get('team_gap_after_s', 20))     # only if the refusal line is not seen first
    say('matchbots: watching for Crucible matches' + (f' and {", ".join(sorted(pve_kinds))} activities' if pve_on else ''))
    wish = lambda what: cfg.get(what) if os.environ.get('CB_' + what.upper()) is None else os.environ['CB_' + what.upper()] == '1'      # CB_FRIENDS=1, for one run
    if PEOPLE and wish('friends') and not once and FRIENDS[0] is None:
        import friends
        orbit = friends.in_the_game(say, shad_log, lambda: GAME['client']) if wish('friends_in_orbit') else None
        FRIENDS[0] = friends.run(say, orbit=orbit)
    last = None
    follow = {}
    try:
        import lab
        follow['mt'] = os.path.getmtime(os.path.join(lab.run_folder()[0], 'launched-activity.txt'))   # an old launch: not ours
    except BaseException:  # noqa: BLE001
        pass
    while True:
        if not newest_watcher():
            say('matchbots: a newer watcher is running: this one quits')
            return
        if not running():
            if once:
                return
            time.sleep(10); continue
        st, world = client()
        came = worlds()
        # a matchmade search with nobody to find. With "solo_matchmaking" (prepare.py) the game starts it by itself
        # within seconds; solo_launch (off) was the old memory skip. A search still running after 45 s is worth a line.
        if st == 'setup:matchmaking':
            since = follow.setdefault('mm_since', time.time())
            if team_gap and not follow.get('mm_done') and (team_pick_refused() or time.time() - since >= team_gap_after):
                follow['mm_done'] = True
                import threading
                stop_ = lambda: client()[0] == 'activity:in_world' and time.time() - follow.get('mm_ok', time.time()) > 5
                def hold_(g):
                    th = threading.Thread(target=lambda: say(f'team 0 held: {hold_team0(g, stop_)} write(s)'), daemon=True)
                    th.start(); time.sleep(0.5)
                ok = solo_launch(team0_hold=hold_)
                follow['mm_ok'] = time.time()
                say(f'matchmaking: the game would not pick teams for you alone ({time.time() - since:.0f} s in): '
                    + ('told it matchmaking is done and holding you on team 0 until you are in; the bots join once the map loads'
                       if ok else 'could not tell the game (see above); Circle cancels, Private Match always works'))
            elif solo_on and not follow.get('mm_done') and time.time() - since >= solo_after:
                follow['mm_done'] = True
                ok = solo_launch()
                say(f'matchmaking searched {time.time() - since:.0f} s with nobody found: '
                    + ('told the client its matchmaking is done (session 1 goal 0x24); the bots join once the map loads'
                       if ok else 'could not tell the client (see above); cancel and use Private Match'))
            elif not solo_on and not follow.get('mm_note') and time.time() - since >= 45:
                follow['mm_note'] = True
                say('matchmaking is still searching after 45 s. With "solo_matchmaking" on, a playlist starts by itself within '
                    'seconds: see bodylab\\modcheck.txt (the matchmaking line). Circle cancels; Private Match always works.')
        else:
            for k_ in ('mm_since', 'mm_done', 'mm_note'):
                follow.pop(k_, None)
        if os.environ.get('CB_MAP_FOLLOW', '1') == '1':
            map_follow(follow)
            # (not while matchmaking: the lobby scan takes ~10 s, which held up the solo launch; the Private Match
            # lobby it reads is an orbit screen)
            if st and st.startswith('setup:') and st != 'setup:matchmaking':
                lobby_watch(follow)
        if st == 'activity:in_world' and last != 'activity:in_world' and world and world.startswith('pvp_'):
            time.sleep(5)               # the spawn settles; bodylab waits for your body too
            with_friends(one_match, world)
            if once:
                return
            st, world = client()
        elif st == 'activity:in_world' and last != 'activity:in_world' and world and pve_on:
            # strikes, nightfalls and raids (and story missions if mod.json "pve_kinds" names them)
            try:
                import session
                h_launch = launched()
                kind = session.kind_of(world, h_launch)
            except BaseException as e:  # noqa: BLE001
                kind = None
                say(f'{world}: could not tell what kind of activity it is ({e})')
            if kind == 'social' and PEOPLE:
                time.sleep(5)
                try:
                    with_friends(one_social, world, session.activity_name(world, h_launch))
                except Exception as e:  # noqa: BLE001
                    say(f'{world}: nobody came ({e!r})')
                if once:
                    return
                st, world = client()
            elif kind in pve_kinds:
                time.sleep(5)
                try:
                    with_friends(one_pve, world, kind, h_launch)
                except Exception as e:  # noqa: BLE001
                    say(f'{world}: the bots did not start ({e!r})')
                if once:
                    return
                st, world = client()
        last = st if worlds() == came else None           # (you left while the bots played, and are back in a world already: that is a new one)
        time.sleep(1 if st and st.startswith("setup:") else 3)   # 17:45: the lobby is re-read every second in orbit


if __name__ == '__main__':
    main() if 'once' in sys.argv[1:] else keep_going()
