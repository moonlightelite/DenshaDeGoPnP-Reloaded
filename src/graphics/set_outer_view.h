// src/graphics/set_outer_view.h - the byte-exact port of setOuterView
// (0x1dd89d), the per-frame outer-view (scripted camera macro) driver. It is
// the always-active caller of ViewComSet: it advances the current macro
// segment (ViewMacroID) across route-position segment boundaries as the train
// moves, and applies the current segment's authored camera keyframe via
// ViewComSet (the sibling port, viewcom_set.h) plus SetRendPowDist(250.0f).
//
// Source of truth: Ghidra program `dgf` - setOuterView @ 0x1dd89c (Thumb-2;
// the disassembly lists the entry at 0x1dd89c, 145 instructions, body
// 0x1dd89c-0x1dda95, literal pool 0x1dda96+). The raw disassembly (GROUND
// TRUTH) was re-verified instruction-by-instruction with a second
// disassembler (capstone) on the raw function bytes; the two agree exactly
// for the code body (the pool after 0x1dda96 is data, not code).
//
// -- Signature ----------------------------------------------------------------
// The native_ports.h stub is `setOuterView(void*)`. The original takes ONE
// argument: a ROUTE_POS* (r0) = { int routeID; float dist; } (the current
// train position). Returns void.
//
// -- Decode facts ------------------------------------------------------------
//  - Camera staging block @ 0x6d5748 (word-index = byte/4), shared with
//    ViewComSet:
//      w0  +0x00 int   = staged routeID     (compared vs arg.routeID; written
//                                   by ViewComSet)
//      w1  +0x04 float = staged dist        (compared vs arg.dist; written by
//                                   ViewComSet)
//      w12 +0x30 float = AreaPos            (= fVar1 - |TrainTopOffset|)
//      w13 +0x34 float = TrainTopOffset     (read)
//      w14 +0x38 float = ViewMacroMul       (= distEnd * 0.01f)
//      w48 +0xc0 int   = ViewCommandList    (VIEW_CTR_CMD*, 96-byte records)
//      w49 +0xc4 int   = ViewMacroList      (VIEW_CTR_MACRO*, 48-byte records;
//                                   the guard: ==0 -> return)
//      w50 +0xc8 int   = ViewMacroID        (the current macro segment index)
//  - _RunDir @ 0x6f0458 (int).
//  - Literal pool: 0x1dda98 = 0.01f (0x3c23d70a); 0x1dda9c = 250.0f
//    (0x43c80000); 0x1ddaa0 = 0.0f (0x00000000). vldr mapping:
//      s16 @ 0x1dd8bc [pc,#0x1d8] -> 0x1dda98 = 0.01f
//      s0  @ 0x1dd940 [pc,#0x158] -> 0x1dda9c = 250.0f (increment ->
//            SetRendPowDist)
//      s15 @ 0x1dd9b2 [pc,#0xec]  -> 0x1ddaa0 = 0.0f   (the "no change" path)
//      s0  @ 0x1dda06 [pc,#0x94]  -> 0x1dda9c = 250.0f (decrement ->
//            SetRendPowDist)
//      s14 @ 0x1dda42 [pc,#0x54]  -> 0x1dda98 = 0.01f
//  - VIEW_CTR_MACRO (48 bytes, indexed by ViewMacroID into ViewMacroList):
//      +0x02 int16  cmdIndex  (index into ViewCommandList; <0 -> use macro[0])
//      +0x04 float  distEnd   (segment end distance; advancement compare)
//      +0x08 int    routeID   (segment end route ID)
//      +0x0c float  dist      (segment end distance)
//    Index math: `add lr,id,id,lsl#1 ; add lr,base,lr,lsl#4` = base + id*48.
//  - VIEW_CTR_CMD (96 bytes, indexed by cmdIndex into ViewCommandList):
//    Index math: `add r0,ci,ci,lsl#1 ; add r0,base,r0,lsl#5` = base + ci*96.
//    (The lsl #5 = x32 makes the record 0x60 bytes, matching the ViewComSet
//    port's "VIEW_CTR_CMD table record, 0x60 bytes".)
//  - Callees (seams):
//      0x209104 RilGetRoutePosDistForword (a, b) -> float   [shared seam]
//      0x199160 ALFloat/absf (float) -> float              [shared seam]
//      0x209e0c SetRendPowDist (float)  - called with 250.0f
//      0x1dd0f0 ViewComSet (cmd, routeID, b, c, dist, distEnd) - e (2nd float
//        arg, s1) is the RAW distEnd for ALL three paths. The real difference:
//        increment/decrement pass b = &m.routeID, c = &m.dist (the macro's
//        own fields); apply_current passes b = &arg.routeID, c = &arg.dist (the
//        train-position fields). ViewMacroMul (block+0x38) = distEnd*0.01f is
//        separate (the 0x1dd984/0x1dd9f2/0x1dda5e vmul into s15).
//  - No FMA in this function (only vmul/vsub; no vmla) -> plain float ops.
//  - Control flow (verified against the branch targets):
//      loop_head  : staged match? -> compute_fwd (fVar1) : fVar1 = 0.0f
//      areapos    : areaPos = fVar1 - |TrainTopOffset|; block+0x30 = areaPos
//      areaPos<0  : decrement (ViewMacroID = max(ViewMacroID-1,0))
//                   ViewComSet(cmd, m.routeID, &m.routeID, &m.dist, m.dist,
//                   m.distEnd); SetRendPowDist(250.0f)
//      macro_advance (s0 = re-read block+0x30):
//        distEnd > areaPos : apply_current -> ViewComSet(cmd, m.routeID, arg,
//                        &train.dist, m.dist, m.distEnd*0.01f); RETURN (tail)
//        else              : increment (ViewMacroID += 1)
//                        SetRendPowDist(250.0f)
//                        ViewComSet(cmd, m.routeID, &m.routeID, &m.dist,
//                        m.dist, m.distEnd); goto loop_head
//    The decrement path re-reads block+0x30 (0x1dda0e vldr s0,[r4,#0x30])
//    because the SetRendPowDist literal load (0x1dda06 vldr s0,[pc,#0x94] ->
//    250.0f) clobbers s0; the fall-through path uses the register s0 which
//    already equals block+0x30 (just written), so re-reading is equivalent.

