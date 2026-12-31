"""Decode-level render equivalence of two ALMS models (round 7, "why the frames are not identical").

The reimplementation (and the original) draw an ALMS model from a handful of decoded fields:

  * the position law `world = raw_s16 * f32(ext * f32(1/32767)) + (cx, cy, cz)` (the header floats at +0x0c; one float32 product and one sum,
    `ALModelDrawGLES::ConvIndexBlock` 0x3924c0, local/research/oki_ams_path_2026-11-11.md), so the model sphere is part of the drawn data;
    `ext` is also the radius of the model's frustum test sphere (`ALModelDrawGLES::Draw` 0x392240);
  * per block: the material record (layer slot -> texture id table -> atlas plane), the s16 uv of every vertex, and the index list as a
    GL_TRIANGLES list in block order (the draw walks the triangles straight, no culling; the order of blocks and of triangles is the draw
    order: it decides depth ties and blending); the block sphere (`GetBoundingSphere*` 0x331ef8 / 0x331f0c);
  * the s8 normal of every vertex.  The reimplementation does not draw it (`src/main.cpp`: the oki path bakes a flat base colour, no lit
    program reads `aNormal` for these models), but the ORIGINAL's loader (`ConvIndexBlock`) hands it to the vertex list with the position, so
    this signature keeps it: equality here is what both renderers can see.

NOT part of the signature: the vertex numbering and order (only the vertices a triangle references, as (position, uv, normal) tuples, reach the
GPU) and the unused trailing padding.

`draw_signature(model)` is that drawn data in a canonical form; two models with equal signatures draw the same pixels in any scene.
`render_equal(a, b)` compares the signatures of two entries' bytes.  A model whose decoded positions differ by even one float32 ulp is NOT
equal (an edge pixel can flip), nor is one whose triangles come in another order (depth ties, blending).

Pure Python, standard library only.
"""

import os
import struct
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

from aar import libalms  # noqa: E402

_LIT = struct.unpack('<f', struct.pack('<I', 0x38000100))[0]


def _f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def _bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def decoded_positions(m, block):
    """float32 world positions of a block of `m` as the position law gives them (the sum is rounded after the product)"""
    sc = _f32(_f32(m.sphere[3]) * _LIT)
    cx, cy, cz = m.sphere[:3]
    return [(_f32(_f32(p[0] * sc) + cx), _f32(_f32(p[1] * sc) + cy), _f32(_f32(p[2] * sc) + cz)) for p in block.pos]


def draw_signature(m):
    """the drawn data of a libalms.AlmsModel, canonical: (flags, sphere bits, [per block: (material record, texture ids of the layers,
    block sphere bits, [triangles: three (x bits, y bits, z bits, uv, normal) tuples, rotated so the smallest is first])])"""
    sph = tuple(_bits(x) for x in m.sphere)
    blocks = []
    for b in m.blocks:
        mt = m.materials[b.material]
        tex = tuple(m.texture_ids[min(s, len(m.texture_ids) - 1)] if m.texture_ids else 0 for s in mt.slots)
        pos = decoded_positions(m, b)
        vs = []
        for i, p in enumerate(pos):
            vs.append(tuple(_bits(c) for c in p) + (tuple(b.uv[i]) if b.uv else ()) + (tuple(b.uv2[i]) if b.uv2 else ())
                      + ((b.colour[i],) if b.colour else ()) + tuple(b.normal[i]))
        tris = []
        idx = b.index
        for t in range(0, len(idx) - 2, 3):
            tri = (vs[idx[t]], vs[idx[t + 1]], vs[idx[t + 2]])
            tris.append(min(tri, tri[1:] + tri[:1], tri[2:] + tri[:2]))
        blocks.append((mt.raw, tex, tuple(_bits(x) for x in b.sphere), tris))
    return (m.flags, sph, blocks)


def signature_diff(sa, sb):
    """short reason why two signatures differ, or None when equal"""
    if sa[0] != sb[0]:
        return 'flags'
    if sa[1] != sb[1]:
        return 'sphere'
    if len(sa[2]) != len(sb[2]):
        return 'blocks'
    for x, y in zip(sa[2], sb[2]):
        if x[0] != y[0] or x[1] != y[1]:
            return 'material'
        if x[2] != y[2]:
            return 'block-sphere'
        if x[3] != y[3]:
            return 'triangles-order' if sorted(x[3]) == sorted(y[3]) else 'triangles'
    return None


def render_equal(a_bytes, b_bytes):
    """-> (True, 'byte-identical' | 'draw-identical') or (False, reason): do two entries' bytes draw the same pixels (see the module doc)"""
    if a_bytes == b_bytes:
        return True, 'byte-identical'
    try:
        sa = draw_signature(libalms.parse_alms(a_bytes))
        sb = draw_signature(libalms.parse_alms(b_bytes))
    except Exception:      # noqa: BLE001  a model that does not parse is not equal
        return False, 'parse'
    why = signature_diff(sa, sb)
    return (True, 'draw-identical') if why is None else (False, why)
