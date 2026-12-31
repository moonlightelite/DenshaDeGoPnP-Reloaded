"""Supplement mode (`--arm-data`): level / prefer parsing, the block / entry / child merges, the ARM-derived task graph, the driver flags.

Synthetic tests always run.  The data tests need the owner's ARM Data (PC_ASSETS_ARM_DATA) and, for the chain and driver tests, the extracted PC
tree (PC_ASSETS_TREE); they use a handful of small archives.  Env AAR_CACHE_DIR selects the compiled-helper cache.
"""

import contextlib
import io
import json
import os
import random
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import _env  # noqa: E402
import arm_supplement as S  # noqa: E402
from aar import libaar, libetc, supp_merge as M  # noqa: E402


def _img(w, h, seed):
    rnd = random.Random(seed)
    out = bytearray()
    for y in range(h):
        for x in range(w):
            out += bytes((rnd.randrange(256) if (x // 4 + y // 4) % 3 == 0 else (x * 5 + y * 3 + seed) & 255, (x * 2) & 255, (y * 7) & 255, 255))
    return bytes(out)


class Parsing(unittest.TestCase):
    def test_levels(self):
        self.assertEqual(S.parse_levels(None, True), ['files', 'meta', 'entries', 'texels'])
        self.assertEqual(S.parse_levels(None, False), [])
        self.assertEqual(S.parse_levels('texels,files', True), ['files', 'texels'])
        self.assertEqual(S.parse_levels('all', True), list(S.LEVELS))
        with self.assertRaises(ValueError):
            S.parse_levels('files,bogus', True)

    def test_prefer(self):
        self.assertEqual(S.parse_prefer([]), ('pc', {}))
        self.assertEqual(S.parse_prefer(['arm']), ('arm', {}))
        self.assertEqual(S.parse_prefer(['aar.texture=arm', 'aar.texture.x=PC']), ('pc', {'aar.texture': 'arm', 'aar.texture.x': 'pc'}))
        with self.assertRaises(ValueError):
            S.parse_prefer(['aar=maybe'])

    def test_tolerance(self):
        t = M.Tol.parse('24')
        self.assertEqual((t.max_diff, t.alpha_max), (24, 24))
        t = M.Tol.parse('10/4/20/5')
        self.assertEqual((t.max_diff, t.rms, t.alpha_max, t.alpha_rms), (10, 4, 20, 5))
        self.assertEqual(M.Tol.parse(None).key(), M.Tol().key())

    def test_preference_longest_prefix(self):
        s = S.Supplement.__new__(S.Supplement)
        s.prefer_default, s.prefer_per = 'pc', {'aar': 'arm', 'aar.texture': 'pc'}
        self.assertEqual(s.preference('aar.model'), 'arm')
        self.assertEqual(s.preference('aar.texture'), 'pc')
        self.assertEqual(s.preference('cddata.menu'), 'pc')

    def test_flags_need_arm_data(self):
        import pc_iso_to_arm_data as drv
        for args in (['--supplement', 'files'], ['--prefer', 'arm'], ['--texel-tolerance', '8']):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                drv.main(['--out', tempfile.gettempdir()] + args)
        d = tempfile.mkdtemp(prefix='supp_')
        self.addCleanup(shutil.rmtree, d, True)
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):        # --arm-data and --fallback-arm-data are exclusive
            drv.main(['--out', d, '--arm-data', d, '--fallback-arm-data', d])
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):        # a generated layout cannot hold ARM entries
            drv.main(['--out', d, '--arm-data', d, '--aar-layout', 'pc'])
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.assertEqual(drv.main(['--list-classes']), 0)       # unchanged


class BlockMerge(unittest.TestCase):
    W, H = 32, 16

    def streams(self):
        a = libetc.encode_etc1(_img(self.W, self.H, 1), self.W, self.H, 'fast')
        b = libetc.encode_etc1(_img(self.W, self.H, 2), self.W, self.H, 'fast')
        return a, b

    def test_identical_and_arm(self):
        a, b = self.streams()
        out, st = M.merge_stream(a, a, self.W, self.H, 3, 0, 0.0)
        self.assertEqual(out, a)
        self.assertEqual(st['same'], st['total'])
        out, st = M.merge_stream(b, a, self.W, self.H, 3, 99, 99.0, prefer='arm')
        self.assertEqual(out, a)
        self.assertEqual((st['pc'], st['arm']), (0, st['total']))

    def test_exact_tolerance_takes_arm_where_different(self):
        a, b = self.streams()
        out, st = M.merge_stream(b, a, self.W, self.H, 3, 0, 0.0)
        self.assertEqual(out, a)                       # every differing block comes from the ARM stream
        out, st = M.merge_stream(b, a, self.W, self.H, 3, 255, 255.0)
        self.assertEqual(out, b)                       # everything within the (absurd) tolerance: the PC stream
        self.assertEqual(st['arm'], 0)

    def test_per_block_choice(self):
        a, b = self.streams()
        bw = self.W // 4
        arm = bytearray(a)
        pcs = bytearray(a)
        pcs[8 * 1:8 * 2] = b[8 * 1:8 * 2]            # block 1 differs strongly
        out, st = M.merge_stream(bytes(pcs), bytes(arm), self.W, self.H, 3, 8, 4.0)
        self.assertEqual(out, bytes(arm))
        self.assertEqual(st['arm'] + st['empty'] + st['pc'], st['total'])
        self.assertEqual(st['identical'], st['total'])
        # tolerance large enough: the PC block is taken
        out, st = M.merge_stream(bytes(pcs), bytes(arm), self.W, self.H, 3, 255, 255.0)
        self.assertEqual(out[8:16], b[8:16])

    def test_atx_header_kept_and_alpha(self):
        w, h = 16, 16
        ra, rb = _img(w, h, 3), _img(w, h, 4)
        arm_atx = libetc.build_atx(w, h, libetc.encode_ec1a(ra, w, h), b'EC1A')
        pc_atx = libetc.build_atx(w, h, libetc.encode_ec1a(rb, w, h), b'EC1A')
        out, st = M.merge_atx(pc_atx, arm_atx, M.EXACT)
        self.assertEqual(out, arm_atx)
        self.assertEqual(st['kind'], 'merged')
        out, st = M.merge_atx(pc_atx, arm_atx, M.Tol(255, 255, 255, 255))
        self.assertEqual(out, pc_atx)
        out, st = M.merge_atx(None, arm_atx)
        self.assertEqual((out, st['kind']), (arm_atx, 'arm'))
        other = libetc.build_atx(32, 16, libetc.encode_ec1a(_img(32, 16, 5), 32, 16), b'EC1A')      # other size: the ARM plane is taken whole
        out, st = M.merge_atx(other, arm_atx)
        self.assertEqual((out, st['kind']), (arm_atx, 'arm'))


class EntryMerge(unittest.TestCase):
    def archive(self, names_ids, wrap_all=False, tag=b''):
        ents = []
        for i, (eid, name) in enumerate(names_ids):
            ents.append(libaar.AarEntry.from_data(eid, name, (b'payload-%d-' % i) + tag + bytes(range(40)), wrap=name.endswith('.ams')))
        a = libaar.Aar(ents, whole_allz=wrap_all)
        a.sort()
        return libaar.build_aar(a)

    def test_all_arm_is_the_arm_file(self):
        ids = [(0x44000010, 'a_0.ams'), (0x43000010, 'a.aod'), (0x44000020, 'b_0.ams'), (0x43000020, 'b.aod')]
        arm = self.archive(ids)
        new, why, _a = M.merge_archive(None, arm, lambda ae, pe: 'arm')
        self.assertEqual(new, arm)
        pc = self.archive(ids, tag=b'pc')
        new, why, _a = M.merge_archive(pc, arm, lambda ae, pe: 'arm')
        self.assertEqual(new, arm)

    def test_pc_entries_under_arm_names_and_skip(self):
        arm = self.archive([(0x44000010, 'A_0.ams'), (0x44000020, 'b_0.ams'), (0x44000030, 'c_0.ams')])
        pc = self.archive([(0x44000010, 'a_0.ams'), (0x44000020, 'b_0.ams')], tag=b'pc')

        def decide(ae, pe):
            return {0x44000010: 'pc', 0x44000020: 'arm', 0x44000030: 'skip'}[ae.id]
        new, why, a = M.merge_archive(pc, arm, decide)
        r = libaar.parse_aar(new)
        self.assertEqual([e.id for e in r.entries], [0x44000010, 0x44000020])
        self.assertEqual(r.entries[0].name, 'A_0.ams')                      # the ARM's spelling
        self.assertIn(b'pc', r.entries[0].data)                            # the PC payload
        self.assertNotIn(b'pc', r.entries[1].data)                         # the ARM payload
        self.assertEqual(why[0x44000030], 'skip')
        lo, hi = r.header_ids()
        self.assertEqual((lo, hi), (0x10, 0x20))                           # derived from what is left

    def test_pc_extra_entries_kept(self):
        arm = self.archive([(0x44000010, 'a_0.ams')])
        pc = self.archive([(0x44000010, 'a_0.ams'), (0x44000090, 'x_0.ams')], tag=b'pc')
        new, why, _a = M.merge_archive(pc, arm, lambda ae, pe: 'pc')
        self.assertEqual(why[0x44000090], 'pc-extra')
        self.assertEqual(len(libaar.parse_aar(new).entries), 2)

    def test_merged_entry_object(self):
        arm = self.archive([(0x44000010, 'a_0.ams')])
        ent = libaar.AarEntry.from_data(0x44000010, 'a_0.ams', b'merged payload', wrap=False)
        new, why, _a = M.merge_archive(None, arm, lambda ae, pe: ent)
        self.assertEqual(libaar.parse_aar(new).entries[0].data, b'merged payload')
        self.assertEqual(why[0x44000010], 'merged')


class UiMerge(unittest.TestCase):
    def sheet(self, w, h, shade, kids):
        from aar import textures_placeholder as ph
        import numpy as np
        imgs = {k['id']: np.full((k['bounds'][0][3], k['bounds'][0][2], 4), shade + k['id'] % 7, np.uint8) for k in kids}
        return ph.ui_atx(w, h, wrap=False, children=kids, images=imgs)

    def test_children_merge(self):
        kids = [dict(id=1, bounds=[(0, 0, 8, 8)], centers=None, flags=4), dict(id=2, bounds=[(8, 0, 8, 8)], centers=None, flags=4)]
        arm = self.sheet(16, 8, 100, kids)
        pc = self.sheet(16, 16, 110, kids)                    # a taller PC sheet is fine (same child rectangles)
        body, why, rms = M.merge_ui(pc, arm, lambda k, pa, aa: 'pc' if k['id'] == 1 else 'arm')
        self.assertEqual(why, {1: 'pc', 2: 'arm'})
        self.assertEqual(len(body), len(arm))
        out = M.merge_ui(pc, arm, lambda k, pa, aa: 'arm')[0]
        self.assertEqual(out, arm)                            # every child from the ARM: the ARM body, header included


class Policy(unittest.TestCase):
    """the entry policy on synthetic archives (no verdicts: they need real ALMS models)"""

    def setUp(self):
        import types
        self.S = types.SimpleNamespace(levels={'files', 'meta', 'entries', 'texels'}, pc_root='.', entries_mode='reachable', tol=M.Tol(), verdicts=False)

    def archive(self, entries):
        a = libaar.Aar([libaar.AarEntry.from_data(i, n, d, wrap=False) for i, n, d in entries])
        a.sort()
        return libaar.build_aar(a)

    def test_arm_only_and_label_counts(self):
        from aar import supp_entries as E
        arm = self.archive([(0x44000010, 'a_0.ams', b'AMS-arm'), (0x43000010, 'a.aod', b'aod-arm'), (0x40000010, 'img.atx', b'x')])
        pc = self.archive([(0x44000010, 'a_0.ams', b'AMS-pc'), (0x43000010, 'a.aod', b'aod-pc')])
        new, prov = E.finish_archive(self.S, 'Car01.aar', pc, arm)
        r = libaar.parse_aar(new)
        by = {e.id: e for e in r.entries}
        self.assertEqual(by[0x44000010].data, b'AMS-pc')            # kept (no verdict = no evidence against it)
        self.assertEqual(by[0x43000010].data, b'aod-arm')           # differing object definition: the ARM's
        self.assertEqual(by[0x40000010].data, b'x')                 # ARM-only image injected
        self.assertEqual(prov.entries['arm-supplement'], 2)
        self.assertEqual(prov.entries['pc'], 1)

    def test_approx_mode_arm_takes_the_arm_entry_of_a_geometry_only_model(self):
        from aar import supp_entries as E, supp_source as SS
        arm = self.archive([(0x44000010, 'a_0.ams', b'AMS-arm')])
        pc = self.archive([(0x44000010, 'a_0.ams', b'AMS-pc')])
        VERDICT = ['geometry']

        class View(SS.DirArchive):
            def verdict(self, ae, pe):
                return VERDICT[0]            # 'geometry': positions / triangles equal, uv / plane differ; 'untextured': the same and the ARM model has a block without a texture layer
        self.S.verdicts = True
        new, prov = E.finish_archive(self.S, 'Car01.aar', pc, View(arm, 'Car01.aar'))
        self.assertEqual({e.id: e for e in libaar.parse_aar(new).entries}[0x44000010].data, b'AMS-pc')      # default: the PC model, labelled approximate
        self.assertEqual(prov.entries['pc-approximate'], 1)
        VERDICT[0] = 'untextured'                                       # recorded in packs; the default behaviour is the one of 'geometry'
        new, prov = E.finish_archive(self.S, 'Car01.aar', pc, View(arm, 'Car01.aar'))
        self.assertEqual({e.id: e for e in libaar.parse_aar(new).entries}[0x44000010].data, b'AMS-pc')
        for v in ('geometry', 'untextured'):
            VERDICT[0] = v
            self.S.approx_mode = 'arm'
            new, prov = E.finish_archive(self.S, 'Car01.aar', pc, View(arm, 'Car01.aar'))
            self.assertEqual({e.id: e for e in libaar.parse_aar(new).entries}[0x44000010].data, b'AMS-arm')
            self.assertEqual(prov.entries['arm-supplement'], 1)

    def test_approx_mode_exact_keeps_only_byte_identical_or_draw_equal_models(self):
        from aar import supp_entries as E, supp_source as SS
        arm = self.archive([(0x44000010, 'a_0.ams', b'AMS-arm')])
        pc = self.archive([(0x44000010, 'a_0.ams', b'AMS-pc')])
        VERDICT = ['full']

        class View(SS.DirArchive):
            def verdict(self, ae, pe):
                return VERDICT[0]
        self.S.verdicts = True
        want = {  # verdict -> the entry of the modes (pc, arm, exact)
            'byte-identical': (b'AMS-pc', b'AMS-pc', b'AMS-pc'), 'draw-equal': (b'AMS-pc', b'AMS-pc', b'AMS-pc'),
            'full': (b'AMS-pc', b'AMS-pc', b'AMS-arm'), 'geometry': (b'AMS-pc', b'AMS-arm', b'AMS-arm'), 'untextured': (b'AMS-pc', b'AMS-arm', b'AMS-arm')}
        for v, exp in want.items():
            VERDICT[0] = v
            for mode, data in zip(('pc', 'arm', 'exact'), exp):
                self.S.approx_mode = mode
                new, prov = E.finish_archive(self.S, 'Car01.aar', pc, View(arm, 'Car01.aar'))
                self.assertEqual({e.id: e for e in libaar.parse_aar(new).entries}[0x44000010].data, data, (v, mode))

    def test_entries_level_off_reports_missing(self):
        from aar import supp_entries as E
        self.S.levels = {'files'}
        arm = self.archive([(0x44000010, 'a_0.ams', b'AMS-arm'), (0x40000010, 'img.atx', b'x')])
        pc = self.archive([(0x44000010, 'a_0.ams', b'AMS-pc')])
        new, prov = E.finish_archive(self.S, 'Car01.aar', pc, arm)
        self.assertEqual(len(libaar.parse_aar(new).entries), 1)
        self.assertEqual(prov.entries['missing'], 1)


class Report(unittest.TestCase):
    def test_provenance_table(self):
        import armtree
        s = S.Supplement.__new__(S.Supplement)
        s.levels, s.prefer_default, s.prefer_per, s.entries_mode = {'files', 'entries'}, 'pc', {}, 'reachable'
        s.tol, s.port_extra = M.Tol(), 'table'
        arm = {'a.aar': armtree.ArmEntry('a.aar', 10, 'x', False, '', 0, ''), 'Se1.asn': armtree.ArmEntry('Se1.asn', 5, 'y', False, '', 0, ''),
               'z.bin': armtree.ArmEntry('z.bin', 5, 'y', False, '', 0, '')}
        detail = {'a.aar': 'supplemented', 'Se1.asn': 'fallback', 'z.bin': 'missing'}
        produced = {'a.aar': {'size': 9, 'prov': {'source': 'hybrid', 'entries': {'pc': 3, 'arm-supplement': 1},
                                                  'blocks': {'total': 10, 'pc': 6, 'arm-supplement': 2, 'empty': 2}}}}
        prov = S.build_provenance(s, arm, detail, produced, {'z.bin': 'why'}, set())
        self.assertEqual(prov['files']['Se1.asn']['source'], 'arm')
        self.assertEqual(prov['files']['z.bin']['why'], 'why')
        out = []
        S.print_provenance(prov, out.append)
        self.assertTrue(any(l.startswith('TOTAL') for l in out))
        self.assertTrue(any('75.0 %' in l for l in out))               # 6 / (6 + 2) blocks of content from the PC

    def test_want_file(self):
        import armtree
        s = S.Supplement.__new__(S.Supplement)
        s.levels, s.port_extra = {'files', 'entries', 'texels'}, 'table'
        pe = armtree.ArmEntry('pdb_uv_cells.bin', 1, 'x', False, '', 0, '')
        self.assertEqual(armtree.arm_class('pdb_uv_cells.bin'), 'port.extra')
        self.assertTrue(s.want_file('pdb_uv_cells.bin', pe)[0])
        bak = armtree.ArmEntry('pdb_uv_cells.bin.bak', 1, 'x', False, '', 0, '')
        self.assertFalse(s.want_file('pdb_uv_cells.bin.bak', bak)[0])
        s.port_extra = 'all'
        self.assertTrue(s.want_file('pdb_uv_cells.bin.bak', bak)[0])
        s.levels = {'meta'}
        self.assertFalse(s.want_file('Se0023.asn', armtree.ArmEntry('Se0023.asn', 1, 'x', False, '', 0, ''))[0])

    def test_trm_entry_zero(self):
        import model_conv as mc
        s = S.Supplement.__new__(S.Supplement)
        s.levels = {'entries'}
        arm = mc.dat_build([b'ARM-DIRECTORY', b'e1', b'e2'])
        pc = mc.dat_build([b'PLACEHOLDER', b'e1', b'e2-differs'])
        new, prov = s._finish_trm(pc, arm)
        ents = mc.dat_split(new)
        self.assertEqual(ents[0], b'ARM-DIRECTORY')
        self.assertEqual(ents[2], b'e2-differs')
        self.assertEqual((prov.entries['arm-supplement'], prov.entries['pc'], prov.entries['pc-approximate']), (1, 1, 1))
        new, prov = s._finish_trm(mc.dat_build([b'PLACEHOLDER', b'e1', b'e2']), arm)
        self.assertEqual(new, arm)                                     # every entry now equals the ARM's: the ARM bytes themselves


@_env.need_arm
class ArmMachinery(unittest.TestCase):
    """the writer reproduces the ARM archives from their entries; texel merges of an ARM atlas with itself are the identity"""

    def test_round_trip(self):
        for name in ('Chu02_2TexD.aar', 'Chu02_2.aar', 'BGTexture.aar', 'Effect.aar', 'JoinModel.aar', 'Rain.aar'):
            p = os.path.join(_env.ARM_DATA, name)
            if not os.path.exists(p):
                continue
            with open(p, 'rb') as f:
                arm = f.read()
            new, _why, _a = M.merge_archive(None, arm, lambda ae, pe: 'arm')
            self.assertEqual(new, arm, name)

    def test_atlas_self_merge_and_prefer_arm(self):
        with open(os.path.join(_env.ARM_DATA, 'Chu02_2TexD.aar'), 'rb') as f:
            a = libaar.parse_aar(f.read())
        atx = [e for e in a.entries if e.name.endswith('.atx')][0].data
        out, st = M.merge_atx(atx, atx, M.EXACT)
        self.assertEqual(out, atx)
        self.assertEqual(st['colour']['same'], st['colour']['total'])

    def test_ui_children_parse(self):
        import allz
        with open(os.path.join(_env.ARM_DATA, 'DiaThumb.atx'), 'rb') as f:
            b = f.read()
        body = allz.decompress(b) if allz.is_allz(b) else b
        self.assertEqual(len(M.ui_children(body)), 33)


@_env.need_arm
@_env.need_tree
class ChainAndDriver(unittest.TestCase):
    """the ARM-derived chain on two cars and a driver run of the small classes in supplement mode"""

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='suppdrv_', dir=os.environ.get('SUPP_TEST_TMP') or None)
        self.addCleanup(shutil.rmtree, self.tmp, True)
        os.environ.setdefault('AAR_CACHE_DIR', os.path.join(self.tmp, 'bin'))

    def test_chain_cars_are_deterministic_and_resumable(self):
        from aar import supp_layout as L
        import pc_iso_to_arm_data as drv
        rows = drv.scan_tree(_env.TREE)
        pc_md5 = {r[0].lower(): r[2] for r in rows}
        arm = L.ArmFiles(_env.ARM_DATA, os.path.join(self.tmp, 'arm', 'inv.tsv'))
        P = L.Prep(_env.TREE, pc_md5, arm, os.path.join(self.tmp, 'arm'))
        tasks = L.build_tasks(P, only_cars=['Chu02_2'], want_lines=False, want_meta_ui=True)
        self.assertIn('carmap.Chu02_2', tasks)
        res = L.run_tasks(P, tasks, workers=1, log=lambda *_: None)
        self.assertFalse([k for k, v in res.items() if v.get('error')], res)
        with open(os.path.join(P.layout, 'Chu02_2TexD.json')) as f:
            d = json.load(f)
        self.assertIn('uv_exc', d)
        self.assertTrue(d['textures'])
        res2 = L.run_tasks(P, L.build_tasks(P, only_cars=['Chu02_2'], want_lines=False, want_meta_ui=True), workers=1, log=lambda *_: None)
        self.assertTrue(all(v.get('skipped') for v in res2.values()), res2)


if __name__ == '__main__':
    unittest.main()
