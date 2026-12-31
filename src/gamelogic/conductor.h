// conductor.h — Conductor / Conductor2 judge modes (gameMode 2/3).
// Ported from BLOCK_F_SCORE.md:
//   ConductDoorFunc       0x1e5f5c — per-station door/announce sequence
//   CheckConductorRunDoor 0x1e6334 — door-side judging (Cat 0xE + bonus 0x22)
//   CheckDoorClose        0x1e619c — 300-frame door-close window
//   MakeAnnouceQuestion   0x1e5b58 — station-name quiz (Cat 0xD + 0x1D/1E/1F)
//   stageInfoResult              — per-station result history builder
// plus BLOCK_H_WINLOSE.md H3 (judgeStopLine returns 1 — the conductor train
// is autorun, no stop judgment) and BLOCK_D_DEPARTURE.md D1 (departure
// modes 8/9; Conductor2 = gameMode 3 clears an extra GameConditionBk bit).
//
// Door-side data note: the schedule field at +0x24 (extracted as 16-bit
// `doorSide`) holds only 0/1 across every recovered diagram of all four
// lines, NOT the 0x40000000/0x8 masks quoted in BLOCK_F. The clean-room
// models it as: doorSide != 0 → platform-side door operation required at
// the stop (left switches), 0 → no door judgment.
//
// The conductor mode autonomously runs the train; the player's only judged
// inputs are the door switches (WrongDoorSide, 0xE) and the station-name
// quiz (AnnounceFail, 0xD). Conductor2 (gameMode 3) judges identically —
// its only difference is the departure bit-clear (BLOCK_D).

#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "scoring.h"

