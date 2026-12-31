// departure.h — Station departure and door close (clean-room reimplementation of Block D).
// Spec: BLOCK_D_DEPARTURE.md, spec/structs/dgf_state_structs.h.
// stepDeparture is the port of startMapFunc 0x1e9968 (mainFunc[1], Ghidra and Binary Ninja read side by side): the taikou-read /
// morimori_wait hold, the fadeInMap fade-in, the route-map panel with its key-or-panel-end gate, mapstart_DoorClose (0x1e98b8), the
// door-close chime and the departure. Frame-by-frame evidence: tools/lane/orig_intro_frames.sh (the original) and DGF_START_TRACE (here).

#pragma once
#include "core_types.h"
#include "bg_time_mode.h"      // kBgTrainTimeMode, bgLightEnvIndex (GetBgTrainTimeMode)
#include "diagram_meta_data.h"  // kDiagramDoorChimeFrames
#include "sway_pin.h"          // DGF_SWAY_TRIGGER_CNT (audit tooling, default off)
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dgf {

inline void setMapDistInfo();  // native_ports.h (0x1e9800; the HUD binds the byte-exact distance box)
inline void OpenStationInt();   // native_ports.h (0x1d7de0: StIntDispMode = 1, the route-map panel opens)
inline void CloseStationInt();  // native_ports.h (0x1d7df0: StIntDispMode 3 when open, the panel closes)
inline bool checkTaikouRead();  // native_ports.h (0x1bf5a8: a taikou train is in runState 1)
inline int fadeInMap(int p);    // native_ports.h (0x1e7fe4: the map fade-in, 0 once complete)
inline void StationAnnounce(int variant);  // native_ports.h (0x1e47e8: VoicePlay2 of the annsttbl playlist)
inline void PcmStop();          // native_ports.h (0x1a8db0)
inline bool PcmCheckPlayList(); // native_ports.h (0x1a913c)
inline void on_seKankyo(int station);   // sound/kankyo.h (0x1e122c)
inline void fadeout_seKankyo();         // sound/kankyo.h (0x1e1334)
inline void changeRainVol(int p);       // native_ports.h (0x1e1385)
inline void outGuideAll();              // native_ports.h (0x1cfab8)
inline void EntryDispStartStation(int p);  // native_ports.h (0x1d91ad)
inline int setTaikouRend(int v);        // native_ports.h (0x1bed35)
inline void InitCarLight();             // native_ports.h (0x1cc8a9)
inline void ClearOverTake();            // native_ports.h (0x1ca701)
inline void InitOverTake();             // native_ports.h (0x1ca6ec: OverTakeFlg = 0, OverTakeTime = 0, MaskCnt = 0)
inline int  checkOverTakeDiaStation();  // native_ports.h (0x1ca52c: overtaketbl {diagram, station ID, seconds}; sets OverTakeTblNo)
inline int  OverTake(bool decideEdge);  // native_ports.h (0x1ca71c: OverTakeFunc[OverTakeFlg]() != 0; decideEdge = getMenuKey(0) & 0x20)
inline void ForceOnTrainLight();        // native_ports.h (0x1db919)
inline int getRand(int bound);          // native_ports.h (0x1b1c95)
inline void set_cantrange(int);         // native_ports.h (0x1dd085)
inline void PlayKanko_Etc(int idx);     // native_ports.h (0x1de88d)
inline void MytrainPlay(int code);     // native_ports.h (0x20186c)
inline void BrightCarLight();          // native_ports.h (0x1cc8e1: CarLightMode 0 -> 1)
inline void InStationStatrt(int p);    // native_ports.h (0x1d9185: the station-start sign arm)

// ── startMapFunc state machine (BLOCK_D_DEPARTURE.md D1) ──
// StationStart state variable: 0, 1, 2, 3, 4, 5, 6, 8, 9, 10
enum class StationStartMode : int {
    Init       = 0,  // mode 0: initialization & conductor mode check
    FadeIn     = 1,  // mode 1: fade in & station intro
    Announce   = 2,  // mode 2: station announcement wait & door trigger
    DoorClose  = 3,  // mode 3: door-close & departure time wait
    Depart     = 4,  // mode 4: departure transition
    TutorialSig = 5,  // mode 5: tutorial signal go (lecture mode)
    TutorialBrake = 6, // mode 6: brake check tutorial
    ConductorDoor = 8,  // mode 8: conductor lecture door close
    ConductorWait  = 9,  // mode 9: conductor door-close wait
    Overtake   = 10,  // mode 10: overtake mode
};

// ── Departure state ──
struct DepartureState {
    StationStartMode staStart = StationStartMode::Init;   // startMapFunc::StationStart (0x6d7978)
    int cnt = 0;              // startMapFunc::cnt (0x6d7970), frame counter for the current mode
    bool ackPrev = false;     // DGF_DIAG_HOLD_DEPARTURE: decide-key level, previous DoorClose frame
    int morimoriWait = 0;     // startMapFunc::morimori_wait (0x6d7974): frames counted since the taikou read is over (the 60-frame hold)
    int doorchan = -1;        // startMapFunc::doorchan (0x6d7980): -1 = the door chime has not played, 0 = it has
    int yurasiCnt = 0;        // startMapFunc::yurasi_cnt (0x6d797c): the random cab sway countdown
    int saveStartNowTime = 0; // SaveStartNowTime (0x6d796c, departure time)
    bool conductorMode = false;
    bool condLectureFlg = false;
    bool keyGatePrev = false;        // the decide key's level on the previous frame (the pad word's press edge, getMenuKey(0) & 0x20)
    // CheckDoorClose (0x1e619c) — the conductor departure door window that
    // startMapFunc's mode 9 polls (the ORIG has no ConductDoorFunc detour at
    // the departure; the per-stop door/quiz window is the stop judge's
    // setMainMapMode(10)). Armed by CheckDoorClose(-1) at the case-0 else
    // branch and the mode-8 lecture exit.
    int condDoorWinMode = 0;   // CheckDoorClose::mode: 0 = the door input, 1 = the 181-frame close wait
    int condDoorFrame = -1;    // CheckDoorClose::frame (CheckDoorClose(-1) seeds -1)
    int doorChk = 0;           // DoorChk: 0 = timeout, 1 = wrong side, 2 = correct
};

// ── startMapFunc initialization (param == -1, 0x1e9968) ──
// outGuideAll(); EntryDispStartStation(-1); fadeInMap(-1); InitStationInt() (main.cpp, stint::initStationInt); setTaikouRend(1);
// InitCarLight(); ClearOverTake(); EntryRunStartLect(-1); cnt = 0; morimori_wait = 0; StationStart = 0. The mode choice of the
// original's case 0 (normal / lecture / conductor) runs on the first frame after the 60-frame hold (stepDeparture, case Init).
// doorchan and yurasi_cnt are not touched by the -1 call (doorchan is set to -1 when mode 2 ends, before mode 3 uses it).
inline void initStartMap(DepartureState& dep, GameMode gameMode) {
    outGuideAll();                 // the signal guide badges slide out; inGameSp (mapstart_DoorClose) brings them back
    EntryDispStartStation(-1);
    fadeInMap(-1);                 // mapFade(-1): the black curtain from the first frame; then mapFade(0)
    setTaikouRend(1);
    InitCarLight();
    ClearOverTake();
    dep.staStart = StationStartMode::Init;
    dep.cnt = 0;
    dep.morimoriWait = 0;
    dep.yurasiCnt = 0;
    dep.keyGatePrev = false;
    dep.conductorMode = (gameMode == GameMode::Conductor || gameMode == GameMode::Conductor2);
}

// The leg-start clock step of InitTimeCtl(1) 0x213630 (initMapStationStop 0x1e75c0, every leg after the first) is GameLoop::initTimeCtlLegStart
// (game_loop.h): the main-loop Start-mode init calls it, then sets GameConditionBk = 0x104, timecnt = 0, TimeCtlMode = 1 (the clock is frozen
// for the whole intro; MoveTimeCtl at the Announce exit below starts it).

// ── mapstart_DoorClose (BLOCK_D_DEPARTURE.md D2) ──
// Native mapstart_DoorClose saves the departure target, then rewinds the
// game clock by StationScheduleData::dwellSeconds (+0x14). The schedule record
// is supplied by the map/progression layer, so this header exposes the clock
// transform without taking ownership of the asset schema.
inline int departureClockAfterDwell(int saveStartNowTime, int dwellSeconds,
                                    GameMode gameMode) {
    int clock = saveStartNowTime - dwellSeconds;
    if (gameMode == GameMode::Conductor2) {
        --clock;  // native gameMode == 3 special case
    }
    return clock;
}

inline void mapStartDoorClose(DepartureState& dep, GameState& state) {
    // Clear bits 2 (EMERGENCY_BRAKE) and 8 (DOORS) — spec: &= 0xfffffefb
    state.gameConditionBk &= ~(static_cast<int>(GameCond::EMERGENCY_BRAKE) |
                                static_cast<int>(GameCond::DOORS));
    // Save SaveStartNowTime = gameStatus+0x314 (current game time)
    dep.saveStartNowTime = state.currentTime;
    // MoveTimeCtl (0x213950; startMapFunc calls it right after mapstart_DoorClose, 0x1e9aba path): TimeCtlMode = 0 releases the game
    // clock that eventStopLine froze at the stop judgement (StopTimeCtl 0x213940, GameLoop::stationStopJudged) - TimeCtl (0x2137ec)
    // does not tick while TimeCtlMode == 1, so the whole station-result / intro sequence runs on the stop-time clock.
    state.timeCtlMode = 0;
    // setMapDistInfo (mapstart_DoorClose 0x1e98b8: inGameSp(); InCarLight(); setMapDistInfo()): re-targets the
    // HUD distance box at the leg's next station (getStNameNo(stationIndex + 1), setMapDistInfo 0x1e9800);
    // the box keeps the name it was initialised with otherwise (the Tamachi leg showed 品川). The first
    // departure is covered by hudStart (the same call at run start), so only the later legs call it here.
    if (state.stationIndex > 0) setMapDistInfo();
    // InCarLight (0x1cc8bc; the original calls it from mapstart_DoorClose at
    // 0x1e98c4): the in-cab box request, consumed by ProcCarLight in-frame.
    state.carLightInRequest = true;
    // inGameSp (mapstart_DoorClose 0x1e98bc, Ghidra and Binary Ninja agree: inGameSp(); InCarLight(); setMapDistInfo()): the
    // HUD widgets slide in now, when the intro closes. The request is consumed by the host's HUD (main.cpp / hud_gamesp.h).
    state.inGameSpRequest = true;
    // changeStartSignalGo (0x1bcf28: the departure signal turns to "go", SetSigAnim) and setSigEventFront (0x1bcc68: the 進行 / 注意 / 停止 badge of the front
    // signal, guide slot 2): mapstart_DoorClose calls both right after `GameConditionBk &= 0xfffffefb` (Ghidra and Binary Ninja agree). The ATS signal
    // machinery consumes the request in the next event pass (evtsys::evtCheck).
    state.startSignalRequest = true;
}

inline void mapStartDoorClose(DepartureState& dep, GameState& state,
                              int dwellSeconds, GameMode gameMode) {
    mapStartDoorClose(dep, state);
    state.currentTime = departureClockAfterDwell(dep.saveStartNowTime,
                                                  dwellSeconds, gameMode);
}

// DGF_DIAG_HOLD_DEPARTURE=1 (measurement only, default off): holds the door-closed
// standstill until a decide-key press edge (see the DoorClose case).
inline bool departureHoldOn() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_DIAG_HOLD_DEPARTURE");
        return e != nullptr && e[0] == '1' && e[1] == '\0';
    }();
    return on;
}
// DGF_CARLIGHT_DEPART (default ON, =0 opts out): runs the departure BrightCarLight (CarLightMode 0 -> 1, then
// modes 2 and -1) in the DoorClose case below, as the original does at startMapFunc case 3 (0x1e9d8c): the in-cab
// 車内信号 (door lamp) box slides out after the departure and stays gone. Off, the box stays on the screen for the
// whole run (user report 2026-10-19: "the door led remains on screen even after the train starts moving").
inline bool carLightDepartOn() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_CARLIGHT_DEPART");
        return !(e != nullptr && e[0] == '0' && e[1] == '\0');
    }();
    return on;
}
// ── The decide key of the Announce stage (startMapFunc case 2, getMenuKey(0) & 0x20) ──
// setMenuKey (0x1dbc01) raises mnkey bit 0x20 on the PRESS EDGE of the pad's decide bit (held now, not held on the previous frame); the
// port's decide key is atsAckKey (Return, Enter, Space; the dgf-port shim maps the same keys to PAD_DECIDE). The level is sampled once per
// frame (stepDeparture), also during the hold, so a key held across the hold into cnt 61 is not an edge.
// atsAckJust is the platform's latched press edge of the same key (set by the input block of the loop iteration the press landed in, so a press that
// falls into an iteration without a sim frame is not lost).
inline bool departureDecideEdge(DepartureState& dep, const GameState& state) {
    const bool key = state.atsAckKey != 0;
    const bool edge = (key && !dep.keyGatePrev) || state.atsAckJust != 0;
    dep.keyGatePrev = key;
    return edge;
}
inline bool CheckStartStationInt();  // native_ports.h (defined there, inline)

