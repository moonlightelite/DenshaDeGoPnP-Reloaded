// src/graphics/free_scoresubj.h — the byte-exact port of freeScoresubj
// (0x1d6fa1), the teardown half of the 24-entry scoresubj SoA queue: a
// 23-iteration walk (k = 0..22 — the walk end 0x6d5008 == &recA[23]
// EXCLUDES slot 23) that, for every slot whose recA word is non-null,
// destroys the slot's two sprites and their slowdown moves —
// cancelSprite(&recA[k]), cancelSprMove(&moveA[k]), cancelSprite(&recB[k]),
// cancelSprMove(&moveB[k]) — and clears state[k] = 0. It is exactly the
// cleanup walk of initScoresubj (0x1d6cc1) with nothing else: no
// count/done24 stamps, no sprite rebuild, no _regsprite.
//
// Source of truth: Ghidra program `dgf` — freeScoresubj @ 0x1d6fa1 (Thumb;
// the disassembly lists the entry at 0x1d6fa0, 22 instructions, body to
// 0x1d6fe2, the literal pool at 0x1d6fe8). Raw disassembly (GROUND TRUTH)
// verified instruction-by-instruction:
//
// 001d6fa0: push {r4,r5,r6,r7,r8,lr}
// 001d6fa4: mov.w r8, #0x0          │ r8 = 0 (the state clear value)
// 001d6fa8: ldr r4, [0x001d6fe8]    │ r4 = *(0x1d6fe8) = 0x6d4fa8 (VERIFIED
//                                     │  pool word; = &scoresubj + 0x1dc)
// 001d6faa: sub.w r6, r4, #0x1dc   │ r6 = 0x6d4dcc (&scoresubj)
// 001d6fae: add.w r7, r4, #0x60     │ r7 = 0x6d5008 (the walk end == &recA[23])
// 001d6fb2: ldr r3, [r4,#0x4]       │ r3 = *(r4+4) = recA[k] (r4 = base+0x1dc+4k)
// 001d6fb4: adds r5, r4, #0x4       │ r5 = &recA[k] (base+0x1e0+4k)
// 001d6fb6: adds r6, #0x4           │ r6 = &state[k] + 4
// 001d6fb8: mov r0, r5
// 001d6fba: cbz r3, 0x001d6fdc      │ recA[k] == 0 -> skip
// 001d6fbc: bl 0x001b15cc           │ cancelSprite(&recA[k])
// 001d6fc0: sub.w r0, r4, #0xbc     │ r0 = r4-0xbc = base+0x120+4k = &moveA[k]
// 001d6fc4: bl 0x0020db1c           │ cancelSprMove(&moveA[k])
// 001d6fc8: add.w r0, r4, #0x64     │ r0 = r4+0x64 = base+0x240+4k = &recB[k]
// 001d6fcc: bl 0x001b15cc           │ cancelSprite(&recB[k])
// 001d6fd0: sub.w r0, r4, #0x5c     │ r0 = r4-0x5c = base+0x180+4k = &moveB[k]
// 001d6fd4: bl 0x0020db1c           │ cancelSprMove(&moveB[k])
// 001d6fd8: str.w r8, [r6,#-0x4]    │ state[k] = 0
// 001d6fdc: cmp r5, r7
// 001d6fde: mov r4, r5
// 001d6fe0: bne 0x001d6fb2
// 001d6fe2: pop.w {r4,r5,r6,r7,r8,pc}
//
// (No decompiler nuance — the control flow is a single guarded walk; the
// initScoresubj decompile documents the shared walk semantics.)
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
//       +0x2a0 count      (int)    — 0x6d506c (NOT touched by this fn)
//       +0x2a4 done24     (int)    — 0x6d5070 (NOT touched by this fn)
//   0x1d6fe8  literal pool (VERIFIED bytes): a8 4f 6d 00 = 0x6d4fa8 (the
//     walk base r4).
//
// ── Callee side-effects (verified against native_ports.h stub shapes) ──────
//   cancelSprite @ 0x1b15cc:  void(_spmanage**) — 2 calls per non-null slot
//     (the &recA[k] and &recB[k] WORD addresses).
//   cancelSprMove @ 0x20db1c: void(_sprmove**) — 2 calls per non-null slot
//     (the &moveA[k] and &moveB[k] word addresses).
//
// ── Porting conventions (matching auto_run_init.h / cursor2_move.h) ────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    sequence of operations and their arguments, in the original's address
//    order.
//  * The 2 callees are SEAMS: file-static inline function pointers. An
//    unbound seam is skipped; the original always calls (and the state[k]
//    = 0 store still happens — it is a plain store, not a callee).
//  * The SoA base (0x6d4dcc) is a SEAM: a file-static inline slot pointer
//    to a 32-bit word array (the original's pointer words are 32-bit — the
//    host mirror keeps the stored addresses in their low 32 bits, the
//    cursor2_move.h convention). A null base returns at the gate.
//
// ── UNBOUND in the host (not live) ─────────────────────────────────────────
//  The stub dgf::freeScoresubj() in native_ports.h:4378 stays no-op; at
//  integration a forwarder calls impl_freeScoresubj as-is (the signatures
//  match: both void(), no args) and binds the seams (the native_ports.h
//  cancelSprite/cancelSprMove and a 32-bit SoA mirror for 0x6d4dcc). Until
//  then the byte-exact test (tests/free_scoresubj_test.cpp) is the only
//  consumer.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace free_scoresubj_detail {

