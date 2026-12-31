"""ISO9660 + InstallShield cabinet extraction against hash fingerprints.

Skipped when the owner's ISO images are not available (set PC_ASSETS_CD1 and
PC_ASSETS_CD2).  No asset bytes live in this file: only sizes and md5 hashes.
"""

import hashlib
import unittest

import _env
import iso9660
import pcsrc

# fingerprint of the whole application tree: md5 over the sorted lines
# "path<TAB>size<TAB>md5\n" of the extracted files
TREE_FILES = 5828
TREE_BYTES = 2795458205
TREE_FINGERPRINT = '6fa6cc0af974461fc3c0be0aa57d4fb0'
SAMPLE = {
    'cddata/mapdata/chuoA_D/map.dat': ('cff8a5dce884375523631545606dd3a9', 742944),
    'cddata/2d/game2d_mem.dat': ('9fdaa74a70422a67780e3134e373a772', 2388432),
    'cddata/taikou/TList08_0.dat': ('360fdf0a2d6ab7aa467a3031a2629949', 11792),
}


@_env.need_isos
class ExtractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.src = pcsrc.open_pc_source(_env.CD1, _env.CD2)

    def test_iso_listing(self):
        with iso9660.Iso9660(_env.CD1) as iso:
            names = {e.path.lower() for e in iso.files()}
        self.assertIn('data1.hdr', names)
        self.assertIn('data2.cab', names)

    def test_cabinet_inventory(self):
        files = self.src.files
        self.assertEqual(len(files), TREE_FILES)
        self.assertEqual(sum(f.expanded_size for f in files), TREE_BYTES)
        h = hashlib.md5()
        for f in sorted(files, key=lambda f: f.path):
            h.update(('%s\t%d\t%s\n' % (f.path, f.expanded_size, f.md5.hex())).encode('utf-8'))
        self.assertEqual(h.hexdigest(), TREE_FINGERPRINT)

    def test_sample_files_read_and_verify(self):
        by_path = {f.path: f for f in self.src.files}
        for path, (md5, size) in SAMPLE.items():
            data = self.src.cab.read_file(by_path[path])   # also checks the cabinet md5
            self.assertEqual(len(data), size)
            self.assertEqual(hashlib.md5(data).hexdigest(), md5)


if __name__ == '__main__':
    unittest.main()
