// src/graphics/title_cursor_anim.h — byte-exact port of the five title/cursor
// animation drivers, all of which share the ONE process-global `frm`
// (32-bit base 0x6d7400):
//
//   impl_title_flush  0x1e63bc  30-frame alpha fade-out (124 -> 0) on the
//                              title_flush sprite; resets frame+goFunc at 30.
//   impl_cursor_out   0x1e6468  10-frame sine-eased cursor fade-out (alpha
//                              top byte 72 -> 0) + two highlight angles.
//   impl_cursor_in    0x1e6564  10-frame sine-eased cursor fade-in (alpha
//                              top byte 8 -> 80) + sel-change tracking + two
//                              highlight angles.
//   impl_title_out    0x1e6688  60-frame title fade-out + slide (alpha 126 ->
//                              0, angle 0x411 -> 0x800).
//   impl_title_in     0x1e67dc  30-frame title fade-in + slide (alpha 4 ->
//                              128, angle 0x16 -> 0x2aa) + settle + SePlay.
//
// Source of truth: Ghidra program `dgf` (ARM Thumb, image base 0x8000). Each
// impl preserves the original's control flow, frame-counter progression, the
// EXACT integer multiply-high/shift arithmetic for the angles and alphas, the
// float pipeline (one2pi -> sinf -> K-multiply -> vcvt.s32.f32 trunc), and the
// observable stores in the original's order.
//
//   GROUND-TRUTH NOTE: the Ghidra decompiler renders the angle/alpha math as
//   fixed-point DIVISIONS (e.g. "(frame * 0x80) / 0x1e"). That is WRONG. The
//   raw disassembly (ground truth) is a `smull` (multiply-high) + `add` +
//   `asr #N` (arithmetic shift by N BITS) idiom. Every constant and shift
//   below was verified instruction-by-instruction against the raw
//   disassembly, and the resulting per-frame values were cross-checked
//   numerically (title_flush alpha 124->0, title_out angle 0x411->0x800,
//   title_in angle 0x16->0x2aa, cursor_out a1 0x66->0x400, etc.).
//
// ── The shared `frm` (ONE seam, used by all 5) ────────────────────────────
// 32-bit base 0x6d7400. Fields these five read/write (original 32-bit offset
// documented per field; the host may lay the struct out with 64-bit pointers —
// the byte-exact contract is WHICH fields, in WHAT order, with WHAT values,
// not the physical frm layout):
//   +0x00  ttlFlushFrame  title_flush frame counter
//   +0x08  spriteTitleA   title sprite A pointer (title_out / title_in)
//   +0x0c  spriteTitleB   title sprite B pointer (title_out / title_in)
//   +0x10  spriteTtlFlush title_flush sprite pointer
//   +0x20  spriteCursor   cursor sprite pointer (cursor_out / cursor_in)
//   +0x24  goFunc         title state machine (0=wait, 2=title_flush)
//   +0x28  curOutFrame    cursor_out frame counter
//   +0x2c  curMode        cursor mode flag
//   +0x30  sel            cursor_in current selection
//   +0x34  selSaved       cursor_in saved (previous) selection
//   +0x38  curInFrame     cursor_in frame counter
//   +0x3c  ttlOutFrame    title_out frame counter
//   +0x40  ttlInFrame     title_in frame counter
//   +0x44  ttlInFlag      title_in settle flag
//
// ── Sprite data layout (per sprite pointer; 32-bit WORD indices) ─────────
//   +0x18  position   (int32)   [title sprites]
//   +0x1c  highlight  (int32)   [cursor]
//   +0x30  alpha word 0 (int32) alpha in the top byte
//   +0x38  alpha word 1 (int32)
//   +0x40  alpha word 2 (int32)
//   +0x48  alpha word 3 (int32)
//   +0x5c  highlight1 (int32)   [cursor]
//   +0x60  highlight2 (int32: the vcvt.s32.f32 result stored by vstr.32 keeps its INTEGER bits) [cursor]
//
// ── Sub-calls (seams) ─────────────────────────────────────────────────────
//   one2pi  0x1b1ba4  int32 -> float radians.
//                C1 = 2*pi/4096 (0x3ac90fdb), C2 = pi (0x40490fdb),
//                C3 = 2*pi (0x40c90fdb).
//   sinf    0x17bfec  float -> float (PLT thunk to libm).
//   SePlay  0x20185c  int32 seId (title_in plays 0x41).

