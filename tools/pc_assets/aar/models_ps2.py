"""PS2 PDB / TDB display-list model decoder (module C of the aar rebuild).

The PC release ships the PS2 data set.  Its models ("PDB" records) are
display lists for the PS2's VU1; this module turns them back into geometry:
vertices, strip structure (the ADC bits), normals, UVs, texture bindings and
the per-record bound data.  Pure Python, standard library only.

PDB record layout (little endian), as used by ``cddata/trm*/*.dat`` car
records and by the ``localmod_*`` / ``globalmod_*`` model blobs of the area
packs (the same record layout; measured on the owner's data)::

    +0x00  u32   0 (reserved)
    +0x04  f32   bounding sphere radius
    +0x08  4 x { u32 offset, u32 size }   pass slots 0..3 (offsets from the record start)
    +0x28  u8[8] filler 0xc8..0xcf (never read)

    pass 0  eight 16-byte corner rows {f32 x, y, z, w} of the bound box
    pass 1..3  (opaque / transparent / ... draw passes)
        u8 flags, u8 count, count x { u16 txm index, u16 id0, u16 id1 }   texture bindings
        padding to 16 bytes
        16-byte DMA-tag-like header { u32 payload size, u32 2, 0, 0 }
        VIF stream: per packet
            STCYCL 0x0404, UNPACK V4-32 (5 header quad words, then n vertex rows
            {f32 x, y, z, u32 flags}; flags bit 15 = ADC "do not kick"),
            UNPACK V3-16 (n normals, s16 / 4096), UNPACK V2-16 (n UV pairs, s16 / 4096)
            [optionally V4-8 colours], MSCNT.

The 5 header quad words are a GIF tag block: qw3 / qw4 carry the GIF tag of
the packet {NLOOP = vertex count, EOP, PRE, PRIM, NREG, REGS}.
"""

import struct

DAT_MAGIC = b'DAT\x00'


def dat_entries(buf, off=0):
    if buf[off:off + 4] != DAT_MAGIC:
        raise ValueError('not a DAT container')
    n = struct.unpack_from('<I', buf, off + 4)[0]
    if n > 100000 or off + 8 + 8 * n > len(buf):
        raise ValueError('implausible DAT entry count %d' % n)
    return [struct.unpack_from('<II', buf, off + 8 + 8 * i) for i in range(n)]


def dat_split(buf):
    return [bytes(buf[o:o + s]) for o, s in dat_entries(buf)]


class Packet(object):
    """one VU1 packet of a pass: n vertices with their attribute arrays"""
    __slots__ = ('n', 'pos', 'flags', 'adc', 'nrm', 'uv', 'col', 'hdr', 'prim', 'gif')

    def __init__(self):
        self.n = 0
        self.pos = []      # [(x, y, z)] float32
        self.flags = []    # 4th word of each row
        self.adc = []      # bool per vertex (flags & 0x8000)
        self.nrm = []      # [(nx, ny, nz)] raw s16
        self.uv = []       # [(u, v)] raw s16
        self.col = []      # [(r, g, b, a)] raw u8 when a V4-8 block is present
        self.hdr = b''     # the 5 header quad words (80 bytes)
        self.prim = 0
        self.gif = None


class Pass(object):
    __slots__ = ('bindings', 'flags', 'packets', 'raw')

    def __init__(self):
        self.bindings = []   # [(txm index, id0, id1)]
        self.flags = 0
        self.packets = []
        self.raw = b''


class PdbRecord(object):
    __slots__ = ('radius', 'slots', 'bbox', 'passes', 'raw')

    def __init__(self):
        self.radius = 0.0
        self.slots = []
        self.bbox = []
        self.passes = []
        self.raw = b''


