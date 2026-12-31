"""cddata converter vs the ARM tree fingerprints (no ARM files needed: the manifest has the hashes).

Needs the extracted PC tree (PC_ASSETS_TREE).  Skipped otherwise.
"""

import hashlib
import os
import unittest

import _env
import armtree
import cddata_conv
import jobs as jobmod

# classes whose PC content equals the ARM content once the ALLZ wrapper is removed
EXACT_CLASSES = ('cddata.3d', 'cddata.font', 'cddata.imagetop', 'cddata.mapanim', 'cddata.mapdata',
                 'cddata.mcard', 'cddata.taikou', 'cddata.test', 'cddata.tref', 'cddata.view')


def _index(root):
    idx = {}
    for dp, dn, fn in os.walk(root):
        for f in fn:
            rel = os.path.relpath(os.path.join(dp, f), root).replace(os.sep, '/')
            idx[rel.lower()] = rel
    return idx


@_env.need_tree
class CddataConvTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.arm = armtree.load_manifest()
        cls.idx = _index(_env.TREE)

    def _ctx(self, compress):
        return jobmod.Context(_env.TREE, self.idx, arm_manifest=self.arm, compress=compress)

    def _sample(self, ctx, step):
        js = [j for j in cddata_conv.build_jobs(ctx) if j.klass in EXACT_CLASSES]
        self.assertGreater(len(js), 400)
        return js[::step]

    def test_raw_content_equals_arm_decoded_content(self):
        ctx = self._ctx('none')
        for j in self._sample(ctx, 7):
            data, info = j.produce(ctx)
            ent = self.arm[j.out_rel]
            self.assertEqual(hashlib.md5(data).hexdigest(), ent.raw_md5, j.out_rel)

    def test_allz_output_is_byte_identical(self):
        ctx = self._ctx('allz')
        try:
            import allz
            allz.compress(b'x' * 64)
        except Exception as e:      # noqa: BLE001
            self.skipTest('ALLZ encoder unavailable: %s' % e)
        for j in self._sample(ctx, 40):
            data, info = j.produce(ctx)
            ent = self.arm[j.out_rel]
            self.assertEqual(hashlib.md5(data).hexdigest(), ent.md5, j.out_rel)


class DatTruncateTest(unittest.TestCase):
    def _dat(self, sizes):
        import struct
        n = len(sizes)
        start = (8 + 8 * n + 15) & ~15
        table = bytearray(b'DAT\x00' + struct.pack('<I', n))
        body = bytearray()
        off = start
        for i, sz in enumerate(sizes):
            table += struct.pack('<II', off, sz)
            pad = (-sz) & 15
            body += bytes([i + 1]) * sz + b'\x00' * pad
            off += sz + pad
        table += b'\x00' * (start - len(table))
        return bytes(table + body)

    def test_truncate_keeps_the_first_entries_and_the_layout_rule(self):
        full = self._dat([16, 32, 48, 64, 80])
        cut = cddata_conv.dat_truncate(full, 3)
        self.assertEqual(cut, self._dat([16, 32, 48]))
        self.assertIs(cddata_conv.dat_truncate(full, 9), full)


@_env.need_tree
@_env.need_arm
class MemPackShapeTest(unittest.TestCase):
    def test_trimmed_packs_have_the_arm_entry_table(self):
        import struct
        import allz
        idx = _index(_env.TREE)
        for path, count in cddata_conv.ARM_ENTRY_COUNT.items():
            with open(os.path.join(_env.TREE, idx[path.lower()]), 'rb') as f:
                pc = cddata_conv.dat_truncate(f.read(), count)
            with open(os.path.join(_env.ARM_DATA, path), 'rb') as f:
                arm = allz.decompress(f.read())
            self.assertEqual(struct.unpack_from('<I', pc, 4)[0], count)
            self.assertEqual(struct.unpack_from('<I', arm, 4)[0], count)
            if path != 'cddata/menu/menu_mem_us.dat':     # PC entry 435 is smaller there
                self.assertEqual(pc[:8 + 8 * count], arm[:8 + 8 * count], path)


if __name__ == '__main__':
    unittest.main()
