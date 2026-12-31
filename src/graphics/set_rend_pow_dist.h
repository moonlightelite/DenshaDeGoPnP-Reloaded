// src/graphics/set_rend_pow_dist.h — the byte-exact port of SetRendPowDist
// (0x209e0d), the render power-distance setter of the view/render-init
// cluster (sibling of rendobj.h / draw_effect_all.h).
//
// Source of truth: Ghidra program `dgf` — SetRendPowDist @ 0x209e0d (Thumb;
// the disassembly lists the entry at 0x209e0c, 43 body instructions, body
// 0x209e0c-0x209e93, literal pool 0x209e94-0x209ea4). Raw disassembly
// (GROUND TRUTH) verified instruction-by-instruction against the decompiler
// (which, unlike my first-pass reading, correctly renders the gate as
// "< 0.75": the vmov constant 0x3F400000 is 0.75f, not 0.25f):
//
//   00209e0c: vldr.32 s15, [pc,#0x84]  │ s15 = 0x437A0000 = 250.0f (pool
//                                      │  0x209e94)
//   00209e10: vldr.32 s14, [pc,#0x84]  │ s14 = 0x43FA0000 = 500.0f (pool
//                                      │  0x209e98)
//   00209e14: push {r4,lr}
//   00209e16: movw r4, #0x6d10  ┐
//   00209e1a: movt r4, #0x6e    │ r4 = 0x6e6d10 (the RendPow static base)
//   00209e1e: vldr.32 s13, [pc,#0x7a]│ s13 = 0x3B03126F = 0.002f (pool
//                                      │  0x209e9c; the nearest float to
//                                      │  0.002 = 8589935 * 2^-32)
//   00209e22: vcmpe.f32 s0, s15  │ s0 >= 250.0f?
//   00209e26: vmrs apsr, fpscr
//   00209e2a: it ge
//   00209e2c: vmov.ge.f32 s15, s0 │ s15 = (s0 >= 250) ? s0 : 250   (lower
//                                      │  clamp; NaN s0 fails ge)
//   00209e30: ldr r3, [r4,#0x10]  │ r3 = *(0x6e6d20) = the cxa GUARD word
//   00209e32: vcmpe.f32 s15, s14  │ s15 > 500.0f?
//   00209e36: vmrs apsr, fpscr
//   00209e3a: it hi
//   00209e3c: vmov.hi.f32 s15, s14 │ s15 = (s15 > 500) ? 500 : s15  (upper
//                                      │  clamp, STRICT; NaN fails hi)
//   00209e40: lsls r2, r3, #0x1f  │ guard sign-bit precheck (re-entry?)
//   00209e42: vpush {d8}          │ save s16:s17 across the blx calls
//   00209e46: vmul.f32 s16, s15, s13 │ s16 = s15 * 0.002f (ONE rounding,
//                                      │  plain multiply — not an FMA)
//   00209e4a: bpl 0x00209e7e      │ guard >= 0 (not re-entrant) -> dance 1
//   00209e4c: vmov.f32 s15, 0x3f400000 │ s15 = 0.75f (0x3F400000; overwrites
//                                      │  the clamp)
//   00209e50: vcmpe.f32 s16, s15  │ s16 >= 0.75f? (C=1 iff s16 > s15 or
//   00209e54: vmrs apsr, fpscr    │  s16 == s15; NaN sets N -> not taken)
//   00209e58: bpl 0x00209e60      │ yes -> RETURN
//   00209e5a: ldr r3, [r4,#0x10]  │ r3 = guard, RE-READ
//   00209e5c: lsls r3, r3, #0x1f
//   00209e5e: bpl 0x00209e66      │ guard >= 0 -> dance 2
//   00209e60: vpop {d8}
//   00209e64: pop {r4,pc}         │ RETURN
//   00209e66: ldr r0, [0x00209ea0] │ r0 = 0x006e6d20 (pool literal 0x209ea0
//                                      │  — the SAME guard, via the pool)
//   00209e68: blx 0x0017bb64      │ __cxa_guard_acquire (PLT)
//   00209e6c: cmp r0, #0x0
//   00209e6e: beq 0x00209e60      │ acquire == 0 (already init) -> RETURN
//   00209e70: vpop {d8}
//   00209e74: ldr r0, [0x00209ea0] │ r0 = 0x6e6d20
//   00209e76: pop.w {r4,lr}
//   00209e7a: b.w 0x0017bda4      │ -> 0x17bda4 `bx pc` -> 0x17bda8, the
//                                      │  __cxa_guard_release PLT: a TAIL
//                                      │  CALL to release (the last op)
//   00209e7e: add.w r0, r4, #0x10 │ r0 = 0x6e6d20
//   00209e82: blx 0x0017bb64      │ __cxa_guard_acquire (PLT)
//   00209e86: cmp r0, #0x0
//   00209e88: beq 0x00209e4c      │ acquire == 0 -> the 0.75 gate
//   00209e8a: add.w r0, r4, #0x10 │ r0 = 0x6e6d20
//   00209e8e: blx 0x0017bda8      │ __cxa_guard_release (PLT)
//   00209e92: b 0x00209e4c        │ -> the 0.75 gate
//
// ── The static object the guard protects ───────────────────────────────────
// The 16 bytes at 0x6e6d10-0x6e6d1f (r4+0..r4+0xf, the object storage the
// cxa guard at 0x6e6d20 = r4+0x10 protects) are a zero-initialized static
// shared with getRendPow(int, float) @ 0x209d2c — that function performs the
// IDENTICAL guard dance (verified: same 0x6e6d10 base, same two PLT targets)
// and then returns the constant 0.75f (0x3F400000, verified in disassembly:
// `vmov.f32 s0, 0x3f400000` in both cxa-guard paths), ignoring both parameters.
// (zero `str`/`ldr` to r4+0..r4+0xf in either body): the static's
// constructor is empty (zero-init .bss), so the compiler's "initializer"
// between acquire and release is just the release call. The data stores the
// PS2-era power-distance state had are dead in the ARM port.
//
// ── Behavior (byte-exact) ──────────────────────────────────────────────────
//   c  = (d >= 250.0f ? d : 250.0f);  if (c > 500.0f) c = 500.0f;
//   t  = c * 0.002f;                  // one rounding (vmul), never stored
//   if (guard >= 0) {                 // sign-bit precheck (0x209e40/4a)
//       if (__cxa_guard_acquire(&guard) != 0)
//           __cxa_guard_release(&guard);      // empty init (0x209e7e-92)
//   }
//   if (t >= 0.75f) return;           // 0x209e4c-58
//   // 0x209e5a-7a — the t < 0.75f path (the LOW power-distance path):
//   guard1 = *guard;
//   if (guard1 >= 0) {
//       if (__cxa_guard_acquire(&guard) == 0) return;   // beq 0x209e60
//       __cxa_guard_release(&guard);                    // tail call
//   }
//   return;
//
// The 0.75 gate is NOT always passed: the clamps force c into [250, 500],
// so t = c * 0.002f ∈ [0.5f, 1.0f] (250 * 0.002f rounds to exactly 0.5f;
// 500 * 0.002f rounds to exactly 1.0f; NaN d clamps to 250). The gate is
// taken iff round(c * 0.002f) >= 0.75f, i.e. iff c >= 375 (c = 374: t =
// 0.74800002592754364f < 0.75f; c = 375: t = 0.7500000596046448f >= 0.75f).
// So for d < 375 (or d < 250 clamped to 250, or NaN) the second guard
// dance runs: after dance 1 left the guard initialized (1), dance 2's
// acquire returns 0 and the function returns via the beq — dance 2 is a
// no-op in single-threaded use, but its acquire call IS part of the
// observable call sequence. Only the cxa guard word at 0x6e6d20 is ever
// written (0 -> 1 on the first call); the 16 object bytes are never
// touched, and the clamped value is never stored.
//
// ── Seams (the rendobj.h / auto_run_init.h convention) ─────────────────────
//  * The two libc calls are bindable function pointers:
//      __cxa_guard_acquire @ PLT 0x17bb64 (verified: the 3-instruction PLT
//        trampoline `adr/add/ldr pc` resolving the libc symbol),
//      __cxa_guard_release @ PLT 0x17bda8 (same verification).
//    newlib/libgcc guard state machine (the behavior the host binding must
//    reproduce): guard 0 = uninitialized, 1 = initialized, -1 = in progress.
//    acquire(g): *g != 0 -> 0; else *g = -1, return 1.  release(g): *g = 1.
//    Unbound acquire: the call is skipped (need = 0); unbound release:
//    skipped (the original always calls; the bindings are the port's
//    wiring).
//  * The guard word @ 0x6e6d20 is a bindable slot pointer (the
//    p_convTextureUse16 pattern); unbound (null): the whole guard
//    subsystem is skipped instead of faulting (the original always
//    dereferences a valid .bss word).
//
// UNBOUND in the host (not live render state yet): the stub forwarder in
// native_ports.h:6162 is replaced by a call to impl_SetRendPowDist at
// integration, binding the real __cxa_guard_acquire/__cxa_guard_release (or
// a host-mirror guard) and the guard slot. Until then the byte-exact test
// (tests/set_rend_pow_dist_test.cpp) is the only consumer; it binds
// recording newlib-faithful fixtures.

