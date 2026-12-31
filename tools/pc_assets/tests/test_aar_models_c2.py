"""aar.models_cars / models_geom / models_carnames / models_carfit: the uv exactness rules of the car archives (module C2).

Synthetic tests only (no asset bytes): the rules are checked on constructed inputs; the numbers measured on the owner's data are quoted in
local/research/aar_cars_c2_2026-11-13.md.
"""

import math
import unittest

import _env  # noqa: F401
from aar import models_alms as MA
from aar import models_carnames as N
from aar import models_cars as C
from aar import models_geom as G


class SourceOffsetTest(unittest.TestCase):
    def test_short_decimal(self):
        # authored uv 0.1 is stored as floor(4096 * 0.1) = 409: the source sits 0.6 step above the stored value
        self.assertAlmostEqual(G.short_decimal_offset(409), 0.6, places=6)
        self.assertAlmostEqual(G.short_decimal_offset(204), 0.8, places=6)         # 0.05
        self.assertAlmostEqual(G.short_decimal_offset(163), 0.84, places=6)        # 0.04
        self.assertEqual(G.short_decimal_offset(4096), 0.0)                        # 1.0
        self.assertEqual(G.short_decimal_offset(0), 0.0)
        # no 1 / 2 digit decimal inside [157, 158) / 4096: the middle of the step
        self.assertEqual(G.short_decimal_offset(157), 0.5)

    def test_planar_source(self):
        # a box projection: u = 1 - (z - zmin) / (zmax - zmin); the PS2 value is floor(4096 u)
        zs = [i * 0.37 for i in range(40)]
        pos = [(0.0, 1.0, z) for z in zs]
        lo, hi = min(zs), max(zs)
        src = [(1.0 - (z - lo) / (hi - lo)) * 4096.0 for z in zs]
        raw = [int(math.floor(s + 1e-3)) for s in src]
        fr = G.planar_source_offsets(pos, raw)
        self.assertIsNotNone(fr)
        for s, r, f in zip(src, raw, fr):
            self.assertAlmostEqual(r + f, min(max(s, r), r + 1.0), places=6)
        # not planar: no result
        self.assertIsNone(G.planar_source_offsets(pos, [(i * 977) % 4096 for i in range(40)]))

    def test_unwrap_s16(self):
        self.assertEqual(G.unwrap_s16([-32768, 100]), [32768, 100])
        self.assertEqual(G.unwrap_s16([-32768, -5]), [-32768, -5])


class CarPlacementTest(unittest.TestCase):
    def _pl(self):
        rec = lambda x, y, w, h, tx, st='confirmed': dict(image='a', pc_source='cddata/trm/X.dat', pc_index=tx, plane=0, x=x, y=y, w=w, h=h,
                                                          tile_w=64, tile_h=64, nx=w / 64.0, ny=h / 64.0, scale=[1, 1], gutter=1, flip_v=False,
                                                          status=st, src_rect=[0, 0, w, h])
        return dict(planes=[dict(width=2048, height=256)], images=[dict(id='a', w=64, h=64, refs=['cddata/trm/X.dat#3', 'cddata/trm/X.dat#4'])],
                    textures=[rec(1, 1, 192, 192, 3), rec(300, 1, 64, 64, 3)], unplaced=[])

    def test_blocks_and_choice(self):
        cp = C.CarPlacement(self._pl())
        self.assertEqual(len(cp.cands[3]), 2)
        self.assertEqual(len(cp.cands[4]), 2)             # an index that decodes to the same image uses the image's blocks
        cp.rule = 'largest'
        self.assertEqual(cp.choose(3, 0.0, 0.0, 2.5, 1.0).w, 192)    # needs the lattice
        self.assertEqual(cp.choose(3, 0.0, 0.0, 0.9, 0.9).w, 192)    # largest covering block
        cp.rule = 'smallest'
        self.assertEqual(cp.choose(3, 0.0, 0.0, 0.9, 0.9).w, 64)
        self.assertIsNone(cp.choose(9, 0, 0, 1, 1))

    def test_tx_blocks_listed_first(self):
        pl = self._pl()
        pl['tx_blocks'] = {'3': [1, 0]}
        cp = C.CarPlacement(pl)
        self.assertEqual(cp.choose(3, 0.0, 0.0, 0.5, 0.5).x, 300)     # 'auto': the first listed block of a texture with an explicit list

    def test_uv_formula(self):
        b = C.CarBlock(self._pl()['textures'][1], 2048, 256)
        # u = 0.5 tile, v = 0.25 tile: (300 + 32) / 2048 * 4096, (1 + 16) / 256 * 4096
        self.assertEqual(b.uv(2048, 1024), (664, 272))
        self.assertEqual(b.uv(0, 0, 0.0, 0.0), (600, 16))

    def test_part_const(self):
        pl = self._pl()
        pl['part_const'] = {'2:4': [3]}
        cp = C.CarPlacement(pl)
        self.assertIn((2, 4, 3), cp.part_const)


