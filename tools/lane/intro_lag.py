#!/usr/bin/env python3
"""intro_lag.py ORIG_RUN_DIR IMPL_DIR IMPL_LOG [FIRST LAST] : for every original thumbnail with sWait in FIRST..LAST (default 58..150) the implementation
thumbnail (a DGF_SHOT_SWAPS range with one picture per game frame) with the smallest mean absolute difference, and the lag sWait(orig) - sWait(impl).
The original's render thread presents a frame or more behind the game's counters, so its thumbnail of sWait w shows the game frame w - lag."""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import intro_shots_bywait as sb  # noqa: E402

run, impl_dir, log = sys.argv[1:4]
lo = int(sys.argv[4]) if len(sys.argv) > 4 else 58
hi = int(sys.argv[5]) if len(sys.argv) > 5 else 150
shots = sb.orig_shots(run)
impl = sb.impl_by_wait(impl_dir, log)
hist = {}
for w in sorted(shots):
    if not (lo <= w <= hi):
        continue
    a = sb.read_ppm(shots[w][0])
    best = None
    for v in sorted(impl):
        if abs(v - w) > 30:
            continue
        b = sb.read_ppm(impl[v])
        if a.shape != b.shape:
            continue
        m = float(np.abs(a - b).mean())
        if best is None or m < best[1]:
            best = (v, m)
    if best:
        print("orig sWait=%d  best impl sWait=%d  lag=%d  mae=%.2f" % (w, best[0], w - best[0], best[1]))
        hist[w - best[0]] = hist.get(w - best[0], 0) + 1
print("lag histogram:", dict(sorted(hist.items())))