#pragma once

#include <cstdint>

namespace dgf {

namespace rendpowdist_detail {

// ── The float constants (pool / inline immediates, exact bits) ─────────────
// 0x209e94 (vldr s15 @ 0x209e0c): 0x437A0000 = 250.0f — the lower clamp.
inline constexpr float kPowDistMin = 250.0f;
// 0x209e98 (vldr s14 @ 0x209e10): 0x43FA0000 = 500.0f — the upper clamp.
inline constexpr float kPowDistMax = 500.0f;
// 0x209e9c (vldr s13 @ 0x209e1e): 0x3B03126F = the nearest float to 0.002
// (= 8589935 * 2^-32) — the scale before the 0.75 gate.
inline constexpr float kPowDistScale = 0.002f;
// 0x209e4c (vmov.f32 s15, 0x3f400000): 0.75f — the gate threshold.
inline constexpr float kPowDistGate = 0.75f;

// ── Function seams (the two PLT targets) ───────────────────────────────────
// __cxa_guard_acquire(guard) -> 1 when it marks the static for
// initialization (sets *guard = -1), 0 when already initialized.
using CxaGuardAcquireFn = int32_t (*)(int32_t* guard);
inline CxaGuardAcquireFn s_cxaGuardAcquire = nullptr;  // PLT 0x17bb64
inline void bindCxaGuardAcquire(CxaGuardAcquireFn f) {
    s_cxaGuardAcquire = f;
}

// __cxa_guard_release(guard) — marks the static initialized (*guard = 1).
using CxaGuardReleaseFn = void (*)(int32_t* guard);
inline CxaGuardReleaseFn s_cxaGuardRelease = nullptr;  // PLT 0x17bda8
inline void bindCxaGuardRelease(CxaGuardReleaseFn f) {
    s_cxaGuardRelease = f;
}

// ── Global-data seam ───────────────────────────────────────────────────────
// The cxa guard word of the shared zero-initialized RendPow static
// (object storage 0x6e6d10-0x6e6d1f, never read/written in the ARM port;
// the guard is also referenced by getRendPow(int, float) @ 0x209d2c).
inline int32_t* p_rendPowGuard = nullptr;  // 0x6e6d20
inline void bindRendPowGuard(int32_t* p) { p_rendPowGuard = p; }

}  // namespace rendpowdist_detail

// ── SetRendPowDist (0x209e0d) — the byte-exact port ────────────────────────
// Original: void SetRendPowDist(float). See the header for the full
// instruction-by-instruction trace and the 0.75 gate analysis.
inline void impl_SetRendPowDist(float d) {
    namespace sp = rendpowdist_detail;

    // 0x209e0c/10: s15 = 250.0f (pool), s14 = 500.0f (pool).
    // 0x209e22-2c: vcmpe s0, s15; vmrs; it ge; vmov.ge s15, s0.
    float c = sp::kPowDistMin;
    if (d >= c) c = d;
    // 0x209e32-3c: vcmpe s15, s14; vmrs; it hi; vmov.hi s15, s14.
    if (c > sp::kPowDistMax) c = sp::kPowDistMax;

    // 0x209e46: s16 = s15 * s13 (vmul.f32, one rounding). Never stored —
    // it only feeds the 0.75 gate below.
    const float t = c * sp::kPowDistScale;

    // Unbound guard slot: the original always dereferences 0x6e6d20; a
    // null seam skips the whole guard subsystem instead of faulting
    // (documented hardening; the gate is pure computation).
    if (!sp::p_rendPowGuard) return;

    // 0x209e30: guard read #1; 0x209e40/4a: lsls r2, r3, #31; bpl.
    const int32_t guard0 = *sp::p_rendPowGuard;
    if (guard0 >= 0) {
        // 0x209e7e-82: __cxa_guard_acquire(0x6e6d20).
        const int32_t need = sp::s_cxaGuardAcquire
            ? sp::s_cxaGuardAcquire(sp::p_rendPowGuard)
            : 0;
        if (need != 0) {
            // 0x209e8a-8e: __cxa_guard_release(0x6e6d20) — the empty init.
            if (sp::s_cxaGuardRelease)
                sp::s_cxaGuardRelease(sp::p_rendPowGuard);
        }
        // 0x209e88/92: fall to the 0.75 gate.
    }

    // 0x209e4c-58: s15 = 0.75f; vcmpe s16, s15; vmrs; bpl -> return.
    // Taken iff t >= 0.75f, i.e. iff the clamped c >= 375 (see header).
    if (t >= sp::kPowDistGate) return;

    // ── t < 0.75f: the low power-distance path (0x209e5a-7a) ──────────────
    // 0x209e5a-5e: guard read #2; lsls; bpl.
    const int32_t guard1 = *sp::p_rendPowGuard;
    if (guard1 >= 0) {
        // 0x209e66-6c: r0 = [0x209ea0] (= 0x6e6d20); acquire.
        const int32_t need = sp::s_cxaGuardAcquire
            ? sp::s_cxaGuardAcquire(sp::p_rendPowGuard)
            : 0;
        if (need == 0) return;  // 0x209e6e: beq -> 0x209e60 (RETURN)
        // 0x209e70-7a: vpop; r0 = [0x209ea0]; pop {r4,lr};
        // b.w 0x17bda4 -> `bx pc` -> the release PLT (TAIL CALL).
        if (sp::s_cxaGuardRelease)
            sp::s_cxaGuardRelease(sp::p_rendPowGuard);
        return;
    }
    // 0x209e5e (re-entrant): falls through to 0x209e60.
    return;  // 0x209e60-64: vpop; pop {r4,pc}.
}

}  // namespace dgf
