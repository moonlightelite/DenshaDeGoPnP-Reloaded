#!/usr/bin/env python3
"""sky_shift.py A B: horizontal shift (px) that best aligns the cloud pixels of B to A (region = pixels where the frames differ, sky box)."""
import sys

import numpy as np
from PIL import Image

A = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(float)
B = np.asarray(Image.open(sys.argv[2]).convert("RGB")).astype(float)
x0, y0, x1, y1 = 40, 90, 860, 300
sky = (np.abs(A - B).max(axis=2) > 0)
reg = np.zeros(sky.shape, bool)
reg[y0:y1, x0:x1] = True
mask = sky & reg
print("sky pixels used:", mask.sum())
best = []
for s in range(-300, 301):
    # compare A[y, x] with B[y, x + s] on pixels where the shifted source is inside the box
    Bs = np.roll(B, -s, axis=1)
    ms = mask & np.roll(mask, -s, axis=1)
    if ms.sum() < 5000:
        continue
    e = np.abs(A - Bs).mean(axis=2)[ms].mean()
    best.append((e, s, int(ms.sum())))
best.sort()
for e, s, n in best[:8]:
    print("shift %+4d  err %.3f  n %d" % (s, e, n))
