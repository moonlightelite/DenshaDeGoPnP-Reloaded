"""Entry names and ids of the texture archives (module W2).

Every texture archive of the ARM build holds ALTX entries whose ids are the ALTexture ids that the ALMS materials of the models refer to
(low 24 bits of the entry id), so the ids have to be the ARM ones.

RULES (verified on all 350 ARM archives; see local/research/pc_assets_aar_textures_w2_2026-11-12.md)

* car atlases `<Sec>Tex<D|N>.aar`: ONE entry `<Sec>_<D|N>.atx`, id `0x40000000 | (0x600000 + 0x200 * rank)`, rank = index of the
  section in the sorted list of the 93 names of `cddata/trm` (rule, PC data only: `car_entry`).
* map atlases `<Line>Texture<D|N><k>.aar`: ONE entry per archive named `MergeImage.atx` (k = 0) or `MergeImage_00k.atx`, id
  `0x40000000 | counter` with the line's key prefix in the high part; the D and the N archive of a plane have the same id.  The counters are NOT
  derivable from the PC data as far as it was possible to test (they are texture-id counter values of the ARM authoring tool); tested and
  rejected, all against the 58 numbered archives: cumulative image / reference counts of the planes before, cumulative sectxm entry counts,
  the id as a model key of the line (the scenery model keys are multiples of 8, the plane ids have every residue; a few coincide with a key),
  the first member image in order of first appearance, the first rectangle of the plane in packer order.  Observations: Osaka's five and
  Tokaido's four non-zero ids are consecutive integers, Chuo's are not monotonic in the plane number, Yamanote A and B share the counter of plane 1.
  The ids are therefore ARM-derived layout metadata and are NOT kept in this repository: they are read from the placement maps
  (`planes[].entry` / `entry_id_full`, metadata outside git like the maps themselves, which every texture build needs anyway); the measured
  numbers are in the research note.
* `OsakaTextureD.aar` (an older layout of the Osaka day textures, never referenced by the original): six entries in id (= directory) order; the
  names are NOT in id order (placement map `planes[].entry`).
"""

import glob
import os
import re


def plane_entry_name(k):
    """Entry name of plane k of a map atlas: `MergeImage.atx` / `MergeImage_00k.atx`."""
    return 'MergeImage.atx' if k == 0 else 'MergeImage_%03d.atx' % k


def car_entry(pc_tree, archive):
    """(entry name, full entry id) of a car atlas archive '<Sec>Tex<D|N>.aar' (the rule holds for all 186 ARM archives)."""
    sec, v = archive[:-8], archive[-5]
    names = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(pc_tree, 'cddata', 'trm', '*.dat')))
    return '%s_%s.atx' % (sec, v), 0x40000000 | (0x600000 + 0x200 * names.index(sec))


def split_map_name(archive):
    """'ChuoTextureN3.aar' -> ('Chuo', 'N', 3); None for other names."""
    m = re.match(r'^(YamanoteA|YamanoteB|Chuo|Osaka|Tokaido|Join)Texture([DN])(\d)\.aar$', archive)
    return (m.group(1), m.group(2), int(m.group(3))) if m else None


def entries_for(pc_tree, archive, placement=None):
    """[(entry name, full id)] in plane order of one texture archive: the rule for a car atlas, the placement map's own plane records
    (`entry`, `entry_id_full`: ARM metadata) for map atlases and OsakaTextureD.aar."""
    if archive.endswith('TexD.aar') or archive.endswith('TexN.aar'):
        return [car_entry(pc_tree, archive)]
    if archive == 'OsakaTextureD.aar' or split_map_name(archive):
        if not placement or not all('entry_id_full' in p and p.get('entry') for p in placement['planes']):
            raise ValueError('%s: the plane ids are ARM metadata: the placement map has to carry planes[].entry / entry_id_full' % archive)
        return [(p['entry'], p['entry_id_full']) for p in placement['planes']]
    raise ValueError('no entry rule for %s' % archive)
