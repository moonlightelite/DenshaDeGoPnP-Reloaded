"""Module CA (car uv census, partial box-projection offsets, merge of the car gap records).

Synthetic tests always run.  The real-data tests need the extracted PC tree (PC_ASSETS_TREE), the ARM Data (PC_ASSETS_ARM_DATA) and the
completed car placement maps (PC_ASSETS_AAR_PLACEMENT = directory with <Car>TexD.json); they skip without them.  Only counts live here.
"""

import math
import os
import unittest

import _env
from aar import models_carcensus as K
from aar import models_geom as G
from aar import textures_variant as V


class PartialPlanarTest(unittest.TestCase):
    def _group(self, n_planar=40, n_dev=20):
        zs = [i * 0.37 for i in range(n_planar)]
        lo, hi = min(zs), max(zs)
        pos = [(0.0, 1.0, z) for z in zs]
        src = [(1.0 - (z - lo) / (hi - lo)) * 4096.0 for z in zs]
        raw = [int(math.floor(s + 1e-3)) for s in src]
        # deviants: vertices of an element with its own projection: inside the part's box, but a few units off
        for i in range(n_dev):
            z = lo + (hi - lo) * (i + 0.5) / n_dev
            s = (1.0 - (z - lo) / (hi - lo)) * 4096.0
            pos.append((0.0, 1.0, z))
            raw.append(int(s) + 7)
        return pos, raw, src

    def test_whole_group_rule_unchanged(self):
        pos, raw, src = self._group()
        # 2 / 3 of the vertices fit: below the 99 % of the whole-group rule, so no offsets without `partial`
        self.assertIsNone(G.planar_source_offsets(pos, raw))

    def test_partial_gives_offsets_for_matching_vertices_only(self):
        pos, raw, src = self._group()
        fr = G.planar_source_offsets(pos, raw, partial=0.5)
        self.assertIsNotNone(fr)
        self.assertEqual(len(fr), len(raw))
        for i in range(40):
            self.assertIsNotNone(fr[i])
            self.assertAlmostEqual(raw[i] + fr[i], min(max(src[i], raw[i]), raw[i] + 1.0), places=6)
        for i in range(40, 60):
            self.assertIsNone(fr[i])

    def test_partial_threshold(self):
        pos, raw, src = self._group(n_planar=12, n_dev=48)      # 20 % fit: below the threshold
        self.assertIsNone(G.planar_source_offsets(pos, raw, partial=0.5))


class BorrowedBlocksTest(unittest.TestCase):
    def test_image_blocks_and_uv_exc(self):
        from aar import models_cars as C
        rec = lambda x, y, tx, img: dict(image=img, pc_source='cddata/trm/X.dat', pc_index=tx, plane=0, x=x, y=y, w=64, h=64, tile_w=64, tile_h=64, nx=1.0,
                                         ny=1.0, scale=[1, 1], gutter=1, flip_v=False, status='confirmed', src_rect=[0, 0, 64, 64])
        pl = dict(planes=[dict(width=2048, height=256)], images=[dict(id='a', w=64, h=64, refs=['cddata/trm/X.dat#3']), dict(id='b', w=64, h=64, refs=[])],
                  textures=[rec(1, 1, 3, 'a'), rec(100, 1, 9, 'b')], unplaced=[], uv_exc={'0:2': {'5:17': [10, 20]}})
        cp = C.CarPlacement(pl)
        self.assertEqual(sorted(cp.image_blocks), ['a', 'b'])         # an image that no index of this pack names still has its blocks (sibling art)
        self.assertEqual(cp.uv_exc, {(0, 2): {(5, 17): (10, 20)}})


class NightRecordsTest(unittest.TestCase):
    def test_night_variant_records(self):
        from aar import textures_build as bd
        from aar import textures_place as pl
        saved = (bd.ref_image, pl.image_id)
        bd.ref_image = lambda root, ref: ref                      # the decoded picture is replaced by its reference string
        pl.image_id = lambda img: 'id:' + img
        try:
            recs = [dict(pc_index=6, pc_source='cddata/trm/X.dat', image='a', x=1, y=1),
                    dict(pc_index=3, pc_source='cddata/trm/X.dat', image='b', x=9, y=1, pixels_image='b', pixels_source='cddata/trm/Y.dat#5'),
                    dict(pc_index=7, pc_source='cddata/trm/X.dat', image='c', x=9, y=9)]
            maps = {'Y': {5: 4}}
            out = V.night_variant_records('PC', 'X', recs, {6: 5}, maps)
        finally:
            bd.ref_image, pl.image_id = saved
        self.assertEqual(len(out), 2)                                # texture 7 has no night counterpart: dropped
        self.assertEqual((out[0]['pc_index'], out[0]['pixels_source'], out[0]['pixels_image']), (5, 'cddata/trm2/X.dat#5', 'id:cddata/trm2/X.dat#5'))
        self.assertEqual(out[1]['pixels_source'], 'cddata/trm2/Y.dat#4')       # another section's picture: ITS night directory order


