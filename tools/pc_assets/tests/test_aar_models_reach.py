"""aar.models_reach: what the original can reach in the scenery model archives (module M).

Synthetic tests always run (they read only the repository's own ELF-extracted token headers).  Real-data tests need the extracted PC tree
(PC_ASSETS_TREE); the ARM cross-checks also PC_ASSETS_ARM_DATA.  Only counts and ids live in this file, no asset bytes.
"""

import collections
import os
import unittest

import _env
from aar import libaar
from aar import models_reach as RE


class SyntheticTest(unittest.TestCase):
    def test_variant_stem_follows_the_arm_naming(self):
        self.assertEqual(RE.variant_stem('a0sig31', 1), 'a0sig31_a')
        self.assertEqual(RE.variant_stem('a0sig41', 4), 'a0sig41_d')
        self.assertEqual(RE.variant_stem('a0sig51', 1), 'a0sig51a')      # no underscore after 51
        self.assertEqual(RE.variant_stem('a0sigs51', 5), 'a0sigs51e')
        self.assertEqual(RE.variant_stem('a0sigsc1', 3), 'a0sigsc1_c')

    def test_stage_sig_lists(self):
        lists = RE.sig_lists()
        self.assertEqual(sorted(lists), ['kSigVariants_50fbf0', 'kSigVariants_557350', 'kSigVariants_5671dc'])
        self.assertEqual(sum(c for _r, c in lists['kSigVariants_557350']), 30)    # Chuo: 8 heads
        self.assertEqual(len(lists['kSigVariants_557350']), 8)
        self.assertEqual(sum(c for _r, c in lists['kSigVariants_5671dc']), 25)    # Osaka: 7 heads
        self.assertEqual(len(lists['kSigVariants_5671dc']), 7)
        self.assertEqual(len(lists['kSigVariants_50fbf0']), 8)                     # Tokaido: 8 heads (one is placed by no area)
        for arch, name in RE.SIG_LIST.items():
            self.assertIn(name, lists)

    def test_rail_token_tables(self):
        self.assertEqual(len(RE.rail_tokens('Yamanote')), 480)
        self.assertEqual(len(RE.rail_tokens('Chuo')), 448)
        t = RE.rail_tokens('Yamanote')
        # the table is laid out 16 entries per type: tokens 0..15 are the four lods of RL00 four times
        self.assertEqual(t[:4], t[4:8])
        self.assertEqual(len(set(t[:16])), 4)

    def test_effect_reachable(self):
        self.assertEqual(sorted(RE.EFFECT_REACHABLE), [0x530000, 0x530030, 0x530040, 0x530050, 0x530060, 0x5300a0, 0x530120])

    def test_variant_entries_copy_the_base_head(self):
        base = ('ams', 0x44200040, 'a0sig31_0.ams', b'ALMS-base')
        other = ('ams', 0x44200050, 'something_0.ams', b'x')              # an entry that already owns the id of variant 2
        ents = [base, other]
        variants = {0x200048: (0x200040, 1, 21), 0x200050: (0x200040, 2, 21), 0x200078: (0x200070, 1, 25)}    # last: base absent
        out = RE.variant_entries(ents, variants)
        self.assertEqual([(k, i, n) for k, i, n, _d in out],
                         [('ams', 0x44200048, 'a0sig31_a_0.ams'), ('aod', 0x43200048, 'a0sig31_a.aod')])
        self.assertEqual(out[0][3], b'ALMS-base')
        self.assertEqual(len(out[1][3]), 84)
        self.assertEqual(int.from_bytes(out[1][3][-6:-2], 'little'), 0x200048)    # the aod names its own mesh key

    def test_taken_ids_are_not_overwritten(self):
        base = ('ams', 0x44200040, 'a0sig31_0.ams', b'B')
        out = RE.variant_entries([base], {0x200048: (0x200040, 1, 21)}, taken=[0x44200048])
        self.assertEqual(out, [])


class BuildHookTest(unittest.TestCase):
    """build_model_archive adds the variants between the oki models and the extra entries (synthetic entries, patched sources)"""

    def test_archive_contains_the_variants(self):
        from unittest import mock
        from aar import models_lines as L
        from aar import models_cars as C
        base = [('ams', 0x44200040, 'a0sig31_0.ams', b'ALMSbase'), ('aod', 0x43200040, 'a0sig31.aod', C.build_car_aod(0x200040))]
        extra = [('ams', 0x44200048, 'alias_0.ams', b'ALIAS')]            # an alias entry with the id of variant 1: the variant wins
        with mock.patch.object(L, 'model_entries', lambda *a, **k: iter(base)), \
                mock.patch.object(RE, 'sig_variants', lambda *a, **k: {0x200048: (0x200040, 1, 21), 0x200050: (0x200040, 2, 21)}):
            data = L.build_model_archive('unused', 'ChuoModel', None, extra=extra)
            stats = collections.Counter()
            L.build_model_archive('unused', 'ChuoModel', None, extra=extra, stats=stats)
            novar = L.build_model_archive('unused', 'ChuoModel', None, extra=extra, variants=False)
        self.assertEqual(stats['signal head variants'], 2)
        a = libaar.parse_aar(data)
        self.assertEqual(sorted(hex(e.id) for e in a.entries),
                         ['0x43200040', '0x43200048', '0x43200050', '0x44200040', '0x44200048', '0x44200050'])
        self.assertEqual(a.by_id(0x44200048).data, b'ALMSbase')                 # the variant, not the alias
        self.assertEqual(a.by_id(0x44200048).name, 'a0sig31_a_0.ams')
        self.assertEqual(a.by_id(0x44200050).name, 'a0sig31_b_0.ams')
        b = libaar.parse_aar(novar)
        self.assertEqual(b.by_id(0x44200048).data, b'ALIAS')                    # without variants the alias entry stays
        self.assertIsNone(b.by_id(0x44200050))


