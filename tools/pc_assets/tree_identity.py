#!/usr/bin/env python3
"""tree_identity.py - md5 identity of a built Data tree against another tree, by file class.

    tree_identity.py A B [--arm ARM_DATA] [--report A_REPORT.json] [--json OUT.json] [--list N]

A, B   two Data trees (A = the tree under test, B = the reference; dot files and *.part are ignored)
--arm  a third tree (the owner's ARM Data): A and B are also scored against it
--report  the .pc_assets_report.json that gives the class of every file (default A/.pc_assets_report.json); a file without a record
          is classed by its path (aar / atx / cddata/<dir> / asn / wav / mp4 / other)

Prints, per class, how many files are byte-identical (size + md5), differ, or exist on one side only. No asset bytes are kept: only names, sizes and hashes.
"""
import argparse
import hashlib
import json
import os
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor


def walk(root):
    out = {}
    for dp, dn, fn in os.walk(root):
        dn[:] = [d for d in dn if not d.startswith('.')]
        for f in fn:
            if f.startswith('.') or f.endswith('.part'):
                continue
            p = os.path.join(dp, f)
            out[os.path.relpath(p, root).replace(os.sep, '/')] = p
    return out


def md5(path):
    h = hashlib.md5()
    with open(path, 'rb') as f:
        for c in iter(lambda: f.read(1 << 22), b''):
            h.update(c)
    return h.hexdigest()


def path_class(rel):
    if rel.endswith('.aar'):
        return 'aar'
    if rel.endswith('.atx'):
        return 'ui.atx'
    if rel.startswith('cddata/'):
        parts = rel.split('/')
        return 'cddata.' + (parts[1] if len(parts) > 2 else '-')
    for ext in ('asn', 'wav', 'mp4'):
        if rel.endswith('.' + ext):
            return ext
    return 'other'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('--arm')
    ap.add_argument('--report')
    ap.add_argument('--json')
    ap.add_argument('--list', type=int, default=15)
    ap.add_argument('--jobs', type=int, default=3)
    a = ap.parse_args()
    cls = {}
    rep = a.report or os.path.join(a.a, '.pc_assets_report.json')
    if os.path.exists(rep):
        try:
            cls = {k: v.get('class') for k, v in json.load(open(rep))['provenance']['files'].items()}
        except (KeyError, ValueError):
            cls = {}
    trees = {'A': walk(a.a), 'B': walk(a.b)}
    if a.arm:
        trees['ARM'] = walk(a.arm)
    allrel = sorted(set().union(*[set(t) for t in trees.values()]))

    def hsh(args):
        name, rel = args
        p = trees[name][rel]
        return (name, rel), (os.path.getsize(p), md5(p))

    jobs = [(n, r) for r in allrel for n in trees if r in trees[n]]
    with ThreadPoolExecutor(a.jobs) as ex:
        H = dict(ex.map(hsh, jobs))
    res = {}
    pairs = [('A', 'B')] + ([('A', 'ARM'), ('B', 'ARM')] if a.arm else [])
    for x, y in pairs:
        per = defaultdict(lambda: defaultdict(list))
        for rel in allrel:
            c = cls.get(rel) or path_class(rel)
            hx, hy = H.get((x, rel)), H.get((y, rel))
            if hx is None and hy is None:
                continue
            if hx is None:
                st = 'only_' + y
            elif hy is None:
                st = 'only_' + x
            else:
                st = 'identical' if hx == hy else 'differs'
            per[c][st].append(rel)
        res[x + '_vs_' + y] = per
        tot = defaultdict(int)
        print('\n== %s vs %s (%s = %s, %s = %s)' % (x, y, x, a.a if x == 'A' else a.b, y, a.b if y == 'B' else a.arm))
        print('%-18s %6s %9s %8s %8s %8s' % ('class', 'files', 'identical', 'differs', 'only_' + x, 'only_' + y))
        for c in sorted(per):
            d = per[c]
            n = sum(len(v) for v in d.values())
            print('%-18s %6d %9d %8d %8d %8d' % (c, n, len(d['identical']), len(d['differs']), len(d['only_' + x]), len(d['only_' + y])))
            for k in ('identical', 'differs', 'only_' + x, 'only_' + y):
                tot[k] += len(d[k])
        print('%-18s %6d %9d %8d %8d %8d' % ('ALL', sum(tot.values()), tot['identical'], tot['differs'], tot['only_' + x], tot['only_' + y]))
        shown = 0
        for c in sorted(per):
            for k in ('differs', 'only_' + x, 'only_' + y):
                for rel in per[c][k][:a.list]:
                    if shown < 3 * a.list and (y == 'B' or k != 'differs'):
                        print('   %s %s: %s' % (c, k, rel))
                        shown += 1
    if a.json:
        out = {k: {c: {s: v for s, v in d.items()} for c, d in per.items()} for k, per in res.items()}
        json.dump(out, open(a.json, 'w'), indent=1)
    return 0


if __name__ == '__main__':
    sys.exit(main())
