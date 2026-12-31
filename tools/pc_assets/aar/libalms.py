"""ALMS v10 model blocks and ALOD object definitions: reader and writer (module A).

Measured on every `.ams` / `.aod` entry of the 350 ARM archives (50,817 ALMS models with 116,984 blocks,
50,759 ALOD definitions) and read against the original's loaders (Ghidra and Binary Ninja agree:
`ALMeshLoaderAms::LoadAms` 0x333b08, `ALAmsMeshBlockV9Imp::CreateWork` 0x332fc0, `ALAmsMeshBlockV6Imp::
GetBoundingSphereCenter / Radius` 0x331ef8 / 0x331f0c, `ALModelDrawGLES::ConvIndexBlock` 0x3924c0;
see local/research/ams_block_kinds_2026-11-11.md and src/assets/texture_mesh.h `resolveAmsV9Layout`).

ALMS model (all 50,817 models are version 10, one mesh repeat, material record = 4 words)::

    +0x00 'ALMS'  +4 u8 version=10  +5 u8 flags (0/1: 1 in every section/car model, either in scenery)
    +6 u8 material count  +7 u8 texture count  +8 u8 block count  +9 u8 0  +10 u8 1 (repeat)  +11 u8 4 (words per material)
    +0x0c f32 cx, cy, cz, ext     the position law: world = raw_s16 * (ext * f32(0x38000100 = 1/32767)) + (cx, cy, cz)
    +0x1c u16 0x28 (material table)  +0x1e u16 texture id table  +0x20 u16 aux (= texture table end)  +0x22 u16 block table
    +0x24 u16 shader id table (= aux)  +0x26 u8 0 (shader count)  +0x27 u8 0
    +0x28 material records (16 bytes each), then u32 texture ids (resource key of the .atx entry, the low 24 bits of its id),
    then zero padding up to the block offset table (u32 per block), then the blocks.  The FIRST block starts at an offset
    aligned to 32 (the padding sits between the texture ids and the block table); the later blocks follow back to back.
    The model ends with the last block (every block size is a multiple of 4).

Material record (16 bytes, flag-driven v5+ layout of LoadMaterial 0x3335c8)::

    b0 flags (0xb2 = 1 layer, 0xb0 = no layer, 0xb4 = 2 layer slots: bit0 alt colour, bits1-3 layer count, bit4 u16 material
    index, bit5 4 byte block, bit6 stencil, bit7 sampler bytes), b1 (0x04 in most scenery, 0x00 elsewhere), b2 b3 = 0,
    then [layer slot bytes (index into the model's texture id table)] [u16 material index = 0] [4 zero bytes] [stencil/mode
    byte 0x11] [one sampler byte per layer = 0] zero padded to 16.
    Only 8 distinct records (layer slot masked) occur in the corpus; `AlmsMaterial.make()` builds them.

Block (flags 0x25 = merged index stream, bit 0 = bounding sphere present)::

    +0x00 u8 material index  +1 u8 0  +2 u8 0x25  +3 u8 0  +4 u16 1 (strips)  +6 u8 0x01  +7 u8 0x22 (position s16, u16 indices)
    +8 u16 vertex count n  +0x0a u8 0x61  +0x0b u8 0x21 (normal s8, shift 6)  +0x0c u16 n  +0x0e u8 colour channels|shift  +0x0f u8 colour fmt
    +0x10 u16 colour count  +0x12 u8 0xc1 (uv: 1 channel, shift 12)  +0x13 u8 0x22  +0x14 u16 uv count (n x channels)  +0x1e u16 0x30
    +0x20 f32 bounding sphere centre x, y, z and radius (GetBoundingSphereCenter / Radius)
    +0x30 u32 words (stride << 24 | byte offset): position, its index stream, normal, its index stream, [colour, index], [uv, index (x channels)]
    then u16 N (index count), u16 0, the interleaved vertex records (n * stride bytes), zero pad to 4, the N u16 indices, zero pad to 4.
    Kinds (stride): 13 = pos s16x3 | normal s8x3 | uv s16x2 (116,864 blocks); 9 = no uv, material without layer (113);
    15 = + colour u16 RGBA4444 between normal and uv (6); 17 = a second uv pair (1).
    The index list is a GL_TRIANGLES list (N % 3 == 0).

Writer inputs that are not derivable from the vertices (measured; see `fit_model_sphere`): the model sphere (cx, cy, cz, ext)
equals a Ritter-style bounding sphere of the quantised vertices in about 54 % (centre) / 65 % (radius) of the models; the per
block sphere is NOT a bounding sphere of the block's vertices in the model frame (e.g. 79 of 1000 vertices of a car body inside
it): it is passed through unchanged (`AlmsBlock.sphere`), `bounding_sphere()` gives a valid enclosing default.

ALOD (object definition, 84 bytes for a one-mesh model)::

    'ALOD' 02 00 | u8 node count | u8 property count | 8 zero bytes | u16 node offsets | u16 property name offsets | property
    names (NUL terminated) | pad to 4 | nodes: u32 id, 4cc class ('ND  ' / 'MD  '), u8 property count, 3 zero bytes, u16 value
    offsets (relative to the node start), u8 property indices, pad to even, u32 values | pad to 4.
    One-mesh model: nodes [ND id 1, MD id 2 {ParentNodeID = 1, MeshID = key}]; k > 1 meshes: root ND id 1 and for every mesh i
    [ND id 2+2i {ParentNodeID = 1}, MD id 3+2i {ParentNodeID = 2+2i, MeshID = key_i}]; BG models add Texture0ID.

Pure Python, standard library only.
"""

