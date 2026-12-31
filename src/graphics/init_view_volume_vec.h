// src/graphics/init_view_volume_vec.h — the byte-exact port of
// InitViewVolumeVec (0x195445), the view-volume vector initializer of the
// render/view-init cluster (sibling of rendobj.h / draw_effect_all.h).
//
// Source of truth: Ghidra program `dgf` — InitViewVolumeVec @ 0x195445
// (Thumb; the disassembly lists the entry at 0x195444, 76 body instructions,
// body 0x195444-0x195537, size 0xf4). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction against the decompiler:
//
//   00195444: push {r4,r5,r6,r7,r8,lr}
//   00195448: movw r4, #0x7c90  ┐
//   0019544c: movt r4, #0x6c    │ r4 = 0x6c7c90 (the view-volume region base)
//   00195450: movs r2, #0x0
//   00195452: add.w r8, r4, #0x31c │ r8 = 0x6c7fac = nvolLeft
//   00195456: sub sp, #0x20
//   00195458: movs r3, #0x0
//   0019545a: mov.w lr, #0x3f80000 │ 1.0f bits (local_38.x @ sp)
//   0019545e: movt r2, #0xbf80    │ r2 = 0xbf800000 = -1.0f (local_28.y)
//   00195462: add.w r7, r4, #0x32c │ r7 = 0x6c7fbc = nvolRight
//   00195466: mov r0, r8
//   00195468: add.w r1, r4, #0x2dc │ r1 = 0x6c7f6c = volLeft
//   0019546c: vstr.32 s0, [r4,#0x2e4] │ volLeft.z  = d
//   00195470: add.w r6, r4, #0x33c  │ r6 = 0x6c7fcc = nvolUp
//   00195474: vstr.32 s0, [r4,#0x2f4] │ volRight.z = d
//   00195478: add.w r5, r4, #0x34c  │ r5 = 0x6c7fdc = nvolDown
//   0019547c: vstr.32 s0, [r4,#0x304] │ volUp.z    = d
//   00195480: vstr.32 s0, [r4,#0x314] │ volDown.z  = d
//   00195484: str r3, [sp,#4]    ┐
//   00195486: str r3, [sp,#8]    │ local_38 = (1.0f, 0, 0) @ sp,
//   00195488: str r3, [sp,#0x10] │ local_28 = (0, -1.0f, 0) @ sp+0x10
//   0019548a: str r3, [sp,#0x18] │
//   0019548c: str.w lr, [sp,#0x0]│ (the 0x3f800000 bits land at sp+0)
//   00195490: str r2, [sp,#0x14] ┘
//   00195492: bl 0x001991e4  │ (0x195466/68) normalize(nvolLeft,  volLeft)
//   00195496: mov r0, r7      ┐
//   00195498: add.w r1, r4, #0x2ec │ r1 = volRight
//   0019549c: bl 0x001991e4  ┘ normalize(nvolRight, volRight)
//   001954a0: mov r0, r6      ┐
//   001954a2: add.w r1, r4, #0x2fc │ r1 = volUp
//   001954a6: bl 0x001991e4  ┘ normalize(nvolUp, volUp)
//   001954aa: mov r0, r5      ┐
//   001954ac: add.w r1, r4, #0x30c │ r1 = volDown
//   001954b0: bl 0x001991e4  ┘ normalize(nvolDown, volDown)
//   001954b4: mov r2, r8      ┐
//   001954b6: add.w r0, r4, #0x35c │ r0 = 0x6c7fec = involLeft
//   001954ba: add r1, sp,#0x10     │ r1 = local_28 (0,-1,0)
//   001954bc: bl 0x001991e0  ┘ outerProduct(involLeft, local_28, nvolLeft)
//   001954c0: add r1, sp,#0x10 ┐
//   001954c2: mov r2, r7       │
//   001954c4: add.w r0, r4, #0x36c │ r0 = involRight
//   001954c8: bl 0x001991e0   ┘ outerProduct(involRight, local_28, nvolRight)
//   001954cc: mov r2, r6       ┐
//   001954ce: add.w r0, r4, #0x37c │ r0 = involUp
//   001954d2: mov r1, sp        │ r1 = local_38 (1,0,0)
//   001954d4: bl 0x001991e0    ┘ outerProduct(involUp, local_38, nvolUp)
//   001954d8: mov r2, r5        ┐
//   001954da: mov r1, sp        │ r1 = local_38
//   001954dc: add.w r0, r4, #0x38c │ r0 = involDown
//   001954e0: bl 0x001991e0    ┘ outerProduct(involDown, local_38, nvolDown)
//   001954e4: mov r1, r8        ┐
//   001954e6: add.w r0, r4, #0x39c │ r0 = 0x6c802c = nvolvecs+0x00
//   001954ea: bl 0x00199168     ┘ copy(nvolvecs+0x00, nvolLeft)
//   001954ee: mov r1, r7       ┐
//   001954f0: add.w r0, r4, #0x3ac │ r0 = nvolvecs+0x10
//   001954f4: bl 0x00199168    ┘ copy(nvolvecs+0x10, nvolRight)
//   001954f8: mov r1, r6       ┐
//   001954fa: add.w r0, r4, #0x3bc │ r0 = nvolvecs+0x20
//   001954fe: bl 0x00199168    ┘ copy(nvolvecs+0x20, nvolUp)
//   00195502: mov r1, r5       ┐
//   00195504: add.w r0, r4, #0x3cc │ r0 = nvolvecs+0x30
//   00195508: bl 0x00199168    ┘ copy(nvolvecs+0x30, nvolDown)
//   0019550c: mov r1, r8       ┐
//   0019550e: add.w r0, r4, #0x3e0 │ r0 = 0x6c8070 = VU0_MEM_work+0x00
//   00195512: bl 0x00199168    ┘ copy(VU0_MEM_work+0x00, nvolLeft)
//   00195516: mov r1, r7       ┐
//   00195518: add.w r0, r4, #0x420 │ r0 = VU0_MEM_work+0x40
//   0019551c: bl 0x00199168    ┘ copy(VU0_MEM_work+0x40, nvolRight)
//   00195520: mov r1, r6       ┐
//   00195522: add.w r0, r4, #0x460 │ r0 = VU0_MEM_work+0x80
//   00195526: bl 0x00199168    ┘ copy(VU0_MEM_work+0x80, nvolUp)
//   0019552a: mov r1, r5       ┐
//   0019552c: add.w r0, r4, #0x4a0 │ r0 = VU0_MEM_work+0xc0
//   00195530: bl 0x00199168    ┘ copy(VU0_MEM_work+0xc0, nvolDown)
//   00195534: add sp, #0x20
//   00195536: pop.w {r4,r5,r6,r7,r8,pc}
//
// (Register holds through the trace: r8 = nvolLeft, r7 = nvolRight,
// r6 = nvolUp, r5 = nvolDown. The cross/copy r0/r1/r2 setups are exactly as
// shown before each bl. Only the four z components of the vol* vectors are
// written — their x/y are set by the surrounding view-rotation code, not
// here.)
//
// ── The view-volume block (verified layout, base volLeft @ 0x6c7f6c) ───────
//   +0x00  volLeft     ALVector  ← z (+0x08) = d
//   +0x10  volRight    ALVector  ← z (+0x18) = d
//   +0x20  volUp       ALVector  ← z (+0x28) = d
//   +0x30  volDown     ALVector  ← z (+0x38) = d
//   +0x40  nvolLeft    ALVector  ← normalize output (0x6c7fac)
//   +0x50  nvolRight   ALVector  (0x6c7fbc)
//   +0x60  nvolUp      ALVector  (0x6c7fcc)
//   +0x70  nvolDown    ALVector  (0x6c7fdc)
//   +0x80  involLeft   ALVector  ← outer-product output (0x6c7fec)
//   +0x90  involRight  ALVector  (0x6c7ffc)
//   +0xa0  involUp     ALVector  (0x6c800c)
//   +0xb0  involDown   ALVector  (0x6c801c)
//   +0xc0  nvolvecs    4 × ALVector in 0x10-strided slots
//                       (+0x00/+0x10/+0x20/+0x30 = nvol L/R/U/D, 0x6c802c)
//                       — each copy writes only the 12-byte vector; the
//                       trailing 4 bytes of each slot are not touched
//   +0x104 VU0_MEM_work 4 × (3 floats at +0x00/+0x40/+0x80/+0xc0 = nvol
//                       L/R/U/D — the 0x40-strided VU0 work-memory slots,
//                       0x6c8070)
// The block is gapless and spans +0x00..+0x1cf (0x1d0 bytes,
// 0x6c7f6c..0x6c813c). native_globals.h's mechanical map (volLeft @
// 0x6c7f6c, nvolLeft @ 0x6c7fac, involLeft @ 0x6c7fec, nvolvecs @ 0x6c802c,
// VU0_MEM_work @ 0x6c8070) agrees with the disassembly arithmetic
// throughout.
//
// ── The callees (verified against their disassembly) ───────────────────────
//   sceVu0Normalize @ 0x1991e4 — ALREADY ported byte-exact in math.h
//     (thunk -> imp 0x281e78; the FMA-confirmed port is called directly).
//   sceVu0OuterProduct @ 0x1991e0 — thunk `b.w 0x281d88`; the imp
//     (ALVectorImp::Cross, 18 instructions — re-verified against the
//     disassembly this session) per component: vmul (one rounding) then
//     vnmls (FUSED multiply-subtract, one rounding). With r1 = a, r2 = b:
//       d.x = (a.z * b.y) - (b.z * a.y)
//       d.y = (a.x * b.z) - (b.x * a.z)
//       d.z = (b.x * a.y) - (a.x * b.y)
//     i.e. dst = b × a — the PS2 REVERSED-operand cross (dst = src2 × src1).
//     NOT ported in math.h yet; ported here (ivv_detail::outerProduct) for
//     this function's call sites. Central integration may promote it.
//   sceVu0CopyVector @ 0x199168 — thunk `b.w 0x281c3c`; the imp
//     (ALVectorImp::Assign, 9 instructions) is a plain 3-word copy
//     d = {a.x, a.y, a.z}. Ported here (ivv_detail::copyVector).
//
// ── Seams (the task contract: the view-volume state becomes the seam) ──────
//  * The whole block above is one bindable base-pointer seam
//    (p_viewVolBase -> volLeft @ 0x6c7f6c) with the verified offsets below.
//    Unbound (null): the function is a documented no-op (the original
//    always dereferences; a null base yields the skip instead of a fault —
//    the auto_run_init.h hardening convention).
//  * The three callees: normalize is the direct math.h L0 call; the
//    cross/copy L0 ports are header-local (ivv_detail) — no bindable
//    pointer needed for pure arithmetic.
//
// UNBOUND in the host (not a live renderer yet): the stub forwarder in
// native_ports.h:6800 is replaced by a call to impl_InitViewVolumeVec at
// integration, binding p_viewVolBase to the host view-volume mirror. Until
// then the byte-exact test (tests/init_view_volume_vec_test.cpp) is the
// only consumer; it binds a 0x220-byte fixture base.

