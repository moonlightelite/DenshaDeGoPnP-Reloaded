#!/usr/bin/env python3
"""fill_ppm_census.py DIR_ON DIR_OFF [DIR_ON DIR_OFF ...]

Ground-fill census of two frame series of the same autodriven run (DGF_SHOT_SWAPS=<dir>:n,n,...): DIR_ON = the default, DIR_OFF = DGF_GROUND_FILL_OFF=1 (the same run otherwise: fixed step,
DGF_TAIKOU_RUN=0). Per swap: the pixels that differ between the two frames, the ones below the cover's top edge (y >= 338: the cover is the NDC band y in [-1.25, 0.06], i.e. screen rows >= 338),
the ones outside the HUD boxes (navi strip, dial, limit label, signal panel, clock / passengers) and the ones whose cover-on colour is the cover's (0.2, 0.2, 0.184 -> (51, 51, 47) +- 3).
A run pair with 0 differing pixels in the scene area says: the cover owns no visible pixel at those frames (every pixel below the horizon is covered by real geometry).
"""
import glob
import os
import sys

import numpy as np

HUD = [(1070, 235, 1232, 540), (0, 440, 305, 712), (10, 400, 215, 450), (50, 150, 200, 280), (880, 92, 1240, 232)]
FILL = np.array([51, 51, 47])


def read_ppm(p):
    with open(p, "rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        f.readline()
        return np.frombuffer(f.read(), np.uint8).reshape(h, w, 3).astype(int)


def main():
    a = sys.argv[1:]
    tot = np.zeros(4, int)
    nframes = 0
    for on_dir, off_dir in zip(a[0::2], a[1::2]):
        for fo in sorted(glob.glob(os.path.join(off_dir, "*.ppm"))):
            fn = os.path.join(on_dir, os.path.basename(fo))
            if not os.path.exists(fn):
                continue
            on, off = read_ppm(fn), read_ppm(fo)
            d = np.abs(on - off).sum(2) > 0
            below = d.copy()
            below[:338, :] = False
            nohud = below.copy()
            for x0, y0, x1, y1 in HUD:
                nohud[y0:y1, x0:x1] = False
            fillc = nohud & (np.abs(on - FILL).max(2) <= 3)
            print("%s / %s: differing %d, below y 338 %d, outside the HUD boxes %d, of the cover's colour %d" % (os.path.basename(on_dir), os.path.basename(fo), d.sum(), below.sum(), nohud.sum(), fillc.sum()))
            tot += np.array([d.sum(), below.sum(), nohud.sum(), fillc.sum()])
            nframes += 1
    print("TOTAL %d frame pairs: differing %d, below y 338 %d, outside the HUD boxes %d, of the cover's colour %d" % ((nframes,) + tuple(tot)))


if __name__ == "__main__":
    main()
