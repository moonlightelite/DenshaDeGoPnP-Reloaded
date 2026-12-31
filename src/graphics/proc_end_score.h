// src/graphics/proc_end_score.h - the byte-exact port of procEndScore
// (0x1b8a51), the per-frame driver of the end-score / end-roll credit
// screen. It is a state machine over the 0x6d23b4 end-score block
// (word 0 = state, word 1 = subframe counter) with two live states:
//
//   state 2 "slide-in" (41 frames, subframe 0..0x28):
//     * subframe 0 (first frame only): the "big block" builds the 6-digit
//       odometer display from the score digits stored in the block
//       (digitA=+0x10, B=+0x14, C=+0x18, D=+0x1c, E=+0x20): every digit
//       group sprite gets its datHead pointer (+0x50) from
//       getTxmDatHead(getEndManageTxm(), idx) using the digit's
//       per-decade sprite table (idx = digit - 10*(digit/10) + 0xc for
//       digitA's tens/ones split, + 2 for the rest) and its pos16 word
//       (+0x20) = the signed 16-bit halfword at datHead+2; digitB/C are
//       offset by the attach-table value at
//       0x425180 + diagramGroup(+0x08)*4 + 0x10. Higher decades of a
//       digit are only processed while a remainder or quotient is
//       non-zero (a fully-zero tail stores 0 into the +0x20 words
//       instead of touching datHead). Afterwards all four move objects
//       (block+0x80..+0x8c) are stamped (+0x00 = 0x44200000,
//       +0x24 = 0x280, +0x34 = 0) and move 0 is started toward
//       (0x24, 0x186); the frame then re-dispatches (skipping the
//       subframe-0 check) and falls into the shared tail.
//     * subframe 0xa/0x14/0x1e: move 1/2/3 is started toward
//       (0x38/0x13c/0x1b4, 0x186) (the digit groups sliding in).
//     * every frame: the 17 sprite slots block+0x28..+0x68 are faded in
//       with the color byte of x = min(subframe, 0x1e) << 7, then the
//       box-color words 0x589d90+0x1c/+0x34 are updated to
//       (old & 0xff000000) | (A<<16 | B<<8 | C) with W = 0x28 - subframe,
//       A = 255W/40, B = 238W/40, C = 222W/40 (the box brightening as
//       the roll progresses), entryFastBox1(0, 0x589d90) is called, and
//       the subframe increments; at 0x28 the state becomes 3 (finished).
//
//   state 4 "slide-out" (61 frames, subframe 0..0x3c):
//     * subframe 0/0xa/0x14/0x1e: move 3/2/1/0 is started toward
//       (0x280, 0x186) (the digit groups sliding back out, reverse
//       order).
//     * every frame: the same 17 slots are faded OUT with the color
//       byte of x = subframe << 7 (no clamp), the subframe increments;
//       at 0x3c the state becomes 1.
//
//   any other state word: return without touching anything.
//
// The fade pass: for each of the 17 slots (the words at block+0x28,
// +0x2c, ... +0x68 are 32-bit sprite-object pointers), the eight sprite
// words at +0x30, +0x34, +0x38, +0x3c, +0x40, +0x44, +0x48, +0x4c are
// updated with the NEON pattern  vand q, 0x00FFFFFF (per 32-bit lane)
// then vorr with a (color, 0, color, 0) register pair: words
// +0x30/+0x38/+0x40/+0x48 get their TOP BYTE replaced by the fade byte
// (low 24 bits kept), words +0x34/+0x3c/+0x44/+0x4c get their top byte
// CLEARED (low 24 bits kept). There is no null check on the slot words.
//
// Source of truth: Ghidra program `dgf` - procEndScore @ 0x1b8a51 (Thumb;
// the disassembly lists the entry at 0x1b8a50, 464 instructions, body to
// 0x1b9002, 0x5b4 = 1460 bytes). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction. Key decode facts:
//
//  * Fade multiply: M2 = 0x88888889, P = M2 * x (64-bit), t = P.hi + x
//    (32-bit wrap). State 4 (0x1b8a9e/0x1b8aa0): byte =
//    (sign(x) - (t asr 5) + 0x80) mod 256 -> 128, 122, 116, 110, ...,
//    6, 0, 250, 243, ... (fade-out that wraps through 255 at subframe
//    21, down to 16 at 0x3c). State 2 (0x1b8b5c: rsb r2, r7, r2, asr #4
//    = (t asr 4) - sign): byte = ((t asr 4) - sign(x)) mod 256 ->
//    0, 12, 24, 36, 49, ..., 233, 245, 1, 13, ... (slide-in fade that
//    WRAPS at 255 between subframes 20 and 21, then clamps at 112 once
//    x saturates at min(subframe, 0x1e) << 7). The wrap is the original
//    behaviour and is reproduced exactly.
//  * Magic divisions (all of them): M = 0x66666667; q = (int32)(P.hi
//    asr S) - sign(x) with S = 2 for the digit chains and S = 4 for the
//    box chain (0x1b8bfa/0x1b8c10/0x1b8c18: rsb rA, rSign, rHi, asr #4).
//    S = 2 implements x/10, S = 4 implements x/40 (M*40/2^36 = 1 +
//    24/2^36). Verified numerically against C++ truncating division over
//    the whole reachable input domain (digits are at most 6 decimal
//    digits, |x| <= 0xffff; box inputs |x| = c*W <= 255*0x28; the
//    magics are exact for |x| up to about 9e8), so the port uses plain
//    C++ `/`.
//  * digitA is first incremented (adds r5, #1 at 0x1b8c74) and split
//    into two sprites: tens/ones idx1 = (d+1)/10 + 0xc and
//    idx2 = (d+1) - 10*((d+1)/10) + 0xc (the 0xc offsets skip the
//    leading-zero slots of the per-decade table).
//  * The decade gates are (rem || q) after q = d/10, rem = d - 10q
//    (bne/cbnz at 0x1b8d2a/2c, 0x1b8d7e/80/82, 0x1b8dee/df0,
//    0x1b8e4c/4e/50, 0x1b8e90/92/94, 0x1b8ed4/d6/d8, 0x1b8f18/1a/1c): a
//    zero decade and zero remainder skips the deeper sprites and stores
//    0 into their +0x20 words (L5[1] is written with q1 itself, which is
//    0 on that path; L6[1] likewise).
//  * Tail (0x1b8f38-0x1b8f86): move words +0x00 = 0x44200000,
//    +0x24 = 0x280, +0x34 = 0 for moves 0..3, then setSprMoveTo(move0,
//    0x24, 0x186).
//  * Counters: state 4 does subframe++ and, if > 0x3c, stores
//    {state = 1, subframe = 0}; state 2 does subframe++ and, if > 0x28,
//    stores {state = 3, subframe = 0}.
//  * Literal pool: 0x1b8d3c holds 0x006d23dc (the first fade slot =
//    block + 0x28); the loop terminator is that + 0x44 = 0x6d2420
//    (block + 0x6c), i.e. 17 slots.
//
// -- UNBOUND in the host (not live) ------------------------------------
// The stub dgf::procEndScore() in native_ports.h:9960 stays no-op; at
// integration a forwarder calls impl_procEndScore as-is (the signature
// matches the stub: no arguments). The seams are bound there (the
// getEndManageTxm/getTxmDatHead/setSprMoveTo/entryFastBox1
// native_ports targets, the endscore-block/attach-table/box-color
// mirrors). Until then the byte-exact test
// (tests/proc_end_score_test.cpp) is the only consumer; it supplies the
// fixtures.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace proc_end_score_detail {

