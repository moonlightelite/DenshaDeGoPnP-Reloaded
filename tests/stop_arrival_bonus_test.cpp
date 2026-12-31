// Locks the arrival-timing bonus of the stop-line judge (game_loop.h, eventStopLine 0x1be6cc -> judgeArriveTime 0x1c6260): every judged stop pays the arrival bonus (types 5..9),
// whatever the schedule's doorSide (StationScheduleData +0x24: 0 or 1 = the right / left door switch, NOT a pass-through flag). The port used to take doorSide 0 for a pass-through and
// paid judgePassStationTime's type 0xa (20 pts) instead: the original capture of Chuo diagram 13 (first stop, 5 s late, distStop 0.208 m) paid +120 = type 7 (value 60) at chain 2, and
// showed "2 chains 320" (200 + 120). Tier 0 row {10,8,6,2,0}: 5 s late = type 7.
#include <cstdio>
#include <cstdlib>
#include <memory>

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

// One judged stop (the playable_flow_test section 37 setup) with the given door side and lateness; returns the filled score state through `gs`.
static void judgeStop(GameState& gs, int doorSide, int lateSec) {
  gs.gameMode = GameMode::Driver;
  gs.runStopDist.push_back(100.0f);
  gs.runDoorSides.push_back(doorSide);
  gs.itineraryIndex = 0;
  gs.stationIndex = 0;
  gs.scheduledTime = 3600;
  gs.currentTime = 3600 + lateSec;
  GameLoop loop(gs);
  loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run"});
  loop.setMainMapMode(static_cast<int>(MainMapMode::Run));
  gs.gameConditionBk = GameCond::RUNNING;
  gs.runProgress = 99.5f;       // 0.5 m to the stop line
  gs.train.speed = 0.0f;
  loop.frame();
  gs.pendingSeEvents.clear();
}

int main() {
  unsetenv("DGF_STOP_PASSTHRU_BONUS");
  for (int doorSide = 0; doorSide <= 1; ++doorSide) {
    auto gp = std::make_unique<GameState>();
    GameState& gs = *gp;
    judgeStop(gs, doorSide, 0);
    CHECK(gs.score.bonusAccum[9] == 100 * 2, "on-schedule arrival pays type 9 (value 100 at chain 2), either door side");
    CHECK(gs.score.bonusAccum[0xa] == 0 && gs.score.bonusAccum[0xb] == 0 && gs.score.bonusAccum[0xc] == 0,
          "no pass-through bonus (0xa-0xc) at a judged stop, either door side");
  }
  {
    // the Chuo 13 stop: 5 s late on the tier 0 row {10,8,6,2,0} -> type 7 (value 60); the judge's chain is 2 there (the stop bonus came first)
    auto gp = std::make_unique<GameState>();
    GameState& gs = *gp;
    gs.diaDiffTier = 0;
    judgeStop(gs, 0, 5);
    CHECK(gs.score.bonusAccum[7] == 60 * 2, "5 s late, right door, tier 0: type 7 = 60 x chain 2 = 120 (the original's +120)");
    CHECK(gs.score.bonusAccum[0xa] == 0, "and not the pass bonus type 0xa (the old 20 x 2 = 40)");
  }
  if (failures == 0) std::printf("stop_arrival_bonus_test: all ok\n");
  return failures == 0 ? 0 : 1;
}
