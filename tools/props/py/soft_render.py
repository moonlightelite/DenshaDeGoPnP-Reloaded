"""Software replay of the ORIGINAL's batched world draws of the Osaki frame (exact geometry from the glxtrace_dd dumps):
perspective-correct, z-buffered, back-face culled, bilinear CLAMP sampling of the atlas planes, uColor tint, alpha test on D1.

usage: soft_render.py OUT.png [only_plane]
Pixels no triangle covers stay at (255,0,255).
"""
import sys, os, math, time
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.environ.get('PROPS_WORK', HERE)      # holds data/packB01 (pack_dump output), ent/ (aar_dump of YamanoteBModel), tex/ (D0..D5.bin)
DD = os.environ.get('PROPS_DD', os.path.join(WORK, 'dd'))   # glxtrace_dd draw dumps of the original frame
sys.path.insert(0, HERE)
import numpy as np
from PIL import Image
import ddread, etc1

SEQS = [(1016611, 'D3'), (1016633, 'D5'), (1016655, 'D4'), (1016677, 'D0'), (1016699, 'D2'), (1016727, 'D1')]
VPF = (-1.3553681373596191, 0.0, 0.48447084426879883, 0.48043355345726013, 0.0, 2.7473864555358887, 0.0, 0.0,
       0.7424642443656921, 0.0, 0.884401261806488, 0.8770312070846558, -7794.455078125, 0.9890584945678711,
       -5090.80810546875, -5043.38427734375)
M = np.array(VPF, dtype=np.float64).reshape(4, 4).T
TINT = np.array([0.9453125, 0.9140625, 0.6484375])
AREF = 0.501960813999176
W, H = 1280, 720
only = sys.argv[2] if len(sys.argv) > 2 else None

planes = {}
def plane(name):
    if name not in planes:
        data = open(os.path.join(WORK, 'tex', name + '.bin'), 'rb').read()
        fc, w, h, off = etc1.read_header(data)
        rgb = etc1.decode_crop(data, w, h, 0, 0, w, h, off)
        alpha = etc1.decode_crop(data, w, h, 0, 0, w, h, off + w * h // 2)[:, :, 0] if fc == 'EC1A' else None
        planes[name] = (rgb, alpha, w, h)
    return planes[name]

def bilinear(rgb, u, v, w, h):
    x = u * w - 0.5; y = v * h - 0.5
    x0 = np.floor(x).astype(int); y0 = np.floor(y).astype(int)
    fx = (x - x0)[..., None]; fy = (y - y0)[..., None]
    x0c = np.clip(x0, 0, w - 1); x1c = np.clip(x0 + 1, 0, w - 1)
    y0c = np.clip(y0, 0, h - 1); y1c = np.clip(y0 + 1, 0, h - 1)
    c00 = rgb[y0c, x0c].astype(np.float64); c10 = rgb[y0c, x1c].astype(np.float64)
    c01 = rgb[y1c, x0c].astype(np.float64); c11 = rgb[y1c, x1c].astype(np.float64)
    return (c00 * (1 - fx) + c10 * fx) * (1 - fy) + (c01 * (1 - fx) + c11 * fx) * fy

img = np.zeros((H, W, 3), dtype=np.float64) + np.array([255.0, 0.0, 255.0])
zbuf = np.full((H, W), np.inf)
NEAR = 0.5
t0 = time.time()
ntri = 0
for seq, pname in SEQS:
    if only and pname != only:
        continue
    d = ddread.read_draw(os.path.join(DD, 'draw_%08d.bin' % seq))
    pos = ddread.attr_array_fast(d, 2).astype(np.float64)
    uv = ddread.attr_array_fast(d, 1).astype(np.float64)
    idx = d['idx'].astype(np.int64)
    rgb, alpha, tw, th = plane(pname)
    n = len(pos)
    good = (np.abs(pos).max(axis=1) < 1e5)
    P = np.hstack([pos, np.ones((n, 1))])
    clip = P @ M.T                       # (n,4)
    tris = idx[:len(idx) // 3 * 3].reshape(-1, 3)
    for tri in tris:
        if not (good[tri[0]] and good[tri[1]] and good[tri[2]]):
            continue
        poly = [(clip[i], uv[i] / 4096.0) for i in tri]
        # clip against near plane w > NEAR
        out = []
        for k in range(3):
            a, b = poly[k], poly[(k + 1) % 3]
            ina = a[0][3] > NEAR; inb = b[0][3] > NEAR
            if ina:
                out.append(a)
            if ina != inb:
                t = (NEAR - a[0][3]) / (b[0][3] - a[0][3])
                out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
        if len(out) < 3:
            continue
        for k in range(1, len(out) - 1):
            tv = (out[0], out[k], out[k + 1])
            c = np.array([t[0] for t in tv])            # (3,4)
            uvt = np.array([t[1] for t in tv])          # (3,2)
            iw = 1.0 / c[:, 3]
            sx = (c[:, 0] * iw * 0.5 + 0.5) * W
            sy = (c[:, 1] * iw * 0.5 + 0.5) * H          # GL window coords (y up)
            sz = c[:, 2] * iw
            area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0])
            if area <= 1e-9:                              # CCW = front in GL window coords; cull back
                continue
            x0 = max(0, int(math.floor(sx.min()))); x1 = min(W - 1, int(math.ceil(sx.max())))
            y0 = max(0, int(math.floor(sy.min()))); y1 = min(H - 1, int(math.ceil(sy.max())))
            if x1 < x0 or y1 < y0:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
            w0 = ((sx[1] - gx) * (sy[2] - gy) - (sx[2] - gx) * (sy[1] - gy)) / area
            w1 = ((sx[2] - gx) * (sy[0] - gy) - (sx[0] - gx) * (sy[2] - gy)) / area
            w2 = 1.0 - w0 - w1
            m = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
            if not m.any():
                continue
            z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2]
            # image row = H-1-floor(gy)
            rows = (H - 1 - np.floor(gy).astype(int))
            cols = np.floor(gx).astype(int)
            zb = zbuf[rows, cols]
            m &= (z < zb) & (z > -1.0) & (z < 1.0)
            if not m.any():
                continue
            pw = w0 * iw[0] + w1 * iw[1] + w2 * iw[2]
            u = (w0 * uvt[0, 0] * iw[0] + w1 * uvt[1, 0] * iw[1] + w2 * uvt[2, 0] * iw[2]) / pw
            v = (w0 * uvt[0, 1] * iw[0] + w1 * uvt[1, 1] * iw[1] + w2 * uvt[2, 1] * iw[2]) / pw
            col = bilinear(rgb, u, v, tw, th) * TINT * (1.0)
            if alpha is not None:
                a = bilinear(alpha[:, :, None].repeat(3, axis=2), u, v, tw, th)[..., 0] / 255.0
                m &= a > AREF
            zbuf[rows[m], cols[m]] = z[m]
            img[rows[m], cols[m]] = np.clip(col[m], 0, 255)
            ntri += 1
    print(pname, 'done', len(tris), 'tris', round(time.time() - t0, 1), 's')
Image.fromarray(img.astype(np.uint8)).save(sys.argv[1])
print('wrote', sys.argv[1], 'triangles drawn', ntri)
