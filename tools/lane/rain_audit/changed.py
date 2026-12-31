import sys
import numpy as np
from PIL import Image
def load(p):
    return np.array(Image.open(p).convert('RGB')).astype(np.float64)
o, q, r = load(sys.argv[1]), load(sys.argv[2]), load(sys.argv[3])
diff = np.abs(q - r).max(axis=2) > 0
print('changed pixels', int(diff.sum()))
eq = np.abs(q - o).sum(axis=2)
er = np.abs(r - o).sum(axis=2)
better = (er < eq) & diff
worse = (er > eq) & diff
print('closer to the original', int(better.sum()), 'farther', int(worse.sum()), 'equal', int((diff & (er == eq)).sum()))
print('sum |err| on changed pixels: before %.0f after %.0f' % (eq[diff].sum(), er[diff].sum()))
boxes = {'front glow (1100..1260 x 255..390)': (1100, 255, 1260, 390), 'rear glow (690..720 x 360..375)': (690, 360, 720, 375), 'sky (0..1280 x 0..300 outside glow)': (0, 0, 1280, 255), 'ground (0..1280 x 390..720)': (0, 390, 1280, 720)}
for n, (x0, y0, x1, y1) in boxes.items():
    m = diff[y0:y1, x0:x1]
    print('%-40s changed %6d  err before %9.0f after %9.0f' % (n, int(m.sum()), eq[y0:y1, x0:x1][m].sum(), er[y0:y1, x0:x1][m].sum()))
ys, xs = np.where(diff)
print('changed bbox', xs.min(), ys.min(), xs.max(), ys.max())
