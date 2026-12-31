"""trcmp.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME : the car-part draws of the original's neighbouring train (2048-wide atlas, int16 positions) against the port's taikou-train draws,
paired by index count and the nearest uMVPMatrix; prints per pair the number of bit-identical matrix entries and the largest ulp difference."""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import gldt_report as R

od, ofr, idir, ifr = sys.argv[1], int(sys.argv[2]), sys.argv[3], int(sys.argv[4])
wid = 2048


def bits(x):
    return struct.unpack('<I', struct.pack('<f', float(x)))[0]


def ulpdiff(a, b):
    ia, ib = bits(a), bits(b)
    # monotonic mapping of floats to ints
    if ia & 0x80000000:
        ia = 0x80000000 - (ia & 0x7fffffff)
    if ib & 0x80000000:
        ib = 0x80000000 - (ib & 0x7fffffff)
    return abs(ia - ib)


ocap = R.load(od, ofr)
odraws = []
for i, dr in enumerate(ocap.draws):
    t0 = next((t for t in dr['tex'] if t['u'] == 0), None)
    a = ocap.attr(dr, 'pos')
    if not t0 or t0['w'] != wid or not a or a['type'] != 5122:
        continue
    m = dr['uni'].get('uMVPMatrix', {}).get('v')
    if m and len(m) == 16:
        odraws.append((i, dr['count'], m, dr['uni'].get('uColor', {}).get('v'), dr['uni'].get('uZOffset', {}).get('v')))

# the port: labels
blocks = {}
cur = None
for line in open(os.path.join(idir, 'labels.txt')):
    if line.startswith('F '):
        cur = int(line.split()[1])
        blocks[cur] = []
    elif cur is not None:
        p = line.split(None, 1)
        if len(p) == 2:
            blocks[cur].append((int(p[0]), p[1].strip()))
lb = blocks[ifr]
icap = R.load(idir, ifr)
ranges = []
for k, (i0, name) in enumerate(lb):
    i1 = lb[k + 1][0] if k + 1 < len(lb) else len(icap.draws)
    if name.startswith('taikou') or name.startswith('car-body'):
        ranges.append((i0, i1))
idraws = []
for a, b in ranges:
    for i in range(a, b):
        dr = icap.draws[i]
        m = dr['uni'].get('uMvp', {}).get('v') or dr['uni'].get('uMVPMatrix', {}).get('v')
        if m and len(m) == 16:
            idraws.append((i, dr['count'], m, dr['uni'].get('uColor', {}).get('v'), dr['uni'].get('uZOffset', {}).get('v'), dr['prog']))
print('original car-part draws', len(odraws), 'port taikou-train draws with a matrix', len(idraws))
tot = exact = 0
used = set()
for (i, cnt, m, col, zo, prog) in idraws:
    best = None
    for (oi, ocnt, om, ocol, ozo) in odraws:
        if ocnt != cnt or oi in used:
            continue
        d = max(ulpdiff(x, y) for x, y in zip(m, om))
        if best is None or d < best[0]:
            best = (d, oi, om, ocol, ozo)
    if best is None:
        print('port draw %d count %d: no original draw with that count' % (i, cnt))
        continue
    used.add(best[1])
    same = sum(1 for x, y in zip(m, best[2]) if bits(x) == bits(y))
    tot += 16
    exact += same
    print('port %d (prog %d, count %d) <-> orig %d: %d/16 entries bit-identical, max ulp %d, uZOffset port %s orig %s' % (i, prog, cnt, best[1], same, best[0], zo, best[4]))
print('entries bit-identical: %d / %d' % (exact, tot))
