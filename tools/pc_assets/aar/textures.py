"""PS2 texture decode for the PC release's data (module B of the aar rebuild).

The PC release is the PS2 data set, so its textures are PS2 containers:

  * TXM entries (the 'DAT\\0' packs: cddata/mapdata/<area>/sectxmNN.dat, cddata/trm*/X.dat entry 0,
    cddata/bg/bg*.dat, cddata/3d/effect/*_txm.dat, cddata/tref/*_txm.dat, *.TXM files):
    a 16-byte header, the CLUT block (rounded up to 16 bytes) and the image block
        +0 u8  image memory format (GS PSM: 0x00 CT32, 0x01 CT24, 0x02 CT16, 0x13 T8, 0x14 T4, ...)
        +1 u8  texture format (the PSM the texture is *used* with: T4 / T4HL 0x24 / T4HH 0x2c; the
               host data of a 0x14 image is the same packed T4 data whatever this byte says)
        +2 s16 width   +4 s16 height   +6 u16 runtime bits
        +8 u8  CLUT memory format   +9 u8 level flags   +10 s16 CLUT width   +12 s16 CLUT height
        +14 u16 CLUT runtime bits
    (src/assets/texture_mesh.h parseTxmHeader / decodeTxmToRgba; the loaders of the original read the same).
  * TIM2 files (cddata/test/*.tm2, cddata/font/jt22.TM2).

Pixel / palette rules (all verified against the ARM atlases, see the placement notes):

  * T4: two pixels per byte, the LOW nibble is the first (left) pixel; T8: one byte per pixel.
  * CLUT entries RGBA8888 (cfmt 0) or RGBA5551 (cfmt 2) or RGB888 (cfmt 1).  A 256-entry CLUT of a T8
    image is stored in the PS2 CSM1 interleave: of every 32 entries the second and third group of 8 are
    exchanged, i.e. texel index t reads palette entry (t & 0xe7) | ((t & 8) << 1) | ((t & 0x10) >> 1)
    (CreateALTexture 0x197a2c, Ghidra and Binary Ninja read; verified on cddata/bg sky textures).
  * PS2 alpha: 0x80 = fully opaque (1.0), 0 = transparent; `to_rgba8` maps it to the 0..255 range of the
    ARM planes (min(255, 2 * a)).
  * The texel data is linear (row-major).  The GS block swizzle (PSMT4/PSMT8 pages) is NOT applied to the
    PC files: the pixels of the PC TXMs are what the CPU uploads with GIF IMAGE transfers, the GS performs
    the swizzle.  Verified: every T4 car / scenery texture and every T8 sky texture matches the ARM
    atlases with this linear decode (ETC1-level error), so no GS page/block un-swizzle is implemented.

numpy is required.  No asset bytes in this module.
"""

import struct
from collections import namedtuple

import numpy as np

DAT_MAGIC = b'DAT\x00'

TxmHeader = namedtuple('TxmHeader', 'fmt tf w h rb cfmt lv cw ch crb')

# GS pixel storage modes that appear in the TXM headers
PSM_CT32, PSM_CT24, PSM_CT16, PSM_CT16S = 0x00, 0x01, 0x02, 0x0a
PSM_T8, PSM_T4, PSM_T8H, PSM_T4HL, PSM_T4HH = 0x13, 0x14, 0x1b, 0x24, 0x2c


class TextureError(ValueError):
    pass


# ---------------------------------------------------------------------------
# DAT containers
# ---------------------------------------------------------------------------
def dat_entries(buf, off=0):
    """[(offset, size)] of a 'DAT\\0' container (offsets relative to `off`)."""
    if buf[off:off + 4] != DAT_MAGIC:
        raise TextureError('not a DAT container')
    n = struct.unpack_from('<I', buf, off + 4)[0]
    if n > 10000 or off + 8 + 8 * n > len(buf):
        raise TextureError('implausible DAT entry count %d' % n)
    return [struct.unpack_from('<II', buf, off + 8 + 8 * i) for i in range(n)]


def dat_split(buf, off=0):
    return [bytes(buf[off + o:off + o + s]) for o, s in dat_entries(buf, off)]


# ---------------------------------------------------------------------------
# TXM
# ---------------------------------------------------------------------------
def txm_header(buf, off=0):
    if len(buf) < off + 16:
        raise TextureError('TXM too small')
    return TxmHeader(*struct.unpack_from('<BBhhHBBhhH', buf, off))


def _bytes_per_pixel(fmt):
    fmt &= 0x3f
    if fmt in (0x00, 0x30, 0x31):
        return 4
    if fmt == 0x01:
        return 3
    if fmt in (0x02, 0x0a, 0x32, 0x3a):
        return 2
    return None


