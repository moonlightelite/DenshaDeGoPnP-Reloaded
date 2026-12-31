// carlight_guide_timeline_test.cpp - locks the CarLight machine (ProcCarLight 0x1cc958 and its six handlers) and procGuide's countdown (0x1cfc38) against the rows of a
// FRAME-GATED run of the original (Chuo 13, tools/lane/orig_nat_census.sh with tools/lane/carlight_extra_words.h; local/research/chuo13_carlight_2026-11-12.md section 2).
//
// One gated timeline row per logic frame; N = rows since the first row with startMapFunc StationStart 4 (the departure edge, clock 52080:1):
//   mapstart_DoorClose (clock 52061:1)  InCarLight()         -> CarLightMode 0, InFunc counter 1 (ProcCarLight runs in the same frame), 10 from row 52061:10 on
//   N = 0     BrightCarLight (startMapFunc case 3, 0x1e9d8c) -> CarLightMode 1, BrightFunc counter 1
//   N = 120   CarLightMode 2, BrightFunc counter 121 (> 0x78 in that frame)
//   N = 130   CarLightMode -1, OutFunc counter 0 (the 10-frame slide-out)
//   guide slot 1 (armed, state 3): countdown 34 at N = 0, 11 / blink 96 at N = 97 (the clock tick of the c13_c1 picture), 4 / blink 119 at N = 170; N = 95: 9 / 103.
// ProcCarLight has no GameCondition test and procGuide's armed countdown runs under the pause (only the blink assignment is gated on GameCondition bit 1), so a pause menu
// opened after the departure moves the lamp and the guide phase while the game clock stands still: the Chuo 13 c13_c1 frame (clock N = 97, lamp gone, countdown 4) is such a frame.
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

static void resetGs() {
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  gs.carLightMode = -1;
  gs.carLightMode2 = -1;
  gfx::carLightState() = gfx::CarLightState{};
}

// The lamp: InCarLight, ten ProcCarLight frames of the slide-in, BrightCarLight at the departure and 131 frames (N = 0 .. 130) of the lit lamp and the slide-out.
// `paused` runs every ProcCarLight call under GameCondition bit 1 (the pause menu): the result must be the same.
static void lampTimeline(bool paused) {
  resetGs();
  gs.gameCondition = paused ? 2 : 0;
  InCarLight();
  CHECK(gs.carLightMode == 0, "InCarLight: mode 0");
  CHECK(gfx::carLightState().out == 10, "InCarLight: OutFunc counter 10 (0x1cc8bc)");
  for (int k = 1; k <= 12; ++k) {
    ProcCarLight();
    CHECK(gfx::carLightState().in == (k < 10 ? k : 10), "InFunc_CarLight counter 1 .. 10, then holds");
  }
  CHECK(gs.carLightMode == 0, "the dark lamp stays in mode 0 until the departure");
  BrightCarLight();
  CHECK(gs.carLightMode == 1, "BrightCarLight: mode 1");
  for (int N = 0; N <= 130; ++N) {
    ProcCarLight();
    if (N < 120) {
      CHECK(gs.carLightMode == 1, "N < 120: lit lamp (mode 1)");
      CHECK(gfx::carLightState().bright == N + 1, "BrightFunc counter = N + 1");
    } else if (N == 120) {
      CHECK(gs.carLightMode == 2 && gfx::carLightState().bright == 121, "N = 120: mode 2, BrightFunc counter 121 (> 0x78)");
      CHECK(gfx::carLightState().out == 10, "N = 120: OutFunc counter still 10");
    } else if (N < 130) {
      CHECK(gs.carLightMode == 2, "N 121 .. 129: slide-out (mode 2)");
      CHECK(gfx::carLightState().out == 130 - N, "OutFunc counter counts 10 .. 1 down");
    } else {
      CHECK(gs.carLightMode == -1 && gfx::carLightState().out == 0, "N = 130: mode -1, OutFunc counter 0 (the gated original's row)");
    }
  }
  ProcCarLight();
  CHECK(gs.carLightMode == -1, "after the slide-out: stays -1");
}

// procGuide slot 1, armed (flag 1), state 3: countdown +0x30 wraps at 0x28 and runs under the pause; the blink word (+0x24 = 0x80 - (cd << 7) / 0x28 of the PRE-increment cd)
// is gated on GameCondition bit 1.
static int tgt = -1;
static void guideStep(int pauseBit) {
  gs.gameCondition = pauseBit;
  procGuide();
}

int main() {
  lampTimeline(false);
  lampTimeline(true);

  resetGs();
  auto& g = gs.signalGuide;
  gs.gameSpAnim = 128;
  g.state[1] = 3;
  g.flag[1] = 1;
  g.countdown[1] = 34;           // the gated original's row N = 0 (clock 52080:1)
  g.blink[1] = 23;
  g.targetPtr[1] = &tgt;
  for (int N = 1; N <= 170; ++N) {
    guideStep(0);
    const int cd = (34 + N) % 40;
    CHECK(g.countdown[1] == cd, "guide countdown = (34 + N) mod 40");
    if (N == 95) CHECK(g.countdown[1] == 9 && g.blink[1] == 103, "N = 95: cd 9, blink 103 (gated row)");
    if (N == 97) CHECK(g.countdown[1] == 11 && g.blink[1] == 96, "N = 97: cd 11, blink 96 (gated row; the port's value at the c13_c1 clock tick)");
    if (N == 170) CHECK(g.countdown[1] == 4 && g.blink[1] == 119, "N = 170: cd 4, blink 119 (the c13_c1 register: 73 paused frames after N = 97)");
  }

  // the pause: 73 frames under GameCondition bit 1 after N = 97 move the countdown by 73 (mod 40) and leave the blink word where it was
  resetGs();
  gs.gameSpAnim = 128;
  g.state[1] = 3;
  g.flag[1] = 1;
  g.countdown[1] = 34;
  g.targetPtr[1] = &tgt;
  for (int N = 1; N <= 97; ++N) guideStep(0);
  CHECK(g.countdown[1] == 11 && g.blink[1] == 96, "before the pause: cd 11, blink 96");
  for (int p = 0; p < 73; ++p) guideStep(2);
  CHECK(g.countdown[1] == (11 + 73) % 40, "paused: the countdown keeps counting (0x1cfc38 increments it outside the pause test)");
  CHECK(g.blink[1] == 96, "paused: the blink word holds");
  guideStep(0);
  CHECK(g.blink[1] == 0x80 - ((((11 + 73) % 40) << 7) / 0x28), "resumed: the blink follows the countdown again");

  if (failures == 0) std::printf("carlight_guide_timeline_test: all passed\n");
  return failures ? 1 : 0;
}
