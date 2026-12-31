import numpy as np

MOD = np.array([[2, 8, -2, -8], [5, 17, -5, -17], [9, 29, -9, -29], [13, 42, -13, -42],
                [18, 60, -18, -60], [24, 80, -24, -80], [33, 106, -33, -106], [47, 183, -47, -183]], dtype=np.int32)


def decode_blocks(blk):
    """blk: (N, 8) uint8 array of ETC1 blocks (big-endian standard layout) -> (N,16,3) uint8, pixel k = x*4+y."""
    n = blk.shape[0]
    b = blk.astype(np.int32)
    diff = (b[:, 3] >> 1) & 1
    flip = b[:, 3] & 1
    cw1 = (b[:, 3] >> 5) & 7
    cw2 = (b[:, 3] >> 2) & 7
    # base colours
    r1 = np.where(diff == 1, b[:, 0] >> 3, b[:, 0] >> 4)
    g1 = np.where(diff == 1, b[:, 1] >> 3, b[:, 1] >> 4)
    bl1 = np.where(diff == 1, b[:, 2] >> 3, b[:, 2] >> 4)
    # differential: 3-bit signed deltas
    def sext3(v):
        return np.where(v >= 4, v - 8, v)
    dr = sext3(b[:, 0] & 7); dg = sext3(b[:, 1] & 7); db = sext3(b[:, 2] & 7)
    r2 = np.where(diff == 1, r1 + dr, b[:, 0] & 15)
    g2 = np.where(diff == 1, g1 + dg, b[:, 1] & 15)
    bl2 = np.where(diff == 1, bl1 + db, b[:, 2] & 15)
    def ex5(v):
        v = np.clip(v, 0, 31)
        return (v << 3) | (v >> 2)
    def ex4(v):
        return (v << 4) | v
    R1 = np.where(diff == 1, ex5(r1), ex4(r1)); G1 = np.where(diff == 1, ex5(g1), ex4(g1)); B1 = np.where(diff == 1, ex5(bl1), ex4(bl1))
    R2 = np.where(diff == 1, ex5(r2), ex4(r2)); G2 = np.where(diff == 1, ex5(g2), ex4(g2)); B2 = np.where(diff == 1, ex5(bl2), ex4(bl2))
    idx = (b[:, 4] << 24) | (b[:, 5] << 16) | (b[:, 6] << 8) | b[:, 7]
    out = np.zeros((n, 16, 3), dtype=np.int32)
    for k in range(16):
        x = k >> 2; y = k & 3
        msb = (idx >> (k + 16)) & 1
        lsb = (idx >> k) & 1
        pi = msb * 2 + lsb          # 0..3 -> modifier column mapping
        # sub-block selection
        sub2 = np.where(flip == 1, y >= 2, x >= 2)
        cw = np.where(sub2, cw2, cw1)
        # ETC1 pixel index to modifier: msb lsb: 00 -> +small, 01 -> +big, 10 -> -small, 11 -> -big
        modcol = np.array([0, 1, 2, 3])[pi]
        mod = MOD[cw, modcol]
        base_r = np.where(sub2, R2, R1); base_g = np.where(sub2, G2, G1); base_b = np.where(sub2, B2, B1)
        out[:, k, 0] = np.clip(base_r + mod, 0, 255)
        out[:, k, 1] = np.clip(base_g + mod, 0, 255)
        out[:, k, 2] = np.clip(base_b + mod, 0, 255)
    return out.astype(np.uint8)


def decode_crop(data, w, h, x0, y0, x1, y1, data_off):
    """Decode region [x0,x1) x [y0,y1) (pixel coords) of an ETC1 image stored at data[data_off:]."""
    bx0, bx1 = x0 // 4, (x1 + 3) // 4
    by0, by1 = y0 // 4, (y1 + 3) // 4
    bw = w // 4
    blocks = []
    for by in range(by0, by1):
        o = data_off + (by * bw + bx0) * 8
        blocks.append(np.frombuffer(data, dtype=np.uint8, count=(bx1 - bx0) * 8, offset=o).reshape(-1, 8))
    blk = np.concatenate(blocks, axis=0)
    px = decode_blocks(blk)                     # (N,16,3)
    nbx, nby = bx1 - bx0, by1 - by0
    img = np.zeros((nby * 4, nbx * 4, 3), dtype=np.uint8)
    px = px.reshape(nby, nbx, 4, 4, 3)          # [by,bx,x,y,c]
    for x in range(4):
        for y in range(4):
            img[y::4, x::4, :] = px[:, :, x, y, :]
    return img[y0 - by0 * 4:y1 - by0 * 4, x0 - bx0 * 4:x1 - bx0 * 4]


def read_header(data):
    """ALTX/ALIG header -> (fourcc, w, h, data_off)."""
    assert data[:4] == b'ALTX'
    fourcc = data[0x20:0x24].decode()
    w = int.from_bytes(data[0x28:0x2c], 'little')
    h = int.from_bytes(data[0x2c:0x30], 'little')
    return fourcc, w, h, 0x38


if __name__ == '__main__':
    import sys
    from PIL import Image
    path, x0, y0, x1, y1, out = sys.argv[1], *[int(v) for v in sys.argv[2:6]], sys.argv[6]
    scale = int(sys.argv[7]) if len(sys.argv) > 7 else 1
    alpha = len(sys.argv) > 8 and sys.argv[8] == 'alpha'
    data = open(path, 'rb').read()
    fc, w, h, off = read_header(data)
    print(fc, w, h)
    if alpha:
        assert fc == 'EC1A'
        off = off + w * h // 2
    img = decode_crop(data, w, h, x0, y0, x1, y1, off)
    Image.fromarray(img).resize(((x1 - x0) * scale, (y1 - y0) * scale), Image.NEAREST).save(out)
    print('wrote', out)
