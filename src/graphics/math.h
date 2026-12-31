// src/graphics/math.h — L0 math layer of the byte-exact graphics port.
//
// Faithful port of the original's shared math: the `sceVu0*` PS2-math functions
// (0x1991xx-0x1998xx) and the `ALVector`/`ALMatrix`/`ALMatrix44` core ops.
//
// Source of truth: Ghidra program `dgf` — decompiled C plus ARM NEON disassembly
// for the multiply-accumulate-sensitive ops. Semantics:
//   * `vmla.f32` / `vmls.f32` / `vnmls.f32` (VFP and NEON) = CHAINED multiply-accumulate: the product is rounded to
//     binary32, then the sum is rounded  ->  `dgf::vmlaf(a, b, c)` (src/graphics/vmla.h). This header called it a FUSED
//     single-rounding multiply-add (`fmaf`) until 2026-11-11; the original's recorded uMVPMatrix (480 of 480 rotation-block
//     entries of 40 frame-synchronous frames) shows the chained form, see vmla.h. DGF_VMLA_FUSED=1 restores `fmaf` for A/B.
//   * `vmul.f32` = plain multiply, one rounding.
//   * NEON flushes denormals to zero; round-to-nearest(even); default-NaN mode.
//
// ONLY the ops whose exact order is confirmed (disassembly or clean decompile)
// are in this header. Each carries a comment with its original address and the
// confirmed op order. Ops still needing disassembly confirmation are listed at
// the bottom (do NOT guess them — see docs/GFX_PORT_PLAN.md, layer L0).

#pragma once
#include "vmla.h"
#include <cmath>
#include <cstdint>
#include "sin_table.h"

