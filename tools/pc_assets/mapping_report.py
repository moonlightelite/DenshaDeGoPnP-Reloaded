#!/usr/bin/env python3
"""Tables for the ARM-path -> PC-source mapping note from a finished conversion run.

  python3 mapping_report.py OUTDIR WORKDIR [--files-tsv FILE]

Reads OUTDIR/.pc_assets_report.json (per-file status and sources) and
WORKDIR/pc_inventory.tsv, and prints markdown: the per-class coverage table, the
PC files that no ARM file consumes (grouped by directory) and, with
--files-tsv, the per-file mapping (ARM path, class, status, PC sources).
"""

import argparse
import collections
import csv
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import armtree   # noqa: E402

STATUSES = ['identical', 'equivalent', 'converted', 'fallback', 'missing']


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('work')
    ap.add_argument('--files-tsv')
    a = ap.parse_args()
    rep = json.load(open(os.path.join(a.out, '.pc_assets_report.json')))
    arm = armtree.load_manifest()
    inv = list(csv.reader(open(os.path.join(a.work, 'pc_inventory.tsv'), encoding='utf-8'),
                          delimiter='\t'))[1:]

    print('| class | files | ARM MB | ' + ' | '.join(STATUSES) + ' |')
    print('|---|---:|---:|' + '---:|' * len(STATUSES))
    tot = collections.Counter()
    for klass, c in sorted(rep['classes'].items()):
        print('| %s | %d | %.1f | %s |' % (klass, c['expected'][0], c['expected'][1] / 1e6,
                                          ' | '.join(str(c[s][0]) for s in STATUSES)))
        for s in STATUSES:
            tot[s] += c[s][0]
        tot['n'] += c['expected'][0]
        tot['mb'] += c['expected'][1]
    print('| **total** | %d | %.1f | %s |' % (tot['n'], tot['mb'] / 1e6,
                                             ' | '.join(str(tot[s]) for s in STATUSES)))

    used = set()
    for srcs in rep.get('sources', {}).values():
        for s in srcs:
            used.add(s.lower())
    unused = collections.defaultdict(lambda: [0, 0])
    for path, size, md5, typ in inv:
        if path.lower() in used:
            continue
        parts = path.split('/')
        key = '/'.join(parts[:3]) if parts[0] == 'cddata' and len(parts) > 3 else \
            ('/'.join(parts[:2]) if parts[0] == 'cddata' else parts[0])
        unused[key][0] += 1
        unused[key][1] += int(size)
    print()
    print('PC files not consumed by any ARM file (by directory):')
    print()
    print('| PC directory | files | MB |')
    print('|---|---:|---:|')
    for k, v in sorted(unused.items(), key=lambda kv: -kv[1][1]):
        print('| %s | %d | %.1f |' % (k, v[0], v[1] / 1e6))

    if a.files_tsv:
        with open(a.files_tsv, 'w', encoding='utf-8') as w:
            w.write('arm_path\tclass\tstatus\tpc_sources\n')
            for path, st in sorted(rep['files'].items()):
                w.write('%s\t%s\t%s\t%s\n' % (path, arm[path].klass if path in arm else '?', st,
                                              ';'.join(rep.get('sources', {}).get(path, []))))


if __name__ == '__main__':
    main()
