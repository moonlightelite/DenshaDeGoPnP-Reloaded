#!/usr/bin/env python3
"""px_owner.py CAPDIR FRAME X0 Y0 X1 Y1: the draws (and their classes) whose screen triangles cover the box, with the triangle counts inside it."""
import os
import sys
from collections import Counter

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402

capdir, frame = sys.argv[1], int(sys.argv[2])
x0, y0, x1, y1 = [float(v) for v in sys.argv[3:7]]
cap = R.load(capdir, frame)
tr = T.extract(cap)
print("draws", len(cap.draws), "triangles", tr.n)
cnt = Counter()
for i in range(tr.n):
    sx, sy = tr.sx[i], tr.sy[i]
    if sx.max() < x0 or sx.min() > x1 or sy.max() < y0 or sy.min() > y1:
        continue
    cnt[(int(tr.draw[i]), tr.cls[i], tr.tkey[i], tr.kind[i])] += 1
for k, v in sorted(cnt.items()):
    d = cap.draws[k[0]]
    print("draw %4d cls %-8s tkey %-28s prog %-10s tris %4d count %5d prog# %s" % (k[0], k[1], k[2], k[3], v, d.get("count", 0), d.get("prog")))