// -- Function seams (original addresses, exact call shapes) -----------------
using ProcGetEndManageTxmFn = void* (*)(); // 0x1b8048
inline ProcGetEndManageTxmFn s_procGetEndManageTxm = nullptr;
inline void bindProcGetEndManageTxm(ProcGetEndManageTxmFn f) {
  s_procGetEndManageTxm = f;
}

using ProcGetTxmDatHeadFn = void* (*)(void*, int32_t); // 0x213ffc
inline ProcGetTxmDatHeadFn s_procGetTxmDatHead = nullptr;
inline void bindProcGetTxmDatHead(ProcGetTxmDatHeadFn f) {
  s_procGetTxmDatHead = f;
}

using ProcSetSprMoveToFn = void (*)(void*, int32_t, int32_t); // 0x20db54
inline ProcSetSprMoveToFn s_procSetSprMoveTo = nullptr;
inline void bindProcSetSprMoveTo(ProcSetSprMoveToFn f) {
  s_procSetSprMoveTo = f;
}

using ProcEntryFastBox1Fn = void (*)(void*, void*); // 0x1ac01c
inline ProcEntryFastBox1Fn s_procEntryFastBox1 = nullptr;
inline void bindProcEntryFastBox1(ProcEntryFastBox1Fn f) {
  s_procEntryFastBox1 = f;
}

