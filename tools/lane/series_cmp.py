#!/usr/bin/env python3
"""series_cmp.py REF.(png|ppm) DIR [--lo N --hi M] [--rois a,b,..]: per-ROI MAE of every DIR/sw_NNNNN.ppm against REF (run on the lane: numpy + PIL only).

Prints one line per swap: swap, full-frame MAE, and the ROI errors; then the best swap per ROI."""
import os
import re
import sys

import numpy as np
from PIL import Image

ROIS = {"badges": (1030, 545, 1250, 700), "navi": (1075, 230, 1245, 550), "limlabel": (0, 395, 215, 447), "clocks": (870, 142, 1280, 215),
        "life": (880, 92, 1240, 142), "panel": (45, 140, 200, 290), "stopbox": (285, 540, 575, 660), "dial": (0, 440, 295, 665), "chain": (1085, 0, 1280, 100),
        "sky": (24, 80, 880, 330), "scene": (300, 330, 1075, 540)}


def main():
    a = sys.argv[1:]
    lo, hi = 0, 10 ** 9
    sel = list(ROIS)
    if "--lo" in a:
        lo = int(a[a.index("--lo") + 1])
    if "--hi" in a:
        hi = int(a[a.index("--hi") + 1])
    if "--rois" in a:
        sel = a[a.index("--rois") + 1].split(",")
    ref = np.asarray(Image.open(a[0]).convert("RGB")).astype(int)
    d = a[1]
    names = sorted(f for f in os.listdir(d) if re.match(r"sw_\d+\.ppm$", f))
    best = {k: (1e9, -1) for k in sel}
    print("swap   full   " + " ".join("%-8s" % k for k in sel))
    for f in names:
        n = int(f[3:8])
        if not (lo <= n <= hi):
            continue
        im = np.asarray(Image.open(os.path.join(d, f)).convert("RGB")).astype(int)
        e = np.abs(im - ref).mean(axis=2)
        vals = {}
        for k in sel:
            x0, y0, x1, y1 = ROIS[k]
            vals[k] = e[y0:y1, x0:x1].mean()
            if vals[k] < best[k][0]:
                best[k] = (vals[k], n)
        print("%5d %6.3f " % (n, e.mean()) + " ".join("%-8.3f" % vals[k] for k in sel))
    print("best: " + "  ".join("%s=%.4f@%d" % (k, best[k][0], best[k][1]) for k in sel))


if __name__ == "__main__":
    main()
