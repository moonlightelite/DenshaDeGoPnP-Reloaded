"""Oracle id buffers: software replay of the original's batched world draws + per-pixel plane / record / class attribution.
usage: soft_classes.py OUTPREFIX   -> OUTPREFIX_rgb.png, OUTPREFIX_class.npy (uint8 index into classes.NAMES, 255 = none),
                                      OUTPREFIX_rec.npy (int32 OkiTable record index, -1 = none), OUTPREFIX_plane.npy (uint8 0..5)
"""
import sys, os, math, time, csv, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, '/tmp/claude-1000/-code-densha-de-go-reimplementation/001131ca-115d-4c64-8a70-68c32451ed35/scratchpad/buildings/an')
import numpy as np
from PIL import Image
import ddread, etc1, tokens, classes

DD = '/tmp/claude-1000/-code-densha-de-go-reimplementation/001131ca-115d-4c64-8a70-68c32451ed35/scratchpad/buildings/orig2/dd'
PACK = os.path.join(HERE, 'data/packB01'); ENT = os.path.join(HERE, 'ent')
SEQS = [(1016611, 'D3'), (1016633, 'D5'), (1016655, 'D4'), (1016677, 'D0'), (1016699, 'D2'), (1016727, 'D1')]
PIDX = {'D0': 0, 'D1': 1, 'D2': 2, 'D3': 3, 'D4': 4, 'D5': 5}
TID2PLANE = {0x110000: 'D0', 0x11096c: 'D1', 0x111072: 'D2', 0x1109d3: 'D3', 0x1109d5: 'D4', 0x110a18: 'D5'}
VPF = (-1.3553681373596191, 0.0, 0.48447084426879883, 0.48043355345726013, 0.0, 2.7473864555358887, 0.0, 0.0,
       0.7424642443656921, 0.0, 0.884401261806488, 0.8770312070846558, -7794.455078125, 0.9890584945678711,
       -5090.80810546875, -5043.38427734375)
M = np.array(VPF, dtype=np.float64).reshape(4, 4).T
TINT = np.array([0.9453125, 0.9140625, 0.6484375])
AREF = 0.501960813999176
W, H = 1280, 720
GQ = 0.02

# ---------------- vertex -> (record, class) table from the window records (cursor 976, viewType 1)
oki = list(csv.DictReader(open(os.path.join(PACK, 'oki.tsv')), delimiter='\t'))
ptr = list(csv.DictReader(open(os.path.join(PACK, 'ptr.tsv')), delimiter='\t'))
sizes, toks = tokens.yamb_tokens()
def window(cursor, vt):
    okiCount = 37
    stride = 8 if vt <= 2 else 16
    xc = stride + cursor
    slot0 = ((xc >> 3) - (okiCount - 1)) + 3
    xc0 = cursor - (16 if vt >= 3 else 0)
    start0 = (xc0 >> 3) + okiCount - 6
    slots = list(range(slot0, slot0 + okiCount - 1)) + [start0 - i for i in range(okiCount - 1)]
    recs = collections.OrderedDict()
    for s in slots:
        if s < 0 or s >= len(ptr):
            continue
        r = int(ptr[s]['start'])
        while r < len(oki):
            recs.setdefault(r, oki[r])
            if int(oki[r]['term']):
                break
            r += 1
    return recs
cache = {}
def blocks(m):
    if m in cache:
        return cache[m]
    eid = tokens.entry_id(sizes, toks, 1, m)
    out = []
    p = os.path.join(ENT, '%08x.bin' % eid) if eid else None
    if p and os.path.exists(p):
        b = open(p, 'rb').read()
        blk, texCount, matWords = b[8], b[7], b[11]
        bounds = struct.unpack_from('<4f', b, 12)
        matOff = struct.unpack_from('<H', b, 12 + 16)[0]
        tidOff = struct.unpack_from('<H', b, 12 + 18)[0]
        tbl = struct.unpack_from('<H', b, 0x22)[0]
        texIds = list(struct.unpack_from('<%dI' % texCount, b, tidOff)) if texCount else []
        offs = list(struct.unpack_from('<%dI' % blk, b, tbl))
        scale = bounds[3] / 32768.0
        for i, o in enumerate(offs):
            rec = (offs[i + 1] - o) if i + 1 < blk else (len(b) - o)
            sub = b[o:o + rec]
            w0, w1 = struct.unpack_from('<II', sub, 0x30)
            if (w0 >> 20) != 0xd0:
                continue
            voff = w0 & 0xfffff; ioff = w1 & 0xfffff
            nv = (ioff - voff) // 13
            mo = matOff + sub[0] * matWords * 4
            flags = struct.unpack_from('<I', b, mo)[0]
            layer = b[mo + 4]
            tid = texIds[layer] & 0xffffff if ((flags >> 1) & 7) and layer < len(texIds) else None
            P = np.zeros((nv, 3))
            for v in range(nv):
                x, y, z = struct.unpack_from('<3h', sub, voff + 13 * v)
                P[v] = (x * scale + bounds[0], y * scale + bounds[1], z * scale + bounds[2])
            out.append((TID2PLANE.get(tid) if tid else None, P))
    cache[m] = out
    return out

