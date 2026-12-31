"""The small ARM-derived metadata tables the PC-only rebuild can optionally use (module P).

The rebuild from the PC data (`--rebuild-aar --aar-layout pc`) needs NO file of the ARM tree.  What the PC data cannot say, and what the ARM files
add, is a handful of authoring-tool counters and layout numbers; this tool extracts them from the owner's ARM `Data` directory into a directory
OUTSIDE git (`--aar-metadata DIR`), so that the rebuilt files carry the ARM ids / rectangles:

    plane_ids.json     {map atlas archive: [entry name, full entry id]}  the `MergeImage[_00k].atx` entry id of every map atlas plane (30 distinct
                       values; counters of the ARM authoring tool: no PC-, ELF- or placement-derived rule exists, see
                       local/research/aar_independence_2026-11-13.md).  Without it the PC-only layout uses SYNTHETIC ids (line prefix | counter):
                       the models, atlases and archives of one build agree with each other, the ids simply differ from the ARM's.
    ui_children.json   {file: child table}  child ids / rectangles / centres of the four ui `.atx` (`textures_placeholder.load_ui_children`)
    sky_grades.json    {sky entry: per-row tone map}  the ARM colour grade of the six sky pictures whose art differs from the PC's (`textures_special`)
    extra_sources/     the alias source tables of the scenery archives (`models_extra.find_sources`, copied from `--extra-sources`)

Nothing here is read unless the directory is passed; no asset pixels are stored (numbers only).

    python3 aar/arm_metadata.py gen --arm-data ARM_DATA --out DIR [--extra-sources DIR] [--pc-tree PC]
"""

import json
import os
import re
import shutil
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(_HERE))

MAP_RE = re.compile(r'^(YamanoteA|YamanoteB|Chuo|Osaka|Tokaido|Join)Texture([DN])(\d)\.aar$')


def gen_plane_ids(arm_data):
    from aar import libaar
    out = {}
    for fn in sorted(os.listdir(arm_data)):
        if MAP_RE.match(fn):
            with open(os.path.join(arm_data, fn), 'rb') as f:
                a = libaar.parse_aar(f.read())
            e = [x for x in a.entries if x.name.endswith('.atx')][0]
            out[fn] = [e.name, e.id]
    return out


def gen_ui_children(arm_data):
    from aar import textures_placeholder as ph
    return ph.ui_children_from_arm(arm_data)


def gen_sky_grades(arm_data, pc_tree):
    from aar import textures_special as sp
    return sp.fit_sky_grades(arm_data, pc_tree)


def gen(arm_data, out, extra_sources=None, pc_tree=None, log=print):
    os.makedirs(out, exist_ok=True)
    pid = gen_plane_ids(arm_data)
    with open(os.path.join(out, 'plane_ids.json'), 'w') as f:
        json.dump(pid, f, indent=0, sort_keys=True)
    log('plane_ids.json: %d map atlases, %d distinct ids' % (len(pid), len({v[1] for v in pid.values()})))
    from aar import textures_placeholder as ph
    ph.write_ui_table(gen_ui_children(arm_data), os.path.join(out, 'ui_children.json'))
    log('ui_children.json written')
    if pc_tree:
        with open(os.path.join(out, 'sky_grades.json'), 'w') as f:
            json.dump(gen_sky_grades(arm_data, pc_tree), f)
        log('sky_grades.json written')
    if extra_sources and os.path.isdir(extra_sources):
        dst = os.path.join(out, 'extra_sources')
        os.makedirs(dst, exist_ok=True)
        for fn in os.listdir(extra_sources):
            if fn.endswith('.json'):
                shutil.copy(os.path.join(extra_sources, fn), os.path.join(dst, fn))
        log('extra_sources/: %d tables' % len(os.listdir(dst)))


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    g = sub.add_parser('gen')
    g.add_argument('--arm-data', required=True)
    g.add_argument('--out', required=True)
    g.add_argument('--extra-sources')
    g.add_argument('--pc-tree')
    a = ap.parse_args(argv)
    if a.cmd == 'gen':
        gen(a.arm_data, a.out, a.extra_sources, a.pc_tree)
    return 0


if __name__ == '__main__':
    sys.exit(main())
