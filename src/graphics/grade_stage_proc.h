// grade_stage_proc.h - the per-station result bookkeeping (stageInfoResult 0x1c4108, checkDamage 0x1cbe08), byte-exact ports.
// (The grade-stage screen itself, initGradeStg 0x1c4318 and procGradeStg 0x1c50c8, is in grade_stage_init.h.)
//
//   stageInfoResult 0x1c4108  per-station result + four per-station histories
//
// Memory map (the big "gradestg" region, base 0x6d40ac):
//   0x6d40ac-0x6d40f8  _regpoly (19 words) - the grade-bar RegPoly (putgradebase)
//   0x6d40f8-0x6d414c  DGF_GradeStg (88 B)  - GameState.gradeStg* fields
// The DGF_GradeStg fields are GameState-mirrored (game_loop.h gradeStg*), so they are read/written via nativeGameSession().

#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

#include "gamelogic/native_ports.h"  // nativeGameSession, the sprite/score seams
#include "graphics/grade_stage.h"  // RegPoly, PutGradeBase, entryFastBox1 seam

namespace dgf {

namespace {

// ── stageInfoResult data mirrors ────────────────────────────────────────────
// The four per-station histories live in the score_status global's tail (0x6d3300 + 0xfc / 0x180 / 0x204 / 0x288, 33 words
// each, indexed by the result slot station_status+0x14): chain count, total bonus, the chain total (bonus sum) and the floored
// manner-penalty sum. checkDamage (0x1cbe08) sums the last one over all 33 slots.
constexpr int kStationResultSlots = 33;
inline int (&stationResultHist())[4][kStationResultSlots] {
    static int hist[4][kStationResultSlots] = {};   // [0] +0xfc  [1] +0x180  [2] +0x204  [3] +0x288
    return hist;
}
// The current per-station result slot: a file-static mirror of
// station_status+0x14 (the stop count stageInfoResult stored after its previous
// call, 0 at the start of a run).
inline int& stationResultSlot() {
    static int slot = 0;
    return slot;
}
// The station key the original reads from station_status+0x81 (passed to
// getStopStationNo; dead under the no-op). File-static mirror of the original
// global; cited for faithfulness.
inline int& stationStatusKey81() {
    static int key = 0;  // station_status+0x81
    return key;
}
}  // namespace

// ── stageInfoResult (0x1c4108) ──────────────────────────────────────────────
// Ghidra and Binary Ninja agree (the Ghidra text hides the same SIMD chain as BN's vadd run):
//   gradestg.chain_total (0x6d410c)  = the sum of the 42 words score+0x18 .. +0xbc (the per-type bonus accumulators)
//   gradestg.subj_c0 .. subj_f8 (0x6d4110 .. 0x6d4148, 15 words) = the words score+0xc0 .. +0xf8 (the manner subjects)
//   gradestg.manner_penalty_total (0x6d414c) = the sum of those 15 words, floored at -999 (0xfffffc19)
//   history[slot] (slot = station_status+0x14): +0xfc <- score+8 (chain count), +0x180 <- score+4 (total bonus),
//   +0x204 <- the chain total, +0x288 <- the floored manner sum
//   station_status+0x14 = getStopStationNo(game_status+0x33c, game_status+0x340, station_status+8)
// (The ARM-side bit 2 test of the aligned score pointer, 0x1c411c, is 0 in this build: the window always starts at +0x18.)
// The slot is the persistent station_status+0x14 (stationResultSlot()): the port passes the leg ordinal (the host's served-stops counter), which is what
// getStopStationNo computes from the schedule rows (see the end of the function).
inline void resetStageHistory() {
    for (auto& row : stationResultHist()) for (int& v : row) v = 0;
    stationResultSlot() = 0;
}

inline void stageInfoResult(int legOrdinal = -1) {
    ScoreStatus* score = getScoreStatus();
    GameState* s = nativeGameSession();
    if (!score || !s) return;
    int chain = 0;
    for (int v : score->bonusAccum) chain += v;                   // score+0x18 .. +0xbc
    const int* pen = score->penaltyAccum;                         // score+0xc0 + 4k
    s->gradeStgSubjC0 = pen[0];  s->gradeStgSubjC4 = pen[1];  s->gradeStgSubjC8 = pen[2];  s->gradeStgSubjCc = pen[3];
    s->gradeStgSubjD0 = pen[4];  s->gradeStgSubjD4 = pen[5];  s->gradeStgSubjD8 = pen[6];  s->gradeStgSubjDc = pen[7];
    s->gradeStgSubjE0 = pen[8];  s->gradeStgSubjE4 = pen[9];  s->gradeStgSubjE8 = pen[10]; s->gradeStgSubjEc = pen[11];
    s->gradeStgSubjF0 = pen[12]; s->gradeStgSubjF4 = pen[13]; s->gradeStgSubjF8 = pen[14];
    int manner = 0;
    for (int k = 0; k < 15; ++k) manner += pen[k];                // c0 .. f8 (the word at +0xfc is not part of the sum)
    if (manner < -999) manner = -999;
    s->gradeStgMannerPenaltyTotal = manner;
    s->gradeStgChainTotal = chain;
    const int slot = stationResultSlot();
    if (slot >= 0 && slot < kStationResultSlots) {
        auto& hist = stationResultHist();
        hist[0][slot] = score->chainCount;                        // +0xfc
        hist[1][slot] = score->totalBonus;                        // +0x180
        hist[2][slot] = chain;                                    // +0x204
        hist[3][slot] = manner;                                   // +0x288
    }
    // station_status+0x14 = getStopStationNo(dia, chip, station_status+8) (0x210c1c, Binary Ninja): the mode-1 rows of the route's schedule from its
    // first row through the row the leg departs from, i.e. the leg's ordinal + 1. The NEXT call writes that slot, so every stop's result lands in its own
    // slot (checkDamage sums them all). legOrdinal < 0 (the unit tests, a caller without a leg) keeps the slot.
    if (legOrdinal >= 0) stationResultSlot() = legOrdinal + 1;
    (void)stationStatusKey81();
}

// checkDamage (0x1cbe08, Ghidra and BN agree): the sum of the 33 words score+0x288 .. +0x308 = the manner-sum history that
// stageInfoResult wrote per station. 0 = the run had no manner penalty (the +20000 "no miss" bonus of the result screen).
inline int checkDamage() {
    int sum = 0;
    for (int v : stationResultHist()[3]) sum += v;
    return sum;
}

}  // namespace dgf
