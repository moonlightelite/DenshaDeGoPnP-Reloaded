"""End-to-end driver test on a few small classes: output equals the ARM fingerprints, resumable, fallback.

Needs the extracted PC tree (PC_ASSETS_TREE) and, for the fallback part, the ARM Data tree.
"""

import contextlib
import hashlib
import io
import json
import os
import shutil
import tempfile
import unittest

import _env
import armtree
import pc_iso_to_arm_data as drv


def _md5(path):
    with open(path, 'rb') as f:
        return hashlib.md5(f.read()).hexdigest()


@_env.need_tree
class DriverTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='pcdrv_')
        self.addCleanup(shutil.rmtree, self.tmp, True)

    def _run(self, *extra):
        out = os.path.join(self.tmp, 'out')
        work = os.path.join(self.tmp, 'work')
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = drv.main(['--pc-tree', _env.TREE, '--work', work, '--out', out, '--jobs', '2',
                           '--compress', 'none'] + list(extra))
        return rc, out, buf.getvalue()

    def test_small_classes_and_resume(self):
        rc, out, text = self._run('--only', 'cddata.taikou', 'cddata.imagetop', 'cddata.view')
        self.assertEqual(rc, 0, text)
        arm = armtree.load_manifest()
        rep = json.load(open(os.path.join(out, '.pc_assets_report.json')))
        n = 0
        for path, st in rep['files'].items():
            if st in ('identical', 'equivalent'):
                n += 1
                ent = arm[path]
                self.assertEqual(_md5(os.path.join(out, path)), ent.raw_md5, path)
        self.assertGreater(n, 100)
        self.assertEqual(rep['classes']['cddata.taikou']['missing'][0], 70 - rep['classes']['cddata.taikou']['equivalent'][0]
                         - rep['classes']['cddata.taikou']['identical'][0])
        # second run: everything is skipped (state fingerprints), result unchanged
        st1 = json.load(open(os.path.join(out, '.pc_assets_state.json')))
        rc, out2, text2 = self._run('--only', 'cddata.taikou', 'cddata.imagetop', 'cddata.view')
        self.assertEqual(rc, 0)
        st2 = json.load(open(os.path.join(out, '.pc_assets_state.json')))
        self.assertEqual(st1, st2)

    def test_fallback_fills_gaps_from_a_directory(self):
        fake = os.path.join(self.tmp, 'fake_arm')
        wanted = ['Chu02_2.aar', 'TitleMenu.atx', 'cddata/menu/title_mem.dat']
        for rel in wanted:
            os.makedirs(os.path.dirname(os.path.join(fake, rel)), exist_ok=True)
            with open(os.path.join(fake, rel), 'wb') as f:
                f.write(b'stand-in')
        rc, out, text = self._run('--only', 'cddata.imagetop', '--fallback-arm-data', fake)
        self.assertEqual(rc, 0, text)
        rep = json.load(open(os.path.join(out, '.pc_assets_report.json')))
        for rel in wanted:
            self.assertEqual(rep['files'][rel], 'fallback')
            self.assertTrue(os.path.exists(os.path.join(out, rel)))
        miss = sum(c['missing'][0] for c in rep['classes'].values())
        self.assertEqual(miss, sum(c['expected'][0] for c in rep['classes'].values()) - 2 - len(wanted))


    def test_prefer_arm_keeps_the_arm_copy(self):
        fake = os.path.join(self.tmp, 'fake_arm')
        rel = 'cddata/imagetop/image0_top.dat'
        os.makedirs(os.path.dirname(os.path.join(fake, rel)), exist_ok=True)
        with open(os.path.join(fake, rel), 'wb') as f:
            f.write(b'ARM')
        rc, out, text = self._run('--only', 'cddata.imagetop', '--fallback-arm-data', fake,
                                  '--prefer-arm', rel)
        self.assertEqual(rc, 0, text)
        rep = json.load(open(os.path.join(out, '.pc_assets_report.json')))
        self.assertEqual(rep['files'][rel], 'fallback')
        self.assertEqual(open(os.path.join(out, rel), 'rb').read(), b'ARM')
        self.assertNotEqual(rep['files']['cddata/imagetop/image1_top.dat'], 'fallback')


if __name__ == '__main__':
    unittest.main()
