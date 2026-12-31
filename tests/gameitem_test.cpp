// Locks the procGameItem (0x1d0790) port + the __itemcnt (0x1d02f8 constprop
// clone) port against the disassembly.
// State block 0x6d4a60: mode `gameitem` (+0x00), val (+0x04), slot value
// ptrs (0x6d4a70+4i), slot flags (0x6d4a78+4i), slot timers (0x6d4a80+4i),
// shared timer60 (0x6d4a88), flagPtr (+0x30, +0x34 latch == 1), epilogue rec
// list (0x6d4a94), slot recs (0x6d4aa4+0x1c*i, scale at +0x5c/+0x60), cnt recs
// (0x6d4aac+0x1c*i, +0x28 = kind<<4), count (0x6d4acc).
// Shared table 0x5bd850: epilogue multipliers [0..count) read AFTER the
// per-frame scratch clears of words [2] (0x5bd858, aux slot-0 scale) and
// [9] (0x5bd874, aux slot-1 scale) — so the animator's aux SCALE writes are
// always cleared before procGameItem returns (disasm order: case 3 writes
// 0x1d08xx..0x1d09d6, clears 001d07f4/001d07f6 at the epilogue entry every
// path). The tests therefore assert the post-call table state (scale words 0)
// and lock the animator through its SURVIVING outputs: the slot rec scale
// words, the aux flash (word[7i+3]) and pulse (word[7i+4]) — neither cleared.
// The round/128 is the original's TRUNCATING (prod<0 ? prod+0x7f : prod)>>7.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// Epilogue record: quad colour words +0x30..+0x48.
struct RecRow {
  uint8_t b[0x50];
  uint32_t g32u(size_t o) const { return *(const uint32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};
// Slot record: scale words at +0x5c/+0x60.
struct SlotRec {
  uint8_t b[0x64];
  uint32_t g32u(size_t o) const { return *(const uint32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};
// __itemcnt record: kind<<4 at +0x28, 8 colour words +0x30..+0x4c.
struct CntRec {
  uint8_t b[0x50];
  uint32_t g32u(size_t o) const { return *(const uint32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};
// flagPtr struct: latch flag at +0x34.
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, which is at +0x34 on
// a 32-bit build and at +0x3c on a 64-bit host)
struct FlagStruct {
  alignas(8) uint8_t b[0x40];
  void setFlag(int f) { reinterpret_cast<SprMoveEntry*>(b)->done = f; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// the original's truncating round/128, mirrored
static int r128e(int p) { int r = p; if (r < 0) r += 0x7f; r >>= 7; return r; }

int main() {
  GameState gs;
  static RecRow recs[4];
  static SlotRec slotRecs[2];
  static CntRec cntRecs[2];
  static FlagStruct flagSt;
  static void* recList[4];
  static int kind0, kind1;
  // pause flag = GameCondition BIT 1: the original tests (GameCondition<<0x1e)
  // >= 0, i.e. lsls r2,#0x1e + itt pl (0x1d09c0..0x1d09c6) — the sign of the
  // shifted value is bit 1 of GameCondition (the brief's "bit30" is a mislabel)
  static const int PAUSE = 2;
  // The 0x5bd850 static image (get_data_at dump). Words [2]/[9] are the
  // scratch-cleared aux scales; [3]/[4]/[10]/[11] the live flash/pulse.
  static int itemTbl[16] = {0x40, 0x60, 0x70, 0x80, 0x70, 0x70, 0x60, 0x40,
                            0x60, 0x70, 0x80, 0x70, 0x70, 0x60, 0x11a, 0};
  static const int itemTblImg[16] = {0x40, 0x60, 0x70, 0x80, 0x70, 0x70,
                                     0x60, 0x40, 0x60, 0x70, 0x80, 0x70,
                                     0x70, 0x60, 0x11a, 0};
  static const uint32_t seedCol[4] = {0x11223344, 0x22334455, 0x33445566,
                                      0x44556677};
  static const uint32_t oddSeed[4] = {0x5a5a0000, 0x5a5a0001, 0x5a5a0002,
                                      0x5a5a0003};
  auto resetG = [&]() {
    std::memset(&gs, 0, sizeof(gs));
    std::memcpy(itemTbl, itemTblImg, sizeof(itemTbl));  // undo mutations
    nativeGameSession() = &gs;
    flagSt.zero();
    flagSt.setFlag(0);
    kind0 = 0;
    kind1 = 0;
    for (int i = 0; i < 4; i++) {
      recs[i].zero();
      for (int k = 0; k < 4; k++) {
        recs[i].s32(0x30 + k * 8, (int32_t)seedCol[k] + i);      // even words
        recs[i].s32(0x34 + k * 8, (int32_t)oddSeed[k] + i);      // odd words
      }
      recList[i] = recs[i].b;
    }
    for (int i = 0; i < 2; i++) {
      slotRecs[i].zero();
      cntRecs[i].zero();
      for (int k = 0; k < 4; k++) cntRecs[i].s32(0x30 + k * 8, (int32_t)0xaa112233 + k * 0x111111);
      for (int k = 0; k < 4; k++) cntRecs[i].s32(0x34 + k * 8, 0x1357);
      gs.gameItemSlotValPtr[i] = (i == 0) ? (void*)&kind0 : (void*)&kind1;
      gs.gameItemSlotFlag[i] = 0;
      gs.gameItemSlotTimer[i] = 0;
      gs.gameItemSlotRec[i] = slotRecs[i].b;
      gs.gameItemCntRec[i] = cntRecs[i].b;
    }
    gs.gameItemRec = recList;
    gs.gameItemFlagPtr = flagSt.b;
    gs.gameItemAlphaTbl = itemTbl;
    gs.gameItemCount = 0;
    gs.gameItemTimer60 = 0;
    gs.gameSpAnim = 0x80;
    gs.gameCondition = 0;
  };

  // ── 1. fade shell: state 1 + latch -> 4, val -= 8 same frame ─────────────
  {
    resetG();
    gs.gameItemMode = 1;
    gs.gameItemVal = 0x40;
    flagSt.setFlag(1);
    procGameItem();
    CHECK(gs.gameItemMode == 4, "s1 latch -> 4");
    CHECK(gs.gameItemVal == 0x38, "s1 val -= 8 same frame");
  }
  // ── 2. fade shell: state 4 val floor 0; no latch stays 4 ─────────────────
  {
    resetG();
    gs.gameItemMode = 4;
    gs.gameItemVal = 4;
    procGameItem();
    CHECK(gs.gameItemMode == 4, "s4 stays 4");
    CHECK(gs.gameItemVal == 0, "s4 val -= 8 floors at 0");
  }
  // ── 3. fade shell: state 2 += 8 BEFORE the latch; clamp 0x80 ─────────────
  {
    resetG();
    gs.gameItemMode = 2;
    gs.gameItemVal = 0x10;
    flagSt.setFlag(1);
    procGameItem();
    CHECK(gs.gameItemMode == 3, "s2 latch -> 3");
    CHECK(gs.gameItemVal == 0x18, "s2 val += 8");
    resetG();
    gs.gameItemMode = 2;
    gs.gameItemVal = 0x7c;  // 0x7c+8 = 0x84 -> clamps 0x80
    procGameItem();
    CHECK(gs.gameItemMode == 2, "s2 no latch stays 2");
    CHECK(gs.gameItemVal == 0x80, "s2 val clamps 0x80");
  }
  // ── 4. active slot: timer 0 pulse/flash; timer post-increment ────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 1;
    gs.gameItemSlotTimer[0] = 0;
    procGameItem();
    CHECK(slotRecs[0].g32u(0x5c) == 0x1000u, "t0 scale = 0x1000");
    CHECK(slotRecs[0].g32u(0x60) == 0x1000u, "t0 scale +0x60");
    CHECK(itemTbl[4] == 0x80, "t0 pulse = 0x80 (m=0)");
    CHECK(itemTbl[3] == 0x80, "t0 flash = (0x20-0)*4");
    CHECK(gs.gameItemSlotTimer[0] == 1, "t0 timer incremented");
    CHECK(gs.gameItemTimer60 == 1, "timer60 advanced");
    CHECK(itemTbl[2] == 0, "scale-in write cleared by the epilogue scratch");
  }
  // ── 5. active slot: timer 30 arithmetic ──────────────────────────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 1;
    gs.gameItemSlotTimer[0] = 30;
    procGameItem();
    CHECK(slotRecs[0].g32u(0x5c) == (30u * 0xa00u) / 60u + 0x1000u,
          "t30 scale = (30*0xa00)/60+0x1000");
    CHECK(slotRecs[0].g32u(0x60) == (30u * 0xa00u) / 60u + 0x1000u,
          "t30 scale +0x60");
    CHECK(itemTbl[4] == 0x80 - (30 * 0x80) / 60, "t30 pulse = 0x40");
    CHECK(itemTbl[3] == (0x20 - 30) * 4, "t30 flash = 8");
    CHECK(gs.gameItemSlotTimer[0] == 31, "t30 timer incremented");
  }
  // ── 6. expiry flash boundary: t=0x20 writes 0; t=0x21 stale ──────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 1;
    gs.gameItemSlotTimer[0] = 0x20;
    procGameItem();
    CHECK(itemTbl[3] == 0, "t=0x20 flash = 0");
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 1;
    gs.gameItemSlotTimer[0] = 0x21;
    itemTbl[3] = 0x5a5a;
    procGameItem();
    CHECK(itemTbl[3] == 0x5a5a, "t=0x21 flash stale");
    CHECK(gs.gameItemSlotTimer[0] == 0x22, "t=0x21 timer still increments");
  }
  // ── 7. pause: bit30 freezes the timer, animation from the stale value ────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 1;
    gs.gameItemSlotTimer[0] = 0;
    gs.gameCondition = PAUSE;
    procGameItem();
    CHECK(gs.gameItemSlotTimer[0] == 0, "paused: timer frozen");
    CHECK(slotRecs[0].g32u(0x5c) == 0x1000u, "paused: scale still computed");
    CHECK(itemTbl[4] == 0x80, "paused: pulse still computed");
    CHECK(itemTbl[3] == 0x80, "paused: flash still computed");
    // (the spawn scale-in uses the STALE t when paused vs t+1 when not —
    // 0x1d09cc cmp r3,#0x10 after the conditional add; its target word[7i+2]
    // is scratch-cleared every frame, so it is not externally observable)
  }
  // ── 8. timer60 wrap: 0x3c reachable, wraps on > 0x3c ─────────────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 1;
    gs.gameItemSlotTimer[0] = 5;
    gs.gameItemTimer60 = 0x3b;
    procGameItem();
    CHECK(gs.gameItemTimer60 == 0x3c, "timer60 reaches 0x3c");
    procGameItem();
    CHECK(gs.gameItemTimer60 == 0, "timer60 wraps when > 0x3c");
  }
  // ── 9. inactive slot: scale reset, pulse 0x80, flash 0 ───────────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 0;
    gs.gameItemSlotTimer[0] = 42;  // inactive: per-slot timer unused
    gs.gameItemTimer60 = 30;
    kind0 = 0;
    procGameItem();
    CHECK(slotRecs[0].g32u(0x5c) == 0x1000u, "inactive scale reset +0x5c");
    CHECK(slotRecs[0].g32u(0x60) == 0x1000u, "inactive scale reset +0x60");
    CHECK(itemTbl[4] == 0x80, "inactive pulse 0x80");
    CHECK(itemTbl[3] == 0, "inactive flash 0");
    CHECK(gs.gameItemSlotTimer[0] == 42, "inactive timer untouched");
  }
  // ── 10. inactive slot: *vp != 0 arms the scale-in (shared timer60) ───────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 0;
    gs.gameItemTimer60 = 30;
    kind0 = 5;
    procGameItem();
    // scale-in = (30*0x50)/60 + 0x10 = 0x38 — written to word[2], then the
    // epilogue scratch-clear zeroes it before return (order per disasm)
    CHECK(itemTbl[2] == 0, "scale-in target cleared before return");
    CHECK(itemTbl[3] == 0, "inactive flash 0 with vp!=0");
    CHECK(itemTbl[4] == 0x80, "inactive pulse 0x80 with vp!=0");
  }
  // ── 11. __itemcnt: kind 0 palette, +0x28 = kind<<4 ───────────────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 0;
    kind0 = 0;
    procGameItem();
    CHECK(cntRecs[0].g32u(0x28) == 0u, "kind 0: +0x28 = 0");
    CHECK(cntRecs[0].g32u(0x30) == 0xaa202464u,
          "kind 0: even word alpha kept, RGB = 0x202464");
    CHECK(cntRecs[0].g32u(0x34) == 0u, "kind 0: odd word zeroed");
    CHECK(cntRecs[0].g32u(0x38) == 0xaa202464u, "kind 0: +0x38");
    CHECK(cntRecs[0].g32u(0x3c) == 0u, "kind 0: +0x3c zeroed");
    CHECK(cntRecs[0].g32u(0x40) == 0xaa202464u, "kind 0: +0x40");
    CHECK(cntRecs[0].g32u(0x44) == 0u, "kind 0: +0x44 zeroed");
    CHECK(cntRecs[0].g32u(0x48) == 0xaa202464u, "kind 0: +0x48");
    CHECK(cntRecs[0].g32u(0x4c) == 0u, "kind 0: +0x4c zeroed");
  }
  // ── 12. __itemcnt: kind 1 / kind 2 / negative kind palettes ──────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[1] = 0;
    kind1 = 1;
    procGameItem();
    CHECK(cntRecs[1].g32u(0x28) == 0x10u, "kind 1: +0x28 = 1<<4");
    CHECK(cntRecs[1].g32u(0x30) == 0xaa2c6464u, "kind 1 palette 0x2c6464");
    kind1 = 2;
    procGameItem();
    CHECK(cntRecs[1].g32u(0x28) == 0x20u, "kind 2: +0x28 = 2<<4");
    CHECK(cntRecs[1].g32u(0x30) == 0xaa6c6040u, "kind 2 palette 0x6c6040");
    kind1 = -3;
    procGameItem();
    CHECK(cntRecs[1].g32u(0x28) == 0xffffffd0u, "kind -3: +0x28 = (-3)<<4");
    CHECK(cntRecs[1].g32u(0x30) == 0xaa202464u, "kind <= 0 palette 0x202464");
  }
  // ── 13. __itemcnt only runs in state 3 (not 1/2/4) ───────────────────────
  {
    resetG();
    gs.gameItemMode = 2;
    gs.gameItemSlotFlag[0] = 0;
    kind0 = 7;
    procGameItem();
    CHECK(cntRecs[0].g32u(0x28) == 0u, "state 2: no __itemcnt (+0x28 seed 0)");
    CHECK(cntRecs[0].g32u(0x34) == 0x1357u, "state 2: cntRec odd untouched");
    CHECK(cntRecs[0].g32u(0x30) == 0xaa112233u, "state 2: cntRec RGB untouched");
  }
  // ── 14. epilogue: count 0 -> no rec writes, clears still happen ──────────
  {
    resetG();
    gs.gameItemCount = 0;
    itemTbl[2] = 0x1234;
    itemTbl[9] = 0x5678;
    procGameItem();
    CHECK(itemTbl[2] == 0, "count 0: scratch clear word[2]");
    CHECK(itemTbl[9] == 0, "count 0: scratch clear word[9]");
    CHECK((recs[0].g32u(0x30) >> 24) == 0x11, "count 0: rec0 untouched");
  }
  // ── 15. epilogue: count 2, static-style multipliers ──────────────────────
  {
    resetG();
    gs.gameItemMode = 4;
    gs.gameItemVal = 0x80;
    gs.gameItemCount = 2;
    static int tbl2[10] = {0x80, 0x40};  // >=10 ints: the port clears word[9]
    gs.gameItemAlphaTbl = tbl2;
    procGameItem();
    // mode 4: val 0x80 -> 0x78 BEFORE the fade; base = r128(0x80*0x78) = 0x78
    const uint32_t a0 = (uint32_t)(r128e(0x80 * r128e(0x80 * 0x78)) << 24);
    const uint32_t a1 = (uint32_t)(r128e(0x40 * r128e(0x80 * 0x78)) << 24);
    CHECK(recs[0].g32u(0x30) == ((recs[0].g32u(0x30) & 0xffffff) | a0),
          "epilogue rec0 alpha word");
    CHECK((recs[0].g32u(0x30) >> 24) == 0x78, "epilogue rec0 alpha 0x78");
    CHECK((recs[1].g32u(0x30) >> 24) == 0x3c, "epilogue rec1 alpha 0x3c");
    CHECK((recs[0].g32u(0x38) & 0xffffff) == (seedCol[1] & 0xffffff),
          "epilogue RGB preserved");
    CHECK(recs[0].g32u(0x34) == 0x5a5a0000u, "epilogue odd word untouched");
    CHECK(recs[1].g32u(0x4c) == 0x5a5a0004u, "epilogue odd word +0x4c");
  }
  // ── 16. epilogue round128 locks ──────────────────────────────────────────
  {
    // base = r128(33) = 0 -> alpha 0 (round-up would give tbl*1)
    resetG();
    gs.gameSpAnim = 1;
    gs.gameItemVal = 0x21;
    gs.gameItemCount = 2;
    static int tbl3[10] = {0x80, 0x80};
    gs.gameItemAlphaTbl = tbl3;
    procGameItem();
    CHECK((recs[0].g32u(0x30) >> 24) == 0, "round128 base=33 -> 0");
    // level-2 non-multiple: 0x60 * 3 = 288 -> 2 (round-up would give 3)
    resetG();
    gs.gameSpAnim = 3;
    gs.gameItemVal = 0x80;
    gs.gameItemCount = 1;
    static int tbl4[10] = {0x60};
    gs.gameItemAlphaTbl = tbl4;
    procGameItem();
    CHECK((recs[0].g32u(0x30) >> 24) == 2, "round128(288) = 2 not 3");
  }
  // ── 17. scratch clear precedes the epilogue read (word[2] reads 0) ───────
  {
    resetG();
    gs.gameItemVal = 0x80;
    gs.gameItemCount = 3;
    static int tbl5[10] = {0x80, 0x80, 0x55};
    gs.gameItemAlphaTbl = tbl5;
    procGameItem();
    CHECK(tbl5[2] == 0, "word[2] cleared");
    CHECK((recs[2].g32u(0x30) >> 24) == 0,
          "entry[2] reads the CLEARED aux scale, not 0x55");
  }
  // ── 18. default mode: no state change, epilogue still runs ───────────────
  {
    resetG();
    gs.gameItemMode = 0;
    gs.gameItemVal = 0x40;
    gs.gameItemCount = 1;
    procGameItem();
    CHECK(gs.gameItemMode == 0, "default mode unchanged");
    CHECK(gs.gameItemVal == 0x40, "default val unchanged");
    CHECK((recs[0].g32u(0x30) >> 24) == r128e(0x40 * r128e(0x80 * 0x40)),
          "default epilogue alpha");
    CHECK(itemTbl[2] == 0, "default: scratch clears still happen");
  }
  // ── 19. state 3 epilogue runs after the animator ─────────────────────────
  {
    resetG();
    gs.gameItemMode = 3;
    gs.gameItemSlotFlag[0] = 1;
    gs.gameItemSlotTimer[0] = 0;
    gs.gameItemCount = 1;
    gs.gameItemVal = 0x40;
    procGameItem();
    CHECK(gs.gameItemVal == 0x48, "state 3 val += 8");
    CHECK((recs[0].g32u(0x30) >> 24) == r128e(0x40 * r128e(0x80 * 0x48)),
          "state 3 epilogue alpha from post-rise val");
    CHECK(gs.gameItemSlotTimer[0] == 1, "state 3 timer advanced");
  }

  if (failures == 0) std::printf("procGameItem_test: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
