// station_result.h — per-station result + instant-replay clip
// (shortReplayMapFunc 0x1e9520 modes 0-10 + fadeOutMap_wait 0x1e80e8 +
// procSReplay, BLOCK_H_WINLOSE.md).
//
// The walk mirrors the original's decompile (Ghidra and Binary Ninja read
// side by side, 2026-10-22) frame for frame:
//
//   init  (-1): setSReplayMode(0); frame=0; GameCondition & 0x2000 (the
//               deadline event) -> sr mode 0 (hideScreen path) else sr mode 2
//               + fadeOutMap_wait(-1) (fow frame starts at 1).
//   fow 0:      ++frame > 0xb3 (179 steps) -> getWideView(0), mode 1, frame 0.
//   fow 1:      outGameSp() (one step), mode 2.
//   fow 2:      ++frame > 0x3b (60 steps) -> mode 3 (frame NOT reset).
//   fow 3:      the mapFade(1) body until checkFadeMode() == 1 ->
//               BgOffWinColor, procFade, mode 4, RendMapOFF.
//   fow 4:      returns 0 -> sr mode 3 + endMapStation().
//   sr 3:       (one step) mode 4; setSReplayMode(2); setReplayCamera(
//               _RunRoutePos); Bk |= 0x400 (REPLAY); RendMapON; initMapTrain;
//               mapFade(-1); MytrainPlay(0x9f) + DenOffLight + on_seKankyo +
//               s_replayRunSe (gameMode != 3); SetRendPowDist(250.0).
//   sr 4:       initGradeStg() on the step whose incoming frame == 0x14 (the
//               21st); mapFade(0) until done -> StationAnnounce(0), mode 5,
//               frame 0. The replay clip rolls from mode 3 onward (under the
//               fade-in).
//   sr 5:       until chkGradeStgStay() == 0 and the clip is over
//               (checkSReplay()).
//   sr 6:       ++frame; a key edge (keyold == 0 && key != 0) or frame == 300
//               -> frame 0, exitGradeStg(), mode 7.
//   sr 7:       chkGradeStgExec() == 0: life < 1 -> Bk &= ~0x500 (the run
//               ends here; the original spins in mode 7 until its GameTask
//               routes the game over — the port parks at Done and fires the
//               gameOver hook); otherwise mode 8 (the final stop without a
//               join) or mode 9 + s_replayRunSeStop + fadeout_seKankyo +
//               PcmChangeVolume(0,0,0x5a).
//   sr 8:       BgmPlay(0x8b7) at frame 0; inSpSign(0); the wait ends on a
//               key after frame 0x3d or the 0x2a8 cap (the decompile's
//               getMenuKey shift test is ambiguous; the port takes the
//               acknowledge-key reading); outSpSign(), frame 0, mode 9.
//   sr 9:       mapFade(1) until done -> clearCameraLib, RendMapOFF, mode 10.
//   sr 10:      PcmStop, setSReplayMode(0), Bk &= ~0x400, endMapMode =
//               checkJoinGame ? 5 : 0, setMainMapMode(4) — the port releases
//               to the departure (Start) for an intermediate stop and parks
//               at Done for the final stop.
//
// The deadline-event path (sr modes 0-1) keeps the original's constants:
// mode 0 hides screen 0x52 and waits 0xd1 < frame (210 steps, then
// outScore/outLife/outScoresubj/endMapStation), mode 1 waits 0x3b < frame
// (60 steps), then straight to sr mode 3.
//
// procSReplay: an always-on 600-slot circular buffer of raw route positions
// (~10 s at 60 fps) — the "here's your approach to the station"
// instant-replay clip. The clean-room ring stores (routeId, dist, km/h,
// notch/brake, the packed play-key bits) per slot; the ghost's speed is the
// recorded value with the forward-distance derivative as the fallback.
// Playback (setSReplayMode(2), the original's timeline: ev 291..889 of the
// Yamanote 01 capture) writes one slot per GameTask frame into _RunRoutePos —
// the port: srGhostRoute / srGhostDist, applied to the route position by
// GameLoop::shortReplayActiveFrame, which also runs GameViewProc and
// setCameraLib's replay rig: shortReplayMapFunc returns 1 from every call after
// its init (Ghidra and Binary Ninja), so the whole GameTask active frame runs
// on every frame of the walk.