#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include "math.h"   // dgf::gfx::fvcvtzs (vcvt.s32.f32 trunc-toward-zero)

namespace dgf {
namespace tc_anim_detail {

// ── frm: the ONE shared process-global (32-bit base 0x6d7400) ─────────────
struct Frm {
    uint32_t ttlFlushFrame;   // orig +0x00
    void* spriteTitleA;       // orig +0x08 (32-bit ptr in the original)
    void* spriteTitleB;       // orig +0x0c (32-bit ptr in the original)
    void* spriteTtlFlush;     // orig +0x10 (32-bit ptr in the original)
    void* spriteCursor;       // orig +0x20 (32-bit ptr in the original)
    uint32_t goFunc;          // orig +0x24
    uint32_t curOutFrame;     // orig +0x28
    uint32_t curMode;         // orig +0x2c
    uint32_t sel;             // orig +0x30
    uint32_t selSaved;        // orig +0x34
    uint32_t curInFrame;      // orig +0x38
    uint32_t ttlOutFrame;     // orig +0x3c
    uint32_t ttlInFrame;      // orig +0x40
    uint32_t ttlInFlag;       // orig +0x44
};

// The ONE shared frm seam — all five impls read/write through it.
inline Frm* p_frm = nullptr;

// Sub-call seams (unbound -> skipped; the math seams degrade to 0.0f so the
// port never dereferences null).
inline float (*s_one2pi)(int32_t) = nullptr;   // 0x1b1ba4
inline float (*s_sinf)(float)     = nullptr;   // 0x17bfec
inline void  (*s_sePlay)(int32_t) = nullptr;   // 0x20185c

// ── Exact integer helpers (ARM Thumb semantics) ───────────────────────────
static inline uint32_t lsl(uint32_t x, int s) { return x << s; }
static inline int32_t asr(int32_t x, int s) { return x >> s; }  // arithmetic
// High 32 bits of the signed 32x32 -> 64 product (ARM `smull RdHi,RdLo,Rn,Rm`).
static inline int32_t smull_hi(int32_t a, int32_t b) {
    return (int32_t)(((int64_t)a * (int64_t)b) >> 32);
}
// float32 from an exact bit pattern (avoids any decimal-literal rounding).
static inline float f32bits(uint32_t b) {
    float f; std::memcpy(&f, &b, sizeof f); return f;
}

// The multiply-high constants (confirmed from each function's movw/movt).
constexpr int32_t kCttl = (int32_t)0x88888889;   // title angle/alpha
constexpr int32_t kCcur = (int32_t)0x66666667;   // cursor angle
constexpr int32_t kCtin = (int32_t)0xb60b60b7;   // title_in angle
// The K constants (exact float32 bit patterns, confirmed from the literal
// pools that each vldr resolves to).
constexpr uint32_t kTtlOutK = 0x43fb0000;   // 502.0f   (title_out)
constexpr uint32_t kTtlInK  = 0x44048000;   // 530.0f   (title_in)
constexpr uint32_t kCurK1   = 0x45000000;   // 2048.0f  (cursor highlight1)
constexpr uint32_t kCurK2   = 0x45800000;   // 4096.0f  (cursor highlight2)

// ── Sprite word access (32-bit word indices = orig 32-bit offset / 4) ─────
namespace sw {
constexpr int kPos     = 0x18 >> 2;  // 6  position (title)
constexpr int kHilite  = 0x1c >> 2;  // 7  highlight (cursor)
constexpr int kA0      = 0x30 >> 2;  // 12 alpha word 0
constexpr int kA1      = 0x38 >> 2;  // 14 alpha word 1
constexpr int kA2      = 0x40 >> 2;  // 16 alpha word 2
constexpr int kA3      = 0x48 >> 2;  // 18 alpha word 3
constexpr int kHilite1 = 0x5c >> 2;  // 23 highlight1 (int, cursor)
constexpr int kHilite2 = 0x60 >> 2;  // 24 highlight2 (int, cursor)
}

static inline int32_t* words(void* spr) { return reinterpret_cast<int32_t*>(spr); }
static inline float* fwords(void* spr) { return reinterpret_cast<float*>(spr); }

// Set the top byte of the four alpha words to alpha32 (alpha in bits 31:24).
// Mirrors the original's per-word `(orig & ~0xff000000) | alpha32` (the four
// writes are independent with no read in between, so their physical order is
// unobservable; the net state is what matters).
static inline void setAlphas(void* spr, uint32_t alpha32) {
    int32_t* w = words(spr);
    w[sw::kA0] = (w[sw::kA0] & ~0xff000000u) | (int32_t)alpha32;
    w[sw::kA1] = (w[sw::kA1] & ~0xff000000u) | (int32_t)alpha32;
    w[sw::kA2] = (w[sw::kA2] & ~0xff000000u) | (int32_t)alpha32;
    w[sw::kA3] = (w[sw::kA3] & ~0xff000000u) | (int32_t)alpha32;
}

// Seam-call helpers (null-guarded; an unbound math seam degrades to 0.0f).
static inline float one2pi(int32_t a) { return s_one2pi ? s_one2pi(a) : 0.0f; }
static inline float sins(float r)     { return s_sinf ? s_sinf(r) : 0.0f; }

// ═══════════════════════════════════════════════════════════════════════════
// impl_title_flush  (0x1e63bc; 44 insns; body to 0x1e6460)
//
// Raw-disassembly ground truth:
//   0x1e63d0 r3  = frm+0x00 (ttlFlushFrame)
//   0x1e63d4 lr  = frm+0x10 (spriteTtlFlush)
//   0x1e63d8 newFrame = r3 + 1
//   0x1e63dc t = newFrame << 7
//   0x1e63e8 CMP newFrame, 0x1e
//   0x1e63ec smull r2,r1, 0x88888889, t   (r1=hi)
//   0x1e63f0 s = asr(t, 31)
//   0x1e6400 str r10, frm+0x00            STORE ttlFlushFrame = newFrame
//   0x1e6408 r = t + hi
//   0x1e640e alpha_byte = s - asr(r, 4)   (sub asr#4 = 4 bits)
//   0x1e641a alpha_byte += 0x80
//   0x1e6422 alpha32 = alpha_byte << 24
//   0x1e6442-52  four alpha words of spriteTtlFlush = (orig & ~0xff000000)
//                | alpha32
//   0x1e644a-5c  if newFrame == 0x1e: ttlFlushFrame = 0; goFunc = 0
//
// The alpha ramps 124 (newFrame 1) -> 0 (newFrame 30): a 30-frame fade-out.
inline void impl_title_flush() {
    if (p_frm == nullptr) return;
    Frm& f = *p_frm;
    const int32_t newFrame = (int32_t)f.ttlFlushFrame + 1;
    const uint32_t t = lsl((uint32_t)newFrame, 7);
    const int32_t hi = smull_hi(kCttl, (int32_t)t);
    const int32_t s = asr((int32_t)t, 31);
    const uint32_t r = t + (uint32_t)hi;
    const int32_t alpha_byte = s - asr((int32_t)r, 4) + 0x80;
    const uint32_t alpha32 = (uint32_t)alpha_byte << 24;
    f.ttlFlushFrame = (uint32_t)newFrame;                    // 0x1e6400
    if (f.spriteTtlFlush) setAlphas(f.spriteTtlFlush, alpha32);  // 0x1e6442-52
    if (newFrame == 0x1e) {                                  // 0x1e644a-5c
        f.ttlFlushFrame = 0;
        f.goFunc = 0;
    }
}

// ═══════════════════════════════════════════════════════════════════════════
// impl_cursor_out  (0x1e6468; 66 insns; body to 0x1e6556)
//
// Raw-disassembly ground truth:
//   0x1e647c r2  = frm+0x28 (curOutFrame)
//   0x1e6480 r5  = frm+0x20 (spriteCursor)
//   0x1e6484 newFrame = r2 + 1
//   0x1e6486 t = newFrame << 10
//   0x1e6488 str r2, frm+0x28            STORE curOutFrame = newFrame
//   0x1e648c smull r2,r0, 0x66666667, t  (r0=hi)
//   0x1e6490 s = asr(t, 31)
//   0x1e6492 a1 = asr(hi, 2) - s         (rsb asr#2 = 2 bits)
//   0x1e6496 one2pi(a1)                  [seam]
//   0x1e649a sinf(rad1)                  [seam]
//   0x1e649e/aa/4b6  hl1 = vcvt(sinf(rad1) * 2048.0f)
//   0x1e64c2 hl1 += 0x1000
//   0x1e64c6 str hl1, spriteCursor+0x5c  STORE highlight1
//   0x1e64c8 a2 = a1 + 0x400
//   0x1e64cc one2pi(a2)                  [seam]
//   0x1e64d0 sinf(rad2)                  [seam]
//   0x1e6534 vstr.32 of vcvt.s32.f32(sinf(rad2) * 4096.0f), +0x60 STORE highlight2 (the integer bits)
//   0x1e64ee r2 = 0xa - newFrame
//   0x1e64f2 alpha32 = r2 << 27          (top byte = (10-newFrame)<<3)
//   0x1e6538-48  four alpha words = (orig & ~0xff000000) | alpha32
//   0x1e653c-52  if newFrame == 0xa: curOutFrame = 0; curMode = 0
//
// Alpha top byte ramps 72 (newFrame 1) -> 0 (newFrame 10): a 10-frame
// fade-out. a1 ramps 0x66 -> 0x400; a2 = a1 + 0x400 (0x466 -> 0x800).
inline void impl_cursor_out() {
    if (p_frm == nullptr) return;
    Frm& f = *p_frm;
    const int32_t newFrame = (int32_t)f.curOutFrame + 1;
    const uint32_t t = lsl((uint32_t)newFrame, 10);
    const int32_t hi = smull_hi(kCcur, (int32_t)t);
    const int32_t s = asr((int32_t)t, 31);
    const int32_t a1 = asr(hi, 2) - s;
    const int32_t a2 = a1 + 0x400;
    f.curOutFrame = (uint32_t)newFrame;                      // 0x1e6488
    if (f.spriteCursor) {
        int32_t* w = words(f.spriteCursor);
        const float rad1 = one2pi(a1);                       // 0x1e6496
        const float s1 = sins(rad1);                         // 0x1e649a
        w[sw::kHilite1] = gfx::fvcvtzs(s1 * f32bits(kCurK1)) + 0x1000;  // 0x1e64c6
        const float rad2 = one2pi(a2);                       // 0x1e64cc
        const float s2 = sins(rad2);                         // 0x1e64d0
        w[sw::kHilite2] = gfx::fvcvtzs(s2 * f32bits(kCurK2));  // 0x1e6534 (an int store, not a float)
        const uint32_t alpha32 = lsl((uint32_t)(10 - newFrame), 27);    // 0x1e64ee/f2
        setAlphas(f.spriteCursor, alpha32);                  // 0x1e6538-48
    }
    if (newFrame == 0xa) {                                   // 0x1e653c-52
        f.curOutFrame = 0;
        f.curMode = 0;
    }
}

// ═══════════════════════════════════════════════════════════════════════════
// impl_cursor_in  (0x1e6564; 86 insns; body to 0x1e667c)
//
// Raw-disassembly ground truth:
//   0x1e6572 r2 = frm+0x34 (selSaved)
//   0x1e6574 r3 = frm+0x30 (sel)
//   0x1e6576 CMP selSaved, sel
//   DIFFERENT (selSaved != sel):
//     0x1e657a a1 = 0xcc
//     0x1e657c newCurFrame = 1
//     0x1e657e str r3, frm+0x34         selSaved = sel   (acknowledge the change)
//   SAME (selSaved == sel):
//     0x1e6664 r2 = frm+0x38 (curInFrame)
//     0x1e666e newCurFrame = r2 + 1
//     0x1e6670 t = newCurFrame << 11
//     0x1e6672 smull r5,r0, 0x66666667, t (r0=hi)
//     0x1e6676 s = asr(t, 31)
//     0x1e6678 a1 = asr(hi, 2) - s
//   MAIN BODY (both branches):
//     0x1e6582 r5 = frm+0x20 (spriteCursor)
//     0x1e6584-8c pos = (sel != 0) ? 0x186 : 0x14a
//     0x1e6590 str newCurFrame, frm+0x38   STORE curInFrame
//     0x1e659a str pos, spriteCursor+0x1c  STORE highlight
//     0x1e659c one2pi(a1)                 [seam]
//     0x1e65a0 sinf(rad1)                 [seam]
//     0x1e65a4/b4/c0/c4 hl1 = vcvt(sinf(rad1) * 2048.0f) + 0x1000
//     0x1e65d0 str hl1, spriteCursor+0x5c STORE highlight1
//     0x1e65b8 t2 = newCurFrame << 10
//     0x1e65ba smull r8,r0, 0x66666667, t2 (r0=hi)
//     0x1e65be s2 = asr(t2, 31)
//     0x1e65c8 a2 = asr(hi2, 2) - s2
//     0x1e65d2 one2pi(a2)                 [seam]
//     0x1e65d6 sinf(rad2)                 [seam]
//     0x1e6640 vstr.32 s15,[r6,#0x60] after vcvt.s32.f32 s15,s0, +0x60 STORE highlight2 (the integer bits)
//     0x1e65fc alpha32 = newCurFrame << 27  (top byte = newCurFrame<<3)
//     0x1e664c-54  four alpha words = (orig & ~0xff000000) | alpha32
//     0x1e6658-5c  if newCurFrame == 0xa: curInFrame = 0; curMode = 0
//
// Alpha top byte ramps 8 (newCurFrame 1) -> 80 (newCurFrame 10): a 10-frame
// fade-in. SAME-branch a1 ramps 0x199 -> 0x8cc; a2 ramps 0x66 -> 0x400.
// DIFFERENT-branch a1 = 0xcc (204), newCurFrame = 1.
inline void impl_cursor_in() {
    if (p_frm == nullptr) return;
    Frm& f = *p_frm;
    int32_t a1;
    int32_t newCurFrame;
    if ((int32_t)f.selSaved != (int32_t)f.sel) {   // DIFFERENT (0x1e6576 ne)
        a1 = 0xcc;                                 // 0x1e657a
        newCurFrame = 1;                           // 0x1e657c
        f.selSaved = f.sel;                        // 0x1e657e
    } else {                                       // SAME (0x1e6578 eq)
        newCurFrame = (int32_t)f.curInFrame + 1;   // 0x1e6664/6e
        const uint32_t t = lsl((uint32_t)newCurFrame, 11);  // 0x1e6670
        const int32_t hi = smull_hi(kCcur, (int32_t)t);     // 0x1e6672
        const int32_t s = asr((int32_t)t, 31);              // 0x1e6676
        a1 = asr(hi, 2) - s;                              // 0x1e6678
    }
    const int32_t pos = ((int32_t)f.sel != 0) ? 0x186 : 0x14a;  // 0x1e6584-8c
    f.curInFrame = (uint32_t)newCurFrame;                     // 0x1e6590
    if (f.spriteCursor) {
        int32_t* w = words(f.spriteCursor);
        w[sw::kHilite] = pos;                             // 0x1e659a
        const float rad1 = one2pi(a1);                    // 0x1e659c
        const float s1 = sins(rad1);                      // 0x1e65a0
        w[sw::kHilite1] = gfx::fvcvtzs(s1 * f32bits(kCurK1)) + 0x1000;  // 0x1e65d0
        const uint32_t t2 = lsl((uint32_t)newCurFrame, 10);       // 0x1e65b8
        const int32_t hi2 = smull_hi(kCcur, (int32_t)t2);         // 0x1e65ba
        const int32_t s2 = asr((int32_t)t2, 31);                 // 0x1e65be
        const int32_t a2 = asr(hi2, 2) - s2;                    // 0x1e65c8
        const float rad2 = one2pi(a2);                         // 0x1e65d2
        const float s2f = sins(rad2);                          // 0x1e65d6
        w[sw::kHilite2] = gfx::fvcvtzs(s2f * f32bits(kCurK2));  // 0x1e6640 (an int store, not a float)
        const uint32_t alpha32 = lsl((uint32_t)newCurFrame, 27); // 0x1e65fc
        setAlphas(f.spriteCursor, alpha32);                     // 0x1e664c-54
    }
    if (newCurFrame == 0xa) {                                  // 0x1e6658-5c
        f.curInFrame = 0;
        f.curMode = 0;
    }
}

// ═══════════════════════════════════════════════════════════════════════════
// impl_title_out  (0x1e6688; 90 insns; body to 0x1e67d4)
//
// Raw-disassembly ground truth:
//   0x1e669c r3  = frm+0x3c (ttlOutFrame)
//   0x1e66a0 r4  = frm+0x08 (spriteTitleA)
//   0x1e66a4 newFrame = r3 + 1
//   0x1e66a6 t = newFrame << 10
//   0x1e66a8 str r3, frm+0x3c            STORE ttlOutFrame = newFrame
//   0x1e66ac smull r3,r0, 0x88888889, t  (r0=hi)
//   0x1e66b0 s = asr(t, 31)
//   0x1e66b2 r = t + hi
//   0x1e66b4 angle = asr(r, 5) - s + 0x400   (rsb asr#5 = 5 bits)
//   0x1e66bc one2pi(angle)               [seam]
//   0x1e66c0 sinf(rad)                   [seam]
//   0x1e66c4/cc/d2 pos = vcvt(sinf(rad) * 502.0f) - 0x17e
//   0x1e66de str pos, spriteTitleA+0x18  STORE position
//   0x1e66d0 CMP newFrame, 0x3c
//   if newFrame <= 0x3c (alpha path 0x1e66f8):
//     0x1e66f8 t2 = newFrame << 7
//     0x1e6704 smull r11,r9, 0x88888889, t2 (r9=hi)
//     0x1e6708 s2 = asr(t2, 31)
//     0x1e6720 r2 = t2 + hi2
//     0x1e6726 alpha_byte = s2 - asr(r2, 5) + 0x80   (sub asr#5)
//     0x1e6736 alpha32 = alpha_byte << 24
//     four alpha words of spriteTitleA AND spriteTitleB
//     0x1e67b6-7be  if newFrame == 0x3c: ttlOutFrame = 0; goFunc = 0
//   (both paths) spriteTitleB+0x18 = pos - 0x11   (0x1e66e2-f0 / 0x1e67c2-d0)
//
// Angle ramps 0x411 (newFrame 1) -> 0x800 (newFrame 60); alpha 126 -> 0 over
// 60 frames. pos = (int)(sinf(one2pi(angle)) * 502) - 0x17e slides 119 ->
// -382. spriteB+0x18 = pos - 0x11.
inline void impl_title_out() {
    if (p_frm == nullptr) return;
    Frm& f = *p_frm;
    const int32_t newFrame = (int32_t)f.ttlOutFrame + 1;
    f.ttlOutFrame = (uint32_t)newFrame;                      // 0x1e66a8
    const uint32_t t = lsl((uint32_t)newFrame, 10);
    const int32_t hi = smull_hi(kCttl, (int32_t)t);
    const int32_t s = asr((int32_t)t, 31);
    const uint32_t r = t + (uint32_t)hi;
    const int32_t angle = asr((int32_t)r, 5) - s + 0x400;    // 0x1e66b4/b8
    const float rad = one2pi(angle);                         // 0x1e66bc
    const float sn = sins(rad);                              // 0x1e66c0
    const int32_t pos = gfx::fvcvtzs(sn * f32bits(kTtlOutK)) - 0x17e;  // 0x1e66c4-cc-d6-da
    if (f.spriteTitleA) words(f.spriteTitleA)[sw::kPos] = pos;   // 0x1e66de
    if (newFrame <= 0x3c) {                                  // 0x1e66d0/e0
        const uint32_t t2 = lsl((uint32_t)newFrame, 7);
        const int32_t hi2 = smull_hi(kCttl, (int32_t)t2);
        const int32_t s2 = asr((int32_t)t2, 31);
        const uint32_t r2 = t2 + (uint32_t)hi2;
        const int32_t alpha_byte = s2 - asr((int32_t)r2, 5) + 0x80;   // 0x1e6726
        const uint32_t alpha32 = (uint32_t)alpha_byte << 24;          // 0x1e6736
        if (f.spriteTitleA) setAlphas(f.spriteTitleA, alpha32);
        if (f.spriteTitleB) setAlphas(f.spriteTitleB, alpha32);
        if (newFrame == 0x3c) {                              // 0x1e67b6-7be
            f.ttlOutFrame = 0;
            f.goFunc = 0;
        }
    }
    if (f.spriteTitleB) words(f.spriteTitleB)[sw::kPos] = pos - 0x11;  // 0x1e66f0/0x1e67d0
}

// ═══════════════════════════════════════════════════════════════════════════
// impl_title_in  (0x1e67dc; 111 insns; body to 0x1e6936)
//
// Raw-disassembly ground truth:
//   0x1e67f0 r1  = frm+0x40 (ttlInFrame)
//   0x1e67f4 r4  = frm+0x08 (spriteTitleA)
//   0x1e67f8 newFrame = r1 + 1
//   0x1e67fa t = newFrame << 11
//   0x1e67fc str r1, frm+0x40            STORE ttlInFrame = newFrame
//   0x1e6800 smull r1,r2, 0xb60b60b7, t  (r2=hi)
//   0x1e6804 s = asr(t, 31)
//   0x1e6806 r = t + hi
//   0x1e6808 angle = asr(r, 6) - s        (rsb asr#6 = 6 bits)
//   0x1e680c one2pi(angle)                [seam]
//   0x1e6810 sinf(rad)                    [seam]
//   0x1e6814/1c/22/26 pos = 0x280 - vcvt(sinf(rad) * 530.0f)
//   0x1e682e str pos, spriteTitleA+0x18   STORE position
//   0x1e6820 CMP newFrame, 0x1e
//   if newFrame <= 0x1e (alpha path 0x1e685e):
//     0x1e685e t2 = newFrame << 7
//     0x1e686c smull r11,r2, 0x88888889, t2 (r2=hi)
//     0x1e6870 s2 = asr(t2, 31)
//     0x1e6884 r2 = t2 + hi2
//     0x1e688a alpha_byte = asr(r2, 4) - s2   (rsb asr#4 = 4 bits; NO +0x80)
//     0x1e6898 alpha32 = alpha_byte << 24
//     four alpha words of spriteTitleA AND spriteTitleB
//     0x1e690a b 0x1e6836                  -> state machine
//   STATE MACHINE (0x1e6836; runs for ALL frames, both <= and > 0x1e):
//     0x1e6836 flag = frm+0x44 (ttlInFlag)
//     0x1e6842 position = spriteTitleA+0x18   (the value just stored)
//     if flag == 0:
//       0x1e684a-50  if position <= 0x77: ttlInFlag = 1
//       0x1e6852-58  spriteTitleB+0x18 = position - 0x11
//     else (0x1e690c):
//       if flag != 1: spriteTitleB+0x18 = position - 0x11   (0x1e6852)
//       else if flag == 1:
//         if position <= 0x78: spriteTitleB+0x18 = position - 0x11  (0x1e6852)
//         else (0x1e6910-12 not taken):
//           0x1e6918 spriteTitleA+0x18 = 0x78
//           0x1e6920 ttlInFrame = 0
//           0x1e6922 ttlInFlag = 0
//           0x1e6924 goFunc = 2
//           0x1e6926 SePlay(0x41)               [seam]
//           0x1e6934 spriteTitleB+0x18 = 0x78 - 0x11
//
// Angle ramps 0x16 (newFrame 1) -> 0x2aa (newFrame 30) and keeps growing past
// 30; alpha 4 -> 128 over frames 1-30. pos = 0x280 - (int)(sinf(one2pi(angle))
// * 530) slides 623 -> 110 (at angle 0x400) then back up. The title settles:
// ttlInFlag latches at position <= 0x77, and SePlay(0x41) + goFunc = 2 fire
// once position climbs back above 0x78.
inline void impl_title_in() {
    if (p_frm == nullptr) return;
    Frm& f = *p_frm;
    const int32_t newFrame = (int32_t)f.ttlInFrame + 1;
    f.ttlInFrame = (uint32_t)newFrame;                       // 0x1e67fc
    const uint32_t t = lsl((uint32_t)newFrame, 11);
    const int32_t hi = smull_hi(kCtin, (int32_t)t);
    const int32_t s = asr((int32_t)t, 31);
    const uint32_t r = t + (uint32_t)hi;
    const int32_t angle = asr((int32_t)r, 6) - s;            // 0x1e6808
    const float rad = one2pi(angle);                         // 0x1e680c
    const float sn = sins(rad);                              // 0x1e6810
    const int32_t pos = 0x280 - gfx::fvcvtzs(sn * f32bits(kTtlInK));  // 0x1e682a
    if (f.spriteTitleA) words(f.spriteTitleA)[sw::kPos] = pos;  // 0x1e682e
    if (newFrame <= 0x1e) {                                  // 0x1e6820/30
        const uint32_t t2 = lsl((uint32_t)newFrame, 7);
        const int32_t hi2 = smull_hi(kCttl, (int32_t)t2);
        const int32_t s2 = asr((int32_t)t2, 31);
        const uint32_t r2 = t2 + (uint32_t)hi2;
        const int32_t alpha_byte = asr((int32_t)r2, 4) - s2;  // 0x1e688a (NO +0x80)
        const uint32_t alpha32 = (uint32_t)alpha_byte << 24;  // 0x1e6898
        if (f.spriteTitleA) setAlphas(f.spriteTitleA, alpha32);
        if (f.spriteTitleB) setAlphas(f.spriteTitleB, alpha32);
    }
    // State machine (0x1e6836) — runs for ALL frames.
    const int32_t flag = (int32_t)f.ttlInFlag;               // 0x1e6836
    const int32_t position = pos;                            // 0x1e6842
    if (flag == 0) {
        if (position <= 0x77) f.ttlInFlag = 1;               // 0x1e684a-50
        if (f.spriteTitleB) words(f.spriteTitleB)[sw::kPos] = position - 0x11;  // 0x1e6852-58
    } else if (flag != 1) {
        if (f.spriteTitleB) words(f.spriteTitleB)[sw::kPos] = position - 0x11;  // 0x1e690e->852
    } else if (position <= 0x78) {
        if (f.spriteTitleB) words(f.spriteTitleB)[sw::kPos] = position - 0x11;  // 0x1e6912->852
    } else {
        if (f.spriteTitleA) words(f.spriteTitleA)[sw::kPos] = 0x78;  // 0x1e6918
        f.ttlInFrame = 0;                                    // 0x1e6920
        f.ttlInFlag = 0;                                     // 0x1e6922
        f.goFunc = 2;                                        // 0x1e6924
        if (s_sePlay) s_sePlay(0x41);                        // 0x1e6926
        if (f.spriteTitleB) words(f.spriteTitleB)[sw::kPos] = 0x78 - 0x11;  // 0x1e6934
    }
}

}  // namespace tc_anim_detail
}  // namespace dgf