namespace dgf {
namespace gfx {

// ── Original types ─────────────────────────────────────────────────────────
// ALVector: 3 single-precision floats {x, y, z}. 12 bytes.
struct ALVector {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// ALMatrix: 3x4 affine matrix, row-major m[row][col], col 3 = translation.
// 12 floats, 48 bytes. The homogeneous 4th row is IMPLICIT = [0,0,0,1] (UnitW);
// it is not stored. (Confirmed: sceVu0UnitMatrix 0x199254 writes only m[0],m[5],
// m[10] = 1.0 and zeroes the rest of the 48 bytes.)
struct ALMatrix {
    float m[3][4] = {};
};
static_assert(sizeof(ALMatrix) == 48, "ALMatrix is a 3x4 float matrix (48 bytes)");

// ALMatrix44: full 4x4, row-major, 16 floats, 64 bytes.
struct ALMatrix44 {
    float m[4][4] = {};
};
static_assert(sizeof(ALMatrix44) == 64, "ALMatrix44 is a 4x4 float matrix (64 bytes)");

// ALVector4: 4 floats.
struct ALVector4 {
    float v[4] = {};
};

// The implicit homogeneous row used by the 3x4 matrix products.
inline const ALVector4& UnitW() {
    static const ALVector4 w{0.0f, 0.0f, 0.0f, 1.0f};
    return w;
}

// ── Vector ops ─────────────────────────────────────────────────────────────
// sceVu0AddVector 0x1991b0: dst = a + b, elementwise (vadd.f32, one rounding).
inline void sceVu0AddVector(ALVector& d, const ALVector& a, const ALVector& b) {
    d.x = a.x + b.x;
    d.y = a.y + b.y;
    d.z = a.z + b.z;
}

// sceVu0SubVector 0x1991c4: dst = a - b, elementwise.
inline void sceVu0SubVector(ALVector& d, const ALVector& a, const ALVector& b) {
    d.x = a.x - b.x;
    d.y = a.y - b.y;
    d.z = a.z - b.z;
}

// sceVu0MulVector 0x1991c8: dst = a * b, elementwise.
inline void sceVu0MulVector(ALVector& d, const ALVector& a, const ALVector& b) {
    d.x = a.x * b.x;
    d.y = a.y * b.y;
    d.z = a.z * b.z;
}

// sceVu0ScaleVector 0x1991a8: dst = a * s, elementwise.
inline void sceVu0ScaleVector(ALVector& d, const ALVector& a, float s) {
    d.x = a.x * s;
    d.y = a.y * s;
    d.z = a.z * s;
}

// vabs (0x199a90): d = |a|, componentwise (VABS — no rounding).
inline void vectorAbs(ALVector& d, const ALVector& a) {
    d.x = std::fabs(a.x);
    d.y = std::fabs(a.y);
    d.z = std::fabs(a.z);
}

// ALVectorImp::Length (0x281e3c): |a| = sqrt(x^2 + y^2 + z^2). CONFIRMED op
// order (disassembly): t = x*x (vmul); t = vmla(y, y, t); t = vmla(z, z, t);
// vsqrt.
inline float vectorLength(const ALVector& a) {
    float t = a.x * a.x;
    t = dgf::vmlaf(a.y, a.y, t);
    t = dgf::vmlaf(a.z, a.z, t);
    return std::sqrt(t);
}

// ALVectorImp::NormalizeLength (0x281f28): dst = a / |a|, returns |a|.
// CONFIRMED length FMA order (disassembly): t = z*z (vmul); t = vmla(y,y,t);
// t = vmla(x,x,t); vsqrt — the accumulate order is z, y, x (NOT the Length
// @0x281e3c x, y, z order). Zero length: NO write (dst is left untouched —
// with aliased dst/src the buffer keeps its original values); the returned
// length is still 0. Non-zero: inv = 1.0f/len (vdiv, one rounding), then
// dst = inv * a elementwise (plain vmul — multiply by the reciprocal, not
// a divide).
inline float normalizeLength(ALVector& d, const ALVector& a) {
    float t = a.z * a.z;
    t = dgf::vmlaf(a.y, a.y, t);
    t = dgf::vmlaf(a.x, a.x, t);
    const float len = std::sqrt(t);
    if (len != 0.0f) {
        const float inv = 1.0f / len;
        d.x = inv * a.x;
        d.y = inv * a.y;
        d.z = inv * a.z;
    }
    return len;
}

// sceVu0InnerProduct 0x1991dc (a tail branch to ALVectorImp::Dot 0x281e14): dot(a, b) = a.x*b.x + a.y*b.y + a.z*b.z.
// Disassembly of 0x281e14 (re-read 2026-11-11, Binary Ninja): s0 = vmul(b.x, a.x); vmla s0 += b.y * a.y (0x281e30); vmla s0 += b.z * a.z (0x281e34) — the accumulate
// order is x, y, z. (An earlier version of this function read it as x, z, y, which is ALVectorImp::Normalize's order 0x281e84..0x281e8c, and moved the last bit of
// the dot products of ALMatrixImp::LookAt 0x288aac's translation column; DGF_DOT_XZY=1 restores that order, A/B only.)
inline float sceVu0InnerProduct(const ALVector& a, const ALVector& b) {
    static const bool xzy = std::getenv("DGF_DOT_XZY") != nullptr;
    float acc = a.x * b.x;
    if (xzy) {
        acc = dgf::vmlaf(a.z, b.z, acc);
        acc = dgf::vmlaf(a.y, b.y, acc);
    } else {
        acc = dgf::vmlaf(a.y, b.y, acc);
        acc = dgf::vmlaf(a.z, b.z, acc);
    }
    return acc;
}

// sceVu0Normalize 0x1991e4 (thunk to imp 0x281e78): dst = a / |a|.
// CONFIRMED (disassembly of 0x281e78): len = vsqrt(x*x; vmla z; vmla y) —
// t = a.x*a.x (vmul), t = dgf::vmlaf(a.z,a.z,t), t = dgf::vmlaf(a.y,a.y,t); if len==0
// copy through, else inv = 1.0f/len (vdiv, one rounding) and dst = inv * a
// (plain vmul per component — multiply by the reciprocal, not divide).
inline void sceVu0Normalize(ALVector& d, const ALVector& a) {
    float t = a.x * a.x;
    t = dgf::vmlaf(a.z, a.z, t);
    t = dgf::vmlaf(a.y, a.y, t);
    const float len = std::sqrt(t);
    if (len == 0.0f) {
        d.x = a.x;
        d.y = a.y;
        d.z = a.z;
        return;
    }
    const float inv = 1.0f / len;
    d.x = inv * a.x;
    d.y = inv * a.y;
    d.z = inv * a.z;
}

// ── Matrix ops ─────────────────────────────────────────────────────────────
// sceVu0UnitMatrix 0x199254: set to the 3x4 identity (m[0][0]=m[1][1]=m[2][2]=1,
// translation column = 0).
inline void sceVu0UnitMatrix(ALMatrix& m) {
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
            m.m[r][c] = (r == c) ? 1.0f : 0.0f;
}

// sceVu0CopyMatrix 0x199258: dst = src (12 floats).
inline void sceVu0CopyMatrix(ALMatrix& d, const ALMatrix& s) {
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
            d.m[r][c] = s.m[r][c];
}

// sceVu0ApplyMatrix 0x1991e8: d = M * v  (transform the 3D point v, w=1), using
// rows 0..2 of the 3x4 matrix.
// CONFIRMED FMA order (ARM NEON disassembly): each output is a FMA chain seeded
// with the translation element, then the x, y, z terms — one single-rounding
// `vmla.f32` each:
//   acc = M[r][3]; acc = vmla(M[r][0], x, acc); acc = vmla(M[r][1], y, acc);
//   acc = vmla(M[r][2], z, acc);  ->  d.{x,y,z} = rows 0,1,2.
inline void sceVu0ApplyMatrix(ALVector& d, const ALMatrix& M, const ALVector& v) {
    // (2026-11-05) RailTexFix: direct member stores instead of the indexed
    // `(&d.x)[r] = acc`. The web (emscripten wasm -O1) build lost the y/z
    // stores through the indexed form — the rail emitter's zOffRot came out
    // (x, 0, 0), shifting every rail group half a cell with kinked seams and
    // collapsing the sub-rail LOD (web-only; x64/ARM/wasm standalone are all
    // correct). Same per-row FMA order, byte-identical results.
    float acc = M.m[0][3];
    acc = dgf::vmlaf(M.m[0][0], v.x, acc);
    acc = dgf::vmlaf(M.m[0][1], v.y, acc);
    acc = dgf::vmlaf(M.m[0][2], v.z, acc);
    d.x = acc;
    acc = M.m[1][3];
    acc = dgf::vmlaf(M.m[1][0], v.x, acc);
    acc = dgf::vmlaf(M.m[1][1], v.y, acc);
    acc = dgf::vmlaf(M.m[1][2], v.z, acc);
    d.y = acc;
    acc = M.m[2][3];
    acc = dgf::vmlaf(M.m[2][0], v.x, acc);
    acc = dgf::vmlaf(M.m[2][1], v.y, acc);
    acc = dgf::vmlaf(M.m[2][2], v.z, acc);
    d.z = acc;
}

// sceVu0MulMatrix 0x199270: d = a * b  (3x4 * 3x4). The implicit 4th row of b is
// UnitW = [0,0,0,1] — the original loads it as a 16-byte vector from the global
// at 0x7336e4 (zero in the image; the static init at 0x18cc74 writes (0,0,0,1)
// to 0x7336e4..0x7336f3 at startup, 0018d17a-0018d1a6). CONFIRMED structure
// (disassembly + independent capstone decode): each element is a 4-term
// FMA chain — first term a plain multiply (vmul), then three `vmla`:
//   acc = a[r][0] * b[0][c];
//   acc = vmla(a[r][1], b[1][c], acc);
//   acc = vmla(a[r][2], b[2][c], acc);
//   acc = vmla(a[r][3], UnitW[c], acc);   // c<3: *0 (no-op); c==3: += a[r][3]
// (For c<3 the 4th term multiplies by 0 so it is a no-op; for c==3 it adds the
//  a-row translation, which is the standard affine-matrix-product rule.)
inline void sceVu0MulMatrix(ALMatrix& d, const ALMatrix& a, const ALMatrix& b) {
    // Alias-safe: the original loads ALL of b into NEON regs before any store
    // to d, so d may alias b. The b-row loads use writeback (0x19929c [r4]!
    // advances r4 to b+0x10, so 0x1992b4 loads b ROW 1 into q13; the stores are
    // 0x199300 [r5]! -> d+0 with r5->d+0x10, 0x199332 [r5], 0x199356 [r0]).
    // Snapshot b into a local to reproduce the register capture — the FMA term
    // order per element is unchanged (same values, same sequence).
    ALMatrix bcopy = b;
    const ALVector4& uw = UnitW();
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            float acc = a.m[r][0] * bcopy.m[0][c];
            acc = dgf::vmlaf(a.m[r][1], bcopy.m[1][c], acc);
            acc = dgf::vmlaf(a.m[r][2], bcopy.m[2][c], acc);
            acc = dgf::vmlaf(a.m[r][3], uw.v[c], acc);
            d.m[r][c] = acc;
        }
    }
}

// sceVu0TransposeMatrix 0x199268 (thunk) -> real body 0x28790c. CONFIRMED from
// disassembly: transpose the leading 3x3 rotation block and ZERO the
// translation column (m[r][3]). The aliasing-safe path reads all src first.
//   dst.m[r][c] = src.m[c][r]  (r,c in 0..2);  dst.m[r][3] = 0.
inline void sceVu0TransposeMatrix(ALMatrix& d, const ALMatrix& s) {
    const float a00 = s.m[0][0], a01 = s.m[0][1], a02 = s.m[0][2];
    const float a10 = s.m[1][0], a11 = s.m[1][1], a12 = s.m[1][2];
    const float a20 = s.m[2][0], a21 = s.m[2][1], a22 = s.m[2][2];
    d.m[0][0] = a00; d.m[0][1] = a10; d.m[0][2] = a20; d.m[0][3] = 0.0f;
    d.m[1][0] = a01; d.m[1][1] = a11; d.m[1][2] = a21; d.m[1][3] = 0.0f;
    d.m[2][0] = a02; d.m[2][1] = a12; d.m[2][2] = a22; d.m[2][3] = 0.0f;
}

// ttScaleMatrix 0x1a2840: m = m * diag(scale.x, scale.y, scale.z) in place.
// The original builds a unit matrix with the diagonal set to the scale vector,
// then calls sceVu0MulMatrix(m, m, scale) — d == a. Because the scale matrix has
// exact 0.0 off-diagonals and an implicit [0,0,0,1] 4th row, every FMA term in
// the product reduces to a single multiply: column c<3 is scaled by scale[c], and
// the translation column (c==3, which reads UnitW[3]=1) is left unchanged. The
// direct per-column scale below is byte-exact with that reduction and is
// aliasing-safe (no d==a hazard).
inline void ttScaleMatrix(ALMatrix& m, const ALVector& scale) {
    for (int r = 0; r < 3; ++r) {
        m.m[r][0] *= scale.x;
        m.m[r][1] *= scale.y;
        m.m[r][2] *= scale.z;
    }
}


// ── Rotations (ALMatrixImp::*AM + sceVu0RotMatrix*) ────────────────────────
// CONFIRMED from the ARM NEON disassembly of all three (RotXAM @ 0x286e1c,
// RotYAM @ 0x286fc4, RotZAM @ 0x287150): dst = Rot(axis, units) * src; each
// rotated element is exactly one `vmul` (seed product) then one `vmla` (FMA),
// i.e. dgf::vmlaf(a, b, round(seedA * seedB)). sin/cos come from the quarter-folded
// sine table (sin_table.h; the fold is confirmed there). The original
// captures the needed src rows before writing when dst aliases src; this
// port captures ALL rows first — aliasing-safe and value-identical.

// ALMatrixImp::RotXAM 0x286e1c: dst = RotX(units) * src. Row 0 passes through;
// rows 1,2 (y,z) rotate.
inline void sceVu0RotXAM(ALMatrix& d, int units, const ALMatrix& s) {
    const float sn = sinUnits(units);
    const float cs = cosUnits(units);
    const float s0[4] = {s.m[0][0], s.m[0][1], s.m[0][2], s.m[0][3]};
    const float s1[4] = {s.m[1][0], s.m[1][1], s.m[1][2], s.m[1][3]};
    const float s2[4] = {s.m[2][0], s.m[2][1], s.m[2][2], s.m[2][3]};
    for (int c = 0; c < 4; ++c) {
        d.m[0][c] = s0[c];
        d.m[1][c] = dgf::vmlaf(s2[c], -sn, s1[c] * cs);
        d.m[2][c] = dgf::vmlaf(s2[c], cs, sn * s1[c]);
    }
}

// ALMatrixImp::RotYAM: dst = RotY(units) * src. Row 1 passes through;
// rows 0,2 (x,z) rotate.
inline void sceVu0RotYAM(ALMatrix& d, int units, const ALMatrix& s) {
    const float sn = sinUnits(units);
    const float cs = cosUnits(units);
    const float s0[4] = {s.m[0][0], s.m[0][1], s.m[0][2], s.m[0][3]};
    const float s1[4] = {s.m[1][0], s.m[1][1], s.m[1][2], s.m[1][3]};
    const float s2[4] = {s.m[2][0], s.m[2][1], s.m[2][2], s.m[2][3]};
    for (int c = 0; c < 4; ++c) {
        d.m[0][c] = dgf::vmlaf(s2[c],  sn, s0[c] * cs);
        d.m[1][c] = s1[c];
        d.m[2][c] = dgf::vmlaf(s2[c], cs, (-sn) * s0[c]);
    }
}

// ALMatrixImp::RotZAM: dst = RotZ(units) * src. Row 2 passes through;
// rows 0,1 (x,y) rotate.
inline void sceVu0RotZAM(ALMatrix& d, int units, const ALMatrix& s) {
    const float sn = sinUnits(units);
    const float cs = cosUnits(units);
    const float s0[4] = {s.m[0][0], s.m[0][1], s.m[0][2], s.m[0][3]};
    const float s1[4] = {s.m[1][0], s.m[1][1], s.m[1][2], s.m[1][3]};
    const float s2[4] = {s.m[2][0], s.m[2][1], s.m[2][2], s.m[2][3]};
    for (int c = 0; c < 4; ++c) {
        d.m[0][c] = dgf::vmlaf(s1[c], -sn, s0[c] * cs);
        d.m[1][c] = dgf::vmlaf(s1[c], cs, sn * s0[c]);
        d.m[2][c] = s2[c];
    }
}

// sceVu0RotMatrixX 0x1994b4: dst = RotX(rad) * src (rad in radians).
inline void sceVu0RotMatrixX(float rad, ALMatrix& d, const ALMatrix& s) {
    sceVu0RotXAM(d, radiansToUnits(rad), s);
}
// sceVu0RotMatrixY 0x199514: dst = RotY(rad) * src.
inline void sceVu0RotMatrixY(float rad, ALMatrix& d, const ALMatrix& s) {
    sceVu0RotYAM(d, radiansToUnits(rad), s);
}
// sceVu0RotMatrixZ 0x199574: dst = RotZ(rad) * src.
inline void sceVu0RotMatrixZ(float rad, ALMatrix& d, const ALMatrix& s) {
    sceVu0RotZAM(d, radiansToUnits(rad), s);
}

// sceVu0RotMatrix 0x1995d4: dst = RotX(rx) * RotY(ry) * RotZ(rz) * src
// (the original applies Z, then Y, then X). The final X step is in-place; the
// row-local capture in RotXAM keeps it aliasing-safe.
inline void sceVu0RotMatrix(float rx, float ry, float rz, ALMatrix& d, const ALMatrix& s) {
    ALMatrix t;
    sceVu0RotZAM(t, radiansToUnits(rz), s);   // t = RotZ * src
    sceVu0RotYAM(d, radiansToUnits(ry), t);   // d = RotY * RotZ * src
    sceVu0RotXAM(d, radiansToUnits(rx), d);   // d = RotX * RotY * RotZ * src
}

// ── 4x4 helpers + camera matrix ────────────────────────────────────────────
// (ALVectorImp / ALMatrix44Imp / sceVu0CameraMatrix — the L0 camera layer.)

// ALVectorImp::Cross @ 0x281d88: d = a × b (standard a×b). Each component:
// vmul.f32 computes the rounded seed (the second term), then vnmls.f32 fuses
// the first term — VNMLS Sd,Sn,Sm = (Sn*Sm) - Sd (LLVM ARMInstrVFP.td
// VNMLSS: fsub_mlx(fmul_su Sn, Sm), Sdin; ARM QRC0007E: Fd := -Fd + (Fn*Fm)).
// One rounding per component, the FMA product is not pre-rounded:
// d.x = dgf::vmlaf(a.y, b.z, -(a.z*b.y)), etc.
inline void crossProduct(ALVector& d, const ALVector& a, const ALVector& b) {
    const float ax = a.x, ay = a.y, az = a.z;
    const float bx = b.x, by = b.y, bz = b.z;
    d.x = dgf::vmlaf(ay, bz, -(az * by));
    d.y = dgf::vmlaf(az, bx, -(ax * bz));
    d.z = dgf::vmlaf(ax, by, -(ay * bx));
}

// ALMatrix44Imp::Assign44 @ 0x28974c: dst = src (16 floats).
inline void copyMatrix44(ALMatrix44& d, const ALMatrix44& s) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            d.m[r][c] = s.m[r][c];
}

