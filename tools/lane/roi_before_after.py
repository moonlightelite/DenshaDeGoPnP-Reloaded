#!/usr/bin/env python3
"""roi_before_after.py ORIG BEFORE AFTER [--rois name=x0,y0,x1,y1 ...]
MAE / max error / count of pixels with error > 8 per ROI for BEFORE and AFTER against ORIG, and the full-frame error with the
time-phase regions masked (clock, passenger meter, sky clouds, pulsing badges), plus the number of pixels BEFORE and AFTER differ."""
import sys
import numpy as np
from PIL import Image

orig, before, after = sys.argv[1:4]
O = np.asarray(Image.open(orig).convert("RGB")).astype(np.int16)
B = np.asarray(Image.open(before).convert("RGB")).astype(np.int16)
A = np.asarray(Image.open(after).convert("RGB")).astype(np.int16)
rois = {"marker": (95, 436, 155, 480), "hud_dial": (0, 440, 305, 712), "hud_signal_panel": (50, 150, 200, 280),
        "hud_limit_label": (10, 400, 215, 450), "hud_navi_strip": (1070, 235, 1232, 540)}
for a in sys.argv[4:]:
    if a == "--rois":
        continue
    k, v = a.split("=")
    rois[k] = tuple(int(x) for x in v.split(","))
# time-phase regions to mask in the full-frame number (rois_osaki.json boxes)
mask_boxes = {"clock": (880, 140, 1225, 232), "passengers": (880, 92, 1240, 142), "sky": (545, 105, 830, 330),
              "badges": (1028, 548, 1250, 690)}
mask = np.ones(O.shape[:2], bool)
for (x0, y0, x1, y1) in mask_boxes.values():
    mask[y0:y1, x0:x1] = False


def stats(X, box=None):
    d = np.abs(X - O).max(axis=2) if False else np.abs(X - O).mean(axis=2)
    if box is not None:
        x0, y0, x1, y1 = box
        d = d[y0:y1, x0:x1]
    return d.mean(), d.max(), int((d > 8).sum())


print("%-18s %-28s %-28s" % ("region", "before MAE/max/n>8", "after MAE/max/n>8"))
for k, box in rois.items():
    b = stats(B, box)
    a = stats(A, box)
    print("%-18s %7.3f %6.1f %6d        %7.3f %6.1f %6d" % (k, b[0], b[1], b[2], a[0], a[1], a[2]))
for name, X in (("before", B), ("after", A)):
    d = np.abs(X - O).mean(axis=2)
    print("full frame masked (%s): MAE %.4f  n>8 %d" % (name, d[mask].mean(), int((d[mask] > 8).sum())))
    print("full frame unmasked (%s): MAE %.4f" % (name, d.mean()))
dd = np.abs(A - B).max(axis=2)
ys, xs = np.nonzero(dd)
print("pixels differing before vs after: %d" % len(ys))
if len(ys):
    print("bbox of the change: x %d..%d y %d..%d" % (xs.min(), xs.max(), ys.min(), ys.max()))