// ── The schedule door-side judge (CheckDoorClose 0x1e62a4 / ConductDoorFunc 0x1e6000) ──
// The served stop's schedule row +0x24 door flag: the LEFT switch is the correct
// side when the flag is 1, the RIGHT when it is 0. Returns 2 = correct (the
// bonus 0x22 follows), 1 = wrong (the category 0xE penalty follows), -1 = no
// press this frame.
inline int judgeDoorSide(const GameState& state) {
    if (!state.doorLeftPressed && !state.doorRightPressed) return -1;
    const int doorSide =
        (state.stationIndex >= 0 &&
         state.stationIndex < static_cast<int>(state.runDoorSides.size()))
            ? state.runDoorSides[static_cast<size_t>(state.stationIndex)]
            : 1;
    if (state.doorLeftPressed) return doorSide == 1 ? 2 : 1;
    return doorSide == 0 ? 2 : 1;
}

// ── The conductor door-close entry (the ORIG's inline sequence at 0x1e9a90 / 0x1e9c50) ──
// CheckDoorClose(-1) (mode = 0, frame = -1, AutoRunFlg = 0) + InCarLight(); inGameSp();
// setMapDistInfo(); SaveStartNowTime = clock; clock -= the served stop's schedule dwell
// (+1 s in gameMode 3). mapStartDoorClose's 3-arg overload is that transform (its
// GameConditionBk clears = mapstart_DoorClose's 0xfffffefb); the 2-arg form covers the
// DGF_DWELL_REWIND=0 opt-out. Shared by startMapFunc case 0's conductor else branch and
// the mode-8 exit.
inline void conductorDoorCloseEntry(DepartureState& dep, GameState& state, GameMode gameMode) {
    dep.condDoorWinMode = 0;   // CheckDoorClose(-1)
    dep.condDoorFrame = -1;
    dep.doorChk = 0;
    state.autoRunFlg = 0;      // CheckDoorClose(-1): AutoRunFlg = 0
    // The GameConditionBk bits 0x4 (the departure state 0x104's ATS / emergency bit) and 0x100 (DOORS) survive this entry: the ORIG's inline sequence has NO GameConditionBk store (startMapFunc 0x1e9968
    // case 0's else branch and the mode-8 exit, Ghidra and Binary Ninja agree; only mapstart_DoorClose 0x1e98b8, which the conductor flow never calls, clears `0xfffffefb`). Case 3's conductor branch
    // clears 0x100 (`&= 0xfffffeff`, stepDeparture DoorClose below) and, for gameMode 3 only, 0x4 (`&= 0xfffffffb`): in gameMode 2 the bit 0x4 stays through the lecture exit, the departure announcement and
    // the door window (the unpatched capture cond6, per tick sys 4660 .. 4685: GameCondition / GameConditionBk 0x004, lever registers N0 / B9 forced by setNochBrake's 0x204 path), and no decompiled
    // path clears it later (inGameSp 0x1d1ab4 draws no lever gauge or speed meter in gameMode 2 and ttTrainGo hands the train to AutoRun, so it is invisible except in the lever / gc registers).
    // DGF_COND_EB_KEEP=0 restores the old clear (local/research/pcm_list_lag_2026-11-14.md section 2).
    static const bool keepBits = knobDefaultOn("DGF_COND_EB_KEEP");
    const int keptGcBk = keepBits ? (state.gameConditionBk & (static_cast<int>(GameCond::EMERGENCY_BRAKE) | static_cast<int>(GameCond::DOORS))) : 0;
    if (knobDefaultOn("DGF_DWELL_REWIND") && state.stationIndex >= 0 &&
        state.stationIndex < static_cast<int>(state.runStopDwellSec.size()))
        mapStartDoorClose(dep, state, state.runStopDwellSec[static_cast<size_t>(state.stationIndex)], gameMode);
    else
        mapStartDoorClose(dep, state);
    state.gameConditionBk |= keptGcBk;
    // The ORIG's inline conductor sequence (startMapFunc 0x1e9a78 case 0 else branch / 0x1e9c50 case 8 exit, Ghidra and Binary Ninja agree) has NO MoveTimeCtl:
    // the clock stays frozen (InitTimeCtl(1) set TimeCtlMode 1 at the leg start) until case 3's conductor branch runs MoveTimeCtl() (stepDeparture, DoorClose),
    // after the fade-in wait. mapStartDoorClose's tail released it at the entry instead (up to a second early; clock audit 2026-11-10).
    state.timeCtlMode = 1;
}

