#!/usr/bin/env python3
"""rig_cam_final.py RUN_DIR [stop:rig[m] ...]   (e.g. rig_cam_final.py rigs/rgB 1:0 2:0 3:5 4:6m)

The replay camera of every station-result walk of a rig-lane capture of the original (tools/lane/orig_rig_capture.sh timeline.csv[.gz]: one row per swap,
the words viewtype 0x6d55dc, cv_* = _CameraVec (eye at +0, look at +0x10, RELATIVE to BaseVector), bv_* = BaseVector = the replayed position).
Per walk: the last row with ViewType 4 (the end of the replay clip: the camera stands there until the panel leaves) as absolute eye / look (bv + cv), the
rig-only difference eye - look in the track frame (along = ahead of the travel direction, lateral = x_local = cross(forward, down), height), and, with the
expected rig of the stop given, the numbers of the rig table (native_ports.h replayCamRigs: eye along distA, lateral sign * ofsAx, height ofsAy + 4.8;
look along distC, lateral sign * ofsBx, height ofsBy + 2.0; sign = -1 iff rig.flag == 0 and the mirror bit) next to them.
"""
import csv
import gzip
import math
import os
import re
import struct
import sys

run = sys.argv[1]
expect = {}
for a in sys.argv[2:]:
    n, rig = a.split(':')
    expect[int(n)] = (int(rig.rstrip('m')), rig.endswith('m'))

src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'gamelogic', 'native_ports.h')).read()
blk = re.search(r'static const RigWords kW\[36\] = \{(.*?)\n    \};', src, re.S).group(1)
RIGS = []
for row in re.findall(r'\{\{([^}]*)\}\}', blk):
    w = [int(x, 16) if x.strip().startswith('0x') else int(x) for x in row.split(',')]
    RIGS.append((w[0], *[struct.unpack('<f', struct.pack('<I', v))[0] for v in (w[1], w[2], w[3])], *[struct.unpack('<f', struct.pack('<I', v))[0] for v in (w[5], w[6], w[7])]))

path = os.path.join(run, 'timeline.csv')
if not os.path.exists(path):
    path += '.gz'
rows = list(csv.DictReader((l.decode('latin-1') for l in gzip.open(path, 'rb')) if path.endswith('.gz') else open(path)))
walks, cur, prev = [], None, None
for r in rows:
    if not r['L'].isdigit():
        continue
    ev = int(r['ev'])
    if ev == 0 and prev != 0:
        cur = []
        walks.append(cur)
    if cur is not None and ev >= 0:
        cur.append(r)
    prev = ev


def v3(r, a, b, c):
    return (float(r[a]), float(r[b]), float(r[c]))


def fmt(v):
    return '(%9.3f %7.3f %9.3f)' % v


for i, w in enumerate(walks, 1):
    v4 = [r for r in w if r['viewtype'] == '4']
    print('stop %d: %d swaps with ViewType 4 of %d; stn(+8) at ev0 = %s' % (i, len(v4), len(w), w[0]['stn']))
    if len(v4) < 3:
        continue
    first, last = v4[0], v4[-1]
    bv0, bv1 = v3(first, 'bv_x', 'bv_y', 'bv_z'), v3(last, 'bv_x', 'bv_y', 'bv_z')
    h = (bv1[0] - bv0[0], bv1[2] - bv0[2])
    hn = math.hypot(*h)
    if hn < 0.5:
        # the clip moves the replayed position by metres; with none, the track heading cannot be read from the walk
        print('   (the replayed position does not move: no heading)')
        continue
    h = (h[0] / hn, h[1] / hn)
    lat = (h[1], -h[0])                      # cross(forward, down) in xz: (hz, -hx)
    for tag, r in (('first', first), ('last ', last)):
        bv = v3(r, 'bv_x', 'bv_y', 'bv_z')
        e, l = v3(r, 'cv_ex', 'cv_ey', 'cv_ez'), v3(r, 'cv_lx', 'cv_ly', 'cv_lz')
        d = (e[0] - l[0], e[1] - l[1], e[2] - l[2])
        along = d[0] * h[0] + d[2] * h[1]
        latv = d[0] * lat[0] + d[2] * lat[1]
        ea = (bv[0] + e[0], bv[1] + e[1], bv[2] + e[2])
        la = (bv[0] + l[0], bv[1] + l[1], bv[2] + l[2])
        print('   %s ev %4s: eye %s look %s  eye-look: along %7.3f lat %7.3f up %6.3f | heading (%.3f, %.3f) bv %s rrp_d %s' % (
            tag, r['ev'], fmt(ea), fmt(la), along, latv, d[1], h[0], h[1], fmt(bv), r['rrp_d']))
    if i in expect:
        rig, mirror = expect[i]
        flag, ax, ay, da, bx, by, dc = RIGS[rig]
        sign = -1.0 if (flag == 0 and mirror) else 1.0
        print('   rig %d%s: eye-look along %.3f lat %.3f up %.3f  (rig flag %d)' % (rig, 'm' if mirror else '', da - dc, sign * (ax - bx), (ay + 4.8) - (by + 2.0), flag))