@_env.need_tree
class PcDataTest(unittest.TestCase):
    def test_variants_match_the_stage_lists(self):
        # Chuo 8 heads / 30 variants, Osaka 7 / 25, Tokaido 7 placed heads / 25 (the 8th head of its list is placed by no area)
        for arch, nbase, nvar in (('ChuoModel', 8, 30), ('OsakaModel', 7, 25), ('TokaidoModel', 7, 25)):
            v = RE.sig_variants(_env.TREE, arch)
            self.assertEqual(len(v), nvar, arch)
            self.assertEqual(len(set(b for b, _k, _r in v.values())), nbase, arch)
            for vk, (b, k, _raw) in v.items():
                self.assertEqual(vk, b + 8 * k)
        for arch in ('YamanoteAModel', 'YamanoteBModel'):
            self.assertEqual(RE.sig_variants(_env.TREE, arch), {})

    def test_every_placed_token_is_in_the_token_table(self):
        # the census of the oki placements of every area pack: nothing is dropped by the remap, every token is an entry the converter builds
        for arch, placements in (('YamanoteAModel', 22832), ('ChuoModel', 95826)):
            cnt, _walls, facts = RE.placement_counts(_env.TREE, arch)
            self.assertEqual(facts['placements'], placements, arch)
            self.assertEqual(facts['unmapped'], 0, arch)
            self.assertEqual(facts['index beyond OkiModelTable'], 0, arch)
            self.assertEqual(sum(cnt.values()), placements)
            self.assertTrue(all(0 < k < 0x1000000 for k in cnt))

    def test_rails_reach_only_the_first_types(self):
        # RailModelTable values 0..119 index the 480 entry token table directly: 32 tokens (RL00..RL07 A-D), Chuo 28
        for arch, n in (('YamanoteAModel', 32), ('YamanoteBModel', 32), ('ChuoModel', 28), ('OsakaModel', 32), ('TokaidoModel', 32)):
            r = RE.reached_rail_tokens(_env.TREE, arch)
            self.assertEqual(len(r), n, arch)
            base = min(r)
            self.assertTrue(all(0 <= k - base < 8 * 4 * 8 for k in r), arch)        # within 8 rail types of 4 lods, 8 key units each

    def test_reachable_reasons(self):
        reach = RE.reachable(_env.TREE, 'ChuoModel')
        reasons = {w for ws in reach.values() for w in ws}
        self.assertEqual(reasons, {'oki', 'wall', 'variant', 'rail'})


PLACEMENT = os.environ.get('PC_ASSETS_AAR_PLACEMENT')
need_placement = unittest.skipUnless(PLACEMENT and os.path.isdir(PLACEMENT or ''), 'placement maps not available')


@_env.need_tree
@need_placement
class UnplacedUseTest(unittest.TestCase):
    def test_unplaced_use_is_a_subset_of_the_placements(self):
        use, models, total = RE.unplaced_use(_env.TREE, 'YamanoteAModel', PLACEMENT)
        self.assertEqual(total, 22832)
        w = sum(m[1] for m in models.values())
        self.assertTrue(0 < w < total)
        # every unplaced ref is used by at least one placed model, and no ref outweighs the placements of all models
        self.assertTrue(use and max(use.values()) <= total)
        self.assertTrue(all(m[2] >= 1 and m[2] <= m[3] for m in models.values()))


@_env.need_tree
@_env.need_arm
class ArmCrossCheckTest(unittest.TestCase):
    def _arm(self, arch):
        with open(os.path.join(_env.ARM_DATA, arch + '.aar'), 'rb') as f:
            a = libaar.parse_aar(f.read())
        return {e.id & 0xffffff: e.name for e in a.entries if (e.id >> 24) == 0x44}

    def test_everything_reachable_exists_in_the_arm_archives(self):
        for arch in RE.ARCHIVES:
            arm = self._arm(arch)
            reach = RE.reachable(_env.TREE, arch)
            self.assertEqual([k for k in reach if k not in arm], [], arch)

    def test_derived_variant_names_equal_the_arm_names(self):
        import re
        for arch in ('ChuoModel', 'OsakaModel', 'TokaidoModel'):
            arm = self._arm(arch)
            for vk, (b, k, _raw) in RE.sig_variants(_env.TREE, arch).items():
                stem = re.sub(r'_0\.ams$', '', arm[b])
                self.assertEqual(RE.variant_stem(stem, k).lower() + '_0.ams', arm[vk].lower(), (arch, hex(vk)))


if __name__ == '__main__':
    unittest.main()
