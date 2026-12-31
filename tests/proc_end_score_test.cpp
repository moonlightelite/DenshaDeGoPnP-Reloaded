// Locks the procEndScore (0x1b8a51) port against the disassembly.
//
// procEndScore is a per-frame state machine over the 0x6d23b4 end-score
// block (word 0 = state, word 1 = subframe). The port is driven purely
// through seams (getEndManageTxm / getTxmDatHead / setSprMoveTo /
// entryFastBox1 + the block / attach-table / box-color pointers), so the
// lock is: build block + sprite + move + box fixtures, run one frame, and
// assert the EXACT seam-call sequence (arguments included), the exact
// sprite/move/box stores, and the exact state/subframe update.
//
// Key locked behaviours (all verified against the raw disassembly):
//  * state 4 (slide-out, 61 frames): subframe 0/0xa/0x14/0x1e start
//    move 3/2/1/0 toward (0x280, 0x186); every frame fades the 17 slots
//    with byte = (sign(x) - ((P.hi+x) asr 5) + 0x80) mod 256,
//    x = subframe << 7, P = 0x88888889 * x (128, 122, 116, ..., 0, 250,
//    ...); at subframe 0x3c the state becomes 1 and the subframe resets.
//  * state 2 (slide-in, 41 frames): subframe 0 runs the big block
//    (digit odometer build + tail), subframe 0xa/0x14/0x1e start move
//    1/2/3 toward (0x38/0x13c/0x1b4, 0x186); every frame fades with
//    byte = (((P.hi+x) asr 4) - sign(x)) mod 256, x = min(sf, 0x1e) << 7
//    (0, 12, 24, ..., 245, 1, 13, ..., clamps at 112 - the wrap at 255
//    is the original behaviour), updates the box words to
//    (old & 0xff000000) | (A<<16 | B<<8 | C) with W = 0x28 - sf and
//    A/B/C = 255W/40, 238W/40, 222W/40, calls entryFastBox1(0, box), and
//    at subframe 0x28 the state becomes 3.
//  * fade pass: 17 slot words (block+0x28..+0x68) are dereferenced (no
//    null check); per sprite, +0x30/+0x38/+0x40/+0x48 get the top byte
//    replaced by the fade byte and +0x34/+0x3c/+0x44/+0x4c get the top
//    byte cleared, low 24 bits kept (the NEON 0x00FFFFFF mask).
//  * big block: q = digit/10 (the M = 0x66666667 magic is EXACTLY C++
//    truncation for every x >= 0; the reachable digits are
//    non-negative, and the S14 negative cases lock the port's
//    documented C++ / for the unreachable negative domain, where the
//    original's magic yields out-of-range garbage); digitA is
//    incremented first and its two sprites use q1 + 0xc and
//    (r5 - 10*q1) + 0xc (the ones digit - the original reuses the
//    5*q1-scaled register); digits B/C are offset by the attach-table
//    value at 0x425180 + diagramGroup*4 + 0x10; the L5 (digitD) and L6
//    (digitE) chains run while (rem || q) with q_0 = the digit and
//    rem_k = q_{k-1} - 10*q_k - sprite k gets idx rem_k + 2; a false
//    gate stores 0 into the deeper +0x20 words (after a false gate-1
//    the next sprite gets q1, which is 0 on that path); the tail
//    stamps all four moves (+0x00 = 0x44200000, +0x24 = 0x280, +0x34
//    = 0) and starts move 0 toward (0x24, 0x186).

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/proc_end_score.h"

using namespace dgf;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    ++checks;                                                              \
    if (!(cond)) {                                                         \
      ++failures;                                                          \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);               \
    }                                                                      \
  } while (0)

// -- Seam recording ----------------------------------------------------------
struct HeadCall {
  void* txm;
  int32_t idx;
};
struct MoveCall {
  void* mv;
  int32_t x;
  int32_t y;
};
struct BoxCall {
  void* a;
  void* b;
};
static int g_nTxm = 0;
static HeadCall g_heads[32];
static int g_nHeads = 0;
static MoveCall g_moves[16];
static int g_nMoves = 0;
static BoxCall g_boxes[8];
static int g_nBoxes = 0;
static uint8_t* g_headFxt[13]; // 0x20 bytes each

