"""Tests of tools/pc_assets/aar/models_draw.py (decode-level render equivalence of two ALMS entries) and of the --supplement-approx policy that uses it.

Synthetic tests always run.  With the owner's ARM Data (PC_ASSETS_ARM_DATA) one archive's entries are re-serialised with another vertex numbering and
the equivalence is checked on real models.
"""

import os
import random
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

from aar import libaar, libalms, models_draw as D  # noqa: E402
import _env  # noqa: E402


def quad_model(sphere=(0.5, 1.0, -2.0, 10.0), shift=0, normal=(0, 64, 0), order=(0, 1, 2, 0, 2, 3), uv_shift=0):
    pos = [(-1000 + shift, -1000, 5), (1000, -1000, 5), (1000, 1000, 5), (-1000, 1000, 5)]
    nrm = [normal] * 4
    uv = [(100 + uv_shift, 100), (200, 100), (200, 200), (100, 200)]
    blk = libalms.AlmsBlock(0, pos, nrm, uv, list(order), (0.0, 0.0, 0.0, 1.5))
    return libalms.AlmsModel(sphere, [libalms.AlmsMaterial.make(0)], [0x600000], [blk], flags=1)


def renumbered(m):
    """the same drawn model with the vertices stored in another order (and the indices remapped)"""
    b = m.blocks[0]
    perm = [2, 0, 3, 1]
    inv = {old: new for new, old in enumerate(perm)}
    nb = libalms.AlmsBlock(b.material, [b.pos[o] for o in perm], [b.normal[o] for o in perm], [b.uv[o] for o in perm], [inv[i] for i in b.index], b.sphere)
    return libalms.AlmsModel(m.sphere, m.materials, m.texture_ids, [nb], m.flags)


class SyntheticTests(unittest.TestCase):
    def eq(self, a, b):
        return D.render_equal(a.build(), b.build())

    def test_identical_bytes(self):
        m = quad_model()
        self.assertEqual(self.eq(m, m), (True, 'byte-identical'))

    def test_vertex_numbering_is_not_drawn(self):
        m = quad_model()
        ok, why = self.eq(m, renumbered(m))
        self.assertTrue(ok)
        self.assertEqual(why, 'draw-identical')

    def test_triangle_rotation_is_not_drawn(self):
        self.assertEqual(self.eq(quad_model(), quad_model(order=(1, 2, 0, 2, 3, 0)))[0], True)

    def test_one_raw_step_is_drawn(self):
        self.assertEqual(self.eq(quad_model(), quad_model(shift=1)), (False, 'triangles'))

    def test_sphere_is_drawn(self):
        a, b = quad_model(), quad_model(sphere=(0.5, 1.0, -2.0, 10.000001))
        self.assertEqual(self.eq(a, b), (False, 'sphere'))

    def test_normal_is_kept_in_the_signature(self):
        self.assertEqual(self.eq(quad_model(), quad_model(normal=(0, 63, 0)))[0], False)

    def test_triangle_order_is_drawn(self):
        why = self.eq(quad_model(), quad_model(order=(0, 2, 3, 0, 1, 2)))
        self.assertEqual(why, (False, 'triangles-order'))

    def test_uv_is_drawn(self):
        self.assertEqual(self.eq(quad_model(), quad_model(uv_shift=1))[0], False)

    def test_decoded_positions_follow_the_law(self):
        m = quad_model()
        pos = D.decoded_positions(m, m.blocks[0])
        sc = libalms.ams_scale(m.sphere[3])
        self.assertAlmostEqual(pos[1][0], 1000 * sc + m.sphere[0], places=5)

    def test_unparsable_is_not_equal(self):
        self.assertEqual(D.render_equal(b'ALMS', b'ALMX')[0], False)


class PolicyTests(unittest.TestCase):
    """the --supplement-approx levels of the entry policy (aar/supp_entries.py) on recorded verdicts"""

    def test_levels(self):
        from aar import supp_entries as SE, supp_pack as SP
        self.assertEqual(SP.APPROX_RANK, {'pc': 0, 'arm': 1, 'exact': 2})

        class S:
            levels = {'meta', 'entries'}
            entries_mode = 'all'
            verdicts = True

        def decide(mode, verdict):
            S.approx_mode = mode
            pol = SE.ArchivePolicy.__new__(SE.ArchivePolicy)
            pol.S = S
            pol.entries_on = True
            pol.texels_on = False
            pol.prov = SE.Prov()
            pol.origins = {}
            pol.reach, pol.has_reach = {}, False
            pol.groups = {}
            pol.zero_uv = set()
            pol.verdicts = {1: verdict}

            class A:
                id, name = 1, 'x_0.ams'
            return pol._ams(A, A)

        for verdict, want in (('byte-identical', ('pc', 'pc', 'pc')), ('draw-equal', ('pc', 'pc', 'pc')), ('full', ('pc', 'pc', 'arm')),
                              ('geometry', ('pc', 'arm', 'arm')), ('untextured', ('pc', 'arm', 'arm')), ('differs', ('arm', 'arm', 'arm'))):
            self.assertEqual(tuple(decide(m, verdict) for m in ('pc', 'arm', 'exact')), want, verdict)


@_env.need_arm
class ArmDataTests(unittest.TestCase):
    def test_renumbered_real_models_are_draw_equal(self):
        a = libaar.parse_aar(open(os.path.join(_env.ARM_DATA, 'Effect.aar'), 'rb').read())
        n = 0
        for e in a.entries:
            if not e.name.endswith('.ams'):
                continue
            m = libalms.parse_alms(e.data)
            nb = []
            for b in m.blocks:
                perm = list(range(len(b.pos)))
                random.Random(7).shuffle(perm)
                inv = {old: new for new, old in enumerate(perm)}
                nb.append(libalms.AlmsBlock(b.material, [b.pos[o] for o in perm], [b.normal[o] for o in perm], None if b.uv is None else [b.uv[o] for o in perm],
                                            [inv[i] for i in b.index], b.sphere, uv2=None if b.uv2 is None else [b.uv2[o] for o in perm],
                                            colour=None if b.colour is None else [b.colour[o] for o in perm]))
            m2 = libalms.AlmsModel(m.sphere, m.materials, m.texture_ids, nb, m.flags)
            ok, why = D.render_equal(e.data, m2.build())
            self.assertTrue(ok, (e.name, why))
            n += 1
        self.assertGreater(n, 5)


if __name__ == '__main__':
    unittest.main()
