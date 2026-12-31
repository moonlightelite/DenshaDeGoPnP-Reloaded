// lecture.h — Lecture display check and tutorial hints (clean-room reimplementation of BLOCK_I_TUTORIAL.md).
// Spec: BLOCK_I_TUTORIAL.md, UNRESOLVED_ITEMS.md items 2-3.
//
// This is NEW code written against the RE spec, not decompiled C.
//
// Resolved by direct disassembly of the target binary (dgf, ARM ELF):
// - LectDispCheck at 0x1c73c8 (592 bytes, Thumb) — threshold constants confirmed
// - getJudgeStopLineDist at 0x1c6234 (42 bytes, Thumb) — table lookup formula confirmed
// - NaviDistTbl at 0x425b78 (20 bytes) — 5 float32 values confirmed
// - SpeedStandardLect spdlecttbl at 0x4295d0 (16 bytes) — 4 int32 values confirmed

#pragma once
#include "core_types.h"
#include "scoring.h"
#include "lect_dat.h"        // kLectDat (the record fields the open reads)
#include <cmath>

// The word-menu open seams (the native_ports.h definitions). The fwd decls
// break the include cycle: the native_ports.h is parsed inside this header's
// dependents BEFORE the lecture fns below exist, and the native_ports.h's
// own checkPause/checkSpeedOverLect bodies call THIS header's fns — the
// game_loop TU order (lecture.h at :1725, after the GameState) is what the
// original layout relies on. Signatures match the definitions exactly.
namespace dgf {
inline void entryWM_drawF(void*, void*, void*, void*, void*, void*, void*);
inline void entryWM_XYZ(int, int, int);
inline void entryWM_wordPos(int, int);
inline void entryWM_wordSize(int, int, int, int);
inline void entryWM_linkWkSet(int, int);
inline void entryWordMenuOnce(char*);
}  // namespace dgf

