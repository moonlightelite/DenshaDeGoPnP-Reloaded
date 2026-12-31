// src/graphics/view_obj.h — byte-exact ports of the residual camera /
// view-state logic and the object-transform helpers that were [REVISIT] (reviewed 2026-09-12)
// stubs in native_ports.h:
//
//   getGameViewEyePos  0x1dd001 — the _DefaultEyePos row accessor (the table
//                                at 0x6d5620 is zero-initialized BSS in the
//                                image, filled at startup by the static ctor
//                                _GLOBAL__sub_I_ViewType 0x1852b6)
//   CompViewCant2      0x1dd038 — conductor-camera cant exponential smoothing
//   objRotAbsF         0x200e39 — absolute rotation: float slots +0x10/14/18,
//                                the rotateInfinity wrap (0x1b1c44), the pi2one
//                                fixed-point values +0x40/44/48 (0x1b1bec),
//                                the flag bit +0xc4
//   objRGBA            0x200d51 — RGBA as floats at +0xe8..+0xf4 (plain
//                                vcvt.f32.s32 lanes, no shift)
//   __meter_normal     0x1d22d1 — HUD meter pointer blend toward the computed
//                                position (blend coefficient 0.5f, the vmov
//                                immediate at 0x1d22d4)
//
// Plus the two setCameraLib (0x1de1c4) [REVISIT] (reviewed 2026-09-12) seams, resolved as
// documented no-ops (no observable state; every citation below):
//   case 4 guard calls   0x1de558 / 0x1de706-0x1de718 (the CXX function-local-
//                        static guard; __cxa_guard_acquire/release PLTs
//                        0x17bb64/0x17bda8; guard word 0x6d58b0)
//   case 6 debug prints  0x1de292-0x1de31a (5 × crPrint 0x1abbd0)
//
// Source of truth: the Ghidra decompilations of each function (program `dgf`,
// image base 0x8000), cross-checked against the disassembly where the
// decompiler abstracts a SIMD / fixed-point sequence (objRGBA,
// __meter_normal, pi2one's shared literal pool).
#pragma once

#include <cstddef>
#include <cstdint>

#include "../render/scene_camera.h"  // kDefaultEyePos, kCockpitTypeCount

