#!/usr/bin/env python3
"""frame_px_list.py A.ppm [B.png|B.ppm] [--list] : the differing pixels between two frames (default B = the original's orig_p0.png, the reference of the matched-phase Osaki frame).

Prints MAE, the number of differing pixels, how many differ by exactly one level / by more / by more than 8 levels; --list names every differing pixel (largest error first) with both RGB values."""
import os
import sys

import numpy as np
from PIL import Image

ORIG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "local", "research", "captures", "2026-10-17_inplay", "orig_p0.png")
if not os.path.exists(ORIG):   # a worktree does not carry the untracked captures: the main checkout does
    ORIG = "/code/densha_de_go_reimplementation/local/research/captures/2026-10-17_inplay/orig_p0.png"


def load(p):
    return np.asarray(Image.open(p).convert("RGB")).astype(int)


def main():
    a = load(sys.argv[1])
    b = load(sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith("--") else ORIG)
    d = np.abs(a - b)
    m = d.max(axis=2)
    print("MAE %.4f differing px %d (1 level: %d, > 1: %d, > 8: %d)" % (d.mean(), int((m > 0).sum()), int((m == 1).sum()), int((m > 1).sum()), int((m > 8).sum())))
    if "--list" in sys.argv:
        ys, xs = np.nonzero(m)
        for y, x in sorted(zip(ys, xs), key=lambda t: -m[t[0], t[1]]):
            print("(%d,%d) first %s second %s max %d" % (x, y, a[y, x].tolist(), b[y, x].tolist(), m[y, x]))


main()