#pragma once

#include <cstdint>

#include "viewcom_set.h"  // viewcom_set_detail (shared block/runDir/ril/absf)

namespace dgf {

namespace set_outer_view_detail {

// VIEW_CTR_MACRO record access (48-byte records indexed by ViewMacroID into
// ViewMacroList = block+0xc4).
inline const uint8_t* macroAt(const uint32_t* blk, int id) {
    const uint32_t base = *reinterpret_cast<const uint32_t*>(blk + 49);  // +0xc4
    return reinterpret_cast<const uint8_t*>(base) + (size_t)id * 0x30;
}
inline int16_t macroCmdIndex(const uint8_t* m) {
    return *reinterpret_cast<const int16_t*>(m + 2);  // +0x02
}
inline float macroDistEnd(const uint8_t* m) {
    return *reinterpret_cast<const float*>(m + 4);  // +0x04
}
inline int32_t macroRouteID(const uint8_t* m) {
    return *reinterpret_cast<const int32_t*>(m + 8);  // +0x08
}
inline float macroDist(const uint8_t* m) {
    return *reinterpret_cast<const float*>(m + 12);  // +0x0c
}

// The ViewCommandList base (block+0xc0) plus cmdIndex * 96 (signed).
inline void* cmdAt(const uint32_t* blk, int32_t cmdIndex) {
    const int32_t base = *reinterpret_cast<const int32_t*>(blk + 48);  // +0xc0
    return reinterpret_cast<void*>(
        static_cast<uint32_t>(base + cmdIndex * 0x60));
}

// ViewComSet @ 0x1dd0f0 (the sibling port) - the keyframe applier.
using ViewComSetFn = void (*)(void* cmd, int32_t a, const int32_t* b,
                              const float* c, float d, float e);
inline ViewComSetFn s_viewComSet = nullptr;  // 0x1dd0f0
inline void bindViewComSet(ViewComSetFn f) { s_viewComSet = f; }

// SetRendPowDist @ 0x209e0c - render power distance setter (called w/ 250.0f).
using SetRendPowDistFn = void (*)(float);
inline SetRendPowDistFn s_setRendPowDist = nullptr;  // 0x209e0c
inline void bindSetRendPowDist(SetRendPowDistFn f) { s_setRendPowDist = f; }

}  // namespace set_outer_view_detail

// impl_setOuterView - byte-exact port of setOuterView @ 0x1dd89c.
inline void impl_setOuterView(void* p) {
    namespace d = set_outer_view_detail;
    namespace v = viewcom_set_detail;
    using v::blkF;
    using v::blkI;

    uint32_t* blk = v::p_block;  // 0x6d5748 (shared camera staging block)
    if (blk == nullptr) return;  // seam unbound: nothing to update

    const int32_t argRouteID = *reinterpret_cast<int32_t*>(p);  // arg+0
    const float argDist =
        *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(p) + 4);

