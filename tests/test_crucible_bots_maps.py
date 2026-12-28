# SPDX-License-Identifier: GPL-2.0-or-later
"""The bots' walking maps: which packages a world's is in (navmaps.py), and one made from a level (walkmap.py). Offline, on made-up levels and packages."""
import concurrent.futures
import contextlib
import gc
import io
import json
import math
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

BODYLAB = Path(__file__).resolve().parents[1] / 'lab' / 'crucible-bots' / 'bodylab'
sys.path.insert(0, str(BODYLAB))
try:
    import brain
    import navmaps
    import navmesh
    try:
        import numpy as np
        import walkmap
    except ImportError:
        np = None
finally:
    sys.path.remove(str(BODYLAB))


class Tries(unittest.TestCase):
    """navmaps.once: what the watcher asks for at the start of every match without a map."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.clock, self.made = 0.0, []
        for what, name, value in ((navmaps, 'HERE', folder.name), (navmaps.time, 'monotonic', lambda: self.clock), (navmaps, 'main', self.main)):
            p = mock.patch.object(what, name, value)
            p.start()
            self.addCleanup(p.stop)

    def main(self, world, key):
        self.made.append(key)
        self.assertTrue(list(self.folder.glob('*.mending')), 'nobody else begins meanwhile')
        self.clock += self.takes
        if isinstance(self.gives, BaseException):
            raise self.gives
        return self.gives

    def matches(self, n, takes, gives=1, spawns=0):
        """How often a map is really tried for in that many matches."""
        self.takes, self.gives, self.made = takes, gives, []
        (self.folder / 'spawnmap.json').write_text(json.dumps({'x': {'spawns': [[0, 0, 0, 1]] * spawns}}), encoding='utf-8')
        for _ in range(n):
            try:
                with contextlib.redirect_stdout(io.StringIO()):
                    navmaps.once('x', 'x')
            except type(gives):
                pass
        self.assertEqual(list(self.folder.glob('*.mending')), [])
        return len(self.made)

    def test_what_took_long_and_gave_nothing_is_not_done_at_every_match(self):
        self.assertEqual(self.matches(3, takes=200), 1)

    def test_nor_what_went_wrong_after_a_while(self):
        self.assertEqual(self.matches(3, takes=200, gives=MemoryError()), 1)

    def test_what_fails_at_once_may_be_done_again(self):
        self.assertEqual(self.matches(3, takes=1), 3)
        self.assertEqual(self.matches(3, takes=1, gives=FileNotFoundError('d1-oracle')), 3)

    def test_another_try_when_more_is_known(self):
        self.assertEqual([self.matches(2, takes=200, spawns=n) for n in (0, 1, 2, 3, 4, 7, 8, 9)], [1, 0, 1, 0, 1, 0, 1, 0])

    def test_one_at_a_time(self):
        (self.folder / 'navmesh-x.mending').write_text('1', encoding='utf-8')
        self.takes, self.gives = 1, 0
        with contextlib.redirect_stdout(io.StringIO()) as said:
            self.assertEqual(navmaps.once('x', 'x'), 1)
        self.assertIn('being made already', said.getvalue())
        self.assertEqual(self.made, [])

    def test_the_spawn_points_of_rusted_lands_are_under_its_old_key(self):
        (self.folder / 'spawnmap.json').write_text('{"default": {"spawns": [[1, 2, 3, 0]]}}', encoding='utf-8')
        self.assertEqual(navmaps.learned('factory'), [(1, 2, 3)])
        self.assertEqual(navmaps.learned('pvp_x'), [])


class WhilePlaying(unittest.TestCase):
    """The mended map is taken from where it was built, on a system with a folder for such things (LOCALAPPDATA) and on one without."""

    def taken(self, **env):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.dict(os.environ, env), mock.patch.object(tempfile, 'tempdir', tmp), \
                mock.patch.object(brain, 'HERE', tmp), mock.patch.object(brain, 'MAP_KEY', 'w'), mock.patch.object(brain, 'NAV', None), \
                mock.patch.dict(brain.NAV_WATCH), mock.patch.dict(brain.NAV_CACHE, clear=True):
            if 'LOCALAPPDATA' not in env:
                os.environ.pop('LOCALAPPDATA', None)
            path = os.path.join(tmp, 'navmesh-w.json')

            def write(n, at):
                verts = [q for k in range(n) for q in ((k * 5, 0, 0), (k * 5 + 5, 0, 0), (k * 5 + 5, 5, 0), (k * 5, 5, 0))]
                Path(path).write_text(json.dumps({'tiles': [{'layers': [{'verts': verts, 'polys': [[4 * k + c for c in range(4)] for k in range(n)]}]}]}), encoding='utf-8')
                os.utime(path, (at, at))
                nav = brain.game_nav(path)
                os.utime(brain.built_at(path), (at + 1, at + 1))
                return nav
            brain.NAV = write(2, 1000)
            brain.nav_mended(100.0, print)
            write(5, 2000)                                              # (navmaps.py --mend does this in a process of its own)
            with contextlib.redirect_stdout(io.StringIO()):
                brain.nav_mended(110.0, print)
            return len(brain.NAV.c)

    def test_it_is_taken_on_every_system(self):
        with tempfile.TemporaryDirectory() as own:
            self.assertEqual(self.taken(LOCALAPPDATA=own), 5)
        self.assertEqual(self.taken(), 5)


class Packages(unittest.TestCase):
    def test_a_worlds_destination(self):
        self.assertEqual(navmaps.destination('strike_pandora'), 'hiveship')
        self.assertEqual(navmaps.destination('city_tower_default1'), 'city_tower')
        self.assertIsNone(navmaps.destination('no_such_world'))

    def test_names_cut_at_a_length(self):
        f = navmaps.of_destination
        self.assertEqual(f('ps4_cosmo_destination_026d_5.pkg', 'cosmo'), (0x26D, 5))
        self.assertEqual(f('ps4_cosmo_plaguelands_destina_07ed_2.pkg', 'cosmo_plaguelands'), (0x7ED, 2))
        for other in ('ps4_cosmo_plaguelands_destina_07ed_2.pkg', 'ps4_cosmo_activities_0260_1.pkg', 'ps4_cosmo_destination_0277_jpn_1.pkg', 'ps4_cosmo_026d_5.pkg'):
            self.assertIsNone(f(other, 'cosmo'), other)

    def test_the_newest_of_each_package_and_only_that_class(self):
        def package(path, entries):
            head = bytearray(0x110)
            struct.pack_into('<II', head, 0xB4, len(entries), 0x110)
            path.write_bytes(head + b''.join(struct.pack('<IIQ', cls, kind, 0) for cls, kind in entries))
        with tempfile.TemporaryDirectory() as tmp:
            base, update = Path(tmp, 'base'), Path(tmp, 'update')
            base.mkdir(), update.mkdir()
            package(base / 'ps4_moon_destination_0002_0.pkg', [(7, 16)] * 3)
            package(update / 'ps4_moon_destination_0002_1.pkg', [(9, 16), (7, 16), (7, 8)])
            package(base / 'ps4_moon_destination_0003_0.pkg', [(7, 16)])
            package(base / 'ps4_moonbase_destination_0004_0.pkg', [(7, 16)])
            got = navmaps.pieces([str(base), str(update)], 'moon', 7)
        self.assertEqual(got, [0x80800000 + 2 * 0x2000 + 1, 0x80800000 + 3 * 0x2000])


def slab(x0, y0, x1, y1, z, thick=0.5):
    """A box one can stand on."""
    a, b = (x0, y0, z - thick), (x1, y1, z)
    p = [(x, y, h) for h in (a[2], b[2]) for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))]
    quads = ((4, 5, 6, 7), (3, 2, 1, 0), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7))
    return [[p[q[0]], p[q[i]], p[q[i + 1]]] for q in quads for i in (1, 2)]


@unittest.skipIf(np is None, 'needs numpy')
class Level(unittest.TestCase):
    def plan(self, solids, *seeds):
        made = walkmap.make(np.array([t for s in solids for t in s], np.float32), seeds)
        if made is None:
            return None, None
        json.loads(json.dumps(made))
        layer = made['tiles'][0]['layers'][0]
        nm = navmesh.NavMesh([navmesh.Tile('level', [tuple(v) for v in layer['verts']], [tuple(q) for q in layer['polys']], layer['links'], layer['seams'])], bridge=0)
        for a, b in made['leaps']:
            f = [nm.locate_all(*q, 2.5, 1)[0][0] for q in (a, b)]
            nm.jump[f[0]].append((f[1], tuple(a), tuple(b), 'link'))
        nm.links_changed()
        return made, nm

    def way(self, nm, a, b):
        try:
            return nm.route(a, b)
        except navmesh.NoRoute:
            return None

    def test_a_room_with_a_wall_and_a_door(self):
        # 20 x 20 m, a wall across the middle with a 2 m door at one side
        made, nm = self.plan([slab(0, 0, 20, 20, 0), slab(0, 9.8, 16, 10.2, 3, 3), slab(18, 9.8, 20, 10.2, 3, 3)], (5, 5, 0))
        self.assertAlmostEqual(made['area'], 380, delta=40)
        r = self.way(nm, (3, 5, 0), (3, 15, 0))
        self.assertGreater(r.length, 25, 'through the door, not the wall')
        self.assertTrue(any(15.5 < p[0] < 18.5 and 8 < p[1] < 12 for p in r.dense(0.5)))
        self.assertLess(len(nm.polys), 120, 'level floor is put together')

    def test_stairs_are_walked_and_a_ceiling_is_not_stood_under(self):
        stairs = [slab(10 + k, 0, 11 + k, 4, 0.4 * (k + 1), 0.4 * (k + 1)) for k in range(5)]
        made, nm = self.plan([slab(0, 0, 10, 4, 0), *stairs, slab(15, 0, 25, 4, 2.0), slab(4, 0, 6, 4, 1.6)], (1, 2, 0), )
        self.assertIsNotNone(self.way(nm, (8, 2, 0), (22, 2, 2)))
        self.assertFalse([at for _, at in nm.locate_all(5, 2, 0, 0.1, 4) if at[2] < 1], 'one point one metres are not enough to stand in')

    def test_scenery_one_cannot_come_back_from_is_no_floor(self):
        plateau, below = slab(0, 0, 10, 10, 0), slab(-60, -60, 60, 60, -7)
        made, nm = self.plan([plateau, below], (5, 5, 0))
        self.assertLess(made['area'], 110)
        self.assertFalse(nm.locate_all(30, 30, -7, 2, 1))

    def test_jumps_up_down_and_the_hard_one_only_when_there_is_no_other(self):
        floor, box = slab(0, 0, 20, 10, 0), slab(8, 3, 12, 7, 1.5, 1.5)
        made, nm = self.plan([floor, box], (2, 2, 0))
        self.assertIsNotNone(self.way(nm, (2, 5, 0), (10, 5, 1.5)))
        self.assertIsNotNone(self.way(nm, (10, 5, 1.5), (2, 5, 0)))
        # a pit 2.8 m deep: in by a drop, out by the hard jump
        rim = [slab(0, 0, 30, 10, 0), slab(0, 20, 30, 30, 0), slab(0, 10, 10, 20, 0), slab(20, 10, 30, 20, 0)]
        made, nm = self.plan([*rim, slab(9, 9, 21, 21, -2.8)], (2, 2, 0))
        self.assertIsNotNone(self.way(nm, (15, 15, -2.8), (2, 2, 0)))
        # and none that high where a ramp of steps leads out
        steps = [slab(10 + k, 10, 11 + k, 12, -2.8 + 0.4 * (k + 1), 0.4) for k in range(7)]
        made, nm = self.plan([*rim, slab(9, 9, 21, 21, -2.8), *steps], (2, 2, 0))
        self.assertTrue(all(b[2] - a[2] <= walkmap.JUMP_UP + 0.01 for a, b in made['leaps']))
        self.assertIsNotNone(self.way(nm, (15, 15, -2.8), (2, 2, 0)))

    def test_no_leap_through_a_wall_but_over_a_railing(self):
        floor = slab(0, 0, 20, 20, 0)
        for high, way in ((25.0, False), (1.0, True)):
            thin = [[(-5, 10, -5), (25, 10, -5), (25, 10, high)], [(-5, 10, -5), (25, 10, high), (-5, 10, high)]]
            made, nm = self.plan([floor, thin], (5, 5, 0))
            self.assertEqual(bool(nm.locate_all(5, 15, 0, 1.0, 1)), way, high)         # (floor nobody gets to is left out)
            if way:
                self.assertIsNotNone(self.way(nm, (5, 5, 0), (5, 15, 0)))

    def test_no_leap_through_a_ceiling(self):
        # two floors, 4 m apart, the upper one with an edge over the lower one's middle, and a box to get up by. The second time the lower
        # floor has a roof of its own just under the upper floor's edge
        lower, upper = slab(0, 0, 20, 10, 0), slab(0, 0, 10, 10, 4.0)
        box = slab(10.2, 4, 12, 6, 2.0, 2.0)
        drops = lambda made: [lk for lk in made['tiles'][0]['layers'][0]['links'] if lk['a'][0][2] > 3.5 and lk['b'][0][2] < 0.5]
        made, _ = self.plan([lower, upper, box], (5, 5, 4), (15, 5, 0))
        self.assertTrue(drops(made))
        roof = [[(10.05, 0, 3.0), (20, 0, 3.0), (20, 10, 3.0)], [(10.05, 0, 3.0), (20, 10, 3.0), (10.05, 10, 3.0)]]
        made, _ = self.plan([lower, upper, box, roof], (5, 5, 4), (15, 5, 0))
        self.assertFalse(drops(made))

    def test_nobody_stands_there(self):
        self.assertIsNone(self.plan([slab(0, 0, 10, 10, 0)], (50, 50, 30))[0])

    def test_the_file_it_reads(self):
        # one square, quantised, placed twice: turned a quarter and moved, and as it is
        q = np.array([[-32767, -32767, 0], [32767, -32767, 0], [32767, 32767, 0], [-32767, 32767, 0]], '<i2')
        body = np.concatenate([q, np.zeros((4, 1), '<i2')], 1).tobytes()
        parts = [body, np.array([0, 1, 2, 0, 2, 3], '<u2').tobytes(), np.array([[10, 0, 5], [0, 0, 0]], '<f4').tobytes(),
                 np.array([[0, 0, math.sqrt(.5), math.sqrt(.5)], [0, 0, 0, 1]], '<f4').tobytes(), np.array([[2, 1, 1], [1, 1, 1]], '<f4').tobytes()]
        views, blob = [], b''
        for p in parts:
            views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(p)})
            blob += p
        views[0]['byteStride'] = 8
        acc = [{'bufferView': 0, 'componentType': 5122, 'normalized': True, 'count': 4, 'type': 'VEC3'}, {'bufferView': 1, 'componentType': 5123, 'count': 6, 'type': 'SCALAR'},
               {'bufferView': 2, 'componentType': 5126, 'count': 2, 'type': 'VEC3'}, {'bufferView': 3, 'componentType': 5126, 'count': 2, 'type': 'VEC4'},
               {'bufferView': 4, 'componentType': 5126, 'count': 2, 'type': 'VEC3'}]
        doc = {'scenes': [{'nodes': [0]}], 'nodes': [{'children': [1], 'rotation': [-math.sqrt(.5), 0, 0, math.sqrt(.5)]},
               {'mesh': 0, 'extensions': {'EXT_mesh_gpu_instancing': {'attributes': {'TRANSLATION': 2, 'ROTATION': 3, 'SCALE': 4}}}}],
               'meshes': [{'primitives': [{'attributes': {'POSITION': 0}, 'indices': 1}]}], 'accessors': acc, 'bufferViews': views, 'buffers': [{'byteLength': len(blob)}]}
        text = json.dumps(doc).encode()
        text += b' ' * (-len(text) % 4)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, 'a.glb')
            path.write_bytes(struct.pack('<4sIIII', b'glTF', 2, 0, len(text), 0x4E4F534A) + text + struct.pack('<I4s', len(blob), b'BIN\0') + blob)
            tri = walkmap.triangles(str(path))
        self.assertEqual(tri.shape, (4, 3, 3))
        self.assertTrue(np.allclose(sorted(map(tuple, tri[0].round(3))), [(9, -2, 5), (11, 2, 5), (9, 2, 5)][::1] and sorted([(11, -2, 5), (11, 2, 5), (9, 2, 5)])), tri[0])
        self.assertTrue(np.allclose(tri[2:].reshape(-1, 3).min(0), (-1, -1, 0)))


@unittest.skipIf(np is None, 'needs numpy')
class Memory(unittest.TestCase):
    """It works beside the game, so it must not take the memory of the game."""

    def test_a_few_large_walls_are_not_worked_on_all_at_once(self):
        walls = [slab(k * 0.3, 0, k * 0.3 + 0.1, 40, 40, 40)[n] for k in range(20) for n in range(12)]
        most, spread = [], walkmap._spread
        with mock.patch.object(walkmap, '_spread', side_effect=lambda counts: (most.append(int(counts.sum())), spread(counts))[1]):
            walkmap.floors(np.array(walls, np.float32), (-1, -1, 41, 41, -1, 41))
        self.assertGreater(sum(most), 2_500_000, 'there is much to do')
        self.assertLess(max(most), 1_100_000)

    def test_portions_are_all_of_it_in_order(self):
        for counts in ([], [5], [3_000_000], [400_000] * 7, [1, 2_500_000, 1, 1], [1_000_000, 1_000_000]):
            got = walkmap._portions(np.array(counts, int))
            self.assertEqual(np.concatenate(got).tolist(), list(range(len(counts))))
            self.assertTrue(all(sum(counts[k] for k in part[:-1]) < walkmap.AT_ONCE for part in got), counts)

    def test_the_level_is_let_go_of(self):
        with tempfile.TemporaryDirectory() as tmp:
            write_level(Path(tmp, 'a.glb'), slab(0, 0, 9, 9, 0))
            gc.collect()
            gc.disable()
            self.addCleanup(gc.enable)
            tri = walkmap.triangles(str(Path(tmp, 'a.glb')))
            self.assertGreater(len(tri), 0)
            self.assertLess(gc.collect(), 5, 'what is left for the collector is kept until it comes: the whole level, twice')

    def test_few_patches_at_once(self):
        polys = [[(x, y, 0), (x + 9, y, 0), (x + 9, y + 9, 0), (x, y + 9, 0)] for x in range(0, 400, 40) for y in range(0, 200, 40)]
        cells, asked, at_once = [(x, y) for x in range(10) for y in range(5)], [], []

        def pool(n):
            at_once.append(n)
            return concurrent.futures.ThreadPoolExecutor(1)
        with mock.patch.object(walkmap, '_patches', side_effect=lambda level, jobs: (asked.extend(j[0] for j in jobs), [len(jobs)])[1]), \
                mock.patch.object(walkmap.concurrent.futures, 'ProcessPoolExecutor', pool), mock.patch.object(walkmap.os, 'cpu_count', return_value=64):
            sizes = walkmap.patches('level', polys, [0] * len(polys), cells)
        self.assertEqual(asked, cells)
        self.assertLessEqual(max(sizes), 8)
        self.assertLessEqual(at_once[0], 4)


def write_level(path, solids, unseen=()):
    """A GLB as d1-world-geometry writes one, of these triangles; `unseen` ones have the material of what has no texture."""
    views, acc, meshes, blob = [], [], [], b''
    for k, group in enumerate((solids, unseen)):
        if group:
            p = np.array(group, '<f4').reshape(-1, 3)
            views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': p.nbytes})
            blob += p.tobytes()
            acc.append({'bufferView': len(views) - 1, 'componentType': 5126, 'count': len(p), 'type': 'VEC3'})
            meshes.append({'primitives': [{'attributes': {'POSITION': len(acc) - 1}, 'material': k}]})
    doc = {'scenes': [{'nodes': [0]}], 'nodes': [{'children': list(range(1, len(meshes) + 1))}, *({'mesh': k} for k in range(len(meshes)))], 'meshes': meshes,
           'materials': [{}, {'name': 'untextured'}], 'accessors': acc, 'bufferViews': views, 'buffers': [{'byteLength': len(blob)}]}
    text = json.dumps(doc).encode()
    text += b' ' * (-len(text) % 4)
    Path(path).write_bytes(struct.pack('<4sIIII', b'glTF', 2, 0, len(text), 0x4E4F534A) + text + struct.pack('<I4s', len(blob), b'BIN\0') + blob)


@unittest.skipIf(np is None, 'needs numpy')
class Mended(unittest.TestCase):
    """The game's own map ends at the doorway between two rooms."""
    ROOM = {'layers': [{'verts': [(0, 0, 0), (20, 0, 0), (20, 9, 0), (0, 9, 0), (0, 16, 0), (20, 16, 0), (20, 25, 0), (0, 25, 0)], 'polys': [(0, 1, 2, 3), (4, 5, 6, 7)]}], 'tag': '1'}
    # a wall 12 to 13 with a door from x 15 to 17
    LEVEL = [t for s in (slab(0, 0, 20, 25, 0), slab(0, 12, 15, 13, 3, 3), slab(17, 12, 20, 13, 3, 3)) for t in s]
    SHEET = [[(-60, 12.5, -5), (60, 12.5, -5), (60, 12.5, 20)], [(-60, 12.5, -5), (60, 12.5, 20), (-60, 12.5, 20)]]

    def mend(self, solids, unseen=()):
        with tempfile.TemporaryDirectory() as tmp:
            write_level(Path(tmp, 'a.glb'), solids, unseen)
            made = navmaps.mended({'tiles': [self.ROOM], 'complete': True, 'made': 'the game'}, str(Path(tmp, 'a.glb')))
        json.dumps(made)
        nm = navmesh.NavMesh([navmesh.Tile(t['tag'], [tuple(v) for v in la['verts']], [tuple(q) for q in la['polys']], la.get('links') or (), la.get('seams'))
                              for t in made['tiles'] for la in t['layers']], bridge_cost=made['bridge_cost'])
        try:
            return made, nm.route((3, 4, 0), (3, 21, 0))
        except navmesh.NoRoute:
            return made, None

    def test_through_the_door(self):
        made, r = self.mend(self.LEVEL)
        self.assertEqual(made['tiles'][0], self.ROOM, "the game's own stays as it is")
        self.assertGreaterEqual(made['mended'], 1)
        self.assertTrue(all(14.8 < p[0] < 17.2 for p in r.dense(0.3) if 12 < p[1] < 13), 'not through the wall')
        self.assertLess(sum(len(t['layers'][0]['polys']) for t in made['tiles'][1:]), 60, 'the way, not the whole room again')

    def test_what_nobody_sees_is_no_wall(self):
        self.assertIsNotNone(self.mend(self.LEVEL, self.SHEET)[1])
        self.assertIsNone(self.mend(self.LEVEL + self.SHEET)[1], 'and what is seen is one')

    def test_a_guess_is_dear(self):
        # two rooms 2 m apart: the only way is the guess; with a known way round, that is taken while it is not much longer
        a = navmesh.Tile('a', [(0, 0, 0), (30, 0, 0), (30, 5, 0), (0, 5, 0)], [(0, 1, 2, 3)])
        b = navmesh.Tile('b', [(0, 7, 0), (30, 7, 0), (30, 12, 0), (0, 12, 0)], [(0, 1, 2, 3)])
        way = lambda x: navmesh.Tile('w', [(x, 3, 0), (x + 2, 3, 0), (x + 2, 9, 0), (x, 9, 0)], [(0, 1, 2, 3)])
        self.assertEqual(navmesh.NavMesh([a, b], bridge_cost=25).route((2, 2, 0), (2, 10, 0)).bridges, 1)
        r = navmesh.NavMesh([a, b, way(10)], bridge_cost=25).route((2, 2, 0), (2, 10, 0))
        self.assertEqual(r.bridges, 0)


if __name__ == '__main__':
    unittest.main()