import struct

__all__ = ['AlmsError', 'AlmsMaterial', 'AlmsBlock', 'AlmsModel', 'parse_alms', 'build_alms',
           'ams_scale', 'bounding_sphere', 'fit_model_sphere', 'quantize_positions', 'dequantize',
           'Alod', 'AlodNode', 'parse_alod', 'build_alod', 'make_model_alod', 'alod_mesh_keys',
           'KIND_PNU', 'KIND_PN', 'KIND_PNCU', 'KIND_PNUU']

_SC_LIT = struct.unpack('<f', struct.pack('<I', 0x38000100))[0]   # 1 / 32767 as the float literal at 0x3925cc
HEADER_SIZE = 0x28
MATERIAL_SIZE = 16
BLOCK_HEADER = 0x30


class AlmsError(ValueError):
    pass


def _f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def ams_scale(ext):
    """The metres per raw unit of a model with header extent `ext`: one binary32 product, as ConvIndexBlock 0x392682."""
    return _f32(_f32(ext) * _SC_LIT)


def dequantize(raw, centre, ext):
    """World position of an s16 triple under the model's position law (float32 arithmetic like the original)."""
    sc = ams_scale(ext)
    return tuple(r * sc + c for r, c in zip(raw, centre))


def quantize_positions(points, centre, ext):
    """s16 triples for `points` under (centre, ext); raises AlmsError when a point lies outside the +-32767 range."""
    sc = ams_scale(ext)
    out = []
    for p in points:
        t = []
        for k in range(3):
            v = int(round((p[k] - centre[k]) / sc))
            if v < -32768 or v > 32767:
                raise AlmsError('position outside the s16 range of the model sphere')
            t.append(v)
        out.append(tuple(t))
    return out


def bounding_sphere(points):
    """A valid enclosing sphere (centre = bbox centre, radius = farthest vertex) of float points; (cx, cy, cz, r)."""
    pts = list(points)
    if not pts:
        return (0.0, 0.0, 0.0, 0.0)
    lo = [min(p[k] for p in pts) for k in range(3)]
    hi = [max(p[k] for p in pts) for k in range(3)]
    c = [(lo[k] + hi[k]) / 2 for k in range(3)]
    r = max(((p[0] - c[0]) ** 2 + (p[1] - c[1]) ** 2 + (p[2] - c[2]) ** 2) ** 0.5 for p in pts)
    return (c[0], c[1], c[2], r)