class LiveryTest(unittest.TestCase):
    def test_line_lut_and_blank(self):
        import numpy as np
        from aar import textures_build as bd
        from aar import textures_livery as LV
        # an 8 x 4 tile: rows 0-1 grey 187, rows 2-3 blue; the ARM repaints grey -> navy in rows 1 only and blue -> orange everywhere
        tile = np.zeros((4, 8, 4), np.uint8)
        tile[:, :, 3] = 255
        tile[:2, :, :3] = (187, 187, 187)
        tile[2:, :, :3] = (21, 84, 191)
        arm = tile[:, :, :3].copy()
        arm[1, :, :] = (43, 51, 68)
        arm[2:, :, :] = (200, 120, 40)
        lut, before, after = LV.fit_line_lut(tile, arm, 0, 0, 8, 4)
        self.assertEqual(sorted(lut), ['1', '2', '3'])               # row 0 is the identity: no entry
        self.assertGreater(before, 50.0)
        self.assertLess(after, 1.0)
        img = bd.apply_line_lut(tile, lut)
        self.assertEqual(tuple(img[1, 0, :3]), (43, 51, 68))
        self.assertEqual(tuple(img[0, 0, :3]), (187, 187, 187))
        self.assertEqual(tuple(img[3, 5, :3]), (200, 120, 40))
        self.assertEqual(img[1, 0, 3], 255)                           # alpha kept
        self.assertEqual(tuple(tile[1, 0, :3]), (187, 187, 187))     # the PC tile is not modified
        # the builder: the record's table / blank flag
        rec = dict(w=16, h=4, src_rect=[0, 0, 16, 4], scale=[1, 1], line_lut=lut)
        blk = bd.block_pixels(tile, rec)
        self.assertEqual(blk.shape, (4, 16, 4))
        self.assertEqual(tuple(blk[1, 9, :3]), (43, 51, 68))        # the lattice repeats the recoloured tile
        rec_blank = dict(w=16, h=4, blank=True)
        self.assertEqual(bd.block_pixels(tile, rec_blank).shape, (4, 16, 4))
        self.assertEqual(int(bd.block_pixels(tile, rec_blank).max()), 0)


class RemapTest(unittest.TestCase):
    def test_tx_blocks_shift(self):
        d = {'tx_blocks': {'3': [0, 2], '9': [1]}, 'tx_flags': {'3': {'const_polygons': 2}}, 'part_const': {'0:4': [3]}}
        V.remap_record_indices(d, 5)
        self.assertEqual(d['tx_blocks'], {'3': [5, 7], '9': [6]})
        self.assertEqual(d['tx_flags'], {'3': {'const_polygons': 2}})
        self.assertEqual(d['part_const'], {'0:4': [3]})
        e = {'textures': []}
        V.remap_record_indices(e, 3)          # a map without the completion keys is left alone
        self.assertEqual(e, {'textures': []})


def _row(raw, arm, pred, blk=(100, 1, 64, 64, 64, 64, 0, 0, 2048, 256), const=False, ku=0, kv=0, tx=3):
    return dict(key=1, poly=0, inst=0, tx=tx, raw=raw, arm=arm, pred=pred, blk=blk, const=const, ku=ku, kv=kv)


class _CP(object):
    cands = {}


class ClassifyTest(unittest.TestCase):
    def test_exact_and_simple_reasons(self):
        self.assertIsNone(K.classify_polygon([_row((0, 0), (200, 3), (200, 3))], _CP()))
        self.assertEqual(K.classify_polygon([_row((0, 0), (200, 3), (200, 4))], _CP()), 'rounding')
        self.assertEqual(K.classify_polygon([_row((0, 0), (200, 3), (0, 0), blk=None)], _CP()), 'unplaced')
        self.assertEqual(K.classify_polygon([_row((0, 0), (200, 3), (0, 0), const=True)], _CP()), 'const')

    def test_fold_and_snap(self):
        # every vertex one 64 texel tile (= 128 atlas units on a 2048 wide plane) to the right in u, v right: the lost integer part
        rs = [_row((0, 100), (328, 20), (200, 20)), _row((2048, 100), (392, 20), (264, 20))]
        self.assertEqual(K.classify_polygon(rs, _CP()), 'fold')
        # one vertex at an exact integer is far off, the others are exact: a snapped source value
        rs = [_row((100, 100), (200, 20), (200, 20)), _row((4096, 4096), (390, 20), (400, 30))]
        self.assertEqual(K.classify_polygon(rs, _CP()), 'snap')


PC = _env.TREE
PLD = os.environ.get('PC_ASSETS_AAR_PLACEMENT')
need_data = unittest.skipUnless(_env.TREE and _env.ARM_DATA and PLD and os.path.exists(os.path.join(PLD or '', 'Chu02_2TexD.json')),
                                'PC tree / ARM Data / completed car placement maps not available')


@need_data
class RealDataTest(unittest.TestCase):
    def test_census_chu02_2(self):
        res = K.census(PC, _env.ARM_DATA, ['Chu02_2'], PLD)
        self.assertEqual(res['parts'], 44)
        # the census agrees with models.verify_car_archive (36 of 44 parts uv exact on the C2 maps): within a few parts
        self.assertGreaterEqual(res['exact_parts'], 33)
        self.assertLessEqual(res['exact_parts'], 40)
        tot = sum(r['parts'] for r in res['reasons'].values())
        self.assertGreaterEqual(tot, res['parts'] - res['exact_parts'])


if __name__ == '__main__':
    unittest.main()