def _clut_bytes_per_entry(cfmt):
    cfmt &= 0x3f
    if cfmt in (0x00, 0x30, 0x31):
        return 4
    if cfmt == 0x01:
        return 3
    return 2


def txm_size(h):
    """Total byte size of the TXM (header + rounded CLUT + image)."""
    fmt = h.fmt & 0x3f
    px = h.w * h.h
    if fmt == PSM_T8:
        img = px
    elif fmt in (PSM_T4, PSM_T4HL, PSM_T4HH):
        img = (px + 1) // 2
    else:
        bpp = _bytes_per_pixel(fmt)
        if bpp is None:
            raise TextureError('unsupported TXM image format 0x%02x' % h.fmt)
        img = px * bpp
    clut = h.cw * h.ch * _clut_bytes_per_entry(h.cfmt) if (h.cw and h.ch) else 0
    return 16 + ((clut + 15) & ~15) + img


def t8_clut_permutation():
    """index array p with palette_for_texel[t] = clut[p[t]] (the CSM1 interleave of a 256-entry CLUT)."""
    t = np.arange(256)
    return (t & 0xe7) | ((t & 8) << 1) | ((t & 0x10) >> 1)


def _decode_clut(buf, off, h):
    n = h.cw * h.ch
    cfmt = h.cfmt & 0x3f
    if n <= 0:
        return np.zeros((0, 4), np.uint8)
    if cfmt in (0x00, 0x30, 0x31):
        return np.frombuffer(buf, np.uint8, n * 4, off).reshape(n, 4).copy()
    if cfmt == 0x01:
        rgb = np.frombuffer(buf, np.uint8, n * 3, off).reshape(n, 3)
        return np.concatenate([rgb, np.full((n, 1), 0x80, np.uint8)], axis=1)
    c = np.frombuffer(buf, '<u2', n, off).astype(np.uint16)
    out = np.empty((n, 4), np.uint8)
    for k in range(3):
        v = (c >> (5 * k)) & 31
        out[:, k] = ((v << 3) | (v >> 2)).astype(np.uint8)
    out[:, 3] = np.where(c & 0x8000, 0x80, 0).astype(np.uint8)
    return out


