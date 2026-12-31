"""Software preview of ALMS oki models with their atlas textures (colour + EC1A alpha).

usage: render_models.py ENTDIR TEXDIR OUT.png id [id ...]
   id = 8-hex entry id (e.g. 44190038) or area:model (YamanoteB token table)
Each model gets a front view (x,y) and a side view (z,y), y up. Painter's algorithm by depth, both faces,
alpha cut at 0.5 for the EC1A plane (D1).
"""
import sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw
import etc1, tokens

entdir, texdir, outpng = sys.argv[1:4]
ids = sys.argv[4:]
sizes, toks = tokens.yamb_tokens()

TEXFILE = {0x110000: 'D0', 0x11096c: 'D1', 0x111072: 'D2', 0x1109d3: 'D3', 0x1109d5: 'D4', 0x110a18: 'D5'}
_planes = {}


def plane(tid):
    name = TEXFILE.get(tid & 0xffffff)
    if name is None:
        return None
    if name not in _planes:
        data = open(os.path.join(texdir, name + '.bin'), 'rb').read()
        fc, w, h, off = etc1.read_header(data)
        rgb = etc1.decode_crop(data, w, h, 0, 0, w, h, off)
        alpha = None
        if fc == 'EC1A':
            alpha = etc1.decode_crop(data, w, h, 0, 0, w, h, off + w * h // 2)[:, :, 0]
        _planes[name] = (rgb, alpha, w, h)
    return _planes[name]


def parse(b):
    ver, matCount, texCount, blk, matWords = b[4], b[6], b[7], b[8], b[11]
    bounds = struct.unpack_from('<4f', b, 12)
    matOff = struct.unpack_from('<H', b, 12 + 16)[0]
    tidOff = struct.unpack_from('<H', b, 12 + 18)[0]
    tbl = struct.unpack_from('<H', b, 0x22)[0]
    texIds = list(struct.unpack_from('<%dI' % texCount, b, tidOff)) if texCount else []
    stride = matWords * 4
    offs = list(struct.unpack_from('<%dI' % blk, b, tbl))
    scale = bounds[3] / 32768.0
    out = []
    for i, o in enumerate(offs):
        rec = (offs[i + 1] - o) if i + 1 < blk else (len(b) - o)
        sub = b[o:o + rec]
        w0, w1 = struct.unpack_from('<II', sub, 0x30)
        if (w0 >> 20) != 0xd0:
            continue
        voff = w0 & 0xfffff; ioff = w1 & 0xfffff
        nv = (ioff - voff) // 13
        mat = sub[0]
        mo = matOff + mat * stride
        flags = struct.unpack_from('<I', b, mo)[0]
        layer = b[mo + 4]
        tid = texIds[layer] if (flags >> 1) & 7 and layer < len(texIds) else None
        P = np.zeros((nv, 3)); UV = np.zeros((nv, 2))
        for v in range(nv):
            x, y, z = struct.unpack_from('<3h', sub, voff + 13 * v)
            u, vv = struct.unpack_from('<HH', sub, voff + 13 * v + 9)
            P[v] = (x * scale + bounds[0], y * scale + bounds[1], z * scale + bounds[2])
            UV[v] = (u / 4096.0, vv / 4096.0)
        idx = []
        for k in range((rec - ioff) // 2):
            t = struct.unpack_from('<H', sub, ioff + 2 * k)[0]
            if t >= nv:
                break
            idx.append(t)
        tris = [(idx[k], idx[k + 1], idx[k + 2]) for k in range(0, len(idx) - 2, 3)
                if len({idx[k], idx[k + 1], idx[k + 2]}) == 3]
        out.append({'P': P, 'UV': UV, 'tris': tris, 'tid': tid, 'mat': mat, 'flags': flags})
    return out


def raster(blocks, axes, size):
    """axes = (hor, ver) indices into xyz; depth axis = the remaining one. Returns RGB image."""
    allp = np.concatenate([bl['P'] for bl in blocks]) if blocks else np.zeros((1, 3))
    hor, ver = axes
    dep = 3 - hor - ver
    lo = allp.min(axis=0); hi = allp.max(axis=0)
    ext = max(hi[hor] - lo[hor], hi[ver] - lo[ver], 1e-3)
    sc = (size - 8) / ext
    ox = (size - sc * (hi[hor] - lo[hor])) / 2 - sc * lo[hor]
    oy = (size - sc * (hi[ver] - lo[ver])) / 2 - sc * lo[ver]
    img = np.full((size, size, 3), 60, dtype=np.uint8)
    zbuf = np.full((size, size), -1e9)
    tris = []
    for bl in blocks:
        for (a, b, c) in bl['tris']:
            d = (bl['P'][a, dep] + bl['P'][b, dep] + bl['P'][c, dep]) / 3
            tris.append((d, bl, a, b, c))
    tris.sort(key=lambda t: t[0])           # far (small depth) first
    for (d, bl, a, b, c) in tris:
        pts = []
        for vi in (a, b, c):
            pts.append((bl['P'][vi, hor] * sc + ox, size - (bl['P'][vi, ver] * sc + oy)))
        xs = [p[0] for p in pts]; ys = [p[1] for p in pts]
        x0 = max(0, int(min(xs))); x1 = min(size - 1, int(max(xs)) + 1)
        y0 = max(0, int(min(ys))); y1 = min(size - 1, int(max(ys)) + 1)
        if x1 < x0 or y1 < y0:
            continue
        (ax, ay), (bx, by), (cx, cy) = pts
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-9:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        w0 = ((by - cy) * (gx - cx) + (cx - bx) * (gy - cy)) / den
        w1 = ((cy - ay) * (gx - cx) + (ax - cx) * (gy - cy)) / den
        w2 = 1 - w0 - w1
        m = (w0 >= -0.001) & (w1 >= -0.001) & (w2 >= -0.001)
        if not m.any():
            continue
        uv = bl['UV']
        u = w0 * uv[a, 0] + w1 * uv[b, 0] + w2 * uv[c, 0]
        v = w0 * uv[a, 1] + w1 * uv[b, 1] + w2 * uv[c, 1]
        pl = plane(bl['tid']) if bl['tid'] is not None else None
        if pl is None:
            col = np.zeros(gx.shape + (3,), dtype=np.uint8) + np.array([200, 80, 200], dtype=np.uint8)
            al = np.ones(gx.shape)
        else:
            rgb, alpha, w, h = pl
            tx = np.clip((u * w).astype(int), 0, w - 1)
            ty = np.clip((v * h).astype(int), 0, h - 1)
            col = rgb[ty, tx]
            al = (alpha[ty, tx] / 255.0) if alpha is not None else np.ones(gx.shape)
        m &= al > 0.5
        sub = img[y0:y1 + 1, x0:x1 + 1]
        sub[m] = col[m]
    return Image.fromarray(img)


cells = []
for sid in ids:
    if ':' in sid:
        area, model = [int(t) for t in sid.split(':')]
        eid = tokens.entry_id(sizes, toks, area, model)
        label = 'a%d m%d' % (area, model)
    else:
        eid = int(sid, 16); label = sid
    p = os.path.join(entdir, '%08x.bin' % eid)
    if not os.path.exists(p):
        print('missing', p); continue
    blocks = parse(open(p, 'rb').read())
    if not blocks:
        print('no blocks', sid); continue
    front = raster(blocks, (0, 1), 200)
    side = raster(blocks, (2, 1), 200)
    cell = Image.new('RGB', (404, 214), (30, 30, 30))
    cell.paste(front, (2, 12)); cell.paste(side, (202, 12))
    ImageDraw.Draw(cell).text((4, 0), '%s eid=%08x tris=%d' % (label, eid, sum(len(bl['tris']) for bl in blocks)), fill=(255, 255, 0))
    cells.append(cell)
cols = 3
rows = (len(cells) + cols - 1) // cols
sheet = Image.new('RGB', (cols * 404, rows * 214), (0, 0, 0))
for i, c in enumerate(cells):
    sheet.paste(c, ((i % cols) * 404, (i // cols) * 214))
sheet.save(outpng)
print('wrote', outpng, sheet.size)
