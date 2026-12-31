// src/graphics/check_special_model.h — the byte-exact port of
// CheckSpecialModel (0x1ef279), the per-stage special-model bitmask builder:
// it walks all 16000 model slots (SpecialModel[0..15999] at 0x6d8b60),
// zeroing each slot up front and marking it 1 when the slot id is a
// "special model" — a delete-list member, a stage map-animation record id,
// a stage signal-animation record id, or a member of the move / human /
// reflection / scroll model lists. The seven lookups run in a fixed
// short-circuit order per slot; the first hit marks and skips the rest.
//
// Source of truth: Ghidra program `dgf` — CheckSpecialModel @ 0x1ef279
// (Thumb; the disassembly lists the entry at 0x1ef278, 59 instructions, body
// to 0x1ef304). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
// 001ef278: push {r3,r4,r5,r6,r7,lr}
// 001ef27a: movs r4, #0x0          │ u = 0 (the slot index)
// 001ef27c: ldr r5, [0x001ef308]   │ r5 = *(0x1ef308) — LITERAL POOL (below
//                                  │ the body) = 0x6d8b60 (SpecialModel)
// 001ef27e: mov r6, r4             │ r6 = 0 (the unmark value)
// 001ef280: movs r7, #0x1          │ r7 = 1 (the mark value)
// 001ef282: b 0x001ef290           │ -> slot body
// ── mark / unmark tails ─────────────────────────────────────────────────────
// 001ef284: strb.w r7, [r5,#-0x1]  │ SpecialModel[u] = 1  (MARK; r5 = base+u+1
//                                  │ so [r5-1] is slot u)
// 001ef288: adds r4, #0x1          │ u++   (shared by mark and unmark)
// 001ef28a: cmp.w r4, #0x3e80      │ u == 16000?
// 001ef28e: beq 0x001ef304         │ -> return (pop)
// ── slot body ───────────────────────────────────────────────────────────────
// 001ef290: mov r0, r4             │ r0 = u
// 001ef292: strb.w r6, [r5],#0x1   │ SpecialModel[u] = 0 (UNMARK first, for
//                                  │ EVERY u; r5 post-increments to base+u+1)
// 001ef296: bl 0x0020921c          │ RilOkiCheckDeleteModel(u)
// 001ef29a: cmp r0, #0x0
// 001ef29c: bne 0x001ef284         │ hit -> MARK
// 001ef29e: bl 0x001a1050          │ GetStageMapAnimList() -> r0 (list head)
// 001ef2a2: cbz r0, 0x001ef2be     │ null -> sig scan
// 001ef2a4: ldr r3, [r0,#0x0]      │ id = record[0].model_id (int32 @ +0)
// 001ef2a6: cmp r3, #0x0
// 001ef2a8: blt 0x001ef2be         │ id < 0 (SIGNED) -> sig scan
// 001ef2aa: cmp r4, r3             │ u == id?
// 001ef2ac: beq 0x001ef284         │ -> MARK
// 001ef2ae: mov r3, r0
// 001ef2b0: b 0x001ef2b6
// 001ef2b2: cmp r4, r2             │ u == id?
// 001ef2b4: beq 0x001ef284         │ -> MARK
// 001ef2b6: ldr r2, [r3,#0x10]     │ id = *(int32*)(r3 + 16)  (record 1, 2, ...
//                                  │ — 16-BYTE stride)
// 001ef2b8: adds r3, #0x10         │ r3 += 16
// 001ef2ba: cmp r2, #0x0
// 001ef2bc: bge 0x001ef2b2         │ loop while id >= 0 (SIGNED; negative id
//                                  │ terminates)
// 001ef2be: bl 0x001a1110          │ GetSigAnimTbl() -> r0 (list head)
// 001ef2c2: cbz r0, 0x001ef2da     │ null -> move check
// 001ef2c4: ldrsh.w r3, [r0,#0x0]  │ id = record[0].model_id (s16 @ +0)
// 001ef2c8: adds r2, r3, #0x1
// 001ef2ca: beq 0x001ef2da         │ id == -1 -> move check
// 001ef2cc: cmp r4, r3             │ u == id?
// 001ef2ce: beq 0x001ef284         │ -> MARK
// 001ef2d0: ldrsh.w r3, [r0,#0xc]  │ id = (s16)(r0 + 12)  (record 1, 2, ... —
//                                  │ 12-BYTE stride)
// 001ef2d4: adds r0, #0xc          │ r0 += 12
// 001ef2d6: adds r1, r3, #0x1
// 001ef2d8: bne 0x001ef2cc         │ loop while id != -1
// 001ef2da: mov r0, r4
// 001ef2dc: bl 0x0020924c          │ RilOkiCheckMoveModel(u)
// 001ef2e0: cmp r0, #0x0
// 001ef2e2: bne 0x001ef284         │ hit -> MARK
// 001ef2e4: mov r0, r4
// 001ef2e6: bl 0x002092ac          │ RilOkiCheckHumanModel(u)
// 001ef2ea: cmp r0, #0x0
// 001ef2ec: bne 0x001ef284
// 001ef2ee: mov r0, r4
// 001ef2f0: bl 0x002092dc          │ RilOkiCheckReflectionModel(u)
// 001ef2f4: cmp r0, #0x0
// 001ef2f6: bne 0x001ef284
// 001ef2f8: mov r0, r4
// 001ef2fa: bl 0x0020930c          │ RilOkiCheckScrollModel(u)
// 001ef2fe: cmp r0, #0x0
// 001ef300: beq 0x001ef288         │ miss -> UNMARK tail (u++)
// 001ef302: b 0x001ef284           │ hit -> MARK
// 001ef304: pop {r3,r4,r5,r6,r7,pc}
//
//   Literal pool (verified by hexdump): 0x1ef308 = 60 8B 6D 00 = 0x6d8b60.
//
// Decompiler output (matches; the decompiler's `while (-1 < iVar4)` /
// `psVar6 + 6` strides confirm the 16-byte map-record and 12-byte
// sig-record layouts, and the `*puVar8 = 0` before the checks confirms the
// unconditional up-front zero):
//
//   void CheckSpecialModel(void) {
//     for (int u = 0; u < 16000; ++u) {
//       SpecialModel[u] = 0;
//       bool marked = RilOkiCheckDeleteModel(u) != 0;
//       if (!marked) {
//         int* map = GetStageMapAnimList();
//         if (map) for (int id = *map; id >= 0; id = *(map + 16))
//                  if (u == id) { marked = true; break; }
//         if (!marked) {
//           short* sig = GetSigAnimTbl();
//           if (sig) for (short id = *sig; id != -1; id = *(sig + 12))
//                    if (u == id) { marked = true; break; }
//         }
//         if (!marked)
//           marked =  RilOkiCheckMoveModel(u) != 0 ||
//                     RilOkiCheckHumanModel(u) != 0 ||
//                     RilOkiCheckReflectionModel(u) != 0 ||
//                     RilOkiCheckScrollModel(u) != 0;
//       }
//       if (marked) SpecialModel[u] = 1;
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d8b60  SpecialModel  u8[16000] — WRITTEN: slot u = 0 up front (every
//                                     u), then 1 iff u matched (the decompiler
//                                     and native_globals.h both name it
//                                     `_ZL12SpecialModel`; the base is the
//                                     literal-pool slot @ 0x1ef308).
//
// ── Callee side-effects (verified against their decompilations) ─────────────
//   RilOkiCheckDeleteModel @ 0x20921c: int(int u) — scans
//     GetStageDeleteModelList()'s int16 list (2-byte stride) for u; any
//     negative id ends the scan; returns 1 on a match, 0 otherwise.
//   GetStageMapAnimList @ 0x1a1050: MAP_OKI_ANIM_TAG*() — the active
//     time-mode stage-data +0x20 map-animation list: packed 16-byte
//     MAP_OKI_ANIM_TAG records, model_id (int32) at +0x00, a negative
//     model_id record terminates. Read-only here (no record mutation).
//   GetSigAnimTbl @ 0x1a1110: sig-table head — the stage-data +0x34
//     signal-animation table: 12-byte records (SigAnimRecord), model_id
//     (s16) at +0x00, -1 terminates; only the model_id is consumed by
//     this caller (the five trailing shorts are untouched).
//   RilOkiCheckMoveModel @ 0x20924c: int(int u) — walks 8-byte int16[4]
//     move-model records, matches model_id @ +0x00, returns moving_flag
//     (+0x02) != 0 for the first match (0 if absent); model_id == -1
//     terminates.
//   RilOkiCheckHumanModel @ 0x2092ac: int(int u) — int16-list membership
//     (2-byte stride), negative id ends the scan, 1 on match.
//   RilOkiCheckReflectionModel @ 0x2092dc: int(int u) — same int16-list
//     membership shape as the human model check.
//   RilOkiCheckScrollModel @ 0x20930c: int(int u) — 12-byte int32[3]
//     scroll records, model_id (int32) @ +0x00, negative id ends the scan,
//     1 on match.
//
// ── Porting conventions (matching map_free.h / allmenu_x_button.h) ──────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: per slot
//    u, the exact operation sequence in address order — store 0, then the
//    seven lookups in short-circuit order, then the mark store iff matched.
//  * The 7 callees are SEAMS — bindable function pointers; the host binds
//    them to the native_ports.h targets (RilOki* / Get*List have no stubs
//    yet — the host exposes them through the stage-data accessors at
//    integration); the byte-exact test binds recording fixtures. An unbound
//    seam is treated as a miss (the original's non-zero test never taken).
//  * The one process-global (SpecialModel) is a SEAM: a file-static inline
//    slot pointer.
//  * Hardening (not in the original, noted per site): each inline list walk
//    is capped at 16000 records; the original trusts the authored terminators
//    (a malformed list would read past the table).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::CheckSpecialModel() in native_ports.h:6089 stays no-op; at
//  integration a forwarder calls impl_CheckSpecialModel() as-is (the
//  signature matches the stub: no parameters). The seams are bound there
//  (the SpecialModel mirror in the session state + the seven callees).
//  Until then the byte-exact test (tests/check_special_model_test.cpp) is
//  the only consumer; it supplies recording fixtures for every seam.
#pragma once

#include <cstdint>

#include "map_anim_mod.h"  // dgf::MAP_OKI_ANIM_TAG (the 16-byte map record)

namespace dgf {

namespace check_special_model_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using CheckDeleteModelFn = int (*)(int);         // 0x20921c
inline CheckDeleteModelFn s_rilOkiCheckDeleteModel = nullptr;
inline void bindRilOkiCheckDeleteModel(CheckDeleteModelFn f) {
    s_rilOkiCheckDeleteModel = f;
}

using GetStageMapAnimListFn = MAP_OKI_ANIM_TAG* (*)();  // 0x1a1050
inline GetStageMapAnimListFn s_getStageMapAnimList = nullptr;
inline void bindGetStageMapAnimList(GetStageMapAnimListFn f) {
    s_getStageMapAnimList = f;
}

// The 12-byte signal-animation record (assets/map_data.h SigAnimRecord; this
// caller consumes only the model_id at +0x00).
struct SigAnimRec {
    int16_t modelId;  // +0x00 (-1 = terminator)
    uint8_t pad[10];  // +0x02..+0x0b (the five unconsumed shorts)
};
static_assert(sizeof(SigAnimRec) == 12, "sig anim record stride is 0x0c");

using GetSigAnimTblFn = const SigAnimRec* (*)();  // 0x1a1110
inline GetSigAnimTblFn s_getSigAnimTbl = nullptr;
inline void bindGetSigAnimTbl(GetSigAnimTblFn f) { s_getSigAnimTbl = f; }

using CheckMoveModelFn = int (*)(int);           // 0x20924c
inline CheckMoveModelFn s_rilOkiCheckMoveModel = nullptr;
inline void bindRilOkiCheckMoveModel(CheckMoveModelFn f) {
    s_rilOkiCheckMoveModel = f;
}

using CheckHumanModelFn = int (*)(int);          // 0x2092ac
inline CheckHumanModelFn s_rilOkiCheckHumanModel = nullptr;
inline void bindRilOkiCheckHumanModel(CheckHumanModelFn f) {
    s_rilOkiCheckHumanModel = f;
}

using CheckReflectionModelFn = int (*)(int);     // 0x2092dc
inline CheckReflectionModelFn s_rilOkiCheckReflectionModel = nullptr;
inline void bindRilOkiCheckReflectionModel(CheckReflectionModelFn f) {
    s_rilOkiCheckReflectionModel = f;
}

using CheckScrollModelFn = int (*)(int);         // 0x20930c
inline CheckScrollModelFn s_rilOkiCheckScrollModel = nullptr;
inline void bindRilOkiCheckScrollModel(CheckScrollModelFn f) {
    s_rilOkiCheckScrollModel = f;
}

// ── Global-data seam (bindable slot pointer; 32-bit address in comment) ─────
inline uint8_t* p_specialModel = nullptr;  // 0x6d8b60 (16000 bytes)

}  // namespace check_special_model_detail

// ── CheckSpecialModel (0x1ef279) — the byte-exact port ──────────────────────
// The operations in the ORIGINAL's address order, per slot u. No parameter
// (the original reads only process-globals), so the impl takes none (the
// native_ports.h forwarder calls impl_CheckSpecialModel() as-is).
inline void impl_CheckSpecialModel() {
    namespace csm = check_special_model_detail;
    uint8_t* tbl = csm::p_specialModel;
    constexpr int kSlots = 0x3e80;  // 16000 (cmp.w r4, #0x3e80)
    constexpr int kWalkCap = 0x3e80;  // hardening: see the doc block

    for (int u = 0; u < kSlots; ++u) {
        // 001ef292: strb.w r6, [r5],#1 — SpecialModel[u] = 0 (EVERY u,
        // before the checks).
        if (tbl) tbl[u] = 0;

        bool marked = false;

        // 001ef290/001ef296-9c: RilOkiCheckDeleteModel(u); hit -> mark.
        if (csm::s_rilOkiCheckDeleteModel &&
            csm::s_rilOkiCheckDeleteModel(u) != 0) {
            marked = true;
        } else {
            // 001ef29e-001ef2bc: the map-animation walk — 16-byte records,
            // int32 model_id @ +0, record 0 checked explicitly then stride
            // 16, a negative id (SIGNED) terminates.
            MAP_OKI_ANIM_TAG* map =
                csm::s_getStageMapAnimList ? csm::s_getStageMapAnimList()
                                           : nullptr;
            if (map) {
                int32_t id = map[0].modelId;  // 001ef2a4
                if (id >= 0) {  // 001ef2a6/a8
                    if (u == id) {  // 001ef2aa/ac
                        marked = true;
                    } else {
                        for (int k = 1; k < kWalkCap &&
                             (id = map[k].modelId) >= 0;  // 001ef2b6/ba/bc
                             ++k) {
                            if (u == id) {  // 001ef2b2/b4
                                marked = true;
                                break;
                            }
                        }
                    }
                }
            }
            // 001ef2be-001ef2d8: the signal-animation walk — 12-byte
            // records, s16 model_id @ +0, record 0 checked explicitly then
            // stride 12, id == -1 terminates.
            if (!marked) {
                const csm::SigAnimRec* sig =
                    csm::s_getSigAnimTbl ? csm::s_getSigAnimTbl() : nullptr;
                if (sig) {
                    int16_t id = sig[0].modelId;  // 001ef2c4
                    if (id != -1) {  // 001ef2c8/ca
                        if (u == id) {  // 001ef2cc/ce
                            marked = true;
                        } else {
                            for (int k = 1; k < kWalkCap &&
                                 (id = sig[k].modelId) != -1;  // 001ef2d0/d6/d8
                                 ++k) {
                                if (u == id) {
                                    marked = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            // 001ef2da-001ef302: the four model-list predicates, in order,
            // each `mov r0, r4; bl; cmp #0; bne MARK`.
            if (!marked) {
                if (csm::s_rilOkiCheckMoveModel &&
                    csm::s_rilOkiCheckMoveModel(u) != 0) {
                    marked = true;
                } else if (csm::s_rilOkiCheckHumanModel &&
                           csm::s_rilOkiCheckHumanModel(u) != 0) {
                    marked = true;
                } else if (csm::s_rilOkiCheckReflectionModel &&
                           csm::s_rilOkiCheckReflectionModel(u) != 0) {
                    marked = true;
                } else if (csm::s_rilOkiCheckScrollModel &&
                           csm::s_rilOkiCheckScrollModel(u) != 0) {
                    marked = true;
                }
            }
        }

        // 001ef284: strb.w r7, [r5,#-1] — SpecialModel[u] = 1 (mark tail,
        // only on a hit; the unmark tail 001ef288 leaves the 0 in place).
        if (marked && tbl) tbl[u] = 1;
    }
}

}  // namespace dgf