def fit_model_sphere(points):
    """Best-effort reproduction of the ARM's model header floats (cx, cy, cz, ext): Ritter's bounding sphere
    (start point = first vertex, farthest-point pair, one growing pass in vertex order, three passes).  Reproduces the ARM
    values to 2e-3 relative in ~54 % (centre) / 65 % (extent) of the models measured; any enclosing sphere is functionally valid
    (the quantisation only needs |p - c| <= ext)."""
    pts = [tuple(p) for p in points]
    if not pts:
        return (0.0, 0.0, 0.0, 1.0)

    def d2(a, b):
        return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2
    x = pts[0]
    y = max(pts, key=lambda p: d2(p, x))
    z = max(pts, key=lambda p: d2(p, y))
    c = [(y[k] + z[k]) / 2 for k in range(3)]
    r = d2(y, z) ** 0.5 / 2
    for _ in range(3):
        for p in pts:
            d = d2(p, c) ** 0.5
            if d > r:
                nr = (r + d) / 2
                f = (nr - r) / d
                c = [c[k] + (p[k] - c[k]) * f for k in range(3)]
                r = nr
    return (c[0], c[1], c[2], r)


# ----------------------------------------------------------------------------------------------------------------- materials

class AlmsMaterial:
    """One 16-byte material record (v5+ flag-driven layout).  `raw` is authoritative; fields are views of it."""
    __slots__ = ('raw',)

    def __init__(self, raw):
        raw = bytes(raw)
        if len(raw) != MATERIAL_SIZE:
            raise AlmsError('material record must be 16 bytes')
        self.raw = raw

    @property
    def layers(self):
        return (self.raw[0] >> 1) & 7

    @property
    def slots(self):
        """texture id table indices of the layers (0xff = none)."""
        i = 4 + (4 if self.raw[0] & 1 else 0)
        return tuple(self.raw[i:i + self.layers])

    @classmethod
    def make(cls, slot=0, flags=0xb2, byte1=0x04, stencil=None, extra_slots=(), sampler=()):
        """The corpus records: `flags` 0xb2 (one layer) / 0xb0 (none, `slot` ignored) / 0xb4 (two layer slots, second 0xff);
        byte1 0x04 (scenery) or 0x00 (cars, BG: 0x00 / 0x04); `stencil` 0x11 (0x10 / 0x00 in BG and Effect); `sampler` bytes per layer
        (0, except 0x11 for the first layer of the one two-layer record of TokaidoModel r1725_obj_017)."""
        layers = (flags >> 1) & 7
        if stencil is None:
            stencil = 0x11 if layers else 0        # the corpus: 0x11 with a layer, 0 without
        slots = ([slot] if layers >= 1 else []) + list(extra_slots)
        slots += [0xff] * (layers - len(slots))
        rec = bytearray(MATERIAL_SIZE)
        rec[0] = flags
        rec[1] = byte1
        cur = 4
        rec[cur:cur + layers] = bytes(slots[:layers])
        cur += layers
        if flags & 0x10:
            cur += 2                      # u16 material index (0)
        if flags & 0x20:
            cur += 4                      # 4 byte block (0)
        rec[cur] = stencil
        cur += 1
        if flags & 0x80:
            for i, sb in enumerate(sampler):       # one sampler byte per layer (0 in all but one shipped record)
                rec[cur + i] = sb
        return cls(bytes(rec))

    def __eq__(self, other):
        return isinstance(other, AlmsMaterial) and self.raw == other.raw

    def __repr__(self):
        return 'AlmsMaterial(%s)' % self.raw.hex()


# ----------------------------------------------------------------------------------------------------------------- blocks

KIND_PNU = 13     # position | normal | uv
KIND_PN = 9       # position | normal (untextured)
KIND_PNCU = 15    # position | normal | colour RGBA4444 | uv
KIND_PNUU = 17    # position | normal | uv | uv2


