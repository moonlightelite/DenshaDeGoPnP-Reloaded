#!/usr/bin/env python3
"""commem_hash.py - decode com_mem.dat pages (PSM_T4 / PSM_T8 menu textures) the way the ORIGINAL uploads them and print the GLXTRACE_SAMPLED payload hash.

    commem_hash.py [ENTRY ...]          the sampled FNV of every listed entry (default: all 40x40 entries)
    commem_hash.py --png OUTDIR ENTRY.. write the decoded RGBA pages as PNG

The original's GL trace (tools/glxtrace.c with GLXTRACE_SAMPLED=1) names every glTexImage2D payload `0x<bytes>@s<64-bit FNV-1a of a fixed sample>`. The
com_mem pages of readCommonTexture (0x1aba00) are uploaded as RGBA 4444 (type 0x8033): each channel keeps its top 4 bits, the palette alpha is min(2a, 255) first
(CreateALTexture 0x197a2c), and entry 0x12 (the credit coin) is created with param_3 = true, which zeroes the palette entry 2 (the colour key 252, 0, 255, 0).
2026-11-05: entry 18 (0x12) hashes to the trace's s6a08e46f7c77eb0c only with that zeroing (without it: s41f9794246e5df8c), entry 16 (the digits) to
s689042179a6c745e, entry 15 (T8, the 'Cr' coin) to s2edd8fa8382019db (orig_top_trace.txt lines 34816 / 34823 / 34809).
"""
import importlib.util
import os
import struct
import sys

from PIL import Image

DATA = os.environ.get('DGF_DATA', '/code/dgtyp3zzzz.tar/Data')
spec = importlib.util.spec_from_file_location('allz', os.environ.get('ALLZ_PROTO', '/code/dgtyp3zzzz.tar/tools_allz_decode_prototype.py'))
allz = importlib.util.module_from_spec(spec)
spec.loader.exec_module(allz)
IMG = allz.allz_decompress(open(DATA + '/cddata/common/com_mem.dat', 'rb').read())[0]
COUNT = struct.unpack_from('<I', IMG, 4)[0]


def entry(i):
    off, size = struct.unpack_from('<II', IMG, 8 + i * 8)
    return IMG[off:off + size]


def decode(b, zero_index2=False, unswizzle_t8=True):
    fmt, tf, w, h, rb, cf, lv, cw, ch, crb = struct.unpack_from('<BBhhHBBhhH', b, 0)
    f, cff = fmt & 0x3f, cf & 0x3f
    n = cw * ch
    cbpe = 4 if cff in (0, 0x30, 0x31) else (3 if cff == 1 else 2)
    base = 16 + ((n * cbpe + 15) & ~15)
    pal = [tuple(b[16 + i * 4:16 + i * 4 + 4]) for i in range(n)] if cbpe == 4 else None
    out = Image.new('RGBA', (w, h))
    px = out.load()
    for y in range(h):
        for x in range(w):
            i = y * w + x
            if f == 0x13:
                idx = b[base + i]
                if unswizzle_t8:
                    idx = (idx & 0xe7) | ((idx & 8) << 1) | ((idx & 0x10) >> 1)
            elif f == 0x14:
                v = b[base + i // 2]
                idx = (v >> 4) if i & 1 else v & 15
            else:
                px[x, y] = tuple(b[16 + i * 4:16 + i * 4 + 4])
                continue
            if zero_index2 and idx == 2:
                px[x, y] = (0, 0, 0, 0)
            else:
                r, g, bb, a = pal[idx] if idx < n else (0, 0, 0, 0)
                px[x, y] = (r, g, bb, min(255, a * 2))
    return out, (hex(fmt), w, h)


def fnv_sampled(p):
    n = len(p)
    h, m = 1469598103934665603, (1 << 64) - 1
    seq = list(p[:min(n, 64)]) + list(p[(n - 64 if n > 64 else 64):n]) + list(p[0:n:max(1, n // 4096)]) + [(n >> (8 * i)) & 255 for i in range(4)]
    for v in seq:
        h = ((h ^ v) * 1099511628211) & m
    return h


def to4444(im):
    out = bytearray()
    for (r, g, b, a) in im.getdata():
        out += struct.pack('<H', ((r >> 4) << 12) | ((g >> 4) << 8) | ((b >> 4) << 4) | (a >> 4))
    return bytes(out)


if __name__ == '__main__':
    args = sys.argv[1:]
    png = None
    if args[:1] == ['--png']:
        png, args = args[1], args[2:]
    entries = [int(a, 0) for a in args]
    if not entries:
        entries = [i for i in range(COUNT) if len(entry(i)) > 16 and struct.unpack_from('<hh', entry(i), 2) == (40, 40)]
    for i in entries:
        for z in ((False, True) if i == 0x12 else (False,)):
            im, info = decode(entry(i), zero_index2=z)
            print(i, info, 'zero_index2' if z else '', 's%016x' % fnv_sampled(to4444(im)))
            if png:
                im.save('%s/commem_%02x%s.png' % (png, i, '_z' if z else ''))
