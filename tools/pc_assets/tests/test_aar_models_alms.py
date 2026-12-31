"""aar.models_alms: ALMS v10 parser / builder.

Synthetic tests always run.  The tests on real data skip when the owner's ARM Data (PC_ASSETS_ARM_DATA) is
absent; they only compare bytes with the ARM files, no asset bytes live in this file.
"""

import os
import struct
import unittest

import _env
from aar import models_alms as MA


def _block(kind, n, mat=0):
    b = MA.Block()
    b.kind = kind
    b.mat = mat
    b.off = (1.0, 2.0, 3.0)
    b.scale = 4.0
    b.raw_pos = [(i, -i, 2 * i) for i in range(n)]
    b.nrm = [(1, 2, 3)] * n
    if kind in (13, 15, 17):
        b.uv = [(100 + i, 200 - i) for i in range(n)]
    if kind == 17:
        b.uv2 = [(7 + i, 9 + i) for i in range(n)]
    if kind == 15:
        b.col = [0x1234 + i for i in range(n)]
    b.idx = [i % n for i in range(3 * ((n + 1) // 2))]
    return b


class SyntheticTest(unittest.TestCase):
    def _alms(self, kinds):
        a = MA.Alms()
        a.flags = 1
        a.off = (0.5, 0.25, -1.0)
        a.scale = 8.0
        a.blocks = [_block(k, 4 + i, mat=i) for i, k in enumerate(kinds)]
        a.materials = [MA.Material.standard(i) for i in range(len(kinds) + 1)]
        a.tex_ids = [0x600200 + i for i in range(len(kinds))]
        return a

    def test_roundtrip_all_kinds(self):
        for kinds in ([13], [13, 13], [9, 13], [15], [17, 13, 9]):
            a = self._alms(kinds)
            b = MA.build_alms(a)
            c = MA.parse_alms(b)
            self.assertEqual(MA.build_alms(c, aux_override=c.aux), b)
            self.assertEqual([k.kind for k in c.blocks], kinds)
            for x, y in zip(a.blocks, c.blocks):
                self.assertEqual(x.raw_pos, y.raw_pos)
                self.assertEqual(x.nrm, y.nrm)
                self.assertEqual(x.uv, y.uv)
                self.assertEqual(x.idx, y.idx)
                self.assertEqual(x.col, y.col)

    def test_alignment_rules(self):
        for nmat, ntex, nblk in ((1, 1, 1), (2, 1, 1), (3, 3, 2), (5, 4, 3), (50, 32, 1)):
            a = MA.Alms()
            a.blocks = [_block(13, 4) for _ in range(nblk)]
            a.materials = [MA.Material.standard(0) for _ in range(nmat)]
            a.tex_ids = [1] * ntex
            b = MA.build_alms(a)
            mesh_t = struct.unpack_from('<H', b, 28 + 6)[0]
            first = struct.unpack_from('<I', b, mesh_t)[0]
            self.assertEqual(first % 32, 0)                       # first block 32-byte aligned
            shd_t = struct.unpack_from('<H', b, 28 + 8)[0]
            aux_t = struct.unpack_from('<H', b, 28 + 4)[0]
            self.assertEqual(shd_t, aux_t)                        # the shader table sits at the aux table
            offs = struct.unpack_from('<%dI' % nblk, b, mesh_t)
            for o in offs:
                self.assertEqual(o % 4, 0)
            self.assertEqual(len(b) % 4, 0)

    def test_header_floats_repeat_in_block(self):
        a = self._alms([13])
        b = MA.build_alms(a)
        blk0 = struct.unpack_from('<I', b, struct.unpack_from('<H', b, 34)[0])[0]
        self.assertEqual(struct.unpack_from('<4f', b, blk0 + 0x20), (1.0, 2.0, 3.0, 4.0))   # the block's own sphere

    def test_standard_material(self):
        m = MA.Material.standard(3, transparent=True)
        self.assertEqual(m.raw.hex(), 'b2040000030000000000001100000000')
        self.assertEqual(MA.Material.standard(0).raw.hex(), 'b2000000000000000000001100000000')
        self.assertEqual(MA.Material.standard(0, layers=0).raw[0], 0xb0)


@_env.need_arm
class RealDataTest(unittest.TestCase):
    ARCHIVES = ('Chu02_3', 'Effect', 'BG', 'Yam42_1')

    def test_roundtrip_exact(self):
        import _aar_read
        for nm in self.ARCHIVES:
            path = os.path.join(_env.ARM_DATA, nm + '.aar')
            if not os.path.exists(path):
                continue
            n = 0
            for eid, name, d in _aar_read.read_entries(path):
                if (eid >> 24) != 0x44:
                    continue
                x = MA.parse_alms(d)
                self.assertEqual(MA.build_alms(x), d, '%s %s' % (nm, name))
                n += 1
            self.assertGreater(n, 0)


if __name__ == '__main__':
    unittest.main()