// sceVu0ApplyMatrix (4x4) 0x199230 (thunk: swaps r1/r2) ->
// ALVectorImp::Transform3_44 0x282124: d = M * v (rows 0..2, w=1). Row 3 of
// the ALMatrix44 is the implicit homogeneous [0,0,0,1] — only its w term
// (the translation, M[r][3]) contributes.
// CONFIRMED per-row FMA order (disassembly of 0x282124, all three rows):
//   t = v.y * M[r][1];       (vmul — plain product, one rounding)
//   t = vmla(v.x, M[r][0], t)
//   t = t + M[r][3];         (vadd — PLAIN add, one rounding, NOT fused)
//   t = vmla(v.z, M[r][2], t)
// NOTE: this differs from the 3x4 variant (sceVu0ApplyMatrix 0x1991e8, which
// seeds with the translation and FMA-chains x, y, z) — the original ships
// both orderings, so both are ported as-is.
inline void sceVu0ApplyMatrix44(ALVector& d, const ALMatrix44& M, const ALVector& v) {
    // (2026-11-05) RailTexFix: direct member stores — the indexed
    // `(&d.x)[r] = t` lost the y/z writes in the web (emscripten) build
    // (see sceVu0ApplyMatrix above). Same per-row order as the original.
    float t = v.y * M.m[0][1];
    t = dgf::vmlaf(v.x, M.m[0][0], t);
    t = t + M.m[0][3];
    t = dgf::vmlaf(v.z, M.m[0][2], t);
    d.x = t;
    t = v.y * M.m[1][1];
    t = dgf::vmlaf(v.x, M.m[1][0], t);
    t = t + M.m[1][3];
    t = dgf::vmlaf(v.z, M.m[1][2], t);
    d.y = t;
    t = v.y * M.m[2][1];
    t = dgf::vmlaf(v.x, M.m[2][0], t);
    t = t + M.m[2][3];
    t = dgf::vmlaf(v.z, M.m[2][2], t);
    d.z = t;
}

// ALMatrix44Imp::SetTranslation @ 0x28bb2c: translation column + m[3][3]=1.
inline void setTranslationMatrix44(ALMatrix44& m, const ALVector& v) {
    m.m[0][3] = v.x;
    m.m[1][3] = v.y;
    m.m[2][3] = v.z;
    m.m[3][3] = 1.0f;
}

// ALMatrix44::UnitMatrix — the static 4x4 identity.
inline const ALMatrix44& unitMatrix44() {
    static const ALMatrix44 m = [] {
        ALMatrix44 u{};
        u.m[0][0] = u.m[1][1] = u.m[2][2] = u.m[3][3] = 1.0f;
        return u;
    }();
    return m;
}

// ALMatrix44Imp::Inv @ 0x28be34: dst = inverse(src) via Gauss-Jordan with
// partial pivoting. CONFIRMED (disassembly, 0x28be34-0x28c176):
//   temp = src (16 floats); dst = the stored identity constant (pointer at
//     0x7337a4, written once at 0x18d364, verified byte-for-byte to be the
//     4x4 identity).
//   for k = 0..3:
//     pivot = first row r in k..3 maximizing |temp[r][k]| (initial max 0.0f;
//       strict >, so ties keep the earlier row);
//     if max == 0: singular — return false (dst holds the partial result);
//     swap rows k/pivot in BOTH temp and dst (all 4 elements);
//     inv = 1.0f / temp[k][k] (vdiv — one rounding);
//     for all c: temp[k][c] *= inv, dst[k][c] *= inv (plain vmul each);
//     for every r != k: factor = temp[r][k]; for all c:
//       temp[r][c] = vmls(temp[r][c], factor, temp[k][c])  [fused, one rounding]
//       dst[r][c]  = vmls(dst[r][c],  factor, dst[k][c])   [fused, one rounding]
// A separate wrapper (0x28c180) appends a full 4x4 transpose after Inv; the
// camera path (0x19967c) calls this raw Inv directly. Reads src into temp
// first, so dst may alias src.
inline bool inverseMatrix44(ALMatrix44& dst, const ALMatrix44& src) {
    ALMatrix44 temp = src;
    copyMatrix44(dst, unitMatrix44());
    for (int k = 0; k < 4; ++k) {
        int pivot = k;
        float maxAbs = 0.0f;
        for (int row = k; row < 4; ++row) {
            const float abs = std::fabs(temp.m[row][k]);
            if (abs != maxAbs && abs >= maxAbs) pivot = row;
            maxAbs = (abs > maxAbs) ? abs : maxAbs;
        }
        if (maxAbs == 0.0f) return false;
        if (pivot != k) {
            for (int c = 0; c < 4; ++c) {
                float t = temp.m[k][c]; temp.m[k][c] = temp.m[pivot][c]; temp.m[pivot][c] = t;
                float d = dst.m[k][c];  dst.m[k][c]  = dst.m[pivot][c];  dst.m[pivot][c]  = d;
            }
        }
        const float invPivot = 1.0f / temp.m[k][k];
        for (int c = 0; c < 4; ++c) {
            temp.m[k][c] *= invPivot;
            dst.m[k][c]  *= invPivot;
        }
        for (int r = 0; r < 4; ++r) {
            if (r == k) continue;
            const float factor = temp.m[r][k];
            for (int c = 0; c < 4; ++c) {
                temp.m[r][c] = dgf::vmlaf(-factor, temp.m[k][c], temp.m[r][c]);
                dst.m[r][c]  = dgf::vmlaf(-factor, dst.m[k][c],  dst.m[r][c]);
            }
        }
    }
    return true;
}

