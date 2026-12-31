// src/graphics/map_anim_mod_all.h — the byte-exact port of MapAnimModAll
// (0x1ef094), the per-frame "advance every OKI animation record" driver:
// it walks the -1-terminated list of 16-byte MAP_OKI_ANIM_TAG records
// returned by GetStageMapAnimList, advances each record in place (the same
// inlined per-record logic as MapAnimMod), then runs MotAnimAll() and — if
// GetStageAnimFunc() returns a non-null code* — tail-calls it (`bx r0`).
//
// Source of truth: Ghidra program `dgf` — MapAnimModAll @ 0x1ef094 (37
// instructions, body to 0x1ef0f4). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
// 001ef096: bl  GetStageMapAnimList  r0 = list head
// 001ef09a: cbz r0, 0x1ef0ee        if null → return (nothing else runs)
// 001ef09c: ldr r3, [r0]            r3 = record[0].model_id
// 001ef09e: cmp r3, #0
// 001ef0a0: itt ge
// 001ef0a2: add.ge r0, #0x10        r0 → record 1 (ADVANCE FIRST)
// 001ef0a4: mov.ge r5, #0
// 001ef0a6: blt 0x1ef0e4           if model_id[0] < 0 → tail (no record
//                                  processed; model_id is signed-compared)
// ┌001ef0a8: ldr r3, [r0, #-0xc]   LOOP: record P is at r0-0x10 (NEGATIVE
// │001ef0ac: cbz r3, 0x1ef0dc      offsets — r0 already points at the NEXT
// │001ef0ae: ldr r2, [r0, #-0x4]        record); P.sequence_table
// │001ef0b2: cmp r2, #0
// │001ef0b4: add.w r1, r2, #1   r1 = frame_index + 1 (32-bit, wraps)
// │001ef0b8: blt 0x1ef0dc       if frame_index < 0 (SIGNED) → advance
// │001ef0ba: ldr r2, [r0, #-0x8]   P.sequence_index
// │001ef0be: str r1, [r0, #-0x4]  P.frame_index = frame_index + 1  (the
// │001ef0c2: adds r4, r2, #1      WRITE-BACK happens BEFORE the limit read)
// │001ef0c4: add.w r3, r3, r2, lsl #3   r3 = seq_table + seq*8
// │001ef0c8: ldr r2, [r3, #0x4]  r2 = seq[seq].frame_limit
// │001ef0ca: cmp r1, r2
// │001ef0cc: ble 0x1ef0dc       if (frame_index+1) <= limit (SIGNED,
// │001ef0ce: ldr r3, [r3, #0xc]          strict) → no advance
// │                                r3 = seq[seq+1].frame_limit = the WRAP
// │                                SENTINEL (the +0xc of the CURRENT seq
// │                                record overlaps the next record's limit)
// │001ef0d0: stmdb r0, {r4, r5}  P.sequence_index = seq + 1  (STORE 1:
// │                                [r0-0x8]); P.frame_index = 0  (STORE 2:
// │                                [r0-0x12]) — the ascending-register-order
// │                                store keeps this order
// │001ef0d4: cmp r3, #0
// │001ef0d6: it lt
// │001ef0d8: strlt r5, [r0, #-8]  if sentinel < 0 (SIGNED):
// │                                P.sequence_index = 0  (STORE 3, the wrap
// │                                reset — a separate strlt)
// │001ef0dc: ldr r3, [r0], #0x10 r3 = model_id of the NEXT record;
// │001ef0e0: cmp r3, #0          r0 → the record after that
// │001ef0e2: bge 0x1ef0a8       loop while model_id >= 0
// └001ef0e4: bl MotAnimAll
// 001ef0e8: bl  GetStageAnimFunc   r0 = code* (or null)
// 001ef0ec: cbz r0, 0x1ef0ee      if null → return (NO tail call)
// 001ef0ee: pop {r4, r5, r6, lr}
// 001ef0f2: bx r0                  the INDIRECT TAIL CALL
//
// ── Seams (the map_cancel.h convention) ────────────────────────────────────
//  * GetStageMapAnimList @ 0x1a1050 — returns the list head (MAP_OKI_ANIM_TAG*);
//    a null head returns immediately. Unbound: the function returns at once
//    (as if the list were null — the null-guard).
//  * MotAnimAll @ 0x1ffa88 — run after the walk. Unbound: skipped.
//  * GetStageAnimFunc @ 0x1a10d0 — returns a code* (or null). Unbound: null.
//  * The indirect tail call (bx r0 @ 0x1ef0f2): the non-null GetStageAnimFunc
//    result. Modelled as its own bindable seam (void (*)); invoked ONLY when
//    GetStageAnimFunc returned non-null. Unbound: skipped.
//  * No direct process-globals and no float: the walk touches only the
//    returned list, and the per-record advance is INLINED (not a call to
//    MapAnimMod), exactly as in the original.

#pragma once

#include <cstdint>

#include "map_anim_mod.h"  // dgf::MAP_OKI_ANIM_TAG + MapOkiAnimSequence

