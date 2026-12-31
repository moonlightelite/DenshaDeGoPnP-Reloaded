// continue_retry.h - the game_status retry snapshot of the Continue after a Game Over (endMapFunc 0x1e7adc case 2) and setStartScore(1).
//
// The original's chain (Ghidra and Binary Ninja agree on every function):
//   initMapFunc 0x1e76c0 (every leg start, mainMapMode 0)    copyGameStatusRetry 0x1c3d9c: memcpy(retryGs 0x6d3d3c, &game_status, 0x36c) - BEFORE initMapStationStop
//   endMapFunc case 2, judged flag (stationStat+0x28) up      stageInfoResult (not in Enjoy Mode), copyGameStatusRetry (the snapshot of NOW), changeStation(0, stn + 1)
//   endMapFunc case 2, judged flag down                       changeStation(0, stationStat+0x24): the retryGs of the leg start stays
//   then                                                      setGameStatusRetry 0x1c3de4: memcpy(&game_status, retryGs, 0x36c) - the whole status block comes back
//                                                             InitTimeFlg(1), InitTimeCtl(-1), setStartScore(1) 0x1cb6a4:
//                                                               life (0x6d3300) = ScoreTbl[Enjoy flag][difficulty tier]   (the table's start value)
//                                                               score+8 (0x6d3308, the chain count) = 0
//                                                               score+0x10 (0x6d3310, the retries) = min(retries + 1, 100)
//                                                               the 0xe4 bytes score+0x18 .. +0xfc (the 42 bonus accumulators, the 15 manner accumulators) = 0
// game_status+8 (0x6d3300) is the score block (scoring.h ScoreStatus): life +0, total bonus +4, chain count +8, max chain +0xc, retries +0x10, stop grade +0x14,
// bonus accumulators +0x18, manner accumulators +0xc0, then the four per-station histories (+0xfc .. +0x30c, stageInfoResult). So a Continue keeps the TOTAL BONUS (the
// score on the HUD and the result screen), the max chain, the stop grade and the histories of the status the snapshot holds - the leg start's after a Game Over inside a
// leg (judged flag down), the moment of the Game Over's after one inside the approach of a stop (flag up) - and gives back full life and a clean penalty / bonus sheet.
// (The port keeps the run's score block in GameState::score, the retries in GameState::runRetries and the histories next to stageInfoResult; the clock words
// game_status+0x314.. are re-initialised by InitTimeCtl right after the restore and are not part of this snapshot.)
#pragma once

#include <cstring>

#include "scoring.h"

namespace dgf {

constexpr int kRetryHistRows = 4;
constexpr int kRetryHistSlots = 33;

struct RetryGsSnap {
    bool valid = false;
    ScoreStatus score;                                 // game_status+8 .. +0xfc
    int retries = 0;                                   // game_status+0x18 (0x6d3310)
    int hist[kRetryHistRows][kRetryHistSlots] = {};    // game_status+0x104 ... (the four per-station histories)
    int histSlot = 0;                                  // station_status+0x14: the slot the next stageInfoResult writes
};

// copyGameStatusRetry (0x1c3d9c) - the score block, the retries and the histories of the live status.
inline void retrySnapshot(RetryGsSnap& snap, const ScoreStatus& score, int retries, const int (&hist)[kRetryHistRows][kRetryHistSlots], int histSlot) {
    snap.valid = true;
    snap.score = score;
    snap.retries = retries;
    std::memcpy(snap.hist, hist, sizeof snap.hist);
    snap.histSlot = histSlot;
}

// setGameStatusRetry (0x1c3de4) - the snapshot comes back over the live status.
inline void retryRestore(const RetryGsSnap& snap, ScoreStatus& score, int& retries, int (&hist)[kRetryHistRows][kRetryHistSlots], int& histSlot) {
    if (!snap.valid) return;
    score = snap.score;
    retries = snap.retries;
    std::memcpy(hist, snap.hist, sizeof snap.hist);
    histSlot = snap.histSlot;
}

// setStartScore(1) (0x1cb6a4, param != 0): chain count 0, retries + 1 (at most 100), life = the table's start value, the bonus / manner accumulators cleared.
inline void setStartScoreRetry(ScoreStatus& score, int& retries, int startLife) {
    score.chainCount = 0;
    if (retries < 100) ++retries;
    score.life = startLife;
    for (int& v : score.bonusAccum) v = 0;                                          // score+0x18 .. +0xbc (42 words)
    for (int k = 0; k < 15; ++k) score.penaltyAccum[k] = 0;                          // score+0xc0 .. +0xf8 (15 words; +0xfc is the first history word)
}

}  // namespace dgf
