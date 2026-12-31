#!/usr/bin/env python3
"""Ranked per-region report for an original/implementation frame pair (route reference frames).

Usage: route_pair_report.py ORIG.png IMPL.png ROIS.json OUTDIR [--exclude name,name]

Prints the regions sorted by MAE (largest first), skipping the excluded (time-phase) regions, and writes
OUTDIR/sbs_<name>.png (orig | impl | diff x4) for every region plus OUTDIR/sbs_full.png (the whole frame pair).
Regions whose name starts with "x_" or "sky" are treated as phase/HUD regions and listed separately.
"""
import argparse
import json
import os

import numpy as np
from PIL import Image


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig"); ap.add_argument("impl"); ap.add_argument("rois"); ap.add_argument("out")
    ap.add_argument("--exclude", default="")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    o = Image.open(a.orig).convert("RGB"); i = Image.open(a.impl).convert("RGB")
    O = np.asarray(o).astype(np.int16); I = np.asarray(i).astype(np.int16)
    rois = {k: v for k, v in json.load(open(a.rois)).items() if not k.startswith("_")}
    ex = set(a.exclude.split(",")) if a.exclude else set()
    rows, phase = [], []
    for n, (x0, y0, x1, y1) in rois.items():
        d = O[y0:y1, x0:x1] - I[y0:y1, x0:x1]
        mae = float(np.abs(d).mean())
        (phase if (n in ex or n.startswith("x_") or n.startswith("sky")) else rows).append((mae, n))
        h = np.clip(np.abs(d) * 4, 0, 255).astype(np.uint8)
        strip = np.concatenate([np.asarray(o)[y0:y1, x0:x1], np.asarray(i)[y0:y1, x0:x1], h], axis=1)
        Image.fromarray(strip).save(os.path.join(a.out, "sbs_%s.png" % n))
    full = np.concatenate([np.asarray(o), np.asarray(i)], axis=1)
    Image.fromarray(full).resize((1920, 360)).save(os.path.join(a.out, "sbs_full.png"))
    print("ranked (scene regions):")
    for k, (m, n) in enumerate(sorted(rows, reverse=True), 1):
        print("%2d %-26s MAE %6.2f" % (k, n, m))
    print("phase/ignored:", ", ".join("%s %.1f" % (n, m) for m, n in phase))


if __name__ == "__main__":
    main()
