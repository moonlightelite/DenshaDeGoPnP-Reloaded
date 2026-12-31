"""aar.layout_pc (the atlas layout from the PC data alone), aar.textures_ui, the sky grade and the driver switches (module P).

Synthetic data only, except the tests marked need_tree (they read the owner's extracted PC tree, hashes / structure only, no asset bytes)."""

import json
import os
import tempfile
import unittest

import _env

try:
    import numpy as np
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    from aar import layout_pc as L
    from aar import libpack
    from aar import textures_special as sp
    from aar import textures_ui as ui

need_np = unittest.skipUnless(np is not None, 'numpy not available')


@need_np
class LatticeRule(unittest.TestCase):
    def test_ceil_of_the_folded_extent_in_exact_units(self):
        self.assertEqual(L.lattice(64, 64, 4096, 4096, {125}), (64, 64, 1, 1, [1, 1]))
        self.assertEqual(L.lattice(64, 64, 4097, 4096, {125}), (64, 64, 2, 1, [1, 1]))      # 1 / 4096 of a tile more than one tile: two tiles
        self.assertEqual(L.lattice(32, 16, 2 * 4096, 3 * 4096 - 1, {117}), (32, 16, 2, 3, [1, 1]))
        self.assertEqual(L.lattice(8, 8, 0, 0, set()), (8, 8, 1, 1, [1, 1]))                # no geometry: one tile

    def test_alpha_blended_unfogged_textures_are_a_3x3_lattice_of_64(self):
        self.assertEqual(L.lattice(64, 64, 4096, 4096, {93}), (64, 64, 3, 3, [1, 1]))      # Gouraud PRIM 93
        self.assertEqual(L.lattice(64, 64, 4096, 4096, {85}), (64, 64, 1, 1, [1, 1]))      # PRIM 85, 64 x 64: a single tile
        self.assertEqual(L.lattice(32, 64, 4096, 4096, {85}), (64, 64, 3, 3, [2, 1]))      # non-square: stretched x2 along the short side
        self.assertEqual(L.lattice(64, 32, 4096, 4096, {85, 93}), (64, 64, 3, 3, [1, 2]))
        self.assertEqual(L.lattice(32, 64, 4096, 4096, {125}), (32, 64, 1, 1, [1, 1]))      # fogged: ordinary texture

    def test_plane_entry_ids_are_synthetic_and_unique(self):
        names = [L.plane_entry('Chuo', k) for k in range(6)]
        self.assertEqual(names[0], ('MergeImage.atx', 0x40200000))
        self.assertEqual(names[2][0], 'MergeImage_002.atx')
        self.assertEqual(len({i for _n, i in names}), 6)
        self.assertEqual(len({L.plane_entry(l, 1)[1] for l in L.LINE_ID_PREFIX}), len(L.LINE_ID_PREFIX))

    def test_pad_planes_and_apply_ids(self):
        lay = {'ChuoTextureD0.aar': dict(planes=[dict(entry='MergeImage.atx', entry_id=0, entry_id_full=0x40200000, height=40)], textures=[], images=[])}
        L.pad_planes(lay, 'Chuo', 'D', 3)
        self.assertEqual(sorted(lay), ['ChuoTextureD0.aar', 'ChuoTextureD1.aar', 'ChuoTextureD2.aar'])
        self.assertTrue(lay['ChuoTextureD2.aar']['stand_in'])
        self.assertEqual(lay['ChuoTextureD2.aar']['planes'][0]['height'], 8)
        L.apply_plane_ids(lay, {'ChuoTextureD1.aar': ['MergeImage_001.atx', 0x40201a18]})
        self.assertEqual(lay['ChuoTextureD1.aar']['planes'][0]['entry_id'], 0x201a18)
        self.assertEqual(lay['ChuoTextureD2.aar']['planes'][0]['entry_id_full'], L.plane_entry('Chuo', 2)[1])      # not in the table: synthetic

    def test_old_osaka_stand_in_merges_the_six_planes(self):
        lay = {}
        for k in range(6):
            lay['OsakaTextureD%d.aar' % k] = dict(planes=[dict(entry='MergeImage.atx', entry_id_full=0x40300000 + k)],
                                                  textures=[dict(x=1, y=1, plane=0, image='i%d' % k)], images=[dict(id='i%d' % k)])
        m = L.old_osaka_stand_in(lay)
        self.assertEqual(len(m['planes']), 6)
        self.assertEqual([t['plane'] for t in m['textures']], list(range(6)))


@need_np
class PackerRule(unittest.TestCase):
    def test_bottom_left_maxrects_with_the_hole(self):
        # 66 x 66 blocks fill a row; the second row's items sort by height desc, width desc, key
        items = [(k, 64, 64) for k in range(4)] + [(9, 16, 16)]
        placed, heights = libpack.pack(items, 4 * 66 + 18)
        self.assertEqual([(p.x, p.y) for p in placed[:4]], [(1, 1), (67, 1), (133, 1), (199, 1)])
        self.assertEqual((placed[4].x, placed[4].y), (265, 1))                      # the small one fills the free strip on the right of row 0
        self.assertEqual(heights, [72])                                              # 66 rounded up to a multiple of 8

    def test_equal_sizes_follow_the_key(self):
        placed, _ = libpack.pack([(5, 32, 32), (2, 32, 32), (7, 32, 32)], 200)
        order = sorted(placed, key=lambda p: (p.y, p.x))
        self.assertEqual([p.key for p in order], [2, 5, 7])


