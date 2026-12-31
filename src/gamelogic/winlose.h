// winlose.h — Win/lose conditions and pause system (clean-room reimplementation of Block H).
// Spec: BLOCK_H_WINLOSE.md, spec/structs/dgf_state_structs.h.
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "core_types.h"
#include "scoring.h"
#include <cstdint>

namespace dgf {

// ── Game-over detection (BLOCK_H_WINLOSE.md H1) ──
// GameConditionBk bit 0x200 (GAME_OVER) triggers game-over flow.
// gmOverCheck sets bit 0x204 (GAME_OVER | EMERGENCY_BRAKE) together.
// The suppression mask 0x7C2 (bits 1,6,7,8,9,10) prevents gmOverCheck from triggering
// if any of those bits are set.

// gmOverCheck — checks if game-over condition is met
inline bool gmOverCheck(const GameState& state) {
    // If any suppression bits are set, don't trigger game-over.
    // Uses the active GameCondition (this frame's committed copy), not the
    // write-buffer GameConditionBk, per spec.
    if (state.gameCondition & GameCond::GMOVER_SUPPRESS) return false;
    // Game-over when life <= 0
    if (state.score.life <= 0) return true;
    return false;
}

// ── Game-over flow (gameOverMapFunc, mainFunc[6]) ──
// Init: gmOverInit (sprites, screen tone, StopTimeCtl, initItem)
// Per-frame: gmOverFuncMain (continue/menu animation, cursor, screen tone fade)
struct GameOverState {
    int gmOverFlg = 0;     // 0→1 (init fade)→2 (transition)
    int continueSel = 0;    // continue selection (0=Yes, 1=No)
    int toneFrm = 0;        // tone fade frame counter
    int contFrmCounter = 0; // continue frame counter
};

inline void initGameOver(GameOverState& gos, GameState& state) {
    gos.gmOverFlg = 0;
    gos.continueSel = 0;
    gos.toneFrm = 0;
    gos.contFrmCounter = 0;
    // StopTimeCtl: freeze game time
    // initItem: initialize item system
    state.gameConditionBk |= GameCond::GAME_OVER;
}

// ── gmOverFlg state machine (0→1→2), GameTask 0x1e718c (Ghidra and Binary Ninja read) ──
// State 0: normal play. When GAME_OVER (bit9) is seen: gmOverFlg=1 (PcmChangeVolume lowers the PCM volume: sound layer).
// State 1: in the SAME GameTask frame: replay mode (gameMode == 4) waits for _RunMove == 0.0 and fades out through
// the end-map mode; every other mode calls setMainMapMode(6) at once (label 0x1e749e: `setMainMapMode(6);
// gmOverFlg = 2`). There is NO wait for the standstill here: the game-over overlay (graphics/gm_over.h, goFuncIn
// 0x1e6a7c) waits for _RunMove == 0.0 and then 0x78 frames itself, while the emergency brake (gmOverCheck sets
// GameCondition bits 0x204) stops the running scene. (An earlier version of this function waited for speed == 0
// before switching modes; that reading came from a doc line, it is not in the decompile.)
// State 2: the overlay is active; normal dispatch continues from here.
// GameTask re-arms the machine every frame in which bit 9 is clear (LAB_001e7310: gmOverFlg = 0).
// setMainMapMode is passed in as a callback so this stays decoupled from
// GameLoop's own class (mirrors how departure.h's stepDeparture is driven).
template <typename SetMainMapModeFn>
inline void stepGmOverFlg(GameOverState& gos, GameState& state, SetMainMapModeFn&& setMainMapMode) {
    if (!(state.gameCondition & GameCond::GAME_OVER)) {
        gos.gmOverFlg = 0;   // GameTask 0x1e7310: bit 9 clear -> re-arm
        return;
    }
    if (gos.gmOverFlg == 0) {
        gos.gmOverFlg = 1;
        // lower PCM volume (PcmChangeVolume 0x5a frames): sound-layer concern, not owned here.
    }
    if (gos.gmOverFlg == 1) {
        if (state.gameMode == GameMode::Replay) {
            if (state.train.runMove != 0.0f) return;  // wait for RunMove==0.0
            state.endmode = 0;
            setMainMapMode(static_cast<int>(MainMapMode::FadeOutWait));  // mode 8
        } else {
            setMainMapMode(static_cast<int>(MainMapMode::GameOver));  // mode 6: gameOverMapFunc(-1) = gmOverInit
        }
        gos.gmOverFlg = 2;
        return;
    }
    // gmOverFlg == 2: the overlay is active (graphics/gm_over.h drives it from mainMap()).
}

// ── Continue/grade flow (shortReplayMapFunc, mainFunc[3]) ──
// If life < 1: clear bits 8+10 (0x500), transition to game-over.
// Otherwise: show grade/score/life, fade out, init replay camera, grade stage,
// check stay, show final station sign, fade, clear replay bit, transition to endMap(4).

// ── Stop judgment (judgeStopLine, BLOCK_F F3 / BLOCK_H H3) ──
// Already implemented in scoring.h (judgeStopLine).
// Stop position windows from judgeTbl (spec/tables/score_judge_tables.md):
//   ±5m = excellent (bonus type 0 or 4)
//   ±4m = good
//   ±3m = ok
//   0.3m = tight
//   <0 = overshoot (penalty)

// ── EventStopLine / eventLimitStop (BLOCK_H H4) ──
// When GameCondition bit 16 (0x10000) is set: _RunMove = 0, clear RUNNING flag.
inline void eventLimitStop(GameState& state) {
    if (state.gameCondition & 0x10000) {
        state.train.runMove = 0.0f;
        state.gameConditionBk &= ~GameCond::RUNNING;
    }
}

// ── Pause system (BLOCK_H H5, checkPause/pauseFunc) ──
// checkPause (0x1eb3fc): if mainMapMode==2, not lecture, not replay,
// and pause key (menu key bit20) pressed → setMainMapMode(7).
// pauseFunc (mainFunc[7]): initPause, per-frame pauseFuncMain.
// While paused, GameConditionBk |= PAUSE (bit 1), TimeCtl freezes (bit 1/10 mask 0x402).

inline bool checkPause(const GameState& state, bool pauseKeyPressed) {
    if (state.mainMapMode != MainMapMode::Run) return false;
    if (state.gameMode == GameMode::Lecture) return false;
    if (state.gameMode == GameMode::Replay) return false;
    if ((state.gameCondition & GameCond::DOORS) != 0) return false;   // checkPause 0x1eb3fc: `GameCondition << 0x17 >= 0` (bit 8, the station-stop / doors bit, clear)
    if (!pauseKeyPressed) return false;
    return true;
}

inline void initPause(GameState& state) {
    state.gameConditionBk |= GameCond::PAUSE;
    state.mainMapModeBk = state.mainMapMode;
    state.mainMapMode = MainMapMode::Pause;
}

// ── Unpause: restore previous mode ──
inline void unpause(GameState& state) {
    state.gameConditionBk &= ~GameCond::PAUSE;
    state.mainMapMode = state.mainMapModeBk;
}

// ── Pause menu ──
// The pause menu itself (initPause 0x1eb43c, pauseFuncMain 0x1eb544 and the page functions: banner, rows, yes / no, sound, display, save, the
// fades, the dark box, the exits) is graphics/pause_menu.h; it is the mode entry of MainMapMode::Pause that main.cpp installs. The
// functions above only keep the mode bookkeeping of setMainMapMode(7) (checkPause) for the headless tests.

}  // namespace dgf
