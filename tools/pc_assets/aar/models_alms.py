"""ALMS v10 model resources: parser and builder (module C of the aar rebuild).

Every ALMS entry of the ARM build's archives is version 10 (`ALMeshLoaderAms::LoadAms` 0x333b08 /
`ALAmsMeshBlockV9Imp::CreateWork` 0x332fc0, Ghidra and Binary Ninja agree; census over all 116,984
blocks of the 104 non-texture archives).  Layout (little endian), measured on the owner's ARM data and
reproduced byte for byte by `build_alms(parse_alms(x)) == x`::

    0x00 'ALMS', u8 10 (version), u8 flags, u8 nmat, u8 ntex, u8 nblk, u8 0, u8 1 (block repeat), u8 4 (material record words)
    0x0c f32 off[3], f32 scale        the model's position law: pos = s16 raw * (scale * 0x38000100) + off  (0x38000100 = 1/32767)
    0x1c u16 mat_t (=40), tex_t, aux_t, mesh_t, shd_t (= aux_t), u8 nshd (0), u8 0
    mat_t   nmat 16-byte material records
    tex_t   ntex u32 texture ids
    aux_t   zero padding so that the first block starts on a 32-byte boundary (file relative)
    mesh_t  nblk u32 block offsets
    blocks  back to back (each a multiple of 4 bytes)

Material record (16 bytes): u8 flags (0xb2 = one texture layer, 0xb0 none, 0xb4 two), u8 transparency bit
(0x04), u16 0, u32 texture index into the ntex table, u32 0x11000000 | ..., u32 0 (see `Material`).

Block (`ALAmsMeshBlockV9Imp`): a 72 byte header (64 for the untextured stride-9 kind, 80 for stride 15,
76 for stride 17), then the interleaved vertex records and the u16 index list:

    +0x00 u8 material index (= block index in every archive), +0x02 u8 0x25 (stride words at +0x30, index merge)
    +0x04 u16 1 (strips), +0x06 position group {u8 1, u8 0x22 = s16 / indexed}, +0x08 u16 vertex count
    +0x0a normal group {u8 0x61 = shift 6 / 1 channel, u8 0x21 = s8 / indexed}, +0x0c u16 vertex count
    +0x0e colour group {u8 1, u8 0x23 = RGBA4444 / indexed}  (stride 15 only), +0x10 u16 vertex count
    +0x12 uv group {u8 0xc1 (shift 12, 1 channel; 0xc2 = 2 channels), u8 0x22 = s16 / indexed}, +0x14 u16 vertex count * channels
    +0x1e u16 0x30 (stride-word table offset), +0x20 f32 off[3], f32 scale (the block's own tight bounding sphere)
    +0x30 stride words (u32: stride << 24 | byte offset) pos, pos-index, normal, normal-index, [colour, idx], [uv, idx (, idx)]
    hend: u16 index count, u16 0, then the vertex records, the index list (u16, padded to 4 bytes)

The header floats of the *entry* (0x0c) are the position law of every block (the block-level floats at
+0x20 are the block's own bounding sphere, informational).
"""

import struct

KIND_BYTES = {9: 'untextured (pos, normal)', 13: 'textured (pos, normal, uv)',
              15: 'effect (pos, normal, rgba4444, uv)', 17: 'two uv channels'}


class Material(object):
    """16-byte material record; `raw` holds all 16 bytes."""
    __slots__ = ('raw',)

    def __init__(self, raw):
        assert len(raw) == 16
        self.raw = bytes(raw)

    @property
    def flags(self):
        return self.raw[0]

    @property
    def tex_index(self):
        return struct.unpack_from('<I', self.raw, 4)[0]

    @staticmethod
    def standard(tex_index=0, transparent=False, layers=1):
        """b2 04/00 00 00 | index | 00 00 00 11 | 0 (layers = 1)"""
        if layers == 1:
            return Material(bytes([0xb2, 0x04 if transparent else 0x00, 0, 0]) + struct.pack('<I', tex_index) + bytes([0, 0, 0, 0x11, 0, 0, 0, 0]))
        if layers == 0:
            return Material(bytes([0xb0, 0x04 if transparent else 0x00, 0, 0]) + struct.pack('<I', tex_index) + bytes([0, 0, 0, 0x11, 0, 0, 0, 0]))
        raise ValueError('layers')


class Block(object):
    """one mesh block: decoded streams of a stride-9/13/15/17 block"""
    __slots__ = ('mat', 'off', 'scale', 'raw_pos', 'nrm', 'uv', 'uv2', 'col', 'idx', 'extra', 'kind')

    def __init__(self):
        self.mat = 0
        self.off = (0.0, 0.0, 0.0)
        self.scale = 1.0
        self.raw_pos = []   # [(x, y, z)] s16
        self.nrm = []       # [(x, y, z)] s8
        self.uv = []        # [(u, v)] s16 (1/4096)
        self.uv2 = []       # second uv channel (kind 17)
        self.col = []       # [u16] RGBA4444 (kind 15)
        self.idx = []       # u16 triangle list
        self.extra = b''    # trailing bytes after the last index (pad)
        self.kind = 13


