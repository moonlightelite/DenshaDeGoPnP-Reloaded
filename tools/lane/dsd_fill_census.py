#!/usr/bin/env python3
"""dsd_fill_census.py DIR_ON DIR_OFF

Ground-fill census of two route captures made by tools/lane/impl_route_multi.sh (m<metres>.png): DIR_ON = the default (the cover drawn), DIR_OFF = DGF_GROUND_FILL_OFF=1. Per mark: the pixels that
differ below the cover's top edge (y >= 340), the ones outside the HUD boxes (navi strip, dial, limit label, signal panel, clock / passengers), the ones where the cover-off frame shows the clear colour
(a real geometry gap the cover hid) and the ones whose cover-on colour is the cover's (0.2, 0.2, 0.184) = (51, 51, 47) +- 3. The two runs are separate autodriven runs: differences elsewhere are the runs', not the cover's.
"""
import glob
import os
import sys

import numpy as np
from PIL import Image

HUD = [(1070, 235, 1232, 540), (0, 440, 305, 712), (10, 400, 215, 450), (50, 150, 200, 280), (880, 92, 1240, 232)]
FILL = np.array([51, 51, 47])


def main():
    on_dir, off_dir = sys.argv[1], sys.argv[2]
    tot = np.zeros(4, int)
    for fo in sorted(glob.glob(os.path.join(off_dir, "m*.png"))):
        fn = os.path.join(on_dir, os.path.basename(fo))
        if not os.path.exists(fn):
            continue
        off = np.asarray(Image.open(fo).convert("RGB")).astype(int)
        on = np.asarray(Image.open(fn).convert("RGB")).astype(int)
        d = np.abs(on - off).sum(2) > 0
        d[:340, :] = False
        mask = np.ones_like(d)
        for (x0, y0, x1, y1) in HUD:
            mask[y0:y1, x0:x1] = False
        out = d & mask
        gap = out & (off.sum(2) <= 6)
        fillc = out & (np.abs(on - FILL).max(2) <= 3)
        print("%-12s differing %6d, outside the HUD boxes %5d, cover-off frame black (gap) %4d, cover colour %4d" % (os.path.basename(fo), d.sum(), out.sum(), gap.sum(), fillc.sum()))
        tot += np.array([d.sum(), out.sum(), gap.sum(), fillc.sum()])
    print("TOTAL differing %d, outside the HUD %d, gap pixels %d, cover-colour pixels %d" % tuple(tot))


if __name__ == "__main__":
    main()
