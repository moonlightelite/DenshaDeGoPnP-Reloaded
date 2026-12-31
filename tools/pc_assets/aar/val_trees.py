#!/usr/bin/env python3
"""Progressive-integration test trees: a known-good Data tree with ONE class of *.aar / *.atx swapped for the
PC-rebuilt files.

    python3 tools/pc_assets/aar/val_trees.py --base GOOD_DATA --rebuilt REBUILT_DIR --out TREES_DIR \
            T1=aar.section T2=aar.section_tex T3=aar.bg T7=aar.section,aar.section_tex,aar.bg ...

Every tree is a directory of hard links (no extra disk; both trees must be on the same filesystem) onto GOOD_DATA in
which the files of the named classes (armtree.arm_class of the file name: aar.section, aar.section_tex, aar.bg,
aar.texture, aar.model, aar.effect, ui.atx) are replaced by their rebuilt copies from REBUILT_DIR (a file that the
rebuild did not produce stays the GOOD_DATA one).  Replaced files are new inodes: the base tree is never modified.
The trees hold no asset bytes of their own and stay outside git.  `--list` only prints what would be swapped.
"""

import argparse
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import armtree  # noqa: E402


def link_tree(base, dst):
    if os.path.lexists(dst):
        shutil.rmtree(dst)
    for dp, dn, fn in os.walk(base):
        rel = os.path.relpath(dp, base)
        os.makedirs(os.path.join(dst, rel), exist_ok=True)
        for f in fn:
            s = os.path.join(dp, f)
            d = os.path.join(dst, rel, f)
            if os.path.islink(s):
                os.symlink(os.readlink(s), d)
            else:
                os.link(s, d)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--base', required=True)
    ap.add_argument('--rebuilt', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--list', action='store_true')
    ap.add_argument('trees', nargs='+', metavar='NAME=CLASS[,CLASS...]')
    a = ap.parse_args(argv)
    rebuilt = {}
    for fn in sorted(os.listdir(a.rebuilt)):
        if fn.endswith(('.aar', '.atx')) and os.path.isfile(os.path.join(a.rebuilt, fn)):
            rebuilt[fn] = armtree.arm_class(fn)
    for spec in a.trees:
        name, _, classes = spec.partition('=')
        want = [c for c in classes.split(',') if c]
        files = sorted(f for f, k in rebuilt.items() if any(k == c or k.startswith(c + '.') for c in want))
        print('%s: %s -> %d files' % (name, ','.join(want), len(files)))
        if a.list:
            continue
        dst = os.path.join(a.out, name, 'Data')
        link_tree(a.base, dst)
        for f in files:
            p = os.path.join(dst, f)
            if os.path.lexists(p):
                os.unlink(p)
            shutil.copyfile(os.path.join(a.rebuilt, f), p)
    return 0


if __name__ == '__main__':
    sys.exit(main())
