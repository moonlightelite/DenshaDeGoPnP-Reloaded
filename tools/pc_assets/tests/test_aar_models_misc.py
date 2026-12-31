"""aar.models_misc: BG, Effect, Rain and JoinModel archives (module W1).

Synthetic tests always run.  Real-data tests need the extracted PC tree (PC_ASSETS_TREE) and the ARM Data
(PC_ASSETS_ARM_DATA); the Join test also needs module B's placement maps (PC_ASSETS_AAR_PLACEMENT = directory with
JoinTextureD<k>.json).  Only counts and thresholds live in this file.
"""

import os
import unittest

import _env
from aar import libalms
from aar import models_misc as M


class SyntheticTest(unittest.TestCase):
    def test_snap_uv(self):
        # the PS2 value is floor(f * 4096), the ARM value round(f * 4096), f on the 1/100 grid
        self.assertEqual(M.snap_uv(81), 82)
        self.assertEqual(M.snap_uv(245), 246)
        self.assertEqual(M.snap_uv(3317), 3318)
        self.assertEqual(M.snap_uv(3932), 3932)
        self.assertEqual(M.snap_uv(4014), 4014)
        self.assertEqual(M.snap_uv(4096), 4096)
        self.assertEqual(M.snap_uv(0), 0)
        self.assertEqual(M.snap_uv(1536), 1536)          # not on the grid: unchanged
        self.assertEqual(M.snap_uv(2041), 2041)

    def test_recover_source(self):
        import struct
        f = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
        z = f(0.49875 * 1.005)                           # what the PS2 exporter stored
        self.assertEqual(M.recover_source(z), f(0.49875))
        self.assertNotEqual(M.recover_source(z), f(f(z) / f(1.005)))
        self.assertEqual(M.recover_source(f(0.0)), 0.0)

    def test_alod(self):
        b = M.make_alod(0x530010)
        self.assertEqual(len(b), 108)
        a = libalms.parse_alod(b)
        self.assertEqual(libalms.alod_mesh_keys(a), [0x530010])
        self.assertEqual(a.names, ['ParentNodeID', 'Texture0ID', 'MeshID'])

    def test_quad_model(self):
        tris = M._quad(2.0, 1.0, 0.5, False)
        m = M.build_model([(0, tris)], [0x530020], [M._mat(0)], 1, colour=0x8888)
        data = libalms.build_alms(m)
        p = libalms.parse_alms(data)
        self.assertEqual(len(p.blocks), 1)
        self.assertEqual(len(p.blocks[0].pos), 4)
        self.assertEqual(p.blocks[0].index, [0, 1, 2, 0, 2, 3])
        self.assertEqual(p.blocks[0].colour, [0x8888] * 4)
        self.assertEqual(p.materials[0].raw.hex(), 'b2040000000000000000000000000000')
        # the position law: the quad corners come back within one quantisation step
        q = p.sphere[3] / 32767.0
        want = sorted(set(v[0] for t in tris for v in t))
        got = sorted(set(tuple(round(c, 3) for c in pt) for pt in p.positions(p.blocks[0])))
        for w, g in zip(want, got):
            self.assertTrue(max(abs(x - y) for x, y in zip(w, g)) <= 1.01 * q + 1e-3)
        # the planar centre rule: z = 0 plane gives -0.0, a plane at z = 0.5 does not
        self.assertEqual(str(M.build_model([(0, M._quad(1, 1, 0.0, False))], [1], [M._mat(0)], 0).sphere[2]), '-0.0')
        self.assertEqual(str(M.build_model([(0, tris)], [1], [M._mat(0)], 0).sphere[2]), '0.5')

    def test_double_sided_quad(self):
        tris = M._quad(1.0, 1.0, 0.0, True)
        self.assertEqual(len(tris), 4)

    def test_catalog(self):
        self.assertEqual(len(M.EFFECT_CATALOG), 23)
        self.assertEqual(len(set(r[0] for r in M.EFFECT_CATALOG)), 23)
        self.assertEqual(M.effect_key(0), 0x530000)
        self.assertEqual(M.effect_key(22), 0x530160)
        for n in M.EFFECT_PC:
            self.assertIn(n, [r[0] for r in M.EFFECT_CATALOG])
        # every catalog name is either PC sourced or has a stand-in
        for r in M.EFFECT_CATALOG:
            self.assertTrue(r[0] in M.EFFECT_PC or r[0] in M.PLACEHOLDERS, r[0])
        self.assertEqual(len(M.EFFECT_AIG_ORDER), 22)

    def test_join_tokens(self):
        self.assertEqual(len(M.JOIN_TOKENS[0]), 89)
        self.assertEqual(len(M.JOIN_TOKENS[1]), 80)
        keys = set(M.JOIN_TOKENS[0]) | set(M.JOIN_TOKENS[1])
        self.assertEqual(len(keys), 92)
        for k in keys:
            self.assertTrue(k >> 16 in (0x80, 0x81))
            self.assertEqual(k & 7, 0)