// ── CheckDoorClose (BLOCK_D_DEPARTURE.md D3) ──
// 300-frame timeout for conductor door operation.
inline int checkDoorClose(DepartureState& dep, int frameCount) {
    // Returns: 0 = still waiting, 1 = door closed, -1 = timeout
    if (dep.cnt >= 300) return -1;  // 300-frame timeout (0x12C)
    // Door close detection: doorchan transitions from -1 (not triggered) to 0 (waiting)
    // and then the door close animation completes after ~60 frames (1 second at 60 FPS).
    // If doorchan is still -1, doors haven't been triggered yet.
    if (dep.doorchan < 0) {
        dep.cnt++;
        return 0;  // still waiting for door trigger
    }
    // doorchan >= 0: door close animation in progress
    // Check if door close animation has completed (60-frame animation)
    if (dep.cnt >= 60) {
        return 1;  // door closed successfully
    }
    dep.cnt++;
    return 0;  // still waiting for door close animation
}

// ── joinMapFunc (mainFunc[11]) — Train coupling sequence ──
// Sets GameConditionBk |= 0x1100 (DOORS | JOIN_GAME), RilMoveRoute,
// setCommonSpeedLim(0, 5.0).
// State machine with approach, coupling detection:
// - DistStop 2.75-3.26m = bonus type 41
// - Speed 2-6 km/h = type 39
// - Uses endmode 6 for final join