class AlmsBlock:
    """One mesh block, as decoded fields.

    material   u8 index into the model's material table
    pos        [(x, y, z)] s16 raw positions
    normal     [(x, y, z)] s8 (shift 6)
    uv         [(u, v)] s16 (shift 12), or None (no uv: kind 9)
    uv2        [(u, v)] second channel (kind 17), or None
    colour     [u16 RGBA4444], or None (kind 15)
    index      [u16] triangle list
    sphere     (cx, cy, cz, radius) floats at block +0x20
    """
    __slots__ = ('material', 'pos', 'normal', 'uv', 'uv2', 'colour', 'index', 'sphere', 'pad_u16')

    def __init__(self, material, pos, normal, uv, index, sphere, uv2=None, colour=None, pad_u16=0):
        self.material = material
        self.pos = list(pos)
        self.normal = list(normal)
        self.uv = None if uv is None else list(uv)
        self.uv2 = None if uv2 is None else list(uv2)
        self.colour = None if colour is None else list(colour)
        self.index = list(index)
        self.sphere = tuple(sphere)
        self.pad_u16 = pad_u16       # value of the padding u16 after an odd index count (0 in every shipped block)

    @property
    def kind(self):
        return self.stride()

    def stride(self):
        s = 9
        if self.colour is not None:
            s += 2
        if self.uv is not None:
            s += 4
        if self.uv2 is not None:
            s += 4
        return s

    def channels(self):
        return (self.uv is not None) + (self.uv2 is not None)

    def validate(self):
        n = len(self.pos)
        if n > 0xffff or len(self.index) > 0xffff:
            raise AlmsError('block too large')
        if len(self.normal) != n:
            raise AlmsError('normal count != vertex count')
        for s in (self.uv, self.uv2, self.colour):
            if s is not None and len(s) != n:
                raise AlmsError('attribute count != vertex count')
        if self.uv2 is not None and self.uv is None:
            raise AlmsError('uv2 needs uv')
        if self.index and max(self.index) >= n:
            raise AlmsError('index out of range')

    def build(self):
        self.validate()
        n = len(self.pos)
        ch = self.channels()
        stride = self.stride()
        words = []                                  # filled after the sizes are known
        # the stream offsets inside the block
        nwords = 2 + 2 + (2 if self.colour is not None else 0) + ((1 + ch) if ch else 0)
        hdr_end = BLOCK_HEADER + 4 * nwords
        voff = hdr_end + 4
        ioff = (voff + n * stride + 3) & ~3
        o_pos, o_nrm = voff, voff + 6
        cur = voff + 9
        o_col = o_uv = None
        if self.colour is not None:
            o_col = cur
            cur += 2
        if ch:
            o_uv = cur
        w = lambda stride_, off: (stride_ << 24) | off
        words = [w(stride, o_pos), w(2, ioff), w(stride, o_nrm), w(2, ioff)]
        if self.colour is not None:
            words += [w(stride, o_col), w(2, ioff)]
        if ch:
            words += [w(stride, o_uv)] + [w(2, ioff)] * ch
        hdr = bytearray(BLOCK_HEADER)
        hdr[0] = self.material
        hdr[2] = 0x25
        struct.pack_into('<H', hdr, 4, 1)
        hdr[6], hdr[7] = 0x01, 0x22
        struct.pack_into('<H', hdr, 8, n)
        hdr[0x0a], hdr[0x0b] = 0x61, 0x21
        struct.pack_into('<H', hdr, 0x0c, n)
        if self.colour is not None:
            hdr[0x0e], hdr[0x0f] = 0x01, 0x23
            struct.pack_into('<H', hdr, 0x10, n)
        if ch:
            hdr[0x12], hdr[0x13] = 0xc0 | ch, 0x22
            struct.pack_into('<H', hdr, 0x14, n * ch)
        struct.pack_into('<H', hdr, 0x1e, BLOCK_HEADER)
        struct.pack_into('<4f', hdr, 0x20, *self.sphere)
        out = bytearray(hdr)
        for wd in words:
            out += struct.pack('<I', wd)
        out += struct.pack('<HH', len(self.index), 0)
        for i in range(n):
            out += struct.pack('<hhh', *self.pos[i])
            out += struct.pack('<bbb', *self.normal[i])
            if self.colour is not None:
                out += struct.pack('<H', self.colour[i])
            if self.uv is not None:
                out += struct.pack('<hh', *self.uv[i])
            if self.uv2 is not None:
                out += struct.pack('<hh', *self.uv2[i])
        out += bytes(ioff - len(out))
        out += struct.pack('<%dH' % len(self.index), *self.index)
        if len(out) & 3:
            out += struct.pack('<H', self.pad_u16)
        return bytes(out)

    @classmethod
    def parse(cls, b):
        """Decode one block (bytes of exactly that block); raises AlmsError for anything outside the four shipped kinds."""
        if len(b) < 0x34 or b[2] != 0x25 or b[1] != 0 or b[3] != 0 or struct.unpack_from('<H', b, 4)[0] != 1:
            raise AlmsError('block header')
        if b[6] != 0x01 or b[7] != 0x22 or b[0x0a] != 0x61 or b[0x0b] != 0x21:
            raise AlmsError('block descriptor (position / normal group)')
        if struct.unpack_from('<H', b, 0x1e)[0] != BLOCK_HEADER:
            raise AlmsError('block table offset')
        n = struct.unpack_from('<H', b, 8)[0]
        has_col = (b[0x0e], b[0x0f]) == (0x01, 0x23)
        if not has_col and (b[0x0e], b[0x0f]) != (0, 0):
            raise AlmsError('block descriptor (colour group)')
        ch = 0
        if (b[0x12], b[0x13]) != (0, 0):
            if b[0x13] != 0x22 or (b[0x12] & 0xf0) != 0xc0 or (b[0x12] & 0xf) not in (1, 2):
                raise AlmsError('block descriptor (uv group)')
            ch = b[0x12] & 0xf
        cnt = struct.unpack_from('<4H', b, 0x0c)[0:1] + (struct.unpack_from('<H', b, 0x10)[0], struct.unpack_from('<H', b, 0x14)[0])
        if cnt[0] != n or cnt[1] != (n if has_col else 0) or cnt[2] != n * ch:
            raise AlmsError('block attribute counts')
        nwords = 4 + (2 if has_col else 0) + ((1 + ch) if ch else 0)
        words = struct.unpack_from('<%dI' % nwords, b, BLOCK_HEADER)
        hdr_end = BLOCK_HEADER + 4 * nwords
        nidx, zero = struct.unpack_from('<HH', b, hdr_end)
        if zero != 0:
            raise AlmsError('word after the index count')
        blk = cls(b[0], [], [], None, [], struct.unpack_from('<4f', b, 0x20))
        stride = words[0] >> 24
        blk.pos = []
        blk.normal = []
        voff = hdr_end + 4
        cur = 0
        exp = 9 + (2 if has_col else 0) + 4 * ch
        if stride != exp or (words[0] & 0xffffff) != voff:
            raise AlmsError('stride / offset words')
        ioff = (voff + n * stride + 3) & ~3
        for wd, expo in ((words[1], ioff), (words[3], ioff)):
            if wd != (2 << 24 | ioff):
                raise AlmsError('index words')
        if words[2] != (stride << 24 | (voff + 6)):
            raise AlmsError('normal word')
        if has_col:
            blk.colour = []
        if ch:
            blk.uv = []
        if ch == 2:
            blk.uv2 = []
        for i in range(n):
            p = voff + stride * i
            blk.pos.append(struct.unpack_from('<hhh', b, p))
            blk.normal.append(struct.unpack_from('<bbb', b, p + 6))
            q = p + 9
            if has_col:
                blk.colour.append(struct.unpack_from('<H', b, q)[0])
                q += 2
            if ch:
                blk.uv.append(struct.unpack_from('<hh', b, q))
                q += 4
            if ch == 2:
                blk.uv2.append(struct.unpack_from('<hh', b, q))
        end = ioff + 2 * nidx
        if end > len(b):
            raise AlmsError('index list exceeds block')
        blk.index = list(struct.unpack_from('<%dH' % nidx, b, ioff))
        tail = len(b) - end
        padlen = (-end) & 3
        if tail != padlen:
            raise AlmsError('unexpected bytes after the index list')
        if padlen:
            blk.pad_u16 = struct.unpack_from('<H', b, end)[0]
        # the remaining descriptor words must equal the canonical ones
        if blk.build() != bytes(b):
            raise AlmsError('block does not re-emit from its decoded fields')
        return blk