def _walk_vif(p, start, end):
    """yield (cmd, imm, num, off) for the VIF codes of p[start:end]; UNPACK data
    is skipped and reported by offset."""
    j = start
    while j + 4 <= end:
        w = struct.unpack_from('<I', p, j)[0]
        imm = w & 0xffff
        num = (w >> 16) & 0xff
        cmd = (w >> 24) & 0x7f
        if cmd >= 0x60:
            fmt = cmd & 0xf
            vn = (cmd >> 2) & 3
            vl = cmd & 3
            bits = (32, 16, 8, 5)[vl]
            comps = vn + 1
            if fmt == 0xf:
                size = num * 2
            elif bits == 5:
                size = num * 2
            else:
                size = (num * comps * bits + 7) // 8
            dsize = (size + 3) & ~3
            yield ('UNPACK', fmt, imm, num, j + 4)
            j += 4 + dsize
        elif cmd == 0x4a:
            n = num if num else 256
            yield ('MPG', 0, imm, n, j + 4)
            j += 4 + n * 8
        elif cmd in (0x50, 0x51):
            n = imm if imm else 65536
            yield ('DIRECT', 0, imm, n, j + 4)
            j += 4 + n * 16
        elif cmd == 0x30 or cmd == 0x31:
            yield ('STROW' if cmd == 0x30 else 'STCOL', 0, imm, num, j + 4)
            j += 4 + 16
        elif cmd == 0x20:
            yield ('STMASK', 0, imm, num, j + 4)
            j += 8
        else:
            yield ('CODE%02x' % cmd, 0, imm, num, j + 4)
            j += 4


def decode_pass(p):
    """decode one pass payload (the bytes of the slot) -> Pass"""
    ps = Pass()
    ps.raw = p
    if len(p) < 2:
        return ps
    ps.flags = p[0]
    cnt = p[1]
    tb = 2 + 6 * cnt
    if tb > len(p):
        return ps
    for k in range(cnt):
        ps.bindings.append(struct.unpack_from('<3H', p, 2 + 6 * k))
    q = (tb + 15) & ~15
    # 16-byte header {size, 2, 0, 0}, then the stream (the stream starts one
    # quad word later: NOP NOP STCYCL UNPACK ...)
    start = q + 0x10
    cur = None
    for cmd, fmt, imm, num, off in _walk_vif(p, start, len(p)):
        if cmd != 'UNPACK':
            continue
        addr = imm & 0x3ff
        if fmt == 0xc and addr == 0 and num >= 5:
            cur = Packet()
            nv = num - 5
            cur.n = nv
            cur.hdr = bytes(p[off:off + 80])
            for i in range(nv):
                x, y, z, w = struct.unpack_from('<3fI', p, off + 80 + 16 * i)
                cur.pos.append((x, y, z))
                cur.flags.append(w)
                cur.adc.append(bool(w & 0x8000))
            # GIF tag of the packet (header qw 3)
            lo, hi = struct.unpack_from('<II', p, off + 48)
            cur.gif = (lo, hi, struct.unpack_from('<I', p, off + 56)[0])
            cur.prim = (hi >> 15) & 0x7ff
            ps.packets.append(cur)
        elif fmt == 0x9 and cur is not None:
            cur.nrm = [struct.unpack_from('<3h', p, off + 6 * i) for i in range(num)]
            # V3-16 is padded per row to 6 bytes: rows are packed, final pad to 4
        elif fmt == 0x5 and cur is not None:
            cur.uv = [struct.unpack_from('<2h', p, off + 4 * i) for i in range(num)]
        elif fmt == 0xe and cur is not None:
            cur.col = [tuple(p[off + 4 * i:off + 4 * i + 4]) for i in range(num)]
    return ps


def decode_record(rec):
    """decode one PDB record (bytes) -> PdbRecord"""
    r = PdbRecord()
    r.raw = rec
    if len(rec) < 0x30:
        return r
    r.radius = struct.unpack_from('<f', rec, 4)[0]
    for s in range(4):
        r.slots.append(struct.unpack_from('<II', rec, 8 + 8 * s))
    o, sz = r.slots[0]
    if sz >= 128 and o + 128 <= len(rec):
        for c in range(8):
            r.bbox.append(struct.unpack_from('<4f', rec, o + 16 * c))
    for s in range(1, 4):
        o, sz = r.slots[s]
        if sz == 0 or o + sz > len(rec):
            r.passes.append(Pass())
        else:
            r.passes.append(decode_pass(rec[o:o + sz]))
    return r