// -- Global-data seams (bindable slot pointers; 32-bit addresses) ------------
inline uint8_t* p_procEndScoreBlock = nullptr; // 0x6d23b4 (state +0x0,
 // subframe +0x4, digits +0x10..+0x20,
 // diagramGroup +0x08, sprite slots
 // +0x28..+0x68, moves +0x80..+0x8c)
inline uint8_t* p_procAttachTable = nullptr; // 0x425180 (value word read at
 // 0x425180 + diagramGroup*4 + 0x10)
inline uint8_t* p_procBoxColor = nullptr; // 0x589d90 (words +0x1c and
 // +0x34 updated; base passed to
 // entryFastBox1)

// -- Helpers ---------------------------------------------------------------
// Offset shift of the 32-bit _sprmove words f1c..f34 on this host: the entry's two output pointers (f14/f18) are
// sizeof(void*) wide (SprMoveEntry in native_ports.h), so every word after them moves up by 2*(sizeof(void*)-4)
// (0 on a 32-bit host). The tail stamp below writes f24 (target x) and f34 (done latch) of each move record
// (procEndScore 0x1b8a51: r7[9] = 0x280, r7[0xd] = 0 in BN; +0x24 / +0x34 in Ghidra).
inline constexpr std::size_t kMvShift = 2 * (sizeof(void*) - 4);

// 32-bit block word -> object pointer (the original stores 32-bit
// pointers in the block; zero-extended to the host pointer width).
inline void* slotPtr(uint32_t v) {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(v));
}

// The magic-multiply division. M = 0x66666667; the original computes
// q = (int32)((M*x).hi asr S) - sign(x) (smull + asrs + rsb). The high
// word of M*x is ~ x/2.5, so (hi asr 2) ~ x/10 and (hi asr 4) ~ x/40;
// the sign subtraction is a no-op for x >= 0, and the result is EXACTLY
// C++ truncating x/10 (S = 2) or x/40 (S = 4) for every x >= 0 (verified
// exhaustively over the reachable digit and box ranges). The end-score
// digits are game-side values that are always >= 0 in the reachable
// domain; for x < 0 the original's magic yields out-of-range garbage
// (the high word of the 32-bit product is huge), which is unreachable in
// the game. The port documents C++ truncating / for that unreachable
// negative domain (locked by the S14 negative cases).
inline int32_t div10Trunc(int32_t x) { return x / 10; }
inline int32_t div40Trunc(int32_t x) { return x / 40; }

// Fade color word = byte << 24 (lsls r2, r2, #0x18 keeps only the low
// byte of the computed value). M2 = 0x88888889.
// State 4 (slide-out), x = subframe << 7:
//   v = sign(x) - ((P.hi + x) asr 5) + 0x80
inline uint32_t fadeOutColor(int32_t x) {
  const int64_t P =
      static_cast<int64_t>(static_cast<uint64_t>(static_cast<uint32_t>(x)) *
                           0x88888889ull);
  const int32_t hi = static_cast<int32_t>(static_cast<uint64_t>(P) >> 32);
  const int32_t t =
      static_cast<int32_t>(static_cast<uint32_t>(hi) + static_cast<uint32_t>(x));
  // C++20: x >> 31 is 0 or -1 (geometric shift).
  const int32_t v = (x >> 31) - (t >> 5) + 0x80;
  return static_cast<uint32_t>(static_cast<uint32_t>(v) << 24);
}

