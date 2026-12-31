"""Software model of the original's rain draws (alpha > 0 ones): rasterise the recorded matrices of draws 270..272 of Osaka 32 ring frame 1852 with the moon texture, add on the port's frame without particles
(o32q) and compare with the original's screenshot: validates texture, alpha, blend and mesh of the draw model (the particles themselves are invisible in the original's frame otherwise)."""
import sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
sys.path.insert(0, '/code/lane_wt/lmp/py')
import numpy as np
from PIL import Image
import gldt_report as R
import etc1

W, H = 1280, 720
cap = R.load('/code/lane_wt/dsd/orig/o32', 1852)
base = np.array(Image.open(sys.argv[1]).convert('RGB')).astype(np.float64)       # port frame without particles
orig = np.array(Image.open('/code/lane_wt/dsd/orig/o32/shot_1852.ppm').convert('RGB')).astype(np.float64)
data = open('/code/lane_wt/lmp/rain_orig_tex.bin', 'rb').read()
tex = etc1.decode(data, 128, 128).astype(np.float64)   # (128,128,3)

def sample(u, v):
    x = np.clip(u * 128 - 0.5, 0, 127)
    y = np.clip(v * 128 - 0.5, 0, 127)
    x0 = np.floor(x).astype(int); y0 = np.floor(y).astype(int)
    x1 = np.minimum(x0 + 1, 127); y1 = np.minimum(y0 + 1, 127)
    fx = (x - x0)[..., None]; fy = (y - y0)[..., None]
    return (tex[y0, x0] * (1 - fx) * (1 - fy) + tex[y0, x1] * fx * (1 - fy) + tex[y1, x0] * (1 - fx) * fy + tex[y1, x1] * fx * fy)

add = np.zeros((H, W, 3))
for i in (270, 271, 272, 264, 265, 266, 267, 268, 269):
    d = cap.draws[i]
    a = d['uni']['uColor']['v'][3]
    if a <= 0:
        continue
    col = np.array(d['uni']['uColor']['v'][:3])
    U = np.array(d['uni']['uMVPMatrix']['v'], dtype=np.float64).reshape(4, 4).T
    P = cap.verts(d, 'pos').astype(np.float64)
    UV = cap.verts(d, 'uv').astype(np.float64) / 4096.0
    clip = (U @ np.c_[P, np.ones(len(P))].T).T
    ndc = clip[:, :3] / clip[:, 3:4]
    sx = (ndc[:, 0] * 0.5 + 0.5) * W
    sy = (1 - (ndc[:, 1] * 0.5 + 0.5)) * H
    idx = cap.indices(d).astype(int).reshape(-1, 3)
    for tri in idx:
        x = sx[tri]; y = sy[tri]
        area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0])
        # GL: window y up; our y is down, so CCW in GL = negative area here -> front facing when area < 0 ... cull BACK
        if area >= 0 or abs(area) < 1e-9:
            continue
        x0, x1 = int(max(0, np.floor(x.min()))), int(min(W - 1, np.ceil(x.max())))
        y0, y1 = int(max(0, np.floor(y.min()))), int(min(H - 1, np.ceil(y.max())))
        if x1 < x0 or y1 < y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        w0 = ((x[1] - gx) * (y[2] - gy) - (x[2] - gx) * (y[1] - gy)) / area
        w1 = ((x[2] - gx) * (y[0] - gy) - (x[0] - gx) * (y[2] - gy)) / area
        w2 = 1 - w0 - w1
        m = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
        if not m.any():
            continue
        # perspective-correct uv
        iw = 1.0 / clip[tri, 3]
        pw0, pw1, pw2 = w0 * iw[0], w1 * iw[1], w2 * iw[2]
        s = pw0 + pw1 + pw2
        u = (pw0 * UV[tri[0], 0] + pw1 * UV[tri[1], 0] + pw2 * UV[tri[2], 0]) / s
        v = (pw0 * UV[tri[0], 1] + pw1 * UV[tri[1], 1] + pw2 * UV[tri[2], 1]) / s
        t = sample(np.where(m, u, 0), np.where(m, v, 0))
        contrib = t * col * a    # src rgb * src alpha, 0..255 scale (tex in 0..255)
        sub = add[y0:y1 + 1, x0:x1 + 1]
        sub[m] += contrib[m]
model = np.clip(np.rint(base + add), 0, 255)
ys, xs = np.where(add.sum(axis=2) > 0.5)
print('modelled additive pixels', len(ys), 'max add', add.max())
def mae(a, b, mask):
    return float(np.abs(a - b)[mask].mean())
mask = add.sum(axis=2) > 0.5
print('on the pixels the model touches: MAE vs original  base %.4f  with model %.4f' % (mae(base, orig, mask), mae(model, orig, mask)))
print('full frame MAE vs original  base %.4f  with model %.4f' % (float(np.abs(base - orig).mean()), float(np.abs(model - orig).mean())))