#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {

// ── The 600-slot instant-replay ring (procSReplay replayInfo) ──
struct StationReplayClip {
    static constexpr int kSlots = 600;         // 0x258 — ~10 s at 60 fps
    static constexpr int kFastForwardSteps = 3;

    // procSReplay's playback window (0x1ec914, verified against the original's timeline: the clip plays the slot at replayStartNoWk, 1 slot per
    // frame (3 with the key held), and stops advancing at replayStartNoWk == 0x256 = 598 — 599 frames of a full ring — or when the next slot
    // is not populated; replayPlayFlg is set on that frame).
    static constexpr int kLastNo = 0x256;

    // procSReplay 0x1ec914 (Ghidra, record branch): after writing slot e, `replayEndNo = e + 1` and, when `replayStartNo == replayEndNo`, `replayStartNo = replayEndNo + 1`
    // (wrapped at 600): the next write cell is always dropped from the window, so a full ring holds 599 valid slots, not 600. The original's gate rows (Yamanote 01, hold
    // swf_y01_s1: rp_end 469 / rp_start 470 on a full ring) and the replay positions (the first replayed slot is the original's oldest valid slot: the port's was 2 frames
    // older with 600 slots + the stale record of game_loop.h) pin it. DGF_REPLAY_RING=0 restores the 600-slot window.
    static bool ringExact() { static const bool on = [] { const char* v = std::getenv("DGF_REPLAY_RING"); return v == nullptr || std::strcmp(v, "0") != 0; }(); return on; }
    static int  validMax() { return ringExact() ? kSlots - 1 : kSlots; }
    int   head = 0;          // next write slot (replayEndNo)
    int   count = 0;         // slots populated (0..validMax())
    int   startIdx = 0;      // the oldest slot at beginPlayback (replayStartNo)
    int   playPos = 0;       // playback cursor within the window (replayStartNoWk)
    bool  playing = false;   // replayPlayFlg == 0 while the clip is still running
    int   routeId[kSlots] = {};
    float dist[kSlots] = {};
    float speedKmh[kSlots] = {};   // slot-recorded speed (D1: the original
                                   // stores km/h per slot; playback shows
                                   // the real value instead of a derivative)
    int8_t notch[kSlots] = {};     // D6: per-slot play-key capture — the
    int8_t brake[kSlots] = {};     // driver's notch/brake detents per Run
                                   // frame, so the replay ghost replays the
                                   // original control inputs
    uint16_t keys[kSlots] = {};   // D6: the packed play-key bits per slot —
                                  // binary layout (replayRecProc 0x1eb90c):
                                  // held = getPlayKey() & 0x123, identity
                                  // bits {0,1,5,8} → positions {0,1,5,8} =
                                  // {0x01,0x02,0x20,0x100} (horn = bit 5,
                                  // ATS-ack = bit 8 — controlHorn 0x1bb80d
                                  // tests bit 5 via lsls #0x1a → on_seHorn).
                                  // The binary records HELD + JUST words;
                                  // bit 0/1 have no clean-room producer yet.
    uint16_t keysJust[kSlots] = {};  // D6: getPlayKey_just() & 0x123 (the
                                     // binary stores a second word at the
                                     // slot +0x12, re-injected into
                                     // getPlayKey_justAddr on playback).

    // One slot per Run frame at the current route position; unbound routes
    // (routeId < 0) are rejected. Returns 1 when a slot was written.
    int record(int route, float d, float kmh = 0.0f,
               int notchV = 0, int brakeV = 0, uint16_t keyBits = 0,
               uint16_t keyJustBits = 0) {
        if (route < 0) return 0;
        routeId[head] = route;
        dist[head] = d;
        speedKmh[head] = kmh;
        notch[head] = static_cast<int8_t>(notchV);
        brake[head] = static_cast<int8_t>(brakeV);
        keys[head] = keyBits;
        keysJust[head] = keyJustBits;
        head = (head + 1) % kSlots;
        if (count < validMax()) ++count;
        return 1;
    }