class Alms(object):
    __slots__ = ('flags', 'off', 'scale', 'materials', 'tex_ids', 'blocks', 'ver', 'b9', 'rep', 'matwords', 'aux', 'nshd', 'res', 'shd_bytes')

    def __init__(self):
        self.ver = 10
        self.flags = 0
        self.b9 = 0
        self.rep = 1
        self.matwords = 4
        self.off = (0.0, 0.0, 0.0)
        self.scale = 1.0
        self.materials = []
        self.tex_ids = []
        self.blocks = []
        self.aux = None
        self.nshd = 0
        self.res = 0
        self.shd_bytes = b''


def _rd(b, fmt, off):
    return struct.unpack_from(fmt, b, off)


def parse_block(blk):
    """bytes of one block -> Block (any of the four shipped kinds)"""
    r = Block()
    r.mat = blk[0]
    flags = blk[2]
    assert flags == 0x25 and blk[1] == 0
    tlen = _rd(blk, '<H', 0x1e)[0]
    base = tlen
    assert base == 0x30
    r.off = _rd(blk, '<3f', 0x20)
    r.scale = _rd(blk, '<f', 0x2c)[0]

    def word(i):
        return _rd(blk, '<I', base + 4 * i)[0]
    npos = _rd(blk, '<H', 8)[0]
    have_nrm = (blk[0xb] & 15) != 0
    have_col = (blk[0xf] & 15) != 0
    have_uv = (blk[0x13] & 15) != 0
    uvch = blk[0x12] & 15
    cur = 1 + (blk[6] & 15)
    pos_w = word(0)
    pstride = pos_w >> 24
    poff = pos_w & 0xffffff
    idxw = word(1)
    idxoff = idxw & 0xffffff
    cur = 1 + (blk[6] & 15)
    nrm_off = col_off = uv_off = None
    nrm_stride = col_stride = uv_stride = 0
    if have_nrm:
        w = word(cur)
        nrm_stride, nrm_off = w >> 24, w & 0xffffff
        cur += 1 + (blk[0xa] & 15)
    if have_col:
        w = word(cur)
        col_stride, col_off = w >> 24, w & 0xffffff
        cur += 1 + (blk[0xe] & 15)
    if have_uv:
        w = word(cur)
        uv_stride, uv_off = w >> 24, w & 0xffffff
        cur += 1 + uvch
    hend = (cur + 8) * 4 + 0x10
    assert hend & 1 == 0
    nidx = _rd(blk, '<H', hend)[0]
    r.raw_pos = [_rd(blk, '<3h', poff + pstride * i) for i in range(npos)]
    if have_nrm:
        r.nrm = [_rd(blk, '<3b', nrm_off + nrm_stride * i) for i in range(npos)]
    if have_col:
        r.col = [_rd(blk, '<H', col_off + col_stride * i)[0] for i in range(npos)]
    if have_uv:
        r.uv = [_rd(blk, '<2h', uv_off + uv_stride * i) for i in range(npos)]
        if uvch >= 2:
            # the second channel lives in the same record (kind 17): u,v at +4
            r.uv2 = [_rd(blk, '<2h', uv_off + uv_stride * i + 4) for i in range(npos)]
    r.idx = [_rd(blk, '<H', idxoff + 2 * i)[0] for i in range(nidx)]
    r.extra = bytes(blk[idxoff + 2 * nidx:])
    r.kind = pstride
    return r


def parse_alms(b):
    """bytes of an ALMS v10 entry -> Alms"""
    assert b[:4] == b'ALMS' and b[4] == 10
    a = Alms()
    a.ver = b[4]
    a.flags = b[5]
    nmat, ntex, nblk, a.b9, a.rep, a.matwords = b[6:12]
    a.off = _rd(b, '<3f', 12)
    a.scale = _rd(b, '<f', 24)[0]
    mat_t, tex_t, aux_t, mesh_t, shd_t = _rd(b, '<5H', 28)
    a.nshd = b[38]
    a.res = b[39]
    a.materials = [Material(b[mat_t + 16 * i:mat_t + 16 * i + 16]) for i in range(nmat)]
    a.tex_ids = list(_rd(b, '<%dI' % ntex, tex_t))
    a.aux = bytes(b[aux_t:mesh_t])
    offs = list(_rd(b, '<%dI' % nblk, mesh_t))
    a.shd_bytes = bytes(b[shd_t:shd_t + 4 * a.nshd])
    ends = offs[1:] + [len(b)]
    a.blocks = [parse_block(b[o:e]) for o, e in zip(offs, ends)]
    return a


