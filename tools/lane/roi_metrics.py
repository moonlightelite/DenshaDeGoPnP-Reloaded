#!/usr/bin/env python3
"""Per-region A/B metrics for an in-play frame pair.

Usage: roi_metrics.py ORIG.png IMPL.png [--rois rois_osaki.json] [--only name,name]
                      [--crops DIR] [--scale 2]

Prints one line per region: MAE (mean abs RGB difference, 0-255), RMSE and the mean RGB of
both sides. With --crops DIR it also writes DIR/<name>.png: original | implementation | diff
(x4 gain), upscaled by --scale, so a region can be inspected as an image.
Regions are [x0, y0, x1, y1] boxes (x1/y1 exclusive) in a JSON file; the default file is
rois_osaki.json next to this script. Add your own region boxes to a copy of the file.
"""
import argparse
import json
import os

import numpy as np
from PIL import Image


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("impl")
    ap.add_argument("--rois", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "rois_osaki.json"))
    ap.add_argument("--only", default="")
    ap.add_argument("--crops", default="")
    ap.add_argument("--scale", type=int, default=2)
    a = ap.parse_args()
    o = Image.open(a.orig).convert("RGB")
    i = Image.open(a.impl).convert("RGB")
    if o.size != i.size:
        raise SystemExit("size mismatch %s vs %s" % (o.size, i.size))
    O = np.asarray(o).astype(np.int16)
    I = np.asarray(i).astype(np.int16)
    rois = {k: v for k, v in json.load(open(a.rois)).items() if not k.startswith("_")}
    if a.only:
        keep = set(a.only.split(","))
        rois = {k: v for k, v in rois.items() if k in keep}
    if a.crops:
        os.makedirs(a.crops, exist_ok=True)
    print("%-20s %8s %8s   %-16s %-16s" % ("region", "MAE", "RMSE", "orig mean RGB", "impl mean RGB"))
    for name, (x0, y0, x1, y1) in rois.items():
        d = O[y0:y1, x0:x1] - I[y0:y1, x0:x1]
        mae = float(np.mean(np.abs(d)))
        rmse = float(np.sqrt(np.mean(d.astype(np.float64) ** 2)))
        mo = O[y0:y1, x0:x1].reshape(-1, 3).mean(0)
        mi = I[y0:y1, x0:x1].reshape(-1, 3).mean(0)
        print("%-20s %8.2f %8.2f   %3d,%3d,%3d        %3d,%3d,%3d" % (name, mae, rmse, *mo, *mi))
        if a.crops:
            h = np.clip(np.abs(d) * 4, 0, 255).astype(np.uint8)
            strip = np.concatenate([np.asarray(o)[y0:y1, x0:x1], np.asarray(i)[y0:y1, x0:x1], h], axis=1)
            im = Image.fromarray(strip)
            if a.scale != 1:
                im = im.resize((im.width * a.scale, im.height * a.scale), Image.NEAREST)
            im.save(os.path.join(a.crops, name + ".png"))


if __name__ == "__main__":
    main()
