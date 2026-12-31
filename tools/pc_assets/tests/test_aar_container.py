"""Tests of tools/pc_assets/aar/libaar.py (the ALAR v2 container of the ARM *.aar files).

Synthetic tests always run; tests against the owner's ARM Data tree (env PC_ASSETS_ARM_DATA) run when it exists.
Set PC_ASSETS_FULL=1 to check all 350 archives.  No asset bytes are stored here.
"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import allz  # noqa: E402
from aar import libaar  # noqa: E402
import _env  # noqa: E402

SAMPLE = ['Chu02_2.aar', 'Chu02_2TexD.aar', 'BG.aar', 'BGTexture.aar', 'Effect.aar', 'Rain.aar', 'ChuoModel.aar', 'JoinModel.aar']


class SyntheticTests(unittest.TestCase):
    def test_name_hash(self):
        # h = h * 31 + byte over the name without extension, 16 bit
        self.assertEqual(libaar.name_hash('a.ams'), 97)
        self.assertEqual(libaar.name_hash('ab.aod'), (97 * 31 + 98) & 0xffff)
        self.assertEqual(libaar.name_hash(b'x_0.ams'), libaar.name_hash('x_0.aod'))

    def test_policies(self):
        self.assertTrue(libaar.is_whole_allz_name('Chu02_2TexD.aar'))
        self.assertFalse(libaar.is_whole_allz_name('YamanoteATextureD0.aar'))
        self.assertFalse(libaar.default_wrap('Chu02_2.aar', 'x.aod'))
        self.assertTrue(libaar.default_wrap('Chu02_2.aar', 'x_0.ams'))
        self.assertFalse(libaar.default_wrap('BG.aar', 'x_0.ams'))
        self.assertTrue(libaar.default_wrap('Effect.aar', 'sun0.aig'))
        self.assertEqual(libaar.directory_sort_key(0x44600002), (0x600002, -0x44))

    def _build(self, whole):
        ents = [libaar.AarEntry.from_data(0x44600000, 'm_0.ams', bytes(range(200)) * 3, wrap=True),
                libaar.AarEntry.from_data(0x43600000, 'm.aod', b'ALOD' + bytes(80), wrap=False),
                libaar.AarEntry.from_data(0x40600000, 'm.atx', b'ALTX' + bytes(500), wrap=False)]
        a = libaar.Aar(ents, whole_allz=whole)
        a.sort()
        return a

    def test_layout_rules_and_roundtrip(self):
        for whole in (False, True):
            a = self._build(whole)
            raw = libaar.build_aar(a)
            b = libaar.parse_aar(raw)
            self.assertEqual(b.whole_allz, whole)
            self.assertEqual([e.name for e in b.entries], [e.name for e in a.entries])
            self.assertEqual(libaar.build_aar(b), raw)
            plain = libaar.build_aar_plain(b)
            # payload offsets: align_up(prev_end + 36, A)
            import struct
            n = struct.unpack_from('<H', plain, 6)[0]
            prev = 16 + 16 * n
            for i in range(n):
                eid, off, size, rf = struct.unpack_from('<IIII', plain, 16 + 16 * i)
                A = libaar.entry_align(b.entries[i].name)
                self.assertEqual(off, (prev + 36 + A - 1) // A * A)
                self.assertEqual(off % A, 0)
                self.assertEqual(rf, 0x80000001)
                prev = off + size
            self.assertEqual(prev, len(plain))
            lo, hi = struct.unpack_from('<II', plain, 8)
            self.assertEqual((lo, hi), (0x600000, 0x600000))

    def test_data_unwraps(self):
        a = self._build(False)
        b = libaar.parse_aar(libaar.build_aar(a))
        ams = b.find('m_0.ams')
        self.assertTrue(ams.is_allz)
        self.assertEqual(ams.data, bytes(range(200)) * 3)


@_env.need_arm
class ArmDataTests(unittest.TestCase):
    def test_container_roundtrip(self):
        names = sorted(f for f in os.listdir(_env.ARM_DATA) if f.endswith('.aar'))
        if not os.environ.get('PC_ASSETS_FULL'):
            names = [n for n in SAMPLE if n in names]
        self.assertTrue(names)
        for n in names:
            with open(os.path.join(_env.ARM_DATA, n), 'rb') as f:
                raw = f.read()
            a = libaar.parse_aar(raw)
            plain = allz.decompress(raw) if a.whole_allz else raw
            self.assertEqual(libaar.build_aar_plain(a), plain, n)
            self.assertEqual(a.whole_allz, libaar.is_whole_allz_name(n), n)
            for e in a.entries:
                self.assertEqual(e.is_allz, libaar.default_wrap(n, e.name), (n, e.name))
            if a.whole_allz:
                self.assertEqual(allz.compress(plain), raw, n)


if __name__ == '__main__':
    unittest.main()