// startMapFunc case 2 (also entered by the fall-through of case 1 in the same frame): the route-map panel's wait and its exit.
//   cnt += 1 (cnt is 1 on the frame the panel opens); done = CheckStartStationInt() on EVERY frame (its counters advance per call)
//   done == false: cnt <= 0x3d stays (the key is read at cnt == 0x3d), cnt >= 0x3e pins cnt at 0x3d and reads the key
//   done == true:  cnt >= 0x3e leaves without the key, cnt <= 0x3d stays (the key is read at cnt == 0x3d)
// The key is mnkey bit 0x20 (the decide edge). Leaving: CloseStationInt(); PcmStop(); cnt = 0; doorchan = -1;
// CheckOverTakeDiaStation() ? (mode 10: InitOverTake; OverTake) : (mapstart_DoorClose(); mode 3; MoveTimeCtl()).
// Returns -1 while it stays, else the new mode.
inline int stepAnnounce(DepartureState& dep, GameState& state, bool keyEdge) {
    dep.cnt++;
    const bool done = CheckStartStationInt();
    if (state.departureAutoDecide && dep.cnt >= 0x3d) keyEdge = true;   // an autonomous run presses the key at once (GameState::departureAutoDecide)
    bool leave;
    if (!done) {
        if (dep.cnt >= 0x3e) {
            dep.cnt = 0x3d;   // 0x1e9d4c (line 104 of the Ghidra output): pinned while the panel is not finished
            leave = keyEdge;
        } else {
            leave = dep.cnt == 0x3d && keyEdge;
        }
    } else if (dep.cnt >= 0x3e) {
        leave = true;
    } else {
        leave = dep.cnt == 0x3d && keyEdge;
    }
    if (!leave) return -1;
    CloseStationInt();
    PcmStop();
    dep.cnt = 0;
    dep.doorchan = -1;
    // startMapFunc 0x1e9aba..: `if (!CheckOverTakeDiaStation()) { mapstart_DoorClose(); mode = 3; MoveTimeCtl(); } else { mode = 10; InitOverTake(); OverTake(); }`
    // (Ghidra and Binary Ninja agree). CheckOverTakeDiaStation matches {the diagram's id, the current stop's station ID} against overtaketbl.
    if (checkOverTakeDiaStation() != 0) {
        dep.staStart = StationStartMode::Overtake;
        InitOverTake();
        OverTake(keyEdge);   // OverTakeFlg 0: OverTake_Init (flag 1, the letterbox, InCarLight)
        return static_cast<int>(StationStartMode::Overtake);
    }
    if (std::getenv("DGF_DEPART_DBG")) std::fprintf(stderr, "[depart] Announce exit -> mapStartDoorClose\n");
    // mapstart_DoorClose 0x1e98b8 (Ghidra and BN agree): SaveStartNowTime = clock, then clock -= schedule[stationStatus+8].dwell_seconds_14
    // (+0x14), one more second in gameMode 3; the clock then runs up to SaveStartNowTime before the departure. MoveTimeCtl follows.
    // DGF_DWELL_REWIND=0 opts out (the pre-port behaviour: depart at once).
    if (knobDefaultOn("DGF_DWELL_REWIND") && state.stationIndex >= 0 &&
        state.stationIndex < static_cast<int>(state.runStopDwellSec.size()))
        mapStartDoorClose(dep, state, state.runStopDwellSec[static_cast<size_t>(state.stationIndex)], state.gameMode);
    else
        mapStartDoorClose(dep, state);
    state.timeCtlMode = 0;   // MoveTimeCtl() 0x213951
    if (std::getenv("DGF_DEPART_DBG"))
        std::fprintf(stderr, "[depart] after mapStartDoorClose: saveStartNow=%.1f\n", (double)dep.saveStartNowTime);
    dep.staStart = StationStartMode::DoorClose;
    return static_cast<int>(StationStartMode::DoorClose);
}