namespace dgf {

namespace mapanimmodall_detail {

// GetStageMapAnimList @ 0x1a1050 — the -1-terminated record list head.
using GetStageMapAnimListFn = MAP_OKI_ANIM_TAG* (*)();
inline GetStageMapAnimListFn s_getStageMapAnimList = nullptr;  // 0x1a1050
inline void bindGetStageMapAnimList(GetStageMapAnimListFn f) {
    s_getStageMapAnimList = f;
}

// MotAnimAll @ 0x1ffa88 — the post-walk animation update.
using MotAnimAllFn = void (*)();
inline MotAnimAllFn s_motAnimAll = nullptr;  // 0x1ffa88
inline void bindMotAnimAll(MotAnimAllFn f) { s_motAnimAll = f; }

// GetStageAnimFunc @ 0x1a10d0 — returns the stage anim code* (or null).
using GetStageAnimFuncFn = void* (*)();
inline GetStageAnimFuncFn s_getStageAnimFunc = nullptr;  // 0x1a10d0
inline void bindGetStageAnimFunc(GetStageAnimFuncFn f) {
    s_getStageAnimFunc = f;
}

// The indirect tail call (bx r0 @ 0x1ef0f2): the non-null GetStageAnimFunc
// result. The port invokes this seam when (and only when) GetStageAnimFunc
// returned non-null.
using StageAnimTailFn = void (*)();
inline StageAnimTailFn s_stageAnimTail = nullptr;  // 0x1ef0f2
inline void bindStageAnimTail(StageAnimTailFn f) { s_stageAnimTail = f; }

// DGF_MAPANIM_SIM: the counters advance once per SIM frame (mapanimstage::simStep, main.cpp after the event pass) instead of once per BUILT frame inside rend_map.h: the original's MapAnimModAll
// runs once per GameTask frame in RendMap 0x209784 (every logic frame while _MapRendFlag is set), so the phase of a render-skipping harness (DGF_RENDER_SKIP_UNARMED builds only the frames a
// window needs) follows the sim tick like the original's. The wrapper below lets only simStep's call through while the mode is on.
inline bool g_simDriven = false;
inline bool g_inSimStep = false;

}  // namespace mapanimmodall_detail

// ── MapAnimModAll (0x1ef094) — the byte-exact port ─────────────────────────
// Original: void MapAnimModAll(). No parameters (all state flows through
// the GetStageMapAnimList global); the walk mutates the records in place.
inline void impl_MapAnimModAll() {
    namespace ma = mapanimmodall_detail;

    // 0x1ef096-9a: r0 = GetStageMapAnimList(); if null → return.
    MAP_OKI_ANIM_TAG* rec =
        ma::s_getStageMapAnimList ? ma::s_getStageMapAnimList() : nullptr;
    if (rec == nullptr) return;

    // 0x1ef09c-a6: the initial guard — model_id[0] >= 0 (SIGNED) before any
    // record is processed; the original advances past record 0 first, then
    // re-enters the loop body which addresses the record at the negative
    // offsets (r0 - 0x10). The equivalent C++ loop:
    if (rec->modelId >= 0) {
        for (;;) {
            // 0x1ef0a8-c8: the per-record advance (record P = `rec` here).
            const MapOkiAnimSequence* seqTable = rec->sequenceTable;  // [r0-0xc]
            if (seqTable != nullptr) {  // 0x1ef0ac: cbz
                const int32_t fi = rec->frameIndex;  // [r0-0x4]
                const int32_t nf =
                    static_cast<int32_t>(static_cast<uint32_t>(fi) + 1u);  // 0x1ef0b4
                if (fi >= 0) {  // 0x1ef0b2/b8: SIGNED
                    const int32_t si = rec->sequenceIndex;  // [r0-0x8]
                    // 0x1ef0be: WRITE-BACK FIRST (before the limit read).
                    rec->frameIndex = nf;
                    const int32_t limit = seqTable[si].frameLimitOrDuration;  // [r3+4]
                    // 0x1ef0ca/cc: SIGNED, strict (frame_index+1) > limit.
                    if (nf > limit) {
                        // 0x1ef0ce: the wrap sentinel = the +0xc word of the
                        // CURRENT sequence record (= seq[si+1].limit).
                        const int32_t sentinel =
                            seqTable[si + 1].frameLimitOrDuration;
                        // 0x1ef0d0: stmdb {r4,r5} — STORE 1: sequence_index =
                        // seq + 1; STORE 2: frame_index = 0.
                        rec->sequenceIndex = si + 1;
                        rec->frameIndex = 0;
                        // 0x1ef0d4-d8: strlt — STORE 3 (the wrap reset):
                        // sequence_index = 0, only when the sentinel < 0.
                        if (sentinel < 0) rec->sequenceIndex = 0;
                    }
                }
            }
            // 0x1ef0dc-e2: read the NEXT record's model_id, advance, loop
            // while model_id >= 0 (SIGNED).
            rec = rec + 1;
            if (rec->modelId < 0) break;
        }
    }

    // 0x1ef0e4: MotAnimAll() — after the walk, always (when the list lived).
    if (ma::s_motAnimAll) ma::s_motAnimAll();

    // 0x1ef0e8-ec: r0 = GetStageAnimFunc(); if null → return.
    void* fn = ma::s_getStageAnimFunc ? ma::s_getStageAnimFunc() : nullptr;
    if (fn != nullptr) {
        // 0x1ef0f2: bx r0 — the indirect tail call.
        if (ma::s_stageAnimTail) ma::s_stageAnimTail();
    }
}

}  // namespace dgf