# ----------------------------------------------------------------------------------------------------------------- model

class AlmsModel:
    """An ALMS v10 model: header floats, materials, texture ids, blocks.

    flags      header byte +5 (0 or 1; 1 for every section/car model)
    sphere     (cx, cy, cz, ext): the position law and model sphere
    materials  [AlmsMaterial]
    texture_ids  [u32] (resource keys of the .atx entries)
    blocks     [AlmsBlock]
    """

    def __init__(self, sphere, materials, texture_ids, blocks, flags=1):
        self.sphere = tuple(sphere)
        self.materials = list(materials)
        self.texture_ids = list(texture_ids)
        self.blocks = list(blocks)
        self.flags = flags

    def positions(self, block):
        """float world positions of one block (the position law of the model)."""
        sc = ams_scale(self.sphere[3])
        c = self.sphere[:3]
        return [(p[0] * sc + c[0], p[1] * sc + c[1], p[2] * sc + c[2]) for p in block.pos]

    def build(self):
        return build_alms(self)


def build_alms(m):
    mc, tc, bc = len(m.materials), len(m.texture_ids), len(m.blocks)
    if max(mc, tc, bc) > 255:
        raise AlmsError('count exceeds a byte')
    blobs = [b.build() for b in m.blocks]
    tex_off = HEADER_SIZE + MATERIAL_SIZE * mc
    aux = tex_off + 4 * tc
    first = (aux + 4 * bc + 31) & ~31
    bo = first - 4 * bc
    out = bytearray(b'ALMS')
    out += struct.pack('<BBBBBBBB', 10, m.flags, mc, tc, bc, 0, 1, 4)
    out += struct.pack('<4f', *m.sphere)
    out += struct.pack('<5H', HEADER_SIZE, tex_off, aux, bo, aux)
    out += struct.pack('<BB', 0, 0)
    for mat in m.materials:
        out += mat.raw
    for t in m.texture_ids:
        out += struct.pack('<I', t)
    out += bytes(bo - len(out))
    off = first
    for blob in blobs:
        out += struct.pack('<I', off)
        off += len(blob)
    for blob in blobs:
        out += blob
    return bytes(out)


