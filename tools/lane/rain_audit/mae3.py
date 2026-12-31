import sys
import numpy as np
from PIL import Image
def load(p):
    return np.array(Image.open(p).convert('RGB')).astype(np.float64)
o = load(sys.argv[1])
names = sys.argv[2:]
imgs = [(n, load(n)) for n in names]
# HUD mask: ignore the right column plate and the bottom strip like earlier tools? plain full frame, plus a scene box (x 300..640, y 330..600) and the train box
def mae(a, b, box=None):
    if box:
        x0, y0, x1, y1 = box
        a = a[y0:y1, x0:x1]; b = b[y0:y1, x0:x1]
    return float(np.abs(a - b).mean())
print('full-frame MAE vs original')
for n, im in imgs:
    print('  %-70s full %.4f  train box(690..1260,250..430) %.4f  scene box(300..640,330..600) %.4f' % (n[-60:], mae(o, im), mae(o, im, (690, 250, 1260, 430)), mae(o, im, (300, 330, 640, 600))))
if len(imgs) >= 2:
    a, b = imgs[0][1], imgs[1][1]
    d = np.abs(a - b).max(axis=2)
    print('pixels differing between the first two impl frames:', int((d > 0).sum()), ' > 8:', int((d > 8).sum()))
