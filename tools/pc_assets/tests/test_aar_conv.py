"""aar_conv (the --rebuild-aar converter module of pc_iso_to_arm_data.py) and the car part-name inference.

Synthetic tests only (no asset bytes): the vertex counts below are the shapes of the slots of the owner's ARM archives, counts only.
"""

import os
import sys
import unittest

import _env  # noqa: F401  (puts tools/pc_assets on sys.path)

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import aar_conv                       # noqa: E402
import pc_iso_to_arm_data as drv      # noqa: E402
from aar import models_cars as C      # noqa: E402
from aar import models_geom as G      # noqa: E402


class PartNames(unittest.TestCase):
    def test_end_car_with_lamp_group(self):
        v = [968, 54, 180, 52, 844, 12, 12, 16, 16, 16, 16, 4, 4, 16, 16, 16, 16]
        self.assertEqual(C.infer_part_names(v), ['B', 'BN', 'Bre', 'Bsh', 'Bsp', 'FB0', 'FB1', 'FF0', 'FF1', 'LB', 'LF', 'MB', 'MF',
                                                 'ZZ00', 'ZZ01', 'ZZ02', 'ZZ03'])

    def test_middle_car_only_decals(self):
        v = [602, 69, 111, 52, 541, 8, 8, 8, 8]
        self.assertEqual(C.infer_part_names(v), ['B', 'BN', 'Bre', 'Bsh', 'Bsp', 'ZZ00', 'ZZ01', 'ZZ02', 'ZZ03'])

    def test_extra_front_light_and_l_part(self):
        v = [1099, 85, 168, 52, 864, 12, 12, 16, 16, 20, 16, 16, 4, 4, 12, 12]
        self.assertEqual(C.infer_part_names(v), ['B', 'BN', 'Bre', 'Bsh', 'Bsp', 'FB0', 'FB1', 'FF0', 'FF1', 'L', 'LB', 'LF', 'MB',
                                                 'MF', 'ZZ00', 'ZZ01'])
        v = [1348, 91, 229, 52, 655, 12, 12, 16, 16, 16, 8, 8, 4, 4, 14, 14]
        self.assertEqual(C.infer_part_names(v)[5:14], ['FB0', 'FB1', 'FF0', 'FF1', 'FF2', 'LB', 'LF', 'MB', 'MF'])

    def test_small_slots(self):
        self.assertEqual(C.infer_part_names([1000, 50]), ['B', 'Bsh'])
        self.assertEqual(C.infer_part_names([1000, 50, 800]), ['B', 'Bsh', 'Bsp'])


class Winding(unittest.TestCase):
    def test_orient_to_normals(self):
        up = (0, 0, 64)
        verts = [((0.0, 0.0, 0.0), up, (0, 0)), ((1.0, 0.0, 0.0), up, (0, 0)), ((0.0, 1.0, 0.0), up, (0, 0))]
        # (0, 1, 2) is counter-clockwise seen from +z: its geometric normal is +z = the vertex normals: kept
        self.assertEqual(G.orient_to_normals([(0, 1, 2)], verts), [(0, 1, 2)])
        # (0, 2, 1) has the geometric normal -z against the vertex normals: two vertices swapped
        self.assertEqual(G.orient_to_normals([(0, 2, 1)], verts), [(0, 1, 2)])


class SelectionAndStatus(unittest.TestCase):
    def test_aar_only_prefix(self):
        aar_conv.configure(placement=None, aar_only=['aar.section'])
        self.assertTrue(aar_conv._selected('aar.section'))
        self.assertFalse(aar_conv._selected('aar.section_tex'))
        aar_conv.configure(placement=None, aar_only=['aar'])
        self.assertTrue(aar_conv._selected('aar.texture') and aar_conv._selected('aar.model'))
        self.assertFalse(aar_conv._selected('ui.atx'))
        aar_conv.configure(placement=None, aar_only=[])
        self.assertTrue(aar_conv._selected('ui.atx'))

    def test_byte_identical_wins_over_claims(self):
        class Ent:
            md5 = 'abc'
            raw_md5 = ''

        class Ctx:
            arm_manifest = {'X.aar': Ent()}

        class Job:
            out_rel = 'X.aar'
        self.assertEqual(drv._classify(Ctx, Job, 1, 'abc', {'status': 'converted'}), 'identical')
        self.assertEqual(drv._classify(Ctx, Job, 1, 'def', {'status': 'equivalent'}), 'equivalent')
        self.assertEqual(drv._classify(Ctx, Job, 1, 'def', {}), 'converted')
        self.assertEqual(drv._classify(Ctx, Job, 1, 'abc', {'status': 'placeholder'}), 'placeholder')

    def test_no_placement_means_no_job_and_a_reason(self):
        import armtree
        from jobs import Context
        aar_conv.configure(placement=None, layout='arm')                 # the measured-layout mode without maps: nothing to build the atlases from
        ctx = Context('/nonexistent', {'cddata/trm/yam15_1.dat': 'cddata/trm/Yam15_1.dat'}, arm_manifest=armtree.load_manifest())
        jobs = aar_conv.build_jobs(ctx)
        self.assertEqual([j for j in jobs if j.klass in ('aar.section', 'aar.section_tex')], [])
        self.assertIn('Yam15_1.aar', ctx.skipped)
        self.assertTrue(any(j.klass == 'ui.atx' for j in jobs))
        aar_conv.configure()

    def test_pc_layout_is_generated_and_gives_every_atlas_a_job(self):
        import armtree
        import tempfile
        from jobs import Context
        with tempfile.TemporaryDirectory() as d:
            made = []
            orig = aar_conv._ensure_pc_layout
            try:
                def touch(name):
                    with open(os.path.join(d, name + '.json'), 'w') as f:
                        f.write('{}')

                def fake(ctx):                                           # the generation itself is tested in test_aar_layout (needs the PC tree)
                    made.append(1)
                    for a, e in ctx.arm_manifest.items():
                        if e.klass in ('aar.texture', 'aar.section', 'aar.section_tex'):
                            touch(a[:-4])
                    touch('Yam15_1TexD')
                    return d
                aar_conv._ensure_pc_layout = fake
                aar_conv.configure()                                      # no placement directory: layout 'pc'
                self.assertEqual(aar_conv._CFG['layout'], 'pc')
                ctx = Context('/nonexistent', {'cddata/trm/yam15_1.dat': 'cddata/trm/Yam15_1.dat'}, arm_manifest=armtree.load_manifest())
                jobs = aar_conv.build_jobs(ctx)
            finally:
                aar_conv._ensure_pc_layout = orig
                aar_conv.configure()
            self.assertEqual(made, [1])
            names = {j.out_rel for j in jobs}
            self.assertIn('Yam15_1.aar', names)
            self.assertIn('Yam15_1TexD.aar', names)
            self.assertIn('YamanoteATextureD0.aar', names)
            self.assertIn('OsakaTextureD.aar', names)


if __name__ == '__main__':
    unittest.main()