def decode_txm(buf, off=0, t8_swizzle=True):
    """Decode one TXM into (TxmHeader, uint8 array (h, w, 4) RGBA with PS2 alpha (0x80 = opaque))."""
    h = txm_header(buf, off)
    w, ht = h.w, h.h
    if w <= 0 or ht <= 0 or w * ht > 64 * 1024 * 1024:
        raise TextureError('bad TXM dimensions %dx%d' % (w, ht))
    fmt = h.fmt & 0x3f
    cbytes = h.cw * h.ch * _clut_bytes_per_entry(h.cfmt) if (h.cw and h.ch) else 0
    img_off = off + 16 + ((cbytes + 15) & ~15)
    if off + txm_size(h) > len(buf):
        raise TextureError('truncated TXM')
    if fmt in (PSM_T4, PSM_T8, PSM_T4HL, PSM_T4HH):
        pal = _decode_clut(buf, off + 16, h)
        if fmt == PSM_T8:
            idx = np.frombuffer(buf, np.uint8, w * ht, img_off).reshape(ht, w)
            if t8_swizzle and len(pal) == 256:
                pal = pal[t8_clut_permutation()]
        else:
            raw = np.frombuffer(buf, np.uint8, (w * ht + 1) // 2, img_off)
            idx = np.empty(raw.size * 2, np.uint8)
            idx[0::2] = raw & 15
            idx[1::2] = raw >> 4
            idx = idx[:w * ht].reshape(ht, w)
        if len(pal) < 256:
            pal = np.concatenate([pal, np.zeros((256 - len(pal), 4), np.uint8)])
        return h, pal[idx]
    bpp = _bytes_per_pixel(fmt)
    if bpp is None:
        raise TextureError('unsupported TXM image format 0x%02x' % h.fmt)
    raw = np.frombuffer(buf, np.uint8, w * ht * bpp, img_off)
    if bpp == 4:
        return h, raw.reshape(ht, w, 4).copy()
    if bpp == 3:
        rgb = raw.reshape(ht, w, 3)
        return h, np.concatenate([rgb, np.full((ht, w, 1), 0x80, np.uint8)], axis=2)
    c = np.frombuffer(buf, '<u2', w * ht, img_off).reshape(ht, w)
    out = np.empty((ht, w, 4), np.uint8)
    for k in range(3):
        v = (c >> (5 * k)) & 31
        out[:, :, k] = ((v << 3) | (v >> 2)).astype(np.uint8)
    out[:, :, 3] = np.where(c & 0x8000, 0x80, 0).astype(np.uint8)
    return h, out


def to_rgba8(rgba_gs):
    """PS2 alpha (0x80 = opaque) -> 0..255 alpha (min(255, 2 * a))."""
    out = rgba_gs.copy()
    out[..., 3] = np.minimum(255, rgba_gs[..., 3].astype(np.uint16) * 2).astype(np.uint8)
    return out


def txm_directory(buf, off=0):
    """Decode every TXM of a 'DAT\\0' pack: [(header, rgba_gs)] in entry order."""
    res = []
    for o, s in dat_entries(buf, off):
        res.append(decode_txm(buf, off + o))
    return res


def txm_directory_raw(buf, off=0):
    """[(offset_in_buf, size, TxmHeader)] of every entry of a TXM pack (no pixel decode)."""
    return [(off + o, s, txm_header(buf, off + o)) for o, s in dat_entries(buf, off)]


# ---------------------------------------------------------------------------
# TIM2
# ---------------------------------------------------------------------------
def decode_tim2(buf):
    """Decode every picture of a TIM2 file -> [(width, height, rgba_gs)]; the first mip level only."""
    if buf[:4] != b'TIM2':
        raise TextureError('not a TIM2 file')
    npics = struct.unpack_from('<H', buf, 6)[0]
    pos = 16 if buf[5] == 0 else 128
    pics = []
    for _ in range(npics):
        total, clut_size, img_size, hdr_size, clut_colors = struct.unpack_from('<IIIHH', buf, pos)
        pfmt, mips, clut_type, img_type, w, ht = struct.unpack_from('<BBBBHH', buf, pos + 16)
        img_off = pos + hdr_size
        clut_off = img_off + img_size
        pal = None
        if img_type in (4, 5):
            cdepth = clut_type & 0x3f
            n = clut_colors
            if cdepth == 3:
                pal = np.frombuffer(buf, np.uint8, n * 4, clut_off).reshape(n, 4).copy()
            elif cdepth == 2:
                rgb = np.frombuffer(buf, np.uint8, n * 3, clut_off).reshape(n, 3)
                pal = np.concatenate([rgb, np.full((n, 1), 0x80, np.uint8)], axis=1)
            elif cdepth == 1:
                c = np.frombuffer(buf, '<u2', n, clut_off)
                pal = np.empty((n, 4), np.uint8)
                for k in range(3):
                    v = (c >> (5 * k)) & 31
                    pal[:, k] = ((v << 3) | (v >> 2)).astype(np.uint8)
                pal[:, 3] = np.where(c & 0x8000, 0x80, 0).astype(np.uint8)
            else:
                raise TextureError('unsupported TIM2 CLUT type 0x%02x' % clut_type)
            if img_type == 5 and n == 256 and not (clut_type & 0x80):
                pal = pal[t8_clut_permutation()]
            if len(pal) < 256:
                pal = np.concatenate([pal, np.zeros((256 - len(pal), 4), np.uint8)])
        if img_type == 5:
            idx = np.frombuffer(buf, np.uint8, w * ht, img_off).reshape(ht, w)
            rgba = pal[idx]
        elif img_type == 4:
            raw = np.frombuffer(buf, np.uint8, (w * ht + 1) // 2, img_off)
            idx = np.empty(raw.size * 2, np.uint8)
            idx[0::2] = raw & 15
            idx[1::2] = raw >> 4
            rgba = pal[idx[:w * ht].reshape(ht, w)]
        elif img_type == 3:
            rgba = np.frombuffer(buf, np.uint8, w * ht * 4, img_off).reshape(ht, w, 4).copy()
        elif img_type == 2:
            rgb = np.frombuffer(buf, np.uint8, w * ht * 3, img_off).reshape(ht, w, 3)
            rgba = np.concatenate([rgb, np.full((ht, w, 1), 0x80, np.uint8)], axis=2)
        elif img_type == 1:
            c = np.frombuffer(buf, '<u2', w * ht, img_off).reshape(ht, w)
            rgba = np.empty((ht, w, 4), np.uint8)
            for k in range(3):
                v = (c >> (5 * k)) & 31
                rgba[:, :, k] = ((v << 3) | (v >> 2)).astype(np.uint8)
            rgba[:, :, 3] = np.where(c & 0x8000, 0x80, 0).astype(np.uint8)
        else:
            raise TextureError('unsupported TIM2 image type %d' % img_type)
        pics.append((w, ht, rgba))
        pos += total
    return pics