    // Slots held: the ring covers the most recent min(count, kSlots) frames.
    int size() const { return count; }
    // Starts playback at the OLDEST held slot (the clip is the window ending
    // at the stop).
    void beginPlayback() {
        playing = (count > 0);
        startIdx = (head - count + kSlots) % kSlots;
        playPos = 0;
    }

    // Steps one playback frame (procSReplay mode 2): publishes the slot at
    // the cursor — the ghost (route, dist, kmh) plus the D6 per-slot
    // play-key capture (notch/brake) — then advances the cursor by 1 slot
    // (kFastForwardSteps with the platform flag) while the target is inside
    // the window (<= kLastNo) and populated; otherwise the clip is over
    // (replayPlayFlg = 1) on this same frame. Returns false once over.
    bool stepPlayback(int& route, float& ghostDist, float& ghostKmh,
                      int& ghostNotch, int& ghostBrake, uint16_t& ghostKeys,
                      uint16_t& ghostKeysJust, bool fastForward) {
        if (!playing) return false;
        const int idx = (startIdx + playPos) % kSlots;
        route = routeId[idx];
        ghostDist = dist[idx];
        // D1: publish the slot-recorded speed; unrecorded slots (kmh == 0)
        // fall back to the forward-distance derivative (m/frame * 60 * 3.6).
        ghostKmh = speedKmh[idx];
        if (ghostKmh <= 0.0f) {
            const int prev = (idx - 1 + kSlots) % kSlots;
            const float dd = (count > 1) ? ghostDist - dist[prev] : 0.0f;
            ghostKmh = dd * 60.0f * 3.6f;
        }
        ghostNotch = notch[idx];
        ghostBrake = brake[idx];
        ghostKeys = keys[idx];
        ghostKeysJust = keysJust[idx];
        const int add = fastForward ? kFastForwardSteps : 1;
        if (playPos + add <= kLastNo && playPos + add < count) playPos += add;
        else playing = false;
        return true;
    }

    void stopPlayback() { playing = false; }
};

// ── The walk (shortReplayMapFunc 0x1e9520 + fadeOutMap_wait 0x1e80e8) ──
enum class StationResultStep : int {
    // The deadline-event path (GameCondition & 0x2000 at entry): sr 0-1.
    DeadlineHide = 0,  // sr mode 0: 210-step hidden wait (0xd1 < frame)
    DeadlineHold = 1,  // sr mode 1: 60-step hold (0x3b < frame)
    // The normal path: sr mode 2 = fadeOutMap_wait.
    FadeHold     = 2,  // fow mode 0: 179-step standstill (0xb3 < frame)
    HudOut       = 3,  // fow mode 1: outGameSp (one step)
    FadeHold2    = 4,  // fow mode 2: 60-step hold (0x3b < frame)
    FadeToBlack  = 5,  // fow mode 3/4: mapFade(1) until black -> RendMapOFF
    ReplaySetup  = 6,  // sr mode 3 (one step): the replay begins
    ReplayFadeIn = 7,  // sr mode 4: initGradeStg at frame 0x14; mapFade(0)
    PanelAndClip = 8,  // sr mode 5: grade panel + the clip to their ends
    KeyOr300     = 9,  // sr mode 6: key edge or 300 steps; exitGradeStg
    ExecCheck    = 10, // sr mode 7: chkGradeStgExec done -> the branch
    FinalBgm     = 11, // sr mode 8: the final stop's BgmPlay + key/0x2a8
    FadeOut      = 12, // sr mode 9: mapFade(1) until black
    Done         = 13, // sr mode 10: cleanup + the handover
};

