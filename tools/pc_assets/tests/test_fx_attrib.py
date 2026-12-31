"""Tests of tools/pc_assets/fx_attrib.py (decode-level causes of the differences between a rebuilt model entry and the ARM entry).  Synthetic; skipped without numpy / scipy."""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

try:
    import numpy  # noqa: F401
    import scipy  # noqa: F401
    HAVE = True
except ImportError:
    HAVE = False

from aar import libalms  # noqa: E402


def model(sphere=(0.0, 1.0, 0.0, 10.0), pos_shift=0, order=(0, 1, 2, 0, 2, 3), uv_shift=0, tex=0x600000):
    pos = [(-1000 + pos_shift, -1000, 5), (1000, -1000, 5), (1000, 1000, 5), (-1000, 1000, 5)]
    uv = [(100 + uv_shift, 100), (200, 100), (200, 200), (100, 200)]
    blk = libalms.AlmsBlock(0, pos, [(0, 0, 64)] * 4, uv, list(order), (0.0, 0.0, 0.0, 1.5))
    return libalms.AlmsModel(sphere, [libalms.AlmsMaterial.make(0)], [tex], [blk], flags=1).build()


@unittest.skipUnless(HAVE, 'numpy / scipy not available')
class AttribTests(unittest.TestCase):
    def setUp(self):
        import fx_attrib
        self.F = fx_attrib.features
        self.causes = fx_attrib._cause_flags

    def test_identical_pair_has_no_cause(self):
        f = self.F(model(), model(order=(1, 2, 0, 2, 3, 0)))      # a rotated triangle list is the same drawn data
        self.assertEqual(f['draw'], 'identical')
        self.assertNotIn('sphere', self.causes(f))
        self.assertEqual(f['m']['matched'], 4)

    def test_sphere_and_position_and_uv_causes(self):
        f = self.F(model(), model(sphere=(0.0, 1.0, 0.0, 10.00001), pos_shift=1, uv_shift=1))
        c = self.causes(f)
        for k in ('sphere', 'pos', 'uv'):
            self.assertIn(k, c)
        self.assertEqual(f['m']['uv_d1'], 1)
        self.assertEqual(f['draw'], 'sphere')
        self.assertLess(f['sph_de'], 1e-5)

    def test_index_order_cause(self):
        c = self.causes(self.F(model(), model(order=(0, 2, 3, 0, 1, 2))))
        self.assertIn('index', c)
        self.assertNotIn('struct', c)

    def test_texture_table_is_structure(self):
        c = self.causes(self.F(model(), model(tex=0x600001)))
        self.assertIn('struct', c)

    def test_group_of(self):
        import fx_attrib
        self.assertEqual(fx_attrib.group_of('YamanoteAModel.aar'), 'scenery:YamanoteAModel')
        self.assertEqual(fx_attrib.group_of('Chu02_3.aar'), 'section')
        self.assertEqual(fx_attrib.group_of('Chu02_3TexD.aar'), 'skip')
        self.assertEqual(fx_attrib.group_of('Effect.aar'), 'other:Effect')


if __name__ == '__main__':
    unittest.main()