// sceVu0CameraMatrix @ 0x19967c: build the look-at view matrix, then invert it.
//   column 0 = right   = normalize(forward × up)
//   column 1 = forward'= up' × right
//   column 2 = up'     = normalize(up)
//   translation = eye;  dst = inverse(dst).
// Camera-space axes: X=right, Y=forward (look dir), Z=up. The eye maps to (0,0,0).
inline void sceVu0CameraMatrix(ALMatrix44& dst, const ALVector& eye,
                               const ALVector& up, const ALVector& forward) {
    copyMatrix44(dst, unitMatrix44());
    ALVector right;
    crossProduct(right, forward, up);
    sceVu0Normalize(right, right);
    dst.m[0][0] = right.x; dst.m[1][0] = right.y; dst.m[2][0] = right.z;
    ALVector upN;
    sceVu0Normalize(upN, up);
    dst.m[0][2] = upN.x; dst.m[1][2] = upN.y; dst.m[2][2] = upN.z;
    ALVector fwd;
    crossProduct(fwd, upN, right);
    dst.m[0][1] = fwd.x; dst.m[1][1] = fwd.y; dst.m[2][1] = fwd.z;
    setTranslationMatrix44(dst, eye);
    inverseMatrix44(dst, dst);
}

// ALMatrix44Imp::Mul44_34 @ 0x289e68 (123 insns): dst(4x4) = A(4x4) * B(3x4),
// B's implicit 4th row = UnitW = [0,0,0,1]. CONFIRMED FMA order (disassembly
// 0x289e68-0x28a03c, polled from dgf) — reproduced EXACTLY (u32-exact):
//   * columns j=0,1,2:  acc = A[i][0]*B[0][j] (vmul seed)
//                       acc += A[i][1]*B[1][j] (vmla)
//                       acc += A[i][2]*B[2][j] (vmla)
//   * column j=3 (last, NON-trivial order):
//                       acc = A[i][1]*B[1][3] (vmul seed, k=1)
//                       acc += A[i][0]*B[0][3] (vmla, k=0)
//                       acc += A[i][3]         (vadd, k=3, B[3][3]=1)
//                       acc += A[i][2]*B[2][3] (vmla, k=2)
// Row-major: A.m[i][j] at r1+4*(i*4+j); B.m[i][j] at r2+4*(i*4+j) (3 rows).
// Aliasing (dst==A): the original copies A to a scratch (sp+8) via Assign44
// (0x28974c) then recomputes; computing into a local temp first is equivalent
// (identical FMA order) and alias-safe.
inline void mulMatrix44_34(ALMatrix44& dst, const ALMatrix44& A, const ALMatrix& B) {
    ALMatrix44 t;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 3; ++j) {
            float acc = A.m[i][0] * B.m[0][j];   // vmul seed (k=0)
            acc = dgf::vmlaf(A.m[i][1], B.m[1][j], acc);  // vmla (k=1)
            acc = dgf::vmlaf(A.m[i][2], B.m[2][j], acc);  // vmla (k=2)
            t.m[i][j] = acc;
        }
        float a3 = A.m[i][1] * B.m[1][3];        // vmul seed (k=1)
        a3 = dgf::vmlaf(A.m[i][0], B.m[0][3], a3);     // vmla (k=0)
        a3 += A.m[i][3];                          // vadd (k=3, B[3][3]=1)
        a3 = dgf::vmlaf(A.m[i][2], B.m[2][3], a3);     // vmla (k=2)
        t.m[i][3] = a3;
    }
    copyMatrix44(dst, t);
}

// ALMatrix44Imp::Transpose @ 0x28b394 (65 insns): dst(4x4) = transpose(src(4x4)).
// dst[i][j] = src[j][i]. Pure element reorder, no FMA. Aliasing (dst==src):
// the original uses a NEON scratch; computing into a local temp is equivalent.
inline void transposeMatrix44(ALMatrix44& dst, const ALMatrix44& src) {
    ALMatrix44 t;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            t.m[i][j] = src.m[j][i];
    copyMatrix44(dst, t);
}

// ALMatrix44Imp::Mul34_34 @ 0x28951c (84 insns): dst(4x4) = A(3x4) * B(3x4),
// affine composition. Rows 0..2 sum over B's 3 rows; row 3 = [0,0,0,1].
// CONFIRMED FMA order (disassembly 0x28951c-0x28965e, same shape as Mul44_34):
//   * columns j=0,1,2: acc = A[i][0]*B[0][j] (vmul); += A[i][1]*B[1][j]; += A[i][2]*B[2][j].
//   * column j=3: acc = A[i][1]*B[1][3] (vmul, k=1); += A[i][0]*B[0][3] (k=0);
//     += A[i][3] (vadd, translation); += A[i][2]*B[2][3] (k=2).
inline void mulMatrix34_34(ALMatrix44& dst, const ALMatrix& A, const ALMatrix& B) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            float acc = A.m[i][0] * B.m[0][j];   // vmul seed (k=0)
            acc = dgf::vmlaf(A.m[i][1], B.m[1][j], acc);  // vmla (k=1)
            acc = dgf::vmlaf(A.m[i][2], B.m[2][j], acc);  // vmla (k=2)
            dst.m[i][j] = acc;
        }
        float a3 = A.m[i][1] * B.m[1][3];        // vmul seed (k=1)
        a3 = dgf::vmlaf(A.m[i][0], B.m[0][3], a3);     // vmla (k=0)
        a3 += A.m[i][3];                          // vadd (translation)
        a3 = dgf::vmlaf(A.m[i][2], B.m[2][3], a3);     // vmla (k=2)
        dst.m[i][3] = a3;
    }
    dst.m[3][0] = 0.0f; dst.m[3][1] = 0.0f; dst.m[3][2] = 0.0f; dst.m[3][3] = 1.0f;
}

// sceVu0MulMatrix (4x4 variant) @ 0x19936c (93 insns): dst(4x4) = a(4x4) * b(4x4).
// CONFIRMED (disassembly 0x19936c-0x1994a0, cross-checked against the clean
// scalar sibling 0x2866f8 below): each element is a k=0..3 chain —
// acc = a[i][0]*b[0][j] (vmul seed), then three vmla FMA accumulations
// (k=1..3) — and all 16 results are computed into NEON registers before any
// store, so dst may alias a or b (WinUpdateView does M1 = M2*M1 with
// dst == b). The original's store-after-compute ordering makes computing
// into a local temp first bit-identical (same FMA order, no alias hazard).
inline void mulMatrix44(ALMatrix44& dst, const ALMatrix44& a, const ALMatrix44& b) {
    ALMatrix44 t;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float acc = a.m[i][0] * b.m[0][j];      // vmul seed (k=0)
            acc = dgf::vmlaf(a.m[i][1], b.m[1][j], acc);  // vmla (k=1)
            acc = dgf::vmlaf(a.m[i][2], b.m[2][j], acc);  // vmla (k=2)
            acc = dgf::vmlaf(a.m[i][3], b.m[3][j], acc);  // vmla (k=3)
            t.m[i][j] = acc;
        }
    copyMatrix44(dst, t);
}

