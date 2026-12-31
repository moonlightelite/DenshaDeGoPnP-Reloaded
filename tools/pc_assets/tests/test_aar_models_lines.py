"""aar.models_lines / aar.models_verify: the scenery model converter (module W1).

Synthetic tests always run.  The real-data tests need the extracted PC tree (PC_ASSETS_TREE), the ARM Data
(PC_ASSETS_ARM_DATA) and module B's placement maps (PC_ASSETS_AAR_PLACEMENT = directory with <Line>TextureD<k>.json); they
skip when one is absent.  Only counts and thresholds live in this file.
"""

import collections
import os
import struct
import unittest

import _env
from aar import libalms
from aar import models_alms as MA
from aar import models_geom as G
from aar import models_lines as L
from aar import models_ps2 as P
from aar import models_verify as V

PLACEMENT = os.environ.get('PC_ASSETS_AAR_PLACEMENT')


def _block(plane=0, plane_id=0x100000, x=100, y=200, w=128, h=64, tw=64, th=64, src=None, pw=4096, ph=2048):
    rec = {'x': x, 'y': y, 'w': w, 'h': h, 'tile_w': tw, 'tile_h': th, 'src_rect': src or [0, 0, w, h], 'status': 'confirmed'}
    return L.TexBlock(plane, plane_id, rec, pw, ph)


def _packet(ptype, adc, pos, uv, nrm=None, binding=0):
    pk = P.Packet()
    pk.n = len(pos)
    pk.pos = pos
    pk.adc = adc
    pk.uv = uv
    pk.nrm = nrm if nrm is not None else [(0, 0, 4096)] * len(pos)
    hdr = bytearray(80)
    struct.pack_into('<II', hdr, 4, ptype << 9 | 0x11, binding)
    pk.hdr = bytes(hdr)
    return pk


def _record(passes):
    pr = P.PdbRecord()
    for bindings, packets in passes:
        ps = P.Pass()
        ps.bindings = bindings
        ps.packets = packets
        pr.passes.append(ps)
    while len(pr.passes) < 3:
        pr.passes.append(P.Pass())
    return pr


class _Resolver(object):
    def __init__(self, table):
        self.table = table

    def candidates(self, tx):
        return self.table.get(tx, [])

    def choose(self, tx, ext, used=()):
        return L.choose_block(self.candidates(tx), ext, used)


class BlockSelectionTest(unittest.TestCase):
    def test_covering_block_preferred_lowest_plane_first(self):
        big = _block(plane=0, w=512, h=512)
        small = _block(plane=1, plane_id=0x100a39, w=192, h=64)
        self.assertIs(L.choose_block([big, small], (0, 0, 2.0, 1.0)), big)       # both cover: the lower plane
        self.assertIs(L.choose_block([small, big], (0, 0, 6.0, 4.0)), big)       # only the big lattice covers
        old = L.COVER_ORDER
        try:
            L.COVER_ORDER = 'area'
            self.assertIs(L.choose_block([big, small], (0, 0, 2.0, 1.0)), small)
        finally:
            L.COVER_ORDER = old

    def test_no_cover_takes_the_largest(self):
        a = _block(plane=0, w=128, h=128)
        b = _block(plane=1, w=64, h=128)
        self.assertIs(L.choose_block([a, b], (0, 0, 9.0, 1.0)), a)

    def test_prefers_a_plane_the_model_already_uses(self):
        a = _block(plane=0, w=64, h=64)
        b = _block(plane=3, plane_id=0x100a3a, w=64, h=64)
        self.assertIs(L.choose_block([a, b], (0, 0, 1.0, 1.0), used_planes={3}), b)
        self.assertIs(L.choose_block([a, b], (0, 0, 1.0, 1.0), used_planes={5}), a)

    def test_phase_aware_window(self):
        b = _block(w=64, h=185, tw=64, th=64, src=[0, 7, 64, 192])       # lattice starts 7 texels into the tile
        self.assertTrue(b.covers((0, 7, 64, 192)))
        self.assertTrue(b.covers((0, 0, 64, 62)))                        # [0, 62] + one tile fits [7, 192]
        self.assertFalse(b.covers((0, 0, 64, 190)))

    def test_block_uv_phase_is_not_shifted(self):
        b = _block(x=1695, y=976, w=512, h=185, tw=64, th=64, src=[0, 7, 512, 192], pw=4096, ph=4096)
        u, v = L.block_uv(b, 0, 0, 0, 0)
        self.assertEqual((u, v), (1695, 969))                            # texel 0 of the tile sits at y - v0
        u, v = L.block_uv(b, 4096, 4096, 0, 0)
        self.assertEqual((u, v), (1695 + 64, 969 + 64))


class Uv16Test(unittest.TestCase):
    def test_overflow_of_eight_tiles(self):
        self.assertEqual(G.unwrap_s16([0, -32768]), [0, 32768])
        self.assertEqual(G.unwrap_s16([-32768, -30000]), [-32768, -30000])     # a genuine -8.0
        self.assertEqual(G.unwrap_s16([5, 7]), [5, 7])


_POS = [(0.0, 0.0, 0.0), (0.0, 1.005, 0.0), (1.005, 0.0, 0.0), (1.005, 1.005, 0.0)]
_UV = [(0, 0), (0, 4096), (4096, 0), (4096, 4096)]


def _quad(uv=_UV, nrm=None, binding=0):
    return _packet(4, [True, True, False, False], list(_POS), uv, nrm, binding)


