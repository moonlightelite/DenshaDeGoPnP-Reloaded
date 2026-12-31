import os, sys
import numpy as np
from PIL import Image
a, b = sys.argv[1], sys.argv[2]
rows = []
def frames(d):
    out = {}
    for f in sorted(os.listdir(d)):
        p = os.path.join(d, f)
        if f.endswith('.ppm'):
            out[f[:-4]] = p
        elif f.endswith('_d') and os.path.isdir(p):
            for g in sorted(os.listdir(p)):
                if g.endswith('.ppm'):
                    out['%s/%s' % (f[:-2], g[:-4])] = os.path.join(p, g)
    return out
A, B = frames(a), frames(b)
print('%-34s %8s %8s %6s  %s' % ('screen', 'MAE', 'px>=24', 'cells', 'note'))
n = ident = 0
for k in sorted(set(A) | set(B)):
    if k not in A or k not in B:
        print('%-34s only in %s' % (k, 'ARM' if k in A else 'PACK'))
        continue
    x = np.asarray(Image.open(A[k]).convert('RGB')).astype(np.int16)
    y = np.asarray(Image.open(B[k]).convert('RGB')).astype(np.int16)
    if x.shape != y.shape:
        print('%-34s size mismatch' % k)
        continue
    d = np.abs(x - y)
    dm = d.mean(axis=2)
    H, W = dm.shape
    cells = dm[:H // 4 * 4, :W // 4 * 4].reshape(H // 4, 4, W // 4, 4).mean(axis=(1, 3))
    mae = float(dm.mean())
    n += 1
    ident += mae == 0
    ys, xs = np.nonzero(d.max(axis=2) >= 24)
    bb = 'x%d..%d y%d..%d' % (xs.min(), xs.max(), ys.min(), ys.max()) if len(ys) else ''
    print('%-34s %8.4f %8d %6d  %s%s' % (k, mae, int((d.max(axis=2) >= 24).sum()), int((cells > 14).sum()), bb, '   <== above 0.5' if mae > 0.5 else ''))
print('frames compared %d, identical %d' % (n, ident))