// ── 4x4 rotations (ALMatrix44Imp::*AM + the sceVu0RotMatrix* 4x4 thunks) ──
// CONFIRMED from the ARM NEON disassembly (polled live from dgf): RotXAM @
// 0x28a814, RotYAM @ 0x28a998, RotZAM @ 0x28ab1c. dst = Rot(axis, units) *
// src; each rotated element is exactly one vmul (seed product) then one
// vmla (FMA). sin/cos use the SAME quarter-folded table as the 3x4 AM
// family — the prologue is byte-identical (base 0x73bf78, the same
// quadrant dispatch, cos = the fold of (u + 0x4000)) — so sinUnits/
// cosUnits apply unchanged.
// NOTE: the FMA PAIRING differs from the 3x4 AM siblings (those fuse the
// "second" product; these fuse the "first"). Each element below reproduces
// the exact disassembly pairing, so a last-ULP difference from reusing the
// 3x4 functions is avoided:
//   RotX (rows 0,3 pass through):
//     d.m[1][c] = dgf::vmlaf(s.m[1][c], cs, (-sn) * s.m[2][c])   // 0x28a8b6/c6
//     d.m[2][c] = dgf::vmlaf(s.m[2][c], cs, sn * s.m[1][c])      // 0x28a8f6/06
//   RotY (row 1 passes through):
//     d.m[0][c] = dgf::vmlaf(s.m[0][c], cs, sn * s.m[2][c])      // 0x28aa36/46
//     d.m[2][c] = dgf::vmlaf(s.m[2][c], cs, (-sn) * s.m[0][c])   // 0x28aa7a/8a
//   RotZ (rows 2,3 pass through):
//     d.m[0][c] = dgf::vmlaf(s.m[0][c], cs, (-sn) * s.m[1][c])   // 0x28abb2/c2
//     d.m[1][c] = dgf::vmlaf(s.m[1][c], cs, sn * s.m[0][c])      // 0x28abf2/02
// Aliasing (d==s): the original copies s to stack scratch via Assign44
// (0x28974c) and computes from the copy; capturing the rotated rows into
// locals first is equivalent and alias-safe. The pass-through rows are
// plain copies (the original stores them before the NEON compute; with the
// capture the ordering is immaterial).
inline void sceVu0RotXAM44(ALMatrix44& d, int units, const ALMatrix44& s) {
    const float sn = sinUnits(units);
    const float cs = cosUnits(units);
    const float s1[4] = {s.m[1][0], s.m[1][1], s.m[1][2], s.m[1][3]};
    const float s2[4] = {s.m[2][0], s.m[2][1], s.m[2][2], s.m[2][3]};
    for (int c = 0; c < 4; ++c) {
        d.m[1][c] = dgf::vmlaf(s1[c], cs, (-sn) * s2[c]);
        d.m[2][c] = dgf::vmlaf(s2[c], cs, sn * s1[c]);
    }
    for (int c = 0; c < 4; ++c) {
        d.m[0][c] = s.m[0][c];
        d.m[3][c] = s.m[3][c];
    }
}

// ALMatrix44Imp::RotYAM 0x28a998: dst = RotY(units) * src.
inline void sceVu0RotYAM44(ALMatrix44& d, int units, const ALMatrix44& s) {
    const float sn = sinUnits(units);
    const float cs = cosUnits(units);
    const float s0[4] = {s.m[0][0], s.m[0][1], s.m[0][2], s.m[0][3]};
    const float s2[4] = {s.m[2][0], s.m[2][1], s.m[2][2], s.m[2][3]};
    for (int c = 0; c < 4; ++c) {
        d.m[0][c] = dgf::vmlaf(s0[c], cs, sn * s2[c]);
        d.m[2][c] = dgf::vmlaf(s2[c], cs, (-sn) * s0[c]);
    }
    for (int c = 0; c < 4; ++c) {
        d.m[1][c] = s.m[1][c];
        d.m[3][c] = s.m[3][c];
    }
}

// ALMatrix44Imp::RotZAM 0x28ab1c: dst = RotZ(units) * src.
inline void sceVu0RotZAM44(ALMatrix44& d, int units, const ALMatrix44& s) {
    const float sn = sinUnits(units);
    const float cs = cosUnits(units);
    const float s0[4] = {s.m[0][0], s.m[0][1], s.m[0][2], s.m[0][3]};
    const float s1[4] = {s.m[1][0], s.m[1][1], s.m[1][2], s.m[1][3]};
    for (int c = 0; c < 4; ++c) {
        d.m[0][c] = dgf::vmlaf(s0[c], cs, (-sn) * s1[c]);
        d.m[1][c] = dgf::vmlaf(s1[c], cs, sn * s0[c]);
    }
    for (int c = 0; c < 4; ++c) {
        d.m[2][c] = s.m[2][c];
        d.m[3][c] = s.m[3][c];
    }
}

// sceVu0RotMatrixX (4x4 variant) @ 0x1994e4, sceVu0RotMatrixY (4x4 variant)
// @ 0x199544, sceVu0RotMatrixZ (4x4 variant) @ 0x1995a4: rad -> units via
// the identical 6-op conversion as the 3x4 thunks (radiansToUnits above),
// then the matching ALMatrix44Imp::*AM. CONFIRMED (live disassembly of all
// three: same vmul K / ±0.5 / vcvt.s32.f32 body, K = 0x4622F983, tail
// calling 0x28a814 / 0x28a998 / 0x28ab1c respectively).
inline void sceVu0RotMatrixX44(float rad, ALMatrix44& d, const ALMatrix44& s) {
    sceVu0RotXAM44(d, radiansToUnits(rad), s);
}
inline void sceVu0RotMatrixY44(float rad, ALMatrix44& d, const ALMatrix44& s) {
    sceVu0RotYAM44(d, radiansToUnits(rad), s);
}
inline void sceVu0RotMatrixZ44(float rad, ALMatrix44& d, const ALMatrix44& s) {
    sceVu0RotZAM44(d, radiansToUnits(rad), s);
}

// ttViewScreenMatrix thunk @ 0x1994ac -> ALMatrixImp::Mul44_44 @ 0x2866f8
// (91 insns): dst(3x4, 12 floats) = the top 3 rows of a(4x4) * b(4x4).
// CONFIRMED (live disassembly 0x2866f8-0x286860, clean scalar VFP labels):
// only rows i=0..2 are computed (a's row 3 is never read); each element:
//   acc = a[i][0]*b[0][j] (vmul seed, k=0); then vmla k=1, k=2, k=3 —
// uniform k=0..3 order for every column (unlike the Mul44_34 / Mul34_34
// family, whose column 3 has a special k order). All of a/b is read before
// any store, so direct stores are safe. WinUpdateView uses this for the
// global 3x4 clip matrix (the ttViewScreenMatrix block, 00196624-00196630).
inline void mulMatrix34of44(ALMatrix& dst, const ALMatrix44& a, const ALMatrix44& b) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) {
            float acc = a.m[i][0] * b.m[0][j];      // vmul seed (k=0)
            acc = dgf::vmlaf(a.m[i][1], b.m[1][j], acc);  // vmla (k=1)
            acc = dgf::vmlaf(a.m[i][2], b.m[2][j], acc);  // vmla (k=2)
            acc = dgf::vmlaf(a.m[i][3], b.m[3][j], acc);  // vmla (k=3)
            dst.m[i][j] = acc;
        }
}

// ALMatrix33Imp::Assign34 @ 0x28d508 (20 insns): out(9 floats, 3x3 row-major) =
// top-left 3x3 of src(3x4) (drops the 4th column / translation). Pure copy, no FMA.
inline void assignMatrix33_34(float out[9], const ALMatrix& src) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out[i * 3 + j] = src.m[i][j];
}

// ALMatrix44Imp::Assign34 @ 0x2896ec (32 insns): convert a 3x4 matrix (12
// floats) to a 4x4 matrix (16 floats). Copies the 3x4 to the top 3 rows of the
// 4x4 (dst rows 0..2 = src rows 0..2); sets the 4th row to the affine
// identity [0,0,0,1]: dst.m[3][0]=dst.m[3][1]=dst.m[3][2]=0, dst.m[3][3]=1.0f.
// Pure copy, no FMA. (Distinct from assignMatrix33_34 @ 0x28d508, which drops
// the 4th column into a 3x3.) The 12 source words are snapshotted into locals
// before any store (matches the disasm, which issues all 12 ldr's before any
// str — byte-equivalent for overlapping buffers).
inline void assignMatrix44_34(ALMatrix44& dst, const ALMatrix& src) {
    const float s0  = src.m[0][0], s1  = src.m[0][1], s2  = src.m[0][2], s3  = src.m[0][3];
    const float s4  = src.m[1][0], s5  = src.m[1][1], s6  = src.m[1][2], s7  = src.m[1][3];
    const float s8  = src.m[2][0], s9  = src.m[2][1], s10 = src.m[2][2], s11 = src.m[2][3];
    dst.m[0][0] = s0;  dst.m[0][1] = s1;  dst.m[0][2] = s2;  dst.m[0][3] = s3;
    dst.m[1][0] = s4;  dst.m[1][1] = s5;  dst.m[1][2] = s6;  dst.m[1][3] = s7;
    dst.m[2][0] = s8;  dst.m[2][1] = s9;  dst.m[2][2] = s10; dst.m[2][3] = s11;
    dst.m[3][0] = 0.0f;
    dst.m[3][1] = 0.0f;
    dst.m[3][2] = 0.0f;
    dst.m[3][3] = 1.0f;
}

