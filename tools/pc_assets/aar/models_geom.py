"""PS2 model -> ARM ALMS geometry conversion laws (module C of the aar rebuild).

Every rule below was recovered by comparing the PC release's PS2 PDB records with the ARM build's
ALMS entries of the same models (the car archives first: 5287 parts, then the scenery archives); the
numbers are measured on the owner's data and quoted in ``local/research/aar_models_2026-11-12.md``.

Laws
----
position   ARM position = PS2 position / 1.005 (binary32 division).  The ARM tool then bounds *all* vertices of
           the entry with a bounding sphere (Ritter: the two farthest of the six axis-extreme points as the
           initial sphere, then one growing pass over the vertices in order) and stores
               raw = round((p - centre) / radius * 32767)   (s16),   decoded as raw * (radius * (1/32767)) + centre.
           centre and radius are the ALMS header floats (0x0c..0x1b); with the ARM's own sphere the law
           reproduces the ARM raw values in 99.9 % of the vertices, our sphere differs from the ARM one by
           ~1e-6 .. 1e-4 m (the PS2 floats carry ~3e-6 relative noise of the source model), i.e. by +-1 raw count.
triangles  PS2 packets are triangle lists (GIF PRIM type 3) or ADC-delimited triangle strips (type 4; two
           consecutive ADC vertices start a strip, a vertex kicks a triangle when its ADC bit is clear).  The
           ARM triangle *set* is exactly the PS2 set (checked on all car parts), winding proper (strip
           parity compensated).  The ARM order is the authoring order of the source model and is not
           recoverable; we emit PS2 order.  Rotation convention (matches the ARM for every single-quad strip
           and every triangle list): even strip triangle (v2, v0, v1), odd (v1, v0, v2).
vertices   the ARM list is the first-appearance order of the triangle vertices, identical vertices merged
           (position, normal and uv equal).
normals    s8 = round(n * 64), n the NORMALISED PS2 vertex normal (s16 / 4096; the PS2 stores averaged, shortened
           normals on smoothed vertices, the ARM stores them normalised): 84 % of the car vertices match exactly;
           the rest are vertices whose normal the ARM tool recomputed from the source geometry (flat normals of
           hard edges, e.g. (-64, 0, 0) on the car body corners) and a few rounding oddities.  A zero PS2 normal
           falls back to the flat normal of the triangle.
uv         ARM uv = atlas placement of the PS2 texture: u = (x + w * (u_ps2 / 4096 - k)) / W, per triangle
           k = floor(min u of the triangle's vertices / 4096) (the converter wraps repeated textures per face),
           stored as round(u * 4096) (s16); v alike (no flip).
"""

import math
import struct

POS_DIV = 1.005
SHIFT = 12          # uv stored in 1/4096 of the atlas


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def packet_type(pk):
    """GIF primitive class of a decoded packet: 3 = triangle list, 4 = ADC strip (header qw0 word 1, bits 9..11)"""
    return (struct.unpack_from('<I', pk.hdr, 4)[0] >> 9) & 7


def packet_binding(pk):
    """index into the pass's texture binding table (header qw0 word 2)"""
    return struct.unpack_from('<I', pk.hdr, 8)[0]


def packet_triangles(pk):
    """triangles of one packet as local vertex index triples (proper winding, ARM rotation convention)"""
    n = pk.n
    ptype = packet_type(pk)
    tris = []
    if ptype == 3:
        for t in range(0, n - 2, 3):
            tris.append((t, t + 1, t + 2))
    elif ptype == 4:
        adc = pk.adc
        start = 0
        for i in range(2, n):
            if adc[i]:
                continue
            j = i - 2
            while j > 0 and not (adc[j] and adc[j + 1]):
                j -= 1
            a, b, c = i - 2, i - 1, i
            if (i - 2 - j) & 1:
                tris.append((b, a, c))
            else:
                tris.append((c, a, b))
    else:
        raise ValueError('unsupported PS2 packet primitive type %d' % ptype)
    return tris


def packet_polygons(pk):
    """triangles of a packet grouped into the source polygons (the unit of the ARM converter's uv wrap):
    a strip contributes pairs of consecutive triangles (a quad each), a list one triangle per polygon.
    Returns [[(a, b, c), ...], ...] (local indices, same winding / rotation as packet_triangles)."""
    tris = packet_triangles(pk)
    if packet_type(pk) != 4:
        return [[t] for t in tris]
    # split into strips: consecutive triangles of one ADC-delimited strip are produced by increasing vertex
    # index; a gap of more than one vertex (or an ADC restart) starts a new strip
    polys = []
    adc = pk.adc
    # strip start index of each triangle's kicking vertex
    cur = []
    last_start = None
    for t in tris:
        i = max(t)   # the kicking vertex is the highest index of the three
        j = i - 2
        while j > 0 and not (adc[j] and adc[j + 1]):
            j -= 1
        if j != last_start:
            if cur:
                polys.append(cur)
            cur = []
            last_start = j
            parity = 0
        cur.append(t)
        if len(cur) == 2:
            polys.append(cur)
            cur = []
    if cur:
        polys.append(cur)
    return polys