    // 0x1dd8ac-0x1dd8b2 guard: ViewMacroList (block+0xc4) == 0 -> return.
    if (blkI(blk, 49) == 0) return;

    const float kScale = 0.01f;     // literal 0x1dda98
    const float kRendDist = 250.0f; // literal 0x1dda9c
    const void* areaStart = reinterpret_cast<const void*>(0x6d5748u);

    auto ril = [&](const void* x, const void* y) -> float {
        return v::s_rilGetRoutePosDistForword
                   ? v::s_rilGetRoutePosDistForword(x, y)
                   : 0.0f;
    };
    auto absf = [&](float x) -> float {
        return v::s_absf ? v::s_absf(x) : (x < 0.0f ? -x : x);
    };

    while (true) {
        // ── loop_head (0x1dd998): staged-position match check ──────────────
        // 0x1dd998 ldr r2,[r4,#0] ; ldr r3,[r6,#0] ; cmp ; bne 0x1dd8cc ;
        // 0x1dd9a0 vldr s14,[r5,#4] ; vldr s15,[r6,#4] ; vcmpe ; vmrs ; bne
        // 0x1dd8cc -> recompute iff (routeID != staged) || (dist != staged);
        // else 0x1dd9b2: s15 = 0.0f (the "no change" path) -> areapos
        float fVar1;
        if (blkI(blk, 0) != argRouteID || blkF(blk, 1) != argDist) {
            // ── compute_fwd (0x1dd8cc): in-segment run distance ─────────────
            const int32_t runDir = v::p_runDir ? *v::p_runDir : 0;
            if (runDir > 0) {
                // 0x1dd8d6: ril(block+0x0, arg) ; <0 -> 0x1dda7a ril(arg,
                // block+0x0)
                fVar1 = ril(areaStart, p);
                if (fVar1 < 0.0f) fVar1 = ril(p, areaStart);
            } else {
                // 0x1dda14: ril(arg, block+0x0) ; <0 -> 0x1dda2e ril(block+0x0,
                // arg)
                fVar1 = ril(p, areaStart);
                if (fVar1 < 0.0f) fVar1 = ril(areaStart, p);
            }
        } else {
            // 0x1dd9b2 vldr s15,[pc,#0xec] -> 0.0f (the "no change" path)
            fVar1 = 0.0f;
        }

        // ── areapos (0x1dd8f4): AreaPos = fVar1 - |TrainTopOffset| ──────────
        float tto = blkF(blk, 13);      // 0x1dd8f4 vldr s0,[r4,#0x34]
        blkF(blk, 12) = fVar1;          // 0x1dd8f8 vstr s15,[r4,#0x30]
        float ttoAbs = absf(tto);       // 0x1dd8fc bl absf
        float areaPos = fVar1 - ttoAbs; // 0x1dd904 vsub s0,s15,s0
        blkF(blk, 12) = areaPos;        // 0x1dd910 vstr s0,[r4,#0x30]

        if (areaPos < 0.0f) {
            // ── decrement (0x1dd9b8): step back a segment ───────────────────
            const int32_t id = blkI(blk, 50);  // 0x1dd9b8 ViewMacroID
            const int32_t useID = (id > 0) ? (id - 1) : 0;
            blkI(blk, 50) = useID;             // 0x1dd9c8/0x1dd9d6 block+0xc8
            const uint8_t* m = d::macroAt(blk, useID);
            const int32_t cmdIndex = d::macroCmdIndex(m);  // 0x1dd9e4 (int16)
            const float distEnd = d::macroDistEnd(m);      // 0x1dd9dc
            const int32_t mRouteID = d::macroRouteID(m);   // 0x1dd9f0
            const float mDist = d::macroDist(m);           // 0x1dd9ec
            const float vmm = distEnd * kScale;            // 0x1dd9f2 vmul
            blkF(blk, 14) = vmm;                           // 0x1dd9fe block+0x38
            // 0x1dda02 bl ViewComSet(cmd, mRouteID, &mRouteID, &mDist, mDist,
            // distEnd)  [e = RAW distEnd]
            if (d::s_viewComSet)
                d::s_viewComSet(d::cmdAt(blk, cmdIndex), mRouteID, &mRouteID,
                                &mDist, mDist, distEnd);
            // 0x1dda0a bl SetRendPowDist(250.0f)
            if (d::s_setRendPowDist) d::s_setRendPowDist(kRendDist);
        }

        // ── macro_advance (0x1dd916) ────────────────────────────────────────
        // 0x1dda0e re-reads block+0x30 after the decrement's SetRendPowDist
        // literal clobbered s0; in the fall-through path block+0x30 == areaPos
        // so the re-read is identical.
        const float s0AreaPos = blkF(blk, 12);
        const int32_t viewMacroID = blkI(blk, 50);        // 0x1dd916
        const uint8_t* mAdv = d::macroAt(blk, viewMacroID);
        const float distEndAdv = d::macroDistEnd(mAdv);   // 0x1dd92e
        if (distEndAdv > s0AreaPos) {
            // ── apply_current (0x1dda42): TAIL CALL, then return ────────────
            const int32_t cmdIndex = d::macroCmdIndex(mAdv);  // 0x1dda48
            const float distEnd = d::macroDistEnd(mAdv);      // (0x1dd92e s15)
            const int32_t mRouteID = d::macroRouteID(mAdv);   // 0x1dda62
            const float mDist = d::macroDist(mAdv);           // 0x1dda6a
            const float vmm = distEnd * kScale;               // 0x1dda5e vmul
            blkF(blk, 14) = vmm;                              // 0x1dda6e
            // 0x1dda76 b.w ViewComSet(cmd, mRouteID, arg, &train.dist, mDist,
            // distEnd)  [e = RAW distEnd, in s1; s15 held distEnd until the
            // 0x1dda5e vmul wrote s15 = distEnd*0.01f for block+0x38]
            if (d::s_viewComSet)
                d::s_viewComSet(d::cmdAt(blk, cmdIndex), mRouteID,
                    &argRouteID, &argDist, mDist, distEnd);
            return;
        }

        // ── increment (0x1dd93e): step forward a segment ────────────────────
        blkI(blk, 50) = viewMacroID + 1;  // 0x1dd93e/0x1dd944 block+0xc8
        // 0x1dd948 bl SetRendPowDist(250.0f)
        if (d::s_setRendPowDist) d::s_setRendPowDist(kRendDist);
        const int32_t newID = blkI(blk, 50);        // 0x1dd94c
        const uint8_t* m = d::macroAt(blk, newID);
        int16_t cmdIndex16 = d::macroCmdIndex(m);   // 0x1dd960 (u16 load)
        // 0x1dd962-0x1dd968: if cmdIndex < 0 -> use macro[0]'s cmdIndex
        int32_t useID = newID;
        if (cmdIndex16 < 0) {
            useID = 0;
            cmdIndex16 = d::macroCmdIndex(d::macroAt(blk, 0));
        }
        const uint8_t* mUse = d::macroAt(blk, useID);
        const int32_t cmdIndex = cmdIndex16;              // 0x1dd97c sxth
        const float distEnd = d::macroDistEnd(mUse);      // 0x1dd96a
        const int32_t mRouteID = d::macroRouteID(mUse);   // 0x1dd972
        const float mDist = d::macroDist(mUse);           // 0x1dd978
        const float vmm = distEnd * kScale;               // 0x1dd984 vmul
        blkF(blk, 14) = vmm;                              // 0x1dd990
        // 0x1dd97e: if (int16)cmdIndex < 0 -> ViewMacroID = 0
        if ((int16_t)cmdIndex < 0) blkI(blk, 50) = 0;
        // 0x1dd994 bl ViewComSet(cmd, mRouteID, &mRouteID, &mDist, mDist,
        // distEnd)  [e = RAW distEnd]
        if (d::s_viewComSet)
            d::s_viewComSet(d::cmdAt(blk, cmdIndex), mRouteID, &mRouteID,
                            &mDist, mDist, distEnd);
        // (loop back to loop_head 0x1dd998)
    }
}

}  // namespace dgf