// ALMatrix33Imp::Transpose @ 0x28e2cc (39 insns): dst(3x3, 9 floats) =
// transpose(src(3x3, 9 floats)). dst[i][j] = src[j][i]. Pure reorder, no FMA.
// Aliasing handled via a local temp (equivalent to the original's scratch).
inline void transposeMatrix33(float dst[9], const float src[9]) {
    float t[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            t[i * 3 + j] = src[j * 3 + i];
    for (int k = 0; k < 9; ++k)
        dst[k] = t[k];
}
// ── L4-emitter ops (ZVectorToMatrix / Decompose / Quat::Assign / IsEquals) ──
// The ops the game-scene emitters (trRilRend*/BgRend/TdbRend*/PdbRend*) call to
// build a model's orientation + scale + base transform. Ported verbatim from
// the decompiles (addresses below).

// ALQuat: 4 single-precision floats {x, y, z, w}. 16 bytes.
struct ALQuat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};
static_assert(sizeof(ALQuat) == 16, "ALQuat is 4 floats (16 bytes)");

// ALVector::One — the static (1,1,1) used by ALVectorImp::IsEquals callers.
inline const ALVector& vectorOne() {
    static const ALVector one{1.0f, 1.0f, 1.0f};
    return one;
}

// ALMatrixImp::GetScaling 0x288ba8: QR scale extraction from the matrix's
// column basis, with a handedness correction. CONFIRMED op-for-op from the
// disassembly:
//   c0, c1, c2 = copies of the three columns
//   v.x = NormalizeLength(c0, c0)          // 0x281f28: c0 <- c0/|c0| in place
//   c1 -= c0 * Dot(c0, c1)                 // Scaling 0x281f70 + Sub 0x281d20
//   v.y = NormalizeLength(c1, c1)
//   c2 -= c1 * Dot(c1, c2)
//   c2 -= c0 * Dot(c0, c2)                 // re-orthogonalize against c0
//   v.z = NormalizeLength(c2, c2)
//   if (Dot(c0, Cross(c1, c2)) < 0) v = v * -1.0f   // Scaling2 0x281f98
// The scale is the QR diagonal, NOT the raw column lengths: for a
// non-orthogonal basis the y/z components differ, and a left-handed basis
// (negative determinant) negates every component.
inline void getScaling(ALVector& v, const ALMatrix& m) {
    ALVector c0{m.m[0][0], m.m[1][0], m.m[2][0]};
    ALVector c1{m.m[0][1], m.m[1][1], m.m[2][1]};
    ALVector c2{m.m[0][2], m.m[1][2], m.m[2][2]};
    ALVector tmp{};
    v.x = normalizeLength(c0, c0);
    const float t1 = sceVu0InnerProduct(c0, c1);
    sceVu0ScaleVector(tmp, c0, t1);
    sceVu0SubVector(c1, c1, tmp);
    v.y = normalizeLength(c1, c1);
    const float t2 = sceVu0InnerProduct(c1, c2);
    sceVu0ScaleVector(tmp, c1, t2);
    sceVu0SubVector(c2, c2, tmp);
    const float t3 = sceVu0InnerProduct(c0, c2);
    sceVu0ScaleVector(tmp, c0, t3);
    sceVu0SubVector(c2, c2, tmp);
    v.z = normalizeLength(c2, c2);
    crossProduct(tmp, c1, c2);
    if (sceVu0InnerProduct(c0, tmp) < 0.0f) {
        v.x = v.x * -1.0f;
        v.y = v.y * -1.0f;
        v.z = v.z * -1.0f;
    }
}

// ALMatrixImp::Decompose 0x288c74: scale = GetScaling (the QR diagonal with
// the handedness sign); out = in with each column multiplied by the
// reciprocal of its scale; the translation column is zeroed. CONFIRMED from
// the disassembly: the X reciprocal is computed BEFORE the zero-replacement
// — (scale.x == 0) ? 1e-07 : (1.0/scale.x) — a true vdiv (one rounding),
// then each X column element is a plain vmul by it (Scaling2 0x281f98). Any
// zero scale component is replaced by the literal 1e-07 (0x33d6bf95) in
// place (x first, then y, z); the Y/Z reciprocals (1.0/scale.y,
// 1.0/scale.z) use the effective (replaced) scale, same form.
inline void matrixDecompose(ALVector& scale, ALMatrix& out, const ALMatrix& in) {
    getScaling(scale, in);
    const float sx = scale.x;
    float invX;
    if (sx == 0.0f) { scale.x = 1e-07f; invX = 1e-07f; }
    else { invX = 1.0f / sx; }
    if (scale.y == 0.0f) scale.y = 1e-07f;
    if (scale.z == 0.0f) scale.z = 1e-07f;
    const float invY = 1.0f / scale.y;
    const float invZ = 1.0f / scale.z;
    out.m[0][0] = in.m[0][0] * invX;  out.m[1][0] = in.m[1][0] * invX;  out.m[2][0] = in.m[2][0] * invX;
    out.m[0][1] = in.m[0][1] * invY;  out.m[1][1] = in.m[1][1] * invY;  out.m[2][1] = in.m[2][1] * invY;
    out.m[0][2] = in.m[0][2] * invZ;  out.m[1][2] = in.m[1][2] * invZ;  out.m[2][2] = in.m[2][2] * invZ;
    out.m[0][3] = 0.0f; out.m[1][3] = 0.0f; out.m[2][3] = 0.0f;
}

// ZVectorToMatrix 0x199804 (synchronous, 3x3; called by WinSetViewXYZ
// 0x196724 and the GameViewProc view path). Build the look-along-Z rotation
// in `out`. Column 2 = normalize(z); column 0 = normalize(crossProduct(z,
// (0,-1,0))); column 1 = crossProduct(column2, column0). Verified against
// the 0x199804 disassembly: col2 stored from the normalized scratch; col0
// from ALVectorImp::Cross 0x281d88 (a=raw z, b=(0,-1,0)) then normalized;
// col1 from Cross(a=col2, b=col0) — all 9 stores in that order. The
// original's leading matrix self-copy (0x287864) is dead (every element is
// overwritten); the port substitutes sceVu0UnitMatrix.
// Variants: 0x199914 = the 4x4 (ALMatrix44) overload used by the GameViewProc
// matrix path; 0x1999b0 = async ZVectorToMatrix_start (its _wait 0x199a64 is
// just an Assign34 copy of the work buffer) used by the rail emitters.
inline void zVectorToMatrix(const ALVector& z, ALMatrix& out) {
    sceVu0UnitMatrix(out);
    ALVector zn;
    sceVu0Normalize(zn, z);               // column 2
    out.m[0][2] = zn.x; out.m[1][2] = zn.y; out.m[2][2] = zn.z;
    const ALVector ref{0.0f, -1.0f, 0.0f};
    ALVector x;
    crossProduct(x, z, ref);              // column 0 = z x (0,-1,0)
    sceVu0Normalize(x, x);
    out.m[0][0] = x.x; out.m[1][0] = x.y; out.m[2][0] = x.z;
    ALVector y;
    crossProduct(y, zn, x);               // column 1 = column2 x column0
    out.m[0][1] = y.x; out.m[1][1] = y.y; out.m[2][1] = y.z;
}

// ZVectorToMatrix 0x199914 (4x4 overload, ALMatrix44; the GameViewProc matrix
// path). Same algorithm and store set as the 3x4 version above —
// col2 = normalize(z) (0x281e78), col0 = normalize(crossProduct(z, (0,-1,0)))
// (0x281d88 with a = RAW z, b = (0,-1,0), then 0x281e78 in place),
// col1 = crossProduct(col2, col0) (0x281d88) — but the seed is the stored
// ALMatrix44::UnitMatrix (pointer at 0x7337a4 -> object at 0x733764, written
// once by the static init 0x18d364; byte-verified 4x4 identity, so unitMatrix44
// substitutes exactly), and only the 3x3 rotation block is overwritten: the
// 4th row (0,0,0,1) and the 4th column (0,0,0,0) survive from the seed.
// The two ALVector::GetTemp (0x280370) scratch fetches become locals.
inline void zVectorToMatrix44(const ALVector& z, ALMatrix44& out) {
    out = unitMatrix44();
    ALVector zn;
    sceVu0Normalize(zn, z);               // column 2
    out.m[0][2] = zn.x; out.m[1][2] = zn.y; out.m[2][2] = zn.z;
    const ALVector ref{0.0f, -1.0f, 0.0f};
    ALVector x;
    crossProduct(x, z, ref);              // column 0 = z x (0,-1,0)
    sceVu0Normalize(x, x);
    out.m[0][0] = x.x; out.m[1][0] = x.y; out.m[2][0] = x.z;
    ALVector y;
    crossProduct(y, zn, x);               // column 1 = column2 x column0
    out.m[0][1] = y.x; out.m[1][1] = y.y; out.m[2][1] = y.z;
}