# ---------------------------------------------------------------------------
# bounding sphere (Ritter)
# ---------------------------------------------------------------------------
def _dist(a, b):
    return math.sqrt((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2)


def ritter(points):
    """(centre, radius) of the points in the given order: extreme-pair start, one growing pass"""
    if not points:
        return (0.0, 0.0, 0.0), 0.0
    ext = []
    for ax in range(3):
        lo = min(range(len(points)), key=lambda i: (points[i][ax], i))
        hi = min(range(len(points)), key=lambda i: (-points[i][ax], i))
        ext.append(points[lo])
        ext.append(points[hi])
    best = None
    for i in range(6):
        for j in range(i + 1, 6):
            d = _dist(ext[i], ext[j])
            if best is None or d > best[0]:
                best = (d, i, j)
    c = [(ext[best[1]][k] + ext[best[2]][k]) / 2.0 for k in range(3)]
    r = best[0] / 2.0
    for p in points:
        d = _dist(p, c)
        if d > r:
            nr = (r + d) / 2.0
            t = (nr - r) / d
            c = [c[k] + (p[k] - c[k]) * t for k in range(3)]
            r = nr
    return tuple(c), r


def quantize(points, centre, radius):
    """s16 raw positions of the points for the sphere (centre, radius): round((p - c) / r * 32767)"""
    inv = 32767.0 / radius if radius > 0 else 0.0
    out = []
    for p in points:
        r = []
        for k in range(3):
            v = int(math.floor((p[k] - centre[k]) * inv + 0.5))
            r.append(max(-32768, min(32767, v)))
        out.append(tuple(r))
    return out


def dequantize(raw, centre, radius):
    s = f32(radius) * f32(1.0 / 32767.0) if False else f32(f32(radius) * struct.unpack('<f', struct.pack('<I', 0x38000100))[0])
    return [tuple(f32(f32(r[k] * s) + centre[k]) for k in range(3)) for r in raw]


# ---------------------------------------------------------------------------
# normals
# ---------------------------------------------------------------------------
def _norm(v):
    l = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if l < 1e-30:
        return None
    return (v[0] / l, v[1] / l, v[2] / l)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def face_normal(p0, p1, p2):
    e1 = (p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2])
    e2 = (p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2])
    return _norm(_cross(e1, e2))


def s8_normal(n):
    return tuple(max(-128, min(127, int(math.floor(c * 64.0 + 0.5)))) for c in n)


def ps2_normal(n16):
    """PS2 normal (s16 / 4096) -> unit vector (the ARM stores the normalised PS2 normal, also where the PS2 value is
    shortened by smoothing), None for a zero normal"""
    x, y, z = (c / 4096.0 for c in n16)
    l = math.sqrt(x * x + y * y + z * z)
    if l < 1e-6:
        return None
    return (x / l, y / l, z / l)


# ---------------------------------------------------------------------------
# uv
# ---------------------------------------------------------------------------
class UvMap(object):
    """atlas placement of one PS2 texture: u_atlas = u0 + u * du, v_atlas = v0 + v * dv (u, v in 0..1 of the texture)"""
    __slots__ = ('u0', 'v0', 'du', 'dv')

    def __init__(self, u0, v0, du, dv):
        self.u0, self.v0, self.du, self.dv = u0, v0, du, dv

    @staticmethod
    def from_placement(x, y, w, h, plane_w, plane_h):
        return UvMap(float(x) / plane_w, float(y) / plane_h, float(w) / plane_w, float(h) / plane_h)

    def apply(self, u, v):
        """u, v in 1/4096 texture units (already wrapped) -> s16 ALMS uv (1/4096 atlas units)"""
        au = self.u0 + (u / 4096.0) * self.du
        av = self.v0 + (v / 4096.0) * self.dv
        return (max(-32768, min(32767, int(math.floor(au * 4096.0 + 0.5)))),
                max(-32768, min(32767, int(math.floor(av * 4096.0 + 0.5)))))


