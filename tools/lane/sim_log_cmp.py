#!/usr/bin/env python3
"""simcmp.py A.log B.log - compare the [n] sim records of two runs (same scenario): exact fields must match, floats within tolerance"""
import re, sys

rx = re.compile(r'\[(\d{6})\] speed=\s*([-\d.]+) km/h, notch=(-?\d+), brake=(-?\d+), runDist=\s*([-\d.]+) m, distStop=\s*([-\d.]+), '
                r'life=(-?\d+)/100, gsensor=\s*([-\d.]+), station=(-?\d+), bonus=(-?\d+), chain=(-?\d+), mode=(-?\d+) staStart=(-?\d+) cond=(0x[0-9a-f]+)')


def load(p):
    d = {}
    for ln in open(p, errors='replace'):
        m = rx.search(ln)
        if m:
            d[int(m.group(1))] = m.groups()[1:]
    return d


a, b = load(sys.argv[1]), load(sys.argv[2])
common = sorted(set(a) & set(b))
print('records: A %d, B %d, common %d' % (len(a), len(b), len(common)))
names = ['speed', 'notch', 'brake', 'runDist', 'distStop', 'life', 'gsensor', 'station', 'bonus', 'chain', 'mode', 'staStart', 'cond']
tol = {'speed': 0.5, 'runDist': 5.0, 'distStop': 5.0, 'gsensor': 1.0}
bad = {}
first = {}
for k in common:
    for i, n in enumerate(names):
        x, y = a[k][i], b[k][i]
        if n in tol:
            ok = abs(float(x) - float(y)) <= tol[n]
        else:
            ok = x == y
        if not ok:
            bad[n] = bad.get(n, 0) + 1
            first.setdefault(n, (k, x, y))
print('mismatching fields (count over common records):', bad if bad else 'none')
for n, (k, x, y) in first.items():
    print('  first %s at sim %d: A=%s B=%s' % (n, k, x, y))
last = max(common) if common else 0
print('last common record sim %d: A=%s' % (last, a.get(last)))