namespace dgf {

// Per-station conductor judging state (ConductDoorFunc's per-station window).
struct ConductorStationState {
    // Door phase
    int  doorFrameCnt = 0;    // frames since the stop-line judgment
    int  doorChk = 0;         // 0 = unanswered, 1 = wrong, 2 = correct
    bool doorClosed = false;  // window finished (judged or timed out)
    // Announcement quiz phase
    int  quizAttempts = 0;    // anscnt: retries used (0..2) — CorrectGrade idx
    bool quizDone = false;
    char quizOptions[8][28] = {};  // 8 candidate station names (up to 27 chars)
    int  quizKeys[8] = {};         // per-option station KEY (V6 voice lookup
                                   // for the wrong-answer spoken reply)
    int  quizOptionCount = 8;      // options presented this stop
    int  quizSelected = 0;         // 1..8 option the player pressed (0 = none)
    int  quizCorrectIndex = 1;     // 1..8 option carrying the right name
    // stageInfoResult bookkeeping (per-station slot accumulators)
    int  chainTotal = 0;      // +0xFC  station-chain bonus total
    int  bonusRaw = 0;        // +0x180 raw bonus score
    int  bonusSubtotal = 0;   // +0x204 computed bonus subtotal
    int  mannerSum = 0;       // +0x288 summed manner penalties
};

// 300-frame door-operation window (0x12C, CheckConductorRunDoor timeout).
static constexpr int kConductorDoorTimeoutFrames = 300;
// MakeAnnouceQuestion (0x1e5b58) — the 8-option station-name quiz.
// Option 1 carries the correct next-station name; options 2..8 are distinct
// decoys drawn (without replacement) from the line's station catalog so the
// player faces a real name list. The judging contract is unchanged: a press
// of option 1 = correct (answerConductorQuiz), option k>1 = AnnounceFail.
// Deterministic per stop — same line + catalog + correct index always yield
inline void buildAnnounceQuiz(ConductorStationState& st,
                              const char* const* catalog, int catalogSize,
                              int correctIdx, int salt = 0) {
    st.quizSelected = 0;
    st.quizOptionCount = 8;
    if (!catalog || catalogSize <= 0) {
        for (int k = 0; k < 8; ++k) {
            std::snprintf(st.quizOptions[k], sizeof(st.quizOptions[k]),
                          "ST%02d", k + 1);
        }
        return;
    }
    auto put = [&](int slot, int idx) {
        if (idx < 0 || idx >= catalogSize || !catalog[idx]) {
            std::snprintf(st.quizOptions[slot], sizeof(st.quizOptions[slot]),
                          "ST?");
        } else {
            std::snprintf(st.quizOptions[slot], sizeof(st.quizOptions[slot]),
                          "%s", catalog[idx]);
        }
    };
    put(0, (correctIdx >= 0 && correctIdx < catalogSize) ? correctIdx : 0);
    st.quizKeys[0] = (correctIdx >= 0 && correctIdx < catalogSize)
                         ? correctIdx : 0;
    // Decoys: neighbor (+1, +5, +9, ...) wrapping; skip anything already
    // chosen so all eight names are distinct even on small catalogs.
    // Decoys: sampled like the original's MakeAnnouceQuestion
    // (getRand(lineMax) with the collision check, Ghidra 0x1e5b58) —
    // a salt-seeded LCG over the catalog so the SAME stop + salt
    // reproduces the same set (byte-identical runs for a fixed salt)
    // while different salts scatter the decoys, matching the original's
    // random sampling instead of the fixed neighbor wrap.
    int chosen[8] = {correctIdx};
    int used = 1;
    unsigned rng = static_cast<unsigned>(salt) * 1103515245u + 12345u;
    for (int k = 1; k < 8; ++k) {
        int idx;
        bool dup;
        do {
            rng = rng * 1103515245u + 12345u;
            idx = static_cast<int>((rng >> 16) %
                                   static_cast<unsigned>(catalogSize));
            dup = false;
            for (int c = 0; c < used; ++c) {
                if (chosen[c] == idx) { dup = true; break; }
            }
        } while (dup);
        chosen[used++] = idx;
        put(k, idx);
        st.quizKeys[k] = idx;
    }
    // G13: shuffle the option placement so the correct answer isn't fixed
    // at option 1 — a rotation seeded by the station key AND a caller salt
    // (per-run in the playable slice, so the same stop yields a DIFFERENT
    // correct button across runs, matching MakeAnnouceQuestion's random
    // placement without breaking byte-identical runs for the same salt);
    // the run layer judges by the NAME pressed (quizCorrectIndex). The
    // keys rotate WITH the names so the wrong-answer voice stays correct.
    st.quizCorrectIndex = 1;
    const int rot = ((correctIdx >= 0 ? correctIdx : 0) + salt) % 8;
    if (rot != 0) {
        char tmp[8][28];
        int  tmpk[8];
        for (int k = 0; k < 8; ++k) {
            std::memcpy(tmp[(k + rot) % 8], st.quizOptions[k], 28);
            tmpk[(k + rot) % 8] = st.quizKeys[k];
        }
        for (int k = 0; k < 8; ++k) {
            std::memcpy(st.quizOptions[k], tmp[k], 28);
            st.quizKeys[k] = tmpk[k];
        }
        st.quizCorrectIndex = rot % 8 + 1;   // option 0 → rotated slot
    }
}

// CorrectGrade = {0x1F, 0x1E, 0x1D} at 0x42C2C8, indexed by attempt count:
// first correct 10 pts, second 25, third 25 (BLOCK_F scoring table).
static constexpr int kConductorCorrectGrade[3] = {0x1F, 0x1E, 0x1D};

// ── Entry at the stop-line judgment (arrival) ──
// doorSide from the diagram's schedule row (+0x24): 1 = doors required,
// 0 = pass-through/no door operation.
// ConductDoorFunc(-1) (0x1e5f7c): the mode seeds from score_status+0xC0 (the
// StopLine penalty accumulator) — a non-zero accumulator jumps the door
// interaction straight to mode 3 (the wide-view transition): no door window,
// no bonus, no penalty. The window only opens on a clean stop.
inline void beginConductorStation(ConductorStationState& st, int doorSide,
                                  int stopLinePenaltyAccum = 0) {
    st = ConductorStationState{};
    st.doorClosed = (doorSide == 0) || (stopLinePenaltyAccum != 0);
    if (st.doorClosed && stopLinePenaltyAccum != 0) st.quizDone = true;  // mode 3 skips the quiz too
}

// ── Per-frame tick during the station window ──
// Expiry fires the wrong-door/timeout penalty (DoorChk = 0, Cat 0xE sev 0)
// and, if the announcement quiz is still open, the announcement failure
// (Cat 0xD sev 0, "CondDist < 0" — the window ran out).
// Returns true once the window is closed.
inline bool tickConductorStation(ConductorStationState& st, ScoreStatus& score,
                                 int gameMode, int profile) {
    if (st.doorClosed) return true;
    ++st.doorFrameCnt;
    if (st.doorFrameCnt < kConductorDoorTimeoutFrames) return false;
    st.doorClosed = true;
    // CheckDoorClose 0x1e619c tail (0x1e62a0..0x1e62a4): the 300-frame
    // timeout overwrites DoorChk = 0 and falls into subLifePoint(0xe, 0)
    // UNCONDITIONALLY — a wrong press earlier in the window does not waive it.
    subLifePoint(score, static_cast<int>(PenaltyCat::WrongDoorSide), 0,
                 gameMode, profile);
    if (!st.quizDone) {
        st.quizDone = true;  // quiz failed by silence
        subLifePoint(score, static_cast<int>(PenaltyCat::AnnounceFail), 0,
                     gameMode, profile);
    }
    return true;
}

// ── Door switch input (CheckConductorRunDoor / CheckDoorClose compare path) ──
// CheckDoorClose 0x1e619c: ANY switch press resolves the window in the same
// frame — the correct side (doorSide_24 match) sets DoorChk = 2 and pays
// bonus 0x22; the wrong side sets DoorChk = 1 and falls into
// subLifePoint(0xe, 0); BOTH then move the state to mode 1 (the window is
// over — no correction press follows). The window only ever opens with
// doorSide == 1 (the pass-through doorSide 0 never opens it), so the left
// switch is the correct one.
inline void conductDoorPress(ConductorStationState& st, ScoreStatus& score,
                             int gameMode, int profile, bool leftDoor,
                             bool rightDoor) {
    if (st.doorClosed) return;
    if (leftDoor) {
        st.doorClosed = true;
        if (st.doorChk != 2) {
            st.doorChk = 2;
            setBonusScore(score, 0x22, profile);
        }
    } else if (rightDoor) {
        st.doorChk = 1;
        subLifePoint(score, static_cast<int>(PenaltyCat::WrongDoorSide), 0,
                     gameMode, profile);
        st.doorClosed = true;   // mode 1: the window is over
    }
}

// ── Station-name quiz answer (MakeAnnouceQuestion) ──
// Correct: bonus CorrectGrade[attempts] (10/25/25 pts). Wrong: the question is
// re-displayed with the attempt counter capped at 2 (0x1e5d4c..) — the ORIG
// NEVER penalizes a wrong answer; the only cat 0xD deduction is the
// CondDist < 0 expiry (handled by the window timeout above).
// Returns true when the quiz is settled (correct or exhausted), false when it
// may be answered again.
inline bool answerConductorQuiz(ConductorStationState& st, ScoreStatus& score,
                                int gameMode, int profile, bool correct) {
    (void)gameMode; (void)profile;
    if (st.quizDone) return true;
    if (correct) {
        st.quizDone = true;
        setBonusScore(score, kConductorCorrectGrade[st.quizAttempts], profile);
        return true;
    }
    if (st.quizAttempts >= 2) return true;   // the question keeps re-displaying; no penalty
    ++st.quizAttempts;
    return false;
}

// ── stageInfoResult (conductor per-station result bookkeeping, lite) ──
// The original persists four parallel per-station histories (chain total
// +0xFC, raw bonus +0x180, bonus subtotal +0x204, manner sums +0x288) and
// advances the station slot via getStopStationNo. The run slice keeps the
// same four accumulators on the per-station state; call when the station
// sequence completes (tick window closed).
inline void recordConductorStationResult(ConductorStationState& st, int life) {
    (void)life;
    st.chainTotal += st.bonusSubtotal;   // chain bonus accrues the subtotal
    st.bonusRaw += st.bonusSubtotal;
    st.mannerSum += 0;                   // manner penalties tracked in score
    st.bonusSubtotal = 0;                // slot consumed
}

}  // namespace dgf
