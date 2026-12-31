// checkMenuTrainExist_test.cpp — locks checkMenuTrainExist (0x1fed81) against the
// decompile:  return mntrainmodel != 0 || checkTrainReady(0) != 0;
// (mntrainmodel is modeled as GameState::menuTrainModel.)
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

static GameState gs;

int main() {
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;

  // ── 1. model set: short-circuit true ─────────────────────────────────────
  gs.menuTrainModel = 1;
  gs.trainReadyTbl = nullptr;
  CHECK(checkMenuTrainExist() == true, "model set: true");

  // ── 2. no model, no trainReadyTbl: checkTrainReady(0)=0 -> false ─────────
  gs.menuTrainModel = 0;
  gs.trainReadyTbl = nullptr;
  CHECK(checkMenuTrainExist() == false, "no model, no tbl: false");

  uint8_t tbl[0x2ac];
  gs.trainReadyTbl = tbl;

  // ── 3. a8!=0, a294==2 -> checkTrainReady=1 -> true ───────────────────────
  std::memset(tbl, 0, sizeof(tbl));
  *reinterpret_cast<int*>(tbl + 0x8) = 1;
  *reinterpret_cast<int*>(tbl + 0x294) = 2;
  CHECK(checkMenuTrainExist() == true, "in-use ready (a294==2): true");

  // ── 4. a8!=0, a294!=2 -> checkTrainReady=-1 (non-zero) -> true ───────────
  *reinterpret_cast<int*>(tbl + 0x294) = 0;
  CHECK(checkMenuTrainExist() == true, "in-use not ready (-1): true");

  // ── 5. a8==0, a24==0 -> checkTrainReady=0 -> false ───────────────────────
  *reinterpret_cast<int*>(tbl + 0x8) = 0;
  *reinterpret_cast<int*>(tbl + 0x24) = 0;
  CHECK(checkMenuTrainExist() == false, "free slot (0): false");

  if (failures == 0) {
    std::printf("checkMenuTrainExist_test: OK\n");
    return 0;
  }
  std::printf("checkMenuTrainExist_test: FAIL (%d mismatches)\n", failures);
  return 1;
}
