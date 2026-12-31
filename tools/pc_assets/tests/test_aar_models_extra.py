"""aar.models_extra: the entries of the scenery model archives that the oki token tables do not index (rail models etc.).

Synthetic tests always run.  Real-data tests need the extracted PC tree (PC_ASSETS_TREE), the ARM Data
(PC_ASSETS_ARM_DATA) and module B's placement maps (PC_ASSETS_AAR_PLACEMENT = directory with
<Line>TextureD<k>.json); they skip when one is absent.  Only counts live in this file.
"""

import json
import os
import tempfile
import unittest

import _env
from aar import models_alms as MA
from aar import models_extra as X
from aar import models_lines as L

def _read_arm(name):
    from aar import libaar
    with open(os.path.join(_env.ARM_DATA, name + '.aar'), 'rb') as f:
        return libaar.parse_aar(f.read())


PLACEMENT = os.environ.get('PC_ASSETS_AAR_PLACEMENT')
need_placement = unittest.skipUnless(PLACEMENT and os.path.isdir(PLACEMENT or ''), 'placement maps not available')


class RailIdTest(unittest.TestCase):
    def test_ids_follow_the_sorted_type_list(self):
        # Yamanote: RL00A00 = 0x170000, 8 per name, 4 lods per type; type 29 follows type 27 (28 is not in the ARM)
        self.assertEqual(X.rail_key('YamanoteAModel', 0, 0), 0x170000)
        self.assertEqual(X.rail_key('YamanoteAModel', 0, 3), 0x170018)
        self.assertEqual(X.rail_key('YamanoteAModel', 27, 0), 0x170360)
        self.assertEqual(X.rail_key('YamanoteAModel', 29, 0), 0x170380)
        self.assertEqual(X.rail_key('YamanoteAModel', 31, 3), 0x1703d8)
        self.assertEqual(X.rail_key('ChuoModel', 29, 0), 0x250360)
        self.assertEqual(X.rail_key('TokaidoModel', 30, 3), 0x4603d8)
        self.assertEqual(X.rail_key('OsakaModel', 1, 0), 0x330020)

    def test_names(self):
        self.assertEqual(X.rail_name(5, 2), 'RL05C00')
        self.assertEqual(X.rail_name(30, 3), 'RL30D00')

    def test_type_tables(self):
        for arch, rows in X.RAIL_TYPES.items():
            nums = [t for t, m in rows]
            self.assertEqual(nums, sorted(set(nums)))
            srcs = [m for t, m in rows if m is not None]
            self.assertEqual(srcs, sorted(set(srcs)))               # ModelWork types are used once, in order
        self.assertEqual(len([1 for t, m in X.RAIL_TYPES['YamanoteAModel'] if m is not None]), 30)
        self.assertEqual(len([1 for t, m in X.RAIL_TYPES['ChuoModel'] if m is not None]), 27)


def _rec(x, y, w, h, tile_w, tile_h, src=None, image='im0'):
    return {'image': image, 'pc_source': 'cddata/mapdata/x/sectxm00.dat', 'pc_index': 0, 'plane': 0, 'x': x, 'y': y,
            'w': w, 'h': h, 'tile_w': tile_w, 'tile_h': tile_h, 'src_rect': src or [0, 0, w, h], 'status': 'confirmed'}


class ImageIndexTest(unittest.TestCase):
    def _index(self, planes):
        d = tempfile.mkdtemp()
        for k, (entry_id, recs) in enumerate(planes):
            doc = {'archive': 'YamanoteATextureD%d.aar' % k,
                   'planes': [{'entry': 'MergeImage.atx', 'index': 0, 'entry_id': entry_id, 'width': 4096, 'height': 4096, 'format': 'ETC1'}],
                   'images': [{'id': 'im0', 'w': 64, 'h': 64, 'refs': []}], 'textures': recs}
            with open(os.path.join(d, 'YamanoteATextureD%d.json' % k), 'w') as f:
                json.dump(doc, f)
        # the index file is not a plane map and must be ignored
        with open(os.path.join(d, 'YamanoteATextureD.index.json'), 'w') as f:
            json.dump({'images': []}, f)
        return X.ImageIndex(d, 'YamanoteAModel', 'D')

    def test_blocks_by_image_and_choose_first(self):
        ii = self._index([(0x100000, [_rec(1, 1, 128, 128, 64, 64)]), (0x10096c, [_rec(1, 1, 64, 64, 64, 64)])])
        cands = ii.blocks['im0']
        self.assertEqual([b.plane_id for b in cands], [0x100000, 0x10096c])
        # an extent of one tile is covered by both blocks: the lowest plane wins (models_lines.choose_block agrees since W1 chose COVER_ORDER = 'plane')
        self.assertEqual(X.choose_first(cands, (0, 0, 1, 1)).plane, 0)
        self.assertEqual(L.choose_block(cands, (0, 0, 1, 1)).plane, 0)
        # two tiles wide: only the 128 block covers it
        self.assertEqual(X.choose_first(cands, (0, 0, 2, 1)).plane, 0)
        # nothing covers 3 tiles: the largest lattice
        self.assertEqual(X.choose_first(cands, (0, 0, 3, 1)).plane, 0)

    def test_resolver(self):
        ii = self._index([(0x100000, [_rec(1, 1, 64, 64, 64, 64)])])
        r = ii.resolver({7: 'im0'})
        self.assertEqual(r(7, (0, 0, 1, 1)).plane_id, 0x100000)
        self.assertIsNone(r(8, (0, 0, 1, 1)))
        self.assertIsNone(ii.resolver({7: 'unknown'})(7, (0, 0, 1, 1)))


