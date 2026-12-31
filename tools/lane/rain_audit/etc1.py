import sys
import numpy as np
from PIL import Image

MOD = [[2, 8, -2, -8], [5, 17, -5, -17], [9, 29, -9, -29], [13, 42, -13, -42],
       [18, 60, -18, -60], [24, 80, -24, -80], [33, 106, -33, -106], [47, 183, -47, -183]]

def clamp(x):
    return 0 if x < 0 else 255 if x > 255 else x

def decode_block(b):
    # b: 8 bytes, GL ETC1 layout (big-endian 64-bit)
    hi = int.from_bytes(b[0:4], 'big')
    lo = int.from_bytes(b[4:8], 'big')
    diff = (hi >> 1) & 1
    flip = hi & 1
    cw1 = (hi >> 5) & 7
    cw2 = (hi >> 2) & 7
    if diff:
        r1 = (hi >> 27) & 31; g1 = (hi >> 19) & 31; b1 = (hi >> 11) & 31
        dr = (hi >> 24) & 7; dg = (hi >> 16) & 7; db = (hi >> 8) & 7
        if dr > 3: dr -= 8
        if dg > 3: dg -= 8
        if db > 3: db -= 8
        r2 = r1 + dr; g2 = g1 + dg; b2 = b1 + db
        e = lambda v: (v << 3) | (v >> 2)
        c1 = (e(r1), e(g1), e(b1)); c2 = (e(r2 & 31), e(g2 & 31), e(b2 & 31))
    else:
        r1 = (hi >> 28) & 15; r2 = (hi >> 24) & 15
        g1 = (hi >> 20) & 15; g2 = (hi >> 16) & 15
        b1 = (hi >> 12) & 15; b2 = (hi >> 8) & 15
        e = lambda v: (v << 4) | v
        c1 = (e(r1), e(g1), e(b1)); c2 = (e(r2), e(g2), e(b2))
    out = np.zeros((4, 4, 3), dtype=np.uint8)
    for x in range(4):
        for y in range(4):
            idx = x * 4 + y
            msb = (lo >> (16 + idx)) & 1
            lsb = (lo >> idx) & 1
            sel = (msb << 1) | lsb
            if flip:
                sub = 0 if y < 2 else 1
            else:
                sub = 0 if x < 2 else 1
            cw = cw1 if sub == 0 else cw2
            base = c1 if sub == 0 else c2
            m = MOD[cw][sel]
            out[y, x] = [clamp(base[0] + m), clamp(base[1] + m), clamp(base[2] + m)]
    return out

def decode(data, w, h):
    img = np.zeros((h, w, 3), dtype=np.uint8)
    bw = w // 4
    for by in range(h // 4):
        for bx in range(bw):
            off = (by * bw + bx) * 8
            img[by * 4:by * 4 + 4, bx * 4:bx * 4 + 4] = decode_block(data[off:off + 8])
    return img

if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read()
    off = int(sys.argv[2], 0)
    w = int(sys.argv[3]); h = int(sys.argv[4])
    img = decode(d[off:off + w * h // 2], w, h)
    Image.fromarray(img).resize((w * 4, h * 4), Image.NEAREST).save(sys.argv[5])
    print('mean', img.mean(), 'max', img.max())