@_env.need_tree
class PcDataTest(unittest.TestCase):
    def test_bg_models(self):
        for name, spec in M.BG_MODELS.items():
            m = M.convert_bg(_env.TREE, name)
            self.assertEqual([len(b.pos) for b in m.blocks], {'bace': [17, 108], 'zyama00': [36], 'zyama01': [36]}[name])
            self.assertEqual([len(b.index) // 3 for b in m.blocks], {'bace': [16, 160], 'zyama00': [32], 'zyama01': [32]}[name])
            self.assertEqual(m.texture_ids, list(spec[3]))
        # the dome has radius 400 (PS2 402 / 1.005)
        m = M.convert_bg(_env.TREE, 'bace')
        self.assertAlmostEqual(m.sphere[3], 400.0, delta=0.01)

    def test_effect_models(self):
        for name in M.EFFECT_PC:
            m, origin = M.convert_effect(_env.TREE, name)
            self.assertEqual(origin, 'pc')
            libalms.build_alms(m)
        m, origin = M.convert_effect(_env.TREE, 'rain3D050')
        self.assertEqual((len(m.blocks[0].pos), len(m.blocks[0].index) // 3), (600, 200))
        m, origin = M.convert_effect(_env.TREE, 'sun')
        self.assertEqual(origin, 'placeholder')

    def test_join_key_rule(self):
        keys = M.join_key_rule(_env.TREE)
        for area in (0, 1):
            names = M.join_names(_env.TREE, area)
            for slot, tok in enumerate(M.JOIN_TOKENS[area]):
                self.assertEqual(keys[names[slot]], tok)


def _placement():
    d = os.environ.get('PC_ASSETS_AAR_PLACEMENT')
    return d if d and os.path.isdir(d) else None


@_env.need_tree
@_env.need_arm
class AgainstArmTest(unittest.TestCase):
    def _arm(self, name):
        with open(os.path.join(_env.ARM_DATA, name + '.aar'), 'rb') as f:
            return f.read()

    def test_bg_archives(self):
        for n in ('BG', 'BG0', 'BG1'):
            res = M.verify_archive(M.build_bg_archive(_env.TREE, n), self._arm(n))
            self.assertEqual(len(res), 2)
            for k, v in res.items():
                if k.endswith('.aod'):
                    self.assertEqual(v, 'byte-identical')
                else:
                    self.assertTrue(v.startswith('full'), v)

    def test_effect_and_rain(self):
        data = M.build_archive('Effect', [(i, n, d) for i, n, d, _o in M.effect_model_entries(_env.TREE)])
        res = M.verify_archive(data, self._arm('Effect'))
        self.assertEqual(sum(1 for k, v in res.items() if k.endswith('.aod') and v == 'byte-identical'), 23)
        pc = [n + '_0.ams' for n in M.EFFECT_PC]
        good = [res[n] for n in pc if res[n].split('+')[0] in ('full', 'byte-identical')]
        self.assertEqual(len(good), 8)
        self.assertGreaterEqual(sum(1 for n in pc if res[n] == 'byte-identical'), 3)
        rain = M.build_archive('Rain', [(i, n, d) for i, n, d, _o in M.rain_model_entries(_env.TREE)])
        rres = M.verify_archive(rain, self._arm('Rain'))
        self.assertEqual(sorted(v.split('+')[0] for v in rres.values()), ['byte-identical'] * 3 + ['full'])

    @unittest.skipUnless(_placement(), 'placement maps not available')
    def test_join(self):
        try:
            from aar import models_lines as L
        except ImportError:
            self.skipTest('models_lines not available')
        data = M.build_join_archive(_env.TREE, L.PlacementIndex(_placement(), 'JoinModel', 'D'))
        res = M.verify_archive(data, self._arm('JoinModel'))
        ams = [v for k, v in res.items() if k.endswith('.ams') and v != 'missing']
        self.assertEqual(len(ams), 92)
        self.assertEqual(sum(1 for k, v in res.items() if k.endswith('.aod') and v == 'byte-identical'), 92)
        self.assertGreaterEqual(sum(1 for v in ams if v.split('+')[0] in ('full', 'byte-identical')), 55)
        self.assertEqual(sum(1 for v in res.values() if v == 'missing'), 262)       # 131 ams / aod pairs: rails, walls


if __name__ == '__main__':
    unittest.main()
