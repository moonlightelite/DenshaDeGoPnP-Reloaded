#!/usr/bin/env python3
"""metrics.py ORIG IMPL [IMPL ...] -- per-ROI mean absolute error (0..255, RGB) of impl frames vs one original frame.

ROIs are 1280x720 pixel boxes (x0, y0, x1, y1), chosen per screen with the -r option:
  full    the whole frame
  list    line-select rows and their titles (280..1000, 150..500)
  photo   photo-only patches (A 130..205 x 440..720, B 1080..1150 x 440..700, D 1040..1150 x 120..380)
  pause   the pause menu column (380..900 x 40..460)
  sc      the start-check ellipse and its text (380..900 x 120..560)
Prints one line per impl frame: MAE per ROI and the photo-patch bias (impl - orig, mean signed).
"""
import sys
import numpy as np
from PIL import Image

ROIS = {
    "full": [(0, 0, 1280, 720)],
    "list": [(280, 150, 1000, 500)],
    "photo": [(130, 440, 205, 720), (1080, 440, 1150, 700), (1040, 120, 1150, 380)],
    "pause": [(380, 40, 900, 460)],
    "sc": [(380, 120, 900, 560)],
}


def load(path):
    im = Image.open(path).convert("RGB")
    if im.size != (1280, 720):
        im = im.resize((1280, 720), Image.BILINEAR)
    return np.asarray(im).astype(np.float64)


def roi_stats(a, b, boxes):
    diffs = []
    for x0, y0, x1, y1 in boxes:
        diffs.append(np.abs(a[y0:y1, x0:x1] - b[y0:y1, x0:x1]).ravel())
    d = np.concatenate(diffs)
    return float(d.mean())


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    orig = load(argv[1])
    for p in argv[2:]:
        imp = load(p)
        parts = []
        for name, boxes in ROIS.items():
            parts.append("%s=%.2f" % (name, roi_stats(orig, imp, boxes)))
        bias = []
        for x0, y0, x1, y1 in ROIS["photo"]:
            bias.append(float((imp[y0:y1, x0:x1] - orig[y0:y1, x0:x1]).mean()))
        print("%s  %s  photo_bias=%.1f" % (p.split("/")[-1], "  ".join(parts), sum(bias) / len(bias)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
