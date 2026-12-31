"""aar.textures_placeholder: marked neutral placeholders (synthetic only, no assets)."""

import struct
import unittest

import _env

try:
    import numpy as np
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    import allz
    from aar import textures_oracle as orc
    from aar import textures_placeholder as ph

need_np = unittest.skipUnless(np is not None, 'numpy not available')


@need_np
class Placeholders(unittest.TestCase):
    def test_marked_pattern(self):
        img = ph.marked_pattern(64, 48)
        self.assertEqual(img.shape, (48, 64, 3))
        self.assertTrue((img[0, :] == 200).all() and (img[:, 0] == 200).all())      # frame
        self.assertGreater(len(np.unique(img)), 2)                                  # hatch + field + frame
        self.assertTrue((img == ph.marked_pattern(64, 48)).all())                   # deterministic

    def test_glow(self):
        rgb, a = ph.glow(32, 32, (255, 200, 100))
        self.assertEqual(a.shape, (32, 32))
        self.assertGreater(int(a[15:17, 15:17].min()), 220)
        self.assertEqual(int(a[0, 0]), 0)
        self.assertEqual(rgb[5, 5].tolist(), [255, 200, 100])

    def test_ui_atx_container(self):
        raw = ph.ui_atx(96, 40, wrap=False)
        self.assertEqual(raw[:4], b'ALTX')
        count, img_off = struct.unpack_from('<HI', raw, 6)
        self.assertEqual(count, 1)
        self.assertEqual(img_off % 32, 0)
        img = orc.decode_alig(raw, orc.altx_image_offset(raw))
        self.assertEqual((img['fourcc'], img['w'], img['h']), (b'BGRA', 96, 40))
        self.assertEqual(img['rgb'].shape, (40, 96, 3))
        self.assertTrue((img['alpha'] == 255).all())
        self.assertTrue((img['rgb'] == ph.marked_pattern(96, 40)).all())
        # descriptor: id, one bounds rectangle covering the image
        p = struct.unpack_from('<H', raw, 12)[0]
        cid, nb, flags = struct.unpack_from('<IHB', raw, p)
        self.assertEqual((cid, nb), (0, 1))
        self.assertEqual(struct.unpack_from('<4H', raw, p + 8), (0, 0, 96, 40))

    def test_ui_atx_children_table(self):
        kids = [dict(id=0x510001, bounds=[(224, 80, 56, 40)], centers=None, flags=4),
                dict(id=0x510100, bounds=[(0, 0, 302, 157)], centers=[(0, -4)], flags=6),
                dict(id=0x510101, bounds=[(1, 2, 3, 4), (5, 6, 7, 8)], centers=[(-1, -2), (3, 4)], flags=6)]
        raw = ph.ui_atx(512, 160, wrap=False, children=kids)
        got = orc.parse_altx_children(raw)
        self.assertEqual([k['id'] for k in got], [0x510001, 0x510100, 0x510101])
        self.assertEqual(got[0]['bounds'], [(224, 80, 56, 40)])
        self.assertEqual(got[1]['centers'], [(0, -4)])
        self.assertEqual(got[2]['bounds'], [(1, 2, 3, 4), (5, 6, 7, 8)])
        self.assertEqual(got[2]['centers'], [(-1, -2), (3, 4)])
        img = orc.decode_alig(raw, orc.altx_image_offset(raw))
        self.assertEqual((img['w'], img['h']), (512, 160))

    def test_ui_atx_files(self):
        files = ph.ui_atx_files()
        self.assertEqual(sorted(files), ['DiaThumb.atx', 'OptionMenu.atx', 'TitleMenu.atx', 'Warning.atx'])
        self.assertEqual(files['OptionMenu.atx'][:4], b'ALTX')              # raw, like the ARM file
        for name in ('Warning.atx', 'TitleMenu.atx', 'DiaThumb.atx'):
            self.assertEqual(files[name][:4], b'ALLZ')
        raw = allz.decompress(files['TitleMenu.atx'])
        img = orc.decode_alig(raw, orc.altx_image_offset(raw))
        self.assertEqual((img['w'], img['h']), (1024, 464))

    def test_ui_atx_allz_wrapper(self):
        w = ph.ui_atx(64, 64, wrap=True)
        self.assertEqual(w[:4], b'ALLZ')
        self.assertEqual(allz.decompress(w), ph.ui_atx(64, 64, wrap=False))


if __name__ == '__main__':
    unittest.main()
