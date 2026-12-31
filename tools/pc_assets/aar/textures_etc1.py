"""numpy reference ETC1 / EC1A decoder and a simple reference ETC1 encoder (module B).

Module A's `aar.lib` owns the production ETC1/EC1A encoder (and the ARM-compatible variant); this
module exists so that module B's atlas oracle, builder and tests do not depend on it:

  * `decode_etc1`  : exact ETC1 decode, the same block law as src/assets/texture_mesh.h decodeEtc1Pixels
                     (flip bit 0 = two 2x4 halves side by side, pixel index planes column-major,
                     modifier order {+small, +large, -small, -large}); verified against the ARM atlases.
  * `decode_ec1a`  : EC1A = the ETC1 colour stream followed by a second ETC1 stream (same size) whose
                     RED channel is the alpha plane (the original uploads it as GL_ETC1_RGB8_OES at
                     colour size and samples red; src/assets/texture_mesh.h decodeAligEc1aEtc1Mask).
  * `encode_etc1`  : a plain, deterministic, vectorised encoder (mean base colour, exhaustive table
                     search, both flips, individual/differential).  Not the ARM tool's encoder.

Streams are row-major 4x4 blocks, 8 bytes each (blocks_x = ceil(w / 4)).  Images whose size is not a
multiple of 4 are edge-padded for encoding.
"""

import numpy as np

TABLES = np.array([
    [2, 8, -2, -8], [5, 17, -5, -17], [9, 29, -9, -29], [13, 42, -13, -42],
    [18, 60, -18, -60], [24, 80, -24, -80], [33, 106, -33, -106], [47, 183, -47, -183]], dtype=np.int16)