// The 8 sprite fade words (+0x30..+0x4c) checked in every scenario, and the
// state-guard state values.
static const uint32_t kSprOffs[8] = {0x30u, 0x34u, 0x38u, 0x3cu, 0x40u,
                                     0x44u, 0x48u, 0x4cu};
static const uint32_t kGuardStates[5] = {0u, 1u, 3u, 5u, 0x2au};

static void* seamGetEndManageTxm() {
  ++g_nTxm;
  return reinterpret_cast<void*>(0x00300000u);
}
static void* seamGetTxmDatHead(void* txm, int32_t idx) {
  const int i = g_nHeads;
  g_heads[i].txm = txm;
  g_heads[i].idx = idx;
  ++g_nHeads;
  return g_headFxt[i];
}
static void seamSetSprMoveTo(void* mv, int32_t x, int32_t y) {
  g_moves[g_nMoves].mv = mv;
  g_moves[g_nMoves].x = x;
  g_moves[g_nMoves].y = y;
  ++g_nMoves;
}
static void seamEntryFastBox1(void* a, void* b) {
  g_boxes[g_nBoxes].a = a;
  g_boxes[g_nBoxes].b = b;
  ++g_nBoxes;
}

// -- Fixtures (32-bit region; the block stores 32-bit pointers) --------------
static uint8_t* g_base = nullptr;
static uint8_t* g_block;  // 0x90 bytes
static uint8_t* g_spr[17]; // 0x60 bytes each (slot order: block+0x28..+0x68)
static uint8_t* g_mov[4];  // 0x40 bytes each (block+0x80..+0x8c)
static uint8_t* g_table; // 0x40 bytes (attach-table base; 0x425180 mirror)
static uint8_t* g_box;   // 0x80 bytes (0x589d90 mirror)

static uint32_t* wordOf(const uint8_t* p, uint32_t off) {
  return reinterpret_cast<uint32_t*>(const_cast<uint8_t*>(p) + off);
}

static void setBlockField(uint32_t off, uint32_t v) { *wordOf(g_block, off) = v; }
static uint32_t getBlockField(uint32_t off) { return *wordOf(g_block, off); }

// Initial sprite word pattern (distinct per sprite and offset).
static uint32_t sprInit(uint32_t k, uint32_t off) {
  const uint32_t a = 0x11 + k, b = 0x22 + k, c = 0x33 + k, d = 0x44 + k;
  (void)off;
  return (a << 24) | (b << 16) | (c << 8) | d;
}
// Expected fade result: off 0x30/0x38/0x40/0x48 -> top byte = F; the rest
// of the listed offsets -> top byte 0. Low 24 bits always kept.
static uint32_t sprFade(uint32_t k, uint32_t off, uint32_t F) {
  const uint32_t a = 0x11 + k, b = 0x22 + k, c = 0x33 + k, d = 0x44 + k;
  const uint32_t low24 = ((b << 16) | (c << 8) | d) & 0xFFFFFFu;
  if (off == 0x30 || off == 0x38 || off == 0x40 || off == 0x48)
    return ((F & 0xFFu) << 24) | low24;
  return low24; // 0x34, 0x3c, 0x44, 0x4c
}

