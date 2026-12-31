// ProcCarLight_test.cpp — locks the ProcCarLight (0x1cc958) port against the
// disassembly. GATE-ONLY dispatcher, no state block, no epilogue:
//   if (CarLightMode  (0x5bc65c) != -1) CarLight_Func[CarLightMode](1);
//       — table @0x429978 = {0x1cc309, 0x1cc5d1, 0x1cc4c9, NULL},
//         blx r3 @0x1cc976, r0 = 1.
//   if (CarLightMode2 (0x5bc658) != -1) BrightCarLight_Func[CarLightMode2](1);
//       — table @0x429988 = {0x1cc3d9, 0x1cc72d, 0x1cc369, NULL},
//         tail-call bx r3 @0x1cc992, r0 = 1 (behaviorally a plain call).
//   Normal dispatch runs FIRST, bright SECOND (0x1cc962 before 0x1cc978).
// The six handlers are the byte-exact port (src/graphics/car_light_funcs.h)
// carrying the carLightTrace() seam, so the tests observe gate evaluation,
// table order and the constant argument 1 — while the real state machines
// (the file-static 0x6d4610 mirror) run under them. The mirror PERSISTS
// across resetGs (only gs and the trace are reset), so scenarios 7/9 seed
// gfx::carLightState() to the frame they lock.
// The original indexes the tables UNCHECKED (slot 3 = NULL, other values =
// OOB read); the port guards to 0..2 — tests 5/6 lock that trap.
// Pure dispatcher — no GL/audio device involved.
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

static void resetGs(int mode, int mode2) {
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  gs.carLightMode = mode;
  gs.carLightMode2 = mode2;
  carLightTrace() = CarLightTraceLog{};   // clear the observation seam
}

static int lastEntry() { return carLightTrace().n > 0 ? carLightTrace().seq[carLightTrace().n - 1] : 0; }

int main() {
  // ── 1. both modes -1: nothing called ────────────────────────────────────
  resetGs(-1, -1);
  ProcCarLight();
  CHECK(carLightTrace().n == 0, "both -1: no handler entries");
  CHECK(carLightTrace().lastArg == 0, "both -1: no arg delivered");
  // ── 2. CarLightMode=1, CarLightMode2=-1: handler[1] once with arg 1 ─────
  resetGs(1, -1);
  ProcCarLight();
  CHECK(carLightTrace().n == 1, "mode1 only: one dispatch");
  CHECK(lastEntry() == 0x1cc5d1, "mode1: CarLight_Func[1] invoked");
  CHECK(carLightTrace().lastArg == 1, "mode1: arg r0 == 1");

  // ── 3. both active: normal first, bright second, both arg 1 ─────────────
  resetGs(0, 2);
  ProcCarLight();
  CHECK(carLightTrace().n == 2, "both active: two dispatches");
  CHECK(carLightTrace().seq[0] == 0x1cc309, "normal handler runs first");
  CHECK(carLightTrace().seq[1] == 0x1cc369, "bright handler runs second");
  CHECK(carLightTrace().lastArg == 1, "bright dispatch arg r0 == 1");

  const int carTbl[3]  = {0x1cc309, 0x1cc5d1, 0x1cc4c9};
  const int briTbl[3]  = {0x1cc3d9, 0x1cc72d, 0x1cc369};
  for (int i = 0; i < 3; i++) {
    resetGs(i, -1);
    ProcCarLight();
    CHECK(carLightTrace().n == 1, "CarLight_Func index in range");
    CHECK(lastEntry() == carTbl[i], "CarLight_Func slot -> matching handler");
    resetGs(-1, i);
    ProcCarLight();
    CHECK(carLightTrace().n == 1, "BrightCarLight_Func index in range");
    CHECK(lastEntry() == briTbl[i], "BrightCarLight_Func slot -> matching handler");
  }

  // ── 4. bright-only active: still dispatched with arg 1 ──────────────────
  resetGs(-1, 0);
  ProcCarLight();
  CHECK(carLightTrace().n == 1 && lastEntry() == 0x1cc3d9,
        "bright-only: BrightCarLight_Func[0]");
  CHECK(carLightTrace().lastArg == 1, "bright-only: arg r0 == 1");

  // ── 5. mode 3 = the original's NULL slot: port traps instead of crash ───
  resetGs(3, -1);
  ProcCarLight();
  CHECK(carLightTrace().n == 0, "mode 3 (NULL slot): no dispatch, no crash");

  // ── 6. out-of-range modes: guarded (original reads OOB — UB) ────────────
  resetGs(7, -1);
  ProcCarLight();
  CHECK(carLightTrace().n == 0, "mode 7: no dispatch, no crash");
  resetGs(-2, -1);
  ProcCarLight();
  CHECK(carLightTrace().n == 0, "mode -2: no dispatch, no crash");
  // Bright side out of range does not block a valid normal dispatch.
  resetGs(1, 3);
  ProcCarLight();
  CHECK(carLightTrace().n == 1 && lastEntry() == 0x1cc5d1,
        "bright mode 3 guarded, normal mode 1 still dispatched");

  // ── 7. mid-animation frames leave the modes untouched ──────────────────
  // Seed the out counter mid-fade (old > 0 → new = old-1, no endpoint):
  // the real handlers write the mode words only at their state-machine
  // ENDPOINTS (locked in scenario 9), never mid-animation.
  gfx::carLightState().out = 10;
  resetGs(2, 1);
  ProcCarLight();
  CHECK(gs.carLightMode == 2 && gs.carLightMode2 == 1,
        "mid-animation: dispatcher leaves both modes untouched");

  // ── 8. null session guard ────────────────────────────────────────────────
  nativeGameSession() = nullptr;
  ProcCarLight();  // must not crash
  nativeGameSession() = &gs;

  // ── 9. handler endpoint transitions (the original's mode writes) ───────
  // OutFunc_CarLight at the fade-out floor (new = 0 <= 0) → CarLightMode -1.
  resetGs(2, -1);
  gfx::carLightState().out = 0;
  ProcCarLight();
  CHECK(gs.carLightMode == -1, "OutFunc end: CarLightMode -> -1");
  // EraseFunc past the erase floor (new = -21 < -0x14) → CarLightMode2 = 2.
  resetGs(-1, 1);
  gfx::carLightState().erase = -20;
  ProcCarLight();
  CHECK(gs.carLightMode2 == 2, "EraseFunc end: CarLightMode2 -> 2");

  if (failures == 0) std::printf("ProcCarLight_test: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