// The port-side effects, wired in main.cpp to the native ports. A null hook
// is permissive (mapFade reports done, the grade panel reports finished) so
// the unit tests drive the frame counts without stubs.
struct StationResultHooks {
    std::function<int(int)> mapFade;      // mapFade(mode): 1 = working, 0 = done
    std::function<void()> outGameSp;      // outGameSp (0x1d1b94): HUD out
    std::function<void()> wideView;       // getWideView(0)
    std::function<void()> endMapStation;  // endMapStation (0x1e768c)
    std::function<void(int)> setSReplayMode;  // setSReplayMode (0x1ecacc)
    std::function<void()> setReplayCamera;    // setReplayCamera(_RunRoutePos)
    std::function<void()> rendMapOn;      // RendMapON
    std::function<void()> rendMapOff;     // RendMapOFF
    std::function<void()> initMapTrain;   // initMapTrain
    std::function<void()> stationAnnounce;    // StationAnnounce(0)
    std::function<void()> gradeInit;      // initGradeStg()
    std::function<bool()> gradeStay;      // chkGradeStgStay(): true = staying
    std::function<bool()> gradeExec;      // chkGradeStgExec(): true = running
    std::function<void()> gradeExit;      // exitGradeStg()
    // The sr mode 3 bundle (gated on gameMode != 3 in the original):
    // MytrainPlay(0x9f), DenOffLight, on_seKankyo, s_replayRunSe and
    // SetRendPowDist(250.0).
    std::function<void()> replayStart;
    // The sr mode 7 else-branch bundle: s_replayRunSeStop,
    // fadeout_seKankyo, PcmChangeVolume(0, 0, 0x5a).
    std::function<void()> replaySeStop;
    std::function<void()> bgmPlay;        // BgmPlay(0x8b7, 0) at sr mode 8
    std::function<void()> spSignIn;       // inSpSign(0)
    std::function<void()> spSignOut;      // outSpSign()
    std::function<void()> pcmStop;        // PcmStop() at sr mode 10
    std::function<void()> clearCameraLib; // clearCameraLib (sr mode 9)
    // The life at sr mode 7 (getScoreStatus()->life); null = alive (the
    // permissive test default).
    std::function<int()> lifeLeft;
    // The original's GameConditionBk &= ~0x500 (life < 1) + its GameTask's
    // game-over routing, folded into one port hook: clear bits 8/10 and
    // route to the game-over screen. The walk parks at Done afterwards.
    std::function<void()> gameOver;
    // GameConditionBk |= 0x400 / &= ~0x400 (the REPLAY bit at sr 3 / 10).
    std::function<void(bool)> replayBit;
    // The deadline path's outScore/outLife/outScoresubj bundle (sr mode 0).
    std::function<void()> scoreOut;
};
inline StationResultHooks& srHooks() {
    static StationResultHooks h;
    return h;
}

struct StationResultState {
    StationResultStep step = StationResultStep::FadeHold;
    int frame = 0;          // shortReplayMapFunc(int)::frame
    int fowFrame = 0;       // fadeOutMap_wait(int)::frame (starts at 1)
    int fowMode = 0;        // fadeOutMap_wait(int)::mode (0..4)
    bool deadlinePath = false;  // GameCondition & 0x2000 at entry
    bool finalStop = false;     // sr mode 7 -> mode 8 (the final stop)
    bool replayPlayed = false;
    bool stepFinalized = false; // the mode-10 cleanup ran once
    int releaseHold = 0;        // the frames of endMapFunc / the init (mmm 4, 4, 4, 0) between the cleanup and the departure
    uint16_t keyold = 0;        // shortReplayMapFunc(int)::keyold
    uint16_t ghostKeys = 0;     // D6: last published play-key bits
    uint16_t ghostKeysJust = 0; // D6: the just-edge word (stale-safe)

    void reset(bool final, bool deadlineEvent = false) {
        step = deadlineEvent ? StationResultStep::DeadlineHide
                             : StationResultStep::FadeHold;
        frame = 0;
        // fadeOutMap_wait(-1): mode = 0; frame = 1 (the original's init
        // starts the counter at 1, so mode 0's ++ makes the first checked
        // frame 2 and the exit at 180 > 0xb3 after 179 steps).
        fowMode = 0;
        fowFrame = 1;
        deadlinePath = deadlineEvent;
        finalStop = final;
        replayPlayed = false;
        stepFinalized = false;
        releaseHold = 0;
        keyold = 0;
        ghostKeys = 0;
        if (srHooks().setSReplayMode) srHooks().setSReplayMode(0);
    }
};