// State 2 (slide-in), x = min(subframe, 0x1e) << 7:
//   v = ((P.hi + x) asr 4) - sign(x)   (rsb r2, r7, r2, asr #4)
inline uint32_t fadeInColor(int32_t x) {
  const int64_t P =
      static_cast<int64_t>(static_cast<uint64_t>(static_cast<uint32_t>(x)) *
                           0x88888889ull);
  const int32_t hi = static_cast<int32_t>(static_cast<uint64_t>(P) >> 32);
  const int32_t t =
      static_cast<int32_t>(static_cast<uint32_t>(hi) + static_cast<uint32_t>(x));
  const int32_t v = (t >> 4) - (x >> 31);
  return static_cast<uint32_t>(static_cast<uint32_t>(v) << 24);
}

// The 17-slot fade pass (0x1b8aa8-0x1b8afa / 0x1b8b62-0x1b8bb8): for the
// slot words at block+0x28 .. block+0x68 (17 of them, no null check),
// the sprite words +0x30/+0x38/+0x40/+0x48 get top byte = color byte
// (low 24 kept via the 0x00FFFFFF NEON mask), +0x34/+0x3c/+0x44/+0x4c
// get the top byte cleared (low 24 kept).
inline void fadeSlots(uint8_t* b, uint32_t color) {
  uint32_t* w = reinterpret_cast<uint32_t*>(b);
  for (int k = 0; k < 17; ++k) {
    uint32_t* s = reinterpret_cast<uint32_t*>(slotPtr(w[0x28 / 4 + k]));
    s[0x30 / 4] = (s[0x30 / 4] & 0x00FFFFFFu) | color;
    s[0x34 / 4] = s[0x34 / 4] & 0x00FFFFFFu;
    s[0x38 / 4] = (s[0x38 / 4] & 0x00FFFFFFu) | color;
    s[0x3c / 4] = s[0x3c / 4] & 0x00FFFFFFu;
    s[0x40 / 4] = (s[0x40 / 4] & 0x00FFFFFFu) | color;
    s[0x44 / 4] = s[0x44 / 4] & 0x00FFFFFFu;
    s[0x48 / 4] = (s[0x48 / 4] & 0x00FFFFFFu) | color;
    s[0x4c / 4] = s[0x4c / 4] & 0x00FFFFFFu;
  }
}

// sprite pos16 = the SIGNED 16-bit halfword at datHead + 2 (ldrsh),
// stored as a 32-bit zero/sign-extended word at sprite +0x20.
inline void setPos16(uint8_t* spr, void* head) {
  const int16_t v = *reinterpret_cast<const int16_t*>(
      reinterpret_cast<const uint8_t*>(head) + 2);
  *reinterpret_cast<uint32_t*>(spr + 0x20) =
      static_cast<uint32_t>(static_cast<int32_t>(v));
}

} // namespace proc_end_score_detail

