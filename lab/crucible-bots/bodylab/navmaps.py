# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: no eboot addresses here; actions.py's are used to ask where you stand.
"""A walking map for any world, from YOUR packages: navmesh-<world>.json, which brain.py plans on.

    navmaps.py WORLD [KEY]             write the map of WORLD (as navmesh-KEY.json); exit code 0 when there is one, with a line that says what it is
    navmaps.py --mend WORLD [KEY]      add the ways between its parts to one that is the game's own: minutes, so it is done while you play

The game has its own for every place its enemies walk: patrol zones, strikes, raids, the Tower, some Crucible maps. They are in the packages of
the world's destination (ps4/fixtures/56578/worlds/worlds.tsv names it), one piece for each part. navscan.py looks for them in the running
game and finds few. Most Crucible maps have an empty one; for those the map is made from the level itself (walkmap.py), beginning at the places
where Guardians are known to stand: yours now, and the spawn points the bots have learned.

It needs what a session has: d1-oracle and d1-world-geometry (D1_SERVER_BIN, else the running session's), the game (d1paths), and for a level
Node and unpack.mjs (D1_NODE, D1_UNPACKER). GAME DATA: what it writes stays on your PC (.gitignore).

The watcher asks at the start of every match that has no map. So a try that took long and gave nothing leaves navmesh-KEY.tried, and the next one is
when twice as many spawn points are known, or when that file is deleted."""
import contextlib
import importlib.util
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
SETUP = os.path.join(REPO, 'tools', 'ps4_setup')
TOOLS = os.path.join(REPO, 'lab', 'script-runner', 'tools')
WORLDS = os.path.join(REPO, 'ps4', 'fixtures', '56578', 'worlds', 'worlds.tsv')
GUESS = 25.0             # m. (The Devils' Lair, 27 Dec: 14 m round a wall that a guess led into; 570 m round a doorway the level has a surface in)
MIN_PIECES = 50          # fewer polygons than this are a leftover, not a map (Crucible maps with 9 and 19)
LONG = 10.0              # s: a try that gave nothing any sooner than this (a program missing, nobody seen standing yet) may be made at every match


def _module(name, file):
    if SETUP not in sys.path:
        sys.path.insert(0, SETUP)
    spec = importlib.util.spec_from_file_location(name, os.path.join(SETUP, file))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def destination(world, table=WORLDS):
    """The destination a world is on: strike_pandora -> hiveship; None for a world nobody knows."""
    head = None
    with open(table, encoding='utf-8') as f:
        for line in f:
            if line.startswith('#'):
                continue
            row = line.rstrip('\n').split('\t')
            if head is None:
                head = row
            elif row[0] == world:
                return dict(zip(head, row))['destination']
    return None


def of_destination(package, dest):
    """Is this package (ps4_cosmo_plaguelands_destina_07ed_5.pkg) the destination's own? Their names are cut at a length: destina, desti, des."""
    m = re.fullmatch(r'ps4_(.+)_([0-9a-f]{4})_(\d+)\.pkg', package)
    if not m or not m[1].startswith(dest + '_'):
        return None
    rest = m[1][len(dest) + 1:]
    return (int(m[2], 16), int(m[3])) if rest and 'destination'.startswith(rest) else None


def package_folders():
    """The packages folders of the game: base, then update."""
    if os.environ.get('D1_NAV_PACKAGES') or os.environ.get('D1_PKGDIR'):
        return (os.environ.get('D1_NAV_PACKAGES') or os.environ['D1_PKGDIR']).split(os.pathsep)
    import d1paths
    game = str(d1paths.game()).rstrip('/\\')
    return [p for p in (os.path.join(d, 'packages') for d in (game, game + '-UPDATE', game + '-patch')) if os.path.isdir(p)][:2]


def newest(folders, dest):
    """A destination's own packages, the newest file of each: [(package id, path)]."""
    found = {}
    for folder in folders:
        for name in os.listdir(folder):
            got = of_destination(name, dest)
            if got and got[1] >= found.get(got[0], (-1,))[0]:
                found[got[0]] = (got[1], os.path.join(folder, name))
    return [(pid, path) for pid, (_, path) in sorted(found.items())]


