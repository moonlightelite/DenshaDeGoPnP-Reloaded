#!/usr/bin/env python3
"""cam_mae.py ORIG.png IMPL.png [IMPL2.png ...] : the masked frame MAE of an original / implementation pair (the number the route audits quote).

Masked as in route_audit.py / roi_table.py: the sky (route_audit.sky_mask of the ORIGINAL), the time-phase HUD block (route_audit.PHASE_HUD) and the tight HUD boxes
(route_audit.HUD_BOXES) are left out; MAE = mean over the remaining pixels of the per-pixel mean |orig - impl| over RGB (0..255). Also prints the full-frame MAE and the
share of pixels with an error above 24.
"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import route_audit as ra  # noqa: E402


def masked(o):
    keep = ~ra.sky_mask(o)
    for x0, y0, x1, y1 in list(ra.PHASE_HUD.values()) + list(ra.HUD_BOXES.values()):
        keep[y0:y1, x0:x1] = False
    return keep


def main():
    o = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
    keep = masked(o)
    for p in sys.argv[2:]:
        i = np.asarray(Image.open(p).convert("RGB")).astype(int)
        d = np.abs(o - i).mean(axis=2)
        print("%-60s masked MAE %.3f (kept %d px, >24: %.2f%%)  full %.3f" % (p[-60:], d[keep].mean(), int(keep.sum()), 100.0 * (d[keep] > 24).mean(), d.mean()))


if __name__ == "__main__":
    main()