#pragma once
#include "vmla.h"

#include <cmath>
#include <cstdint>

#include "math.h"  // gfx::ALVector, gfx::sceVu0Normalize (0x1991e4 port)

namespace dgf {

namespace ivv_detail {

// ── View-volume block offsets (from the base volLeft @ 0x6c7f6c; see
// header). The block is gapless: vol, nvol, invol, nvolvecs, VU0 work. ─────
inline constexpr std::size_t kVolLeftOff = 0x00;   // volLeft  (z at +0x08)
inline constexpr std::size_t kVolRightOff = 0x10;  // volRight (z at +0x18)
inline constexpr std::size_t kVolUpOff = 0x20;     // volUp    (z at +0x28)
inline constexpr std::size_t kVolDownOff = 0x30;   // volDown  (z at +0x38)
inline constexpr std::size_t kNvolLeftOff = 0x40;  // nvolLeft
inline constexpr std::size_t kNvolRightOff = 0x50; // nvolRight
inline constexpr std::size_t kNvolUpOff = 0x60;    // nvolUp
inline constexpr std::size_t kNvolDownOff = 0x70;  // nvolDown
inline constexpr std::size_t kInvolLeftOff = 0x80; // involLeft
inline constexpr std::size_t kInvolRightOff = 0x90;// involRight
inline constexpr std::size_t kInvolUpOff = 0xa0;   // involUp
inline constexpr std::size_t kInvolDownOff = 0xb0; // involDown
inline constexpr std::size_t kNvolvecsOff = 0xc0;  // nvolvecs (+0x00..+0x30)
inline constexpr std::size_t kVu0WorkOff = 0x104;  // VU0_MEM_work
                                          // (+0x00/+0x40/+0x80/+0xc0)

// ── L0 callee ports (the two sceVu0 thunks math.h has not ported yet) ──────
// ALVectorImp::Cross 0x281d88 (via the sceVu0OuterProduct thunk 0x1991e0):
// dst = b × a (PS2 reversed-operand order), per component: the vmul product
// (one rounding) then vnmls (fused multiply-subtract, one rounding) — ported
// as `x = a1 * b1; x = dgf::vmlaf(-a2, b2, x)` (the exact two-rounding sequence).
inline void outerProduct(float* d, const float* a, const float* b) {
    float x = a[2] * b[1];
    x = dgf::vmlaf(-b[2], a[1], x);  // x = a.z*b.y - b.z*a.y
    float y = a[0] * b[2];
    y = dgf::vmlaf(-b[0], a[2], y);  // y = a.x*b.z - b.x*a.z
    float z = b[0] * a[1];
    z = dgf::vmlaf(-a[0], b[1], z);  // z = b.x*a.y - a.x*b.y
    d[0] = x;
    d[1] = y;
    d[2] = z;
}

// ALVectorImp::Assign 0x281c3c (via the sceVu0CopyVector thunk 0x199168):
// plain 3-float copy, d = a (16-bit stores at [a+0], [a+4], [a+8]).
inline void copyVector(float* d, const float* a) {
    d[0] = a[0];
    d[1] = a[1];
    d[2] = a[2];
}

// ── Global-data seam ───────────────────────────────────────────────────────
// The view-volume block base (volLeft @ 0x6c7f6c; the block spans
// +0x00..+0x1cf).
inline float* p_viewVolBase = nullptr;  // 0x6c7f6c
inline void bindViewVolBase(float* p) { p_viewVolBase = p; }

}  // namespace ivv_detail

// ── InitViewVolumeVec (0x195445) — the byte-exact port ─────────────────────
// Original: void InitViewVolumeVec(float). Sets the z component of the four
// vol* view directions, normalizes them into nvol*, crosses each against the
// fixed local axes into invol* ((0,-1,0) for left/right, (1,0,0) for
// up/down, PS2-reversed order), then copies the four nvol* into nvolvecs
// and the 0x40-strided VU0_MEM_work slots.
inline void impl_InitViewVolumeVec(float d) {
    namespace iv = ivv_detail;
    namespace mx = dgf::gfx;

    // Unbound: the original always dereferences 0x6c7f6c; a null seam base
    // skips the pass instead of faulting (documented hardening).
    float* b = iv::p_viewVolBase;
    if (!b) return;

    // The block as a BYTE base (all the offsets below are byte offsets from
    // volLeft @ 0x6c7f6c; every one is 4-byte aligned).
    uint8_t* base = reinterpret_cast<uint8_t*>(b);
    auto at = [](uint8_t* p, std::size_t off) -> float* {
        return reinterpret_cast<float*>(p + off);
    };

    // 0x19546c/74/7c/80: vstr.32 s0, [volL/R/U/D + 8] — the z component only.
    at(base, iv::kVolLeftOff)[2] = d;
    at(base, iv::kVolRightOff)[2] = d;
    at(base, iv::kVolUpOff)[2] = d;
    at(base, iv::kVolDownOff)[2] = d;

    // 0x195484-90: local_38 = (1.0, 0, 0) @ sp; local_28 = (0, -1.0, 0) @
    // sp+0x10. Exact bits 0x3f800000 / 0xbf800000.
    const float xAxis[3] = {1.0f, 0.0f, 0.0f};
    const float negY[3] = {0.0f, -1.0f, 0.0f};

    // 0x195492/9c/a6/b0: the four normalizations (0x1991e4, math.h port).
    mx::sceVu0Normalize(*reinterpret_cast<mx::ALVector*>(at(base, iv::kNvolLeftOff)),
                        *reinterpret_cast<const mx::ALVector*>(at(base, iv::kVolLeftOff)));
    mx::sceVu0Normalize(*reinterpret_cast<mx::ALVector*>(at(base, iv::kNvolRightOff)),
                        *reinterpret_cast<const mx::ALVector*>(at(base, iv::kVolRightOff)));
    mx::sceVu0Normalize(*reinterpret_cast<mx::ALVector*>(at(base, iv::kNvolUpOff)),
                        *reinterpret_cast<const mx::ALVector*>(at(base, iv::kVolUpOff)));
    mx::sceVu0Normalize(*reinterpret_cast<mx::ALVector*>(at(base, iv::kNvolDownOff)),
                        *reinterpret_cast<const mx::ALVector*>(at(base, iv::kVolDownOff)));

    // 0x1954bc/c8/d4/e0: the four outer products (0x1991e0):
    // r1 = local axis (a), r2 = nvol (b) -> dst = b × a.
    iv::outerProduct(at(base, iv::kInvolLeftOff), negY, at(base, iv::kNvolLeftOff));
    iv::outerProduct(at(base, iv::kInvolRightOff), negY, at(base, iv::kNvolRightOff));
    iv::outerProduct(at(base, iv::kInvolUpOff), xAxis, at(base, iv::kNvolUpOff));
    iv::outerProduct(at(base, iv::kInvolDownOff), xAxis, at(base, iv::kNvolDownOff));

    // 0x1954ea/f4/fe/08: the nvolvecs copies (0x199168), +0x00/+0x10/+0x20/+0x30.
    iv::copyVector(at(base, iv::kNvolvecsOff + 0x00), at(base, iv::kNvolLeftOff));
    iv::copyVector(at(base, iv::kNvolvecsOff + 0x10), at(base, iv::kNvolRightOff));
    iv::copyVector(at(base, iv::kNvolvecsOff + 0x20), at(base, iv::kNvolUpOff));
    iv::copyVector(at(base, iv::kNvolvecsOff + 0x30), at(base, iv::kNvolDownOff));

    // 0x195512/1c/26/30: the VU0_MEM_work copies, +0x00/+0x40/+0x80/+0xc0.
    iv::copyVector(at(base, iv::kVu0WorkOff + 0x00), at(base, iv::kNvolLeftOff));
    iv::copyVector(at(base, iv::kVu0WorkOff + 0x40), at(base, iv::kNvolRightOff));
    iv::copyVector(at(base, iv::kVu0WorkOff + 0x80), at(base, iv::kNvolUpOff));
    iv::copyVector(at(base, iv::kVu0WorkOff + 0xc0), at(base, iv::kNvolDownOff));
}

}  // namespace dgf