vtab = {}     # (plane, qx, qy, qz) -> (record, classidx)
for ri, e in window(976, 1).items():
    m = int(e['remap'])
    cl = classes.NAMES.index(classes.class_of(m))
    x, y, z, rot = float(e['x']), float(e['y']), float(e['z']), float(e['rotY'])
    c, s = math.cos(rot), math.sin(rot)
    for plane, P in blocks(m):
        if plane is None:
            continue
        Wd = np.stack([P[:, 0] * c + P[:, 2] * s + x, P[:, 1] + y, -P[:, 0] * s + P[:, 2] * c + z], axis=1)
        for p in Wd:
            vtab[(plane, int(math.floor(p[0] / GQ)), int(math.floor(p[1] / GQ)), int(math.floor(p[2] / GQ)))] = (ri, cl)
print('vertex table', len(vtab))

def lookup(plane, p):
    k = (int(math.floor(p[0] / GQ)), int(math.floor(p[1] / GQ)), int(math.floor(p[2] / GQ)))
    for dx in (0, -1, 1):
        for dy in (0, -1, 1):
            for dz in (0, -1, 1):
                v = vtab.get((plane, k[0] + dx, k[1] + dy, k[2] + dz))
                if v is not None:
                    return v
    return None

planes = {}
def plane_tex(name):
    if name not in planes:
        data = open(os.path.join(HERE, 'tex', name + '.bin'), 'rb').read()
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
cls_id = np.full((H, W), 255, dtype=np.uint8)
rec_id = np.full((H, W), -1, dtype=np.int32)
plane_id = np.full((H, W), 255, dtype=np.uint8)
NEAR = 0.5
t0 = time.time()
for seq, pname in SEQS:
    d = ddread.read_draw(os.path.join(DD, 'draw_%08d.bin' % seq))
    pos = ddread.attr_array_fast(d, 2).astype(np.float64)
    uv = ddread.attr_array_fast(d, 1).astype(np.float64)
    idx = d['idx'].astype(np.int64)
    rgb, alpha, tw, th = plane_tex(pname)
    n = len(pos)
    good = (np.abs(pos).max(axis=1) < 1e5)
    clip = np.hstack([pos, np.ones((n, 1))]) @ M.T
    tris = idx[:len(idx) // 3 * 3].reshape(-1, 3)
    for tri in tris:
        if not (good[tri[0]] and good[tri[1]] and good[tri[2]]):
            continue
        info = lookup(pname, pos[tri[0]]) or lookup(pname, pos[tri[1]]) or lookup(pname, pos[tri[2]])
        poly = [(clip[i], uv[i] / 4096.0) for i in tri]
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
            c = np.array([t[0] for t in tv]); uvt = np.array([t[1] for t in tv])
            iw = 1.0 / c[:, 3]
            sx = (c[:, 0] * iw * 0.5 + 0.5) * W; sy = (c[:, 1] * iw * 0.5 + 0.5) * H; sz = c[:, 2] * iw
            area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0])
            if area <= 1e-9:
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
            rows = (H - 1 - np.floor(gy).astype(int)); cols = np.floor(gx).astype(int)
            m &= (z < zbuf[rows, cols]) & (z > -1.0) & (z < 1.0)
            if not m.any():
                continue
            pw = w0 * iw[0] + w1 * iw[1] + w2 * iw[2]
            u = (w0 * uvt[0, 0] * iw[0] + w1 * uvt[1, 0] * iw[1] + w2 * uvt[2, 0] * iw[2]) / pw
            v = (w0 * uvt[0, 1] * iw[0] + w1 * uvt[1, 1] * iw[1] + w2 * uvt[2, 1] * iw[2]) / pw
            col = bilinear(rgb, u, v, tw, th) * TINT
            if alpha is not None:
                a = bilinear(alpha[:, :, None].repeat(3, axis=2), u, v, tw, th)[..., 0] / 255.0
                m &= a > AREF
            zbuf[rows[m], cols[m]] = z[m]
            img[rows[m], cols[m]] = np.clip(col[m], 0, 255)
            plane_id[rows[m], cols[m]] = PIDX[pname]
            if info:
                rec_id[rows[m], cols[m]] = info[0]
                cls_id[rows[m], cols[m]] = info[1]
            else:
                rec_id[rows[m], cols[m]] = -2
                cls_id[rows[m], cols[m]] = 254      # attributed to no window record (rails, ballast, platform, walls...)
    print(pname, 'done', round(time.time() - t0, 1), 's')
pre = sys.argv[1]
Image.fromarray(img.astype(np.uint8)).save(pre + '_rgb.png')
np.save(pre + '_class.npy', cls_id); np.save(pre + '_rec.npy', rec_id); np.save(pre + '_plane.npy', plane_id)
cnt = collections.Counter(int(v) for v in cls_id.ravel())
print('pixels per class:', {(classes.NAMES[k] if k < len(classes.NAMES) else ('unattributed' if k == 254 else 'none')): v for k, v in sorted(cnt.items())})
