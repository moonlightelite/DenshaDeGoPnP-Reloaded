#!/usr/bin/env python3
"""roi_table.py ROIS.json NAME ORIG.png IMPL.png [IMPL2.png ...]

Per object class error of an original / implementation frame pair (route audit, Tokaido / Osaka). ROIS.json = {"class": [x0, y0, x1, y1], ...} for ONE scene
(the boxes are chosen by looking at the original frame; a class that appears in several boxes is written class__a, class__b). For every class the mean absolute
error (0..255, RGB) over the pixels of the box that are neither HUD (route_audit.HUD_BOXES / PHASE_HUD, the tight boxes) nor, except for the classes whose name
starts with "sky", sky (route_audit.sky_mask of the original). Several implementation frames give one column each (before / after builds).
Prints one markdown table row per class: | class | kept px | MAE per implementation frame |.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import route_audit as ra  # noqa: E402


def main():
    rois = {k: v for k, v in json.load(open(sys.argv[1])).items() if not k.startswith("_")}
    name = sys.argv[2]
    o = np.asarray(Image.open(sys.argv[3]).convert("RGB")).astype(int)
    imps = [np.asarray(Image.open(p).convert("RGB")).astype(int) for p in sys.argv[4:]]
    H, W = o.shape[:2]
    hud = np.zeros((H, W), bool)
    for x0, y0, x1, y1 in list(ra.PHASE_HUD.values()) + list(ra.HUD_BOXES.values()):
        hud[y0:y1, x0:x1] = True
    sky = ra.sky_mask(o)
    print("| %s | px |" % name + "".join(" impl%d |" % (k + 1) for k in range(len(imps))))
    print("|---|---|" + "---|" * len(imps))
    tot = [0.0] * len(imps)
    n = 0
    for k, (x0, y0, x1, y1) in rois.items():
        keep = ~hud[y0:y1, x0:x1]
        if not k.startswith("sky"):
            keep &= ~sky[y0:y1, x0:x1]
        cnt = int(keep.sum())
        if cnt < 200:
            print("| %s | %d | %s |" % (k, cnt, " | ".join("n/a" for _ in imps)))
            continue
        vals = []
        for j, im in enumerate(imps):
            d = np.abs(o[y0:y1, x0:x1] - im[y0:y1, x0:x1]).mean(axis=2)
            v = float(d[keep].mean())
            vals.append(v)
            tot[j] += v * cnt
        n += cnt
        print("| %s | %d | %s |" % (k, cnt, " | ".join("%.2f" % v for v in vals)))
    if n:
        print("| (all classes) | %d | %s |" % (n, " | ".join("%.2f" % (t / n) for t in tot)))


if __name__ == "__main__":
    main()
