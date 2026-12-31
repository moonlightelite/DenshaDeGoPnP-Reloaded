"""Tests of tools/pc_assets/aar/libalms.py (ALMS v10 blocks, ALOD definitions).

Synthetic tests always run; ARM-data tests (env PC_ASSETS_ARM_DATA) run when the tree exists and check that models re-emit
bit-exactly FROM THEIR DECODED FIELDS.  PC_ASSETS_FULL=1 checks every archive (about 3 minutes).
"""

import os
import random
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

from aar import libaar, libalms  # noqa: E402
import _env  # noqa: E402


def make_block(kind, n=12, material=0, seed=1):
    rnd = random.Random(seed)
    pos = [(rnd.randint(-32767, 32767), rnd.randint(-32767, 32767), rnd.randint(-32767, 32767)) for _ in range(n)]
    nrm = [(rnd.randint(-64, 64), rnd.randint(-64, 64), rnd.randint(-64, 64)) for _ in range(n)]
    uv = [(rnd.randint(-30000, 30000), rnd.randint(-30000, 30000)) for _ in range(n)]
    idx = [rnd.randrange(n) for _ in range(3 * (n // 3))]
    kw = {}
    if kind in (15,):
        kw['colour'] = [rnd.getrandbits(16) for _ in range(n)]
    if kind == 17:
        kw['uv2'] = [(rnd.randint(-100, 100), rnd.randint(-100, 100)) for _ in range(n)]
    return libalms.AlmsBlock(material, pos, nrm, None if kind == 9 else uv, idx, (1.0, 2.0, 3.0, 4.0), **kw)


class SyntheticTests(unittest.TestCase):
    def test_block_kinds_roundtrip(self):
        for kind in (9, 13, 15, 17):
            for n in (3, 4, 12, 13):
                b = make_block(kind, n)
                self.assertEqual(b.stride(), kind)
                raw = b.build()
                self.assertEqual(len(raw) % 4, 0)
                c = libalms.AlmsBlock.parse(raw)
                self.assertEqual(c.pos, b.pos)
                self.assertEqual(c.index, b.index)
                self.assertEqual(c.build(), raw)

    def test_model_layout(self):
        blocks = [make_block(13, 9, 0, 1), make_block(13, 6, 1, 2)]
        mats = [libalms.AlmsMaterial.make(0), libalms.AlmsMaterial.make(1)]
        m = libalms.AlmsModel((0.0, 1.5, -0.25, 3.0), mats, [0x600000, 0x600001], blocks, flags=1)
        raw = m.build()
        import struct
        self.assertEqual(raw[:5], b'ALMS\x0a')
        bo = struct.unpack_from('<H', raw, 0x22)[0]
        first = struct.unpack_from('<I', raw, bo)[0]
        self.assertEqual(first % 32, 0)              # the first block is 32 aligned
        self.assertEqual(first, bo + 4 * len(blocks))
        n = libalms.parse_alms(raw)
        self.assertEqual(n.texture_ids, [0x600000, 0x600001])
        self.assertEqual(n.build(), raw)

    def test_position_law(self):
        sc = libalms.ams_scale(2.0)
        self.assertAlmostEqual(sc, 2.0 / 32767, places=9)
        pts = [(0.1, -0.2, 0.3), (1.0, 1.0, -1.0)]
        c = (0.0, 0.0, 0.0)
        raw = libalms.quantize_positions(pts, c, 2.0)
        back = [libalms.dequantize(r, c, 2.0) for r in raw]
        for p, q in zip(pts, back):
            for a, b in zip(p, q):
                self.assertLess(abs(a - b), sc)
        with self.assertRaises(libalms.AlmsError):
            libalms.quantize_positions([(5.0, 0, 0)], c, 2.0)

    def test_alod(self):
        one = libalms.build_alod(libalms.make_model_alod([0x60000a]))
        self.assertEqual(len(one), 84)
        self.assertEqual(libalms.alod_mesh_keys(libalms.parse_alod(one)), [0x60000a])
        for k, size in ((2, 160), (3, 212), (4, 264)):
            raw = libalms.build_alod(libalms.make_model_alod([0x200d78 + i for i in range(k)]))
            self.assertEqual(len(raw), size)
            self.assertEqual(libalms.build_alod(libalms.parse_alod(raw)), raw)
        bg = libalms.build_alod(libalms.make_model_alod([0x500000], texture0_id=0x500000))
        self.assertEqual(len(bg), 108)
        self.assertEqual(len(libalms.build_alod(libalms.make_model_alod([]))), 20)

    def test_fit_sphere_encloses(self):
        rnd = random.Random(3)
        pts = [(rnd.uniform(-5, 5), rnd.uniform(0, 4), rnd.uniform(-10, 10)) for _ in range(200)]
        cx, cy, cz, r = libalms.fit_model_sphere(pts)
        for p in pts:
            self.assertLessEqual(((p[0] - cx) ** 2 + (p[1] - cy) ** 2 + (p[2] - cz) ** 2) ** 0.5, r * (1 + 1e-9))


@_env.need_arm
class ArmDataTests(unittest.TestCase):
    def test_models_reemit_from_decoded_fields(self):
        names = sorted(f for f in os.listdir(_env.ARM_DATA) if f.endswith('.aar') and not libaar.is_whole_allz_name(f))
        if not os.environ.get('PC_ASSETS_FULL'):
            names = [n for n in ('Chu02_2.aar', 'BG.aar', 'BG0.aar', 'Effect.aar', 'Rain.aar', 'JoinModel.aar') if n in names]
        self.assertTrue(names)
        total = 0
        for n in names:
            a = libaar.read_aar_file(os.path.join(_env.ARM_DATA, n))
            for e in a.entries:
                if e.name.endswith('.ams'):
                    m = libalms.parse_alms(e.data)           # raises unless it re-emits bit-exactly
                    self.assertEqual(m.build(), e.data, (n, e.name))
                    total += 1
                elif e.name.endswith('.aod'):
                    al = libalms.parse_alod(e.data)
                    self.assertEqual(libalms.build_alod(al), e.data, (n, e.name))
        self.assertGreater(total, 10)


if __name__ == '__main__':
    unittest.main()
