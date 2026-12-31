"""aar.textures_place / textures_build: placement finder and plane composer.

The synthetic tests build an atlas plane with the layout rules measured on the ARM texture archives (tile
lattices, 1 px clamp gutters, x2 stretch of two textures), run it through the reference ETC1 codec to
get the encoder error, and check that the finder recovers every block.  The tests on real data compare
the finder with the owner's ARM Data when PC_ASSETS_TREE and PC_ASSETS_ARM_DATA are set; they skip
otherwise.  No asset bytes live in this file: only counts and thresholds.
"""

import os
import unittest

import _env

try:
    import numpy as np
    import scipy  # noqa: F401
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    from aar import textures_build as bd
    from aar import textures_etc1 as e1
    from aar import textures_oracle as orc
    from aar import textures_place as pl

need_np = unittest.skipUnless(np is not None, 'numpy / scipy not available')


def _image(seed, w, h):
    """A deterministic pseudo-texture: a coarse colour field plus a few hard-edged shapes (RGBA, GS alpha)."""
    rs = np.random.RandomState(seed)
    coarse = rs.randint(20, 235, (h // 8 + 2, w // 8 + 2, 3)).astype(np.uint8)
    img = orc.resize_bilinear(coarse, w + 16, h + 16)[:h, :w].astype(np.int32)
    for _ in range(3):
        x0, y0 = rs.randint(0, w - 4), rs.randint(0, h - 4)
        x1, y1 = min(w, x0 + rs.randint(3, w // 2)), min(h, y0 + rs.randint(3, h // 2))
        img[y0:y1, x0:x1] += rs.randint(-45, 46, 3)
    img += rs.randint(-2, 3, img.shape)
    out = np.zeros((h, w, 4), np.uint8)
    out[:, :, :3] = np.clip(img, 0, 255)
    out[:, :, 3] = 0x80
    return out


def _layout():
    """(image id, size, record) for a 544 x 320 plane; cells abut with a 1 px gutter each side."""
    imgs = {
        'a': _image(1, 64, 64), 'b': _image(2, 64, 32), 'c': _image(3, 32, 64),
        'd': _image(4, 64, 64), 'e': _image(5, 128, 64), 'f': _image(6, 32, 32),
    }
    recs = [
        dict(image='a', x=1, y=1, w=64, h=64, scale=[1, 1], gutter=1),            # 1 x 1
        dict(image='b', x=67, y=1, w=64, h=64, scale=[1, 1], gutter=1),           # 1 x 2 tiles
        dict(image='c', x=133, y=1, w=192, h=192, scale=[2, 1], gutter=1),        # stretched x2 along x, 3 x 3
        dict(image='d', x=327, y=1, w=192, h=64, scale=[1, 1], gutter=1),         # 3 x 1
        dict(image='e', x=1, y=195, w=128, h=64, scale=[1, 1], gutter=1),         # 1 x 1
        dict(image='f', x=131, y=195, w=32, h=32, scale=[1, 1], gutter=1),
    ]
    return imgs, recs


@need_np
class Synthetic(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.imgs, cls.recs = _layout()
        rgb, _ = bd.compose_plane(544, 320, cls.recs, cls.imgs, with_alpha=False)
        cls.plane = e1.decode_etc1(e1.encode_etc1(rgb), 544, 320)          # what the ARM tool's file holds
        cls.rgb = rgb

    def test_compose_layout(self):
        rgb, alpha = bd.compose_plane(544, 320, self.recs, self.imgs)
        a = self.imgs['a']
        self.assertTrue((rgb[1:65, 1:65] == a[:, :, :3]).all())
        # gutter replicates the edge texels (clamp)
        self.assertTrue((rgb[0, 1:65] == a[0, :, :3]).all())
        self.assertTrue((rgb[1:65, 65] == a[:, -1, :3]).all())
        self.assertEqual(int(alpha[1:65, 1:65].min()), 255)                 # PS2 0x80 -> 255
        self.assertEqual(int(alpha[300:, 300:].max()), 0)                   # empty plane area
        # tiling: block 'd' is three copies side by side
        d = self.imgs['d'][:, :, :3]
        self.assertTrue((rgb[1:65, 327 + 64:327 + 128] == d).all())

    def test_stretch_block(self):
        c = self.imgs['c']
        blk = bd.block_pixels(c, self.recs[2])
        self.assertEqual(blk.shape, (192, 192, 4))
        tile = orc.resize_bilinear(bd.tx.to_rgba8(c), 64, 64)
        self.assertTrue((blk[:64, 64:128] == tile).all())

    def test_finder_recovers_blocks(self):
        pm = orc.PlaneMatcher([self.plane])
        for rec in self.recs:
            im = self.imgs[rec['image']][:, :, :3]
            bl = pl.find_blocks(pm, im)
            self.assertTrue(bl, rec['image'])
            hit = [b for b in bl if (b['x'], b['y'], b['w'], b['h']) == (rec['x'], rec['y'], rec['w'], rec['h'])]
            self.assertTrue(hit, '%s: found %s' % (rec['image'], [(b['x'], b['y'], b['w'], b['h']) for b in bl]))
            b = hit[0]
            self.assertEqual(pl.classify(b), 'confirmed')
            self.assertEqual((b['sx'], b['sy']), tuple(rec['scale']))
            self.assertLess(b['rms'], 14.0)

    def test_place_images_end_to_end(self):
        planes = [dict(rgb=self.plane, alpha=None, w=544, h=320, fourcc=b'ETC1', entry='synthetic')]
        images = [dict(id=k, rgba=v, refs=[('syn', i)]) for i, (k, v) in enumerate(sorted(self.imgs.items()))]
        recs, unplaced = pl.place_images(planes, images)
        self.assertEqual(unplaced, [])
        self.assertEqual(len(recs), len(self.recs))
        got = {r['image']: (r['x'], r['y'], r['w'], r['h']) for r in recs}
        for rec in self.recs:
            self.assertEqual(got[rec['image']], (rec['x'], rec['y'], rec['w'], rec['h']))
        # composing from the recovered placements reproduces the plane within the ETC1 error
        out, _ = bd.compose_plane(544, 320, recs, {k: v for k, v in zip([i['id'] for i in images], [i['rgba'] for i in images])},
                                  with_alpha=False)
        st = bd.verify_plane(out, None, self.plane, None, recs)
        self.assertLess(st['rms_rgb'], 14.0)
        self.assertLess(st['uncovered_nonblack'], 400)        # ETC1 ringing of blocks straddling the cell edges

    def test_atx_container(self):
        rgb = np.full((8, 16, 3), 90, np.uint8)
        for fourcc in ('ETC1', 'EC1A'):
            payload = e1.encode_etc1(rgb) if fourcc == 'ETC1' else e1.encode_ec1a(rgb, np.full((8, 16), 255, np.uint8))
            saved = bd._lib
            bd._lib = lambda: (None, None)                # the self-contained writer, not module A's
            try:
                raw = bd.build_atx(16, 8, payload, fourcc)
            finally:
                bd._lib = saved
            self.assertEqual(len(raw), 56 + len(payload))
            img = orc.decode_alig(raw, orc.altx_image_offset(raw))
            self.assertEqual((img['fourcc'], img['w'], img['h']), (fourcc.encode(), 16, 8))
            self.assertLessEqual(int(np.abs(img['rgb'].astype(int) - 90).max()), 3)
            self.assertEqual(orc.parse_altx_children(raw)[0]['bounds'], [])

    def test_equivalence_rule(self):
        good = dict(rms_rgb=4.0, frac_within_tol=0.95, uncovered_nonblack=10, cell_texels=1000)
        self.assertEqual(bd.equivalence(good), 'equivalent')
        self.assertEqual(bd.equivalence(dict(good, rms_rgb=12.0)), 'differing')
        self.assertEqual(bd.equivalence(dict(good, frac_within_tol=0.5)), 'differing')
        self.assertEqual(bd.equivalence(dict(good, uncovered_nonblack=500)), 'differing')

    def test_residual_crop_and_flat(self):
        imgs = dict(self.imgs)
        flat = np.zeros((8, 8, 4), np.uint8)
        flat[:, :, :3] = (200, 100, 50)
        flat[:, :, 3] = 0x80
        imgs['g'] = flat
        recs = list(self.recs) + [
            dict(image='a', x=7, y=270, w=40, h=40, scale=[1, 1], gutter=1, src_rect=[10, 20, 50, 60]),   # a crop of 'a'
            dict(image='g', x=100, y=270, w=48, h=32, scale=[1, 1], gutter=1),                             # flat 6 x 4 tiles
        ]
        rgb, _ = bd.compose_plane(544, 320, recs, imgs, with_alpha=False)
        plane = e1.decode_etc1(e1.encode_etc1(rgb), 544, 320)
        known = [dict(r, plane=0) for r in self.recs]
        cand = [dict(id=k, rgba=v, refs=[('syn', i)]) for i, (k, v) in enumerate(sorted(imgs.items()))]
        new = pl.explain_residual(plane, None, known, cand)
        by_img = {r['image']: r for r in new}
        self.assertIn('a', by_img)
        c = by_img['a']
        self.assertLessEqual(abs(c['x'] - 7) + abs(c['y'] - 270), 2)
        self.assertLessEqual(abs(c['w'] - 40) + abs(c['h'] - 40), 3)
        self.assertEqual(c['status'], 'crop')
        self.assertLessEqual(abs(c['src_rect'][0] - 10) + abs(c['src_rect'][1] - 20), 3)
        self.assertIn('g', by_img)
        f = by_img['g']
        self.assertEqual(f['status'], 'flat')
        self.assertLessEqual(abs(f['x'] - 100) + abs(f['y'] - 270), 2)
        self.assertLessEqual(abs(f['w'] - 48) + abs(f['h'] - 32), 3)

    def test_tile_phase_of_extended_block(self):
        # a block whose lattice is extended by a partial tile at the left / top starts INSIDE the tile: the
        # finder records the phase in src_rect, and fix_block_phases repairs maps made without it
        rs = np.random.RandomState(11)
        img = np.zeros((64, 64, 4), np.uint8)             # low contrast: ETC1 keeps the partial-tile lines within the thresholds
        smooth = orc.resize_bilinear(rs.randint(90, 170, (9, 9, 3)).astype(np.uint8), 72, 72)[:64, :64].astype(np.int32)
        img[:, :, :3] = np.clip(smooth + rs.randint(-12, 13, (64, 64, 3)), 0, 255)    # no two lines alike, except a gutter pair
        img[:, :, 3] = 0x80
        rec = dict(image='p', x=1, y=1, w=148, h=76, scale=[1, 1], gutter=1, src_rect=[44, 52, 44 + 148, 52 + 76])
        rgb, _ = bd.compose_plane(160, 96, [rec], {'p': img}, with_alpha=False)
        plane = e1.decode_etc1(e1.encode_etc1(rgb), 160, 96)
        self.assertTrue((rgb[1:77, 1:149] == bd.block_pixels(img, rec)[:, :, :3]).all())
        # the finder finds the lattice (20 px / 12 px partial tiles at the top-left) with phase (44, 52)
        pm = orc.PlaneMatcher([plane])
        hit = [b for b in pl.find_blocks(pm, img[:, :, :3]) if (b['x'], b['y'], b['w'], b['h']) == (1, 1, 148, 76)]
        self.assertTrue(hit)
        self.assertEqual(tuple(hit[0]['phase']), (44, 52))
        # a map written without the phase is repaired
        old = dict(rec, plane=0, tile_w=64, tile_h=64, status='confirmed', src_rect=[0, 0, 148, 76])
        n = pl.fix_block_phases([dict(rgb=plane)], [old], {'p': img})
        self.assertEqual(n, 1)
        self.assertEqual(old['src_rect'], [44, 52, 44 + 148, 52 + 76])
        # already correct records are left alone
        again = pl.fix_block_phases([dict(rgb=plane)], [old], {'p': img})
        self.assertEqual(again, 0)
        # two partial tiles that add up to one tile: a whole-tile extent (2 x 1 tiles) with phase (44, 0)
        rec2 = dict(image='p', x=1, y=1, w=128, h=64, scale=[1, 1], gutter=1, src_rect=[44, 0, 44 + 128, 64])
        rgb2, _ = bd.compose_plane(160, 96, [rec2], {'p': img}, with_alpha=False)
        plane2 = e1.decode_etc1(e1.encode_etc1(rgb2), 160, 96)
        old2 = dict(rec2, plane=0, tile_w=64, tile_h=64, status='confirmed', src_rect=[0, 0, 128, 64])
        self.assertEqual(pl.fix_block_phases([dict(rgb=plane2)], [old2], {'p': img}), 1)
        self.assertEqual(old2['src_rect'], [44, 0, 44 + 128, 64])

    def test_overlap_resolution(self):
        a = dict(image='a', plane=0, x=1, y=1, w=64, h=64, status='confirmed', match_rms=3.0)
        b = dict(image='b', plane=0, x=30, y=30, w=64, h=64, status='probable', match_rms=1.0)
        c = dict(image='c', plane=0, x=67, y=1, w=64, h=64, status='probable', match_rms=9.0)    # abuts a's gutter
        keep = pl.resolve_overlaps([a, b, c])
        self.assertEqual([r['image'] for r in keep], ['a', 'c'])


@need_np
@_env.need_tree
@_env.need_arm
class RealData(unittest.TestCase):
    def test_car_atlas_chu02_2(self):
        src = pl.car_sources(_env.TREE, 'Chu02_2', False)
        d = pl.place_archive(_env.ARM_DATA, 'Chu02_2TexD.aar', src)
        placed = {t['image'] for t in d['textures']}
        self.assertGreaterEqual(len(placed), 45)                            # 50 textures, 2 flat, 1 crop-only
        self.assertEqual({tuple(t['scale']) for t in d['textures']} - {(1, 1)}, {(2, 1), (1, 2)})
        planes = orc.read_arm_textures(os.path.join(_env.ARM_DATA, 'Chu02_2TexD.aar'))
        images = {im['id']: im['rgba'] for im in pl.collect_images(src)}
        rgb, al = bd.compose_plane(planes[0]['w'], planes[0]['h'], d['textures'], images, with_alpha=True)
        st = bd.verify_plane(rgb, al, planes[0]['rgb'], planes[0]['alpha'], d['textures'])
        self.assertLess(st['rms_rgb'], 8.0)
        self.assertGreater(st['frac_within_tol'], 0.9)

    def test_car_entry_rule(self):
        self.assertEqual(bd.car_entry(_env.TREE, 'Chu02_2TexD.aar'), ('Chu02_2_D.atx', 0x40600000))
        self.assertEqual(bd.car_entry(_env.TREE, 'Chu02_2TexN.aar'), ('Chu02_2_N.atx', 0x40600000))
        self.assertEqual(bd.car_entry(_env.TREE, 'Yam46_2TexN.aar'), ('Yam46_2_N.atx', 0x4060b800))

    def test_atx_header_equals_arm(self):
        for arch in ('Chu02_2TexD.aar', 'YamanoteATextureD1.aar'):
            d, ents = orc.read_alar(os.path.join(_env.ARM_DATA, arch))
            b = orc.alar_entry(d, ents[0])
            a = orc.parse_alig(b, orc.altx_image_offset(b))
            saved = bd._lib
            bd._lib = lambda: (None, None)
            try:
                mine = bd.build_atx(a['w'], a['h'], b[56:], a['fourcc'].decode())
            finally:
                bd._lib = saved
            self.assertEqual(mine, b)

    def test_bg_singles(self):
        d = pl.place_singles(_env.ARM_DATA, 'BGTexture.aar', pl.bg_sources(_env.TREE))
        names = {d['planes'][t['plane']]['entry'] for t in d['textures']}
        self.assertTrue({'bg_noon_1.atx', 'bg_noon_2.atx', 'bg_morning_1.atx', 'kao.atx', 'BILD01A.atx'} <= names)
        self.assertIn('BILD01B.atx', {u['entry'] for u in d['arm_only']})


if __name__ == '__main__':
    unittest.main()