def parse_alms(d):
    d = bytes(d)
    if len(d) < HEADER_SIZE or d[:4] != b'ALMS':
        raise AlmsError('not an ALMS model')
    ver, flags, mc, tc, bc, hv9, rep, mw = d[4:12]
    if (ver, hv9, rep, mw) != (10, 0, 1, 4):
        raise AlmsError('not a v10 model of the shipped form')
    sphere = struct.unpack_from('<4f', d, 0x0c)
    mo, to, ao, bo, so = struct.unpack_from('<5H', d, 0x1c)
    if (mo, to, ao, so, d[0x26], d[0x27]) != (HEADER_SIZE, HEADER_SIZE + 16 * mc, HEADER_SIZE + 16 * mc + 4 * tc,
                                                HEADER_SIZE + 16 * mc + 4 * tc, 0, 0):
        raise AlmsError('table offsets')
    mats = [AlmsMaterial(d[mo + 16 * i: mo + 16 * i + 16]) for i in range(mc)]
    tids = list(struct.unpack_from('<%dI' % tc, d, to))
    offs = list(struct.unpack_from('<%dI' % bc, d, bo)) if bc else []
    ends = offs[1:] + [len(d)]
    blocks = [AlmsBlock.parse(d[o:e]) for o, e in zip(offs, ends)]
    m = AlmsModel(sphere, mats, tids, blocks, flags)
    if build_alms(m) != d:
        raise AlmsError('model does not re-emit from its decoded fields')
    return m


# ----------------------------------------------------------------------------------------------------------------- ALOD

class AlodNode:
    """A node: id, class 4cc (bytes), properties [(property index, u32 value)]."""
    __slots__ = ('id', 'cls', 'props')

    def __init__(self, id, cls, props=()):
        self.id = id
        self.cls = cls
        self.props = list(props)

    def __eq__(self, o):
        return isinstance(o, AlodNode) and (self.id, self.cls, self.props) == (o.id, o.cls, o.props)

    def __repr__(self):
        return 'AlodNode(%d %r %r)' % (self.id, self.cls, self.props)


class Alod:
    """names = property names (str) in table order; nodes = [AlodNode]; empty definitions have no nodes and no names."""

    def __init__(self, names, nodes):
        self.names = list(names)
        self.nodes = list(nodes)


