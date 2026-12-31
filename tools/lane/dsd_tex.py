#!/usr/bin/env python3
"""dsd_tex.py - texture CONTENT parity between a GLDT capture of the original and one of the implementation (library of draw_stream_diff.py).

The recorder dumps every level-0 texture upload payload to <capture>/tex/<token>.bin: for the original (always) the ETC1 blobs and RGBA4444 / RGBA8
images exactly as handed to the driver, for the implementation with GLDT_TEXDUMP=1 (decoded RGB / RGBA planes). This module decodes both
(ETC1 per the Khronos spec: GL_ETC1_RGB8_OES 0x8d64) into (h, w, 4) uint8 images and compares a pair texel by texel.
"""
import os

import numpy as np

ETC_TABLES = np.array([[2, 8], [5, 17], [9, 29], [13, 42], [18, 60], [24, 80], [33, 106], [47, 183]], dtype=np.int32)


def decode_etc1(data, w, h):
    """GL_ETC1_RGB8_OES blob -> (h, w, 3) uint8."""
    nbx, nby = (w + 3) // 4, (h + 3) // 4
    b = np.frombuffer(data, dtype=np.uint8, count=nbx * nby * 8).reshape(nby, nbx, 8).astype(np.int32)
    diff = (b[..., 3] >> 1) & 1
    flip = b[..., 3] & 1
    t1 = (b[..., 3] >> 5) & 7
    t2 = (b[..., 3] >> 2) & 7

    def ext5(v):
        return (v << 3) | (v >> 2)

    def sext3(v):
        return np.where(v >= 4, v - 8, v)

    base1 = np.zeros((nby, nbx, 3), dtype=np.int32)
    base2 = np.zeros((nby, nbx, 3), dtype=np.int32)
    for c in range(3):
        v = b[..., c]
        ind1 = (v >> 4) * 17
        ind2 = (v & 15) * 17
        d1 = v >> 3
        d2 = d1 + sext3(v & 7)
        base1[..., c] = np.where(diff == 1, ext5(d1), ind1)
        base2[..., c] = np.where(diff == 1, ext5(np.clip(d2, 0, 31)), ind2)
    k = np.arange(16)
    msbw = (b[..., 4] << 8) | b[..., 5]
    lsbw = (b[..., 6] << 8) | b[..., 7]
    msb = (msbw[..., None] >> k) & 1            # (nby, nbx, 16) pixel k = x * 4 + y
    lsb = (lsbw[..., None] >> k) & 1
    px = k // 4
    py = k % 4
    sub2 = np.where(flip[..., None] == 1, py >= 2, px >= 2)      # second sub-block
    tab = np.where(sub2, t2[..., None], t1[..., None])
    small = ETC_TABLES[tab, 0]
    big = ETC_TABLES[tab, 1]
    idx = (msb << 1) | lsb
    mod = np.where(idx == 0, small, np.where(idx == 1, big, np.where(idx == 2, -small, -big)))
    base = np.where(sub2[..., None], base2[:, :, None, :], base1[:, :, None, :])       # (nby, nbx, 16, 3)
    rgb = np.clip(base + mod[..., None], 0, 255).astype(np.uint8)
    out = np.zeros((nby, nbx, 4, 4, 3), dtype=np.uint8)                                  # [by, bx, y, x]
    # scatter: pixel k -> (y = k % 4, x = k // 4)
    for kk in range(16):
        out[:, :, kk % 4, kk // 4, :] = rgb[:, :, kk, :]
    img = out.transpose(0, 2, 1, 3, 4).reshape(nby * 4, nbx * 4, 3)
    return img[:h, :w]


def decode_rgba4444(data, w, h):
    a = np.frombuffer(data, dtype="<u2", count=w * h).reshape(h, w).astype(np.int32)
    r = ((a >> 12) & 15) * 17
    g = ((a >> 8) & 15) * 17
    b = ((a >> 4) & 15) * 17
    al = (a & 15) * 17
    return np.stack([r, g, b, al], axis=-1).astype(np.uint8)


def load_upload_table(cap_dir):
    """uploads.log -> {id: [dict(frame, id, w, h, ifmt, fmt, type, bytes, tok)]} in upload order."""
    out = {}
    p = os.path.join(cap_dir, "uploads.log")
    if not os.path.exists(p):
        return out
    for line in open(p):
        parts = line.split()
        if len(parts) < 8 or parts[1] not in ("tex", "ctex"):
            continue
        kv = {}
        for tok in parts[2:]:
            if "=" in tok:
                k, v = tok.split("=", 1)
                kv[k] = v
            elif "x" in tok:
                wh = tok.split("x")
                kv["w"], kv["h"] = wh[0], wh[1]
        out.setdefault(int(kv["id"]), []).append({"how": parts[1], "w": int(kv["w"]), "h": int(kv["h"]), "ifmt": int(kv["ifmt"], 16), "fmt": int(kv["fmt"], 16),
                                                  "type": int(kv["type"], 16), "bytes": int(kv["bytes"]), "tok": kv["tok"], "frame": int(parts[0][2:])})
    return out


def read_texture(cap_dir, tex):
    """Decode the texture record `tex` (a 'tex' entry of a frame: id, w, h, ifmt, fmt, type, cmp, tok) into (h, w, 4) uint8, or None when the payload
    was not dumped / the format is not handled."""
    fn = os.path.join(cap_dir, "tex", "%s.bin" % tex["tok"])
    if not os.path.exists(fn):
        return None
    data = open(fn, "rb").read()
    w, h = tex["w"], tex["h"]
    if tex.get("cmp"):
        need = ((w + 3) // 4) * ((h + 3) // 4) * 8
    else:
        need = w * h * 2 if tex["type"] == 0x8033 else w * h * {0x1908: 4, 0x1907: 3}.get(tex["fmt"], 1 if tex["type"] == 0x1401 else 2)   # RGBA 4444 (type 0x8033) is 2 bytes a texel whatever the format word says
    if len(data) < need:
        return None       # a texture filled by sub-image uploads: the level-0 payload the recorder saw is incomplete
    if tex.get("cmp") and tex["ifmt"] == 0x8D64:
        rgb = decode_etc1(data, w, h)
        return np.concatenate([rgb, np.full((h, w, 1), 255, dtype=np.uint8)], axis=2)
    if not tex.get("cmp"):
        if tex["type"] == 0x8033:
            return decode_rgba4444(data, w, h)
        if tex["type"] == 0x1401 and tex["fmt"] in (0x1908, 0x1907):
            ch = 4 if tex["fmt"] == 0x1908 else 3
            a = np.frombuffer(data, dtype=np.uint8, count=w * h * ch).reshape(h, w, ch)
            if ch == 3:
                a = np.concatenate([a, np.full((h, w, 1), 255, dtype=np.uint8)], axis=2)
            return a
        if tex["type"] == 0x1401 and tex["fmt"] in (0x1903, 0x8040):   # GL_RED / GL_LUMINANCE: one channel
            a = np.frombuffer(data, dtype=np.uint8, count=w * h).reshape(h, w)
            return np.stack([a, a, a, np.full_like(a, 255)], axis=-1)
    return None


def compare(a, b):
    """Texel comparison of two (h, w, 4) images of the same size: dict with the share of identical texels, the mean / max absolute RGB difference."""
    if a is None or b is None or a.shape != b.shape:
        return None
    d = np.abs(a[..., :3].astype(np.int32) - b[..., :3].astype(np.int32))
    same = (d.max(axis=2) == 0)
    return {"same": float(same.mean()), "mae": float(d.mean()), "max": int(d.max()), "n": int(same.size)}
