#!/usr/bin/env python3
"""ones_owner.py CAPDIR FRAME ORIG.png PORT.ppm : which draw class / texture key owns the pixels that differ by exactly 1 level (and by more), using the port ring's software id buffer"""
import os
import sys
from collections import Counter

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import draw_stream_diff as D  # noqa: E402
import dsd_tris as T  # noqa: E402
import gldt_report as R  # noqa: E402

cap = R.load(sys.argv[1], int(sys.argv[2]))
o = np.asarray(Image.open(sys.argv[3]).convert("RGB")).astype(int)
p = np.asarray(Image.open(sys.argv[4]).convert("RGB")).astype(int)
tr = T.extract(cap)
su = D.sky_end(cap)
cls_cache = {}
tr.klass = np.empty(len(tr.draw), dtype=object)
for i in range(len(tr.draw)):
    di = int(tr.draw[i])
    if di not in cls_cache:
        cls_cache[di] = D.draw_class(cap, cap.draws[di], di == 0, str(tr.tkey[i]), di, su)
    tr.klass[i] = cls_cache[di]
ids, cnt = D.rasterize_ids(tr, cap)
d = np.abs(o - p).max(axis=2)
for name, sel in (("exactly 1", d == 1), (">= 2", d >= 2), ("> 8", d > 8), ("identical", d == 0)):
    c = Counter()
    for y, x in zip(*np.where(sel)):
        i = ids[y, x]
        c[(tr.klass[i] if i >= 0 else "none", str(tr.tkey[i]) if i >= 0 else "-")] += 1
    print("%-10s px %6d:" % (name, int(sel.sum())), c.most_common(6))