static void resetAll() {
  memset(g_base, 0, 0x2000);
  // Sprite slot words: block+0x28 (spr0) .. block+0x68 (spr16).
  for (uint32_t k = 0; k < 17; ++k) setBlockField(0x28 + k * 4,
                                                  (uint32_t)(uint64_t)g_spr[k]);
  // Move words: block+0x80..+0x8c.
  for (uint32_t k = 0; k < 4; ++k) setBlockField(0x80 + k * 4,
                                                 (uint32_t)(uint64_t)g_mov[k]);
  // Digits / diagram group / state / subframe are set per scenario.
  // Sprite contents: distinctive init.
  for (uint32_t k = 0; k < 17; ++k) {
    for (uint32_t j = 0; j < 8; ++j) {
      *wordOf(g_spr[k], kSprOffs[j]) = sprInit(k, kSprOffs[j]);
    }
    *wordOf(g_spr[k], 0x50) = 0x5A5A0000u + k; // datHead sentinel
    *wordOf(g_spr[k], 0x20) = 0x7777u;         // pos16 sentinel
  }
  // datHead fixtures: (int16)(head + 2) = 0x1000 + i (signed 16-bit).
  for (uint32_t i = 0; i < 13; ++i) {
    memset(g_headFxt[i], 0, 0x20);
    *reinterpret_cast<uint16_t*>(g_headFxt[i] + 2) = (uint16_t)(0x1000 + i);
  }
  // Attach table: the big block reads [base + group*4 + 0x10] (group 0
  // -> +0x10, group 3 -> +0x1c).
  *wordOf(g_table, 0x10) = 0x111;
  *wordOf(g_table, 0x1c) = 0x400;
  // Box: distinctive top bytes to check preservation.
  *wordOf(g_box, 0x1c) = 0xAB000000u;
  *wordOf(g_box, 0x34) = 0xCD000000u;
  // Recordings.
  g_nTxm = 0;
  g_nHeads = 0;
  g_nMoves = 0;
  g_nBoxes = 0;
}

// Standard digits used by most scenarios.
static void setDigits(int32_t A, int32_t B, int32_t C, int32_t D, int32_t E,
                      int32_t group) {
  setBlockField(0x10, (uint32_t)A);
  setBlockField(0x14, (uint32_t)B);
  setBlockField(0x18, (uint32_t)C);
  setBlockField(0x1c, (uint32_t)D);
  setBlockField(0x20, (uint32_t)E);
  setBlockField(0x08, (uint32_t)group);
}

static void assertFadeAll(uint32_t F) {
  for (uint32_t k = 0; k < 17; ++k)
    for (uint32_t j = 0; j < 8; ++j)
      CHECK(*wordOf(g_spr[k], kSprOffs[j]) == sprFade(k, kSprOffs[j], F));
}

static void expectHeads(int n, const int32_t* idxs) {
  CHECK(g_nHeads == n);
  CHECK(g_nTxm == n);
  for (int i = 0; i < n && i < g_nHeads; ++i) {
    CHECK(g_heads[i].txm == reinterpret_cast<void*>(0x00300000u));
    CHECK(g_heads[i].idx == idxs[i]);
  }
}

