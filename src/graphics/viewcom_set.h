// src/graphics/viewcom_set.h - the byte-exact port of ViewComSet (0x1dd0f1),
// the outer-view camera keyframe resolver. It stages the four ROUTE_POS /
// scalar inputs into the camera block (0x6d5748) and, if the staged
// AreaRoutepos does not already match the inputs, recomputes the in-segment
// run distance fVar1 (via RilGetRoutePosDistForword in the _RunDir
// direction). It then linearly interpolates the authored camera keyframe pair
// (the VIEW_CTR_CMD table record, 0x60 bytes) over the normalised in-segment
// fraction (1/distEnd) into the camera output words (_CameraRunMove /
// _CameraMove / _CameraOfs / _CameraScale / _CameraRoll).
//
// Source of truth: Ghidra program `dgf` - ViewComSet @ 0x1dd0f0 (Thumb; the
// disassembly lists the entry at 0x1dd0f0, 142 instructions, body to
// 0x1dd306, literal pool at 0x1dd308). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction.
//
// -- REAL signature (6 args) ------------------------------------------------
// The native_ports.h stub `ViewComSet(void*,void*,void*,float)` is INCOMPLETE.
// The prologue reads r0, r1, r2, r3, s0, s1 (the disassembly shows `vldr.32
// s15,[r3]` and `vmov.f32 s16,s1` before any bl), so the original takes FOUR
// pointers + TWO floats. From the sole caller (setOuterView @ 0x1dd994):
//   r0 = VIEW_CTR_CMD*  (ViewCommandList + cmd*0x60)
//   r1 = ROUTE_POS*     (macro.routePos value)         -> block+0x00
//   r2 = ROUTE_POS**    (&macro.routePos field)        -> *r2 -> block+0x18
//   r3 = float**        (&macro.f12c field)            -> *r3 -> block+0x1c
//   s0 = float         (macro.f12c value)              -> block+0x04
//   s1 = float         (macro.distEnd value)           -> the 1/e normaliser
// The impl below uses this 6-arg form; the central forwarder must pass all six.
//
// -- Decode facts ------------------------------------------------------------
//  - Camera block @ 0x6d5748 (word-index = byte/4):
//      w0  +0x00 int   = r1 (routePos ptr)
//      w1  +0x04 float = s0 (f12c)
//      w6  +0x18 int   = *r2 (routePos ptr)
//      w7  +0x1c float = *r3 (f12c)
//      w12 +0x30 float = AreaPos
//      w13 +0x34 float = TrainTopOffset (read)
//      w14 +0x38 float = ViewMacroMul   (read)
//      w16..w47        = camera outputs (see the vstr list below)
//      w26 +0x68 int   = r1 (routePos ptr, stored twice: w26 and w32)
//      w32 +0x80 int   = r1 (routePos ptr)
//  - Literals: pool 0x1dd308 = 0.0f (the matched-path fVar1); pool 0x1dd30c =
//    0x6d5760 = &AreaRoutepos (block+0x18); &AreaStartRoutepos = 0x6d5748.
//  - _RunDir @ 0x6f0458 (int). The VFP `vldr.32 s7,[r6]; vcvt.f32.s32 s7,s7`
//    is exactly (float)(int32)_RunDir.
//  - fVar2 = 1.0f / s1 (the distEnd normaliser), `vdiv.f32 s1,s1,s16` after
//    `vmov.f32 s1, 0x3f800000` (= 1.0f).
//  - Every `vmla.f32 sD,sA,sB` is a CHAINED multiply-add (round(round(a*b) + c)) -> dgf::vmlaf (src/graphics/vmla.h; it was a single-rounding fmaf until 2026-11-11).
//  - _RunDir branch: _RunDir>0 starts RilGet(&AreaStart,&AreaRoute) and the
//    _RunDir<=0 path starts RilGet(&AreaRoute,&AreaStart); if the first result
//    is negative each retries with the args swapped (verified: 0x1dd12c-0x1dd148
//    and 0x1dd2cc-0x1dd2f6). No other global is passed to RilGet.
#pragma once
#include "vmla.h"

#include <cmath>
#include <cstdint>