// ── Departure mode step function: startMapFunc(0) 0x1e9968 ──
// Returns -1 while the machine stays in the current mode (startMapFunc returned 1 and the frame goes on), otherwise the NEW StationStartMode
// while it stays in the start state (dep.staStart already holds it), or the MainMapMode it leaves for (Run after mode 4).
//
// The frame chain (GameTask 0x1e718c: mainMap() = this, then ttTrainGo / moveMap / commonMapFunc (TimeCtl, TaikouControl) / RendMap / ...) runs
// whenever this returns non-zero, which startMapFunc does on every frame except its -1 init.

// The door-close chime lead time of the run's train, in frames (kDiagramDoorChimeFrames, diagram_meta_data.h).
inline int departureDoorChimeFrames(const GameState& state) {
    const int d = state.menuFlow.diagramId;
    return (d >= 0 && d < kDiagramCount) ? static_cast<int>(kDiagramDoorChimeFrames[d]) : 0;
}

inline int stepDeparture(DepartureState& dep, GameState& state, GameMode gameMode) {
    const bool keyEdge = departureDecideEdge(dep, state);   // getMenuKey(0) & 0x20: the pad edge, one sample per frame
    // (2026-10-14, the A/B unblock) The whole-machine trace: the mode + the clock + the saveStartNowTime at the 60-frame cadence.
    {
        static int dbgFrame = 0;
        if (std::getenv("DGF_DEPART_DBG") && (dbgFrame++ % 60) == 0)
            std::fprintf(stderr,
                         "[depart] mode=%d now=%.1f saveStartNow=%.1f cnt=%d wait=%d\n",
                         (int)dep.staStart, (double)state.currentTime,
                         (double)dep.saveStartNowTime, dep.cnt, dep.morimoriWait);
    }
    // startMapFunc 0x1e9968 prologue: `if (checkTaikouRead() == 1 || (++morimori_wait < 0x3c)) { fadeInMap(-1); return 1; }`.
    // While a taikou train is in runState 1 (its model is being read) nothing counts; afterwards 59 frames hold (morimori_wait 1..59) and
    // case 0 runs on the frame the counter reaches 0x3c. Every hold frame is the black curtain (mapFade(-1)'s box) plus the fade machine.
    if (checkTaikouRead() || ++dep.morimoriWait < 0x3c) {
        fadeInMap(-1);
        return -1;
    }
    switch (dep.staStart) {
        case StationStartMode::Init: {
            // case 0: the mode choice (lecture -> 5, conductor -> 8 the first time / 3 after, else 1), the schedule-30 clock correction,
            // fadeInMap(-1), nextLoadAreaPack, ForceOnTrainLight on a night background.
            dep.conductorMode = (gameMode == GameMode::Conductor || gameMode == GameMode::Conductor2);
            dep.staStart = gameMode == GameMode::Lecture ? StationStartMode::TutorialSig   // mode 5 (changeStartSignalGo, setSigEventFront)
                                                         : StationStartMode::FadeIn;       // mode 1 (the normal station intro)
            if (dep.conductorMode) {
                if (!dep.condLectureFlg) {
                    dep.staStart = StationStartMode::ConductorDoor;  // mode 8
                    dep.condLectureFlg = true;
                } else {
                    // The ORIG's case-0 else (0x1e9a78): CheckDoorClose(-1); StationStart = 3; cnt = 0;
                    // InCarLight(); inGameSp(); setMapDistInfo(); SaveStartNowTime = clock; clock -= dwell
                    // (+1 s in gameMode 3) — conductorDoorCloseEntry is that sequence (the HUD slides in
                    // HERE, at the mode entry, not during the demo/intro hold).
                    dep.staStart = StationStartMode::DoorClose;
                    dep.cnt = 0;
                    dep.doorchan = -1;                               // CheckDoorClose(-1) init
                    conductorDoorCloseEntry(dep, state, gameMode);
                }
                // The branch tail (0x1e9a9e): ViewType = 0 (the cab — the conductor's intro view;
                // the demo's exterior view ends here) + changeStartSignalGo + setSigEventFront.
                state.viewType = 0;
                state.userViewType = 0;
                state.viewTypeNative = 0;   // the cab is native ViewType 0 (the original's probe; changeGameViewType stores its argument)
                changeStartSignalGo();
                setSigEventFront();
            }
            // diagram_global_index_00 == 0x1e: gameStatus+0x314 -= 0x4b (0x1e9a1c: `if (*r0 == 0x1e) data_6d360c -= 0x4b`).
            if (state.menuFlow.diagramId == 0x1e) state.currentTime -= 0x4b;
            fadeInMap(-1);
            // GetBgTrainTimeMode(-1) == 1 (a night background): ForceOnTrainLight() (0x1e9a2a; InitTrainLight cleared the lamps at the map init).
            if (kBgTrainTimeMode[bgLightEnvIndex(state.bgLightNo)] == 1) ForceOnTrainLight();
            return static_cast<int>(dep.staStart);
        }

        case StationStartMode::FadeIn: {
            // case 1: wait for fadeInMap(0) to report 0 (the fade machine finished: two calls after mapFade(0) did), then
            // OpenStationInt(); StationAnnounce(1); on_seKankyo(stationStatus+8); mode = 2; and fall into case 2 in the same frame.
            if (fadeInMap(0) != 0) return -1;
            OpenStationInt();
            StationAnnounce(1);
            on_seKankyo(state.stationIndex);
            dep.staStart = StationStartMode::Announce;
            const int r = stepAnnounce(dep, state, keyEdge);
            return r != -1 ? r : static_cast<int>(StationStartMode::Announce);
        }

        case StationStartMode::Announce:
            return stepAnnounce(dep, state, keyEdge);

        case StationStartMode::DoorClose: {
            // case 3: the body runs once fadeInMap(0) reports 0 (the fade machine idle; a hold frame's fadeInMap(-1) re-arms it).
            if (fadeInMap(0) != 0) return -1;
            if (dep.conductorMode) {
                // The ORIG's case-3 conductor branch (0x1e9dae, on the cnt == 0 entry frame):
                // StationAnnounce(2); StationStart = 9; GameConditionBk &= ~0x100 (the door hold
                // cleared); MoveTimeCtl(); gameMode 3 also clears 0x4 (the emergency-brake hold);
                // on_seKankyo. The clock rewind already happened at the entry (case 0's else branch
                // or the mode-8 exit), so the clock here runs from SaveStartNowTime - dwell.
                if (dep.cnt != 0) return -1;
                StationAnnounce(2);
                state.gameConditionBk &= ~GameCond::DOORS;
                if (gameMode == GameMode::Conductor2) state.gameConditionBk &= ~GameCond::EMERGENCY_BRAKE;
                state.timeCtlMode = 0;   // MoveTimeCtl()
                on_seKankyo(state.stationIndex);
                dep.cnt = 0;
                dep.staStart = StationStartMode::ConductorWait;
                return static_cast<int>(StationStartMode::ConductorWait);
            }
            if (dep.cnt == 0) {
                StationAnnounce(2);
                dep.cnt = 2;
                dep.yurasiCnt = 0;
            } else {
                dep.cnt++;
            }
            // (2026-10-14) The one-line trace of the door-close wait. Off by default.
            if (std::getenv("DGF_DEPART_DBG") && (dep.cnt % 60) == 0)
                std::fprintf(stderr, "[depart] mode=DoorClose cnt=%d now=%.1f saveStartNow=%.1f\n", dep.cnt, (double)state.currentTime,
                             (double)dep.saveStartNowTime);
            if (dep.doorchan == -1) {
                // CheckDoorClose (0x1e619c, startMapFunc case 9): the door
                // switch is judged while the wait runs — the correct side
                // (doorSide_24 of the stop; the impl's doorSide 1 = the left
                // switch) closes the doors with bonus 0x22, the wrong side
                // charges category 0xE; BOTH close (the mode-1 tail plays the
                // chime MytrainPlay(0xa0) + fadeout_seKankyo). The impl's
                // departure still waits for the scheduled second (the existing
                // saveStartNowTime law), so an early close only moves the
                // chime, not the run clock.
                if (state.doorLeftPressed || state.doorRightPressed) {
                    const int doorSide =
                        (state.stationIndex >= 0 &&
                         state.stationIndex < static_cast<int>(state.runDoorSides.size()))
                            ? state.runDoorSides[static_cast<size_t>(state.stationIndex)]
                            : 1;
                    const bool leftCorrect = doorSide == 1;
                    const bool correct =
                        state.doorLeftPressed ? leftCorrect : !leftCorrect;
                    const int profile = judgeProfile(state.diaStatus20);   // the Enjoy flag picks the ScoreTbl row
                    if (correct) {
                        setBonusScore(state.score, 0x22, profile);
                    } else {
                        subLifePoint(state.score,
                                     static_cast<int>(PenaltyCat::WrongDoorSide), 0,
                                     static_cast<int>(state.gameMode), profile);
                    }
                    state.doorLeftPressed = false;
                    state.doorRightPressed = false;
                    MytrainPlay(0xa0);
                    fadeout_seKankyo();
                    changeRainVol(0);
                    dep.cnt = 1;
                    dep.doorchan = 0;
                    return -1;
                }
                // The random cab sway (set_cantrange(rate_display_value_0c), 60 frames) and the chime. The chime plays w frames before the
                // departure: clock == SaveStartNowTime - ceil(w / 60) with timecnt == w % 60, or (clock != that second) clock > SaveStartNowTime,
                // w = the train's authored lead (kDiagramDoorChimeFrames). MytrainPlay(0xa0); fadeout_seKankyo(); changeRainVol(0).
                // startMapFunc case 3 (0x1e99e4): `if (yurasi_cnt > 0) --yurasi_cnt; else if (!getRand(0x80)) { set_cantrange(..); yurasi_cnt = 0x3c; }`,
                // Ghidra and Binary Ninja. DGF_SWAY_TRIGGER_CNT (default off, sway_pin.h) replaces the draw's OUTCOME by the ticks of one original run.
                {
                    bool fire = false;
                    if (dep.yurasiCnt >= 1) --dep.yurasiCnt;
                    else fire = getRand(0x80) == 0;
                    if (swaypin::active()) fire = swaypin::fires(dep.cnt);
                    if (fire) {
                        set_cantrange(0);
                        dep.yurasiCnt = 0x3c;
                    }
                }
                const int w = departureDoorChimeFrames(state);
                int q = w / 60;
                const int rem = w % 60;
                if (rem != 0) ++q;
                bool chime;
                if (dep.saveStartNowTime - q == state.currentTime) chime = rem == state.timecnt;
                else chime = state.currentTime > dep.saveStartNowTime;
                if (!chime) return -1;
                MytrainPlay(0xa0);
                fadeout_seKankyo();
                changeRainVol(0);
                dep.cnt = 1;
                dep.doorchan = 0;
                return -1;
            }
            // doorchan == 0: the clock reaches SaveStartNowTime (the original compares ==; >= cannot differ while the clock steps by 1).
            if (state.currentTime >= dep.saveStartNowTime) {
                // Measurement hold (DGF_DIAG_HOLD_DEPARTURE=1, default off): stay at the door-closed standstill until a decide-key press edge.
                if (departureHoldOn()) {
                    const bool key = state.atsAckKey != 0;
                    const bool edge = key && !dep.ackPrev;
                    dep.ackPrev = key;
                    if (!edge) return -1;
                }
                // BrightCarLight (0x1cc8e0: CarLightMode 0 -> 1) and PlayKanko_Etc(0), then mode 4. The bright lamp then runs BrightFunc
                // (mode 2 after DispCnt > 0x78) and OutFunc_CarLight (mode -1 after the fade), in car_light_funcs.h.
                // Gated by DGF_CARLIGHT_DEPART (default on, =0 opts out; see carLightDepartOn).
                if (carLightDepartOn() && state.gameMode != GameMode::Conductor && state.gameMode != GameMode::Conductor2 &&
                    state.carLightMode == 0) {
                    state.carLightMode = 1;
                }
                // (2026-10-29) The announcement slot (0x1de88d,
                // GameState::kankoAnnounce): the original's PlayKanko*
                // sets the slot before the sequencer entry — the field
                // stayed at its -1 default and the lifecycle test's
                // "departure arms the Etc(0) kanko row" check failed.
                state.kankoAnnounce = 0;
                PlayKanko_Etc(0);   // 0x1e9d96: kandat row 0 = { -2 (30 frames), Se2<line>000 }
                dep.staStart = StationStartMode::Depart;
                return static_cast<int>(StationStartMode::Depart);
            }
            return -1;
        }

        case StationStartMode::Depart:
            // case 4: normal mode setMainMapMode(2) -> runMap, checkStartDemo(1), GameConditionBk |= 1 (RUNNING), setSReplayMode(1).
            state.gameConditionBk |= GameCond::RUNNING;
            return static_cast<int>(MainMapMode::Run);

        case StationStartMode::TutorialSig:
            // Tutorial: signal go, states 5-6. Wait for the map fade-in to
            // finish first (like case FadeIn): skipping it left the fade
            // machine mid-fade (dispfade 2, mapFadeLen 1), so the station walk's
            // mapFade(1) never saw checkFadeMode()==1 and hung at FadeToBlack.
            if (fadeInMap(0) != 0) return -1;
            dep.staStart = StationStartMode::TutorialBrake;
            return static_cast<int>(StationStartMode::TutorialBrake);

        case StationStartMode::TutorialBrake:
            // Brake check tutorial. The original starts the lecture's clock from the lecture steps (_lect_disp18 0x1c88e4 / funcItemJustTime
            // 0x1c5ba4 call MoveTimeCtl); the port's lecture has no such step, so the clock starts with the run.
            // Release the doors / emergency-brake security bits the tutorial
            // departure sets in Init (the normal path clears them in
            // mapstart_DoorClose, which the tutorial modes skip): otherwise
            // setNochBrakeGate holds the brake and the train can never move.
            state.timeCtlMode = 0;
            state.gameConditionBk &= ~(GameCond::EMERGENCY_BRAKE | GameCond::DOORS);
            state.gameConditionBk |= GameCond::RUNNING;
            return static_cast<int>(MainMapMode::Run);

        case StationStartMode::ConductorDoor: {
            // The ORIG's mode 8 (0x1e9c1c): wait for the fade-in, then arm the
            // first-departure door-close lecture — entryLecture(0x70) once —
            // and poll the exit: lectman == 0x87 (the chain's last record)
            // AND checkLecturePcmPlay(). The chain advance itself is NOT here:
            // the ORIG runs procLecture in the GameTask tail every frame
            // (0x1e7410), which the port mirrors at the game_loop drive site;
            // the 18-record chain 0x70..0x87 (each record's +0x48 chaining the
            // next, voices 0x835..0x84c, record 0x87 unchained) walks there.
            // Autodrive never reaches this mode: case Init arms it only under
            // the conductor gate + the once-per-session CondLectureFlg, so the
            // attract/auto runs (never conductor modes) and the repeat
            // departures skip straight to the door-close entry below.
            // On the exit: cancelLecture() (0x87 has no +0x48 chain: the word
            // menu closes, the PAUSE freeze lifts), CheckDoorClose(-1), then
            // the door-close setup into mode 3 — the same inline sequence as
            // case 0's else branch (conductorDoorCloseEntry: inGameSp +
            // InCarLight + setMapDistInfo + SaveStartNowTime/dwell rewind).
            // MoveTimeCtl happens in the mode-3 conductor branch, as in the
            // original.
            if (fadeInMap(0) != 0) return -1;
            if (dep.cnt == 0) {
                nativeEntryLecture(state, 0x70);   // entryLecture(0x70)
                dep.cnt = 1;
            }
            if (state.lectman == 0x87 && nativeCheckLecturePcmPlay(state)) {
                nativeCancelLecture(state);
                dep.doorchan = -1;                 // CheckDoorClose(-1)
                conductorDoorCloseEntry(dep, state, gameMode);
                dep.cnt = 0;
                dep.staStart = StationStartMode::DoorClose;
                return static_cast<int>(StationStartMode::DoorClose);
            }
            return -1;
        }

        case StationStartMode::ConductorWait: {
            // mode 9 (0x1e9d40): the boarding sway (yurasi_cnt / getRand(0x80) /
            // set_cantrange) + CheckDoorClose(1) — the departure door window runs
            // INSIDE startMapFunc and its completion leaves for mode 4 -> Run
            // (the ORIG has no ConductDoorFunc detour at the departure: the
            // per-stop door/quiz window is the stop judge's setMainMapMode(10),
            // and the announcement quiz opens in the RUN, not here — the lec5
            // captures: 出発進行!! at the door-close completion, the 8-option
            // grid only after the run goes live). CheckDoorClose (0x1e619c):
            //
            //   mode 0: the door switch, gated on PcmCheck() (1 = the
            //     announcement voice ENDED): a press while the voice still
            //     plays = DoorChk 1 = the wrong-door penalty at once
            //     (gameMode 3's right switch judges normally); after it ends
            //     the press is judged against the schedule's doorSide_24 —
            //     the correct side pays bonus 0x22, the wrong side charges
            //     category 0xE; no press inside 300 frames = the timeout
            //     penalty. EVERY resolution: MytrainPlay(0xa0) (the chime) +
            //     fadeout_seKankyo, then the 181-frame close wait (mode 1).
            //   mode 1: BrightCarLight(); PlayKanko_Etc(0); gameMode 2 also
            //     InStationStatrt(0) (the 出発進行 sign) + AutoRunFlg = 1;
            //     ViewType = getUserGameViewType(); return 1 → cnt = 0,
            //     StationStart = 4 (the next frame's case 4 goes Run).
            if (dep.condDoorWinMode == 1) {
                ++dep.condDoorFrame;
                if (dep.condDoorFrame < 0xb5) return -1;
                BrightCarLight();
                state.kankoAnnounce = 0;   // the PlayKanko* slot law (the departure's Etc(0))
                PlayKanko_Etc(0);
                if (gameMode == GameMode::Conductor) {
                    InStationStatrt(0);             // the 出発進行 sign (gameMode 2 only; gameMode 3 skips it)
                    state.autoRunFlg = 1;           // AutoRunFlg = the entry mode (1)
                    state.stationStartDispCnt = 1;  // the sign's DispCnt arm (setAutoRunFlg law)
                }
                // ViewType = getUserGameViewType() (0x1dc2a1) — the intro's cab
                // view ends here; the ORIG restores the user's view preference.
                state.viewType = state.userViewType;
                state.viewTypeNative = state.userViewType;   // (the cab is native ViewType 0; changeGameViewType stores its argument)
                dep.condDoorWinMode = 0;
                dep.condDoorFrame = 0;
                dep.cnt = 0;
                dep.staStart = StationStartMode::Depart;
                return static_cast<int>(StationStartMode::Depart);
            }
            if (dep.yurasiCnt < 1) {
                if (getRand(0x80) == 0) {
                    set_cantrange(0);
                    dep.yurasiCnt = 0x3c;
                }
            } else {
                --dep.yurasiCnt;
            }
            // CheckDoorClose mode 0 (0x1e6234..0x1e62cc). The press edges latch
            // in GameState (the ORIG reads getMenuKey's door bits per frame).
            const bool left = state.doorLeftPressed;
            const bool right = state.doorRightPressed;
            const bool pcmEnded = PcmCheck() != 0;   // 1 = the announcement voice ended
            int chk = -1;                            // -1 = still waiting this frame
            if (!pcmEnded) {
                if (gameMode == GameMode::Conductor2 && right) {
                    PcmStop();
                    chk = judgeDoorSide(state);      // the schedule judge, this frame
                } else if (left || right) {
                    PcmStop();
                    chk = 1;                         // a press during the voice = the wrong door
                }
                // else: no press — the ORIG returns 0 WITHOUT counting the
                // 300-frame window (the timeout only runs once the voice ended).
            } else {
                chk = judgeDoorSide(state);          // the press judged this frame, or the wait below
            }
            if (chk < 0) {
                if (!pcmEnded) return -1;   // the ORIG waits without counting while the voice plays
                // The 300-frame timeout: the ORIG's frame counter (seeded -1)
                // only advances once the announcement voice has ended.
                if (dep.condDoorFrame + 1 < 300) {
                    ++dep.condDoorFrame;
                    return -1;
                }
                chk = 0;                             // DoorChk = 0 = the timeout
            }
            dep.doorChk = chk;
            dep.condDoorFrame = 0;
            const int doorProfile = judgeProfile(state.diaStatus20);   // the ScoreTbl row = the Enjoy flag (getDiaStatus()+0x20)
            if (chk == 2) {
                setBonusScore(state.score, 0x22, doorProfile);     // the correct-door bonus
            } else if (chk >= 0) {
                subLifePoint(state.score, static_cast<int>(PenaltyCat::WrongDoorSide), 0,
                             static_cast<int>(gameMode), doorProfile);   // the wrong side / the timeout
            }
            state.doorLeftPressed = false;
            state.doorRightPressed = false;
            MytrainPlay(0xa0);
            fadeout_seKankyo();
            dep.condDoorWinMode = 1;                 // CheckDoorClose mode 1: the 181-frame close wait
            return -1;
        }

        case StationStartMode::Overtake:
            // case 0xa (Ghidra and Binary Ninja agree): `if (OverTake()) { mapstart_DoorClose(); StationStart = 3; MoveTimeCtl(); }`.
            // OverTake() runs OverTakeFunc[OverTakeFlg]: Train (the 25 / 17 / 20 / 16 s letterbox, the decide key skips it into the fade-out),
            // FadeOut (60 held frames + the fade to black, then freeTaikou_select(0) and the fade-in), End, or End2 (the bars retract) - it
            // returns 1 once the scene is over.
            if (OverTake(keyEdge)) {
                if (knobDefaultOn("DGF_DWELL_REWIND") && state.stationIndex >= 0 &&
                    state.stationIndex < static_cast<int>(state.runStopDwellSec.size()))
                    mapStartDoorClose(dep, state, state.runStopDwellSec[static_cast<size_t>(state.stationIndex)], state.gameMode);
                else
                    mapStartDoorClose(dep, state);
                state.timeCtlMode = 0;   // MoveTimeCtl() 0x213951
                dep.cnt = 0;
                dep.staStart = StationStartMode::DoorClose;
                return static_cast<int>(StationStartMode::DoorClose);
            }
            return -1;

        default:
            return -1;
    }
}

}  // namespace dgf
