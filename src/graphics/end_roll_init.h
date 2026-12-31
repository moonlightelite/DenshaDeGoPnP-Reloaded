// src/graphics/end_roll_init.h - the byte-exact port of initEndRoll
// (0x1b8221), the orphaned staff-credits end-roll initializer (BLOCK_C_MENU
// §C9; zero callers anywhere in the binary, along with procEndRoll /
// freeEndRoll / setEndRollFrame). It builds a proportional trigger-frame
// schedule over the endrolltbl table (0x589470, 143 entries of 0x10 bytes:
// w0 +0x0, w1 +0x4 = weight, w2 +0x8, w3 +0xc = trigger frame):
//
//   1. total = the sum of the w1 (weight) word of ALL 143 entries —
//      computed by a NEON loop over the first 140 entries (35 iterations,
//      4 entries each) plus a 3-way-unrolled scalar tail (entries 140..142,
//      bound-checked against the table end 0x589d60).
//   2. per entry: w3 = (w1 * maxFrames) / total (signed 32-bit, truncated
//      toward zero — __aeabi_idiv), for maxFrames >= 0; when maxFrames < 0
//      (signed blt) the table is instead COPIED: w3 := w1 — but only for
//      entries 0..141 (the copy loop's bound r3 < 0x589d60 with r3 stepping
//      from 0x589480 by 0x10 covers entries 0..141; entry 142's w3 is left
//      untouched).
//   3. a running cumulative sum over w3: seeded with entry 0's w3, each
//      entry 1..141 becomes (previous entry's updated w3 + own w3), i.e.
//      entry i's w3 = sum of the original w3 of entries 0..i. Entries 0 and
//      142 keep their step-2 values.
//   4. epilogue over the end-roll state block (base 0x6d23a8):
//      playend (+0x0, 0x6d23a8) = 0, maxfrm (+0x4, 0x6d23ac) = maxFrames,
//      playfrm (+0x8, 0x6d23b0) = 1 (store order: +0x4, +0x8, +0x0).
//
// Source of truth: Ghidra program `dgf` - initEndRoll @ 0x1b8221 (Thumb;
// the disassembly lists the entry at 0x1b8220, 152 instructions, body to
// 0x1b83c8, literal pool 0x1b83cc-0x1b83d7 = {0x589d60, 0x589480,
// 0x589d50}). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction and cross-checked against an independent
// capstone decode of the exported bytes (the capstone decode exposed a
// Ghidra-listing glitch: the first vld4 at 0x1b827e carries a
// post-increment, [sl]!, that the Ghidra listing drops).
//
// Key decode facts:
//
//  * Prologue constants (0x1b8224-0x1b8262): r8 = 0x589410; r6 = r8+0x950
//    = 0x589d60 (table end: 143 * 0x10); r1 = r8+0x61 = 0x589471;
//    r2 = (r6 >= r1) ? 0x8f : 1 = 143 (entry count); r3 = (r2-1) >> 2 =
//    35 (full 4-entry groups); r4 = 0 (the ite/it edge flags all resolve
//    to 0 for this fixed table, so the bne.w 0x1b83a4 at 0x1b8266/68 is
//    never taken); r7 = r8+0x60 = 0x589470 (endrolltbl); r12 = r8+0x70 =
//    0x589480; sb(r9) = r3 << 2 = 140; lr = r6.
//
//  * NEON sum loop (0x1b826c-0x1b828a), 35 iterations, r0 advancing by
//    0x40 from 0x589474 (= entry 0's w1):
//        mov sl, r0
//        vld4.32 {d16,d18,d20,d22}, [sl]!   ; 32 bytes: d16 = {e4k.w1, e4k+1.w1}
//        vld4.32 {d17,d19,d21,d23}, [sl]    ; next 32 bytes: d17 = {e4k+2.w1, e4k+3.w1}
//        vadd.i32 q12, q12, q8              ; q12 = {d24,d25}; q8 = {d16,d17}
//    so d24 = {sum of e{4k}.w1, sum of e{4k+1}.w1} and d25 = {sum of
//    e{4k+2}.w1, sum of e{4k+3}.w1} over k = 0..34 — i.e. the partial sums
//    of the w1 field over entries 0..139 (140 entries). The VLD4 lanes
//    pick out exactly the w1 (offset +4) word of each 16-byte entry because
//    the block is aligned to start on an entry's w1 word.
//
//  * Reduction (0x1b828c-0x1b829e): vadd d24, d24, d25 (pairs {0,2} and
//    {1,3}); vpadd d16, d24, d24; r4 = d16[0] = the sum of w1 over entries
//    0..139. The "cmp sb, r2" at 0x1b8290 (140 vs 143) followed by the
//    "beq 0x1b82f2" at 0x1b82a2 is a degenerated constant check that is
//    NEVER taken (140 != 143) — dead, but listed for completeness.
//
//  * Scalar tail (0x1b82a4-0x1b82f0), r3 = r7 + (140 << 4) = 0x589d30
//    (= entry 140), 7 slots [r3+0x4 .. r3+0x64] bound-checked by
//    "cmp r9, bound; bhs 0x1b82f2" with r9 = r3 + k*0x10 and the bound =
//    r6 (0x589d60) for the first check and r2 = [0x1b83cc] = 0x589d60
//    (literal load at 0x1b82ac) afterwards: slots 0..2 (entries 140, 141,
//    142) are added to r4; after slot 2, r9 = 0x589d60 >= bound, so the
//    remaining slots (3..6, which would be past the table) are unreachable.
//    => r4 = total = sum of w1 over ALL 143 entries.
//
//  * Branch on maxFrames (0x1b82f2-0x1b82f4): "cmp r5, #0; blt 0x1b83aa"
//    — signed: maxFrames < 0 takes the copy path; otherwise the division
//    path.
//
//  * Division path (0x1b82f6-0x1b836c): r9 = [0x1b83d4] = 0x589d50 (entry
//    142's address). The 0x1b82fa-0x1b8318 block computes r1 = 1 through a
//    run of degenerated constant comparisons (cmp lr, r1 / cmp ip, r9 /
//    cmp lr, #0xf / andhi / cmp r1, #0 / beq 0x1b83c4) — always 1, so the
//    beq at 0x1b8318 is never taken and 0x1b83c4 is dead. Then:
//      main loop (0x1b831a-0x1b8352): r11 = r9 - 0x8c0 = 0x589490, step
//        0x20, while r10 (0x589d50) > r11 + 0x10:
//          r0 = [r11-0x1c] = entry (r11-0x20/16).w1; r0 *= maxFrames;
//          r0 = __aeabi_idiv(r0, r4); [r11-0x14] = r0 (that entry's w3);
//          r3 = [r11-0xc] = entry (r11-0x10/16).w1; r3 *= maxFrames;
//          r3 = __aeabi_idiv(r3, r4); [r11-0x4] = r3 (that entry's w3);
//        r11 = 0x589490, 0x5894b0, ..., 0x589d50: 71 iterations, covering
//        entries 0..141 (two per iteration).
//      tail (0x1b8354-0x1b836c): fp = r11 = 0x589d50: r0 = [fp+0x4] =
//        entry 142.w1; fp += 0x10; r0 *= maxFrames; r0 /= total;
//        [fp-0x4] = r0 (entry 142.w3); "cmp fp, r6; blo" — 0x589d60 <
//        0x589d60 is false, so it runs exactly once (entry 142).
//      => all 143 entries get w3 = (w1 * maxFrames) / total.
//      The mul is the 32-bit "mul" (low 32 bits only); the division is
//      signed, truncating toward zero (C++ int32 /). If total == 0 the
//      original performs SDIV-by-zero, which returns 0 on the real ARMv7
//      core (architecturally UNPREDICTABLE); the port reproduces 0.
//
//  * Copy path (0x1b83aa-0x1b83bc), maxFrames < 0: r3 = [0x1b83d0] =
//    0x589480; while r3 < r6 (0x589d60, the prologue value — r6 is not
//    reloaded on this path): [r3-0x4] = [r3-0xc], i.e. entry
//    (r3-0x10).w3 := entry (r3-0x10).w1, r3 += 0x10. r3 runs 0x589480..
//    0x589d50, so entries 0..141 are copied and ENTRY 142 IS NOT.
//    Then 0x1b83be: r9 = [0x1b83d4] = 0x589d50; b 0x1b836e (the
//    cumulative sum).
//
//  * Cumulative sum (0x1b836e-0x1b838c), both paths: r6 = [0x1b83d0] =
//    0x589480 (entry 1); r2 = [r8+0x6c] = [0x58947c] = entry 0's w3 (the
//    seed); r3 = r6; while r3 < r9 (0x589d50): r1 = r3 - r7 + r6 = r3 +
//    0x10; r0 = [r1-0x4] = [r3+0xc] (current entry's w3); r2 += r0;
//    [r1-0x4] = r2; r3 = r1. Entries 1..141 become the running sum of
//    entries 0..i; entry 0 and entry 142 are untouched.
//
//  * Epilogue (0x1b838e-0x1b83a0): r3 = 0x6d23a8; [r3+0x4] = maxFrames
//    (maxfrm); [r3+0x8] = 1 (playfrm); [r3+0x0] = 0 (playend).

