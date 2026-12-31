"""Pixel comparison of two lane frames: differing pixel count, bounding box, largest channel difference.

usage: python3 -B -I cmp_frames.py A.png B.png
"""
import sys

import numpy as np
from PIL import Image

a_im = Image.open(sys.argv[1]).convert("RGBA")
b_im = Image.open(sys.argv[2]).convert("RGBA")
print("A", sys.argv[1], a_im.size)
print("B", sys.argv[2], b_im.size)
if a_im.size != b_im.size:
    print("sizes differ: no pixel comparison")
    sys.exit(0)
a = np.asarray(a_im).astype(np.int32)
b = np.asarray(b_im).astype(np.int32)
diff = np.any(a != b, axis=2)
n = int(diff.sum())
print("differing pixels: %d of %d" % (n, diff.size))
if n:
    ys, xs = np.nonzero(diff)
    print("bbox x=[%d,%d] y=[%d,%d] (%dx%d)" % (xs.min(), xs.max(), ys.min(), ys.max(),
                                              xs.max() - xs.min() + 1, ys.max() - ys.min() + 1))
    print("max channel difference: %d" % int(np.abs(a - b).max()))
else:
    print("pixel-identical")
