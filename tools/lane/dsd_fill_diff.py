"""dsd_fill_diff.py DIR_A DIR_B  : per-mark differing pixels between two route captures (impl_route_multi.sh m*.png); the ground-fill census compares DGF_GROUND_FILL_OFF=1 against the default.
"""
import sys, glob, os
import numpy as np
from PIL import Image
a, b = sys.argv[1], sys.argv[2]
tot = 0
for fa in sorted(glob.glob(os.path.join(a, "m*.png"))):
    fb = os.path.join(b, os.path.basename(fa))
    if not os.path.exists(fb):
        print(os.path.basename(fa), "missing in B"); continue
    A = np.asarray(Image.open(fa).convert("RGB"), np.int16); B = np.asarray(Image.open(fb).convert("RGB"), np.int16)
    d = (np.abs(A - B).sum(2) > 0)
    n = int(d.sum()); tot += n
    ys, xs = np.nonzero(d)
    box = (xs.min(), ys.min(), xs.max(), ys.max()) if n else None
    print("%-10s differing pixels %7d  bbox %s" % (os.path.basename(fa), n, box))
print("TOTAL", tot)
