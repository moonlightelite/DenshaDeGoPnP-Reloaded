// entryFastSprite1_test.cpp - locks entryFastSprite1 (0x1ac0c4) against the
// decompile: the buffer-management guards (entry1 != 0, entry1cnt < entry1max),
// the failure path (entryFastSprite null -> no increment), and the success
// path (the record write: slot[0]=rec at entry1+cnt*8, slot[1]=1, ++entry1cnt).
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

  // ── 1. entry1 == nullptr -> returns nullptr (the entry1 == 0 guard) ──────
  gs.entry1 = nullptr;
  void* r = entryFastSprite1(nullptr, nullptr, nullptr);
  CHECK(r == nullptr, "entry1 null -> nullptr");

  // ── 2. entry1 set, entry1max <= entry1cnt -> returns nullptr (pool full) ──
  uint32_t buf[8] = {0};
  gs.entry1 = buf;
  gs.entry1max = 0;   // 0 <= entry1cnt (0) -> pool full
  gs.entry1cnt = 0;
  r = entryFastSprite1(nullptr, nullptr, nullptr);
  CHECK(r == nullptr, "pool full (max<=cnt) -> nullptr");

  // ── 3. entry1 set, entry1cnt < entry1max -> entryFastSprite returns
  //       nullptr (spBuff null) -> entryFastSprite1 returns nullptr WITHOUT
  //       incrementing entry1cnt ─────────────────────────────────────────────
  gs.entry1max = 8;
  gs.entry1cnt = 0;
  gs.spBuff = nullptr;
  r = entryFastSprite1(nullptr, nullptr, nullptr);
  CHECK(r == nullptr, "entryFastSprite null -> nullptr");
  CHECK(gs.entry1cnt == 0, "no increment on failure");

  // ── 4. Success path: initSprPool(4) allocates spBuff; the default 2D win
  //       (nullptr) makes CRgetSortMan live; entryFastSprite fills a record;
  //       entryFastSprite1 stores {rec, 1} at entry1 + entry1cnt*8 and
  //       increments entry1cnt ─────────────────────────────────────────────
  initSprPool(4);
  CHECK(gs.spBuff != nullptr, "pool allocated (success precond)");
  uint32_t ebuf[8] = {0};
  gs.entry1 = ebuf;
  gs.entry1max = 8;
  gs.entry1cnt = 0;
  uint16_t txm[8] = {};
  txm[1] = 64;   // width0 (+0x02)
  txm[2] = 32;   // height0 (+0x04)
  RegSprite reg{};
  reg.flags = 0;
  reg.field04 = 0x200;
  reg.field08 = 300;
  reg.field0c = 205;
  reg.field10 = 0x3f7fff40;
  reg.field14 = 0x00000080;
  reg.field20 = 0x1000;
  reg.field24 = 0x1000;
  reg.field28 = 0;
  void* r2 = entryFastSprite1(nullptr, txm, &reg);
  CHECK(r2 != nullptr, "success: non-null record");
  CHECK(ebuf[0] == (uint32_t)(uintptr_t)r2, "slot[0] = rec at entry1+0*8");
  CHECK(ebuf[1] == 1, "slot[1] = 1 (the flag)");
  CHECK(gs.entry1cnt == 1, "entry1cnt incremented to 1");

  if (failures == 0) {
    std::printf("entryFastSprite1_test: OK\n");
    return 0;
  }
  std::printf("entryFastSprite1_test: FAIL (%d mismatches)\n", failures);
  return 1;
}
