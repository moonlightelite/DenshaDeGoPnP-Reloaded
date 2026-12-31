// Locks the procSpeedMeter port (0x1d30a8) against the disassembly:
// - the fade state machine (cases 1-4: fadeVal ramp, state transitions)
// - the fade callback (spFadeCb, called in cases 2 and 3)
//
// Every offset / bit / constant asserted here cites the address it was read
// from; see src/gamelogic/native_ports.h for the transcriptions.
//
// The port uses (int*)/void* pointers (not uint32_t), so no MAP_32BIT carve
// is needed. The spGamePtr field points to a structure whose +0x34 word is
// the "speed meter state" (0/1) that drives the fade state transitions.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>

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

// The "game state" structure that spGamePtr points to. The +0x34 word is the
// "speed meter state" (0/1) that drives the fade state transitions.
// (the speed-meter HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, at +0x34 on a
// 32-bit build and at +0x3c on a 64-bit host; 0 = no transition, 1 = trigger transition)
struct FakeGamePtr {
  SprMoveEntry mv;
};

// The fade callback target: records the last value passed (the speedMeter field).
static int g_lastFadeVal = -999;
static int g_fadeCbCount = 0;
static void testFadeCb(int* v) { g_lastFadeVal = *v; ++g_fadeCbCount; }

int main() {
  // ── set up the session ────────────────────────────────────────────────────
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;

  // Set up the spGamePtr structure (the +0x34 word drives the state transitions).
  FakeGamePtr fakeGame{};
  fakeGame.mv.done = 0;  // no transitions by default
  gs.spGamePtr = &fakeGame;

  // Guard the final-fade block: spDigitCount = 0 → no deref.
  gs.spDigitCount = 0;

  // ── 1. Fade state machine: case 4 (fadeVal ramp down) ─────────────────────
  // 0x1d3xxx: case 4 → spFadeVal -= 8, clamp to 0.
  {
    gs.spFadeState = 4;
    gs.spFadeVal = 0x60;  // 96
    fakeGame.mv.done = 0;
    procSpeedMeter();
    // 96 - 8 = 88 = 0x58.
    CHECK(gs.spFadeVal == 0x58, "case 4: fadeVal 0x60 -> 0x58");
  }

  // ── 2. Fade state machine: case 4 clamps to 0 ─────────────────────────────
  {
    gs.spFadeState = 4;
    gs.spFadeVal = 0x4;  // 4 (will go negative after -8)
    fakeGame.mv.done = 0;
    procSpeedMeter();
    // 4 - 8 = -4 → clamped to 0.
    CHECK(gs.spFadeVal == 0, "case 4: fadeVal 0x4 clamps to 0");
  }

  // ── 3. Fade state machine: case 2 (fadeVal ramp up) ───────────────────────
  // case 2 → if (spGamePtr+0x34 == 1) state = 3 (avoid: speedMeterState=0).
  // spFadeVal += 8, clamp to 0x80. Then fadeCb(&speedMeter).
  {
    gs.spFadeState = 2;
    gs.spFadeVal = 0x60;  // 96
    fakeGame.mv.done = 0;
    gs.spFadeCb = reinterpret_cast<void*>(testFadeCb);
    gs.speedMeter = 42;  // the value the callback will read
    g_fadeCbCount = 0;
    procSpeedMeter();
    // 96 + 8 = 104 = 0x68.
    CHECK(gs.spFadeVal == 0x68, "case 2: fadeVal 0x60 -> 0x68");
    // state unchanged (speedMeterState=0).
    CHECK(gs.spFadeState == 2, "case 2: speedMeterState=0 → state stays 2");
    // fadeCb called once with &speedMeter (value 42).
    CHECK(g_fadeCbCount == 1, "case 2: fadeCb called");
    CHECK(g_lastFadeVal == 42, "case 2: fadeCb got speedMeter=42");
  }

  // ── 4. Fade state machine: case 2 clamps to 0x80 ──────────────────────────
  {
    gs.spFadeState = 2;
    gs.spFadeVal = 0x7c;  // 124 (will exceed 0x80 after +8)
    fakeGame.mv.done = 0;
    gs.spFadeCb = reinterpret_cast<void*>(testFadeCb);
    g_fadeCbCount = 0;
    procSpeedMeter();
    // 124 + 8 = 132 > 0x80 → clamped to 0x80.
    CHECK(gs.spFadeVal == 0x80, "case 2: fadeVal 0x7c clamps to 0x80");
    CHECK(g_fadeCbCount == 1, "case 2: fadeCb called");
  }

  // ── 5. Fade state machine: case 1 (speedMeterState=1 → state 4) ───────────
  // case 1 → if (spGamePtr+0x34 == 1) state = 4, then fall-through to case 4.
  {
    gs.spFadeState = 1;
    gs.spFadeVal = 0x60;  // 96
    fakeGame.mv.done = 1;  // triggers the 1→4 transition
    gs.spFadeCb = nullptr;
    procSpeedMeter();
    // state 1 → 4, then case 4: 96 - 8 = 88 = 0x58.
    CHECK(gs.spFadeState == 4, "case 1: speedMeterState=1 → state 4");
    CHECK(gs.spFadeVal == 0x58, "case 1 fall-through: fadeVal 0x60 -> 0x58");
  }

  // ── 6. Fade state machine: case 2 (speedMeterState=1 → state 3) ───────────
  // case 2 → if (spGamePtr+0x34 == 1) state = 3.
  {
    gs.spFadeState = 2;
    gs.spFadeVal = 0x60;
    fakeGame.mv.done = 1;  // triggers the 2→3 transition
    gs.spFadeCb = reinterpret_cast<void*>(testFadeCb);
    g_fadeCbCount = 0;
    procSpeedMeter();
    // state 2 → 3, fadeVal += 8 = 0x68, fadeCb called.
    CHECK(gs.spFadeState == 3, "case 2: speedMeterState=1 → state 3");
    CHECK(gs.spFadeVal == 0x68, "case 2: fadeVal 0x60 -> 0x68");
    CHECK(g_fadeCbCount == 1, "case 2: fadeCb called");
  }

  // ── 7. Fade state machine: case 1 (speedMeterState=0 → no transition) ─────
  {
    gs.spFadeState = 1;
    gs.spFadeVal = 0x60;
    fakeGame.mv.done = 0;  // no transition
    gs.spFadeCb = nullptr;
    procSpeedMeter();
    // state stays 1 (no transition), then case 4: 96 - 8 = 88 = 0x58.
    CHECK(gs.spFadeState == 1, "case 1: speedMeterState=0 → state stays 1");
    CHECK(gs.spFadeVal == 0x58, "case 1 fall-through: fadeVal 0x60 -> 0x58");
  }

  // ── 8. Fade state machine: case 0 (default → no-op) ───────────────────────
  {
    gs.spFadeState = 0;
    gs.spFadeVal = 0x60;
    fakeGame.mv.done = 0;
    gs.spFadeCb = nullptr;
    procSpeedMeter();
    // state 0 → default → no-op.
    CHECK(gs.spFadeState == 0, "case 0: state stays 0");
    CHECK(gs.spFadeVal == 0x60, "case 0: fadeVal unchanged");
  }

  // Clean up.
  nativeGameSession() = nullptr;

  if (failures == 0) std::printf("speedmeter_test: PASS\n");
  return failures ? 1 : 0;
}
