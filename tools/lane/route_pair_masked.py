#!/usr/bin/env python3
"""Masked ranked ROI report: like route_pair_report.py but ignores HUD rectangles and sky pixels.

Usage: route_pair_masked.py ORIG.png IMPL.png ROIS.json [--nomask] [--skydil N] [--hp R]
  --hp R: compare high-pass images (each minus its own (2R+1)-box blur): cloud phase and brightness drift drop out,
          edge/structure/placement errors stay.
  --skydil N: also drop the N-pixel ring around the ORIGINAL's sky pixels (cloud edges differ with the clock phase).

Mask (pixels excluded from every region's MAE):
  * HUD rectangles (1280x720 frame): chain/life/clock block (870,0,1280,240), signal panel (40,145,200,285), left dial/limit/distance block
    (0,395,590,720), navi strip (1075,230,1235,550), ATC badge + camera icon + ATC label (960,430,1260,710).
  * sky pixels of the ORIGINAL: g - r > 25 and b > r (cloud/sky phase differs with the clock).
Prints per-region masked MAE and the fraction of the region kept.
"""
import json
import sys

import numpy as np
from PIL import Image

HUD = [(870, 0, 1280, 240), (40, 145, 200, 285), (0, 395, 590, 720), (1075, 230, 1235, 550), (960, 430, 1260, 710)]


def main():
    o = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
    i = np.asarray(Image.open(sys.argv[2]).convert("RGB")).astype(int)
    rois = {k: v for k, v in json.load(open(sys.argv[3])).items() if not k.startswith("_")}
    keep = np.ones(o.shape[:2], bool)
    if "--nomask" not in sys.argv:
        for x0, y0, x1, y1 in HUD:
            keep[y0:y1, x0:x1] = False
        sky = ((o[:, :, 1] - o[:, :, 0]) > 25) & (o[:, :, 2] > o[:, :, 0])
        if "--skydil" in sys.argv:
            n = int(sys.argv[sys.argv.index("--skydil") + 1])
            pad = np.pad(sky, n)
            grown = np.zeros_like(sky)
            for dy in range(2 * n + 1):
                for dx in range(2 * n + 1):
                    grown |= pad[dy:dy + sky.shape[0], dx:dx + sky.shape[1]]
            sky = grown
        keep &= ~sky
    if "--hp" in sys.argv:
        from PIL import ImageFilter
        r = int(sys.argv[sys.argv.index("--hp") + 1])

        def hp(a):
            im = Image.fromarray(a.astype(np.uint8))
            return a - np.asarray(im.filter(ImageFilter.BoxBlur(r))).astype(int)

        o, i = hp(o), hp(i)
    d = np.abs(o - i).mean(axis=2)
    rows = []
    for n, (x0, y0, x1, y1) in rois.items():
        k = keep[y0:y1, x0:x1]
        if n.startswith("x_") or n.startswith("sky") or k.sum() < 200:
            continue
        rows.append((float(d[y0:y1, x0:x1][k].mean()), n, k.mean()))
    for r, (m, n, f) in enumerate(sorted(rows, reverse=True), 1):
        print("%2d %-26s masked MAE %6.2f  kept %3.0f%%" % (r, n, m, 100 * f))


main()