// ── Function seams (original addresses, exact call shapes) ─────────────────
using CancelSpriteFn = void (*)(void**);             // 0x1b15cc
inline CancelSpriteFn s_cancelSprite = nullptr;
inline void bindCancelSprite(CancelSpriteFn f) { s_cancelSprite = f; }

using CancelSprMoveFn = void (*)(void**);            // 0x20db1c
inline CancelSprMoveFn s_cancelSprMove = nullptr;
inline void bindCancelSprMove(CancelSprMoveFn f) { s_cancelSprMove = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses) ───────────
inline uint32_t* p_scoresubj = nullptr;  // 0x6d4dcc (the 32-bit-width SoA
                                         //   queue; the layout above)

}  // namespace free_scoresubj_detail

// ── freeScoresubj (0x1d6fa1) — the byte-exact port ─────────────────────────
// Signature matches the native_ports.h stub (void(), no args) so the future
// forwarder calls impl_freeScoresubj as-is.
inline void impl_freeScoresubj() {
    namespace fs = free_scoresubj_detail;

    // 001d6fa8: ldr r4, [0x001d6fe8] — r4 = 0x6d4fa8 (= &scoresubj + 0x1dc).
    // Hardening: a null SoA base returns (the original always has it).
    uint32_t* base = fs::p_scoresubj;
    if (!base) return;

    // 001d6fb2..0x1d6fe0: the cleanup walk, k = 0..22 (23 iterations; the
    // end 0x6d5008 == &recA[23] EXCLUDES slot 23).
    for (int k = 0; k < 23; ++k) {
        const uint32_t recA = base[0x1e0 / 4 + k];
        if (!recA) continue;
        // 001d6fbc: cancelSprite(&recA[k]).
        if (fs::s_cancelSprite)
            fs::s_cancelSprite(reinterpret_cast<void**>(base + 0x1e0 / 4 + k));
        // 001d6fc0/0x20db1c: cancelSprMove(&moveA[k]) — r4 - 0xbc.
        if (fs::s_cancelSprMove)
            fs::s_cancelSprMove(reinterpret_cast<void**>(base + 0x120 / 4 + k));
        // 001d6fcc/0x1b15cc: cancelSprite(&recB[k]) — r4 + 0x64.
        if (fs::s_cancelSprite)
            fs::s_cancelSprite(reinterpret_cast<void**>(base + 0x240 / 4 + k));
        // 001d6fd0/0x20db1c: cancelSprMove(&moveB[k]) — r4 - 0x5c.
        if (fs::s_cancelSprMove)
            fs::s_cancelSprMove(reinterpret_cast<void**>(base + 0x180 / 4 + k));
        // 001d6fd8: state[k] = 0.
        base[k] = 0;
    }
}

}  // namespace dgf