namespace dgf {
namespace viewcom_set_detail {

// RilGetRoutePosDistForword @ 0x209104 - (a, b) -> float.
using RilGetRoutePosDistForwordFn = float (*)(const void* a, const void* b);
inline RilGetRoutePosDistForwordFn s_rilGetRoutePosDistForword = nullptr;  // 0x209104
inline void bindRilGetRoutePosDistForword(RilGetRoutePosDistForwordFn f) {
    s_rilGetRoutePosDistForword = f;
}

// absf @ 0x199160 - (float) -> float.
using AbsFFn = float (*)(float);
inline AbsFFn s_absf = nullptr;  // 0x199160
inline void bindAbsf(AbsFFn f) { s_absf = f; }

// Data seams (original globals).
inline uint32_t* p_block = nullptr;   // 0x6d5748 camera staging block (words)
inline int32_t* p_runDir = nullptr;   // 0x6f0458 _RunDir
inline void bindBlock(uint32_t* p) { p_block = p; }
inline void bindRunDir(int32_t* p) { p_runDir = p; }

// Block word accessors (word = byte offset / 4).
inline float& blkF(uint32_t* blk, int word) {
    return *reinterpret_cast<float*>(blk + word);
}
inline int32_t& blkI(uint32_t* blk, int word) {
    return *reinterpret_cast<int32_t*>(blk + word);
}

}  // namespace viewcom_set_detail

// impl_ViewComSet - byte-exact port of ViewComSet @ 0x1dd0f0. See the header
// comment for the 6-arg signature (the native_ports.h stub is 4-arg and is
// incomplete).
inline void impl_ViewComSet(void* cmd, int32_t a, const int32_t* b, const float* c, float d, float e) {
    namespace detail = viewcom_set_detail;
    using detail::blkF;
    using detail::blkI;

    uint32_t* blk = detail::p_block;
    const float* cm = static_cast<const float*>(cmd);
    const int32_t bInt = *b;      // ldr r2,[r2]  -> macro/train routeID
    const float cFloat = *c;      // vldr s15,[r3] -> macro/train dist
    const int32_t aWord = a;      // r1 -> routeID value (written to block+0x0)

    // ── Prologue (0x1dd0fe-0x1dd118) ────────────────────────────────────────
    // 001dd104 str r1,[r4,#0] ; 001dd108 vstr s0,[r4,#4] ; 001dd112 vmov s16,s1
    // 001dd116 str r2,[r4,#0x18] ; 001dd118 vstr s15,[r4,#0x1c]
    blkI(blk, 0) = aWord;
    blkF(blk, 1) = d;
    float s15 = cFloat;
    float s16 = e;
    blkI(blk, 6) = bInt;
    blkF(blk, 7) = s15;

    // 001dd110 cmp r2,r1 ; 001dd11c beq 0x1dd2b6  -> matched check
    // 001dd2b6 vcmpe s15,s0 ; bne 0x1dd120 -> matched iff (bInt==a) && (cFloat==d)
    if (bInt == aWord && cFloat == d) {
        // 001dd2c2 vldr s15,[pc,#0x44] -> 0.0f ; 001dd2ca b 0x1dd14c
        s15 = 0.0f;
        goto areapos;
    }

    // ── _RunDir branch (0x1dd120) ───────────────────────────────────────────
    {
        const int32_t runDir = detail::p_runDir ? *detail::p_runDir : 0;
        auto ril = [&](const void* x, const void* y) -> float {
            return detail::s_rilGetRoutePosDistForword
                       ? detail::s_rilGetRoutePosDistForword(x, y)
                       : 0.0f;
        };
        const void* areaStart = reinterpret_cast<const void*>(0x6d5748u);
        const void* areaRoute = reinterpret_cast<const void*>(0x6d5760u);
        if (runDir > 0) {
            // 001dd138 ril(&Start,&Route) ; <0 -> 0x1dd2f8 ril(&Route,&Start)
            float f = ril(areaStart, areaRoute);
            if (f < 0.0f) f = ril(areaRoute, areaStart);
            s15 = f;  // 0x1dd148 vmov s15,s0
        } else {
            // 001dd2d2 ril(&Route,&Start) ; <0 -> 0x1dd2ee ril(&Start,&Route)
            float f = ril(areaRoute, areaStart);
            if (f < 0.0f) f = ril(areaStart, areaRoute);
            s15 = f;  // 0x1dd2f2 vmov s15,s0
        }
    }

areapos:
    // ── AreaPos computation + camera lerp (0x1dd14c-0x1dd2b0) ──────────────
    // Transcribed in exact instruction order; VFP registers kept as locals.
    // 001dd14c vldr s0,[r4,#0x34]  -> s0 = TrainTopOffset
    float s0 = blkF(blk, 13);
    // 001dd150 vstr s15,[r4,#0x30] -> AreaPos = fVar1
    blkF(blk, 12) = s15;
    // 001dd154 bl absf
    s0 = detail::s_absf ? detail::s_absf(s0) : (s0 < 0.0f ? -s0 : s0);
    // 001dd158 vmov s1,0x3f800000 (1.0f) ; 001dd15c vldr s14,[r5]
    float s1 = 1.0f;
    float s14 = cm[0];
    // 001dd160 vdiv s1,s1,s16  -> fVar2 = 1.0f / e
    s1 = 1.0f / s16;
    // 001dd164 vldr s18,[r5,#8] ; 001dd168 vldr s15,[r4,#0x38] (ViewMacroMul)
    float s18 = cm[2];
    s15 = blkF(blk, 14);
    // 001dd16c vldr s12,[r4,#0x30] (= fVar1) ; 001dd170 vldr s13,[r5,#0x10]
    float s12 = blkF(blk, 12);
    float s13 = cm[4];
    // 001dd174 vsub s18,s18,s14 -> C2-C0 ; 001dd178 vldr s16,[r5,#0x30]
    s18 = s18 - s14;
    float s16b = cm[12];
    // 001dd17c vsub s0,s12,s0 -> fVar1 - |TTO|
    s0 = s12 - s0;
    // 001dd180 vldr s20,[r5,#0x14] ; 001dd184 vmul s18,s18,s15
    float s20 = cm[5];
    s18 = s18 * s15;
    // 001dd188 vldr s19,[r5,#0x18] ; 001dd18c vmul s14,s14,s15
    float s19 = cm[6];
    s14 = s14 * s15;
    // 001dd190 vldr s2,[r5,#0x34] ; 001dd194 vldr s3,[r5,#0x38]
    float s2 = cm[13];
    float s3 = cm[14];
    // 001dd198 vsub s16,s16,s13 -> C12-C4 ; 001dd19c vmul s18,s1,s18
    s16b = s16b - s13;
    s18 = s18 * s1;
    // 001dd1a0 vldr s17,[r5,#4] ; 001dd1a4 vldr s7,[r6] (bits of _RunDir)
    float s17 = cm[1];
    float s7 = (float)(detail::p_runDir ? *detail::p_runDir : 0);
    // 001dd1a8 vldr s4,[r5,#0xc] ; 001dd1ac vmla s14,s0,s18
    float s4 = cm[3];
    s14 = dgf::vmlaf(s0, s18, s14);
    // 001dd1b0 vsub s2,s2,s20 -> C13-C5 ; 001dd1b4 vsub s3,s3,s19 -> C14-C6
    s2 = s2 - s20;
    s3 = s3 - s19;
    // 001dd1b8 vldr s8,[r4,#4] (= d) ; 001dd1bc vmul s16,s1,s16
    float s8 = d;
    s16b = s16b * s1;
    // 001dd1c0 vmul s2,s1,s2 ; 001dd1c4 vmul s3,s1,s3
    s2 = s2 * s1;
    s3 = s3 * s1;
    // 001dd1c8 vldr s6,[r5,#0x20] ; 001dd1cc vldr s10,[r5,#0x24]
    float s6 = cm[8];
    float s10 = cm[9];
    // 001dd1d0 vcvt s7,s7 -> (float)(int32)_RunDir (already done above)
    // 001dd1d4 vsub s4,s4,s17 -> C3-C1 ; 001dd1d8 vldr s5,[r5,#0x40]
    s4 = s4 - s17;
    float s5 = cm[16];
    // 001dd1dc vldr s9,[r5,#0x44] ; 001dd1e0 vmov s21,s8 (= d)
    float s9 = cm[17];
    float s21 = s8;
    // 001dd1e4 vmla s13,s0,s16 ; 001dd1e8 vmla s21,s14,s7
    s13 = dgf::vmlaf(s0, s16b, s13);
    s21 = dgf::vmlaf(s14, s7, s21);
    // 001dd1ec vmla s20,s0,s2 ; 001dd1f0 vmla s19,s0,s3
    s20 = dgf::vmlaf(s0, s2, s20);
    s19 = dgf::vmlaf(s0, s3, s19);
    // 001dd1f4 vmul s4,s4,s15 (VMM) ; 001dd1f8 vsub s5,s5,s6 -> C16-C8
    s4 = s4 * s15;
    s5 = s5 - s6;
    // 001dd1fc vsub s9,s9,s10 -> C17-C9 ; 001dd200 ldr r3,[r4,#0] (= aWord)
    s9 = s9 - s10;
    const int32_t r3 = blkI(blk, 0);
    // 001dd202 vmul s4,s1,s4 ; 001dd206 vmul s5,s1,s5 ; 001dd20a vmul s9,s1,s9
    s4 = s4 * s1;
    s5 = s5 * s1;
    s9 = s9 * s1;
    // 001dd20e vldr s12,[r5,#0x28] ; 001dd212 vldr s11,[r5,#0x48]
    s12 = cm[10];
    float s11 = cm[18];
    // ── First store batch (0x1dd216-0x1dd24a) ──
    blkF(blk, 16) = s18;  // +0x40
    blkF(blk, 27) = s21;  // +0x6c
    // 001dd21e vmul s15,s17,s15 -> C1*VMM
    s15 = s17 * s15;
    blkF(blk, 17) = s4;   // +0x44
    blkF(blk, 38) = s13;  // +0x98
    blkF(blk, 18) = s16b; // +0x48
    blkF(blk, 39) = s20;  // +0x9c
    blkF(blk, 19) = s2;   // +0x4c
    blkF(blk, 40) = s19;  // +0xa0
    blkF(blk, 20) = s3;   // +0x50
    blkF(blk, 22) = s5;   // +0x58
    blkF(blk, 12) = s0;   // +0x30 AreaPos (corrected)
    blkF(blk, 23) = s9;   // +0x5c
    blkI(blk, 26) = r3;   // +0x68
    // 001dd24c-0x1dd258 reloads for the scale/roll lerp
    s13 = cm[20];
    s14 = cm[22];
    s3 = cm[21];
    s2 = cm[23];
    // 001dd25c vsub s11,s11,s12 -> C18-C10
    s11 = s11 - s12;
    // 001dd260 vmla s15,s0,s4 ; 001dd264 vsub s3,s3,s13 -> C21-C20
    s15 = dgf::vmlaf(s0, s4, s15);
    s3 = s3 - s13;
    // 001dd268 vsub s4,s2,s14 -> C23-C22 ; 001dd26c vmul s11,s1,s11
    s4 = s2 - s14;
    s11 = s11 * s1;
    // 001dd270 vmla s6,s0,s5 ; 001dd274 vmul s5,s1,s3
    s6 = dgf::vmlaf(s0, s5, s6);
    s5 = s1 * s3;
    // 001dd278 vmul s1,s1,s4 -> roll slope
    s1 = s1 * s4;
    // 001dd27c vmla s8,s15,s7 ; 001dd280 vmla s10,s0,s9
    s8 = dgf::vmlaf(s15, s7, s8);
    s10 = dgf::vmlaf(s0, s9, s10);
    // 001dd284 vmla s12,s0,s11 ; 001dd288 vmla s13,s5,s0 (_CameraScale)
    s12 = dgf::vmlaf(s0, s11, s12);
    s13 = dgf::vmlaf(s5, s0, s13);
    // 001dd28c vmla s14,s1,s0 (_CameraRoll)
    s14 = dgf::vmlaf(s1, s0, s14);
    // ── Second store batch (0x1dd294-0x1dd2b0) ──
    blkF(blk, 24) = s11;  // +0x60
    blkF(blk, 33) = s8;   // +0x84
    blkF(blk, 42) = s6;   // +0xa8
    blkF(blk, 43) = s10;  // +0xac
    blkF(blk, 44) = s12;  // +0xb0
    blkI(blk, 32) = r3;   // +0x80
    blkF(blk, 46) = s13;  // +0xb8 _CameraScale
    blkF(blk, 47) = s14;  // +0xbc _CameraRoll
}

}  // namespace dgf