def short_decimal_offset(raw, max_digits=2):
    """Where inside its 1/4096 step the authoring uv lies (0 <= f < 1, in PS2 units).  The PS2 converter stores floor(4096 * s) of
    the source coordinate s (measured: the ARM atlas uv are round() of the atlas transform of s, and the residual of the transform of
    the PS2 value is [-0.5, +0.5 + one step]); s itself is lost, but authored values are short decimals (0.1, 0.05, 0.04, 0.07 ...):
    the decimal with the fewest digits (<= `max_digits`) inside [raw, raw + 1) / 4096 gives f = 4096 * d - raw, otherwise f = 0.5.
    Measured over the 93 car archives (1.58 M vertices whose structure is right): v exact 90.0 % (f = 0), 92.1 % (f = 0.5),
    95.3 % (short decimal, else 0.5); u is 99.96 % exact for every choice (2048 wide planes: one atlas unit = 32 steps)."""
    key = (raw, max_digits)
    f = _DEC_CACHE.get(key)
    if f is None:
        f = 0.5
        for k in range(0, max_digits + 1):
            m = 10 ** k
            lo = -((-raw * m) // 4096)                  # ceil(raw * m / 4096)
            if lo * 4096 < (raw + 1) * m:
                f = (lo * 4096.0 / m) - raw
                break
        _DEC_CACHE[key] = f
    return f


_DEC_CACHE = {}


def planar_source_offsets(positions, raws, min_match=0.99, bbox=None, partial=None):
    """Authoring uv that are a box projection of the part (the environment / specular layer `Bsp`: u = 1 - (z - zmin) / (zmax - zmin),
    v = 1 - (y - ymin) / (ymax - ymin) over the vertices of the texture; PS2 value = floor(4096 * s)) are known as floats, not only as the floor:
    for one uv axis, `raws` (the PS2 values of the vertices) and `positions` (their (x, y, z)), the axis (and flip) whose projection reproduces
    floor(4096 * s) for at least `min_match` of the vertices gives s = 4096 * t exactly (the PS2 float positions carry ~1e-7 relative noise).
    Returns [f_i] = s_i - raw_i for every vertex (the position of the source value inside its PS2 step), or None when no axis fits.
    Measured: 318 of 460 car `Bsp` records are planar in both axes; with the exact s the rounding errors of those vertices vanish.

    partial (CA): a fraction below `min_match` (the part is projected in elements that have their own bounding box: window panes, doors) is
    accepted down to this match fraction, and then ONLY the vertices that the projection reproduces get an offset (the others are None:
    the caller falls back to `short_decimal_offset`)."""
    n = len(raws)
    if n < 8:
        return None
    best = None
    for ax in range(3):
        lo = min(p[ax] for p in (bbox or positions))
        hi = max(p[ax] for p in (bbox or positions))
        if hi - lo < 1e-6:
            continue
        for flip in (False, True):
            ss = []
            ok = 0
            for p, raw in zip(positions, raws):
                t = (p[ax] - lo) / (hi - lo)
                sv = (1.0 - t if flip else t) * 4096.0
                ss.append(sv)
                if math.floor(sv + 1e-3) == raw:
                    ok += 1
            if best is None or ok > best[0]:
                best = (ok, ss)
    if best is None:
        return None
    if best[0] >= min_match * n:
        return [max(0.0, min(1.0, ss - raw)) for ss, raw in zip(best[1], raws)]
    if partial is not None and best[0] >= partial * n:
        return [max(0.0, min(1.0, ss - raw)) if math.floor(ss + 1e-3) == raw else None for ss, raw in zip(best[1], raws)]
    return None


def unwrap_s16(vals):
    """PS2 uv are s16: a coordinate of exactly +8.0 tiles (32768) overflows to -32768.  Inside a polygon that also has
    a non-negative coordinate the value -32768 is that overflow (the ARM keeps the lattice start at 0 and the far end
    at +8 tiles, measured on the scenery models: 1,900 YamanoteA models with matching planes but uv off by +-512)."""
    if -32768 in vals and any(v >= 0 for v in vals):
        return [v + 65536 if v == -32768 else v for v in vals]
    return list(vals)


def wrap_shift(us):
    """per-face repeat compensation: 4096 * floor(min / 4096)"""
    return 4096 * (min(us) // 4096)


def orient_to_normals(tris, verts):
    """Triangles (index triples into `verts`, vertex = (position, s8 normal, uv)) with the winding that agrees with the vertex normals:
    a triangle whose geometric normal (cross product of its edges) points against the sum of its three vertex normals gets two
    vertices swapped.  The ARM meshes are 100 % consistent in this sense (measured on 6,860 triangles of a car archive, 37,606 of the
    Yamanote A scenery); the PS2 strip / list conversion with the strip-parity rule is only 83 - 85 % on the car parts (97.9 % on
    scenery) and the reimplementation back-face culls, so the backwards triangles vanish from the picture (integration test)."""
    out = []
    for (a, b, c) in tris:
        pa, pb, pc = verts[a][0], verts[b][0], verts[c][0]
        u = (pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2])
        w = (pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2])
        n = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
        s = [verts[a][1][k] + verts[b][1][k] + verts[c][1][k] for k in range(3)]
        d = n[0] * s[0] + n[1] * s[1] + n[2] * s[2]
        out.append((a, c, b) if d < 0 else (a, b, c))
    return out
