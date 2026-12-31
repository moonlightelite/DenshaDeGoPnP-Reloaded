"""ARM asset package (`arm_pack.py`, `aar/supp_source.py`, `aar/supp_pack.py`, `--arm-pack`).

The synthetic tests need no game data: a small ARM archive and a PC build of it are made in memory, the recorder of the directory source records
what a pack must hold, a real pack directory is written with `arm_pack.assemble`, and the archive built through the pack is compared byte for
byte with the one built from the ARM bytes (at the pack tolerance and at looser ones; tighter ones are refused; a changed PC product is refused).
The data tests (the owner's ARM Data, PC_ASSETS_ARM_DATA, and the extracted PC tree) check the real archives the same way, in a few cases.
"""

import argparse
import contextlib
import io
import json
import os
import random
import shutil
import sys
import tempfile
import types
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import _env  # noqa: E402
import arm_pack as AP  # noqa: E402
from aar import libaar, libetc, supp_entries as E, supp_merge as M, supp_pack as SP, supp_source as SS  # noqa: E402


def _img(w, h, seed, noise=0):
    rnd = random.Random(seed)
    out = bytearray()
    for y in range(h):
        for x in range(w):
            v = (x * 5 + y * 3 + seed) & 255
            if noise and rnd.random() < 0.3:
                v = (v + rnd.randrange(-noise, noise + 1)) & 255
            out += bytes((v, (x * 2) & 255, (y * 7 + seed) & 255, 255))
    return bytes(out)


def _atx(w, h, seed, noise=0):
    return libetc.build_atx(w, h, libetc.encode_ec1a(_img(w, h, seed, noise), w, h), b'EC1A')