@need_np
class UiTables(unittest.TestCase):
    def test_alias_table_of_the_elf(self):
        rec = ui.alias_records()
        self.assertEqual(len([i for i in rec if 0x510001 <= i <= 0x510021]), 32)         # 0x51000e has no replace-table entry
        self.assertEqual(len([i for i in rec if 0x510100 <= i <= 0x510128]), 40)         # 0x510103 neither
        self.assertEqual(rec[0x510001], ('us', 361))
        self.assertEqual(rec[0x510100], ('fj', 257))
        self.assertEqual(rec[0x510108], ('lect', 3))
        self.assertEqual(rec[0x510128], ('us', 322))

    @_env.need_tree
    def test_children_of_the_four_files(self):
        spec = ui.build(_env.TREE)
        self.assertEqual({n: len(s[0]) for n, s in spec.items()}, {'DiaThumb.atx': 33, 'OptionMenu.atx': 41, 'TitleMenu.atx': 2, 'Warning.atx': 8})
        kids = spec['OptionMenu.atx'][0]
        self.assertEqual(sorted(c['id'] for c in kids), list(range(0x510100, 0x510129)))
        w, h = spec['OptionMenu.atx'][2]
        for c in kids:                                                                      # every child inside the sheet
            x, y, bw, bh = c['bounds'][0]
            self.assertTrue(x >= 0 and y >= 0 and x + bw <= w and y + bh <= h, c)


@need_np
class SkyGrade(unittest.TestCase):
    def test_identity_grade_with_the_picture_as_low_resolution_target(self):
        rng = np.random.RandomState(1)
        pc = rng.randint(0, 255, (304, 512, 3)).astype(np.uint8)
        g = dict(gain=np.ones((304, 3)).tolist(), offset=np.zeros((304, 3)).tolist(), low=sp._grid(pc.astype(np.float64), *sp.GRADE_GRID).tolist())
        out = sp.apply_sky_grade(pc, g)
        self.assertEqual(out.shape, pc.shape)
        self.assertLess(np.abs(out.astype(int) - pc.astype(int)).mean(), 1.5)

    def test_row_fit_recovers_an_affine_map(self):
        rng = np.random.RandomState(2)
        p = rng.randint(20, 200, (40, 64, 3)).astype(np.float64)
        a = p * 0.5 + 30
        g, o = sp._row_fit(p, a, smooth=2, ridge=0.0)
        self.assertTrue(np.allclose(g, 0.5, atol=0.02) and np.allclose(o, 30, atol=2))


@need_np
class ArmMetadata(unittest.TestCase):
    def test_plane_ids_are_read_from_the_directory_of_a_synthetic_archive(self):
        from aar import arm_metadata as am
        from aar import libaar
        with tempfile.TemporaryDirectory() as d:
            ent = libaar.AarEntry.from_data(0x40201a18, 'MergeImage_001.atx', b'x' * 40, wrap=False, flags=0x80)
            a = libaar.Aar([ent], whole_allz=False, hi_flag=0)
            with open(os.path.join(d, 'ChuoTextureD1.aar'), 'wb') as f:
                f.write(libaar.build_aar(a))
            with open(os.path.join(d, 'Other.aar'), 'wb') as f:
                f.write(b'not an archive')
            self.assertEqual(am.gen_plane_ids(d), {'ChuoTextureD1.aar': ['MergeImage_001.atx', 0x40201a18]})


@need_np
class DriverSwitches(unittest.TestCase):
    def test_layout_defaults(self):
        import aar_conv
        aar_conv.configure(placement='/x/placement')
        self.assertEqual(aar_conv._CFG['layout'], 'arm')
        aar_conv.configure()
        self.assertEqual(aar_conv._CFG['layout'], 'pc')
        aar_conv.configure(placement='/x', layout='pc')
        self.assertEqual(aar_conv._CFG['layout'], 'pc')
        aar_conv.configure()


@need_np
class CarLayoutOnRealData(unittest.TestCase):
    @_env.need_tree
    def test_a_car_layout_is_a_valid_packing_and_night_follows_day(self):
        day, night = L.car_layout(_env.TREE, 'Tok45_1')
        w = day['planes'][0]['width']
        h = day['planes'][0]['height']
        self.assertEqual((w, h % 8), (2048, 0))
        rects = [(t['x'] - 1, t['y'] - 1, t['w'] + 2, t['h'] + 2) for t in day['textures']]
        for i, a in enumerate(rects):
            self.assertTrue(a[0] >= 0 and a[1] >= 0 and a[0] + a[2] <= w and a[1] + a[3] <= h)
            for b in rects[i + 1:]:
                self.assertFalse(a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3], (a, b))
        self.assertEqual([(t['x'], t['y'], t['w'], t['h']) for t in day['textures']], [(t['x'], t['y'], t['w'], t['h']) for t in night['textures']])
        self.assertEqual(day['planes'][0]['format'], 'EC1A')
        self.assertTrue(all(t['status'] == 'generated' for t in day['textures']))

    @_env.need_tree
    def test_deterministic(self):
        a, _ = L.car_layout(_env.TREE, 'Yam43_1')
        b, _ = L.car_layout(_env.TREE, 'Yam43_1')
        self.assertEqual(json.dumps(a['textures'], sort_keys=True), json.dumps(b['textures'], sort_keys=True))


if __name__ == '__main__':
    unittest.main()
