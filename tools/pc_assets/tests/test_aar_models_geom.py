"""aar.models_geom / aar.models_ps2: the PS2 -> ARM conversion laws.

Synthetic tests always run; the tests on the owner's data skip when the extracted PC tree (PC_ASSETS_TREE) or the
ARM Data (PC_ASSETS_ARM_DATA) are absent.  Only counts and thresholds live in this file.
"""

import math
import os
import struct
import unittest

import _env
from aar import models_geom as G
from aar import models_ps2 as P


class _Pk(object):
    """a fake decoded packet: header qw0 word 1 carries the primitive class in bits 9..11"""

    def __init__(self, ptype, adc, binding=0):
        self.n = len(adc)
        self.adc = adc
        hdr = bytearray(80)
        struct.pack_into('<II', hdr, 4, ptype << 9 | 0x11, binding)
        self.hdr = bytes(hdr)


class TriangulationTest(unittest.TestCase):
    def test_list(self):
        pk = _Pk(3, [False] * 9)
        self.assertEqual(G.packet_triangles(pk), [(0, 1, 2), (3, 4, 5), (6, 7, 8)])
        self.assertEqual(len(G.packet_polygons(pk)), 3)

    def test_quad_strip_arm_rotation(self):
        # ADC pair then two kicks: tri 0 (v2, v0, v1), tri 1 (v2, v1, v3)
        pk = _Pk(4, [True, True, False, False])
        self.assertEqual(G.packet_triangles(pk), [(2, 0, 1), (2, 1, 3)])
        self.assertEqual(G.packet_polygons(pk), [[(2, 0, 1), (2, 1, 3)]])

    def test_strip_restart_and_parity(self):
        # two strips of 6 vertices: ADC pairs at 0,1 and 6,7
        adc = [True, True, False, False, False, False, True, True, False, False, False, False]
        tris = G.packet_triangles(_Pk(4, adc))
        self.assertEqual(len(tris), 8)
        sets = [frozenset(t) for t in tris]
        self.assertEqual(sets[:4], [frozenset(x) for x in ((0, 1, 2), (1, 2, 3), (2, 3, 4), (3, 4, 5))])
        self.assertEqual(sets[4:], [frozenset(x) for x in ((6, 7, 8), (7, 8, 9), (8, 9, 10), (9, 10, 11))])
        # polygons = pairs of consecutive triangles
        self.assertEqual([len(p) for p in G.packet_polygons(_Pk(4, adc))], [2, 2, 2, 2])

    def test_unsupported_type(self):
        with self.assertRaises(ValueError):
            G.packet_triangles(_Pk(5, [False] * 5))


class QuantisationTest(unittest.TestCase):
    def test_ritter_contains_points(self):
        pts = [(math.sin(i) * 5.0 + i * 0.01, math.cos(i * 1.3) * 2.0, (i % 7) * 0.5) for i in range(200)]
        c, r = G.ritter(pts)
        for p in pts:
            self.assertLessEqual(math.dist(p, c), r * (1 + 1e-9))
        # tight within a Ritter sphere's slack (<= 15 % over the exact minimum for such a cloud)
        far = max(math.dist(p, c) for p in pts)
        self.assertGreater(far, 0.85 * r)

    def test_quantise_error_bound(self):
        pts = [(1.0 + 0.001 * i, -2.0 + 0.0007 * i, 0.5 * math.sin(i)) for i in range(100)]
        c, r = G.ritter(pts)
        raw = G.quantize(pts, c, r)
        step = r / 32767.0
        back = G.dequantize(raw, tuple(G.f32(x) for x in c), r)
        for p, q in zip(pts, back):
            for k in range(3):
                self.assertLess(abs(p[k] - q[k]), 0.6 * step + 1e-5)
        for v in raw:
            for k in range(3):
                self.assertTrue(-32768 <= v[k] <= 32767)

    def test_normal_rounding(self):
        self.assertEqual(G.s8_normal((0.0, 0.0, 1.0)), (0, 0, 64))
        self.assertEqual(G.s8_normal((-0.28271, -0.28857, 0.91455)), (-18, -18, 59))
        n = G.ps2_normal((1805, 248, -1087))          # a shortened smoothed PS2 normal is normalised
        self.assertAlmostEqual(math.sqrt(sum(c * c for c in n)), 1.0, places=9)
        self.assertIsNone(G.ps2_normal((0, 0, 0)))

    def test_uv_wrap_and_map(self):
        self.assertEqual(G.wrap_shift([4518, 5628]), 4096)
        self.assertEqual(G.wrap_shift([3699, 4148]), 0)         # a face straddling the repeat boundary keeps its u
        self.assertEqual(G.wrap_shift([8165, 8641]), 4096)
        self.assertEqual(G.wrap_shift([-10, 100]), -4096)
        m = G.UvMap.from_placement(1520, 66, 64, 64, 2048, 584)
        self.assertEqual(m.apply(0, 0), (round(1520 / 2048 * 4096), round(66 / 584 * 4096)))
        self.assertEqual(m.apply(4096, 4096)[0], round((1520 + 64) / 2048 * 4096))