// impl_procEndScore - the per-frame end-score driver. Signature matches
// the stub dgf::procEndScore() (no arguments).
//
// Hardening (NOT in the original, noted here per site): a null block,
// attach table or box-color pointer returns at the top instead of
// faulting (the original always has all three).
inline void impl_procEndScore() {
  using namespace proc_end_score_detail;
  uint8_t* b = p_procEndScoreBlock;
  if (!b || !p_procAttachTable || !p_procBoxColor) return;
  uint32_t* w = reinterpret_cast<uint32_t*>(b);
  const int32_t state = static_cast<int32_t>(w[0]);
  if (state != 2 && state != 4) return;

  const uint8_t* m0p = b + 0x80; // move-slot bases (for clarity)
  (void)m0p;

  if (state == 4) {
    // ---- state 4: slide-out (61 frames) -------------------------------
    int32_t sf = static_cast<int32_t>(w[1]);
    // 0x1b8c4e/0x1b8f8e/0x1b8fa2/0x1b8fb6: independent cmp/beq checks in
    // order 0, 0xa, 0x14, 0x1e; each reloads the subframe afterwards
    // (setSprMoveTo does not change it).
    if (sf == 0) {
      s_procSetSprMoveTo(slotPtr(w[0x8c / 4]), 0x280, 0x186); // m3
      sf = static_cast<int32_t>(w[1]);
    }
    if (sf == 0xa) {
      s_procSetSprMoveTo(slotPtr(w[0x88 / 4]), 0x280, 0x186); // m2
      sf = static_cast<int32_t>(w[1]);
    }
    if (sf == 0x14) {
      s_procSetSprMoveTo(slotPtr(w[0x84 / 4]), 0x280, 0x186); // m1
      sf = static_cast<int32_t>(w[1]);
    }
    if (sf == 0x1e) {
      s_procSetSprMoveTo(slotPtr(w[0x80 / 4]), 0x280, 0x186); // m0
      sf = static_cast<int32_t>(w[1]);
    }
    // 0x1b8a82: lsls r3, r6, #0x7 (no clamp in state 4).
    fadeSlots(b, fadeOutColor(static_cast<int32_t>(static_cast<uint32_t>(sf) << 7)));
    // 0x1b8afc-0x1b8b12: subframe++; if > 0x3c -> {1, 0}.
    const int32_t nsf = sf + 1;
    w[1] = static_cast<uint32_t>(nsf);
    if (nsf > 0x3c) {
      w[0] = 1;
      w[1] = 0;
    }
    return;
  }

  // ---- state 2: slide-in (41 frames) ----------------------------------
  int32_t sf = static_cast<int32_t>(w[1]);
  if (sf == 0) {
    // ---- the big block (0x1b8c62-0x1b8f8c) ----------------------------
    const int32_t digitA = static_cast<int32_t>(w[0x10 / 4]);
    const int32_t diagramGroup = static_cast<int32_t>(w[0x08 / 4]);
    const int32_t digitB = static_cast<int32_t>(w[0x14 / 4]);
    const int32_t digitC = static_cast<int32_t>(w[0x18 / 4]);
    uint8_t* L40 = reinterpret_cast<uint8_t*>(slotPtr(w[0x30 / 4]));
    uint8_t* L41 = reinterpret_cast<uint8_t*>(slotPtr(w[0x34 / 4]));
    uint8_t* S1p = reinterpret_cast<uint8_t*>(slotPtr(w[0x38 / 4]));
    uint8_t* S2p = reinterpret_cast<uint8_t*>(slotPtr(w[0x3c / 4]));
    uint8_t* L50 = reinterpret_cast<uint8_t*>(slotPtr(w[0x44 / 4]));
    uint8_t* L51 = reinterpret_cast<uint8_t*>(slotPtr(w[0x48 / 4]));
    uint8_t* L52 = reinterpret_cast<uint8_t*>(slotPtr(w[0x4c / 4]));
    uint8_t* L60 = reinterpret_cast<uint8_t*>(slotPtr(w[0x54 / 4]));
    uint8_t* L61 = reinterpret_cast<uint8_t*>(slotPtr(w[0x58 / 4]));
    uint8_t* L62 = reinterpret_cast<uint8_t*>(slotPtr(w[0x5c / 4]));
    uint8_t* L63 = reinterpret_cast<uint8_t*>(slotPtr(w[0x60 / 4]));
    uint8_t* L64 = reinterpret_cast<uint8_t*>(slotPtr(w[0x64 / 4]));
    uint8_t* L65 = reinterpret_cast<uint8_t*>(slotPtr(w[0x68 / 4]));

    // 0x1b8c74: adds r5, #1 - digitA is incremented before the split.
    const int32_t r5 = digitA + 1;
    const int32_t q1 = div10Trunc(r5);

    // L4[0] (0x1b8c82-0x1b8c98)
    void* txm = s_procGetEndManageTxm();
    void* head = s_procGetTxmDatHead(txm, q1 + 0xc);
    *reinterpret_cast<uint32_t*>(L40 + 0x50) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
    // L4[1] (0x1b8ca0-0x1b8cb8): FRESH getEndManageTxm (0x1b8ca0:
    // bl 0x1b8048); idx = (r5 - 10*q1) + 0xc - r7 was scaled to 5*q1
    // at 0x1b8c90 (add r7, r7, r7, lsl #4) BEFORE being reused here
    // (0x1b8ca4: sub r1, r5, r7, lsl #1 -> r5 - 2*(5*q1) = r5 - 10*q1,
    // the ones digit of r5), then 0x1b8ca8: adds #0xc.
    txm = s_procGetEndManageTxm();
    head = s_procGetTxmDatHead(txm, (r5 - 10 * q1) + 0xc);
    *reinterpret_cast<uint32_t*>(L41 + 0x50) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));

    // attach-table value (0x1b8cae-0x1b8cc0):
    // *(int32*)(0x425180 + diagramGroup*4 + 0x10)
    const uint32_t taddr =
        0x425180u + static_cast<uint32_t>(diagramGroup) * 4u + 0x10u;
    const int32_t tableval = static_cast<int32_t>(
        *reinterpret_cast<const uint32_t*>(p_procAttachTable + (taddr - 0x425180u)));

    // S1 (0x1b8cc6-0x1b8cd0)
    txm = s_procGetEndManageTxm();
    head = s_procGetTxmDatHead(txm, digitB + tableval);
    *reinterpret_cast<uint32_t*>(S1p + 0x50) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
    // S2 (0x1b8cd4-0x1b8ce2)
    const int32_t digitD = static_cast<int32_t>(w[0x1c / 4]);
    txm = s_procGetEndManageTxm();
    head = s_procGetTxmDatHead(txm, digitC + tableval);
    *reinterpret_cast<uint32_t*>(S2p + 0x50) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));

    // L5[0] (0x1b8cee-0x1b8d28)
    const int32_t digitE = static_cast<int32_t>(w[0x20 / 4]);
    const int32_t qD1 = div10Trunc(digitD);
    txm = s_procGetEndManageTxm();
    head = s_procGetTxmDatHead(txm, digitD - 10 * qD1 + 2);
    *reinterpret_cast<uint32_t*>(L50 + 0x50) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
    setPos16(L50, head);
    const int32_t qD2 = div10Trunc(qD1);
    const int32_t remD1 = qD1 - 10 * qD2;
    if (remD1 != 0 || qD1 != 0) {
      // L5[1] (0x1b8d40-0x1b8d70)
      txm = s_procGetEndManageTxm();
      head = s_procGetTxmDatHead(txm, remD1 + 2);
      *reinterpret_cast<uint32_t*>(L51 + 0x50) =
          static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
      setPos16(L51, head);
      const int32_t qD3 = div10Trunc(qD2);
      const int32_t remD2 = qD2 - 10 * qD3;
      if (remD2 != 0 || qD2 != 0) {
        // L5[2] (0x1b8d84-0x1b8d9a)
        txm = s_procGetEndManageTxm();
        head = s_procGetTxmDatHead(txm, remD2 + 2);
        *reinterpret_cast<uint32_t*>(L52 + 0x50) =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
        setPos16(L52, head);
      } else {
        *reinterpret_cast<uint32_t*>(L52 + 0x20) = 0; // 0x1b8d32-36
      }
    } else {
      // 0x1b8d2e-0x1b8d36: L5[1].pos16 = q1 (== 0 on this path),
      // L5[2].pos16 = 0.
      *reinterpret_cast<uint32_t*>(L51 + 0x20) =
          static_cast<uint32_t>(static_cast<uint32_t>(qD1));
      *reinterpret_cast<uint32_t*>(L52 + 0x20) = 0;
    }

    // ---- L6 chain (0x1b8d9c-0x1b8f36), digitE -------------------------
    const int32_t qE1 = div10Trunc(digitE);
    txm = s_procGetEndManageTxm();
    head = s_procGetTxmDatHead(txm, digitE - 10 * qE1 + 2);
    *reinterpret_cast<uint32_t*>(L60 + 0x50) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
    setPos16(L60, head);
    const int32_t qE2 = div10Trunc(qE1);
    const int32_t remE1 = qE1 - 10 * qE2;
    if (remE1 != 0 || qE1 != 0) {
      // L6[1] (0x1b8e12-0x1b8e48)
      txm = s_procGetEndManageTxm();
      head = s_procGetTxmDatHead(txm, remE1 + 2);
      *reinterpret_cast<uint32_t*>(L61 + 0x50) =
          static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
      setPos16(L61, head);
      const int32_t qE3 = div10Trunc(qE2);
      const int32_t remE2 = qE2 - 10 * qE3;
      if (remE2 != 0 || qE2 != 0) {
        // L6[2] (0x1b8e52-0x1b8e8c)
        txm = s_procGetEndManageTxm();
        head = s_procGetTxmDatHead(txm, remE2 + 2);
        *reinterpret_cast<uint32_t*>(L62 + 0x50) =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
        setPos16(L62, head);
        const int32_t qE4 = div10Trunc(qE3);
        const int32_t remE3 = qE3 - 10 * qE4;
        if (remE3 != 0 || qE3 != 0) {
          // L6[3] (0x1b8e96-0x1b8ed0)
          txm = s_procGetEndManageTxm();
          head = s_procGetTxmDatHead(txm, remE3 + 2);
          *reinterpret_cast<uint32_t*>(L63 + 0x50) =
              static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
          setPos16(L63, head);
          const int32_t qE5 = div10Trunc(qE4);
          const int32_t remE4 = qE4 - 10 * qE5;
          if (remE4 != 0 || qE4 != 0) {
            // L6[4] (0x1b8eda-0x1b8f14)
            txm = s_procGetEndManageTxm();
            head = s_procGetTxmDatHead(txm, remE4 + 2);
            *reinterpret_cast<uint32_t*>(L64 + 0x50) =
                static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
            setPos16(L64, head);
            const int32_t qE6 = div10Trunc(qE5);
            const int32_t remE5 = qE5 - 10 * qE6;
            if (remE5 != 0 || qE5 != 0) {
              // L6[5] (0x1b8f20-0x1b8f36)
              txm = s_procGetEndManageTxm();
              head = s_procGetTxmDatHead(txm, remE5 + 2);
              *reinterpret_cast<uint32_t*>(L65 + 0x50) =
                  static_cast<uint32_t>(reinterpret_cast<uintptr_t>(head));
              setPos16(L65, head);
            } else {
              *reinterpret_cast<uint32_t*>(L65 + 0x20) = 0; // 0x1b8e0a
            }
          } else {
            // 0x1b8e04-0x1b8e0e
            *reinterpret_cast<uint32_t*>(L64 + 0x20) = 0;
            *reinterpret_cast<uint32_t*>(L65 + 0x20) = 0;
          }
        } else {
          // 0x1b8dfe-0x1b8e0e
          *reinterpret_cast<uint32_t*>(L63 + 0x20) = 0;
          *reinterpret_cast<uint32_t*>(L64 + 0x20) = 0;
          *reinterpret_cast<uint32_t*>(L65 + 0x20) = 0;
        }
      } else {
        // 0x1b8df8-0x1b8e0e
        *reinterpret_cast<uint32_t*>(L62 + 0x20) = 0;
        *reinterpret_cast<uint32_t*>(L63 + 0x20) = 0;
        *reinterpret_cast<uint32_t*>(L64 + 0x20) = 0;
        *reinterpret_cast<uint32_t*>(L65 + 0x20) = 0;
      }
    } else {
      // 0x1b8df2-0x1b8e0e: L6[1].pos16 = qE1 (== 0 on this path),
      // L6[2..5].pos16 = 0.
      *reinterpret_cast<uint32_t*>(L61 + 0x20) =
          static_cast<uint32_t>(static_cast<uint32_t>(qE1));
      *reinterpret_cast<uint32_t*>(L62 + 0x20) = 0;
      *reinterpret_cast<uint32_t*>(L63 + 0x20) = 0;
      *reinterpret_cast<uint32_t*>(L64 + 0x20) = 0;
      *reinterpret_cast<uint32_t*>(L65 + 0x20) = 0;
    }

    // ---- tail (0x1b8f38-0x1b8f8c): stamp moves 0..3, start move 0 -----
    uint8_t* mv0 = reinterpret_cast<uint8_t*>(slotPtr(w[0x80 / 4]));
    uint8_t* mv1 = reinterpret_cast<uint8_t*>(slotPtr(w[0x84 / 4]));
    uint8_t* mv2 = reinterpret_cast<uint8_t*>(slotPtr(w[0x88 / 4]));
    uint8_t* mv3 = reinterpret_cast<uint8_t*>(slotPtr(w[0x8c / 4]));
    uint8_t* mvs[4] = {mv0, mv1, mv2, mv3};
    for (int k = 0; k < 4; ++k) {
      uint8_t* mv = mvs[k];
      *reinterpret_cast<uint32_t*>(mv + 0x00) = 0x44200000u;
      *reinterpret_cast<uint32_t*>(mv + 0x24 + kMvShift) = 0x280u;  // f24 target x (host offset)
      *reinterpret_cast<uint32_t*>(mv + 0x34 + kMvShift) = 0u;      // f34 done latch (host offset)
    }
    s_procSetSprMoveTo(reinterpret_cast<void*>(mv0), 0x24, 0x186);
    // 0x1b8f8a: subframe reloaded (still 0); the b 0x1b8b24 below
    // re-dispatches, skipping the subframe-0 check.
    sf = static_cast<int32_t>(w[1]);
  }
  // 0x1b8fde/0x1b8ff0/0x1b8fca: independent cmp/beq checks in order
  // 0xa, 0x14, 0x1e; each reloads the subframe afterwards.
  if (sf == 0xa) {
    s_procSetSprMoveTo(slotPtr(w[0x84 / 4]), 0x38, 0x186); // m1
    sf = static_cast<int32_t>(w[1]);
  }
  if (sf == 0x14) {
    s_procSetSprMoveTo(slotPtr(w[0x88 / 4]), 0x13c, 0x186); // m2
    sf = static_cast<int32_t>(w[1]);
  }
  if (sf == 0x1e) {
    s_procSetSprMoveTo(slotPtr(w[0x8c / 4]), 0x1b4, 0x186); // m3
    sf = static_cast<int32_t>(w[1]);
  }

  // ---- shared tail: fade-in pass (0x1b8b36-0x1b8bb8) ------------------
  const int32_t c = (0x1e >= sf) ? sf : 0x1e; // 0x1b8b42-0x1b8b44
  fadeSlots(b,
            fadeInColor(static_cast<int32_t>(static_cast<uint32_t>(c) << 7)));

  // ---- box color (0x1b8bba-0x1b8c28) ----------------------------------
  // W = 0x28 - subframe (rsb.w r6, r6, #0x28); x_A = 255*W (rsb r3, r6,
  // r6, lsl #8 = (W<<8) - W), x_B = 238*W (mul lr, lr, r6), x_C = 222*W
  // (mul r6, r1, r6 with r1 = 0xde); each is magic-divided by 40.
  const int32_t W = 0x28 - sf;
  const int32_t xA = static_cast<int32_t>(255u * static_cast<uint32_t>(W));
  const int32_t xB = static_cast<int32_t>(238u * static_cast<uint32_t>(W));
  const int32_t xC = static_cast<int32_t>(222u * static_cast<uint32_t>(W));
  const uint32_t A = static_cast<uint32_t>(div40Trunc(xA));
  const uint32_t B = static_cast<uint32_t>(div40Trunc(xB));
  const uint32_t C = static_cast<uint32_t>(div40Trunc(xC));
  const uint32_t word24 = (A << 16) | (B << 8) | C; // 0x1b8c02-0x1b8c1c
  // 0x1b8bee-0x1b8bf0: both old words are read BEFORE either store.
  uint32_t* bx = reinterpret_cast<uint32_t*>(p_procBoxColor);
  const uint32_t old1c = bx[0x1c / 4]; // 0x589da4
  const uint32_t old34 = bx[0x34 / 4]; // 0x589dc4
  bx[0x34 / 4] = (old34 & 0xff000000u) | word24; // 0x1b8c22-24
  bx[0x1c / 4] = (old1c & 0xff000000u) | word24; // 0x1b8c20-26
  s_procEntryFastBox1(nullptr, reinterpret_cast<void*>(p_procBoxColor));

  // ---- counter (0x1b8c2c-0x1b8c4a): subframe++; if > 0x28 -> {3, 0} ----
  const int32_t nsf = sf + 1;
  w[1] = static_cast<uint32_t>(nsf);
  if (nsf > 0x28) {
    w[0] = 3;
    w[1] = 0;
  }
}

} // namespace dgf
