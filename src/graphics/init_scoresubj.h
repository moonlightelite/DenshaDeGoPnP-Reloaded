// src/graphics/init_scoresubj.h — the byte-exact port of initScoresubj
// (0x1d6cc1), the one-time rebuild of the 24-entry scoresubj SoA queue:
// it destroys the live sprites of every slot whose recA word is non-null
// (a 23-iteration walk, k = 0..22 — the walk end 0x6d5008 == &recA[23]
// EXCLUDES slot 23; per slot: cancelSprite(&recA[k]),
// cancelSprMove(&moveA[k]), cancelSprite(&recB[k]), cancelSprMove(&moveB[k]),
// state[k] = 0), stamps count (0x6d506c) = 0x18 and done24 (0x6d5070) = 0,
// then for k = 0..23: seeds the local _regsprite (0x5be388: w1 = 0x50,
// the 8-byte d8 at w4/w5 = {0x00808080, 0x00000000}), claims two fast
// sprites from txm id 0x2f (head from gamespman word 0 at 0x6d4b94) —
// recA[k] and recB[k] — and two slowdown moves over each sprite's +0x18/
// +0x1c words (args (-0x21,-0x21) and (-0x1d,-0x1d), factor 0.2f) —
// moveA[k] and moveB[k] — and resets state[k] = 1, fade[k] = 0,
// decay[k] = 0.
//
// Source of truth: Ghidra program `dgf` — initScoresubj @ 0x1d6cc1 (Thumb;
// the disassembly lists the entry at 0x1d6cc0, 88 instructions, body to
// 0x1d6de4, the literal pool at 0x1d6de8). Raw disassembly (GROUND TRUTH)
// verified instruction-by-instruction:
//
// 001d6cc0: push {r3,r4,r5,r6,r7,r8,r9,r10,r11,lr}
// 001d6cc4: mov.w r8, #0x0          │ r8 = 0 (the state clear value)
// 001d6cc8: ldr r4, [0x001d6df0]    │ r4 = *(0x1d6df0) = 0x6d4fa8 (VERIFIED
//                                     │  pool word; = &scoresubj + 0x1dc)
// 001d6cca: vpush {d8}
// 001d6cce: sub.w r11, r4, #0x1dc   │ r11 = 0x6d4dcc (&scoresubj)
// 001d6cd2: add.w r7, r4, #0x60     │ r7 = 0x6d5008 (the walk end == &recA[23])
// 001d6cd6: mov r6, r11             │ r6 = 0x6d4dcc (the state word pointer)
// ── the cleanup walk: k = 0..22 (23 iters; r5 = &recA[k] < &recA[23]) ──
// 001d6cd8: ldr r3, [r4,#0x4]       │ r3 = *(r4+4) = recA[k] (r4 = base+0x1dc+4k)
// 001d6cda: adds r5, r4, #0x4       │ r5 = &recA[k] (base+0x1e0+4k)
// 001d6cdc: adds r6, #0x4           │ r6 = &state[k] + 4
// 001d6cde: mov r0, r5
// 001d6ce0: cbz r3, 0x001d6d02      │ recA[k] == 0 -> skip
// 001d6ce2: bl 0x001b15cc           │ cancelSprite(&recA[k])
// 001d6ce6: sub.w r0, r4, #0xbc     │ r0 = r4-0xbc = base+0x120+4k = &moveA[k]
// 001d6cea: bl 0x0020db1c           │ cancelSprMove(&moveA[k])
// 001d6cee: add.w r0, r4, #0x64     │ r0 = r4+0x64 = base+0x240+4k = &recB[k]
// 001d6cf2: bl 0x001b15cc           │ cancelSprite(&recB[k])
// 001d6cf6: sub.w r0, r4, #0x5c     │ r0 = r4-0x5c = base+0x180+4k = &moveB[k]
// 001d6cfa: bl 0x0020db1c           │ cancelSprMove(&moveB[k])
// 001d6cfe: str.w r8, [r6,#-0x4]    │ state[k] = 0
// 001d6d02: cmp r5, r7
// 001d6d04: mov r4, r5
// 001d6d06: bne 0x001d6cd8
// 001d6d08: vldr.64 d8, [pc,#0xdc]  │ d8 = *(0x1d6de8) = double bits
//                                     │  0x0000000000808080 (VERIFIED pool bytes)
// 001d6d0c: movs r3, #0x18          │ r3 = 0x18 (24)
// 001d6d0e: movw r6, #0x4dcc  ┐
// 001d6d12: movw r7, #0xe388  │ r6 = 0x6d4dcc (&scoresubj); r7 = 0x5be388
// 001d6d16: movw r9, #0x4b94  │ r9 = 0x6d4b94 (the gamespman object)
// 001d6d1a: movw r4, #0x2020  ┐
// 001d6d1e: mov r8, r3           │ r4 = 0x20202020; r8 = 0x18 (loop counter)
// 001d6d20: movt r6, #0x6d
// 001d6d24: movt r7, #0x5b
// 001d6d28: movt r9, #0x6d
// 001d6d2c: mov.w r10, #0x50      │ r10 = 0x50
// 001d6d30: movt r4, #0x20
// 001d6d34: movs r5, #0x0         │ r5 = 0
// 001d6d36: movs r2, #0x0
// 001d6d38: str.w r3, [r11,#0x2a0] │ count (0x6d506c) = 0x18
// 001d6d3c: str.w r2, [r11,#0x2a4] │ done24 (0x6d5070) = 0
// ── the init loop: k = 0..23 (r8 counts down from 0x18) ────────────────────
// 001d6d40: movs r1, #0x2f
// 001d6d42: ldr.w r0, [r9,#0x0]   │ r0 = *(0x6d4b94) (gamespman word 0)
// 001d6d46: str.w r10, [r7,#0x4]  │ regsp w1 (0x5be38c) = 0x50
// 001d6d4a: adds r6, #0x4         │ r6 = &scoresubj + 4*(k+1)
// 001d6d4c: vstr.64 d8, [r7,#0x10]│ regsp w4/w5 (0x5be398) = 0x00808080, 0
// 001d6d50: bl 0x00213ffc         │ head = getTxmDatHead(r0, 0x2f)
// 001d6d54: movw r2, #0xe388  ┐
// 001d6d58: mov r1, r0           │ r1 = head; r2 = &regsp
// 001d6d5a: movt r2, #0x5b
// 001d6d5e: movs r0, #0x0
// 001d6d60: bl 0x001b15f8         │ spA = entryFastSprite(0, head, &regsp)
// 001d6d64: movs r3, #0x51        │ r3 = 0x51
// 001d6d66: str.w r0, [r6,#0x1dc] │ recA[k] (base+0x1e0+4k) = spA
// 001d6d6a: movs r1, #0x2f
// 001d6d6c: ldr.w r0, [r9,#0x0]   │ r0 = *(0x6d4b94) RE-READ
// 001d6d70: str r3, [r7,#0x4]     │ regsp w1 = 0x51
// 001d6d72: strd r4, r5, [r7,#0x10] │ regsp w4 = 0x20202020, w5 = 0
// 001d6d76: bl 0x00213ffc         │ head2 = getTxmDatHead(r0, 0x2f)
// 001d6d7a: movw r2, #0xe388  ┐
// 001d6d7e: mov r1, r0
// 001d6d80: movt r2, #0x5b
// 001d6d84: movs r0, #0x0
// 001d6d86: bl 0x001b15f8         │ spB = entryFastSprite(0, head2, &regsp)
// 001d6d8a: ldr.w lr, [r6,#0x1dc] │ lr = recA[k] RE-READ (spA)
// 001d6d8e: mvn r2, #0x20         │ r2 = -0x21 (0xffffffdf)
// 001d6d92: vldr.32 s0, [pc,#0x60] │ s0 = *(0x1d6df4) = 0x3e4ccccd = 0.2f
// 001d6d96: mov r3, r2            │ r3 = -0x21
// 001d6d98: str.w r0, [r6,#0x23c] │ recB[k] (base+0x240+4k) = spB
// 001d6d9c: add.w r1, lr, #0x1c   │ r1 = spA + 0x1c
// 001d6da0: add.w r0, lr, #0x18   │ r0 = spA + 0x18
// 001d6da4: bl 0x0020da18         │ mvA = entrySprMoveSlowdown(spA+0x18,
//                                    │  spA+0x1c, -0x21, -0x21, 0.2f)
// 001d6da8: ldr.w r1, [r6,#0x23c] │ r1 = recB[k] RE-READ (spB)
// 001d6dac: mvn r2, #0x1c         │ r2 = -0x1d (0xffffffe3)
// 001d6db0: str.w r0, [r6,#0x11c] │ moveA[k] (base+0x120+4k) = mvA
// 001d6db4: mov r3, r2            │ r3 = -0x1d
// 001d6db6: vldr.32 s0, [pc,#0x3c] │ s0 = *(0x1d6df4) = 0.2f (the SAME literal)
// 001d6dba: add.w r0, r1, #0x18   │ r0 = spB + 0x18
// 001d6dbe: adds r1, #0x1c        │ r1 = spB + 0x1c (r1 was spB)
// 001d6dc0: bl 0x0020da18         │ mvB = entrySprMoveSlowdown(spB+0x18,
//                                    │  spB+0x1c, -0x1d, -0x1d, 0.2f)
// 001d6dc4: subs.w r8, r8, #0x1   │ r8--
// 001d6dc8: mov.w r3, #0x0
// 001d6dcc: mov.w r2, #0x1
// 001d6dd0: str.w r0, [r6,#0x17c] │ moveB[k] (base+0x180+4k) = mvB
// 001d6dd4: str.w r2, [r6,#-0x4]  │ state[k] = 1
// 001d6dd8: str r3, [r6,#0x5c]    │ fade[k] (base+0x60+4k) = 0
// 001d6dda: str.w r3, [r6,#0xbc]  │ decay[k] (base+0xc0+4k) = 0
// 001d6dde: bne 0x001d6d40
// 001d6de0: vpop {d8}
// 001d6de4: pop.w {r3,r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Decompiler output (control flow identical; puVar5 = &scoresubj, the SoA
// word pointer):
//
//   void initScoresubj(void) {
//     void** pp = 0x6d4fa8;  // the walk base (recA[0] - 4)
//     undefined4* pu = &scoresubj;
//     do {
//       void** pp4 = pp + 1;               // &recA[k]
//       if (pp[1]) {                       // recA[k]
//         cancelSprite(pp4);
//         cancelSprMove(pp + -0x2f);       // &moveA[k]  (pp-0xbc bytes)
//         cancelSprite(pp + 0x19);         // &recB[k]   (pp+0x64 bytes)
//         cancelSprMove(pp + -0x17);       // &moveB[k]  (pp-0x5c bytes)
//         *pu = 0;                         // state[k] = 0
//       }
//       pp = pp4; pu++;
//     } while (pp != 0x6d5008);            // 23 iterations (k = 0..22)
//     DAT_006d506c = 0x18;  DAT_006d5070 = 0;   // count / done24
//     pu = &scoresubj;
//     for (int c = 0x18; c != 0; c--, pu++) {
//       DAT_005be38c = 0x50;   DAT_005be398 = 0x808080;
//       TXM_HEAD* h = getTxmDatHead(gamespman, 0x2f);   // *(0x6d4b94)
//       pu[0x78] = entryFastSprite(0, h, &initScoresubj()::sp);   // recA
//       DAT_005be38c = 0x51;   DAT_005be398 = 0x202020;
//       h = getTxmDatHead(gamespman, 0x2f);
//       pu[0x90] = entryFastSprite(0, h, &initScoresubj()::sp);   // recB
//       pu[0x48] = entrySprMoveSlowdown(pu[0x78]+0x18, pu[0x78]+0x1c,
//                                       -0x21, -0x21, 0.2f);      // moveA
//       pu[0x60] = entrySprMoveSlowdown(pu[0x90]+0x18, pu[0x90]+0x1c,
//                                       -0x1d, -0x1d, 0.2f);      // moveB
//       *pu = 1;  pu[0x18] = 0;  pu[0x30] = 0;    // state/fade/decay
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ───────────────────────────
//   0x6d4dcc  scoresubj — the 24-entry SoA queue (0x2a8 bytes, all words
//     32-bit; the host's Scoresubj in game_loop.h:156 uses the same field
//     order, host-width):
//       +0x00  state[24]  (int)    — word k
//       +0x60  fade[24]   (int)    — word 0x18+k
//       +0xc0  decay[24]  (int)    — word 0x30+k
//       +0x120 moveA[24]  (ptr)    — word 0x48+k (host: cond[24])
//       +0x180 moveB[24]  (ptr)    — word 0x60+k (host: pad[24])
//       +0x1e0 recA[24]   (ptr)    — word 0x78+k (the spriteA records)
//       +0x240 recB[24]   (ptr)    — word 0x90+k (the spriteB records)
//       +0x2a0 count      (int)    — 0x6d506c = 0x18
//       +0x2a4 done24     (int)    — 0x6d5070 = 0
//   0x6d4b94  gamespman object (20 bytes; host: gameSpMan) — READ: word 0
//     (0x6d4b94) is the txm package of getTxmDatHead, re-read before the
//     2nd call of every iteration (48 reads). (initScore uses word 1,
//     0x6d4b98 — spManTxmBig.)
//   0x5be388  initScoresubj()::sp (the local _regsprite) — w1 (0x5be38c)
//     = 0x50 then 0x51, w4/w5 (0x5be398) = {0x00808080, 0} (the vstr.64)
//     then {0x20202020, 0} (the strd); its ADDRESS is the 3rd arg of every
//     entryFastSprite call (48 calls).
//   0x1d6de8  literal pool (VERIFIED bytes): 0x1d6de8 = 80 80 80 00 00 00 00
//     00 (the d8 double, bits 0x0000000000808080 — a vstr.64 bit copy, no
//     rounding involved), 0x1d6df0 = a8 4f 6d 00 = 0x6d4fa8 (the walk base
//     r4), 0x1d6df4 = cd cc 4c 3e = 0x3e4ccccd = 0.2f (both vldr.32 targets:
//     0x1d6d92+2+0x60 = 0x1d6db6+2+0x3c = 0x1d6df4).
//
// ── Callee side-effects (verified against native_ports.h stub shapes) ──────
//   cancelSprite @ 0x1b15cc:     void(_spmanage**) — 2 cancelSprite args per
//     non-null slot (the &recA[k] and &recB[k] WORD addresses).
//   cancelSprMove @ 0x20db1c:    void(_sprmove**) — 2 cancelSprMove args per
//     non-null slot (the &moveA[k] and &moveB[k] word addresses).
//   getTxmDatHead @ 0x213ffc:    TXM_HEAD*(void* dat, int id) — dat =
//     *(0x6d4b94), id always 0x2f; 48 calls (2 per iteration).
//   entryFastSprite @ 0x1b15f8:  _spmanage*(H_WIN*, TXM_HEAD*, _regsprite*)
//     — (0, head, &0x5be388); 48 calls (2 per iteration).
//   entrySprMoveSlowdown @ 0x20da18: _sprmove*(int*, int*, int, int, float)
//     — (spX+0x18, spX+0x1c, -0x21, -0x21, 0.2f) for A and (spY+0x18,
//     spY+0x1c, -0x1d, -0x1d, 0.2f) for B; the spX/spY args come from the
//     RE-READ recA[k]/recB[k] words; 48 calls.
//
// ── Porting conventions (matching auto_run_init.h / cursor2_move.h) ────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    sequence of operations and their arguments, in the original's address
//    order (including the gamespman re-read and the recA/recB re-reads).
//  * The 5 callees are SEAMS: file-static inline function pointers. An
//    unbound seam is skipped (return null/0); the original always calls.
//  * The three process-globals (the 0x6d4dcc SoA base, the 0x6d4b94 txm
//    word, the 0x5be388 _regsprite) are SEAMS: file-static inline slot
//    pointers. The SoA base is a 32-bit word array (the original's pointer
//    words are 32-bit — the host mirror keeps the stored addresses in their
//    low 32 bits, the cursor2_move.h convention). A null SoA base returns at
//    the gate; a null txm word reads 0; a null _regsprite skips its stores
//    (hardening, not in the original — the original always dereferences).
//
// ── UNBOUND in the host (not live) ─────────────────────────────────────────
//  The stub dgf::initScoresubj() in native_ports.h:7200 stays no-op; at
//  integration a forwarder calls impl_initScoresubj as-is (the signatures
//  match: both void(), no args) and binds the seams (the native_ports.h
//  cancelSprite/cancelSprMove/getTxmDatHead/entryFastSprite/
//  entrySprMoveSlowdown, a 32-bit SoA mirror for 0x6d4dcc, the gamespman
//  word-0 for 0x6d4b94 and a _regsprite mirror for 0x5be388). Until then
//  the byte-exact test (tests/init_scoresubj_test.cpp) is the only consumer.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace init_scoresubj_detail {