def _bend(atx, blocks, mag):
    """an atlas file whose colour blocks `blocks` are re-encoded from a very different picture (a deviation beyond any tolerance up to ~mag)"""
    a = M.Atx(atx)
    n = (a.w // 4) * (a.h // 4)
    other = libetc.encode_ec1a(_img(a.w, a.h, 77 + mag), a.w, a.h)
    o = M.Atx(libetc.build_atx(a.w, a.h, other, b'EC1A'))
    col = bytearray(a.streams[0])
    for b in blocks:
        col[b * 8:b * 8 + 8] = o.streams[0][b * 8:b * 8 + 8]
    assert len(col) == n * 8
    return a.header + bytes(col) + a.streams[1] + a.tail


def _archive(entries, whole_allz=False):
    ents = [libaar.AarEntry.from_data(i, n, d, wrap=w) for i, n, d, w in entries]
    a = libaar.Aar(ents, whole_allz=whole_allz)
    a.sort()
    return libaar.build_aar(a)


class Synth(unittest.TestCase):
    """one synthetic ARM / PC archive pair (images and object definitions only: models need real ALMS data for their verdicts)"""

    W, H = 32, 32

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='armpack_', dir=os.environ.get('SUPP_TEST_TMP') or None)
        self.addCleanup(shutil.rmtree, self.tmp, True)
        w, h = self.W, self.H
        base = _atx(w, h, 1)
        arm_a = base                                                    # plane a: the PC composite agrees on most blocks
        pc_a = _bend(base, [3, 20], 5)                                  # two blocks far off
        arm_b = _atx(w, h, 2)                                           # plane b: the PC composite is the same picture, re-encoded with noise
        pc_b = _atx(w, h, 2, noise=6)
        arm_c = _atx(w, h, 3)                                           # plane c: the PC composite equals the ARM plane
        pc_c = arm_c
        arm_d = _atx(16, 16, 4)                                         # plane d: the PC plane has other dimensions (taken whole)
        pc_d = _atx(w, h, 4)
        self.arm = _archive([
            (0x40000001, 'a.atx', arm_a, False), (0x40000002, 'b.atx', arm_b, False), (0x40000003, 'c.atx', arm_c, False),
            (0x40000004, 'd.atx', arm_d, False), (0x40000005, 'only.atx', _atx(16, 16, 9), False),
            (0x43000001, 'same.aod', b'AOD-same', False), (0x43000002, 'diff.aod', b'AOD-arm', False),
            (0x42000001, 'img.aig', b'RAW-arm' * 20, True), (0x43000009, 'armonly.aod', b'AOD-only', False)])
        self.pc = _archive([
            (0x40000001, 'a.atx', pc_a, False), (0x40000002, 'b.atx', pc_b, False), (0x40000003, 'c.atx', pc_c, False),
            (0x40000004, 'd.atx', pc_d, False),
            (0x43000001, 'same.aod', b'AOD-same', False), (0x43000002, 'diff.aod', b'AOD-pc', False),
            (0x42000001, 'img.aig', b'RAW-arm' * 20, True), (0x43000007, 'pcextra.aod', b'AOD-extra', False)])
        self.S = types.SimpleNamespace(levels={'files', 'meta', 'entries', 'texels'}, pc_root='.', entries_mode='reachable', tol=M.Tol(),
                                       verdicts=False)

    def record(self, tol):
        """run the directory-source finish with a recorder at `tol`; -> (stage dir, merged bytes)"""
        stage = os.path.join(self.tmp, 'stage_%s' % tol.key().replace('/', '_'))
        rec = SS.Recorder(stage, tol)
        self.S.tol = tol
        view = SS.DirArchive(self.arm, 'Synth.aar', rec.archive('Synth.aar', self.arm))
        new, prov = E.finish_archive(self.S, 'Synth.aar', self.pc, view)
        return stage, new, prov

    def make_pack(self, stage, tol, media='include'):
        """a pack directory around the recorded archive (no layout / media: a minimal stage)"""
        os.makedirs(os.path.join(stage, 'layout'), exist_ok=True)
        os.makedirs(os.path.join(stage, 'meta'), exist_ok=True)
        with open(os.path.join(stage, 'layout', 'X.json'), 'w') as f:
            json.dump({'archive': 'X'}, f)
        with open(os.path.join(stage, 'meta', 'ui_children.json'), 'w') as f:
            json.dump({}, f)
        with open(os.path.join(stage, 'pc_reads.json'), 'w') as f:
            json.dump({}, f)
        with open(os.path.join(stage, 'files.json'), 'w') as f:
            json.dump({'Se1.asn': 'asn.se'}, f)
        work = os.path.join(self.tmp, 'work')
        arm_dir = os.path.join(self.tmp, 'arm')
        os.makedirs(work, exist_ok=True)
        os.makedirs(arm_dir, exist_ok=True)
        with open(os.path.join(arm_dir, 'Se1.asn'), 'wb') as f:
            f.write(b'SOUND' * 100)
        with open(os.path.join(work, 'pc_inventory.tsv'), 'w') as f:
            f.write('path\tsize\tmd5\ttype\nx.bin\t1\t00\tdata\n')
        a = argparse.Namespace(arm_data=arm_dir, entries='reachable', media=media, whole=[], aar_quality='fast', compress=None)
        out = os.path.join(self.tmp, 'pack_%s_%s' % (tol.key().replace('/', '_'), media))
        os.makedirs(out)
        from aar import supp_layout as L
        AP.assemble(a, tol, work, stage, work, out, L)
        return out

    def through_pack(self, pack, tol, pc=None):
        src = SP.PackSource(pack)
        self.S.tol = tol
        view = src.archive_view('Synth.aar', self.pc if pc is None else pc)
        return E.finish_archive(self.S, 'Synth.aar', self.pc if pc is None else pc, view)

    # -- tests ---------------------------------------------------------------------------------------------------------
    def test_pack_reproduces_the_directory_build(self):
        tol = M.Tol()
        stage, new, prov = self.record(tol)
        pack = self.make_pack(stage, tol)
        new2, prov2 = self.through_pack(pack, tol)
        self.assertEqual(new2, new)
        self.assertEqual(prov2.to_dict(), prov.to_dict())               # the provenance statistics too
        self.assertEqual(AP.cmd_verify(argparse.Namespace(pack=pack, quiet=True)), 0)

    def test_exact_pack_serves_every_tolerance_with_equal_statistics(self):
        stage, new0, prov0 = self.record(M.EXACT)
        pack = self.make_pack(stage, M.EXACT)
        n0, p0 = self.through_pack(pack, M.EXACT)
        self.assertEqual((n0, p0.to_dict()), (new0, prov0.to_dict()))
        for t in (M.Tol(8, 3, 8, 3), M.Tol(), M.Tol(255, 255, 255, 255)):
            self.S.tol = t
            ref_new, ref_prov = E.finish_archive(self.S, 'Synth.aar', self.pc, self.arm)          # from the ARM bytes
            new, prov = self.through_pack(pack, t)
            self.assertEqual(new, ref_new, t.key())
            self.assertEqual(prov.to_dict(), ref_prov.to_dict(), t.key())

    def test_looser_tolerance_than_the_pack_is_exact_tighter_is_refused(self):
        tol = M.Tol(32, 12.0, 32, 12.0)
        stage, new, prov = self.record(tol)
        pack = self.make_pack(stage, tol)
        for t in (M.Tol(48, 18, 48, 18), M.Tol(255, 255, 255, 255), M.Tol(32, 12, 40, 12)):
            self.S.tol = t
            ref_new, ref_prov = E.finish_archive(self.S, 'Synth.aar', self.pc, self.arm)
            got, got_prov = self.through_pack(pack, t)
            self.assertEqual(got, ref_new, t.key())
            self.assertEqual(got_prov.to_dict(), ref_prov.to_dict(), t.key())       # counts, deviation maxima per plane: exact too
        for t in (M.Tol(16, 6, 16, 6), M.Tol(32, 6, 32, 12), M.EXACT):
            src = SP.PackSource(pack)
            with self.assertRaises(SP.PackError) as cm:
                src.require(['files', 'meta', 'entries', 'texels'], 'reachable', t)
            self.assertIn('lower', str(cm.exception))
            self.S.tol = t
            with self.assertRaises(SP.PackError):
                E.finish_archive(self.S, 'Synth.aar', self.pc, src.archive_view('Synth.aar', self.pc))

    def test_level_subsets(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        pack = self.make_pack(stage, tol)
        for lv in ({'files'}, {'files', 'meta'}, {'entries'}, {'texels'}, {'entries', 'texels'}, {'meta', 'texels'}):
            self.S.levels = set(lv)
            self.S.tol = tol
            ref_new, ref_prov = E.finish_archive(self.S, 'Synth.aar', self.pc, self.arm)
            new, prov = E.finish_archive(self.S, 'Synth.aar', self.pc, SP.PackSource(pack).archive_view('Synth.aar', self.pc))
            self.assertEqual(new, ref_new, sorted(lv))
            self.assertEqual(prov.to_dict(), ref_prov.to_dict(), sorted(lv))

    def test_changed_pc_product_is_refused_with_the_file_name(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        pack = self.make_pack(stage, tol)
        other = _archive([(0x43000001, 'same.aod', b'AOD-different', False)])
        view = SP.PackSource(pack).archive_view('Synth.aar', other)        # the template does not depend on the PC product ...
        self.assertEqual(len(view.aar.entries), 9)
        with self.assertRaises(SP.PackMismatch) as cm:                       # ... the facts bound to it do
            E.finish_archive(self.S, 'Synth.aar', other, view)
        self.assertIn('Synth.aar', str(cm.exception))
        self.assertIn('make the pack again', str(cm.exception))

    def test_unreachable_entries_need_entries_all(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        pack = self.make_pack(stage, tol)
        src = SP.PackSource(pack)
        with self.assertRaises(SP.PackLacks):
            src.require(['meta', 'entries'], 'all', tol)
        src.require(['meta', 'entries'], 'reachable', tol)

    def test_levels_that_change_the_pc_build_are_refused(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        src = SP.PackSource(self.make_pack(stage, tol))
        for ok in (['meta', 'entries'], ['meta', 'entries', 'texels'], ['files', 'meta', 'entries'], ['files', 'meta', 'entries', 'texels']):
            src.require(ok, 'reachable', tol)
        for bad in (['files'], ['files', 'meta'], ['entries'], ['texels'], ['entries', 'texels'], ['meta', 'texels'], ['meta']):
            with self.assertRaises(SP.PackError) as cm:
                src.require(bad, 'reachable', tol)
            self.assertIn('--arm-data', str(cm.exception))

    def test_approx_level_of_the_pack_bounds_the_build(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        src = SP.PackSource(self.make_pack(stage, tol))
        lv = ['meta', 'entries']
        for made, ok, bad in (('exact', ('pc', 'arm', 'exact'), ()), ('arm', ('pc', 'arm'), ('exact',)), ('pc', ('pc',), ('arm', 'exact'))):
            src.m['params']['approx'] = made
            for a in ok:
                src.require(lv, 'reachable', tol, approx=a)
            for a in bad:
                with self.assertRaises(SP.PackLacks) as cm:
                    src.require(lv, 'reachable', tol, approx=a)
                self.assertIn('--approx-entries', str(cm.exception))
        src.m['params'].pop('approx')                                       # a pack of the older format: PC models
        with self.assertRaises(SP.PackLacks):
            src.require(lv, 'reachable', tol)                               # the default build is exact

    def test_media_exclude_is_documented(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        pack = self.make_pack(stage, tol, media='exclude')
        src = SP.PackSource(pack)
        self.assertFalse(src.has_component('media'))
        self.assertFalse(src.has_file('Se1.asn'))
        self.assertEqual(src.m['params']['media_missing'], ['Se1.asn'])
        warn = src.require(['files', 'meta', 'entries'], 'reachable', tol)
        self.assertTrue(any('no ARM-only media' in w for w in warn))
        with self.assertRaises(SP.PackLacks) as cm:
            src.file_bytes('Se1.asn')
        self.assertIn('--media exclude', str(cm.exception))
        full = SP.PackSource(self.make_pack(stage, tol, media='include'))
        self.assertTrue(full.has_file('Se1.asn'))
        self.assertEqual(full.file_bytes('Se1.asn'), b'SOUND' * 100)

    def test_pack_is_deterministic_and_info_lists_the_sizes(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        p1 = self.make_pack(stage, tol)
        shutil.rmtree(os.path.join(stage, 'x'), ignore_errors=True)
        p2 = os.path.join(self.tmp, 'again')
        os.makedirs(p2)
        a = argparse.Namespace(arm_data=os.path.join(self.tmp, 'arm'), entries='reachable', media='include', whole=[], aar_quality='fast', compress=None)
        from aar import supp_layout as L
        AP.assemble(a, tol, os.path.join(self.tmp, 'work'), stage, '.', p2, L)
        with open(os.path.join(p1, 'manifest.json')) as f1, open(os.path.join(p2, 'manifest.json')) as f2:
            m1, m2 = json.load(f1), json.load(f2)
        self.assertEqual(m1, m2)
        for c in m1['components'].values():
            with open(os.path.join(p1, c['file']), 'rb') as f1, open(os.path.join(p2, c['file']), 'rb') as f2:
                self.assertEqual(f1.read(), f2.read(), c['file'])
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.assertEqual(AP.cmd_info(argparse.Namespace(pack=p1, json=False)), 0)
        self.assertIn('layout.zip', buf.getvalue())
        self.assertIn('TOTAL', buf.getvalue())

    def test_verify_detects_damage(self):
        tol = M.Tol()
        stage, _new, _prov = self.record(tol)
        pack = self.make_pack(stage, tol)
        self.assertEqual(AP.cmd_verify(argparse.Namespace(pack=pack, quiet=True)), 0)
        p = os.path.join(pack, 'archives.zip')
        with open(p, 'r+b') as f:
            f.seek(60)
            b = f.read(1)
            f.seek(60)
            f.write(bytes([b[0] ^ 0xff]))
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(AP.cmd_verify(argparse.Namespace(pack=pack, quiet=True)), 1)


class Format(unittest.TestCase):
    def test_tolerance_dominance(self):
        self.assertTrue(SP.tol_dominates(M.Tol(32, 12, 32, 12), [32, 12, 32, 12]))
        self.assertTrue(SP.tol_dominates(M.Tol(40, 12, 32, 12), [32, 12, 32, 12]))
        self.assertFalse(SP.tol_dominates(M.Tol(40, 11, 32, 12), [32, 12, 32, 12]))
        self.assertTrue(SP.tol_dominates(M.EXACT, [0, 0.0, 0, 0.0]))

    def test_refuses_foreign_and_newer_packs(self):
        d = tempfile.mkdtemp(prefix='armpack_')
        self.addCleanup(shutil.rmtree, d, True)
        with self.assertRaises(SP.PackError):
            SP.PackSource(d)
        with open(os.path.join(d, 'manifest.json'), 'w') as f:
            json.dump({'format': 'something-else'}, f)
        with self.assertRaises(SP.PackError) as cm:
            SP.PackSource(d)
        self.assertIn('not an ARM asset package', str(cm.exception))
        with open(os.path.join(d, 'manifest.json'), 'w') as f:
            json.dump({'format': SP.FORMAT, 'format_version': SP.FORMAT_VERSION + 1, 'components': {}}, f)
        with self.assertRaises(SP.PackError) as cm:
            SP.PackSource(d)
        self.assertIn('version', str(cm.exception))

    def test_make_refuses_a_git_tree(self):
        d = tempfile.mkdtemp(prefix='armpack_')
        self.addCleanup(shutil.rmtree, d, True)
        os.makedirs(os.path.join(d, 'repo', '.git'))
        self.assertIsNotNone(AP._inside_git_or_package(os.path.join(d, 'repo', 'tools', 'x.armpack')))
        self.assertIsNone(AP._inside_git_or_package(os.path.join(d, 'elsewhere', 'x.armpack')))
        self.assertIsNotNone(AP._inside_git_or_package('/somewhere/densha_de_go_opensource/pack'))

    def test_driver_flags(self):
        import pc_iso_to_arm_data as drv
        d = tempfile.mkdtemp(prefix='armpack_')
        self.addCleanup(shutil.rmtree, d, True)
        for args in (['--arm-data', d, '--arm-pack', d],                    # alternatives
                     ['--arm-pack', d],                                      # no manifest
                     ['--fallback-arm-data', d, '--arm-pack', d]):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                drv.main(['--out', d] + args)
        for args in (['--supplement', 'files'], ['--texel-tolerance', '8']):
            err = io.StringIO()
            with contextlib.redirect_stderr(err), self.assertRaises(SystemExit):
                drv.main(['--out', d] + args)
            self.assertIn('--arm-pack', err.getvalue())


@_env.need_arm
@_env.need_tree
class RealData(unittest.TestCase):
    """real archives of the owner's ARM Data: the pack-built result equals the directory-built result"""

    def test_small_real_archives_through_a_pack(self):
        import hashlib
        from aar import textures_ui
        names = [n for n in ('BGTexture.aar', 'Rain.aar') if os.path.exists(os.path.join(_env.ARM_DATA, n))]
        if not names:
            self.skipTest('no small archive in the ARM Data')
        for name in names:
            with open(os.path.join(_env.ARM_DATA, name), 'rb') as f:
                arm = f.read()
            # the "PC product" of the test is the ARM archive with its atlases re-encoded (a different but plausible composite): the merge
            # facts are then non-trivial without needing the PC conversion
            a = libaar.parse_aar(arm)
            ents = []
            for e in a.entries:
                if e.name.endswith('.atx'):
                    try:
                        at = M.Atx(e.data)
                        blocks = list(range(0, (at.w // 4) * (at.h // 4), 97))
                        ents.append(libaar.AarEntry.from_data(e.id, e.name, _bend(e.data, blocks, 3) if at.fourcc == b'EC1A' else e.data,
                                                              wrap=e.is_allz, flags=e.flags))
                        continue
                    except M.SuppError:
                        pass
                ents.append(e)
            pc = libaar.build_aar(libaar.Aar(ents, archive_flags=a.archive_flags, hi_flag=a.hi_flag, whole_allz=a.whole_allz))
            S = types.SimpleNamespace(levels={'files', 'meta', 'entries', 'texels'}, pc_root=_env.TREE, entries_mode='reachable',
                                      tol=M.Tol(), verdicts=False)
            tmp = tempfile.mkdtemp(prefix='armpack_', dir=os.environ.get('SUPP_TEST_TMP') or None)
            self.addCleanup(shutil.rmtree, tmp, True)
            stage = os.path.join(tmp, 'stage')
            rec = SS.Recorder(stage, S.tol)
            ref, prov = E.finish_archive(S, name, pc, SS.DirArchive(arm, name, rec.archive(name, arm)))
            self.assertIsNotNone(hashlib.md5(ref))
            os.makedirs(os.path.join(stage, 'layout'))
            os.makedirs(os.path.join(stage, 'meta'))
            for rel in ('pc_reads.json', 'files.json'):
                with open(os.path.join(stage, rel), 'w') as f:
                    f.write('{}')
            work = os.path.join(tmp, 'work')
            os.makedirs(work)
            with open(os.path.join(work, 'pc_inventory.tsv'), 'w') as f:
                f.write('path\tsize\tmd5\ttype\n')
            out = os.path.join(tmp, 'pack')
            os.makedirs(out)
            from aar import supp_layout as L
            AP.assemble(argparse.Namespace(arm_data=_env.ARM_DATA, entries='reachable', media='exclude', whole=[], aar_quality='fast', compress=None),
                        S.tol, work, stage, _env.TREE, out, L)
            got, gprov = E.finish_archive(S, name, pc, SP.PackSource(out).archive_view(name, pc))
            self.assertEqual(got, ref, name)
            self.assertEqual(gprov.to_dict(), prov.to_dict(), name)


if __name__ == '__main__':
    unittest.main()
