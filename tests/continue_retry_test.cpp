// continue_retry_test.cpp - the status block of the Continue after a Game Over (copyGameStatusRetry 0x1c3d9c / setGameStatusRetry 0x1c3de4 / setStartScore(1) 0x1cb6a4;
// gamelogic/continue_retry.h). Ghidra and Binary Ninja agree on the three bodies:
//   copyGameStatusRetry   memcpy(retryGs 0x6d3d3c, &game_status, 0x36c)        (initMapFunc at every leg start; endMapFunc case 2 on the judged branch)
//   setGameStatusRetry    memcpy(&game_status, retryGs, 0x36c)
//   setStartScore(!= 0)   score+8 = 0; score+0x10 = min(score+0x10 + 1, 100) [only while < 100]; score+0 = ScoreTbl[Enjoy flag][tier]; memset(score+0x18, 0, 0xe4)
#include <cstdio>

#include "gamelogic/continue_retry.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)
#define CHECK_EQ(a, b, msg) do { const long la_ = (long)(a), lb_ = (long)(b); if (la_ != lb_) { std::printf("FAIL %s: %ld != %ld (%s:%d)\n", msg, la_, lb_, __FILE__, __LINE__); ++failures; } } while (0)

int main() {
    // The status at a leg start (the snapshot of initMapFunc): 1 stop served, 3 retries so far, a score of 1230, a max chain of 9.
    ScoreStatus legStart;
    legStart.life = 70;
    legStart.totalBonus = 1230;
    legStart.chainCount = 4;
    legStart.maxChain = 9;
    legStart.stopGrade = 1;
    legStart.bonusAccum[3] = 40;
    legStart.penaltyAccum[2] = -10;
    int retriesAtStart = 3;
    int histStart[kRetryHistRows][kRetryHistSlots] = {};
    histStart[0][1] = 6; histStart[1][1] = 1230; histStart[2][1] = 1500; histStart[3][1] = -20;
    RetryGsSnap snap;
    retrySnapshot(snap, legStart, retriesAtStart, histStart, 2);
    CHECK(snap.valid, "the snapshot is valid");

    // The leg goes on and the Game Over comes: life 0, more bonus and penalties, a second stop's history written.
    ScoreStatus live = legStart;
    live.life = 0;
    live.totalBonus = 1870;
    live.chainCount = 0;
    live.maxChain = 12;
    live.bonusAccum[3] = 400;
    live.bonusAccum[40] = 7;
    live.penaltyAccum[2] = -90;
    live.penaltyAccum[14] = -30;
    live.penaltyAccum[15] = 77;
    int retriesLive = 3;
    int histLive[kRetryHistRows][kRetryHistSlots] = {};
    for (int r = 0; r < kRetryHistRows; ++r) for (int i = 0; i < kRetryHistSlots; ++i) histLive[r][i] = 1000 * (r + 1) + i;
    int slotLive = 5;

    // endMapFunc case 2, the leg-start branch (judged flag down): setGameStatusRetry puts the leg start's block back, setStartScore(1) refills life and clears the sheets.
    {
        ScoreStatus s = live; int retries = retriesLive; int hist[kRetryHistRows][kRetryHistSlots]; std::memcpy(hist, histLive, sizeof hist); int slot = slotLive;
        retryRestore(snap, s, retries, hist, slot);
        CHECK_EQ(s.life, 70, "setGameStatusRetry: life is the snapshot's");
        CHECK_EQ(s.totalBonus, 1230, "setGameStatusRetry: the total bonus is the leg start's, not the Game Over's");
        CHECK_EQ(s.maxChain, 9, "setGameStatusRetry: the max chain");
        CHECK_EQ(hist[1][1], 1230, "setGameStatusRetry: the per-station histories come back");
        CHECK_EQ(hist[0][5], 0, "setGameStatusRetry: a history word written after the snapshot is gone");
        CHECK_EQ(slot, 2, "setGameStatusRetry: the history slot");
        setStartScoreRetry(s, retries, 90);
        CHECK_EQ(s.life, 90, "setStartScore(1): life = the table's start value");
        CHECK_EQ(s.chainCount, 0, "setStartScore(1): the chain count is cleared");
        CHECK_EQ(retries, 4, "setStartScore(1): one more retry");
        CHECK_EQ(s.totalBonus, 1230, "setStartScore(1) leaves the total bonus");
        CHECK_EQ(s.maxChain, 9, "setStartScore(1) leaves the max chain");
        CHECK_EQ(s.stopGrade, 1, "setStartScore(1) leaves the stop grade");
        CHECK_EQ(s.bonusAccum[3], 0, "setStartScore(1): the bonus accumulators (score+0x18..) are cleared");
        CHECK_EQ(s.penaltyAccum[2], 0, "setStartScore(1): the manner accumulators (score+0xc0..) are cleared");
    }
    // the judged branch: copyGameStatusRetry takes the status of the Game Over itself (after stageInfoResult), so the restore keeps its score
    {
        RetryGsSnap now;
        retrySnapshot(now, live, retriesLive, histLive, slotLive);
        ScoreStatus s = live; int retries = retriesLive; int hist[kRetryHistRows][kRetryHistSlots]; std::memcpy(hist, histLive, sizeof hist); int slot = slotLive;
        s.totalBonus = 5;   // (changeStation could not touch it; the restore must write the snapshot back whatever is live)
        retryRestore(now, s, retries, hist, slot);
        setStartScoreRetry(s, retries, 100);
        CHECK_EQ(s.totalBonus, 1870, "judged branch: the total bonus of the Game Over is kept");
        CHECK_EQ(s.life, 100, "judged branch: life refilled");
        CHECK_EQ(s.bonusAccum[40], 0, "judged branch: the sheets are cleared");
        CHECK_EQ(s.penaltyAccum[14], 0, "judged branch: the 15th manner accumulator (score+0xf8) is cleared");
        CHECK_EQ(s.penaltyAccum[15], 77, "judged branch: score+0xfc is the first history word, not part of the memset (0xe4 bytes from +0x18)");
        CHECK_EQ(hist[2][7], 3007, "judged branch: the histories of the Game Over stay");
        CHECK_EQ(slot, 5, "judged branch: the slot");
        CHECK_EQ(retries, 4, "judged branch: retries + 1");
    }
    // the retry counter stops at 100
    {
        ScoreStatus s; int retries = 100;
        setStartScoreRetry(s, retries, 100);
        CHECK_EQ(retries, 100, "setStartScore(1): the retries are capped at 100");
        retries = 99;
        setStartScoreRetry(s, retries, 100);
        CHECK_EQ(retries, 100, "setStartScore(1): 99 -> 100");
    }
    // an invalid snapshot restores nothing
    {
        RetryGsSnap none;
        ScoreStatus s = live; int retries = 7; int hist[kRetryHistRows][kRetryHistSlots] = {}; int slot = 1;
        retryRestore(none, s, retries, hist, slot);
        CHECK_EQ(s.totalBonus, 1870, "an invalid snapshot leaves the status alone");
        CHECK_EQ(retries, 7, "an invalid snapshot leaves the retries alone");
    }
    std::printf(failures == 0 ? "continue_retry_test: ok\n" : "continue_retry_test: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