class NamesTest(unittest.TestCase):
    def test_record_names(self):
        self.assertEqual(N.record_name(1, 1), 'B')
        self.assertEqual(N.record_name(8, 0x804), 'FB0')
        self.assertEqual(N.record_name(8, 0x42), 'FF1')
        self.assertEqual(N.record_name(9, 0x2), 'LF')
        self.assertEqual(N.record_name(7, 0x4), 'MB')
        self.assertIsNone(N.record_name(14, 0x28000))

    def test_spelling(self):
        self.assertEqual(N.apply_spelling('Yam15_1', 0, ['B', 'BN', 'ZZ00']), ['b', 'bn', 'zz00'])
        self.assertEqual(N.apply_spelling('Yam10_4', 2, ['B', 'ZZ01']), ['b', 'z01'])
        self.assertEqual(N.apply_spelling('Chu09_1', 0, ['B', 'BN']), ['B', 'Bn'])
        self.assertEqual(N.apply_spelling('Chu23_1', 0, ['FB0', 'LB']), ['fb00', 'Lb'])
        self.assertEqual(N.apply_spelling('Chu18_1', 6, ['BN']), ['BN'])
        self.assertEqual(N.apply_spelling('Tok11_1', 0, ['B', 'ZZ00']), ['B', 'ZZ00'])


class SignCopyTest(unittest.TestCase):
    def test_retarget_needs_same_triangles(self):
        # a one-triangle mesh: the copy's uv replace the first copy's, geometry is kept
        def res(uvs, verts):
            blk = MA.Block()
            blk.kind, blk.mat = 13, 0
            blk.off, blk.scale = (0.0, 0.0, 0.0), 1.0
            blk.raw_pos = [(0, 0, 0), (32767, 0, 0), (0, 32767, 0)]
            blk.nrm = [(0, 0, 64)] * 3
            blk.uv = uvs
            blk.idx = [0, 1, 2]
            a = MA.Alms()
            a.flags, a.off, a.scale = 1, (0.0, 0.0, 0.0), 1.0
            a.materials, a.tex_ids, a.blocks = [MA.Material.standard(0)], [0x600000], [blk]
            r = C.PartResult()
            r.alms = a
            r.verts = verts
            return r
        pos = [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)]
        ref = res([(1, 1), (2, 2), (3, 3)], [[(p, (0, 0, 64), (i, i)) for i, p in enumerate(pos)]])
        cp = res([(9, 9), (8, 8), (7, 7)], [[(p, (0, 0, 64), (9 - i, 9 - i)) for i, p in enumerate(pos)]])
        out = C.retarget_sign_copy(ref, cp)
        self.assertIsNotNone(out)
        self.assertEqual(out.blocks[0].uv, [(9, 9), (8, 8), (7, 7)])
        self.assertEqual(out.blocks[0].raw_pos, ref.alms.blocks[0].raw_pos)
        self.assertEqual(out.blocks[0].idx, [0, 1, 2])


@_env.need_tree
@_env.need_arm
class RealDataTest(unittest.TestCase):
    """the ARM-only slots and the names on the owner's data (needs the completed placement maps for the uv, the names / ids do not)"""

    def setUp(self):
        import os
        self.pl = os.environ.get('PC_ASSETS_AAR_PLACEMENT')
        try:
            from aar import libaar
        except ImportError:
            self.skipTest('aar.libaar not available')
        if not self.pl or not os.path.isdir(self.pl):
            self.skipTest('placement maps (PC_ASSETS_AAR_PLACEMENT) not available')
        self.libaar = libaar

    def _check(self, name):
        import os
        from aar import models
        names = models.car_names(_env.TREE)
        data = C.build_car_archive(_env.TREE, name, names.index(name), models.placement_uvmaps(os.path.join(self.pl, name + 'TexD.json')))
        with open(os.path.join(_env.ARM_DATA, name + '.aar'), 'rb') as f:
            return models.verify_car_archive(data, f.read(), self.libaar)

    def test_chu29_1b_borrowed_slots(self):
        t = self._check('Chu29_1b')
        self.assertEqual(t['entries mine'], t['entries arm'])
        self.assertEqual(t['ids identical'], 1)
        self.assertEqual(t['directory order identical'], 1)
        self.assertEqual(t['names equal'], t['entries arm'])

    def test_tok06_3_split_part(self):
        t = self._check('Tok06_3')
        self.assertEqual(t['entries mine'], t['entries arm'])
        self.assertEqual(t['ids identical'], 1)
        self.assertEqual(t['names equal'], t['entries arm'])
        self.assertEqual(t['aod identical'], t['aod'])           # incl. the 160 byte multi-node definition of S00_B

    def test_spelled_names(self):
        for name in ('Yam15_1', 'Chu13_1', 'Chu23_1', 'Chu26_1'):
            t = self._check(name)
            self.assertEqual(t['names equal'], t['entries arm'], name)


if __name__ == '__main__':
    unittest.main()