class FingerprintTest(unittest.TestCase):
    def test_match_tolerance(self):
        a = (10, 8, (0.0, 0.0, 0.0), (1.0, 1.0, 1.0))
        self.assertTrue(X.fingerprints_match(a, (10, 8, (0.003, 0.0, 0.0), (1.0, 1.0, 0.997))))
        self.assertFalse(X.fingerprints_match(a, (10, 8, (0.01, 0.0, 0.0), (1.0, 1.0, 1.0))))
        self.assertFalse(X.fingerprints_match(a, (11, 8, (0.0, 0.0, 0.0), (1.0, 1.0, 1.0))))

    def test_alms_fingerprint(self):
        from aar import libalms
        a = MA.Alms()
        a.off = (1.0, 2.0, 3.0)
        a.scale = 2.0
        a.materials.append(MA.Material.standard(0, transparent=True))
        a.tex_ids.append(0x100000)
        b = MA.Block()
        b.kind = 13
        b.raw_pos = [(0, 0, 0), (32767, 0, 0), (0, 32767, 0)]
        b.nrm = [(0, 0, 64)] * 3
        b.uv = [(0, 0), (4096, 0), (0, 4096)]
        b.idx = [0, 1, 2]
        a.blocks.append(b)
        fp = X.alms_fingerprint(libalms.parse_alms(MA.build_alms(a)))
        self.assertEqual(fp[:2], (1, 3))
        self.assertAlmostEqual(fp[2][0], 1.0, places=3)
        self.assertAlmostEqual(fp[3][0], 3.0, places=3)         # centre + radius
        self.assertAlmostEqual(fp[3][1], 4.0, places=3)


@_env.need_tree
@_env.need_arm
@need_placement
class RealDataTest(unittest.TestCase):
    def _rails(self, arch):
        from aar import models_verify as V
        ii = X.ImageIndex(PLACEMENT, arch, 'D')
        a = _read_arm(arch)
        gen = {}
        for kind, eid, nm, data in X.rail_entries(_env.TREE, arch, ii):
            gen[eid] = (nm, data)
        arm = dict((e.id, e) for e in a.entries if e.name.startswith('RL'))
        return gen, arm, V

    def test_yamanote_a_rails(self):
        gen, arm, V = self._rails('YamanoteAModel')
        self.assertEqual(len(arm), 248)                                   # 124 meshes + 124 definitions
        self.assertEqual(len(gen), 240)                                   # RL31 has no PC record
        n_full = 0
        for eid, (nm, data) in gen.items():
            e = arm[eid]                                                  # every generated id exists in the ARM
            self.assertEqual(nm, e.name)
            if (eid >> 24) == 0x43:
                self.assertEqual(data, e.data)
            else:
                r = V.compare_models(data, e.data)
                self.assertTrue(r['geom_equal'], nm)
                n_full += r['verdict'] in ('full', 'byte-identical')
        self.assertGreaterEqual(n_full, 90)

    def test_chuo_rails(self):
        gen, arm, V = self._rails('ChuoModel')
        for eid, (nm, data) in gen.items():
            self.assertIn(eid, arm)
            self.assertEqual(nm, arm[eid].name)
        self.assertEqual(len([1 for e in gen if (e >> 24) == 0x44]), 110)  # 27 types x 4 + 2 copies in the wall group

    def test_pool_finds_rail_models(self):
        pool = X.PdbPool(_env.TREE, packs=['join'])             # the smallest pack: map.dat[2] and two area packs
        a = _read_arm('YamanoteAModel')
        from aar import libalms
        e = a.by_id(0x44170000)                                           # RL00A00
        locs = pool.find(X.alms_fingerprint(libalms.parse_alms(e.data)))
        self.assertIn(('mapdat', 'join', 0, 0), locs)


    def test_join_rails(self):
        gen, arm, V = self._rails('JoinModel')
        self.assertEqual(len([1 for e in gen if (e >> 24) == 0x44]), 120)    # RL31 has no record
        self.assertEqual(X.rail_key('JoinModel', 1, 0), 0x820020)
        for eid, (nm, data) in gen.items():
            self.assertIn(eid, arm)
            self.assertEqual(nm, arm[eid].name)

    def test_empty_osaka_signal_records_take_the_same_name_record(self):
        images = X.ImageIndex(PLACEMENT, 'OsakaModel', 'D')
        ents = list(X.empty_record_entries(_env.TREE, 'OsakaModel', images))
        names = sorted(n for k, i, n, d in ents if k == 'ams')
        self.assertEqual(names, ['a0sig31_0.ams', 'a0sig41_0.ams', 'a0sig51_0.ams', 'a0sigc1_0.ams', 'a0sigs31_0.ams',
                                 'a0sigs41_0.ams', 'a0sigsc1_0.ams'])
        from aar import libalms
        for k, i, n, d in ents:
            if k == 'ams':
                self.assertGreater(len(libalms.parse_alms(d).blocks), 0)


if __name__ == '__main__':
    unittest.main()
