import os
import sys

import numpy as np
from PIL import Image

a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
b = np.asarray(Image.open(sys.argv[2]).convert("RGB")).astype(int)
m = np.abs(a - b).mean(axis=2)
mx = np.abs(a - b).max(axis=2)
tot = m.sum()
print("total mass %.0f MAE %.4f" % (tot, m.mean()))
for lo, hi in ((0, 0), (1, 1), (2, 2), (3, 8), (9, 32), (33, 255)):
    sel = (mx >= lo) & (mx <= hi)
    if lo == 0:
        sel = mx == 0
    print("maxerr %3d..%3d: px %6d  mass %8.0f (%.1f%%)" % (lo, hi, int(sel.sum()), m[sel].sum(), 100 * m[sel].sum() / tot))
# box shares
boxes = {"fence+tree": (420, 282, 606, 464), "horizon wires x660-1280": (660, 255, 1280, 400), "HUD right": (800, 0, 1280, 360), "sky left": (0, 0, 660, 282), "rest": None}
used = np.zeros(m.shape, bool)
for name, bx in boxes.items():
    if bx is None:
        sel = ~used
    else:
        x0, y0, x1, y1 = bx
        sel = np.zeros(m.shape, bool)
        sel[y0:y1, x0:x1] = True
        sel &= ~used
        used |= sel
    print("%-26s mass %8.0f (%.1f%%)  px>8: %d" % (name, m[sel].sum(), 100 * m[sel].sum() / tot, int(((mx > 8) & sel).sum())))
