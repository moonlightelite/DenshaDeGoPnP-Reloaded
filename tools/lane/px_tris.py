#!/usr/bin/env python3
"""px_tris.py CAPDIR FRAME X Y [R]: every triangle (all draws) whose screen triangle contains a point within R px of (X, Y): draw, class, index position in the draw, view depth w, z"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import draw_stream_diff as D  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402

cap = R.load(sys.argv[1], int(sys.argv[2]))
X, Y = float(sys.argv[3]), float(sys.argv[4])
rad = float(sys.argv[5]) if len(sys.argv) > 5 else 0.5
tr = T.extract(cap)
su = D.sky_end(cap)
cnt = {}


def inside(px, py, sx, sy):
    d1 = (px - sx[1]) * (sy[0] - sy[1]) - (sx[0] - sx[1]) * (py - sy[1])
    d2 = (px - sx[2]) * (sy[1] - sy[2]) - (sx[1] - sx[2]) * (py - sy[2])
    d3 = (px - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (py - sy[0])
    neg = (d1 < 0) or (d2 < 0) or (d3 < 0)
    pos = (d1 > 0) or (d2 > 0) or (d3 > 0)
    return not (neg and pos)


rows = []
for i in range(tr.n):
    sx, sy = tr.sx[i], tr.sy[i]
    if sx.max() < X - rad or sx.min() > X + rad or sy.max() < Y - rad or sy.min() > Y + rad:
        continue
    if inside(X, Y, sx, sy):
        di = int(tr.draw[i])
        k = cnt.get(di, 0)
        cnt[di] = k + 1
        rows.append((di, i, float(np.min(tr.w[i])), float(np.mean(tr.z[i])), str(tr.tkey[i]), D.draw_class(cap, cap.draws[di], di == 0, str(tr.tkey[i]), di, su)))
rows.sort()
for di, i, w, z, tk, cl in rows:
    print("draw %4d tri# %6d  w %7.2f  z %.6f  %-26s %s" % (di, i, w, z, tk, cl))
