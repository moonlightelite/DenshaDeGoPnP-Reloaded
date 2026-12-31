#!/usr/bin/env python3
"""intro_bestmatch.py ORIG_RUN_DIR IMPL_DIR FIRST LAST : for every original thumbnail f######.ppm with FIRST <= index <= LAST the implementation thumbnail
(sw_#####.ppm of IMPL_DIR) with the smallest mean absolute difference. For scenes whose game frames cannot be paired by a counter (the first movement of the
run, driven by different keys), the matches show whether the same pictures occur and in which order."""
import glob
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import intro_shots_bywait as sb  # noqa: E402

run, impl_dir, lo, hi = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
impl = sorted(glob.glob(impl_dir + "/sw_*.ppm"))
cache = {p: sb.read_ppm(p) for p in impl}
for k in range(lo, hi + 1):
    p = "%s/shots/f%06d.ppm" % (run, k)
    if not os.path.exists(p):
        continue
    a = sb.read_ppm(p)
    best = min(((float(np.abs(a - b).mean()), q) for q, b in cache.items() if a.shape == b.shape), default=None)
    if best:
        print("orig f%06d -> %s  mae=%.2f" % (k, os.path.basename(best[1]), best[0]))
