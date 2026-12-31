#!/usr/bin/env python3
"""attr_table.py REF_ROOT RUNS_ROOT [--set attr] [--base DIR_PREFIX] [--csv OUT.csv] [--md]

The frame-error attribution table of round 7.  For every ablation variant V and hold H the frames of RUNS_ROOT/<set>_<H>_<V>/<set>_<H>_<V>_d/sw_<swap>.ppm are
compared with the reference frames (the same swap, the reference run of the ARM Data) of REF_ROOT/<H>/sw_<swap>.ppm.  `--base` names a directory holding the
unablated pack tree's frames as BASE/<H>/sw_<swap>.ppm (the variant "PACK").  Per variant and hold: number of frames, mean / max MAE (8-bit levels over RGB),
identical frames; the last row / column are the means over all frames.

Layout expected: REF_ROOT/<H>/ and BASE/<H>/ are directories of `sw_*.ppm` (symlinks or copies of the runs of the ARM tree and of the pack tree).
"""
import argparse
import collections
import glob
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from frame_mae import read_ppm  # noqa: E402


def mae(a, b):
    d = np.abs(read_ppm(a).astype(np.int16) - read_ppm(b).astype(np.int16))
    return float(d.mean()), bool((d == 0).all())


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('ref')
    ap.add_argument('runs')
    ap.add_argument('--set', default='attr')
    ap.add_argument('--base', help='directory with the unablated pack tree frames: BASE/<hold>/sw_<swap>.ppm')
    ap.add_argument('--csv')
    ap.add_argument('--md', action='store_true')
    ap.add_argument('--order', default='', help='comma list: variants in this order first')
    a = ap.parse_args(argv)
    res = collections.defaultdict(dict)       # variant -> hold -> [(swap, mae, ident)]
    pat = re.compile(r'^%s_(\w+?)_(\w+)$' % re.escape(a.set))
    for d in sorted(glob.glob(os.path.join(a.runs, a.set + '_*'))):
        m = pat.match(os.path.basename(d))
        if not m:
            continue
        hold, var = m.groups()
        fd = os.path.join(d, os.path.basename(d) + '_d')
        for f in sorted(glob.glob(os.path.join(fd, 'sw_*.ppm'))):
            r = os.path.join(a.ref, hold, os.path.basename(f))
            if os.path.exists(r):
                v, ident = mae(f, r)
                res[var].setdefault(hold, []).append((int(re.findall(r'\d+', os.path.basename(f))[0]), v, ident))
    if a.base:
        for hold in sorted(os.listdir(a.base)):
            for f in sorted(glob.glob(os.path.join(a.base, hold, 'sw_*.ppm'))):
                r = os.path.join(a.ref, hold, os.path.basename(f))
                sw = int(re.findall(r'\d+', os.path.basename(f))[0])
                if os.path.exists(r) and any(x[0] == sw for v in res.values() for x in v.get(hold, [])):      # only the swaps some variant of this hold has
                    v, ident = mae(f, r)
                    res['PACK'].setdefault(hold, []).append((sw, v, ident))
    holds = sorted({h for v in res.values() for h in v})
    order = [x for x in a.order.split(',') if x in res] + sorted(v for v in res if v not in a.order.split(','))
    hdr = ['variant'] + ['%s mean/max' % h for h in holds] + ['all mean', 'all max', 'frames', 'identical']
    rows = []
    for v in order:
        allv = [x for h in holds for x in res[v].get(h, [])]
        cells = []
        for h in holds:
            xs = res[v].get(h, [])
            cells.append('%.3f / %.3f (%d)' % (sum(x[1] for x in xs) / len(xs), max(x[1] for x in xs), len(xs)) if xs else '-')
        rows.append([v] + cells + ['%.3f' % (sum(x[1] for x in allv) / len(allv)) if allv else '-', '%.3f' % max(x[1] for x in allv) if allv else '-',
                                   str(len(allv)), str(sum(x[2] for x in allv))])
    if a.md:
        print('| ' + ' | '.join(hdr) + ' |')
        print('|' + '---|' * len(hdr))
        for r in rows:
            print('| ' + ' | '.join(r) + ' |')
    else:
        w = [max(len(r[i]) for r in rows + [hdr]) for i in range(len(hdr))]
        print('  '.join(h.ljust(w[i]) for i, h in enumerate(hdr)))
        for r in rows:
            print('  '.join(c.ljust(w[i]) for i, c in enumerate(r)))
    if a.csv:
        with open(a.csv, 'w') as f:
            f.write('variant,hold,swap,mae,identical\n')
            for v in order:
                for h in holds:
                    for sw, m, ident in sorted(res[v].get(h, [])):
                        f.write('%s,%s,%d,%.5f,%d\n' % (v, h, sw, m, ident))


if __name__ == '__main__':
    main()