def build_alod(a):
    nn, npr = len(a.nodes), len(a.names)
    if nn > 255 or npr > 63:
        raise AlmsError('ALOD too large')
    if nn == 0 and npr == 0:
        return b'ALOD\x02\x00\x00\x00' + bytes(8) + b'\x12\x00\x00\x00'
    out = bytearray(b'ALOD\x02\x00')
    out += bytes((nn, npr)) + bytes(8)
    dir_pos = len(out)
    out += bytes(2 * (nn + npr))
    name_offs = []
    for nm in a.names:
        name_offs.append(len(out))
        out += nm.encode('ascii') + b'\0'
    node_offs = []
    for nd in a.nodes:
        out += bytes((-len(out)) & 3)
        node_offs.append(len(out))
        out += struct.pack('<I', nd.id) + nd.cls
        p = len(nd.props)
        out += bytes((p, 0, 0, 0))
        if p:
            vo = 12 + 2 * p + p
            vo += vo & 1
            for i in range(p):
                out += struct.pack('<H', vo + 4 * i)
            out += bytes(pi for pi, _ in nd.props)
            out += bytes((12 + 2 * p + p) & 1)
            for _, v in nd.props:
                out += struct.pack('<I', v)
    out += bytes((-len(out)) & 3)
    for i, o in enumerate(node_offs + name_offs):
        struct.pack_into('<H', out, dir_pos + 2 * i, o)
    return bytes(out)


def parse_alod(d):
    d = bytes(d)
    if len(d) < 16 or d[:4] != b'ALOD' or d[4] != 2 or d[5] != 0 or any(d[8:16]):
        raise AlmsError('not an ALOD of the shipped form')
    nn, npr = d[6], d[7]
    if nn == 0 and npr == 0:
        a = Alod([], [])
        if build_alod(a) != d:
            raise AlmsError('empty ALOD form')
        return a
    node_offs = struct.unpack_from('<%dH' % nn, d, 16)
    name_offs = struct.unpack_from('<%dH' % npr, d, 16 + 2 * nn)
    names = []
    for o in name_offs:
        z = d.index(b'\0', o)
        names.append(d[o:z].decode('ascii'))
    nodes = []
    for o in node_offs:
        nid = struct.unpack_from('<I', d, o)[0]
        cls = d[o + 4:o + 8]
        p = d[o + 8]
        if d[o + 9:o + 12] != b'\0\0\0':
            raise AlmsError('node header')
        props = []
        if p:
            voffs = struct.unpack_from('<%dH' % p, d, o + 12)
            idx = d[o + 12 + 2 * p: o + 12 + 3 * p]
            for k in range(p):
                props.append((idx[k], struct.unpack_from('<I', d, o + voffs[k])[0]))
        nodes.append(AlodNode(nid, cls, props))
    a = Alod(names, nodes)
    if build_alod(a) != d:
        raise AlmsError('ALOD does not re-emit from its decoded fields')
    return a


def make_model_alod(mesh_keys, texture0_id=None):
    """The definition of a model made of the given ALMS keys (low 24 bits of the .ams entry ids), in order.

    BG models (`texture0_id` given) have property names [ParentNodeID, Texture0ID, MeshID] and the MD node carries all three."""
    keys = list(mesh_keys)
    if not keys:
        return Alod([], [])
    if texture0_id is None:
        names = ['ParentNodeID', 'MeshID']
        nodes = [AlodNode(1, b'ND  ')]
        if len(keys) == 1:
            nodes.append(AlodNode(2, b'MD  ', [(0, 1), (1, keys[0])]))
        else:
            for i, k in enumerate(keys):
                nodes.append(AlodNode(2 + 2 * i, b'ND  ', [(0, 1)]))
                nodes.append(AlodNode(3 + 2 * i, b'MD  ', [(0, 2 + 2 * i), (1, k)]))
        return Alod(names, nodes)
    if len(keys) != 1:
        raise AlmsError('Texture0ID definitions are single-mesh')
    names = ['ParentNodeID', 'Texture0ID', 'MeshID']
    return Alod(names, [AlodNode(1, b'ND  '), AlodNode(2, b'MD  ', [(0, 1), (1, texture0_id), (2, keys[0])])])


def alod_mesh_keys(a):
    """The MeshID values of an Alod in node order."""
    if 'MeshID' not in a.names:
        return []
    mi = a.names.index('MeshID')
    return [v for nd in a.nodes for pi, v in nd.props if pi == mi]
