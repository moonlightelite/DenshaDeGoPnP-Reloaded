// entryFastBox_test.cpp - locks entryFastBox (0x1ae870) against the
// decompile/assembly: the flag bit0 clear (poly[0] &= ~1), the pre-checks
// (CRgetSortMan / polyBuff), the free-slot search (active word at +0x4), the
// 0x7c record fill (the non-crop branch, since bit0 is always cleared), and
// the modified-flags write to +0xc. On failure (polyBuff null, or all slots
// busy) returns null WITHOUT the native low-address 0xc side effect (below
// the 0x8000 image base - not modeled state).
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstddef>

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

static GameState gs;

int main() {
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;

  // The _regpoly input (0x4c bytes = 19 words). The flags word has bit0 set
  // (0x1) to confirm the fast path clears it before the search.
  uint32_t poly[19] = {};
  poly[0]  = 0x1;      // flags (bit0 set - the fast path clears it)
  poly[1]  = 0x123;    // the depth (param_2[0x4])
  poly[2]  = 0x111;    // param_2[0x8]
  poly[3]  = 0x222;    // param_2[0xc]
  poly[4]  = 0x333;    // param_2[0x10]
  poly[5]  = 0x444;    // param_2[0x14]
  poly[6]  = 0x555;    // param_2[0x18]
  poly[7]  = 0x666;    // param_2[0x1c]
  poly[8]  = 0x777;    // param_2[0x20]
  poly[9]  = 0x888;    // param_2[0x24]
  poly[10] = 0x999;    // param_2[0x28]
  poly[11] = 0xAAA;    // param_2[0x2c]
  poly[12] = 0xBBB;    // param_2[0x30]
  poly[13] = 0xCCC;    // param_2[0x34]
  poly[14] = 0xDDD;    // param_2[0x38]
  poly[15] = 0xEEE;    // param_2[0x3c]
  poly[16] = 0xFFF;    // param_2[0x40]
  poly[17] = 0x1111;   // param_2[0x44]
  poly[18] = 0x2222;   // param_2[0x48]

  // ── 1. polyBuff == nullptr -> returns nullptr (the polyBuff guard) ────────
  gs.polyBuff = nullptr;
  void* r = entryFastBox(nullptr, poly);
  CHECK(r == nullptr, "polyBuff null -> nullptr");

  // ── 2. initPoly(4) allocates polyBuff + polyBuffEnd; the default 2D win
  //       (nullptr) makes CRgetSortMan live; entryFastBox fills a record ─────
  initPoly(4);
  CHECK(gs.polyBuff != nullptr, "pool allocated (success precond)");
  CHECK(gs.polyBuffEnd != nullptr, "polyBuffEnd set (success precond)");

  // Reset the input (the fast path mutates poly[0]).
  poly[0] = 0x1;
  r = entryFastBox(nullptr, poly);
  CHECK(r != nullptr, "success: non-null record");

  // The fast path cleared bit0 of the flags (poly[0] &= ~1).
  CHECK((poly[0] & 1u) == 0, "bit0 of flags cleared by the fast path");

  // The record is at the pool base (the first free slot).
  auto* rec = static_cast<uint32_t*>(r);
  CHECK(rec == (uint32_t*)((char*)gs.polyBuff + 0x7c), "record at base+0x7c (search starts at polySearch+0x7c)");
  CHECK(rec[0x04 / 4] == 2, "rec[0x4] = 2 (the active word)");
  CHECK(rec[0x08 / 4] == poly[1], "rec[0x8] = param_2[1] (the depth)");
  CHECK(rec[0x10 / 4] == (uint32_t)(uintptr_t)getDefault2DWin(), "rec[0x10] = the default 2D win");
  CHECK(rec[0x14 / 4] == poly[2], "rec[0x14] = param_2[0x8]");
  CHECK(rec[0x18 / 4] == poly[3], "rec[0x18] = param_2[0xc]");
  CHECK(rec[0x1c / 4] == poly[4], "rec[0x1c] = param_2[0x10]");
  CHECK(rec[0x20 / 4] == poly[5], "rec[0x20] = param_2[0x14]");
  CHECK(rec[0x24 / 4] == poly[6], "rec[0x24] = param_2[0x18]");
  CHECK(rec[0x28 / 4] == poly[7], "rec[0x28] = param_2[0x1c]");
  CHECK(rec[0x2c / 4] == poly[8], "rec[0x2c] = param_2[0x20]");
  CHECK(rec[0x30 / 4] == poly[9], "rec[0x30] = param_2[0x24]");
  CHECK(rec[0x34 / 4] == poly[10], "rec[0x34] = param_2[0x28]");
  CHECK(rec[0x38 / 4] == poly[11], "rec[0x38] = param_2[0x2c]");
  CHECK(rec[0x3c / 4] == poly[12], "rec[0x3c] = param_2[0x30]");
  CHECK(rec[0x40 / 4] == poly[13], "rec[0x40] = param_2[0x34]");
  // The non-crop branch (bit0 cleared -> the fixed scale / zero crop).
  CHECK(rec[0x44 / 4] == 0, "rec[0x44] = 0 (non-crop)");
  CHECK(rec[0x48 / 4] == 0, "rec[0x48] = 0 (non-crop)");
  CHECK(rec[0x4c / 4] == 0x1000, "rec[0x4c] = 0x1000 (non-crop)");
  CHECK(rec[0x50 / 4] == 0x1000, "rec[0x50] = 0x1000 (non-crop)");
  CHECK(rec[0x54 / 4] == 0, "rec[0x54] = 0 (non-crop)");
  CHECK(rec[0x58 / 4] == 0, "rec[0x58] = 0");
  CHECK(rec[0x5c / 4] == poly[2], "rec[0x5c] = param_2[0x8]");
  CHECK(rec[0x60 / 4] == poly[3], "rec[0x60] = param_2[0xc]");
  CHECK(rec[0x64 / 4] == poly[5], "rec[0x64] = param_2[0x14]");
  CHECK(rec[0x68 / 4] == poly[6], "rec[0x68] = param_2[0x18]");
  CHECK(rec[0x6c / 4] == poly[8], "rec[0x6c] = param_2[0x20]");
  CHECK(rec[0x70 / 4] == poly[9], "rec[0x70] = param_2[0x24]");
  CHECK(rec[0x74 / 4] == poly[11], "rec[0x74] = param_2[0x2c]");
  CHECK(rec[0x78 / 4] == poly[12], "rec[0x78] = param_2[0x30]");
  // The +0xc write (the modified flags: (flags & ~0x7f0) | 0x40).
  CHECK(rec[0x0c / 4] == (poly[0] & ~0x7f0u) | 0x40u, "rec[0xc] = (flags & ~0x7f0) | 0x40");

  // ── 3. Second fill: the search continues from polySearch (the next slot) ──
  poly[0] = 0x1;
  void* r2 = entryFastBox(nullptr, poly);
  CHECK(r2 != nullptr, "second fill: non-null record");
  CHECK(r2 != r, "second fill: a different slot");

  // ── 4. Fill all 4 slots, then the 5th returns nullptr (all slots busy) ────
  poly[0] = 0x1;
  void* r3 = entryFastBox(nullptr, poly);
  CHECK(r3 != nullptr, "third fill: non-null record");
  poly[0] = 0x1;
  void* r4 = entryFastBox(nullptr, poly);
  CHECK(r4 != nullptr, "fourth fill: non-null record");
  poly[0] = 0x1;
  void* r5 = entryFastBox(nullptr, poly);
  CHECK(r5 == nullptr, "all slots busy -> nullptr");

  if (failures == 0) {
    std::printf("entryFastBox_test: OK\n");
    return 0;
  }
  std::printf("entryFastBox_test: FAIL (%d mismatches)\n", failures);
  return 1;
}