def pieces(folders, dest, wanted_class):
    """The tags of that class in a destination's newest packages."""
    out = []
    for pid, path in newest(folders, dest):
        with open(path, 'rb') as f:
            count, at = struct.unpack_from('<II', f.read(0x110), 0xB4)
            f.seek(at)
            table = f.read(count * 16)
        out += [0x80800000 + pid * 0x2000 + k for k in range(count)
                if struct.unpack_from('<I', table, 16 * k)[0] == wanted_class and table[16 * k + 4] == 16]
    return out


def program(name):
    """One of the project's server programs, where the session has them."""
    exe = name + ('.exe' if os.name == 'nt' else '')
    if os.environ.get('D1_SERVER_BIN'):
        return os.path.join(os.environ['D1_SERVER_BIN'], exe)
    import session
    run, _ = session.run_folder()
    if run:
        with open(os.path.join(run, 'server.env'), encoding='utf-8', errors='replace') as f:
            for line in f:
                if line.startswith('D1_ORACLE='):
                    return os.path.join(os.path.dirname(line.split('=', 1)[1].strip()), exe)
    import d1paths
    return str(d1paths.server_bin() / exe)


@contextlib.contextmanager
def reader(folders):
    """The game's packages, to read tags from (bundlexport.py's Oracle) while the block runs."""
    for folder in (SETUP, TOOLS):
        if folder not in sys.path:
            sys.path.insert(0, folder)
    from bundlexport import Oracle
    import d1paths
    with tempfile.TemporaryDirectory() as tmp:
        oracle = Oracle(program('d1-oracle'), os.pathsep.join(folders), str(d1paths.eboot()), tmp)
        try:
            yield oracle
        finally:
            oracle.p.kill()
            oracle.p.wait()


def games_own(dest, folders):
    """The game's own map of a destination, or None when there is none worth the name."""
    nav = _module('d1nav', 'd1-navmesh.py')
    tags = pieces(folders, dest, nav.NAV_CLASS)
    if not tags:
        return None
    tiles = []
    with reader(folders) as oracle:
        for tag in tags:
            body = oracle.tag(tag)
            layers = nav.decode_tag(body) if body else []
            if layers and layers[0]['polys']:
                first = layers[0]
                tiles.append({'tag': f'{tag:08x}', 'layers': [{'origin': first['origin'], 'max': first['max'], 'verts': first['verts'], 'polys': first['polys'],
                              'links': [{k: lk[k] for k in ('src', 'dst', 'a', 'b')} for lk in first.get('links') or ()]}]})
    if sum(len(t['layers'][0]['polys']) for t in tiles) < MIN_PIECES:
        return None
    return {'tiles': tiles, 'complete': True, 'made': 'the game'}


def learned(key):
    """The spawn points the bots have learned in a world."""
    try:
        with open(os.path.join(HERE, 'spawnmap.json'), encoding='utf-8') as f:
            return [tuple(s[:3]) for s in json.load(f).get('default' if key == 'factory' else key, {}).get('spawns', ())]     # (Rusted Lands' old key)
    except (OSError, ValueError):
        return []


def standing(key):
    """Places Guardians are known to stand in the world that is loaded: you, and the spawn points learned."""
    out = []
    try:
        import actions
        import guest
        game = type('Game', (), {})()
        game.p, game.base = guest.attach(guest.find())
        you = actions.pose(game, 0)
        if you:
            out.append(tuple(you[0][:3]))
    except Exception as e:  # noqa: BLE001 (no game, or you are down)
        print(f'(where you stand is not known: {e})')
    return out + learned(key)


def the_level(world, folders, tmp):
    """The world's level as a GLB in that folder, or None."""
    env = dict(os.environ, D1_NAV_PACKAGES=os.pathsep.join(folders), D1_SERVER_BIN=os.path.dirname(program('d1-world-geometry')))
    r = subprocess.run([sys.executable, os.path.join(SETUP, 'd1-sandbox-geometry.py'), world, '--limit', '900000000', '--out', tmp], env=env, capture_output=True,
                       text=True, errors='replace', **({'creationflags': 0x08000000} if os.name == 'nt' else {}))
    level = os.path.join(tmp, world + '.glb')
    if r.returncode or not os.path.isfile(level):
        print(f'the level could not be read: {(r.stderr or r.stdout).strip()[-300:]}')
        return None
    return level


def from_level(world, folders, places):
    """A map made from the level, or None."""
    if not places:
        print('no place to begin at: nobody stands anywhere yet')
        return None
    import walkmap
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:     # (after an error the level is still open: the error counts)
        level = the_level(world, folders, tmp)
        return level and walkmap.make(walkmap.triangles(level), places)


