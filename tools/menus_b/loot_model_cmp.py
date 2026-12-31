#!/usr/bin/env python3
"""loot_model_cmp.py - compare the route-select page's 3D train of the implementation against the original's frame.

  loot_model_cmp.py ORIG.png IMPL.png [--out DIFF.png] [--roi NAME=x0,y0,x1,y1 ...]

Both images are 1280x720. The BgPic photograph behind the page is random per boot and absent in the forced-boot scenario
(DGF_MENU_STEP=SubChoose:..), so a full-frame number is dominated by it; the default ROIs sit on the opaque car body (cab front,
body side, the far cars), where the photograph never shows through. Prints mean absolute error per ROI (0..255, over RGB) and the
fraction of pixels differing by more than 8; --out writes a side-by-side crop (original | implementation | x4 difference) of the
model region.
"""
import argparse
import sys

import numpy as np
from PIL import Image

DEFAULT_ROIS = {
    # the opaque body below the cab windows and the cab front plate (original nm_02.png: front car seen from front-right)
    "cab_front": (330, 330, 520, 440),
    "body_side": (560, 250, 770, 340),
    "far_cars": (770, 300, 860, 370),
}


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(np.int32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("impl")
    ap.add_argument("--out")
    ap.add_argument("--roi", action="append", default=[])
    args = ap.parse_args()
    a = load(args.orig)
    b = load(args.impl)
    if a.shape != b.shape:
        print("size mismatch", a.shape, b.shape)
        return 2
    rois = dict(DEFAULT_ROIS)
    for r in args.roi:
        name, box = r.split("=")
        rois[name] = tuple(int(v) for v in box.split(","))
    for name, (x0, y0, x1, y1) in rois.items():
        d = np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1])
        print("%-10s MAE %.3f  >8: %.2f%%  (%d,%d)-(%d,%d)" % (name, d.mean(), 100.0 * (d.max(axis=2) > 8).mean(), x0, y0, x1, y1))
    if args.out:
        x0, y0, x1, y1 = 290, 170, 900, 540
        ca, cb = a[y0:y1, x0:x1], b[y0:y1, x0:x1]
        diff = np.clip(np.abs(ca - cb) * 4, 0, 255)
        strip = np.concatenate([ca, cb, diff], axis=1).astype(np.uint8)
        Image.fromarray(strip).save(args.out)
        print("wrote", args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
