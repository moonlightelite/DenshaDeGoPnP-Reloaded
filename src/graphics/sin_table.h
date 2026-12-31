// src/graphics/sin_table.h — L0 sine table of the byte-exact graphics port.
//
// The original's `ALSinTable` is a global in `.bss` at 0x73bf78 (zero-init,
// filled at runtime). GENERATOR CONFIRMED: `ALMathInit()` @ 0x308568 fills
//   table[i] = sinf((float)i * kStep)   for i in 0..0x3fff,
// where kStep = bits 0x38c90fdb (the float closest to 2*pi/65536 = pi/32768)
// and the table is a QUARTER table: 0x4000 (16384) entries, 0x73bf78..0x74bf78
// (table[0]=0, table[0x3fff]=sin(90deg-eps)=1). (Found via the sinf callers;
// `_GLOBAL__sub_I_ALSinTable` @ 0x18f20c is a mislabelled string-allocator ctor
// and `Vu0Sin` @ 0x1a29bc is a thunk — neither is the generator.)
//
// LOOKUP CONFIRMED from the ARM NEON disassembly of all three rotation
// primitives (RotXAM @ 0x286e1c, RotYAM @ 0x286fc4, RotZAM @ 0x287150 —
// identical quadrant-dispatch prologue in each):
//   u  = units & 0xffff          (0x10000 = 2*pi, quarter = 0x4000)
//   q  = u >> 14
//   q==0:  Q[u]
//   q==1:  Q[0x8000 - u]
//   q==2: -Q[u - 0x8000]
//   q==3: -Q[0x10000 - u]
//   cos(u) = the same fold on (u + 0x4000) & 0xffff — the disassembly adds
//   0x4000, re-masks (uxth), and re-dispatches on the folded quadrant.
// The port stores the same quarter table (same 16384 sinf values, kStep
// bit-identical to the original) and replicates the fold EXACTLY, so a host
// lookup is bit-identical to the original's folded quarter lookup. (A naive
// full-table sinf(u*kStep) is NOT equivalent: sinf of different arguments
// disagrees in the last ULP for general u.)
//
// RESIDUAL (unfixable on host): the ARM `sinf` vs host libm `sinf` may
// disagree in the last ULP for some table entries. The pinned-input rig
// (docs/GFX_PORT_PLAN.md §5) is the arbiter; this is the only remaining
// L0 sine-table uncertainty.

#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

namespace dgf {
namespace gfx {

// Quarter sine table: Q[i] = sinf(i * kStep), i in [0, 0x4000] (inclusive —
// the extra 0x4000 entry is sin(pi/2) = 1, required because the confirmed
// fold reads Q[0x4000] at the 90-degree boundary: sin(0x4000) via q==1 ->
// Q[0x8000 - 0x4000], and cos(0x8000) via q==3 -> -Q[0x10000 - 0xC000]).
// Filled once on first use (magic static); recipe byte-identical to
// ALMathInit @ 0x308568 (0x4001 values, kStep bit-identical to the original).
inline const float* SinQuarterTable() {
    struct Table {
        float v[0x4001];
        Table() {
            float kStep;
            const uint32_t bits = 0x38C90FDBu;  // == 2*pi/65536, nearest float
            std::memcpy(&kStep, &bits, sizeof(kStep));
            for (int i = 0; i <= 0x4000; ++i) v[i] = std::sinf(i * kStep);
        }
    };
    static const Table t;
    return t.v;
}

// sin of an angle in table units (0..0x10000 = 0..2*pi). CONFIRMED quarter
// fold (see header): per-quadrant index + sign over the quarter table.
inline float sinUnits(int u) {
    const float* q = SinQuarterTable();
    u &= 0xffff;
    switch (u >> 14) {
        case 1:  return q[0x8000 - u];
        case 2:  return -q[u - 0x8000];
        case 3:  return -q[0x10000 - u];
        default: return q[u];
    }
}

// cos of an angle in table units; the original computes cos(u) as the folded
// sin of (u + 0x4000) (0x4000 = one quarter = pi/2 in units).
inline float cosUnits(int u) { return sinUnits(u + 0x4000); }

// Convert a radian angle to table units.
// CONFIRMED from the sceVu0RotMatrix* thunks (X @ 0x1994b4, Y @ 0x199514,
// Z @ 0x199574, combined @ 0x1995d4 — an identical 6-op conversion body in
// each; K literal = 0x4622F983 at 0x1994e0/0x199540/0x1995a0/0x199674, the
// float32 nearest to 65536/(2*pi), exactly what the compile-time constant
// below compiles to):
//   t = rad * K                     vmul.f32 (one rounding)
//   u = (t < 0, vcmpe.f32 #0 MI) ? t - 0.5f : t + 0.5f   vsub/vadd.f32
//   i = vcvt.s32.f32(u)             trunc toward zero, saturate, NaN -> 0
// The port reproduces that sequence op-for-op. For every reachable product
// |t| < 2^24 (i.e. |rad| < ~1609 rad, far beyond any game angle) the
// result is empirically identical to std::lroundf — exhaustively verified,
// no branching round-trip vector exists in that range; the exact sequence
// still matters for the unreachable tail: lroundf(±inf) followed by
// static_cast<int> is UB where vcvt.s32.f32 saturates to ±INT32_MAX/MIN.
inline int radiansToUnits(float rad) {
    constexpr float kUnitsPerRad = 65536.0f / (2.0f * 3.14159265358979323846f);
    const float t = rad * kUnitsPerRad;
    const float u = t + (t < 0.0f ? -0.5f : 0.5f);
    if (std::isnan(u)) return 0;                  // vcvt.s32.f32: NaN -> 0
    if (u >= 2147483648.0f) return INT32_MAX;     // vcvt.s32.f32: saturate
    if (u <= -2147483648.0f) return INT32_MIN;
    return static_cast<int>(u);                   // trunc toward zero
}

}  // namespace gfx
}  // namespace dgf