def mended(made, level):
    """The game's own map with the ways between its parts, from the level. Its enemies stay in their own rooms, so it ends at doorways a Guardian
    goes through. The planner's guess for those (a step over any gap up to 4 m) leads into walls as often: it is left for where a way that is known
    is GUESS metres longer."""
    import navmesh
    import walkmap
    layers = [t['layers'][0] for t in made['tiles']]
    nm = navmesh.NavMesh([navmesh.Tile(t['tag'], [tuple(v) for v in la['verts']], [tuple(p) for p in la['polys']]) for t, la in zip(made['tiles'], layers)], 0)
    more = walkmap.patches(level, nm.polys, nm.islands, walkmap.gaps(nm.polys, nm.islands))
    leaps = [leap for t in more for leap in t.pop('leaps')]
    return {**made, 'tiles': made['tiles'] + more, 'leaps': leaps, 'bridge_cost': GUESS, 'mended': len(more)}


@contextlib.contextmanager
def alone(path):
    """One at a time at a map: False when another is at it. (What a run that was cut off left counts for twenty minutes.)"""
    busy = path[:-5] + '.mending'
    if os.path.exists(busy) and time.time() - os.path.getmtime(busy) < 1200:
        yield False
        return
    with open(busy, 'w', encoding='utf-8') as f:
        f.write(str(os.getpid()))
    try:
        yield True
    finally:
        os.remove(busy)


def mend(world, key):
    path = os.path.join(HERE, f'navmesh-{key}.json')
    with open(path, encoding='utf-8') as f:
        made = json.load(f)
    if made.get('made') != 'the game' or 'mended' in made:
        print(f'{world}: nothing to mend')
        return 0
    with alone(path) as mine:
        if not mine:
            print(f'{world}: is being mended already')
            return 0
        return _mend(world, path, made)


def _mend(world, path, made):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:     # (after an error the level is still open: the error counts)
        level = the_level(world, package_folders(), tmp)
        if not level:
            return 1
        made = mended(made, level)
    write(path, made)
    import brain
    brain.game_nav(path)             # (built and kept: the brains that are playing take it in a moment)
    print(f'{world}: {made["mended"]} ways between the parts of its map added, {len(made["leaps"])} leaps on them')
    return 0


def write(path, made):
    with open(path + '.new', 'w', encoding='utf-8') as f:
        json.dump(made, f, separators=(',', ':'))
    os.replace(path + '.new', path)


def once(world, key):
    """main(), but one at a time, and not at every match again when it took long and gave nothing."""
    path = os.path.join(HERE, f'navmesh-{key}.json')
    tried, known = path[:-5] + '.tried', len(learned(key))
    try:
        with open(tried, encoding='utf-8') as f:
            enough = 2 * max(1, int(f.read()))
    except (OSError, ValueError):
        enough = 0
    if known < enough:
        print(f'{world}: no map came of it before. Another try when {enough} spawn points are known ({known} now), or without {os.path.basename(tried)}')
        return 1
    with alone(path) as mine:
        if not mine:
            print(f'{world}: its map is being made already')
            return 1
        began, code = time.monotonic(), 1
        try:
            code = main(world, key)
        finally:
            if code and time.monotonic() - began > LONG:
                with open(tried, 'w', encoding='utf-8') as f:
                    f.write(str(known))
        return code


def main(world, key=None):
    key = key or world
    dest = destination(world)
    if not dest:
        print(f'{world}: not in worlds.tsv')
        return 1
    folders = package_folders()
    made = games_own(dest, folders)
    if made is None:
        made = from_level(world, folders, standing(key))
    if made is None:
        return 1
    path = os.path.join(HERE, f'navmesh-{key}.json')
    write(path, made)
    count = sum(len(t['layers'][0]['polys']) for t in made['tiles'])
    print(f'{world}: {count} pieces of floor in {len(made["tiles"])} part(s), ' + (f"the game's own ({dest})" if made['made'] == 'the game' else f'made from the level ({made["area"]} m2)'))
    return 0


if __name__ == '__main__':
    sys.path.insert(0, SETUP)
    import guest
    guest.step_back()
    os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')      # (before numpy is there: it sets memory aside for every thread, in each of walkmap.py's processes)
    words = [w for w in sys.argv[1:] if w != '--mend']
    sys.exit((mend if '--mend' in sys.argv else once)(words[0], words[-1]))