namespace dgf {

// ── NaviDistTbl (0x425b78, 5 × float32) ──
// Distance thresholds for lecture navigation hints (_lect_naviXXXm).
// Resolved from binary: 100.0, 200.0, 300.0, 400.0, 500.0
static constexpr float kNaviDistTbl[5] = {
    100.0f,  // _lect_navi100m (hint at 100m)
    200.0f,  // _lect_navi200m (hint at 200m)
    300.0f,  // _lect_navi300m (hint at 300m)
    400.0f,  // _lect_navi400m (hint at 400m)
    500.0f,  // _lect_navi500m (hint at 500m)
};

// ── SpeedStandardLect spdlecttbl (0x4295d0, 4 × int32) ──
// Per-diagram-type speed standard lecture thresholds.
// Resolved from binary: 0x8a, 0x8c, 0x89, 0x8c = 138, 140, 137, 140
static constexpr int kSpeedStandardLect[4] = {
    138,  // diagram type 0 (Yamanote)
    140,  // diagram type 1 (Chuo)
    137,  // diagram type 2 (Osaka)
    140,  // diagram type 3 (Tokaido)
};

// ── LectDispCheck threshold constants (resolved from binary) ──
// All confirmed by direct disassembly of LectDispCheck at 0x1c73c8.
struct LectDispThresholds {
    float hintApproachDist;     // 0x53: 250.0 (struct +0x14)
    float speedApproachStation; // 0x58: 180.0 (struct +0x1c)
    float speedApproachSub;     // 0x58 sub: 80.0
    float closerApproach;       // 0x5a: 45.0  (struct +0x24)
    float approachDistHint;     // 0x1f: 1775.0 (struct +0x38)
    float diagramApproachHint;  // 0x1c: 1145.0 (struct +0x2c)
    float stopDistDoorOpen;     // 0x5e: 100.0 (struct +0x8)
    float finalStopDistHint;    // 0x57: 400.0 (struct +0xc)
    float stillTooFar;          // 0x61: 402.0 (struct +0x4, via +2.0)
};

static constexpr LectDispThresholds kLectDispThresholds = {
    250.0f,   // 0x53 approach-distance hint
    180.0f,   // 0x58 speed-approaching-station
    80.0f,    // 0x58 speed sub-condition
    45.0f,    // 0x5a closer-approach (supersedes 0x58)
    1775.0f,  // 0x1f approach-distance hint
    1145.0f,  // 0x1c diagram-specific approach hint
    100.0f,   // 0x5e stop-distance, door-open variant
    400.0f,   // 0x57 final stop-distance hint
    402.0f,   // 0x61 "still too far to stop" (400.0 + 2.0)
};

// LectDispFlg is now defined in core_types.h (before LectureState)

// ── getJudgeStopLineDist (0x1c6234, 42 bytes, Thumb) ──
// Re-verified by direct capstone disassembly (2026-08-06). The previous
// version of this comment/function (committed by an unknown process between
// agent turns, see UNRESOLVED_ITEMS.md §7) was WRONG: it claimed a caller-
// supplied `trnAllWeight` parameter and computed 0x1dc as 460. Actual
// disassembly:
//
//   push {r4, lr}
//   mov.w r4, #0x1dc        ; r4 = 476  (HARDCODED constant, not a parameter;
//                            ; 0x1dc = 476 decimal, NOT 460 as previously claimed)
//   bl 0x1c3e1c              ; r0 = some state-struct pointer (callee unresolved)
//   movw r3, #0x5f60
//   ldr r1, [r0, #0x20]      ; field A
//   movt r3, #0x42           ; r3 = 0x00425f60 (table base — matches judgeTbl symbol)
//   ldr r2, [r0, #0x14]      ; field B
//   mul r1, r4, r1           ; r1 = 476 * fieldA
//   add.w r2, r2, r2, lsl #1 ; r2 = r2 * 3
//   add.w r2, r1, r2, lsl #3 ; r2 = r1 + (r2*3)*8 = 476*fieldA + 24*fieldB
//   add r3, r2
//   vldr s0, [r3]
//   pop {r4, pc}
//
// Formula: judgeTbl[476 * fieldA + 24 * fieldB], where fieldA/fieldB come
// from offsets +0x20/+0x14 of the struct returned by getDiaStatus() (0x1c3e1c
// = dia_status, VA 0x6d3630) — NOT from parameters this function receives
// directly. RESOLVED 2026-10-27 (Ghidra + Binary Ninja of every judge reader):
// fieldA (+0x20, VA 0x6d3650) is the ENJOY-MODE flag (1 = Enjoy, 0 = Normal;
// the judgeTbl row) and fieldB (+0x14, VA 0x6d3644) the diagram difficulty tier
// (0..4). The host reads it as stopLineTier(judgeProfile(diaStatus20), tier).outer
// (scoring.h / judge_tbl.h); this raw-table helper is kept for its callers.
inline float getJudgeStopLineDist(const float* judgeTbl, int fieldA, int fieldB) {
    if (!judgeTbl) return 0.0f;
    int offset = 476 * fieldA + 24 * fieldB;
    return judgeTbl[offset];
}

// ── LectDispCheck (0x1c73c8, 592 bytes, Thumb) ──
// Compares distance-to-next-station (DistNext) against threshold constants
// and sets "already shown" flags in LectDispFlg.
//
// Parameters:
//   distNext: distance to next station (m), sourced from AreaRouteBinding
//   speed: current train speed (km/h)
//   speedStandard: per-diagram speed standard (from spdlecttbl)
//   lectureId: current lecture hint ID (0x53, 0x58, 0x5a, 0x1f, 0x1c, 0x5e, 0x57, 0x61)
//   flg: LectDispFlg flag array (64 bytes)
//   gameMode: current game mode (1 = lecture)
//
// Returns true if a new hint was shown (flag was set), false if already shown or not applicable.
inline bool lectDispCheck(float distNext, float speed, float speedStandard,
                          int lectureId, LectDispFlg& flg, int gameMode) {
    if (gameMode != static_cast<int>(GameMode::Lecture)) return false;

    bool shown = false;

    // 0x53: approach-distance hint (250m)
    if (lectureId == 0x53 && !flg.shown(0x53)) {
        if (distNext < kLectDispThresholds.hintApproachDist) {
            flg.setShown(0x53);
            shown = true;
        }
    }

    // 0x58: speed-approaching-station (180m, speed < 80 km/h sub-condition)
    if (lectureId == 0x58 && !flg.shown(0x58)) {
        if (distNext < kLectDispThresholds.speedApproachStation) {
            if (speed < kLectDispThresholds.speedApproachSub) {
                flg.setShown(0x58);
                shown = true;
            }
        }
    }

    // 0x5a: closer-approach (45m, supersedes 0x58)
    if (lectureId == 0x5a && !flg.shown(0x5a)) {
        if (distNext < kLectDispThresholds.closerApproach) {
            flg.setShown(0x5a);
            shown = true;
        }
    }

    // 0x1f: approach-distance hint (1775m)
    if (lectureId == 0x1f && !flg.shown(0x1f)) {
        if (distNext < kLectDispThresholds.approachDistHint) {
            flg.setShown(0x1f);
            shown = true;
        }
    }

    // 0x1c: diagram-specific approach hint (1145m)
    if (lectureId == 0x1c && !flg.shown(0x1c)) {
        if (distNext < kLectDispThresholds.diagramApproachHint) {
            flg.setShown(0x1c);
            shown = true;
        }
    }

    // 0x5e: stop-distance, door-open variant (100m)
    if (lectureId == 0x5e && !flg.shown(0x5e)) {
        if (distNext < kLectDispThresholds.stopDistDoorOpen) {
            flg.setShown(0x5e);
            shown = true;
        }
    }

    // 0x57: final stop-distance hint (400m)
    if (lectureId == 0x57 && !flg.shown(0x57)) {
        if (distNext < kLectDispThresholds.finalStopDistHint) {
            flg.setShown(0x57);
            shown = true;
        }
    }

    // 0x61: "still too far to stop" (402m = 400m + 2.0m)
    if (lectureId == 0x61 && !flg.shown(0x61)) {
        if (distNext < kLectDispThresholds.stillTooFar) {
            flg.setShown(0x61);
            shown = true;
        }
    }

    return shown;
}

// ── InitLectDispCheck (0x1c72e4, 46 bytes, Thumb) ──
// Zeros the 64-byte LectDispFlg flag array. Called at lecture start.
inline void initLectDispCheck(LectDispFlg& flg) {
    flg.reset();
}

// ── entryRunStartLect (BLOCK_I_TUTORIAL.md) ──
// Called when a lecture run starts. Sets LectureMode to Displaying, fires
// lecture 0x15, and freezes GameConditionBk (PAUSE bit) for modal lectures.
inline void entryRunStartLect(LectureState& lect, GameState& state, GameMode gameMode, float speed) {
    if (gameMode != GameMode::Lecture) return;
    if (lect.entryRunStartFired) return;  // only fire once per lecture
    if (speed <= 0.0f) return;            // only fires when speed > 0
    lect.entryRunStartFired = true;
    lect.mode = LectureMode::Displaying;
    lect.lectureId = 0x15;
    lect.lectureType = LectureType::Modal;
    lect.dispCount = 0;
    lect.dispMaxCount = kLecturePcmTimeoutFrames;  // 3000 frames (50s)
    state.gameConditionBk |= GameCond::PAUSE;      // freeze gameplay
    initLectDispCheck(lect.dispFlags);
}

// ── stopTrainLectCheck10m (BLOCK_I_TUTORIAL.md) ──
// Checks if the train is within 10m of the stop point during a lecture.
// If so, triggers the stop-approach hint (lecture ID 0x5f).
inline void stopTrainLectCheck10m(LectureState& lect, GameState& state, GameMode gameMode, float distStop, float speed) {
    if (gameMode != GameMode::Lecture) return;
    if (lect.mode == LectureMode::Inactive) return;
    if (distStop < 10.0f && !lect.stopApproach10mShown) {
        lect.stopApproach10mShown = true;
        lectDispCheck(distStop, speed, kSpeedStandardLect[0],
                      0x5f, lect.dispFlags, static_cast<int>(gameMode));
    }
}

// ── procLecture (BLOCK_I_TUTORIAL.md §3) ──
// Processes the lecture state machine: Displaying → WaitingPcm → Closing → Inactive.
// pcmDone: true if the PCM announcement has finished playing.
// wordMenuClosed: true if the word menu has been closed by the player.
// On entering Closing, clears the PAUSE freeze bit (cancelLecture behavior).
//
// (2026-10-14, the chibi round) The Displaying entry arms the word-menu
// bubble exactly once, transcribing the ORIG procLecture (0x1c70ec) state-1
// sequence: entryWM_drawF(slot0 = _lect_basewindow when the record carries
// text, slot3 = the record's word_menu_cb) + entryWM_XYZ(word_x, word_y,
// 0x1e) + entryWM_wordPos(text_pos) + entryWM_wordSize(0x1000,0x1000,0x16,
// 0x1a) + entryWM_linkWkSet(0, record) + entryWordMenuOnce(text). The ORIG
// then moves to its state 2 (the PCM wait) — the port's Displaying counter
// covers that wait (the same ORIG counter DAT_006d42c0), so the open is the
// one-shot and the counter keeps running. The text body itself is the ORIG
// .data string at rec+0x2c (the extracted kLectDat keeps the raw pointer;
// the clean-room cannot deref it) — the message passed to the engine is
// empty, which the ORIG law gates the slot0 arm on via local_118[0]: the
// port arms from rec[11] != 0 (the +0x2c pointer present) instead, and the
// glyph rendering stays unbound (entryKanji unported — the documented gap;
// the bubble + chibi draw, the typed text is the follow-up).
inline void procLecture(LectureState& lect, GameState& state, bool pcmDone, bool wordMenuClosed) {
    if (lect.mode == LectureMode::Inactive) return;
    switch (lect.mode) {
        case LectureMode::Displaying:
            if (!lect.wordMenuOpened) {
                lect.wordMenuOpened = true;
                const int32_t* rec =
                    &kLectDat[lect.lectureId * 20];  // the current record
                // entryWM_drawF(_lect_basewindow, 0, 0, draw_cb, 0,0,0) —
                // the slot0 = the basewindow iff the record carries text
                // (the ORIG's local_118[0] != '\0' gate, resolved through
                // the +0x2c pointer presence). The mirror value = the
                // ORIG's slot0 function address (0x1c9cf5) — the bind's
                // adapter dispatches on its presence, not the pointer.
                const bool hasText = rec[11] != 0;
                entryWM_drawF(
                    hasText ? reinterpret_cast<void*>(0x1c9cf5) : nullptr,
                    nullptr, nullptr,
                    reinterpret_cast<void*>(
                        static_cast<uintptr_t>(rec[12])),
                    nullptr, nullptr, nullptr);
                entryWM_XYZ(rec[4], rec[5], 0x1e);
                entryWM_wordPos(rec[6], rec[7]);
                entryWM_wordSize(0x1000, 0x1000, 0x16, 0x1a);
                entryWM_linkWkSet(0, lect.lectureId);
                entryWordMenuOnce(const_cast<char*>(""));
            }
            lect.dispCount++;
            if (lect.dispCount >= lect.dispMaxCount) {
                lect.mode = LectureMode::WaitingPcm;
                lect.dispCount = 0;
            }
            break;
        case LectureMode::WaitingPcm:
            if (pcmDone || wordMenuClosed) {
                lect.mode = LectureMode::Closing;
                lect.dispCount = 0;
                // cancelLecture: unfreeze gameplay when leaving the word menu
                state.gameConditionBk &= ~GameCond::PAUSE;
            } else {
                lect.dispCount++;
                if (lect.dispCount >= kLecturePcmTimeoutFrames) {
                    lect.mode = LectureMode::Closing;
                    lect.dispCount = 0;
                    state.gameConditionBk &= ~GameCond::PAUSE;
                }
            }
            break;
        case LectureMode::Closing:
            if (wordMenuClosed) {
                lect.mode = LectureMode::Inactive;
                lect.dispCount = 0;
                // Once per run: do not re-arm the run-start lecture. Re-arming
                // froze the tutorial (speed>0 -> entryRunStartLect sets PAUSE ->
                // 3000-frame display -> close -> re-fire forever).
            }
            break;
        default:
            break;
    }
}

// ── entryLecture (BLOCK_I_TUTORIAL.md) ──
// Starts a lecture: sets Displaying mode, stores the lecture ID and type,
// and freezes GameConditionBk for modal lectures.
inline void entryLecture(LectureState& lect, GameState& state, int lectureId, LectureType type) {
    lect.mode = LectureMode::Displaying;
    lect.lectureId = lectureId;
    lect.lectureType = type;
    lect.dispCount = 0;
    lect.dispMaxCount = kLecturePcmTimeoutFrames;
    lect.entryRunStartFired = false;
    lect.stopApproach10mShown = false;
    initLectDispCheck(lect.dispFlags);
    if (type == LectureType::Modal) {
        state.gameConditionBk |= GameCond::PAUSE;  // freeze gameplay for modal lecture
    }
}

// ── endRunLecture (BLOCK_I_TUTORIAL.md) ──
// Called when a lecture run ends. Resets the lecture state.
// Fires lecture 0x68 only when stoplectType != 0.
inline void endRunLecture(LectureState& lect, GameState& state, GameMode gameMode, int clearFlag) {
    if (lect.stoplectType != 0) {
        lect.lectureId = 0x68;
    }
    lect.mode = LectureMode::Inactive;
    lect.dispCount = 0;
    lect.entryRunStartFired = false;
    lect.stopApproach10mShown = false;
    state.gameConditionBk &= ~GameCond::PAUSE;  // unfreeze gameplay
    if (clearFlag) {
        initLectDispCheck(lect.dispFlags);
    }
}

// 0x1c70b5 checkLectureMode() — returns DAT_006d42bc, the lecture-mode gate
// (LectureState.mode in the clean-room port).
inline LectureMode checkLectureMode(const LectureState& lect) {
    return lect.mode;
}

// 0x1c6fd5 getLectMan() — returns &lectman, the lecture-manager struct.
inline LectureState* getLectMan(LectureState& lect) {
    return &lect;
}

// 0x1c6ff5 initLecture() — zeroes the lecture data records (lectdat array
// up to _lect_naviin_sub()::rsp) and resets display counters.
inline void initLecture(LectureState& lect) {
    lect = LectureState{};
}




// ── EndRunLecture chain (BLOCK_I_TUTORIAL.md §5.5/§8, endMap mainFunc 4) ──
// The tutorial end-of-run sequence, transcribed from the doc's five cases:
//   case 0: StopTimeCtl (freeze game time) + entryLecture(0x67) if
//           stoplectType == 2
//   case 1: entryLecture(0x68) if stoplectType != 0
//   case 2: BgmPlay(0x8b7) + fadeout_seKankyo + inSpSign(0); WAITS for the
//           Enter key (menu key bit 0x1a) or 60 frames, then case 3
//   case 3: entryLecture(0x6e) (end-run lecture 2)
//   case 4: outSpSign + setEndMapMode(0) + setMainMapMode(8) (fadeOut; the
//           menu system takes over)
// The clean-room port keeps the five cases as a state machine; the BGM/SE
// side effects go through the sound layer's symbolic calls, the fade-out
// hands control to the menu flow (endMapMode 0 = result screen path).
inline void entryEndRunLecture(EndRunLectState& st) {
    st = EndRunLectState{};
    st.step = EndRunLectStep::StopCtl;
}

// One frame. `enterPressed` = the platform's menu-key bit 0x1a. Returns true
// while the chain is still active; false when the chain finished (the caller
// then shows the result/grade screen — shortReplayMapFunc path).
inline bool stepEndRunLecture(EndRunLectState& st, LectureState& lect,
                              GameState& state, int stoplectType,
                              bool enterPressed) {
    switch (st.step) {
        case EndRunLectStep::StopCtl:
            // StopTimeCtl freeze; case-0 lecture only for stoplectType 2.
            state.timecnt = 0;   // StopTimeCtl: game clock frozen at 0
            if (stoplectType == 2) entryLecture(lect, state, 0x67, LectureType::Modal);
            st.step = EndRunLectStep::RunEnd;
            return true;
        case EndRunLectStep::RunEnd:
            if (stoplectType != 0) entryLecture(lect, state, 0x68, LectureType::Modal);
            st.step = EndRunLectStep::WaitEnter;
            st.frame = 0;
            return true;
        case EndRunLectStep::WaitEnter:
            st.frame++;
            if (enterPressed || st.frame > 60) {
                st.step = EndRunLectStep::EndLect2;
                st.frame = 0;
            }
            return true;
        case EndRunLectStep::EndLect2:
            entryLecture(lect, state, 0x6e, LectureType::Modal);
            st.step = EndRunLectStep::FadeOut;
            return true;
        case EndRunLectStep::FadeOut:
            // outSpSign + endMapMode 0 + fade to the menu system.
            state.gameConditionBk &= ~GameCond::PAUSE;
            st.step = EndRunLectStep::Inactive;
            return false;
        case EndRunLectStep::Inactive:
            return false;
    }
    return false;
}

// ── G11: full-screen lecture text (intro pages) ──
// The original's Lecture 1 opens as full-screen text pages before the
// tutorial run (controls + judging); BLOCK_I_TUTORIAL.md §11 (live
// completion) shows pages advance with controller X or Z (procLecture
// reads denkeyF[variant]+0x34, mask 0x60) after a 30-frame min-display
// gate — NOT Enter. Three deterministic pages carry the same content
// shape; the exact per-record page count is not recoverable (lectdat is
// not shipped), so the page set stays approximate while the advance
// contract is behavior-locked. The run-end lecture-2 chain is already
// modeled in EndRunLectState.
static constexpr int kLectureIntroPages = 3;
static constexpr int kLectureIntroMinFrames = 30;  // BLOCK_I: 30-frame gate
inline const char* const* lectureIntroPage(int page, int& lineCount) {
    static const char* const kPage0[] = {
        "LECTURE 1 - CONTROLS",
        "NOTCH 1-5 : ACCELERATE      [  ] : BRAKE",
        "P0 / N    : NEUTRAL          \\  : EMERGENCY BRAKE",
        "ENTER     : PAUSE / CONFIRM",
        "",
        "PRESS X TO CONTINUE",
    };
    static const char* const kPage1[] = {
        "LECTURE 1 - JUDGING",
        "STOP WITHIN THE STOP MARKER   : BONUS",
        "OVER THE MARKER / EARLY STOP  : PENALTY",
        "SPEED LIMITS / SIGNALS        : ATS + SCORE",
        "DEPARTURE BELL: DOORS CLOSE, THEN GO",
        "",
        "PRESS X TO CONTINUE",
    };
    static const char* const kPage2[] = {
        "LECTURE 1 - HUD",
        "SPEEDOMETER + DIST TO STOP ARE LIVE",
        "G METER SHOWS JERK / G-SENSOR",
        "DENCON LAMPS: POWER, CAUTION, NOTCH, BRAKE",
        "",
        "PRESS X TO START",
    };
    switch (page) {
        case 0: lineCount = 6; return kPage0;
        case 1: lineCount = 7; return kPage1;
        default: lineCount = 6; return kPage2;
    }
}

// One frame of the intro walk: the page counts frames in introFrames and
// accepts an advance only after the BLOCK_I 30-frame min-display gate;
// the last page closes the screens and lets the departure sequence run.
inline bool stepLectureIntro(LectureState& lect, bool advance,
                             int pageCount = 0) {
    if (!lect.introActive) return false;
    ++lect.introFrames;
    const int total = (pageCount > 0) ? pageCount : kLectureIntroPages;
    if (advance && lect.introFrames >= kLectureIntroMinFrames) {
        if (++lect.introPage >= total) {
            lect.introActive = false;
            lect.dispCount = 0;
        }
        lect.introFrames = 0;
    }
    return lect.introActive;
}

}  // namespace dgf