class ConvertTest(unittest.TestCase):
    def test_one_quad_one_block(self):
        pr = _record([([(7, 1, 1)], [_quad()])])
        blk = _block(plane=2, plane_id=0x100a39, x=100, y=200, w=64, h=64, tw=64, th=64, pw=4096, ph=4096)
        a = L.convert_model(pr, _Resolver({7: [blk]}))
        m = libalms.parse_alms(MA.build_alms(a))
        self.assertEqual(len(m.blocks), 1)
        self.assertEqual(list(m.texture_ids), [0x100a39])
        self.assertEqual(len(m.blocks[0].pos), 4)
        self.assertEqual(len(m.blocks[0].index), 6)
        self.assertEqual(sorted(set(m.blocks[0].uv)), [(100, 200), (100, 264), (164, 200), (164, 264)])
        self.assertEqual(m.flags, 0)
        for v in V.model_vertices(m):
            self.assertTrue(min(abs(v[2][0]), abs(v[2][0] - 1.0)) < 1e-3)         # positions are the PS2 / 1.005

    def test_two_planes_two_blocks_first_use_order(self):
        pr = _record([([(7, 1, 1), (9, 1, 1)], [_quad(binding=1), _quad(binding=0)])])
        a = L.convert_model(pr, _Resolver({7: [_block(plane=0, plane_id=0x100000)], 9: [_block(plane=4, plane_id=0x100a3d)]}))
        m = libalms.parse_alms(MA.build_alms(a))
        self.assertEqual(len(m.blocks), 2)
        self.assertEqual(list(m.texture_ids), [0x100a3d, 0x100000])            # tex 9 is used first (packet order)
        self.assertEqual([b.material for b in m.blocks], [0, 1])

    def test_hard_edge_normal_is_the_face_normal(self):
        pr = _record([([(7, 1, 1)], [_quad(nrm=[(2048, 0, 2048)] * 4)])])        # length 0.707: a smoothed 90 degree corner
        m = libalms.parse_alms(MA.build_alms(L.convert_model(pr, _Resolver({7: [_block()]}))))
        for n in m.blocks[0].normal:
            self.assertEqual(abs(n[2]), 64)                                 # the face normal (0, 0, +-1), not (45, 0, 45)
            self.assertEqual((n[0], n[1]), (0, 0))

    def test_unplaced_texture_is_counted(self):
        pr = _record([([(7, 1, 1)], [_quad()])])
        st = collections.Counter()
        a = L.convert_model(pr, _Resolver({}), stats=st)
        self.assertEqual(st['textures without a placement'], 1)
        self.assertEqual(st['models with an unplaced texture'], 1)
        self.assertEqual(MA.build_alms(a)[:4], b'ALMS')


class VerifyTest(unittest.TestCase):
    def test_identical_models_are_byte_identical(self):
        pr = _record([([(7, 1, 1)], [_quad()])])
        data = MA.build_alms(L.convert_model(pr, _Resolver({7: [_block()]})))
        r = V.compare_models(data, data)
        self.assertEqual(r['verdict'], 'byte-identical')
        self.assertTrue(r['structure'])
        self.assertEqual(r['unmatched'], 0)

    def test_moved_uv_is_geometry_only(self):
        pr = _record([([(7, 1, 1)], [_quad()])])
        a = MA.build_alms(L.convert_model(pr, _Resolver({7: [_block(x=100)]})))
        b = MA.build_alms(L.convert_model(pr, _Resolver({7: [_block(x=300)]})))
        r = V.compare_models(a, b)
        self.assertEqual(r['verdict'], 'geometry')
        self.assertTrue(r['geom_equal'])
        self.assertFalse(r['uv_all_near'])

    def test_missing_triangle_differs(self):
        full = _record([([(7, 1, 1)], [_quad()])])
        tri = _record([([(7, 1, 1)], [_packet(3, [False] * 3, list(_POS[:3]), _UV[:3])])])
        a = MA.build_alms(L.convert_model(full, _Resolver({7: [_block()]})))
        b = MA.build_alms(L.convert_model(tri, _Resolver({7: [_block()]})))
        self.assertEqual(V.compare_models(a, b)['verdict'], 'differs')


class PlanTest(unittest.TestCase):
    def test_plan_covers_every_token_once(self):
        for archive, n_tokens in (('YamanoteAModel', 5107), ('ChuoModel', 14030)):
            plan = L.plan_models(archive)
            keys = [k for _, _, items in plan for _, k in items]
            self.assertEqual(len(keys), len(set(keys)))
            self.assertEqual(len(keys), n_tokens)


@_env.need_tree
@_env.need_arm
@unittest.skipUnless(PLACEMENT and os.path.isdir(PLACEMENT or ''), 'placement maps not available')
class RealDataTest(unittest.TestCase):
    def test_yamanote_a_sample(self):
        from aar import libaar
        pl = L.PlacementIndex(PLACEMENT, 'YamanoteAModel', 'D')
        with open(os.path.join(_env.ARM_DATA, 'YamanoteAModel.aar'), 'rb') as f:
            arm = dict((e.id, e) for e in libaar.parse_aar(f.read()).entries)
        packdir, area, items = L.plan_models('YamanoteAModel')[0]
        items = items[:60]
        out = L.convert_area(_env.TREE, pl, packdir, area, items)
        self.assertEqual(len(out), 2 * len(items))
        geom = 0
        for kind, eid, name, data in out:
            self.assertIn(eid, arm)
            if kind == 'aod':
                if len(arm[eid].data) == 84:                    # the single-mesh definition (the 4 multi-mesh ones are 160 bytes)
                    self.assertEqual(data, arm[eid].data)
                continue
            geom += bool(V.compare_models(data, arm[eid].data)['geom_equal'])
        self.assertGreaterEqual(geom, 54)                      # measured 98 % on the whole archive


if __name__ == '__main__':
    unittest.main()
