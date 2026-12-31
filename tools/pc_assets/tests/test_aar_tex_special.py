"""aar.textures_special: BGTexture.aar / Effect.aar image entries.  Real-data tests skip without
PC_ASSETS_TREE / PC_ASSETS_ARM_DATA; no asset bytes in this file."""

import os
import unittest

import _env

try:
    import numpy as np
    import scipy  # noqa: F401
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    from aar import textures_oracle as orc
    from aar import textures_special as sp

need_np = unittest.skipUnless(np is not None, 'numpy / scipy not available')


@need_np
class Synthetic(unittest.TestCase):
    def test_night_placard_keeps_silhouette(self):
        rgba = np.zeros((4, 8, 4), np.uint8)
        rgba[:, :, :3] = 180
        rgba[:, :4, 3] = 0x80
        out = sp.night_placard(rgba)
        self.assertTrue((out[:, :4, 3] == 255).all() and (out[:, 4:, 3] == 0).all())
        self.assertLess(int(out[0, 0, 0]), 90)                       # darkened

    def test_build_aig(self):
        rgba = np.zeros((2, 3, 4), np.uint8)
        rgba[:, :, 0], rgba[:, :, 1], rgba[:, :, 2], rgba[:, :, 3] = 10, 20, 30, 255
        raw = sp.build_aig(rgba)
        self.assertEqual(raw[:4], b'ALIG')
        self.assertEqual(raw[5], 0)                                  # flags 0: fully opaque
        img = orc.decode_alig(raw, 0)
        self.assertEqual((img['fourcc'], img['w'], img['h']), (b'BGRA', 3, 2))
        self.assertEqual(img['rgb'][0, 0].tolist(), [10, 20, 30])
        rgba[0, 0, 3] = 7
        self.assertEqual(sp.build_aig(rgba)[5], 1)

    def test_entry_bytes_etc1(self):
        rgba = np.full((8, 8, 4), 255, np.uint8)
        rgba[:, :, :3] = 100
        raw = sp.entry_bytes(rgba, 'ETC1')
        img = orc.decode_alig(raw, orc.altx_image_offset(raw))
        self.assertEqual((img['fourcc'], img['w'], img['h']), (b'ETC1', 8, 8))
        with self.assertRaises(ValueError):
            sp.entry_bytes(np.zeros((6, 6, 4), np.uint8), 'ETC1')

    def test_tables(self):
        self.assertEqual(len(sp.SKY_ORDER), 14)
        self.assertEqual(len(sp.PLACARDS), 6)
        self.assertEqual(len(sp.EFFECT_PC) + len(sp.EFFECT_SUBSTITUTE) + len(sp.EFFECT_PLACEHOLDER), 22)       # the 22 .atx entries of Effect.aar


@need_np
@_env.need_tree
class PcData(unittest.TestCase):
    def test_bg_entries(self):
        ents = sp.bg_entries(_env.TREE)
        self.assertEqual(len(ents), 21)
        self.assertEqual(ents[0][0], 'kao.atx')
        sizes = {e[0]: e[3] for e in ents}
        self.assertEqual(sizes['bg_noon_1.atx'], 'ETC1')
        self.assertEqual(sizes['BILD01A.atx'], 'EC1A')
        origins = {e[0]: e[4] for e in ents}
        self.assertEqual(origins['bg_noon_1.atx'], 'pc_exact')
        self.assertEqual(origins['bg_night_2.atx'], 'pc_substitute')
        self.assertEqual(origins['YAMA01B.atx'], 'derived_approx')
        for name, key, rgba, fourcc, origin in ents:
            self.assertEqual(rgba.shape[2], 4)

    def test_effect_entries(self):
        ents = sp.effect_entries(_env.TREE)
        self.assertEqual(len([e for e in ents if e[1] == 'atx']), 22)
        self.assertEqual(len([e for e in ents if e[1] == 'aig']), 21)


@need_np
@_env.need_tree
@_env.need_arm
class AgainstArm(unittest.TestCase):
    def test_bg_names_and_formats_match_arm(self):
        d, al = orc.read_alar(os.path.join(_env.ARM_DATA, 'BGTexture.aar'))
        arm = []
        for e in al:
            b = orc.alar_entry(d, e)
            a = orc.parse_alig(b, orc.altx_image_offset(b))
            arm.append((e['name'], e['id'] & 0xffffff, a['fourcc'].decode(), a['w'], a['h']))
        mine = [(n, 0x500000 + k, f, r.shape[1], r.shape[0]) for n, k, r, f, o in sp.bg_entries(_env.TREE)]
        self.assertEqual(mine, arm)

    def test_effect_formats_match_arm(self):
        d, al = orc.read_alar(os.path.join(_env.ARM_DATA, 'Effect.aar'))
        arm = {}
        for e in al:
            b = orc.alar_entry(d, e)
            if b[:4] == b'ALTX':
                a = orc.parse_alig(b, orc.altx_image_offset(b))
                arm[(e['name'][:-4], 'atx')] = (a['fourcc'].decode(), a['w'], a['h'])
            elif b[:4] == b'ALIG':
                a = orc.parse_alig(b, 0)
                arm[(e['name'][:-4], 'aig')] = (a['fourcc'].decode(), a['w'], a['h'])
                head = sp.build_aig(np.zeros((a['h'], a['w'], 4), np.uint8))[:32]
                self.assertEqual(b[:5] + b[6:32], head[:5] + head[6:32])        # the flags byte (alpha present) is data-dependent
        mine = {(n, k): (f, r.shape[1], r.shape[0]) for n, k, r, f, o in sp.effect_entries(_env.TREE)}
        self.assertEqual(set(mine), set(arm))
        for key in arm:
            self.assertEqual(mine[key], arm[key], key)


if __name__ == '__main__':
    unittest.main()
