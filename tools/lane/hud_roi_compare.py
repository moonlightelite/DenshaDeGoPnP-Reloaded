#!/usr/bin/env python3
"""hud_roi_compare.py ORIG IMPL [IMPL ...] : the HUD ROI errors of audit rois.py for every implementation frame (PPM or PNG) against one original frame."""
import sys
import numpy as np
from PIL import Image

R = {"signal lamp": (500, 235, 555, 310), "limit label": (0, 395, 215, 447), "ATC/limit badges": (1030, 545, 1250, 700),
     "navi strip": (1075, 230, 1245, 550), "in-car signal panel": (45, 140, 200, 290), "stop box": (285, 540, 575, 660), "dial": (0, 440, 295, 665),
     "clocks": (870, 142, 1280, 215), "upper scene": (300, 0, 1080, 330), "life icons": (880, 92, 1240, 142)}
o = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
print("%-22s" % "ROI" + "".join("%-14s" % a.split("/")[-2][-12:] for a in sys.argv[2:]))
rows = {k: [] for k in R}
for p in sys.argv[2:]:
    i = np.asarray(Image.open(p).convert("RGB")).astype(int)
    d = np.abs(o - i).mean(axis=2)
    for k, (x0, y0, x1, y1) in R.items():
        rows[k].append(d[y0:y1, x0:x1].mean())
for k in R:
    print("%-22s" % k + "".join("%-14.2f" % v for v in rows[k]))