// ALQuatImp::Assign 0x29704c: rotation matrix -> quaternion (Shepperd's 4-branch
// method). Ported verbatim — the branch selection (max-diagonal, with the
// decompile's exact tie-break) and every sqrt argument order are reproduced.
inline void quatAssign(ALQuat& q, const ALMatrix& m) {
    const float m00 = m.m[0][0], m01 = m.m[0][1], m02 = m.m[0][2];
    const float m10 = m.m[1][0], m11 = m.m[1][1], m12 = m.m[1][2];
    const float m20 = m.m[2][0], m21 = m.m[2][1], m22 = m.m[2][2];
    const float trace = m11 + m00 + m22;
    if (0.0f <= trace) {
        const float s = std::sqrt(trace + 1.0f);
        const float inv = 0.5f / s;
        q.w = s * 0.5f;
        q.x = inv * (m21 - m12);
        q.y = inv * (m02 - m20);
        q.z = inv * (m10 - m01);
        return;
    }
    float maxDiag = m00;
    if (m00 <= m11) maxDiag = m11;
    if (maxDiag < m22) maxDiag = m22;
    if (m00 != maxDiag) {
        if (m11 != maxDiag) {
            // m22 largest.
            const float s = std::sqrt((m22 + 1.0f) - (m11 + m00));
            const float inv = 0.5f / s;
            q.z = s * 0.5f;
            q.x = inv * (m02 + m20);
            q.y = inv * (m21 + m12);
            q.w = inv * (m10 - m01);
        } else {
            // m11 largest.
            const float s = std::sqrt(m11 + (1.0f - (m00 + m22)));
            const float inv = 0.5f / s;
            q.y = s * 0.5f;
            q.z = inv * (m21 + m12);
            q.x = inv * (m10 + m01);
            q.w = inv * (m02 - m20);
        }
    } else {
        // m00 largest.
        const float s = std::sqrt(m00 + (1.0f - (m22 + m11)));
        const float inv = 0.5f / s;
        q.x = s * 0.5f;
        q.y = inv * (m10 + m01);
        q.z = inv * (m02 + m20);
        q.w = inv * (m21 - m12);
    }
}

// ALQuatImp::AssignEulerZXY 0x2964b4: Euler (x, y, z) -> quaternion.
// The components are int32 TABLE-UNIT INDICES (0x10000 = 2*pi), not radians:
// the producer (BgRend @ 0x1a53b4) rounds rad*65536/(2*pi) to int32
// (vmul/vsub-vadd +/-0.5/vcvt.s32.f32 — radiansToUnits) and stores the int32
// BITS into the float component (vstr.32 of the vcvt result). The original
// recovers the HALF-index from those bits (the subnormal-mantissa trick):
//   r2 = bits + (bits lsr 31)          ; +1 when the index is negative
//   u  = (r2 lsr 1) & 0xffff           ; = (N/2) mod 0x10000 for |N| < 65536
// (positive N: bits = N itself as a subnormal, u = N>>1; negative N: the
// +1 makes the two's-complement magnitude appear, u = -N/2 mod 0x10000,
// with the original's one-ulp odd-N asymmetry — the same bit ops reproduce
// it exactly). sin/cos of each half-index come from the quarter-folded
// ALSinTable (sinUnits/cosUnits above), and the raw ARM multiply chain
// (0x2965b6..0x2965f2: vmul/vmla/vnmls, no FMA on this path) gives, with
// s_i/c_i the sin/cos of component i's half-index:
//   q.x = (c2*s0)*c1 + (s2*c0)*s1
//   q.y = (c2*c0)*s1 - (s2*s0)*c1      ; VNMLS = product-minus-accumulator
//   q.z = (s2*c0)*c1 - (c2*s0)*s1
//   q.w = (c2*c0)*c1 + (s2*s0)*s1
// Each line is the original's exact rounding order (one multiply per
// vmul/vmla step). For a pure-Y input (0, N, 0) this reduces to
// (0, sin(N/2), 0, cos(N/2)) — the standard Y-rotation quaternion.
inline int eulerHalfIndex(int32_t n) {
    const uint32_t b = static_cast<uint32_t>(n);
    return static_cast<int>(((b + (b >> 31)) >> 1) & 0xffffu);
}

inline void quatAssignEulerZXY(ALQuat& q, int32_t ex, int32_t ey, int32_t ez) {
    const int u0 = eulerHalfIndex(ex), u1 = eulerHalfIndex(ey), u2 = eulerHalfIndex(ez);
    const float s0 = sinUnits(u0), c0 = cosUnits(u0);
    const float s1 = sinUnits(u1), c1 = cosUnits(u1);
    const float s2 = sinUnits(u2), c2 = cosUnits(u2);
    q.x = (c2 * s0) * c1 + (s2 * c0) * s1;
    q.y = (c2 * c0) * s1 - (s2 * s0) * c1;
    q.z = (s2 * c0) * c1 - (c2 * s0) * s1;
    q.w = (c2 * c0) * c1 + (s2 * s0) * s1;
}

// ALVectorImp::IsEquals 0x281cc8: |a-b| <= eps for all three components.
// CONFIRMED (decompile + disassembly): per component, in the order x, y, z,
// d = |a.c - b.c| (a single vsub then vabs — no re-rounding beyond the
// subtraction itself), compared GE against eps; the "ite" blocks early-exit
// on the first failure, so the check short-circuits left to right. NaN
// fails the comparison (GE false), as the C++ form does.
inline bool vectorIsEquals(const ALVector& a, const ALVector& b, float eps) {
    return std::fabs(a.x - b.x) <= eps &&
           std::fabs(a.y - b.y) <= eps &&
           std::fabs(a.z - b.z) <= eps;
}

// ALVectorImp::Assign 0x281c3c (2-arg, ALVector -> ALVector): out = in, a plain
// 3-float copy. The original stores in the order y, x, z (disassembly) but the
// components are independent, so the result is byte-identical to x,y,z. This is
// the consumer's seamVecAssign (object_exec.h:169/286).
inline void vectorAssign(ALVector& out, const ALVector& in) {
    out.x = in.x;
    out.y = in.y;
    out.z = in.z;
}