// One walk frame. Returns Release (-> Start, next departure) only after the
// mode-10 cleanup ran on an intermediate stop; a final stop stays parked at
// Done so the run layer's route-complete watcher takes over.
enum class StationResultAdvance : int { Bore, Release };

// Whether the frame that stepStationResult just ran is an ACTIVE frame of GameTask 0x1e718c (mainMap() != 0: ttTrainGo .. GameViewProc .. RendMap, and with GameViewProc
// _addviewcant's getRand(2) draw). The hand-over after the mode-10 cleanup, frame by frame (original timelines y01_s1 sys 15723 .. 15728 and swf_y02_s1 sys 14514 .. 14519 /
// 25968 .. 25973: rand.log draws and the `acnt` word, identical at every walk end of both holds):
//   A mode 9's last frame (clearCameraLib: ViewType 0)   active, draws      D endMapFunc(0), mmm 4   inactive: endMapFunc 0x1e7adc returns 0 (no draw)
//   B mode 10 (setMainMapMode(4))                        active, draws      E endMapFunc(0) -> setMainMapMode(0), returns 1   active, draws (mmm 0)
//   C endMapFunc(0), mmm 4                               inactive           F initMapFunc 0x1e76c0 -> setMainMapMode(1), returns 1   active, draws (mmm 1)
// `released` = the step returned Release (frame F). The port's hold frames are C (releaseHold 3 -> 2), D (2 -> 1) and E (1 -> 0); a final stop keeps its own hand-over (the run-end phases).
inline bool walkFrameIsActive(const StationResultState& f, bool released) {
    if (released) return true;
    if (f.finalStop || f.step != StationResultStep::Done || !f.stepFinalized) return true;
    return !(f.releaseHold == 1 || f.releaseHold == 2);
}
inline StationResultAdvance stepStationResult(
    StationResultState& f, StationReplayClip& clip,
    bool skipPressed, bool skipHeld,
    int& ghostRoute, float& ghostDist, float& ghostKmh,
    int& ghostNotch, int& ghostBrake) {
    StationResultHooks& hk = srHooks();
    const auto mapFade = [&hk](int mode) -> int {
        return hk.mapFade ? hk.mapFade(mode) : 0;   // null = done at once
    };
    // The clip rolls from the replay setup onward (setSReplayMode(2) at
    // sr mode 3; the playback machinery steps it every frame — under the
    // fade-in and the panel alike). Returns false once the clip is over.
    const auto rollClip = [&](bool ff) {
        if (!clip.playing) return false;
        return clip.stepPlayback(ghostRoute, ghostDist, ghostKmh,
                                 ghostNotch, ghostBrake, f.ghostKeys,
                                 f.ghostKeysJust, ff);
    };
    switch (f.step) {
        case StationResultStep::DeadlineHide:
            // sr mode 0: hideScreen(0x52) every frame; ++frame > 0xd1
            // (210 steps) -> mode 1 + the score-out bundle + endMapStation.
            if (++f.frame > 0xd1) {
                if (hk.scoreOut) hk.scoreOut();
                if (hk.endMapStation) hk.endMapStation();
                f.frame = 0;
                f.step = StationResultStep::DeadlineHold;
            }
            return StationResultAdvance::Bore;
        case StationResultStep::DeadlineHold:
            // sr mode 1: hideScreen(0x52); ++frame > 0x3b (60 steps) ->
            // straight to the replay setup (sr mode 3).
            if (++f.frame > 0x3b) {
                f.frame = 0;
                f.step = StationResultStep::ReplaySetup;
            }
            return StationResultAdvance::Bore;
        case StationResultStep::FadeHold:
            // fow mode 0: the standstill. ++frame > 0xb3 (179 steps, the
            // counter starts at 1) -> getWideView(0), mode 1, frame 0.
            if (++f.fowFrame > 0xb3) {
                if (hk.wideView) hk.wideView();
                f.fowFrame = 0;
                f.fowMode = 1;
                f.step = StationResultStep::HudOut;
            }
            return StationResultAdvance::Bore;
        case StationResultStep::HudOut:
            // fow mode 1: outGameSp (one step); frame stays 0.
            if (hk.outGameSp) hk.outGameSp();
            f.fowMode = 2;
            f.step = StationResultStep::FadeHold2;
            return StationResultAdvance::Bore;
        case StationResultStep::FadeHold2:
            // fow mode 2: ++frame > 0x3b (60 steps) -> mode 3 (the frame
            // is NOT reset in the original).
            if (++f.fowFrame > 0x3b) f.fowMode = 3;
            if (f.fowMode == 3) f.step = StationResultStep::FadeToBlack;
            return StationResultAdvance::Bore;
        case StationResultStep::FadeToBlack:
            // fow mode 3: the mapFade(1) body until checkFadeMode() == 1
            // (BgOffWinColor + procFade + RendMapOFF on that frame); fow
            // mode 4 then returns 0 on the NEXT frame and sr mode 2
            // completes with endMapStation — the original burns one frame
            // between the black frame and the teardown.
            if (f.fowMode == 4) {
                if (hk.endMapStation) hk.endMapStation();
                f.step = StationResultStep::ReplaySetup;
                return StationResultAdvance::Bore;
            }
            if (mapFade(1) == 0) {
                if (hk.rendMapOff) hk.rendMapOff();
                f.fowMode = 4;
            }
            return StationResultAdvance::Bore;
        case StationResultStep::ReplaySetup:
            // sr mode 3 (one step): the replay begins. The clip starts
            // here (setSReplayMode(2)); procSReplay, which runs later in the
            // same GameTask frame, already plays the first slot (the
            // original's timeline: replayStartNoWk 0 -> 1 on this frame,
            // _RunRoutePos = the oldest slot).
            if (hk.setSReplayMode) hk.setSReplayMode(2);
            if (hk.setReplayCamera) hk.setReplayCamera();
            if (hk.replayBit) hk.replayBit(true);   // Bk |= 0x400
            if (hk.rendMapOn) hk.rendMapOn();
            if (hk.initMapTrain) hk.initMapTrain();
            mapFade(-1);                             // the fade-in starts
            if (hk.replayStart) hk.replayStart();    // MytrainPlay + SE
            clip.beginPlayback();
            rollClip(skipHeld);
            f.step = StationResultStep::ReplayFadeIn;
            return StationResultAdvance::Bore;
        case StationResultStep::ReplayFadeIn: {
            // sr mode 4: initGradeStg on the step whose incoming frame is
            // 0x14 (the 21st — the original checks BEFORE ++); mapFade(0)
            // until the fade-in completes -> StationAnnounce(0), mode 5.
            const bool atPanel = (f.frame == 0x14);
            ++f.frame;
            if (atPanel && hk.gradeInit) hk.gradeInit();
            rollClip(skipHeld);                      // the clip rolls on
            if (mapFade(0) == 0) {
                if (hk.stationAnnounce) hk.stationAnnounce();
                f.frame = 0;
                f.step = StationResultStep::PanelAndClip;
            }
            return StationResultAdvance::Bore;
        }
        case StationResultStep::PanelAndClip:
            // sr mode 5: until chkGradeStgStay() == 0 and the clip is over
            // (checkSReplay). The ghost keeps publishing its last slot
            // after the clip ends (the parked train at the platform).
            rollClip(skipHeld);
            {
                const bool staying = hk.gradeStay ? hk.gradeStay() : false;
                if (!staying && !clip.playing)
                    f.step = StationResultStep::KeyOr300;
            }
            return StationResultAdvance::Bore;
        case StationResultStep::KeyOr300:
            // sr mode 6: ++frame; a key edge (keyold == 0 && key != 0) or
            // frame == 300 -> frame 0, exitGradeStg(), mode 7.
            ++f.frame;
            if ((f.keyold == 0 && (skipPressed ? 1 : 0) != 0) ||
                f.frame == 300) {
                f.frame = 0;
                if (hk.gradeExit) hk.gradeExit();
                f.step = StationResultStep::ExecCheck;
            }
            f.keyold = skipPressed ? 1 : 0;
            return StationResultAdvance::Bore;
        case StationResultStep::ExecCheck: {
            // sr mode 7: wait for chkGradeStgExec(); then the branch —
            // life < 1 -> Bk &= ~0x500 + the game-over routing; the final
            // stop -> mode 8; otherwise mode 9 (+ the SE bundle).
            const bool running = hk.gradeExec ? hk.gradeExec() : false;
            if (running) return StationResultAdvance::Bore;
            const int life = hk.lifeLeft ? hk.lifeLeft() : 1;
            if (life < 1) {
                // The original clears bits 8 and 10 and spins in mode 7
                // until its GameTask routes the game over. The port folds
                // the bit clear + the routing into the gameOver hook and
                // parks at Done (a documented divergence — the walk must
                // terminate; the mode change takes the frame away).
                if (hk.gameOver) hk.gameOver();
                f.finalStop = true;   // park: nothing releases to Start
                f.step = StationResultStep::Done;
                return StationResultAdvance::Bore;
            }
            if (hk.replaySeStop) hk.replaySeStop();
            if (f.finalStop) {
                f.step = StationResultStep::FinalBgm;
            } else {
                f.step = StationResultStep::FadeOut;
            }
            return StationResultAdvance::Bore;
        }
        case StationResultStep::FinalBgm:
            // sr mode 8: BgmPlay(0x8b7) at frame 0; inSpSign(0) every step;
            // the wait ends on an acknowledge key after frame 0x3d or the
            // 0x2a8 cap; outSpSign(), frame 0, mode 9.
            if (f.frame == 0 && hk.bgmPlay) hk.bgmPlay();
            if (hk.spSignIn) hk.spSignIn();
            ++f.frame;
            if (f.frame < 0x3d || !skipPressed) {
                if (f.frame < 0x2a9) {
                    f.keyold = skipPressed ? 1 : 0;
                    return StationResultAdvance::Bore;
                }
            }
            if (hk.spSignOut) hk.spSignOut();
            f.frame = 0;
            if (hk.replayBit) hk.replayBit(false);
            f.step = StationResultStep::FadeOut;
            return StationResultAdvance::Bore;
        case StationResultStep::FadeOut:
            // sr mode 9: mapFade(1) until black -> clearCameraLib,
            // RendMapOFF, mode 10.
            if (mapFade(1) == 0) {
                if (hk.clearCameraLib) hk.clearCameraLib();
                if (hk.rendMapOff) hk.rendMapOff();
                f.step = StationResultStep::Done;
            }
            return StationResultAdvance::Bore;
        case StationResultStep::Done:
            // sr mode 10: PcmStop, setSReplayMode(0), Bk &= ~0x400 — then
            // the original hands the frame to endMapFunc (setMainMapMode(4)).
            // The port releases the intermediate stop to the departure and
            // parks the final stop for the route-complete watcher.
            if (!f.stepFinalized) {
                f.stepFinalized = true;
                if (hk.pcmStop) hk.pcmStop();
                if (hk.setSReplayMode) hk.setSReplayMode(0);
                if (hk.replayBit) hk.replayBit(false);
                // The original's timeline (ev 1390 = this step): mmm 4 (endMapFunc) for 3 frames, mmm 0 (the init) for 1, and the first Start
                // frame's init at the end of the 4th: the departure begins 4 frames after the cleanup frame (the screen is black, the clock frozen).
                f.releaseHold = 3;
                return StationResultAdvance::Bore;
            }
            if (f.releaseHold > 0) {
                --f.releaseHold;
                return StationResultAdvance::Bore;
            }
            return f.finalStop ? StationResultAdvance::Bore
                               : StationResultAdvance::Release;
    }
    return StationResultAdvance::Bore;
}

}  // namespace dgf