// ── Function seams (original addresses, exact call shapes) ─────────────────
using CancelSpriteFn = void (*)(void**);             // 0x1b15cc
inline CancelSpriteFn s_cancelSprite = nullptr;
inline void bindCancelSprite(CancelSpriteFn f) { s_cancelSprite = f; }

using CancelSprMoveFn = void (*)(void**);            // 0x20db1c
inline CancelSprMoveFn s_cancelSprMove = nullptr;
inline void bindCancelSprMove(CancelSprMoveFn f) { s_cancelSprMove = f; }

using GetTxmDatHeadFn = void* (*)(void* dat, int id); // 0x213ffc
inline GetTxmDatHeadFn s_getTxmDatHead = nullptr;
inline void bindGetTxmDatHead(GetTxmDatHeadFn f) { s_getTxmDatHead = f; }

using EntryFastSpriteFn = void* (*)(void* hwin, void* head, void* regsp);  // 0x1b15f8
inline EntryFastSpriteFn s_entryFastSprite = nullptr;
inline void bindEntryFastSprite(EntryFastSpriteFn f) { s_entryFastSprite = f; }

using EntrySprMoveSlowdownFn = void* (*)(void*, void*, int, int, float);  // 0x20da18
inline EntrySprMoveSlowdownFn s_entrySprMoveSlowdown = nullptr;
inline void bindEntrySprMoveSlowdown(EntrySprMoveSlowdownFn f) {
    s_entrySprMoveSlowdown = f;
}