#ifndef DGF_GRAPHICS_END_ROLL_INIT_H
#define DGF_GRAPHICS_END_ROLL_INIT_H

#include <cstdint>

namespace dgf {

namespace end_roll_init_detail {
    // The endrolltbl table (0x589470): 143 entries x 4 words. The original
    // addresses a fixed ROM/RAM table; the production host owns it, so it is
    // a bindable seam (default nullptr = UNBOUND, like every other port's
    // global-data seam; the impl's null guard returns without faulting).
    inline uint32_t* p_endrolltbl = nullptr;
    // The end-roll state block (0x6d23a8): {playend, maxfrm, playfrm}
    // (0x6d23a8 / 0x6d23ac / 0x6d23b0 per native_globals.h).
    inline uint32_t* p_endRollState = nullptr;
}  // namespace end_roll_init_detail

// ── initEndRoll (0x1b8221) — the byte-exact port ────────────────────────────
// Signature matches the native_ports.h stub (int).
inline void impl_initEndRoll(int maxFrames) {
    namespace er = end_roll_init_detail;
    uint32_t* tbl = er::p_endrolltbl;
    uint32_t* st = er::p_endRollState;
    // Hardening: the original always has the table + the state block.
    if (!tbl || !st) return;

    const int kEntries = 143;  // (0x589d60 - 0x589470) / 0x10
    const int kSimd = 140;     // 35 full 4-entry NEON groups

    // ── 1. total = sum of w1 over all 143 entries ──────────────────────────
    // (NEON loop 0x1b826c-0x1b828a over entries 0..139 + scalar tail
    //  0x1b82a4-0x1b82ec over entries 140..142.) The NEON vadd.i32 and the
    //  scalar adds both wrap mod 2^32, so total is the low 32 bits of the
    //  sum, read back as signed (uint32_t here reproduces the wrap exactly,
    //  avoiding C++ signed-overflow UB).
    uint32_t total = 0;
    for (int i = 0; i < kSimd; ++i)
        total += tbl[i * 4 + 1];
    for (int i = kSimd; i < kEntries; ++i)
        total += tbl[i * 4 + 1];
    const int32_t signedTotal = static_cast<int32_t>(total);

    // ── 2. per-entry w3 ────────────────────────────────────────────────────
    if (maxFrames < 0) {
        // Copy path 0x1b83aa-0x1b83bc: w3 := w1 for entries 0..141 only
        // (entry 142's w3 is untouched — the loop bound stops first).
        for (int i = 0; i < kEntries - 1; ++i)
            tbl[i * 4 + 3] = tbl[i * 4 + 1];
    } else {
        // Division path 0x1b831a-0x1b836c: all 143 entries get
        // w3 = (w1 * maxFrames) / total. The mul is 32-bit (low word);
        // the division is signed, truncating toward zero. total == 0
        // reproduces the ARMv7 SDIV-by-zero result (0).
        for (int i = 0; i < kEntries; ++i) {
            const int32_t w1 = static_cast<int32_t>(tbl[i * 4 + 1]);
            const int32_t num = static_cast<int32_t>(
                static_cast<uint32_t>(w1) * static_cast<uint32_t>(maxFrames));
            tbl[i * 4 + 3] = static_cast<uint32_t>(
                (signedTotal != 0) ? (num / signedTotal) : 0);
        }
    }

    // ── 3. cumulative sum over entries 1..141 (seed = entry 0's w3) ───────
    // (0x1b836e-0x1b838c: "add r2, r2, r0" accumulates — a 32-bit add that
    //  wraps mod 2^32, so entry i's w3 := (prev entry's updated w3 + own
    //  w3) mod 2^32. Entries 0 and 142 untouched. uint32_t reproduces the
    //  wrap exactly (avoiding C++ signed-overflow UB).)
    for (int i = 1; i < kEntries - 1; ++i) {
        const uint32_t prev = tbl[(i - 1) * 4 + 3];
        const uint32_t cur = tbl[i * 4 + 3];
        tbl[i * 4 + 3] = prev + cur;
    }

    // ── 4. epilogue (0x1b838e-0x1b839e, store order +0x4, +0x8, +0x0) ─────
    st[1] = static_cast<uint32_t>(maxFrames);  // maxfrm @ 0x6d23ac
    st[2] = 1;                                 // playfrm @ 0x6d23b0
    st[0] = 0;                                 // playend @ 0x6d23a8
}

}  // namespace dgf

#endif  // DGF_GRAPHICS_END_ROLL_INIT_H
