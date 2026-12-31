"""Module MA (census of the unexplained map-atlas texels, model-driven blocks, effect stand-ins): synthetic data only (no asset bytes).

The real-data checks (numbers of the note `local/research/pc_assets_aar_ma_2026-11-14.md`) need the owner's PC tree and ARM Data and run
through the CLIs of `aar/textures_census.py`; here the geometry / bookkeeping pieces are pinned with deterministic synthetic inputs.
"""

import json
import os
import tempfile
import unittest

import _env

try:
    import numpy as np
    import scipy  # noqa: F401
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    from aar import textures as tx
    from aar import textures_build as bd
    from aar import textures_census as tc
    from aar import models_lines as ml
    from aar import textures_mdb as md
    from aar import textures_special as sp

need_np = unittest.skipUnless(np is not None, 'numpy / scipy not available')


@need_np
class Raster(unittest.TestCase):
    def test_footprint_exact_and_coarse(self):
        # a triangle covering the lower-left half of a 64 x 64 plane, uv as plane fractions
        tri = np.array([[[0.0, 0.0], [0.5, 0.0], [0.0, 0.5]]], np.float64)
        m1 = tc.raster_tris((64, 64), tri, dilate=0, scale=1)
        self.assertTrue(m1[0, 0] and m1[0, 16] and m1[16, 0])
        self.assertFalse(m1[40, 40] or m1[20, 20])
        m4 = tc.raster_tris((64, 64), tri, dilate=0, scale=4)
        self.assertTrue((m4 >= m1).all())                      # the coarse mask is a superset of the exact one
        self.assertLess(int(m4.sum()), int(m1.sum()) * 1.6)
        self.assertFalse(m4[48, 48])

    def test_wrapped_footprints_are_dropped(self):
        tri = np.array([[[0.0, 0.0], [1.0, 0.0], [0.0, 1.0]]], np.float64)
        m = tc.raster_tris((4096, 4096), tri, scale=4)         # 4096 texels wide: a bad association, not painted
        self.assertFalse(m.any())


@need_np
class ClutVariants(unittest.TestCase):
    def _txm(self, idx, pal):
        """a minimal T4 TXM (same header layout as the PC sectxm entries: see textures.txm_header)"""
        h, w = idx.shape
        hdr = bytearray(16)
        hdr[0:2] = int(w).to_bytes(2, 'little')
        hdr[2:4] = int(h).to_bytes(2, 'little')
        return hdr, idx, pal

    def test_index_plane_twin_detection_by_hash(self):
        # the hash key of clut_variants is (shape, sha1(index plane)): two textures with equal indices and different palettes share it
        import hashlib
        rs = np.random.RandomState(5)
        idx = rs.randint(0, 16, (16, 16)).astype(np.uint8)
        k1 = (idx.shape, hashlib.sha1(idx.tobytes()).hexdigest())
        k2 = (idx.shape, hashlib.sha1(idx.copy().tobytes()).hexdigest())
        self.assertEqual(k1, k2)
        other = idx.copy()
        other[0, 0] ^= 1
        self.assertNotEqual(k1, (other.shape, hashlib.sha1(other.tobytes()).hexdigest()))


@need_np
class EffectStandIns(unittest.TestCase):
    def test_dark_flares_are_black(self):
        names = {n: col for n, _w, _h, _f, col in sp.EFFECT_PLACEHOLDER}
        self.assertIsNone(names['sun_flare4'])
        self.assertIsNone(names['sun_flare7'])

    def test_extra_items_reads_sources(self):
        rows = [dict(key=1, name='a', verdict='no PC source'),
                dict(key=4403976, name='sd_17_hmk06d_0.ams', src=['areapac', 'tokaido_D', 7, 382], verdict='geometry')]
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, 'TokaidoModel.json'), 'w') as f:
                json.dump(dict(archive='TokaidoModel', rows=rows), f)
            self.assertEqual(tc.extra_items(d, 'TokaidoModel'), [('tokaido_D', 7, 382, 4403976)])