// ALVectorImp::IsEquals 0x281c88 (2-arg overload): (a.x==b.x) && (a.y==b.y) &&
// (a.z==b.z). STRICT per-component float equality — VFP vcmp.f32 sets the Z
// flag on exact equality (no epsilon, unlike the 3-arg @0x281cc8 above); the
// "ite" blocks short-circuit left to right. NaN fails (NaN != NaN) and -0.0==0.0
// holds, matching the C++ == form. This is the consumer's seamVecIsEquals
// (object_exec.h:170/281 — the scale==g_one check).
inline bool vectorIsEqualsExact(const ALVector& a, const ALVector& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// ── Projection / screen-space (ALVector4Imp + sceVu0ViewScreenMatrix /
//    sceVu0RotTransPers) ────────────────────────────────────────────────────
// Spec: local:/research/R-l0missing_spec.md (complete, op-ordered, verified
// 2026-08-22 against the binary symbol table + Ghidra).

// ALVector4Imp::Assign @ 0x282568 (size 0x1a): out = {in.x, in.y, in.z, 1.0f}.
// The w component is the literal 0x3F800000.
inline void vector4Assign(ALVector4& out, const ALVector& in) {
    out.v[0] = in.x;
    out.v[1] = in.y;
    out.v[2] = in.z;
    out.v[3] = 1.0f;   // 0x3F800000
}

// ALVector4Imp::Transform4_44 @ 0x2815fc (size 0xa2): out = M * in (row-major
// 4x4, column-vector convention). Per output component i (row i of M) the
// exact op order is: one plain multiply (vmul, 1 rounding) seeded by lane 0,
// then three CHAINED multiply-adds (vmla.f32 -> dgf::vmlaf, 2 roundings each; "fused" until 2026-11-11, see vmla.h) in
// input-lane order j = 1..3:
//   acc = in[0] * m[4i+0];  acc = dgf::vmlaf(in[1], m[4i+1], acc);
//   acc = dgf::vmlaf(in[2], m[4i+2], acc);  acc = dgf::vmlaf(in[3], m[4i+3], acc);
inline void vector4Transform44(ALVector4& out, const ALVector4& in,
                               const ALMatrix44& m) {
    for (int i = 0; i < 4; ++i) {
        float acc = in.v[0] * m.m[i][0];
        acc = dgf::vmlaf(in.v[1], m.m[i][1], acc);
        acc = dgf::vmlaf(in.v[2], m.m[i][2], acc);
        acc = dgf::vmlaf(in.v[3], m.m[i][3], acc);
        out.v[i] = acc;
    }
}

// ALVector4Imp::Scaling2 @ 0x28183c (size 0x12): ALL FOUR components
// v[i] = v[i] * s, plain multiply, one independent rounding per lane (the "2"
// in the name is a lie; it scales xyzw).
inline void vector4Scaling2(ALVector4& v, float s) {
    for (int i = 0; i < 4; ++i) v.v[i] = v.v[i] * s;
}

// ── ApplyLight math (0x3863e4) ──────────────────────────────────────────────
// The light-direction pipeline dir = -normalize(transform(dir, M with the
// translation cleared)) and the four ALImp ops it calls. FMA / vdiv op orders
// verified against raw ARM (Ghidra dgf, 2026-08-22).

// ALMatrixImp::ClearTranslation @ 0x287fbc: zero the 3 translation floats
// (column 3 of the 3x4 matrix; offsets 0xc, 0x1c, 0x2c).
inline void clearTranslation(ALMatrix& m) {
    m.m[0][3] = 0.0f;
    m.m[1][3] = 0.0f;
    m.m[2][3] = 0.0f;
}

// ALVector4Imp::Transform (3x4) @ 0x281470: out = M * in for i = 0..2 (row-major
// 3x4, column-vector); out[3] is left UNCHANGED. Per row i the exact op order is
// one plain multiply (vmul) seeded by lane 0, then three FMA (vmla) in input-lane
// order j = 1..3:
//   acc = in[0]*m[i][0];  acc = dgf::vmlaf(in[1], m[i][1], acc);
//   acc = dgf::vmlaf(in[2], m[i][2], acc);  acc = dgf::vmlaf(in[3], m[i][3], acc);
// All inputs are read before any output write, so in == out is safe.
inline void vector4Transform34(ALVector4& out, const ALMatrix& m) {
    const float x0 = out.v[0], x1 = out.v[1], x2 = out.v[2], x3 = out.v[3];
    for (int i = 0; i < 3; ++i) {
        float acc = x0 * m.m[i][0];
        acc = dgf::vmlaf(x1, m.m[i][1], acc);
        acc = dgf::vmlaf(x2, m.m[i][2], acc);
        acc = dgf::vmlaf(x3, m.m[i][3], acc);
        out.v[i] = acc;
    }
    // out.v[3] unchanged
}

// ALVector4Imp::Normalize (4-float) @ 0x281910: len = sqrt(x^2+y^2+z^2+w^2) with
// the exact FMA seed order z^2 (vmul) then y^2, w^2, x^2 (vmla); if len != 0,
// out[i] = (1/len)*in[i] via ONE vdiv (1.0/len) then 4 plain multiplies; if
// len == 0, out is left UNCHANGED.
inline void vector4Normalize(ALVector4& out, const ALVector4& in) {
    const float x = in.v[0], y = in.v[1], z = in.v[2], w = in.v[3];
    float t = z * z;
    t = dgf::vmlaf(y, y, t);
    t = dgf::vmlaf(w, w, t);
    t = dgf::vmlaf(x, x, t);
    t = sqrtf(t);
    if (t != 0.0f) {
        const float inv = 1.0f / t;
        out.v[0] = inv * x;
        out.v[1] = inv * y;
        out.v[2] = inv * z;
        out.v[3] = inv * w;
    }
}

// ALVectorImp::Assign (ALVector4 -> ALVector): copy the first 3 floats (no w).
inline void vectorAssign4(ALVector& out, const ALVector4& in) {
    out.x = in.v[0];
    out.y = in.v[1];
    out.z = in.v[2];
}

// vcvt.s32.f32 (FCVTZS) — ARM ARM DDI 0406 §F.5.2.1: in-range values convert
// rounding toward zero; NaN -> 0; overflow saturates to [INT32_MIN,
// INT32_MAX]. A plain C++ static_cast<int32_t>(f) is trunc-toward-zero only
// for in-range values and implementation-defined otherwise, so the
// architectural edges are spelled out. (The original emits vcvt.s32.f32 at
// 0x1997b0/0x1997b4/0x1997b8.)
inline int32_t fvcvtzs(float f) {
    if (std::isnan(f)) return 0;
    if (f >= 2147483648.0f) return INT32_MAX;   // >= 2^31: saturate 0x7FFFFFFF
    if (f <= -2147483648.0f) return INT32_MIN;  // <= -2^31: fit/saturate
    return static_cast<int32_t>(f);             // in-range: trunc toward zero
}

// sceVu0ViewScreenMatrix @ 0x199758, size 0x2: the entire function is a single
// `bx lr` — a linked-in no-op stub. It writes nothing to *out and reads no
// argument. Signature verified 2026-08-22 (binary symbol table + Ghidra):
// mangled `_Z22sceVu0ViewScreenMatrixP8ALMatrixfffffffff` = ALMatrix* + 9 x
// float, 10 parameters total. No callers exist in this binary (whole-binary
// caller scan), so the parameter names are unrecoverable — only the shape is
// binding.
inline void sceVu0ViewScreenMatrix(ALMatrix* out, float f0, float f1, float f2,
                                   float f3, float f4, float f5, float f6,
                                   float f7, float f8) {
    (void)out; (void)f0; (void)f1; (void)f2; (void)f3; (void)f4;
    (void)f5; (void)f6; (void)f7; (void)f8;
}

// sceVu0RotTransPers @ 0x199774, size 0x86 (complete, 45 Thumb insns):
// transform v with the 4x4 m, optionally perspective-divide by w, and write
// fixed-point screen ints. Exact op order (two 16-byte locals t1, t2):
//   t1 = Assign(v);                    // bl 0x282568
//   t2 = Transform4_44(t1, m);         // bl 0x2815fc
//   if (t2.w != 0.0f) {                // vcmp.f32 s15,#0; vmrs; bne
//       inv_w = 1.0f / t2.w;           // vdiv.f32 — single-rounded divide
//       Scaling2(t2, inv_w);           // bl 0x28183c — plain mul, 4 lanes
//   }
//   if (mode == 0) {                   // cbz r5
//       out[3] = 16;                   // stored BEFORE the multiplies
//       out[0] = FCVTZS(t2.x * 16.0f); // vmul (1 rounding) then vcvt.s32.f32
//       out[1] = FCVTZS(t2.y * 16.0f);
//       out[2] = FCVTZS(t2.z * 16.0f);
//   } else {
//       out[3] = 1;
//       out[0] = FCVTZS(t2.x);
//       out[1] = FCVTZS(t2.y);
//       out[2] = FCVTZS(t2.z);
//   }
// Semantics that must survive: NaN w takes the DIVIDE path (ARM vcmp on an
// unordered operand sets Z=0 -> bne taken; IEEE NaN != 0.0f is true); inv_w
// is ONE rounded divide shared by all four lanes (not 4 per-lane divides); w
// is NOT re-normalized to 1.0; the mode-0 multiply by 16.0f (0x41800000) is a
// plain multiply before the integer conversion. Return value: no caller
// contract on r0 — port as void.
inline void sceVu0RotTransPers(int* out, ALMatrix44* m, ALVector* v, int mode) {
    ALVector4 t1, t2;
    vector4Assign(t1, *v);
    vector4Transform44(t2, t1, *m);
    if (t2.v[3] != 0.0f) {
        const float inv_w = 1.0f / t2.v[3];
        vector4Scaling2(t2, inv_w);
    }
    if (mode == 0) {
        out[3] = 16;
        out[0] = fvcvtzs(t2.v[0] * 16.0f);   // 16.0f = 0x41800000
        out[1] = fvcvtzs(t2.v[1] * 16.0f);
        out[2] = fvcvtzs(t2.v[2] * 16.0f);
    } else {
        out[3] = 1;
        out[0] = fvcvtzs(t2.v[0]);
        out[1] = fvcvtzs(t2.v[1]);
        out[2] = fvcvtzs(t2.v[2]);
    }
}
//  * Rotations (sceVu0Rot*AM, sceVu0RotMatrix*) — PORTED above; CONFIRMED
//    2026-08-22 from the ARM NEON disassembly of all three primitives
//    (RotXAM/RotYAM/RotZAM) and all four sceVu0RotMatrix* thunks: each
//    rotated element is exactly one vmul (seed product) then one vmla (FMA),
//    operand order as ported; the quarter-fold sin/cos dispatch (all four
//    quadrants, both sin(u) and cos(u) = sin-fold of u+0x4000) is identical
//    in all three; radiansToUnits reproduces the exact thunk conversion
//    (vmul with K = 0x4622F983, sign-directed 0.5f add, vcvt.s32.f32
//    trunc-toward-zero with saturation, NaN -> 0).
//    REMAINING residual: last-ULP of the ARM libm sinf vs host sinf in the
//    runtime-generated ALSinTable values (.bss, no static ground truth) —
//    the pinned-input rig is the arbiter.
//
// Resolved 2026-08-22 (disassembly-confirmed): ALVectorImp::Dot 0x281e14
// Resolved 2026-08-22 (disassembly-confirmed): NormalizeLength 0x281f28,
// Scaling 0x281f70, Scaling2 0x281f98, Sub 0x281d20, GetScaling 0x288ba8
// (QR diagonal + handedness sign), Decompose 0x288c74 (1e-07 literal for
// zero scales, reciprocal-multiply column scaling), IsEquals 0x281cc8.

}  // namespace gfx
}  // namespace dgf
