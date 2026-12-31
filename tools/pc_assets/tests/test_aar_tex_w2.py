"""aar.textures_ids / textures_all / the ui child tables / the Effect image ids (synthetic data only, no assets; the comparisons with the
owner's ARM Data run only when PC_ASSETS_ARM_DATA is set)."""

import os
import tempfile
import unittest

import _env

try:
    import numpy as np
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    import allz
    from aar import libaar
    from aar import textures_all as ta
    from aar import textures_build as bd
    from aar import textures_ids as ids
    from aar import textures_oracle as orc
    from aar import textures_placeholder as ph
    from aar import textures_special as sp

need_np = unittest.skipUnless(np is not None, 'numpy not available')


@need_np
class Ids(unittest.TestCase):
    def test_map_names_and_ids_come_from_the_placement(self):
        self.assertEqual(ids.split_map_name('ChuoTextureN3.aar'), ('Chuo', 'N', 3))
        self.assertIsNone(ids.split_map_name('OsakaTextureD.aar'))
        self.assertIsNone(ids.split_map_name('Chu02_2TexD.aar'))
        self.assertEqual(ids.plane_entry_name(0), 'MergeImage.atx')
        self.assertEqual(ids.plane_entry_name(2), 'MergeImage_002.atx')
        plac = dict(planes=[dict(entry='MergeImage_001.atx', entry_id_full=0x40123456)])      # synthetic ids
        self.assertEqual(ids.entries_for('', 'ChuoTextureD1.aar', plac), [('MergeImage_001.atx', 0x40123456)])
        old = dict(planes=[dict(entry='MergeImage.atx', entry_id_full=0x40000001), dict(entry='MergeImage_002.atx', entry_id_full=0x40000002)])
        self.assertEqual([n for n, _ in ids.entries_for('', 'OsakaTextureD.aar', old)], ['MergeImage.atx', 'MergeImage_002.atx'])
        with self.assertRaises(ValueError):                                                    # ids are ARM metadata: no placement, no ids
            ids.entries_for('', 'ChuoTextureD1.aar')
        with self.assertRaises(ValueError):
            ids.entries_for('', 'ChuoTextureD1.aar', dict(planes=[dict(entry='MergeImage.atx')]))

    def test_car_entry_rank(self):
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, 'cddata', 'trm'))
            for n in ('Tok01_1', 'Chu02_2', 'Yam39_1'):
                open(os.path.join(d, 'cddata', 'trm', n + '.dat'), 'wb').close()
            self.assertEqual(ids.car_entry(d, 'Tok01_1TexN.aar'), ('Tok01_1_N.atx', 0x40000000 | (0x600000 + 0x200 * 1)))
            self.assertEqual(ids.entries_for(d, 'Chu02_2TexD.aar')[0][1], 0x40600000)

    def test_effect_ids(self):
        self.assertEqual(sp.effect_ids('moon0', 'atx'), 0x40530000)
        self.assertEqual(sp.effect_ids('turnli2', 'atx'), 0x40530015)
        self.assertEqual(sp.effect_ids('sun1', 'atx'), 0x40530006)           # alphabetical: sun, sun1, sun128, sun2
        self.assertEqual(sp.effect_ids('sun128', 'atx'), 0x40530007)
        self.assertEqual(sp.effect_ids('sun_flare1', 'atx'), 0x4053000c)
        self.assertEqual(sp.effect_ids('rain32', 'aig'), 0x42530000)
        self.assertEqual(sp.effect_ids('sun5', 'aig'), 0x425300a0)
        self.assertEqual(sp.effect_ids('sun_flare1', 'aig'), 0x425300c0)       # sun4 keeps its slot (no .aig)
        self.assertEqual(sp.effect_ids('turnli2', 'aig'), 0x42530150)