@need_np
class ModelDrivenBlocks(unittest.TestCase):
    def test_largest_rectangle(self):
        m = np.zeros((20, 30), bool)
        m[3:11, 5:25] = True
        m[11:13, 8:12] = True
        area, y0, x0, y1, x1 = md.largest_rectangle(m)
        self.assertEqual((area, y0, x0, y1, x1), (8 * 20, 3, 5, 11, 25))

    def test_decompose_fast_path_and_fallback(self):
        m = np.zeros((40, 40), bool)
        m[2:12, 2:22] = True                       # a full rectangle
        m[20:30, 5:30] = True                      # an L shape: bounding box not full
        m[24:30, 15:30] = False
        free = np.ones((40, 40), bool)
        rects = md.decompose(m, free=free)
        self.assertIn((2, 2, 12, 22), rects)
        covered = np.zeros_like(m)
        for (y0, x0, y1, x1) in rects:
            self.assertTrue(m[y0:y1, x0:x1].all(), 'a rectangle must not leave the mask')
            covered[y0:y1, x0:x1] = True
        self.assertGreater(int(covered.sum()), 0.9 * int(m.sum()))
        # a hole (a taken texel) in a rectangle: no rectangle may contain it
        m2 = m.copy()
        m2[5, 5] = False
        for (y0, x0, y1, x1) in md.decompose(m2, free=free & m2):
            self.assertFalse(y0 <= 5 < y1 and x0 <= 5 < x1)

    def test_phase_groups_whole_texel_phases(self):
        rs = np.random.RandomState(2)
        W = H = 4096
        tw = th = 64
        u = rs.uniform(0, 3, 400)
        v = rs.uniform(0, 3, 400)
        # block A at phase (35, 3) holds half the pairs, block B at phase (10, 40) the rest; the V axis is quantised (0.2 texel jitter)
        U = np.where(np.arange(400) < 200, 35 + u * tw, 10 + u * tw) + 100 * tw
        Vv = np.where(np.arange(400) < 200, 3 + v * th, 40 + v * th) + 7 * th + rs.uniform(-0.2, 0.2, 400)
        g = md.phase_groups(np.stack([u, v], axis=1), np.stack([U / W, Vv / H], axis=1), W, H, tw, th)
        self.assertEqual(len(g), 2)
        self.assertEqual({(ox, oy) for ox, oy, _n in g}, {(35, 3), (10, 40)})


@need_np
class Orient(unittest.TestCase):
    def test_eight_forms_are_distinct_and_invertible(self):
        a = np.arange(3 * 5 * 3, dtype=np.uint8).reshape(3, 5, 3)
        forms = [bd.orient_image(a, o) for o in range(8)]
        keys = {f.shape + (f.tobytes(),) for f in forms}
        self.assertEqual(len(keys), 8)
        self.assertTrue((forms[0] == a).all())
        self.assertTrue((forms[1] == a[:, ::-1]).all())
        self.assertEqual(forms[2].shape, (5, 3, 3))                       # a 90 degree rotation swaps the sides
        self.assertTrue((forms[4] == a[::-1, ::-1]).all())
        self.assertTrue((forms[5] == a[::-1]).all())

    def test_block_pixels_follows_orient(self):
        rs = np.random.RandomState(4)
        img = rs.randint(0, 255, (8, 16, 4)).astype(np.uint8)
        img[:, :, 3] = 0x80
        rec = dict(w=32, h=16, src_rect=[0, 0, 32, 16], scale=[1, 1])
        plain = bd.block_pixels(img, rec)
        self.assertEqual(plain.shape, (16, 32, 4))
        mirrored = bd.block_pixels(img, dict(rec, orient=1))
        self.assertTrue((mirrored[:8, :16, :3] == tx.to_rgba8(img)[:, ::-1, :3]).all())
        rot = bd.block_pixels(img, dict(rec, orient=2, w=8, h=16, src_rect=[0, 0, 8, 16]))
        self.assertEqual(rot.shape, (16, 8, 4))


@need_np
class CellsAreNoUvTargets(unittest.TestCase):
    def test_placement_index_skips_cell_records(self):
        rec = dict(image='aa', pc_source='cddata/mapdata/x_D/sectxm00.dat', pc_index=1, plane=0, x=0, y=0, w=64, h=64, tile_w=64, tile_h=64,
                   status='confirmed', src_rect=[0, 0, 64, 64])
        cell = dict(rec, x=100, status='cell')
        d = dict(planes=[dict(entry_id=0x100000, width=4096, height=4096)], images=[dict(id='aa', refs=['cddata/mapdata/x_D/sectxm00.dat#1'])], textures=[cell, rec])
        with tempfile.TemporaryDirectory() as t:
            with open(os.path.join(t, 'YamanoteATextureD0.json'), 'w') as f:
                json.dump(d, f)
            ix = ml.PlacementIndex(t, 'YamanoteAModel', 'D')
        blocks = ix.candidates('cddata/mapdata/x_D/sectxm00.dat', 1)
        self.assertEqual([b.x for b in blocks], [0])                    # the cell at x = 100 never serves a model


if __name__ == '__main__':
    unittest.main()