class SyntheticPdbTest(unittest.TestCase):
    """a hand-made one-pass PDB record: bound rows, a texture table and one list packet"""

    def _record(self):
        tex = bytes([1, 1]) + struct.pack('<3H', 5, 0x1111, 0x2222) + b'\0' * 14
        verts = [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)]
        vrows = b''.join(struct.pack('<3fI', x, y, z, 0) for x, y, z in verts)
        nrm = b''.join(struct.pack('<3h', 0, 0, 4096) for _ in verts) + b'\0\0'
        uv = b''.join(struct.pack('<2h', u, v) for u, v in ((0, 0), (4096, 0), (0, 4096)))
        hdr5 = bytearray(80)
        struct.pack_into('<II', hdr5, 0, 2 * len(verts) + 1, (3 << 9) | 0x11)
        struct.pack_into('<I', hdr5, 8, 0)
        stream = (b'\0\0\0\0' * 2 + struct.pack('<I', 0x01000404) +
                  struct.pack('<I', (0x6c << 24) | ((5 + 3) << 16) | 0x8000) + bytes(hdr5) + vrows +
                  struct.pack('<I', (0x69 << 24) | (3 << 16) | 0x8008) + nrm +
                  struct.pack('<I', (0x65 << 24) | (3 << 16) | 0x800b) + uv)
        pass1 = tex + b'\0' * ((-len(tex)) & 15) + b'\0' * 16 + stream
        rows = b''.join(struct.pack('<4f', 0, 0, 0, 1) for _ in range(8))
        rec = bytearray(0x30)
        o0 = 0x30
        o1 = o0 + len(rows)
        struct.pack_into('<ff', rec, 0, 0.0, 1.5)
        struct.pack_into('<II', rec, 8, o0, len(rows))
        struct.pack_into('<II', rec, 16, o1, len(pass1))
        struct.pack_into('<II', rec, 24, o1 + len(pass1), 0)
        struct.pack_into('<II', rec, 32, o1 + len(pass1), 0)
        return bytes(rec) + rows + pass1

    def test_decode(self):
        pr = P.decode_record(self._record())
        self.assertAlmostEqual(pr.radius, 1.5)
        self.assertEqual(len(pr.bbox), 8)
        ps = pr.passes[0]
        self.assertEqual(ps.bindings, [(5, 0x1111, 0x2222)])
        self.assertEqual(len(ps.packets), 1)
        pk = ps.packets[0]
        self.assertEqual(pk.n, 3)
        self.assertEqual(pk.pos[1], (1.0, 0.0, 0.0))
        self.assertEqual(pk.nrm[2], (0, 0, 4096))
        self.assertEqual(pk.uv[1], (4096, 0))
        self.assertEqual(G.packet_type(pk), 3)
        self.assertEqual(G.packet_triangles(pk), [(0, 1, 2)])


def _tree():
    return _env.TREE


@_env.need_tree
class RealCarTest(unittest.TestCase):
    NAME = 'Chu02_3'

    def _slots(self):
        from aar import models_cars as C
        return C.load_car_pack(_tree(), self.NAME)

    def test_record_structure(self):
        slots = self._slots()
        self.assertEqual([len(s) for s in slots], [15, 15, 7, 7])
        pr = P.decode_record(slots[0][5])            # a 12-vertex list part (pyramid)
        self.assertEqual(sum(pk.n for ps in pr.passes for pk in ps.packets), 12)
        self.assertEqual(len(pr.bbox), 8)

    @_env.need_arm
    def test_header_float_law_on_small_parts(self):
        """the ARM ALMS offset / scale of the small car parts = Ritter sphere of PS2 / 1.005, to within 1e-5 of the radius"""
        import _aar_read
        from aar import models_alms as MA
        from aar import models_cars as C
        slots = self._slots()
        ents = _aar_read.read_entries(os.path.join(_env.ARM_DATA, self.NAME + '.aar'))
        byid = {eid: d for eid, name, d in ents}
        rank = sorted(f[:-4] for f in os.listdir(os.path.join(_tree(), 'cddata', 'trm'))).index(self.NAME)
        checked = 0
        for part in (9, 11, 12):                        # LB, MB, MF
            rec = slots[0][part]
            res = C.convert_part(P.decode_record(rec), {}, C.car_key_base(rank))
            arm = MA.parse_alms(byid[0x44000000 | C.part_key(rank, 0, part)])
            self.assertAlmostEqual(res.alms.scale, arm.scale, delta=2e-5 * arm.scale + 1e-6)
            for k in range(3):
                self.assertAlmostEqual(res.alms.off[k], arm.off[k], delta=2e-5 * arm.scale + 1e-6)
            self.assertEqual(res.alms.blocks[0].idx, arm.blocks[0].idx)       # same triangle list
            checked += 1
        self.assertEqual(checked, 3)


if __name__ == '__main__':
    unittest.main()
