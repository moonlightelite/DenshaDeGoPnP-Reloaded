#!/usr/bin/env python3
"""clusters.py A B [--top N] [--dil D] [--save PREFIX]: MAE, differing pixel count and clustered error mass between two frames (PPM/PNG)."""
import sys

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

args = sys.argv[1:]
top = 25
dil = 3
save = None
paths = []
i = 0
while i < len(args):
    if args[i] == "--top":
        top = int(args[i + 1]); i += 2
    elif args[i] == "--dil":
        dil = int(args[i + 1]); i += 2
    elif args[i] == "--save":
        save = args[i + 1]; i += 2
    else:
        paths.append(args[i]); i += 1
A = np.asarray(Image.open(paths[0]).convert("RGB")).astype(int)
B = np.asarray(Image.open(paths[1]).convert("RGB")).astype(int)
m = np.abs(A - B).mean(axis=2)
d = np.abs(A - B).max(axis=2)
print("%s vs %s: MAE %.4f  differing px %d  >8: %d  >32: %d" % (paths[0].split("/")[-1], paths[1].split("/")[-1], m.mean(), int((d > 0).sum()), int((d > 8).sum()), int((d > 32).sum())))
lab, n = ndi.label(ndi.binary_dilation(d > 0, iterations=dil))
tot = m.sum()
rows = []
for k, sl in enumerate(ndi.find_objects(lab)):
    sel = lab[sl] == k + 1
    rows.append((float(m[sl][sel].sum()), int((d[sl][sel] > 0).sum()), sl[1].start, sl[0].start, sl[1].stop, sl[0].stop, float(m[sl][sel].max())))
rows.sort(reverse=True)
print("clusters %d" % n)
for r in rows[:top]:
    print("mass %8.0f (%5.1f%%) px %6d  x %4d..%4d y %3d..%3d  maxerr %.0f" % (r[0], 100 * r[0] / tot, r[1], r[2], r[4], r[3], r[5], r[6]))
if save:
    Image.fromarray(np.clip(d * 8, 0, 255).astype(np.uint8)).save(save)
