#!/usr/bin/env python3
"""agree_mask.py ORIG1 ORIG2 PORT [--top N] [--save ERR.png]

Port error restricted to the pixels where two ORIGINAL frames of the same game moment agree exactly (e.g. the harness frame orig_p0.png and a tick-exact stop of the
sequence capture, tools/lane/orig_gldt_seq.sh): the pixels that differ between the two originals are harness phase (cloud phase, life icons, clock digits, badge blink,
navi plate order) and are excluded, so what is left is the port's own error with no phase confounder. Prints the share of agreeing pixels, the port error on them (differing
pixels, > 2 / 8 / 32 levels, summed error and its full-frame MAE) and the clusters of that error (3 px dilation) by summed error.
"""
import sys

import numpy as np
from PIL import Image
from scipy import ndimage as ndi


def main():
    a = sys.argv[1:]
    top = 30
    save = None
    paths = []
    i = 0
    while i < len(a):
        if a[i] == "--top":
            top = int(a[i + 1]); i += 2
        elif a[i] == "--save":
            save = a[i + 1]; i += 2
        else:
            paths.append(a[i]); i += 1
    o1, o2, port = [np.asarray(Image.open(p).convert("RGB")).astype(int) for p in paths[:3]]
    agree = (np.abs(o1 - o2).max(axis=2) == 0)
    print("pixels where both originals agree: %d of %d (%.1f%%)" % (agree.sum(), agree.size, 100.0 * agree.sum() / agree.size))
    e = np.abs(o1 - port).max(axis=2)
    m = np.abs(o1 - port).mean(axis=2)
    ea = np.where(agree, e, 0)
    print("port error on agree-set: differing px %d, >2: %d, >8: %d, >32: %d, sum|err| %.0f (MAE over the full frame %.4f)" % (
        (ea > 0).sum(), (ea > 2).sum(), (ea > 8).sum(), (ea > 32).sum(), np.where(agree, m, 0).sum(), np.where(agree, m, 0).sum() / agree.size))
    lab, n = ndi.label(ndi.binary_dilation(ea > 0, iterations=2))
    rows = []
    for k, sl in enumerate(ndi.find_objects(lab)):
        sel = (lab[sl] == k + 1) & agree[sl]
        rows.append((float(m[sl][sel].sum()), int((ea[sl][sel] > 0).sum()), sl[1].start, sl[0].start, sl[1].stop, sl[0].stop, int(ea[sl][sel].max())))
    rows.sort(reverse=True)
    print("clusters %d" % n)
    for r in rows[:top]:
        print("mass %7.0f px %5d  x %4d..%4d y %3d..%3d  maxerr %d" % (r[0], r[1], r[2], r[4], r[3], r[5], r[6]))
    if save:
        Image.fromarray(np.clip(ea * 16, 0, 255).astype(np.uint8)).save(save)


if __name__ == "__main__":
    main()