SYNTH_CHILDREN = {
    'Warning.atx': [dict(id=0x520100 + k, bounds=[(1280 * (k % 3), 720 * (k // 3), 1280, 720)], centers=None, flags=4) for k in range(8)],
    'TitleMenu.atx': [dict(id=0x520000, bounds=[(0, 0, 328, 39)], centers=[(0, -4)], flags=6), dict(id=0x520001, bounds=[(0, 40, 748, 420)], centers=[(0, 0)], flags=6)],
    'OptionMenu.atx': [dict(id=0x510100 + k, bounds=[(75 * (k % 6), 21 * (k // 6), 74, 21)], centers=[(0, 0)], flags=6) for k in range(41)],
    'DiaThumb.atx': [dict(id=0x510001 + k, bounds=[(56 * (k % 9), 40 * (k // 9), 56, 40)], centers=None, flags=4) for k in range(33)],
}


@need_np
class UiTable(unittest.TestCase):
    def test_placeholders_follow_the_descriptor_tables(self):
        files = ph.ui_atx_files(SYNTH_CHILDREN)
        for name, data in files.items():
            raw = allz.decompress(data) if allz.is_allz(data) else data
            kids = orc.parse_altx_children(raw)
            exp = SYNTH_CHILDREN[name]
            self.assertEqual(len(kids), len(exp))
            for k, e in zip(kids, exp):
                self.assertEqual((k['id'], [tuple(b) for b in k['bounds']], k['flags']), (e['id'], e['bounds'], e['flags']))
            img = orc.decode_alig(raw, orc.altx_image_offset(raw))
            self.assertEqual(img['fourcc'], b'BGRA')
            # the children are opaque hatched fields, everything else is transparent
            inside = np.zeros(img['alpha'].shape, bool)
            for e in exp:
                for (bx, by, bw, bh) in e['bounds']:
                    inside[by:by + bh, bx:bx + bw] = True
            self.assertTrue((img['alpha'][inside] == 255).all())
            self.assertTrue((img['alpha'][~inside] == 0).all())

    def test_json_roundtrip_and_fallback(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, 'ui_children.json')
            ph.write_ui_table(SYNTH_CHILDREN, path)
            got = ph.load_ui_children(path)
            self.assertEqual(got, SYNTH_CHILDREN)
            self.assertEqual(ph.load_ui_children(os.path.join(d, 'absent.json')), {})            # no table: one child per file
        one = orc.parse_altx_children(ph.ui_atx(96, 40, wrap=False))
        self.assertEqual(len(one), 1)

    @unittest.skipUnless(os.environ.get('PC_ASSETS_ARM_DATA'), 'needs the ARM Data')
    def test_headers_equal_arm(self):
        arm_dir = os.environ['PC_ASSETS_ARM_DATA']
        for name, data in ph.ui_atx_files(ph.ui_children_from_arm(arm_dir)).items():
            raw = allz.decompress(data) if allz.is_allz(data) else data
            with open(os.path.join(arm_dir, name), 'rb') as f:
                a = f.read()
            self.assertEqual(allz.is_allz(a), allz.is_allz(data))
            a = allz.decompress(a) if allz.is_allz(a) else a
            off = orc.altx_image_offset(a)
            self.assertEqual(raw[:off + 32], a[:off + 32], name)
            self.assertEqual(len(raw), len(a), name)


def _gradient(w, h, seed=0):
    y, x = np.mgrid[0:h, 0:w]
    rgb = np.stack([(x * 3 + seed) % 256, (y * 5 + seed * 7) % 256, ((x + y) * 2) % 256], axis=2).astype(np.uint8)
    return rgb


@need_np
class VerifyLogic(unittest.TestCase):
    def test_verdict_classes(self):
        st = [dict(rms_rgb=4.0, frac_within_tol=0.95, uncovered_frac_cells=0.005)]
        self.assertEqual(ta.verdict(True, False, st), ('texel-equivalent', []))
        self.assertEqual(ta.verdict(True, True, st), ('byte-identical', []))
        bad = [dict(rms_rgb=9.0, frac_within_tol=0.85, uncovered_frac_cells=0.09)]
        cls, why = ta.verdict(True, False, bad)
        self.assertEqual(cls, 'differing')
        self.assertEqual(why, ['rms>8', 'uncovered>2%', 'within<0.9'])
        self.assertIn('container', ta.verdict(False, False, st)[1])

    def test_flat_stats(self):
        h = w = 16
        rgb = np.zeros((h, w, 3), np.uint8)
        rgb[:8, :8] = 90                              # flat grey blocks in the top-left 8x8
        rgb[8:, 8:] = _gradient(8, 8)                 # textured
        arm = rgb.copy()
        arm[0:4, 0:4] = _gradient(4, 4)               # the ARM plane has detail where the composite is flat
        mask = np.ones((h, w), bool)
        nb, nflat, nbad = ta._flat_stats(rgb, arm, mask)
        self.assertEqual((nb, nflat, nbad), (16, 4, 1))

    def test_container_check(self):
        a = dict(entry='x.atx', id=1, w=8, h=8, fourcc=b'ETC1')
        self.assertTrue(ta.container_check([a], [dict(a)]))
        self.assertFalse(ta.container_check([a], [dict(a, id=2)]))
        self.assertFalse(ta.container_check([a], []))

    def test_build_and_verify_roundtrip(self):
        # a one-plane synthetic archive: compose from a placement map, write, verify against itself (the "ARM" copy)
        import json
        img = _gradient(16, 16)
        rgba_gs = np.dstack([img, np.full((16, 16), 0x80, np.uint8)])        # PS2 alpha 0x80 = opaque
        placement = dict(archive='ChuoTextureD9.aar', planes=[dict(entry='MergeImage.atx', index=0, width=64, height=32, format='ETC1')],
                         textures=[dict(image='a', plane=0, x=9, y=5, w=32, h=16, tile_w=16, tile_h=16, nx=2, ny=1, gutter=1,
                                        src_rect=[0, 0, 32, 16], status='confirmed', scale=[1, 1])])
        data = bd.build_texture_archive('', 'ChuoTextureD9.aar', placement, {'a': rgba_gs}, [('MergeImage.atx', 0x40200000)], 'fast')
        with tempfile.TemporaryDirectory() as d:
            p1, p2 = os.path.join(d, 'mine.aar'), os.path.join(d, 'arm.aar')
            for p in (p1, p2):
                with open(p, 'wb') as f:
                    f.write(data)
            row = ta.verify_archive(p1, p2, placement)
            self.assertTrue(row['identical'] and row['container_ok'])
            self.assertEqual(row['class'], 'byte-identical')
            st = row['planes'][0]
            self.assertAlmostEqual(st['rms_rgb'], 0.0)
            self.assertEqual(st['pc_flat_arm_not_flat'], 0)
            # decoding what we wrote reproduces the pasted block up to the ETC1 error
            planes = orc.read_arm_textures(p1)
            comp, _ = bd.compose_plane(64, 32, placement['textures'], {'a': rgba_gs}, with_alpha=False)
            err = np.abs(planes[0]['rgb'].astype(int) - comp.astype(int))
            self.assertLess(float(err.mean()), 6.0)
            a = libaar.parse_aar(data)
            self.assertEqual([(e.id, e.name) for e in a.entries], [(0x40200000, 'MergeImage.atx')])


@need_np
class PackClasses(unittest.TestCase):
    def test_classes_and_creation_order(self):
        from aar import libpack
        # the tallest rectangle is a cut-out: the EC1A plane gets index 0; the opaque ones overflow into a second ETC1 plane
        items = [(('a', i), 64, 64, 'ETC1') for i in range(5)] + [(('c', 0), 64, 96, 'EC1A'), (('c', 1), 64, 32, 'EC1A')]
        out, planes = libpack.pack_classes(items, width=130, max_height=132)        # one 66 x 66 cell per 130 wide row, two rows per plane
        self.assertEqual(planes[0][0], 'EC1A')
        self.assertEqual([p[0] for p in planes], ['EC1A', 'ETC1', 'ETC1', 'ETC1'])
        self.assertEqual(out[5].plane, 0)
        self.assertEqual(sorted(o.plane for o in out[:5]), [1, 1, 2, 2, 3])
        for o, it in zip(out, items):
            self.assertEqual((o.w, o.h), (it[1], it[2]))
        # opaque tallest first: the EC1A plane is created second
        items2 = [(('a', 0), 64, 96, 'ETC1'), (('c', 0), 64, 32, 'EC1A')]
        out2, planes2 = libpack.pack_classes(items2, width=200, max_height=200)
        self.assertEqual([p[0] for p in planes2], ['ETC1', 'EC1A'])
        self.assertEqual(planes2[0][1] % 8, 0)
        # deterministic, equal sizes by key
        again, _ = libpack.pack_classes(items, width=130, max_height=132)
        self.assertEqual([(o.plane, o.x, o.y) for o in out], [(o.plane, o.x, o.y) for o in again])


if __name__ == '__main__':
    unittest.main()
