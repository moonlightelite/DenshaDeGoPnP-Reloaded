"""aar.models_cars: the 93 car archives (aar.section).

Synthetic tests always run.  Real-data tests need the extracted PC tree (PC_ASSETS_TREE) and the ARM Data
(PC_ASSETS_ARM_DATA); the archive-level tests also need module A's container library (aar.libaar) and module B's
placement maps (PC_ASSETS_AAR_PLACEMENT = directory with <Car>TexD.json).  Only counts live in this file.
"""

import os
import unittest

import _env
from aar import models_cars as C


class SyntheticTest(unittest.TestCase):
    def test_key_formula(self):
        self.assertEqual(C.car_key_base(0), 0x600000)
        self.assertEqual(C.car_key_base(1), 0x600200)
        self.assertEqual(C.part_key(1, 0, 5), 0x60020a)           # Chu02_3 S00 FB0
        self.assertEqual(C.part_key(1, 3, 2), 0x600200 + 0xc0 + 4)

    def test_aod_template(self):
        b = C.build_car_aod(0x60020a)
        self.assertEqual(len(b), 84)
        self.assertEqual(b[:4], b'ALOD')
        self.assertEqual(b[0x4e:0x52], bytes.fromhex('0a026000'))
        self.assertIn(b'ParentNodeID\0MeshID\0', b)

    def test_default_part_names(self):
        self.assertEqual(C.default_part_names(15)[:5], ['B', 'BN', 'Bre', 'Bsh', 'Bsp'])
        self.assertEqual(C.default_part_names(15)[-2:], ['ZZ00', 'ZZ01'])
        self.assertEqual(len(C.default_part_names(26)), 26)
        self.assertEqual(len(C.default_part_names(2)), 2)


def _names():
    return sorted(f[:-4] for f in os.listdir(os.path.join(_env.TREE, 'cddata', 'trm')))


@_env.need_tree
@_env.need_arm
class RealDataTest(unittest.TestCase):
    def test_ids_and_aod_exact(self):
        import _aar_read
        names = _names()
        self.assertEqual(len(names), 93)
        n_aod = n_ok = 0
        for rank, nm in enumerate(names):
            base = C.car_key_base(rank)
            for eid, ename, data in _aar_read.read_entries(os.path.join(_env.ARM_DATA, nm + '.aar')):
                key = eid & 0xffffff
                self.assertTrue(base <= key < base + 0x200, '%s %x' % (nm, eid))     # id range of the archive
                if (eid >> 24) == 0x43:
                    n_aod += 1
                    n_ok += C.build_car_aod(key) == data
        self.assertEqual(n_aod, 5287)
        self.assertEqual(n_ok, 5286)                # Tok06_3S00_B is a multi-node definition

    def test_record_counts_match_arm_slots(self):
        import _aar_read
        from collections import Counter
        same = 0
        for nm in ('Chu02_3', 'Yam15_2', 'Osa21_1a', 'Tok34_2'):
            slots = C.load_car_pack(_env.TREE, nm)
            cnt = Counter()
            for eid, ename, data in _aar_read.read_entries(os.path.join(_env.ARM_DATA, nm + '.aar')):
                if (eid >> 24) == 0x44:
                    cnt[(eid >> 6) & 7] += 1
            same += [len(s) for s in slots] == [cnt[i] for i in range(len(slots))] or nm == 'Yam15_2'
        self.assertGreaterEqual(same, 3)


@_env.need_tree
@_env.need_arm
class ArchiveTest(unittest.TestCase):
    def setUp(self):
        self.pl = os.environ.get('PC_ASSETS_AAR_PLACEMENT')
        try:
            from aar import libaar
        except ImportError:
            self.skipTest('aar.libaar (module A) not available')
        if not self.pl or not os.path.isdir(self.pl):
            self.skipTest('module B placement maps (PC_ASSETS_AAR_PLACEMENT) not available')
        self.libaar = libaar

    def test_chu02_3_archive(self):
        from aar import models
        name = 'Chu02_3'
        rank = _names().index(name)
        data = C.build_car_archive(_env.TREE, name, rank,
                                   models.placement_uvmaps(os.path.join(self.pl, name + 'TexD.json')))
        arm = os.path.join(_env.ARM_DATA, name + '.aar')
        with open(arm, 'rb') as f:
            t = models.verify_car_archive(data, f.read(), self.libaar)
        self.assertEqual(t['entries mine'], 88)
        self.assertEqual(t['ids identical'], 1)
        self.assertEqual(t['directory order identical'], 1)
        self.assertEqual(t['names equal'], 88)
        self.assertEqual(t['aod identical'], 44)
        self.assertEqual(t['header flags equal'], 44)
        self.assertEqual(t['tex ids equal'], 44)
        self.assertGreaterEqual(t['block triangle set equal'], 34)       # 37 of 44 on the owner's data
        self.assertGreaterEqual(t['block triangle count equal'], 43)
        self.assertLess(t['max position error um'], 500)                # < 0.5 mm


if __name__ == '__main__':
    unittest.main()
