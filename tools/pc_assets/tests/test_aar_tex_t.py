"""Module T (ARM-baked textures): masked index, second residual pass, pixel-source records, record merge.

Synthetic planes only (no asset bytes): a deterministic pseudo-texture is laid out the way the ARM atlases lay blocks out
(abutting cells, 1 px clamp gutters, crops of one image next to each other) and the finders must recover them.
"""

import unittest

import _env

try:
    import numpy as np
    import scipy  # noqa: F401
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    from aar import textures_build as bd
    from aar import textures_oracle as orc
    from aar import textures_place as pl
    from aar import textures_variant as tv

need_np = unittest.skipUnless(np is not None, 'numpy / scipy not available')


def _image(seed, w, h):
    rs = np.random.RandomState(seed)
    coarse = rs.randint(20, 235, (h // 8 + 2, w // 8 + 2, 3)).astype(np.uint8)
    img = orc.resize_bilinear(coarse, w + 16, h + 16)[:h, :w].astype(np.int32)
    for _ in range(4):
        x0, y0 = rs.randint(0, w - 4), rs.randint(0, h - 4)
        x1, y1 = min(w, x0 + rs.randint(3, w // 2)), min(h, y0 + rs.randint(3, h // 2))
        img[y0:y1, x0:x1] += rs.randint(-45, 46, 3)
    out = np.zeros((h, w, 4), np.uint8)
    out[:, :, :3] = np.clip(img, 0, 255)
    out[:, :, 3] = 0x80
    return out


def _rec(image, x, y, w, h, tile, u0=0, v0=0, **kw):
    r = dict(image=image, pc_source='s', pc_index=0, plane=0, x=x, y=y, w=w, h=h, tile_w=tile[0], tile_h=tile[1], scale=[1, 1],
             gutter=1, status='confirmed', match_rms=0.0, src_rect=[u0, v0, u0 + w, v0 + h])
    r.update(kw)
    return r


@need_np
class MaskedMatcher(unittest.TestCase):
    def test_dark_template_in_a_crowded_plane(self):
        # a dark low-contrast image in a plane that is full of near-identical dark blocks: the plain index returns the 24 nearest
        # (all of them dark noise) and misses the true block, the masked index holds the unexplained blocks only
        rs = np.random.RandomState(3)
        plane = np.clip(rs.normal(8, 1.5, (256, 256, 3)), 0, 255).astype(np.uint8)
        img = _image(7, 32, 32)
        dark = (img[:, :, :3] // 8).astype(np.uint8)
        plane[100:132, 60:92] = dark
        valid = np.ones((256, 256), bool)
        valid[:, :40] = False                                   # a covered strip
        m = orc.MaskedPlaneMatcher([plane], [valid], min_level=0)
        res = m.find(dark, thr=6.0)
        self.assertTrue(res and abs(res[0][2] - 60) <= 4 and abs(res[0][3] - 100) <= 4, res[:2])


@need_np
class Gaps(unittest.TestCase):
    def test_gap_between_two_crops_of_one_image(self):
        T = _image(11, 64, 64)
        recs = [_rec('t', 1, 1, 40, 64, (64, 64), 0, 0), _rec('t', 80, 1, 30, 64, (64, 64), 50, 0)]
        plane = np.zeros((70, 130, 3), np.uint8)
        # the plane holds the periodic image with a different phase on every block; the gap x = 43 .. 78 is texels 43 .. 77 of the tile
        for r in recs:
            blk = bd.block_pixels(T, r)
            plane[1:65, r['x']:r['x'] + r['w']] = blk[:, :, :3]
        gap = np.tile(T[:, :, :3], (1, 2, 1))[:, 43:78]
        plane[1:65, 43:78] = gap
        imgs = [dict(id='t', rgba=T, refs=[('s', 0)])]
        new = pl.explain_gaps(plane, None, recs, imgs, thr=8.0, psizes=(24, 16, 8))
        self.assertTrue(new, 'the gap was not explained')
        covered = bd.cell_mask(130, 70, recs + new)
        self.assertGreater(covered[1:65, 43:78].mean(), 0.9)
        r = new[0]
        self.assertEqual(r['image'], 't')
        # the recorded phase reproduces the plane
        rgb = bd.block_pixels(T, r)[:, :, :3]
        d = rgb.astype(float) - plane[r['y']:r['y'] + r['h'], r['x']:r['x'] + r['w']].astype(float)
        self.assertLess(np.abs(d).mean(), 2.0)


@need_np
class PixelSource(unittest.TestCase):
    def test_compose_uses_pixels_image(self):
        a, b = _image(1, 16, 16), _image(2, 16, 16)
        rec = _rec('a', 1, 1, 16, 16, (16, 16), pixels_image='b', pixels_source='x#0')
        rgb, _al = bd.compose_plane(18, 18, [rec], {'a': a, 'b': b}, with_alpha=False)
        self.assertTrue((rgb[1:17, 1:17] == b[:, :, :3]).all())
        rgb, _al = bd.compose_plane(18, 18, [dict(rec, pixels_image=None)], {'a': a, 'b': b}, with_alpha=False)
        self.assertTrue((rgb[1:17, 1:17] == a[:, :, :3]).all())

    def test_with_extra_images_loads_only_missing(self):
        a = _image(1, 16, 16)
        recs = [_rec('a', 0, 0, 16, 16, (16, 16), pixels_image='a', pixels_source='nowhere#0')]
        images = {'a': a}
        self.assertIs(bd.with_extra_images('/nonexistent', recs, images), images)       # nothing missing: no file is read


@need_np
class AliasAndGenerated(unittest.TestCase):
    def test_alias_records_do_not_paint(self):
        a, b = _image(1, 16, 16), _image(2, 16, 16)
        cover = _rec('a', 1, 1, 16, 16, (16, 16))
        alias = _rec('b', 1, 1, 16, 16, (16, 16), status='alias', alias_of='a')
        rgb, _al = bd.compose_plane(18, 18, [alias, cover], {'a': a, 'b': b}, with_alpha=False)
        self.assertTrue((rgb[1:17, 1:17] == a[:, :, :3]).all())
        rgb, _al = bd.compose_plane(18, 18, [cover, alias], {'a': a, 'b': b}, with_alpha=False)
        self.assertTrue((rgb[1:17, 1:17] == a[:, :, :3]).all())            # in either order

    def test_repaint_alias_paints_last(self):
        a, b = _image(1, 16, 16), _image(2, 16, 16)
        cover = _rec('a', 1, 1, 16, 16, (16, 16))
        alias = _rec('b', 1, 1, 16, 16, (16, 16), status='alias', alias_of='a', repaint=True)
        for order in ([alias, cover], [cover, alias]):
            rgb, _al = bd.compose_plane(18, 18, order, {'a': a, 'b': b}, with_alpha=False)
            self.assertTrue((rgb[1:17, 1:17] == b[:, :, :3]).all())

    def test_generated_cells_are_not_arm_cells(self):
        m = bd.cell_mask(40, 40, [_rec('a', 1, 1, 8, 8, (8, 8)), _rec('g', 20, 20, 8, 8, (8, 8), generated=True, status='generated')])
        self.assertTrue(m[1:9, 1:9].all())
        self.assertFalse(m[20:28, 20:28].any())


@need_np
class Merge(unittest.TestCase):
    def test_new_records_never_overlap_accepted_cells(self):
        base = [_rec('a', 10, 10, 20, 20, (20, 20))]
        new = [_rec('b', 31, 10, 10, 20, (10, 20)),         # cell 30..42 touches the base cell 9..31 -> overlap
               _rec('c', 33, 10, 10, 20, (10, 20)),         # free
               _rec('d', 36, 10, 10, 20, (10, 20))]         # overlaps the accepted 'c'
        kept, dropped = tv._merge_records(base, new, {0: (100, 100)})
        self.assertEqual([r['image'] for r in kept], ['c'])
        self.assertEqual(dropped, 2)


if __name__ == '__main__':
    unittest.main()