def stream_size(w, h):
    return ((w + 3) // 4) * ((h + 3) // 4) * 8


def decode_etc1(stream, w, h):
    """ETC1 stream -> uint8 (h, w, 3)."""
    bx = (w + 3) // 4
    by = (h + 3) // 4
    n = bx * by
    blk = np.frombuffer(stream, dtype=np.uint8, count=n * 8).reshape(n, 8)
    b = blk.astype(np.int16)
    flip = (b[:, 3] & 1).astype(bool)
    diff = ((b[:, 3] >> 1) & 1).astype(bool)
    base = np.zeros((n, 2, 3), dtype=np.int16)
    for c in range(3):
        v = b[:, c]
        b1 = v >> 3
        d = v & 7
        d = np.where(d >= 4, d - 8, d)
        b2 = np.clip(b1 + d, 0, 31)
        base[:, 0, c] = np.where(diff, (b1 << 3) | (b1 >> 2), ((v >> 4) << 4) | (v >> 4))
        base[:, 1, c] = np.where(diff, (b2 << 3) | (b2 >> 2), ((v & 15) << 4) | (v & 15))
    t0 = (b[:, 3] >> 5) & 7
    t1 = (b[:, 3] >> 2) & 7
    msb = (b[:, 4] << 8) | b[:, 5]
    lsb = (b[:, 6] << 8) | b[:, 7]
    out = np.empty((n, 4, 4, 3), dtype=np.uint8)
    for y in range(4):
        for x in range(4):
            bit = x * 4 + y
            code = (((msb >> bit) & 1) << 1) | ((lsb >> bit) & 1)
            if y >= 2:
                half = np.where(flip, 1, 1 if x >= 2 else 0)
            else:
                half = np.where(flip, 0, 1 if x >= 2 else 0)
            tb = np.where(half == 1, t1, t0)
            m = TABLES[tb, code]
            col = np.where(half[:, None] == 1, base[:, 1, :], base[:, 0, :]) + m[:, None]
            out[:, y, x, :] = np.clip(col, 0, 255)
    img = out.reshape(by, bx, 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(by * 4, bx * 4, 3)
    return img[:h, :w]


def decode_ec1a(stream, w, h):
    """EC1A payload -> (rgb uint8 (h, w, 3), alpha uint8 (h, w))."""
    sz = stream_size(w, h)
    rgb = decode_etc1(stream, w, h)
    a = decode_etc1(memoryview(stream)[sz:2 * sz], w, h)[:, :, 0]
    return rgb, a


# ---------------------------------------------------------------------------
# reference encoder
# ---------------------------------------------------------------------------
def _blocks(rgb):
    h, w = rgb.shape[:2]
    ph, pw = (-h) % 4, (-w) % 4
    if ph or pw:
        rgb = np.pad(rgb, ((0, ph), (0, pw), (0, 0)), mode='edge')
    H, W = rgb.shape[:2]
    return (rgb.reshape(H // 4, 4, W // 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3), W // 4, H // 4)


# pixel order inside a block for the encoder: p = y * 4 + x
_PX = np.arange(16)
_X = _PX % 4
_Y = _PX // 4
_HALF = np.stack([(_X >= 2).astype(int), (_Y >= 2).astype(int)])  # [flip] -> sub-block of pixel


def _best_table(px, base):
    """px (n, 8, 3) int16, base (n, 3) int16 -> (err (n,), table (n,), code (n, 8))."""
    n = px.shape[0]
    errs = np.empty((n, 8), dtype=np.int64)
    codes = np.empty((n, 8, 8), dtype=np.int8)
    for t in range(8):
        cand = np.clip(base[:, None, None, :] + TABLES[t][None, None, :, None], 0, 255).astype(np.int32)  # (n,1,4,3)
        d = ((px[:, :, None, :].astype(np.int32) - cand) ** 2).sum(axis=3)                               # (n,8,4)
        c = d.argmin(axis=2)
        errs[:, t] = np.take_along_axis(d, c[:, :, None], 2).sum(axis=(1, 2))
        codes[:, t, :] = c
    tbl = errs.argmin(axis=1)
    return (errs[np.arange(n), tbl], tbl.astype(np.int64),
            codes[np.arange(n), tbl].astype(np.int64))


def encode_etc1(rgb, chunk=32768):
    """uint8 (h, w, 3) -> ETC1 stream bytes (reference quality, deterministic)."""
    blocks, bx, by = _blocks(np.ascontiguousarray(rgb[:, :, :3]))
    n = blocks.shape[0]
    out = np.zeros((n, 8), dtype=np.uint8)
    for s in range(0, n, chunk):
        out[s:s + chunk] = _encode_chunk(blocks[s:s + chunk].astype(np.int16))
    return out.tobytes()


def _encode_chunk(blk):
    n = blk.shape[0]
    best_err = np.full(n, 1 << 60, dtype=np.int64)
    best = np.zeros((n, 8), dtype=np.uint8)
    for flip in (0, 1):
        half = _HALF[flip]
        subs = []
        for s in (0, 1):
            idx = np.nonzero(half == s)[0]
            subs.append(idx)
        # sub-block pixels (n, 8, 3), mean colour
        px = [blk[:, subs[s], :] for s in (0, 1)]
        mean = [p.mean(axis=1) for p in px]
        for mode in (0, 1):
            if mode == 0:
                q = [np.clip(np.rint(m / 17.0), 0, 15).astype(np.int64) for m in mean]
                base = [(qq * 17).astype(np.int16) for qq in q]
                valid = np.ones(n, dtype=bool)
            else:
                q = [np.clip(np.rint(m * 31.0 / 255.0), 0, 31).astype(np.int64) for m in mean]
                d = q[1] - q[0]
                valid = ((d >= -4) & (d <= 3)).all(axis=1)
                base = [((qq << 3) | (qq >> 2)).astype(np.int16) for qq in q]
            res = [_best_table(px[s], base[s]) for s in (0, 1)]
            err = res[0][0] + res[1][0]
            err = np.where(valid, err, 1 << 60)
            better = err < best_err
            if not better.any():
                continue
            rows = np.nonzero(better)[0]
            blkbytes = np.zeros((rows.size, 8), dtype=np.uint8)
            if mode == 0:
                for c in range(3):
                    blkbytes[:, c] = ((q[0][rows, c] << 4) | q[1][rows, c]).astype(np.uint8)
            else:
                for c in range(3):
                    dd = (q[1][rows, c] - q[0][rows, c]) & 7
                    blkbytes[:, c] = ((q[0][rows, c] << 3) | dd).astype(np.uint8)
            blkbytes[:, 3] = ((res[0][1][rows] << 5) | (res[1][1][rows] << 2) | (mode << 1) | flip).astype(np.uint8)
            msb = np.zeros(rows.size, dtype=np.int64)
            lsb = np.zeros(rows.size, dtype=np.int64)
            for s in (0, 1):
                code = res[s][2][rows]            # (rows, 8) codes 0..3
                for k, p in enumerate(subs[s]):
                    bit = _X[p] * 4 + _Y[p]
                    msb |= ((code[:, k] >> 1) & 1) << bit
                    lsb |= (code[:, k] & 1) << bit
            blkbytes[:, 4] = (msb >> 8) & 255
            blkbytes[:, 5] = msb & 255
            blkbytes[:, 6] = (lsb >> 8) & 255
            blkbytes[:, 7] = lsb & 255
            best[rows] = blkbytes
            best_err[rows] = err[rows]
    return best


def encode_ec1a(rgb, alpha):
    """RGB + 8-bit alpha plane -> EC1A payload (ETC1 colour stream + ETC1 stream of the alpha plane as
    grey), reference quality."""
    a3 = np.repeat(alpha[:, :, None], 3, axis=2)
    return encode_etc1(rgb) + encode_etc1(a3)