namespace dgf {
namespace gfx {

// -- objRotAbsF's helpers (originals 0x1b1c44 / 0x1b1bec) ------------------

// 0x1b1c44 rotateInfinity(float*) — wraps *p toward [-3.14, 3.14]:
//     f = *p; if (3.14f < f) { f -= 6.28f; *p = f; }
//     if (f < -3.14f) *p = f + 6.28f;
// The literals are the shared pool words 0x1b1c38 = 0x4048F5C3 = 3.14f,
// 0x1b1c3c = 0x40C8F5C3 = 6.28f, 0x1b1c40 = 0xC048F5C3 = -3.14f (hexdump-
// verified). The bounds are 3.14 (not π) and the wrap step is 6.28: the
// result is only consumed by pi2one below, which re-wraps with the same
// constants, so the single-step wrap is exact for every value pi2one ever
// sees after objRotAbsF's pre-wrap.
inline void rotateInfinity(float* p) {
    if (!p) return;
    float f = *p;
    if (3.14f < f) {
        f -= 6.28f;
        *p = f;
    }
    if (f < -3.14f) *p = f + 6.28f;
}

// 0x1b1bec pi2one(float) — radians to unsigned "4096 steps per turn" fixed:
//     if (3.14f < f) f -= 6.28f;
//     if (f < -3.14f) f += 6.28f;
//     i = (int)(f * 651.8986469f);   // 0x1b1c44 = 0x4422F983 = 4096/(2π)
//                                    // to float precision (651.8986206054688)
//     if (i < 0) i += 0x1000;
//     return i;
// The result is [0, 0x1000): 4096 steps per revolution, 0x1000-mod'd.
inline int pi2one(float f) {
    if (3.14f < f) f -= 6.28f;
    if (f < -3.14f) f += 6.28f;
    int i = static_cast<int>(f * 651.8986469f);  // 0x4422F983
    if (i < 0) i += 0x1000;
    return i;
}

// -- getGameViewEyePos (0x1dd001) --------------------------------------------
//
// The original is a one-instruction row accessor:
//     return _DefaultEyePos + param_1 * 0x10;    // no bounds check
// _DefaultEyePos (0x6d5620, 8 rows × 16 bytes) is zero-initialized BSS in
// the image (hexdump-verified: 0x6d5620..0x6d56bf all zero) and is filled at
// process startup by the static ctor _GLOBAL__sub_I_ViewType (0x1852b6):
// x = 0 (all 8 rows), y = {2.38, 2.48, 2.64, 2.80, 3.10, 3.32, 3.50, 2.20},
// z = 1.30 (all 8 rows), slot 3 never written. The ctor's exact store bits
// match kDefaultEyePos (scene_camera.h) 1:1:
//   0x401851ec 2.38 / 0x401eb852 2.48 / 0x4028f5c3 2.64 / 0x40333333 2.80 /
//   0x40466666 3.10 / 0x40547ae1 3.32 / 0x40600000 3.50 / 0x400ccccd 2.20,
//   z = 0x3fa66666 = 1.30, x = 0.
// Row stride is 0x10 (4 floats); only slots 0-2 are ever consumed —
// GameViewProc (0x1dce30 literal) reads the row as a 12-byte ALVector and
// setCameraLib case 8 (0x1de438/0x1de450) reads only row[1] — and the sole
// caller clamps _CockpitType to [0, 8), so the original's unchecked
// out-of-range pointer arithmetic is unreachable. The port keeps the safe
// degradation (nullptr) rather than emulating an OOB read, and the [4] row
// storage of the old stub is dropped (the 4th slot is unwritten BSS).
inline const float* impl_getGameViewEyePos(int i) {
    if (i < 0 || i >= kCockpitTypeCount) return nullptr;
    return kDefaultEyePos[i];
}

// -- CompViewCant2 (0x1dd038) -------------------------------------------------
//
// Decompilation (sole caller: setCameraLib's ViewType == 8 branch, 0x1de478):
//     f = trRilGetRouteCantAngle(p->routeID, p->dist);
//     scale = extraout_s14;                 // s14, caller-set
//     if (dir < 0) scale = 0.5f;
//     f = f * 0.017453294f;                 // DAT_001dd080 (π/180)
//     if (dir < 0) f = -(scale * f);        // == -(0.5f * f)
//     return (prev + prev * 6.0f + f) * 0.125f;
// The same (prev + prev*6.0 + f) * 0.125 damping curve GameViewProc applies
// to _ViewCant for ViewType 0/1/2. The clean room reads the live cant-degree
// state (s->cantDegrees, bound by the forwarder — a mirror of the route cant
// the original samples via trRilGetRouteCantAngle) instead of the seam; the
// ROUTE_POS* argument is unused by the body. `scale` is only consumed on the
// dir < 0 path, where it is 0.5f (the caller stores the literal 0.5 to s14
// immediately before the call — the same half-scale SetViewCant2 applies),
// so `-(scale * f)` is `-(0.5f * f)` on every executed path.
inline float impl_compViewCant2(float cantDegrees, float prev, int dir) {
    float f = cantDegrees * 0.017453294f;  // DAT_001dd080 = 0x3c8efa36
    if (dir < 0) f = -(0.5f * f);
    return (prev + prev * 6.0f + f) * 0.125f;
}

// -- objRotAbsF (0x200e39) -----------------------------------------------------
//
// Decompilation (store order as decoded; single-threaded, so only the
// read-after-write chains are observable):
//     p[+0x14] = y;  p[+0x18] = z;
//     *(uint*)(p + 0xc4) |= 1;
//     p[+0x10] = x;
//     rotateInfinity(p + 0x10);
//     rotateInfinity(p + 0x14);
//     rotateInfinity(p + 0x18);
//     *(uint*)(p + 0x40) = pi2one(p[+0x10]);
//     *(uint*)(p + 0x44) = pi2one(p[+0x14]);
//     *(uint*)(p + 0x48) = pi2one(p[+0x18]);
// The float slots at +0x10/14/18 are x/y/z (radians); +0x40/44/48 receive the
// pi2one fixed-point values; +0xc4 bit 0 marks the angles as absolute. The
// old stub wrote only +0x44 (zeroed) and +0x48 (z × 651.8986469f as a raw
// float→int cast, no wrap) — superseded by this port.
inline void impl_objRotAbsF(void* p, float x, float y, float z) {
    if (!p) return;
    auto* b = static_cast<char*>(p);
    *reinterpret_cast<float*>(b + 0x14) = y;
    *reinterpret_cast<float*>(b + 0x18) = z;
    *reinterpret_cast<uint32_t*>(b + 0xc4) |= 1u;
    *reinterpret_cast<float*>(b + 0x10) = x;
    float* fx = reinterpret_cast<float*>(b + 0x10);
    float* fy = reinterpret_cast<float*>(b + 0x14);
    float* fz = reinterpret_cast<float*>(b + 0x18);
    rotateInfinity(fx);
    rotateInfinity(fy);
    rotateInfinity(fz);
    *reinterpret_cast<uint32_t*>(b + 0x40) = static_cast<uint32_t>(pi2one(*fx));
    *reinterpret_cast<uint32_t*>(b + 0x44) = static_cast<uint32_t>(pi2one(*fy));
    *reinterpret_cast<uint32_t*>(b + 0x48) = static_cast<uint32_t>(pi2one(*fz));
}

// -- objRGBA (0x200d51) ---------------------------------------------------------
//
// Disassembly (the decompiler's `FixedToFP(auVar1, 0, 0, 0, 0x20)` is this
// exact sequence; the 0x20 is a decompiler artifact of the vcvt encoding):
//     push {r4}; sub sp, #0x14
//     ldr r4, [sp, #0x18]        ; = [entry sp + 0] = the 5th arg (a)
//     stm sp, {r1, r2, r3, r4}   ; sp+0 = r, sp+4 = g, sp+8 = b, sp+12 = a
//     vld1.64 {d16, d17}, [sp:64]
//     vcvt.f32.s32 q8, q8        ; plain int32 → float per lane, NO shift
//     vstr.64 d16, [r0, #0xe8]   ; +0xe8 = (float)r, +0xec = (float)g
//     vstr.64 d17, [r0, #0xf0]   ; +0xf0 = (float)b, +0xf4 = (float)a
// Lane 4 is the 5th parameter (a): the prologue (push + sub #0x14) puts
// [sp, #0x18] at the entry-sp slot, and both the decompilation (auVar1._12_4_
// = param_5) and this load agree. The old stub packed (r,g)/(b,a) as raw
// integer 64-bit words — superseded by this port (the renderer expects four
// floats at +0xe8).
inline void impl_objRGBA(void* p, int r, int g, int b, int a) {
    if (!p) return;
    float* q = reinterpret_cast<float*>(static_cast<char*>(p) + 0xe8);
    q[0] = static_cast<float>(r);
    q[1] = static_cast<float>(g);
    q[2] = static_cast<float>(b);
    q[3] = static_cast<float>(a);
}

// -- __meter_normal (0x1d22d1) ---------------------------------------------------
//
// Disassembly and decompilation agree (the vldr.32/vcvt.f32.s32 pairs are
// the (float)*(int*) reinterpretation; the in_fpscr precision argument is 0):
//     range  = *(float**)(p + 0x34);  // [0] = full-scale float,
//                                     // [1] = min int, [2] = max int
//     target = *(int**)(p + 0x78);
//     span   = (float)(range[2] - range[1]);
//     old    = (float)target[25];                  // word at byte offset 100
//     pos    = (int)((f * span) / range[0]) + range[1];
//                                                   // vcvt.s32 truncation
//     target[25] = (int)(old + (pos - old) * 0.5f);
// The blend coefficient 0.5f is the vmov.f32 immediate at 0x1d22d4
// (0x3f000000). The target word is a plain int (the meter position in
// integer units): read as (float)int, blended, written back as (int).
// The old stub stored (int)f directly — superseded by this port.
inline void impl___meter_normal(void* p, float f) {
    if (!p) return;
    float* range = *reinterpret_cast<float**>(static_cast<char*>(p) + 0x34);
    int* target = *reinterpret_cast<int**>(static_cast<char*>(p) + 0x78);
    if (!range || !target) return;
    const int min = static_cast<int>(range[1]);
    const int max = static_cast<int>(range[2]);
    const float span = static_cast<float>(max - min);
    const float old = static_cast<float>(target[25]);
    const float pos =
        static_cast<float>(static_cast<int>((f * span) / range[0]) + min);
    target[25] = static_cast<int>(old + (pos - old) * 0.5f);  // 0x1d22d4
}

// -- The setCameraLib (0x1de1c4) [REVISIT] (reviewed 2026-09-12) seams: resolved no-ops ---------------

// Case 4's guard calls (0x1de558-0x1de564 entry, 0x1de706-0x1de718 body):
// the case entry loads the C++ function-local-static guard word at 0x6d58b0
// (the 4 bytes immediately before the 0x6d58b4 replay-cam record — Ghidra
// types the record's base symbol at +4), tests its sign bit (lsls #0x1f;
// bpl), and on first execution calls __cxa_guard_acquire (PLT 0x17bb64) and,
// if it is nonzero, __cxa_guard_release (PLT 0x17bda8). The guarded "static"
// is the zero-initialized POD overRunPos/searchPer state (no constructor —
// acquire and release run back to back with nothing between), whose actual
// values are written by the case body itself on the first frame of the view
// type (ported as the s.oldViewType != vt branch). The guard therefore
// carries no observable state beyond its own 0 → 0x80000001 bookkeeping,
// which no other code reads.
inline void impl_setCameraLibCase4Guard() {}

// Case 6's debug prints (0x1de292-0x1de31a): 5 × crPrint (0x1abbd0) with the
// string literals 0x42a7d4 "x[ %f ]\n", 0x42a7fc "y[ %f ]\n",
// 0x42a7e0 "z[ %f ]\n", 0x42a7ec "rotx[ %f ] : roty[ %f ]\n",
// 0x42a808 "len[ %f ]\n" (the movw/movt pairs at 0x1de292/0x1de2aa/
// 0x1de2c2/0x1de2da/0x1de306), arguments in call order: x = the x output of
// the rotY getTransPosXZ (0x1b1ce4) call, y = the x output of the rotX call,
// z = the shared z output, *CamRotx (0x6d5dec), *CamRoty (0x6d5df4),
// *CamLen (0x6d5df0). Debug logging only; no state.
inline void impl_setCameraLibCase6DebugPrint(float x, float y, float z, float rotX,
                                             float rotY, float len) {
    (void)x; (void)y; (void)z; (void)rotX; (void)rotY; (void)len;
}

}  // namespace gfx
}  // namespace dgf