// ── Global-data seams (bindable slot pointers; 32-bit addresses) ───────────
inline uint32_t* p_scoresubj = nullptr;  // 0x6d4dcc (the 32-bit-width SoA
                                         //   queue; the layout above)
inline uint32_t* p_subjTxm = nullptr;    // 0x6d4b94 (gamespman word 0; the
                                         //   getTxmDatHead dat arg)
inline uint32_t* p_subjRegSprite = nullptr;  // 0x5be388 (initScoresubj()::sp,
                                         //   the local _regsprite; w1 and
                                         //   w4/w5 written, its address
                                         //   passed to entryFastSprite)

}  // namespace init_scoresubj_detail

// ── initScoresubj (0x1d6cc1) — the byte-exact port ─────────────────────────
// Signature matches the native_ports.h stub (void(), no args) so the future
// forwarder calls impl_initScoresubj as-is.
inline void impl_initScoresubj() {
    namespace ss = init_scoresubj_detail;

    // 001d6cc8: ldr r4, [0x001d6df0] — r4 = 0x6d4fa8 (= &scoresubj + 0x1dc).
    // Hardening: a null SoA base returns (the original always has it).
    uint32_t* base = ss::p_scoresubj;
    if (!base) return;

    // 001d6cd8..0x1d6d06: the cleanup walk, k = 0..22 (23 iterations; the
    // end 0x6d5008 == &recA[23] EXCLUDES slot 23).
    for (int k = 0; k < 23; ++k) {
        const uint32_t recA = base[0x1e0 / 4 + k];
        if (!recA) continue;
        // 001d6ce2: cancelSprite(&recA[k]).
        if (ss::s_cancelSprite)
            ss::s_cancelSprite(reinterpret_cast<void**>(base + 0x1e0 / 4 + k));
        // 001d6ce6/0x20db1c: cancelSprMove(&moveA[k]) — r4 - 0xbc.
        if (ss::s_cancelSprMove)
            ss::s_cancelSprMove(reinterpret_cast<void**>(base + 0x120 / 4 + k));
        // 001d6cee/0x1b15cc: cancelSprite(&recB[k]) — r4 + 0x64.
        if (ss::s_cancelSprite)
            ss::s_cancelSprite(reinterpret_cast<void**>(base + 0x240 / 4 + k));
        // 001d6cf6/0x20db1c: cancelSprMove(&moveB[k]) — r4 - 0x5c.
        if (ss::s_cancelSprMove)
            ss::s_cancelSprMove(reinterpret_cast<void**>(base + 0x180 / 4 + k));
        // 001d6cfe: state[k] = 0.
        base[k] = 0;
    }

    // 001d6d38/0x1d6d3c: the count/done24 stamps.
    base[0x2a0 / 4] = 0x18;  // 0x6d506c
    base[0x2a4 / 4] = 0;     // 0x6d5070

    const uint32_t* txmP = ss::p_subjTxm;
    uint32_t* regsp = ss::p_subjRegSprite;
    auto txmWord = [txmP]() -> void* {
        // 001d6d42/0x1d6d6c: ldr.w r0, [r9,#0x0] — *(0x6d4b94), RE-READ
        // before the 2nd getTxmDatHead of every iteration.
        return txmP ? reinterpret_cast<void*>(*txmP) : nullptr;
    };

    // 001d6d08: d8 = the pool double (bits 0x0000000000808080). The vstr.64
    // is a bit copy — port it as the two 32-bit little-endian halves (no
    // rounding is involved).
    const uint32_t d8Lo = 0x00808080;
    const uint32_t d8Hi = 0x00000000;

    // 001d6d40..0x1d6dde: the init loop, k = 0..23 (r8 counts down 0x18).
    for (int k = 0, cnt = 0x18; cnt != 0; ++k, --cnt) {
        // 001d6d46: regsp w1 (0x5be38c) = 0x50.
        if (regsp) regsp[1] = 0x50;
        // 001d6d4c: vstr.64 d8 -> regsp w4/w5 (0x5be398).
        if (regsp) {
            regsp[4] = d8Lo;
            regsp[5] = d8Hi;
        }
        // 001d6d50: head = getTxmDatHead(*(0x6d4b94), 0x2f).
        void* head = nullptr;
        if (ss::s_getTxmDatHead)
            head = ss::s_getTxmDatHead(txmWord(), 0x2f);
        // 001d6d60: spA = entryFastSprite(0, head, &regsp).
        void* spA = nullptr;
        if (ss::s_entryFastSprite)
            spA = ss::s_entryFastSprite(nullptr, head,
                                        reinterpret_cast<void*>(regsp));
        // 001d6d66: recA[k] = spA.
        base[0x1e0 / 4 + k] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(spA));
        // 001d6d70: regsp w1 = 0x51.
        if (regsp) regsp[1] = 0x51;
        // 001d6d72: strd -> regsp w4 = 0x20202020, w5 = 0.
        if (regsp) {
            regsp[4] = 0x20202020;
            regsp[5] = 0;
        }
        // 001d6d76: head2 = getTxmDatHead(*(0x6d4b94) RE-READ, 0x2f).
        void* head2 = nullptr;
        if (ss::s_getTxmDatHead)
            head2 = ss::s_getTxmDatHead(txmWord(), 0x2f);
        // 001d6d86: spB = entryFastSprite(0, head2, &regsp).
        void* spB = nullptr;
        if (ss::s_entryFastSprite)
            spB = ss::s_entryFastSprite(nullptr, head2,
                                        reinterpret_cast<void*>(regsp));
        // 001d6d8a: lr = recA[k] RE-READ (spA).
        void* spAReload =
            reinterpret_cast<void*>(base[0x1e0 / 4 + k]);
        // 001d6d98: recB[k] = spB.
        base[0x240 / 4 + k] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(spB));
        // 001d6da4: mvA = entrySprMoveSlowdown(spA+0x18, spA+0x1c,
        // -0x21, -0x21, 0.2f).
        void* mvA = nullptr;
        if (spAReload && ss::s_entrySprMoveSlowdown)
            mvA = ss::s_entrySprMoveSlowdown(
                reinterpret_cast<uint8_t*>(spAReload) + 0x18,
                reinterpret_cast<uint8_t*>(spAReload) + 0x1c,
                -0x21, -0x21, 0.2f);
        // 001d6da8: r1 = recB[k] RE-READ (spB).
        void* spBReload =
            reinterpret_cast<void*>(base[0x240 / 4 + k]);
        // 001d6db0: moveA[k] = mvA.
        base[0x120 / 4 + k] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mvA));
        // 001d6dc0: mvB = entrySprMoveSlowdown(spB+0x18, spB+0x1c,
        // -0x1d, -0x1d, 0.2f).
        void* mvB = nullptr;
        if (spBReload && ss::s_entrySprMoveSlowdown)
            mvB = ss::s_entrySprMoveSlowdown(
                reinterpret_cast<uint8_t*>(spBReload) + 0x18,
                reinterpret_cast<uint8_t*>(spBReload) + 0x1c,
                -0x1d, -0x1d, 0.2f);
        // 001d6dd0: moveB[k] = mvB.
        base[0x180 / 4 + k] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mvB));
        // 001d6dd4/0x1d6dd8/0x1d6dda: state[k] = 1, fade[k] = 0, decay[k] = 0.
        base[k] = 1;
        base[0x60 / 4 + k] = 0;
        base[0xc0 / 4 + k] = 0;
    }
}

}  // namespace dgf