int main() {
  g_base = static_cast<uint8_t*>(
      mmap(nullptr, 0x2000, PROT_READ | PROT_WRITE,
           MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
  if (g_base == MAP_FAILED) {
    printf("mmap(MAP_32BIT) failed\n");
    return 2;
  }
  g_block = g_base + 0x000;
  for (uint32_t k = 0; k < 17; ++k) g_spr[k] = g_base + 0x100 + k * 0x60;
  for (uint32_t k = 0; k < 4; ++k) g_mov[k] = g_base + 0x800 + k * 0x40;
  for (uint32_t i = 0; i < 13; ++i) g_headFxt[i] = g_base + 0x900 + i * 0x20;
  g_table = g_base + 0xb00;
  g_box = g_base + 0xc00;

  dgf::proc_end_score_detail::bindProcGetEndManageTxm(seamGetEndManageTxm);
  dgf::proc_end_score_detail::bindProcGetTxmDatHead(seamGetTxmDatHead);
  dgf::proc_end_score_detail::bindProcSetSprMoveTo(seamSetSprMoveTo);
  dgf::proc_end_score_detail::bindProcEntryFastBox1(seamEntryFastBox1);
  dgf::proc_end_score_detail::p_procEndScoreBlock = g_block;
  dgf::proc_end_score_detail::p_procAttachTable = g_table;
  dgf::proc_end_score_detail::p_procBoxColor = g_box;

  // -- S1: state guard (0, 1, 3, 5, 0x2a -> no-op) --------------------------
  for (uint32_t si = 0; si < 5; ++si) {
    const uint32_t st = kGuardStates[si];
    resetAll();
    setBlockField(0x0, st);
    setBlockField(0x4, 7);
    impl_procEndScore();
    CHECK(g_nTxm == 0);
    CHECK(g_nHeads == 0);
    CHECK(g_nMoves == 0);
    CHECK(g_nBoxes == 0);
    CHECK(getBlockField(0x0) == st);
    CHECK(getBlockField(0x4) == 7);
  }

  // -- S2: state 4, sf = 5 (no move trigger, mid fade) ----------------------
  {
    resetAll();
    setBlockField(0x0, 4);
    setBlockField(0x4, 5);
    impl_procEndScore();
    CHECK(g_nMoves == 0);
    CHECK(g_nBoxes == 0);
    CHECK(g_nHeads == 0);
    assertFadeAll(98); // f4[5]
    CHECK(getBlockField(0x0) == 4);
    CHECK(getBlockField(0x4) == 6);
  }

  // -- S3: state 4, sf = 0 (m3 -> (0x280, 0x186)) ----------------------------
  {
    resetAll();
    setBlockField(0x0, 4);
    setBlockField(0x4, 0);
    impl_procEndScore();
    CHECK(g_nMoves == 1);
    CHECK(g_moves[0].mv == (void*)g_mov[3]);
    CHECK(g_moves[0].x == 0x280);
    CHECK(g_moves[0].y == 0x186);
    CHECK(g_nBoxes == 0);
    assertFadeAll(128); // f4[0]
    CHECK(getBlockField(0x0) == 4);
    CHECK(getBlockField(0x4) == 1);
  }

  // -- S4: state 4, sf = 0xa/0x14/0x1e (m2/m1/m0 -> (0x280, 0x186)) ----------
  {
    struct {
      uint32_t sf;
      uint32_t mv; // index
      uint32_t byte;
      uint32_t next;
    } cs[3] = {{0xa, 2, 67, 0xb}, {0x14, 1, 6, 0x15}, {0x1e, 0, 200, 0x1f}};
    for (auto& c : cs) {
      resetAll();
      setBlockField(0x0, 4);
      setBlockField(0x4, c.sf);
      impl_procEndScore();
      CHECK(g_nMoves == 1);
      CHECK(g_moves[0].mv == (void*)g_mov[c.mv]);
      CHECK(g_moves[0].x == 0x280);
      CHECK(g_moves[0].y == 0x186);
      assertFadeAll(c.byte);
      CHECK(getBlockField(0x0) == 4);
      CHECK(getBlockField(0x4) == c.next);
    }
  }

  // -- S5: state 4, sf = 0x3c (transition -> state 1, subframe 0) ------------
  {
    resetAll();
    setBlockField(0x0, 4);
    setBlockField(0x4, 0x3c);
    impl_procEndScore();
    CHECK(g_nMoves == 0);
    assertFadeAll(16); // f4[0x3c]
    CHECK(getBlockField(0x0) == 1);
    CHECK(getBlockField(0x4) == 0);
  }

  // -- S6: state 4, sf = 0x3b (one before the transition) --------------------
  {
    resetAll();
    setBlockField(0x0, 4);
    setBlockField(0x4, 0x3b);
    impl_procEndScore();
    CHECK(g_nMoves == 0);
    assertFadeAll(23); // f4[0x3b]
    CHECK(getBlockField(0x0) == 4);
    CHECK(getBlockField(0x4) == 0x3c);
  }

  // -- S7: state 2, sf = 0 (big block): A=9, B=2, C=3, D=500, E=50000, g=3 --
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 0);
    setDigits(9, 2, 3, 500, 50000, 3);
    impl_procEndScore();
    // 12 heads: L4[0], L4[1], S1, S2, L5[0..2], L6[0..4] (L6[5]
    // skipped: qE5 = 0). L5[2] = (5 - 0) + 2 = 7 (remD2 = qD2 -
    // 10*qD3 = 5); L6[4] = (5 - 0) + 2 = 7 (remE4 = qE4 - 10*qE5 = 5).
    const int32_t idxs[12] = {0xd, 0xc, 0x402, 0x403, 2, 2, 7, 2, 2, 2, 2, 7};
    expectHeads(12, idxs);
    // datHead stores (fixture i went to the i-th processed sprite).
    CHECK(*wordOf(g_spr[2], 0x50) == (uint32_t)(uint64_t)g_headFxt[0]); // L4[0]
    CHECK(*wordOf(g_spr[3], 0x50) == (uint32_t)(uint64_t)g_headFxt[1]); // L4[1]
    CHECK(*wordOf(g_spr[4], 0x50) == (uint32_t)(uint64_t)g_headFxt[2]); // S1
    CHECK(*wordOf(g_spr[5], 0x50) == (uint32_t)(uint64_t)g_headFxt[3]); // S2
    CHECK(*wordOf(g_spr[7], 0x50) == (uint32_t)(uint64_t)g_headFxt[4]); // L5[0]
    CHECK(*wordOf(g_spr[8], 0x50) == (uint32_t)(uint64_t)g_headFxt[5]); // L5[1]
    CHECK(*wordOf(g_spr[9], 0x50) == (uint32_t)(uint64_t)g_headFxt[6]); // L5[2]
    CHECK(*wordOf(g_spr[11], 0x50) == (uint32_t)(uint64_t)g_headFxt[7]); // L6[0]
    CHECK(*wordOf(g_spr[12], 0x50) == (uint32_t)(uint64_t)g_headFxt[8]); // L6[1]
    CHECK(*wordOf(g_spr[13], 0x50) == (uint32_t)(uint64_t)g_headFxt[9]); // L6[2]
    CHECK(*wordOf(g_spr[14], 0x50) == (uint32_t)(uint64_t)g_headFxt[10]); // L6[3]
    CHECK(*wordOf(g_spr[15], 0x50) == (uint32_t)(uint64_t)g_headFxt[11]); // L6[4]
    CHECK(*wordOf(g_spr[16], 0x50) == 0x5A5A0010u); // L6[5] untouched
    // pos16 = (int16)(head + 2) = 0x1000 + i.
    CHECK(*wordOf(g_spr[7], 0x20) == 0x1004);
    CHECK(*wordOf(g_spr[8], 0x20) == 0x1005);
    CHECK(*wordOf(g_spr[9], 0x20) == 0x1006);
    CHECK(*wordOf(g_spr[11], 0x20) == 0x1007);
    CHECK(*wordOf(g_spr[12], 0x20) == 0x1008);
    CHECK(*wordOf(g_spr[13], 0x20) == 0x1009);
    CHECK(*wordOf(g_spr[14], 0x20) == 0x100a);
    CHECK(*wordOf(g_spr[15], 0x20) == 0x100b);
    CHECK(*wordOf(g_spr[16], 0x20) == 0); // L6[5] zeroed (H5 false)
    // Tail: moves stamped, move 0 started.
    for (uint32_t k = 0; k < 4; ++k) {
      CHECK(*wordOf(g_mov[k], 0x00) == 0x44200000u);
      // host offsets of f24 / f34: the move entry's two output pointers are sizeof(void*) wide
      CHECK(*wordOf(g_mov[k], 0x24 + 2 * (sizeof(void*) - 4)) == 0x280u);
      CHECK(*wordOf(g_mov[k], 0x34 + 2 * (sizeof(void*) - 4)) == 0u);
    }
    CHECK(g_nMoves == 1);
    CHECK(g_moves[0].mv == (void*)g_mov[0]);
    CHECK(g_moves[0].x == 0x24);
    CHECK(g_moves[0].y == 0x186);
    // Fade (sf = 0 -> byte 0): top bytes cleared everywhere.
    assertFadeAll(0);
    // Box: W = 40 -> 0xFFEEDE, top bytes preserved.
    CHECK(g_nBoxes == 1);
    CHECK(g_boxes[0].a == nullptr);
    CHECK(g_boxes[0].b == (void*)g_box);
    CHECK(*wordOf(g_box, 0x1c) == 0xABFFEEDEu);
    CHECK(*wordOf(g_box, 0x34) == 0xCDFFEEDEu);
    CHECK(getBlockField(0x0) == 2);
    CHECK(getBlockField(0x4) == 1);
  }

  // -- S8: state 2, sf = 0xa (m1 -> (0x38, 0x186); no big block) --------------
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 0xa);
    impl_procEndScore();
    CHECK(g_nMoves == 1);
    CHECK(g_moves[0].mv == (void*)g_mov[1]);
    CHECK(g_moves[0].x == 0x38);
    CHECK(g_moves[0].y == 0x186);
    CHECK(g_nHeads == 0);
    assertFadeAll(122); // f2[0xa]
    CHECK(g_nBoxes == 1);
    CHECK(*wordOf(g_box, 0x1c) == 0xABBFB2A6u); // W = 30
    CHECK(*wordOf(g_box, 0x34) == 0xCDBFB2A6u);
    CHECK(getBlockField(0x0) == 2);
    CHECK(getBlockField(0x4) == 0xb);
  }

  // -- S9: state 2, sf = 0x14 (m2 -> (0x13c, 0x186)) ---------------------------
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 0x14);
    impl_procEndScore();
    CHECK(g_nMoves == 1);
    CHECK(g_moves[0].mv == (void*)g_mov[2]);
    CHECK(g_moves[0].x == 0x13c);
    CHECK(g_moves[0].y == 0x186);
    assertFadeAll(245); // f2[0x14]
    CHECK(*wordOf(g_box, 0x1c) == 0xAB7F776Fu); // W = 20
    CHECK(getBlockField(0x4) == 0x15);
  }

  // -- S10: state 2, sf = 0x1e (m3 -> (0x1b4, 0x186)) --------------------------
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 0x1e);
    impl_procEndScore();
    CHECK(g_nMoves == 1);
    CHECK(g_moves[0].mv == (void*)g_mov[3]);
    CHECK(g_moves[0].x == 0x1b4);
    CHECK(g_moves[0].y == 0x186);
    assertFadeAll(112); // f2[0x1e] (clamped)
    CHECK(*wordOf(g_box, 0x1c) == 0xAB3F3B37u); // W = 10
    CHECK(getBlockField(0x4) == 0x1f);
  }

  // -- S11: state 2, sf = 21 (fade wrap: 245 -> 1) -----------------------------
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 21);
    impl_procEndScore();
    CHECK(g_nMoves == 0);
    assertFadeAll(1);
    CHECK(*wordOf(g_box, 0x1c) == 0xAB797169u); // W = 19: A=121 B=113 C=105
    CHECK(getBlockField(0x4) == 22);
  }

  // -- S12: state 2, sf = 0x27 (W = 1; c = min(sf, 0x1e) = 0x1e) ----------------
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 0x27);
    impl_procEndScore();
    CHECK(g_nMoves == 0);
    assertFadeAll(112);
    CHECK(*wordOf(g_box, 0x1c) == 0xAB060505u); // W = 1: A=6 B=5 C=5
    CHECK(getBlockField(0x4) == 0x28);
  }

  // -- S13: state 2, sf = 0x28 (transition -> state 3, subframe 0) --------------
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 0x28);
    impl_procEndScore();
    CHECK(g_nMoves == 0);
    assertFadeAll(112);
    CHECK(*wordOf(g_box, 0x1c) == 0xAB000000u); // W = 0 -> only top byte left
    CHECK(*wordOf(g_box, 0x34) == 0xCD000000u);
    CHECK(getBlockField(0x0) == 3);
    CHECK(getBlockField(0x4) == 0);
  }

  // -- S14: digit edge cases (state 2, sf = 0) ----------------------------------
  {
    struct {
      int32_t A, D, E;
      int n;
      int32_t idxs[12];
      // pos16 expectations for the L5/L6 sprites (sentinel = unchanged).
      uint32_t p[/*L5[0],L5[1],L5[2],L6[0]..L6[5]*/ 9];
    } cs[9];

    // L4 pairs by A: A=0 -> (0xc, 0xd); A=4 -> (0xc, 0x11); A=-1 ->
    // (0xc, 0xc) (r5 = 0, stays in the exact C++ / domain); A=9 ->
    // (0xd, 0xc) (r5 = 10, ones digit 0).
    // D=500: qD1 = 50, qD2 = 5 -> L5 = (2, 2, 7): L5[0] = 500 - 500 + 2,
    // L5[1] = (50 - 50) + 2, L5[2] = (5 - 0) + 2. D=5: qD1 = 0 -> L5[0]
    // = 7, gate (remD1 || qD1) false -> L5[1] = L5[2] = 0. D=49: qD1 =
    // 4, qD2 = 0 -> L5[0] = 11, gate via remD1 = 4 -> L5[1] = (4 - 0) +
    // 2 = 6, gate2 (remD2 || qD2) = 0 -> L5[2] = 0, no head. D=-5:
    // unreachable negative digit - the port documents C++ / (the
    // original's magic gives garbage): qD1 = 0 -> L5[0] = -3, no deeper
    // heads.
    // E=50000: qE1 = 5000, qE2 = 500, qE3 = 50, qE4 = 5, qE5 = 0 ->
    // L6 = (2, 2, 2, 2, 7): rems all 0 except remE4 = qE4 - 10*qE5 = 5
    // (gates true via the q's); gate5 (remE5 || qE5) = 0 -> L6[5] = 0,
    // no head. E=99999: qE1 = 9999 -> rems 9 at every level -> L6[0..4]
    // = 11, gate5 false. E=0: qE1 = 0 -> L6[0] = 2, gate1 false ->
    // L6[1..5] = 0. E=-1: L6[0] = 1, gate1 false (C++ domain).
    // (a) A=0: 12 heads.
    cs[0] = {0, 500, 50000, 12,
             {0xc, 0xd, 0x402, 0x403, 2, 2, 7, 2, 2, 2, 2, 7},
             {0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0x100a, 0x100b, 0}};
    // (b) A=4: 12 heads.
    cs[1] = {4, 500, 50000, 12,
             {0xc, 0x11, 0x402, 0x403, 2, 2, 7, 2, 2, 2, 2, 7},
             {0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0x100a, 0x100b, 0}};
    // (c) A=-1: 12 heads.
    cs[2] = {-1, 500, 50000, 12,
             {0xc, 0xc, 0x402, 0x403, 2, 2, 7, 2, 2, 2, 2, 7},
             {0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0x100a, 0x100b, 0}};
    // (d) D=5: 10 heads (L5 contributes 1).
    cs[3] = {9, 5, 50000, 10,
             {0xd, 0xc, 0x402, 0x403, 7, 2, 2, 2, 2, 7, 0, 0},
             {0x1004, 0, 0, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0}};
    // (e) D=49: 11 heads (L5 contributes 2).
    cs[4] = {9, 49, 50000, 11,
             {0xd, 0xc, 0x402, 0x403, 11, 6, 2, 2, 2, 2, 7, 0},
             {0x1004, 0x1005, 0, 0x1006, 0x1007, 0x1008, 0x1009, 0x100a, 0}};
    // (f) D=-5: 10 heads (L5 contributes 1; C++-truncation domain).
    cs[5] = {9, -5, 50000, 10,
             {0xd, 0xc, 0x402, 0x403, -3, 2, 2, 2, 2, 7, 0, 0},
             {0x1004, 0, 0, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0}};
    // (g) E=0: 8 heads (L6 contributes 1).
    cs[6] = {9, 500, 0, 8, {0xd, 0xc, 0x402, 0x403, 2, 2, 7, 2, 0, 0, 0, 0},
             {0x1004, 0x1005, 0x1006, 0x1007, 0, 0, 0, 0, 0}};
    // (h) E=-1: 8 heads (L6 contributes 1; C++-truncation domain).
    cs[7] = {9, 500, -1, 8, {0xd, 0xc, 0x402, 0x403, 2, 2, 7, 1, 0, 0, 0, 0},
             {0x1004, 0x1005, 0x1006, 0x1007, 0, 0, 0, 0, 0}};
    // (i) E=99999: 12 heads (L6[5] skipped: qE5 = 0).
    cs[8] = {9, 500, 99999, 12,
             {0xd, 0xc, 0x402, 0x403, 2, 2, 7, 11, 11, 11, 11, 11},
             {0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0x100a, 0x100b, 0}};

    for (auto& c : cs) {
      resetAll();
      setBlockField(0x0, 2);
      setBlockField(0x4, 0);
      setDigits(c.A, 2, 3, c.D, c.E, 3);
      impl_procEndScore();
      expectHeads(c.n, c.idxs);
      CHECK(*wordOf(g_spr[7], 0x20) == c.p[0]);  // L5[0]
      CHECK(*wordOf(g_spr[8], 0x20) == c.p[1]);  // L5[1]
      CHECK(*wordOf(g_spr[9], 0x20) == c.p[2]);  // L5[2]
      CHECK(*wordOf(g_spr[11], 0x20) == c.p[3]); // L6[0]
      CHECK(*wordOf(g_spr[12], 0x20) == c.p[4]); // L6[1]
      CHECK(*wordOf(g_spr[13], 0x20) == c.p[5]); // L6[2]
      CHECK(*wordOf(g_spr[14], 0x20) == c.p[6]); // L6[3]
      CHECK(*wordOf(g_spr[15], 0x20) == c.p[7]); // L6[4]
      CHECK(*wordOf(g_spr[16], 0x20) == c.p[8]); // L6[5]
      CHECK(getBlockField(0x4) == 1);
    }
  }

  // -- S15: attach-table group offset (group 0 uses the value at +0x10) --------
  {
    resetAll();
    setBlockField(0x0, 2);
    setBlockField(0x4, 0);
    setDigits(9, 2, 3, 500, 50000, 0);
    impl_procEndScore();
    const int32_t idxs[12] = {0xd, 0xc, 0x113, 0x114, 2, 2, 7, 2, 2, 2, 2, 7};
    expectHeads(12, idxs);
  }

  // -- S16: fade mask detail (24-bit keep, per-word pattern) --------------------
  {
    resetAll();
    setBlockField(0x0, 4);
    setBlockField(0x4, 1); // byte 122 = 0x7a
    impl_procEndScore();
    assertFadeAll(122);
    // Spot-check one sprite against the exact expected words.
    const uint32_t k = 5;
    const uint32_t b = 0x22 + k, c2 = 0x33 + k, d = 0x44 + k;
    const uint32_t low24 = ((b << 16) | (c2 << 8) | d) & 0xFFFFFFu;
    CHECK(*wordOf(g_spr[k], 0x30) == (0x7au << 24) | low24);
    CHECK(*wordOf(g_spr[k], 0x34) == low24);
    CHECK(*wordOf(g_spr[k], 0x38) == (0x7au << 24) | low24);
    CHECK(*wordOf(g_spr[k], 0x3c) == low24);
    CHECK(*wordOf(g_spr[k], 0x40) == (0x7au << 24) | low24);
    CHECK(*wordOf(g_spr[k], 0x44) == low24);
    CHECK(*wordOf(g_spr[k], 0x48) == (0x7au << 24) | low24);
    CHECK(*wordOf(g_spr[k], 0x4c) == low24);
  }

  // -- S17: null hardening (all three globals present here; one null -> no-op) --
  {
    resetAll();
    setBlockField(0x0, 4);
    setBlockField(0x4, 0);
    uint8_t* saved = dgf::proc_end_score_detail::p_procAttachTable;
    dgf::proc_end_score_detail::p_procAttachTable = nullptr;
    impl_procEndScore();
    dgf::proc_end_score_detail::p_procAttachTable = saved;
    CHECK(g_nMoves == 0);
    CHECK(g_nBoxes == 0);
    CHECK(g_nHeads == 0);
    CHECK(getBlockField(0x0) == 4);
    CHECK(getBlockField(0x4) == 0);
  }

  printf("proc_end_score_test: %d checks, %d failures\n", checks, failures);
  return failures;
}
