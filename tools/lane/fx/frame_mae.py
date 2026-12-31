#!/usr/bin/env python3
"""frame_mae.py DIR_A DIR_B [--marks 400,2662,...] [--csv OUT.csv] [--label NAME]

Pixel comparison of the same-named `sw_<swap>.ppm` frames of two directories (P6 PPM, 8-bit): per frame the mean absolute error over RGB (8-bit levels),
the number of pixels with any channel differing by >= 24 levels, the number of differing pixels, and whether the frames are bit-identical.  `--marks` limits the
comparison to those swaps.  Exit status 0 when every compared frame is identical (and there was at least one), 1 otherwise.  Standard library + numpy.
"""
import argparse
import csv
import os
import re
import sys

import numpy as np


def read_ppm(path):
    with open(path, 'rb') as f:
        d = f.read()
    m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+(\d+)\s', d)
    if not m:
        raise ValueError('not a P6 ppm: ' + path)
    w, h = int(m.group(1)), int(m.group(2))
    return np.frombuffer(d, np.uint8, w * h * 3, m.end()).reshape(h, w, 3)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('--marks')
    ap.add_argument('--csv')
    ap.add_argument('--label', default='')
    a = ap.parse_args(argv)
    names = sorted(n for n in os.listdir(a.a) if n.startswith('sw_') and n.endswith('.ppm') and os.path.exists(os.path.join(a.b, n)))
    if a.marks:
        want = {int(x) for x in a.marks.split(',')}
        names = [n for n in names if int(re.findall(r'\d+', n)[0]) in want]
    rows = []
    for n in names:
        x = read_ppm(os.path.join(a.a, n)).astype(np.int16)
        y = read_ppm(os.path.join(a.b, n)).astype(np.int16)
        if x.shape != y.shape:
            rows.append((n, float('nan'), -1, -1, False))
            continue
        d = np.abs(x - y)
        rows.append((n, float(d.mean()), int((d.max(axis=2) >= 24).sum()), int((d.max(axis=2) > 0).sum()), bool((d == 0).all())))
    print('%-14s %9s %8s %8s %s' % ('frame', 'MAE', 'px>=24', 'px!=0', 'identical'))
    for r in rows:
        print('%-14s %9.4f %8d %8d %s' % r)
    if rows:
        print('%s frames %d identical %d max MAE %.4f mean MAE %.4f' % (a.label, len(rows), sum(r[4] for r in rows), max(r[1] for r in rows), sum(r[1] for r in rows) / len(rows)))
    if a.csv:
        with open(a.csv, 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['frame', 'mae', 'px24', 'pxdiff', 'identical'])
            w.writerows(rows)
    return 0 if rows and all(r[4] for r in rows) else 1


if __name__ == '__main__':
    sys.exit(main())