def _align(n, a):
    return (n + a - 1) // a * a


def block_layout(kind, uv_channels=1):
    """(header size without the index word, stream order) for a block kind"""
    # streams: pos always; normal always; colour for kind 15; uv for 13/15/17
    nwords = 2 + 2 + (2 if kind == 15 else 0) + ((1 + uv_channels) if kind in (13, 15, 17) else 0)
    return nwords


def build_block(r):
    """Block -> bytes"""
    n = len(r.raw_pos)
    kind = r.kind
    have_col = kind == 15
    have_uv = kind in (13, 15, 17)
    uvch = 2 if kind == 17 else 1
    nwords = 4 + (2 if have_col else 0) + ((1 + uvch) if have_uv else 0)
    hend = (nwords + 8) * 4 + 0x10
    hend = hend  # the u16 index count sits here
    voff = hend + 4
    stride = kind
    # record layout: pos(6) | normal(3) | [colour(2)] | [uv(4) [uv2(4)]]
    nrm_o = 6
    col_o = 9
    uv_o = 9 + (2 if have_col else 0)
    idxoff = _align(voff + stride * n, 4)
    h = bytearray(hend + 4)
    h[0] = r.mat
    h[2] = 0x25
    struct.pack_into('<H', h, 4, 1)
    h[6] = 0x01
    h[7] = 0x22
    struct.pack_into('<H', h, 8, n)
    h[0xa] = 0x61
    h[0xb] = 0x21
    struct.pack_into('<H', h, 0xc, n)
    if have_col:
        h[0xe] = 0x01
        h[0xf] = 0x23
        struct.pack_into('<H', h, 0x10, n)
    if have_uv:
        h[0x12] = 0xc0 | uvch
        h[0x13] = 0x22
        struct.pack_into('<H', h, 0x14, n * uvch)
    struct.pack_into('<H', h, 0x1e, 0x30)
    struct.pack_into('<3f', h, 0x20, *r.off)
    struct.pack_into('<f', h, 0x2c, r.scale)
    words = [(stride << 24) | voff, (2 << 24) | idxoff, (stride << 24) | (voff + nrm_o), (2 << 24) | idxoff]
    if have_col:
        words += [(stride << 24) | (voff + col_o), (2 << 24) | idxoff]
    if have_uv:
        words += [(stride << 24) | (voff + uv_o)] + [(2 << 24) | idxoff] * uvch
    for i, w in enumerate(words):
        struct.pack_into('<I', h, 0x30 + 4 * i, w)
    struct.pack_into('<H', h, hend, len(r.idx))
    out = bytearray(h)
    rec = bytearray()
    for i in range(n):
        rec += struct.pack('<3h', *r.raw_pos[i])
        rec += struct.pack('<3b', *r.nrm[i]) if r.nrm else b'\0\0\0'
        if have_col:
            rec += struct.pack('<H', r.col[i])
        if have_uv:
            rec += struct.pack('<2h', *r.uv[i])
            if uvch == 2:
                rec += struct.pack('<2h', *r.uv2[i])
    out += rec
    out += b'\0' * (idxoff - len(out))
    out += struct.pack('<%dH' % len(r.idx), *r.idx)
    pad = (-len(out)) & 3
    out += b'\0' * pad
    return bytes(out)


def build_alms(a, aux_override=None):
    """Alms -> bytes (first block 32-byte aligned through the aux padding, blocks back to back)"""
    nmat, ntex, nblk = len(a.materials), len(a.tex_ids), len(a.blocks)
    mat_t = 40
    tex_t = mat_t + 16 * nmat
    aux_t = tex_t + 4 * ntex
    base = aux_t + 4 * nblk
    first = _align(base, 32)
    auxlen = first - base
    if aux_override is not None:
        auxlen = len(aux_override)
    mesh_t = aux_t + auxlen
    blocks = [build_block(r) for r in a.blocks]
    offs = []
    o = mesh_t + 4 * nblk
    for bb in blocks:
        offs.append(o)
        o += len(bb)
    h = bytearray(40)
    h[0:4] = b'ALMS'
    h[4] = a.ver
    h[5] = a.flags
    h[6], h[7], h[8], h[9], h[10], h[11] = nmat, ntex, nblk, a.b9, a.rep, a.matwords
    struct.pack_into('<3f', h, 12, *a.off)
    struct.pack_into('<f', h, 24, a.scale)
    struct.pack_into('<5H', h, 28, mat_t, tex_t, aux_t, mesh_t, aux_t)
    h[38] = a.nshd
    h[39] = a.res
    out = bytearray(h)
    for m in a.materials:
        out += m.raw
    for t in a.tex_ids:
        out += struct.pack('<I', t)
    out += aux_override if aux_override is not None else b'\0' * auxlen
    for o in offs:
        out += struct.pack('<I', o)
    for bb in blocks:
        out += bb
    return bytes(out)
