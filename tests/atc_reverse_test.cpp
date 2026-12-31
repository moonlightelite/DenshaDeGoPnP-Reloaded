// Locks the DGF_ATC_REVERSE default (event_system.h atcReverseKnob / atcFrameOk): the index-world ATC buffer of controlAtc 0x1baa4c (the announce of the next sign: inGuide(2) without the
// flush, setCommonSpeedLimNext(1)) runs on the reverse diagrams (A06-A10) too. Measured on the original's Yamanote 07 hold (the plates of the lower right blink from the first tick, ATC 65 announced
// behind the current 75): 372 alpha differences -> 0 over 95 textured-record ticks. The front-train ranking stays off there (atcReverseRankKnob).
#include <cstdio>
#include <cstdlib>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/event_system.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

int main() {
  unsetenv("DGF_ATC_REVERSE");
  unsetenv("DGF_ATC_REVERSE_RANK");
  static GameState gs;
  gs.runStationSeqPos = {0.0f, 1000.0f, 2000.0f};
  gs.runStationSeqMode.assign(3, 1);
  gs.runReverse = false;
  gs.evt.posReversed = false;
  CHECK(evtsys::atcFrameOk(&gs), "forward run: the buffer is on");
  gs.runReverse = true;
  CHECK(evtsys::atcFrameOk(&gs), "reverse run (A06-A10): the buffer is on by default");
  gs.evt.posReversed = true;
  CHECK(evtsys::atcFrameOk(&gs), "reversed event frame: the buffer is on by default");
  CHECK(!evtsys::atcReverseRankKnob(), "the front-train ranking of the reverse runs is opt-in");
  gs.gameMode = GameMode::Lecture;
  CHECK(!evtsys::atcFrameOk(&gs), "the tutorial never runs the buffer");
  gs.gameMode = GameMode::Driver;
  gs.runStationSeqMode.pop_back();
  CHECK(!evtsys::atcFrameOk(&gs), "no authored sequence (size mismatch): off");
  // the walk direction of the reversed frame ascends the index (the forward runs too)
  gs.evt.posReversed = true;
  CHECK(evtsys::evWalkDir(gs.evt) == 1, "reversed frame: the lists ascend along the travel");
  if (failures == 0) std::printf("atc_reverse_test: all ok\n");
  return failures == 0 ? 0 : 1;
}
