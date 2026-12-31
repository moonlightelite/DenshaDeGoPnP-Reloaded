// Locks two facts behind the BAD-stop result capture's chain-popup timing (local/research/hud_night_result_continue_2026-11-12.md section 5):
//
//  1. eventStopLine 0x1be6cc calls judgeGSensor(-2) (0x1c6c14) after judgeStopLine and judgeArriveTime: `if (judgeGSensor(int)::flg == 0) setBonusScore(0x26)` (the smooth-ride bonus). The
//     original's stop program brakes hard (B8), the flag (0x6d4278) is set and the judge awards the stop's bonus alone; a gentle stop leaves it clear and the judge hands the popup a SECOND
//     chain cell. DGF_STOP_INJECT's `gsensor_flg` key (stop_inject.h) writes the flag before the judge.
//  2. procChainScore 0x1cd070 (hud popup): mode 2 phase 0x10 with `cell[idx + 1] != 0` restarts the popup at phase 0 for that cell, so the first cell's popup never becomes visible (its first
//     digit spawns at phase 14 and is on screen 26 ticks after the phase 0) and the second cell's popup starts 17 calls late: the original's single popup fades from ev 154 (call 155 of
//     procChainScore, the judge frame being call 1), the double one 17 calls later.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/stop_inject.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// The judge's awards at the judged frame for a stop of type 0 (poor stop, value 10 at the Normal row, the nrr1 stop) followed by eventStopLine's smooth-ride call; the popup's calls follow.
// Returns the number of the first call after which chainAlphaTbl[0] is below its 0x80 maximum again (the fade onset), 0 when never.
static int fadeOnsetCall(bool gsensorFlagSet, int* cellsOut, int* phaseAfterCall19) {
  static GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  p_chainScoreHook = [](int chain, int points) { setChainScore(chain, points); };   // native_ports.h g_scoreHooksBound
  gs.gameSpAnim = 0x80;
  gs.chainscoreMode = 1;
  ScoreStatus sc;
  setBonusScore(sc, 0, 0);                                   // judgeStopLine 0x1c6192: setBonusScore(0) (type 0)
  int flg = gsensorFlagSet ? 1 : 0;
  maybeAwardSmoothRide(sc, flg, 0);                          // judgeGSensor(-2) 0x1c6c84: setBonusScore(0x26) only while flg == 0
  int cells = 0;
  for (int k = 0; k < 24; ++k) if (gs.chainCell[k] != 0) ++cells;
  if (cellsOut) *cellsOut = cells;
  int onset = 0, prev = 0;
  for (int call = 1; call <= 260; ++call) {
    procChainScore();
    if (call == 19 && phaseAfterCall19) *phaseAfterCall19 = gs.chainscorePhase;
    // the fade onset: the first drop from the 0x80 maximum after call 25 (the restart of a double popup drops the table at call 19: phase 0's memset)
    if (call > 25 && onset == 0 && prev == 0x80 && gs.chainAlphaTbl[0] < 0x80) onset = call;
    prev = gs.chainAlphaTbl[0];
  }
  return onset;
}

int main() {
  // 1. stop_inject.h: the gsensor_flg key
  {
    const char* path = "stop_inject_gsflag_test.inject";
    {
      std::FILE* f = std::fopen(path, "w");
      CHECK(f != nullptr, "temp file");
      if (!f) return 1;
      std::fputs("dist_stop 4.383545\nsecs 52438\ntcnt 27\nlife 55\nbonus 70\nchain 1\ngsensor_flg 1\n", f);
      std::fclose(f);
    }
    setenv("DGF_STOP_INJECT", path, 1);
    StopInject si = loadStopInject();
    CHECK(si.on && si.gsensorFlg == 1 && si.life == 55 && si.chain == 1, "gsensor_flg parsed next to the other keys");
    {
      std::FILE* f = std::fopen(path, "w");
      std::fputs("dist_stop 4.383545\nsecs 52438\n", f);
      std::fclose(f);
    }
    si = loadStopInject();
    CHECK(si.on && si.gsensorFlg == -1, "without the key the port keeps its own flag (-1)");
    unsetenv("DGF_STOP_INJECT");
    std::remove(path);
  }

  // 2. the flag decides whether the judge queues a second chain cell
  int cells1 = 0, cells2 = 0, phase1 = -1, phase2 = -1;
  const int onsetSingle = fadeOnsetCall(true, &cells1, &phase1);
  const int onsetDouble = fadeOnsetCall(false, &cells2, &phase2);
  CHECK(cells1 == 1, "flag set (the original's hard stop): one chain cell (the stop award)");
  CHECK(cells2 == 2, "flag clear (a gentle stop): a second chain cell (the smooth-ride award)");

  // 3. the popup: a single cell fades from call 155 of procChainScore (ev 154 of the capture: the judge frame is call 1, phase 0 of mode 2 is call 2, mode 2 runs phases 0 .. 0x5b = 92 calls,
  //    mode 3 61 calls, the first mode-4 call is 155); a second cell restarts the popup at phase 0x10 (call 18), phase 0 again at call 19 with idx 1, and everything is 17 calls later
  CHECK(onsetSingle == 155, "single popup: fade onset at call 155 (ev 154)");
  CHECK(phase1 == 18, "single popup: mode 2 phase 17 was processed at call 19 (phase p is processed at call 2 + p)");
  CHECK(phase2 == 1, "double popup: the carry at phase 0x10 (call 18) set phase -1, phase 0 of cell 1 was processed at call 19");
  CHECK(onsetDouble == 155 + 17, "double popup: the fade starts 17 calls later (ev 171)");

  if (failures == 0) std::printf("stop_inject_gsflag_test: all ok\n");
  return failures == 0 ? 0 : 1;
}
