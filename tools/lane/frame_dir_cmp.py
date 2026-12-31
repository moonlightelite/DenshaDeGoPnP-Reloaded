#!/usr/bin/env python3
"""cmpdirs.py A B [mae_flag] - compare the same-named PPMs of two directories: MAE, px>=24, structural cells (4px cells mean>14), clusters."""
import sys, os, glob
import numpy as np
from PIL import Image

A, B = sys.argv[1], sys.argv[2]
thr = float(sys.argv[3]) if len(sys.argv) > 3 else 14.0
names = sorted(set(os.path.basename(p) for p in glob.glob(A + '/*.ppm')) & set(os.path.basename(p) for p in glob.glob(B + '/*.ppm')))
print('%-14s %8s %8s %8s %s' % ('frame', 'MAE', 'px>=24', 'cells', 'worst cluster bbox'))
bad = 0
for n in names:
    a = np.asarray(Image.open(os.path.join(A, n)).convert('RGB')).astype(np.int16)
    b = np.asarray(Image.open(os.path.join(B, n)).convert('RGB')).astype(np.int16)
    if a.shape != b.shape:
        print(n, 'size mismatch')
        continue
    dm = np.abs(a - b).mean(axis=2)
    d = np.abs(a - b).max(axis=2)
    H, W = dm.shape
    cells = dm[: H // 4 * 4, : W // 4 * 4].reshape(H // 4, 4, W // 4, 4).mean(axis=(1, 3))
    st = cells > thr
    ys, xs = np.nonzero(st)
    bb = ''
    if len(ys):
        bb = 'x%d..%d y%d..%d' % (xs.min() * 4, xs.max() * 4 + 4, ys.min() * 4, ys.max() * 4 + 4)
    flag = '  <==' if st.sum() > 40 or dm.mean() > 2.0 else ''
    if flag:
        bad += 1
    print('%-14s %8.3f %8d %8d %s%s' % (n, dm.mean(), int((d >= 24).sum()), int(st.sum()), bb, flag))
print('frames compared %d, flagged %d' % (len(names), bad))
