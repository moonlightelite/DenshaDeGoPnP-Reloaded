#!/usr/bin/env python3
"""Regenerate arm_tree_manifest.tsv.gz from a reference ARM Data directory.

  python3 make_arm_manifest.py ARM_DATA_DIR [--out FILE] [--jobs N]

The manifest holds only names, sizes and hashes (see armtree.py).  The owner
runs this once on their own ARM Data tree; the committed manifest was made that
way.
"""

import argparse
import hashlib
import multiprocessing
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import allz        # noqa: E402
import armtree     # noqa: E402

_ROOT = None


def _one(rel):
    p = os.path.join(_ROOT, rel)
    with open(p, 'rb') as f:
        data = f.read()
    md5 = hashlib.md5(data).hexdigest()
    if allz.is_allz(data):
        ver, bl, bd, bli, usize = allz.header(data)
        raw = allz.decompress(data)
        return (rel, len(data), md5, True, '%d:%d:%d:%d' % (ver, bl, bd, bli),
                len(raw), hashlib.md5(raw).hexdigest())
    return (rel, len(data), md5, False, '', len(data), md5)


def main():
    global _ROOT
    ap = argparse.ArgumentParser()
    ap.add_argument('arm_data')
    ap.add_argument('--out', default=armtree.MANIFEST)
    ap.add_argument('--jobs', type=int, default=min(4, os.cpu_count() or 1))
    a = ap.parse_args()
    _ROOT = os.path.abspath(a.arm_data)
    rels = []
    for dp, dn, fn in os.walk(_ROOT):
        for f in fn:
            rels.append(os.path.relpath(os.path.join(dp, f), _ROOT).replace(os.sep, '/'))
    rels.sort()
    with multiprocessing.get_context('fork').Pool(a.jobs) as pool:
        rows = pool.map(_one, rels, chunksize=8)
    armtree.write_manifest(rows, a.out)
    print('%d files -> %s' % (len(rows), a.out))


if __name__ == '__main__':
    main()
