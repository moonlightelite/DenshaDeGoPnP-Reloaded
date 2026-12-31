// ── Native-session hook ──
// The original binary reads/writes its state through process-global data
// objects (0x400000-0x700000 VAs). The clean-room port owns the same state in
// a per-run GameState; native-port accessor functions (native_ports.h) resolve
// through this hook, which the GameLoop constructor registers. Forward
// declaration only — GameState is defined in game_loop.h.
// core_types.h — Core constants and types for the clean-room Densha de Go! reimplementation.
// All values harvested from Ghidra program `dgf` and the RE documentation.
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include <cstdint>
#include <cmath>
#include <string>
#include <cstdlib>
#include <cstring>

namespace dgf {

// Faithful-behaviour switches that are default ON: a switch is off only when its environment variable is exactly "0"
// (the opt-out used by the lane A/B runs and by tests that pin the pre-switch behaviour).
inline bool knobDefaultOn(const char* name) {
    const char* v = std::getenv(name);
    return v == nullptr || std::strcmp(v, "0") != 0;
}

struct GameState;
inline GameState*& nativeGameSession() { static GameState* s = nullptr; return s; }
// inReaction(seq) (0x1d5e04) hook: installed by the HUD driver only while DGF_REACTION=1 and the HUD runs;
// null otherwise (the penalty judges then behave exactly as before).
inline void (*p_inReactionHook)(int) = nullptr;
// inScoresubj(idx) (0x1d6df8) hook: the score-subject caption queue, installed by the HUD driver under DGF_REACTION=1.
inline void (*p_inScoresubjHook)(int) = nullptr;
// setBonusScore (0x1cb794) reads three things of the host: setChainScore(chain, points) (0x1cc998: the chain popup state), optiondata +0x14
// (data_6e1820: 0 doubles every bonus value) and checkItemWScore() (1: the award is made twice). Bound by native_ports.h; unbound = no popup, option on, no item.
inline void (*p_chainScoreHook)(int chain, int points) = nullptr;
inline bool (*p_bonusOptionOnHook)() = nullptr;
inline bool (*p_bonusItemTwiceHook)() = nullptr;
// SePlay (0x20185c) for the code that is included before native_ports.h (scoring.h: subLifePoint plays SePlay(0x3b)); main.cpp binds it.
inline void (*p_sePlayHook)(int) = nullptr;
// setBonusScore's extra: inKiraStar(whichUseItemNow(3), 0, 0x32) of the item HUD (0x1cbb76), called once when the double-score pass starts; installed by
// main.cpp, null = not drawn.
inline void (*p_bonusItemKiraHook)() = nullptr;
// The game sounds of code that is included before native_ports.h (scoring.h, game_loop.h): the conductor announcements (PlayKanko_*, sound/kanko.h) and
// stopNoiseSe (sound/se_voice.h). kind: GsLongStop = PlayKanko_LongStop (judgeGameManner 0x1c6be4), GsLongStopNoPro = PlayKanko_LongStopNoPro (0x1c6b5e),
// GsLateStation = PlayKanko_LateStation (judgeLateTime 0x1c64f4), GsArriveTime = the sound half of judgeArriveTime 0x1c6260 (arg = the time difference in
// seconds), GsStopNoise = stopNoiseSe (eventStopLine 0x1be6cc), GsExactStop = PcmPlay(0x8a4) (judgeStopLine 0x1c61ee: the exact-stop voice). GsPause = initPause 0x1eb43c (SePlay(4), stopNoiseSe, PcmStop, stopKanko). main.cpp binds it.
enum GameSoundKind : int { GsLongStop = 0, GsLongStopNoPro = 1, GsLateStation = 2, GsArriveTime = 3, GsStopNoise = 4, GsExactStop = 5, GsPause = 6 };
inline void (*p_gameSoundHook)(int kind, int arg) = nullptr;
// judgePassStationTime 0x1c65cc (called by InitTimeCtl(0) 0x213630 as the train passes a station without stopping): the announcement of the passed station
// (kanko::passStation): stationKey = the authored key of the passed station, diff = now - the passing row's scheduled time (s), mode = -2 conductor form, 0
// inside the band, -1 / 1 early / late outside it.
inline void (*p_passStationSoundHook)(int stationKey, int diff, int mode) = nullptr;



// ── Speed limit table (spec/tables/lim_speed.md, .rodata 0x425380) ──
// Indexed by (event_parameter - 0x35). Index 25 = ATC limit, 26 = terminator.
constexpr float kLimSpeed[] = {
    5.0f,  10.0f, 15.0f, 20.0f, 25.0f, 30.0f, 35.0f, 40.0f,
    45.0f, 50.0f, 55.0f, 60.0f, 65.0f, 70.0f, 75.0f, 80.0f,
    85.0f, 90.0f, 95.0f, 100.0f, 105.0f, 110.0f, 115.0f, 120.0f,
    125.0f, 25.0f,  // index 25 = ATC speed limit (comAtc)
    0.0f            // index 26 = terminator / no limit
};
constexpr int kLimSpeedCount = 27;

// ── Physics constants (BLOCK_E_PHYSICS.md E2, from .rodata) ──
constexpr float kAccelerationFactor   = 0.00054042373f; // DAT_001b9d04 — integration factor (exact 0x3A0DAB39; ttTrainGo 0x1b9960, verified 2026-09-09)
constexpr float kKmPerMFrame          = 0.00462963013f; // DAT_001b9d08 — km/h → m/frame (1/216; exact 0x3B97B427, ttTrainGo 0x1b9ba4 / 0x1b9c76, setGsensor DAT_001b96e0)
constexpr float kKmhPerMps            = 3.6f;         // runtime m/s → km/h: the clean room keeps TrainState::speed in m/s, the original's Speed (0x6d2470) is km/h

constexpr float kZeroSpeed            = 0.0f;         // DAT_001b9d00
constexpr float kStartRegistThreshold = 3.5f;         // below this speed, starting resistance applies
constexpr float kStartRegistFactor    = 1.1428572f;  // (3.5 - |Speed|) * this
constexpr float kRollingCoeffBase     = 1.32f;        // RunRegist base coefficient
constexpr float kRollingSpeedCoeff    = 0.0164f;      // RunRegist speed coefficient
constexpr float kRollingAxlePerWheel  = 0.00624f;     // (axles-1) * this per wheel
constexpr float kRollingWheelBase     = 0.028f;       // base wheel factor
constexpr float kTunnelResistanceMul  = 1.7f;         // DAT_001ba584 — tunnel resistance multiplier
constexpr float kGSensorSpeedToMFrame = kKmPerMFrame; // DAT_001b96e0 (setGsensor 0x1b9620): the same 0x3B97B427 as ttTrainGo's _RunMove factor
constexpr float kMpsToMFrame         = 1.0f / 60.0f;  // runtime m/s at 60 Hz
constexpr float kGSensorAccelMul      = 80000.0f;     // DAT_001b96e4
constexpr float kGSensorBrakeMul      = -80000.0f;    // DAT_001b96f8
constexpr float kGSensorStopJoltThresh= 0.2f;         // DAT_001b96f4
constexpr float kGSensorStopJoltMul   = 10.0f;
constexpr float kGSensorCap           = 100.0f;       // DAT_001b96e8
constexpr float kGSensorSmoothCoeff   = 0.4f;         // DAT_001b96f0

// ── GameCondition bit flags (BLOCK_B_GAMELOOP.md B3) ──
namespace GameCond {
    constexpr int RUNNING         = 0x001;  // bit 0: physics/train movement active
    constexpr int PAUSE           = 0x002;  // bit 1: pause menu active
    constexpr int EMERGENCY_BRAKE = 0x004;  // bit 2: emergency brake (ATS/game-over)
    constexpr int ATC_FORCE       = 0x008;  // bit 3: ATC enforcement — input
                                            // skipped, max service brake while
                                            // over the ATC limit (BLOCK_E
                                            // setNochBrake row 0x8)
    constexpr int INHIBIT         = 0x010;  // bit 4: physics inhibit
    constexpr int SUPPRESSION_6   = 0x040;  // bit 6: gmOverCheck suppression
    constexpr int SUPPRESSION_7   = 0x080;  // bit 7: gmOverCheck suppression
    constexpr int DOORS           = 0x100;  // bit 8: door/boarding flag
    constexpr int GAME_OVER       = 0x200;  // bit 9: game-over trigger
    constexpr int REPLAY          = 0x400;  // bit 10: short replay mode
    constexpr int JOIN_GAME       = 0x1000; // bit 12: join/coupling mode
    constexpr int DEADLINE_EVENT  = 0x2000; // bit 13: map deadline event

    // Key masks
    constexpr int TIME_STOP_MASK  = 0x402;  // bits 1,10 — TimeCtl freezes if either set
    constexpr int GMOVER_SUPPRESS = 0x7C2;  // bits 1,6,7,8,9,10 — gmOverCheck skips if any set
    constexpr int GMOVER_SET      = 0x204;  // bits 2,9 — game-over + emergency brake
    constexpr int BOARDING_INIT   = 0x104;  // bits 2,8 — boarding initial state
    constexpr int JOIN_INIT       = 0x1100; // bits 8,12 — join game initial state
}

// ── mainFunc dispatch table (spec/tables/main_func_dispatch.md, .rodata 0x42C348) ──
// 12 modes, indexed by mainMapMode. Thumb addresses (bit 0 cleared).
enum class MainMapMode : int {
    Init          = 0,   // 0x1e76c0 — map initialization
    Start         = 1,   // 0x1e9968 — station departure sequence
    Run           = 2,   // 0x1e940c — active gameplay (running)
    ShortReplay   = 3,   // 0x1e9520 — station result/replay flow
    End           = 4,   // 0x1e7adc — station/route transition
    Free          = 5,   // 0x1e7724 — resource cleanup
    GameOver      = 6,   // 0x1e774c — game-over screen
    Pause         = 7,   // 0x1e7764 — pause menu
    FadeOut       = 8,   // 0x1e8248 — fade out map
    FadeOutWait   = 9,   // 0x1e82e8 — fade out with wait
    ConductDoor   = 10,  // 0x1e5f5c — conductor door operation
    JoinMap       = 11,  // 0x1e8a38 — train coupling/join sequence
};

// ── GameMode values (BLOCK_B_GAMELOOP.md, getGameMode return) ──
enum class GameMode : int {
    Driver     = 0,  // normal driving
    Lecture    = 1,  // tutorial/lecture
    Conductor  = 2,  // conductor mode
    Conductor2 = 3,  // conductor mode 2
    Replay     = 4,  // replay mode
};

// ── Train state (core_types: clean-room's own state, NOT original addresses) ──
struct TrainState {
    float speed = 0.0f;        // runtime speed (m/s); original HUD/judges use km/h
    // The original's Speed register (0x6d2470) is a km/h FLOAT that ttTrainGo integrates in place. `speed` above is m/s (60+ readers), so the km/h value went through
    // two extra float roundings per frame (m/s = km/h / 3.6f out of the step, km/h = m/s * 3.6f into the next): a +-1e-4 km/h random walk against the original over 10 000
    // ticks (Tokaido 44 / Yamanote 01 leg 1: RunDist 1.4 .. 4.7 mm, the 2.8 .. 3.5 mm pose offsets of the census), which the rounding-order-exact integration cannot have.
    // The step now stores its km/h result here together with the m/s value it handed out; speedKmh() returns it while `speed` is still that value (any other writer of
    // `speed`: a teleport, a replay restore, the autopilot, invalidates it) and the converted m/s value otherwise. DGF_SPEED_KMH_SHADOW=0 opts out (GameLoop::frame).
    float speedKmhShadow = 0.0f;
    float speedKmhShadowMps = -1.0f;   // never equal to a speed (>= 0) until the step writes it
    float speedKmh() const { return speed == speedKmhShadowMps ? speedKmhShadow : speed * kKmhPerMps; }
    float runMove = 0.0f;      // _RunMove (m/frame; 0 = stopped)
    float runDir = 1.0f;       // _RunDir (1 = forward, -1 = reverse)
    float distStop = 0.0f;     // DistStop (m; += short, -= overshoot)
    float runDist = 0.0f;      // RunDist (m; section run distance)
    int   notch = 0;           // _Noch (0 = N, 1-5 = P1-P5)
    int   brake = 0;           // _Brake (0 = release, 1-8 = B1-B8, 9 = EB)
    float comLim = 0.0f;       // comLim — current active speed limit (km/h)
    float comAtc = 0.0f;       // comAtc — ATC speed limit (km/h)
    float comLimNext = 0.0f;   // comLimNext (0x6d2e3c) — upcoming limit (km/h)
    int   acceleUp = 0;         // AcceleUp — item boost: motor power x2 while set
    int   speedLimitIdx = 0;   // speedLimit — index into limSpeed[]
    float gsensor = 0.0f;      // G-sensor jerk value
    float preRunMove = 0.0f;   // previous frame's runMove (for G-sensor delta)
};

// ── Score state ──
struct ScoreState {
    int   life;          // score_status.life (starts at 100, deducts)
    int   totalBonus;    // accumulated bonus
    int   penaltyCount;  // penalty accumulator count
    // 15 penalty categories indexed by the consumer-backed ScoreTbl mapping.
};

// ── Penalty categories (BLOCK_F_SCORE.md, subLifePoint callers) ──
enum class PenaltyCategory : int {
    StopLine        = 0,  // judgeStopLine
    LateTime        = 1,  // judgeLateTime
    OverSpeed       = 2,  // judgeOverSpeed / judgeOverSpeedATS
    LongStop        = 3,  // judgeGameManner
    Reserved4       = 4,  // reserved table slot
    OpenDoorRun     = 5,  // judgeOpenDoorRun
    RoughControl    = 6,  // judgeGameManner
    GSensor         = 7,  // judgeGSensor
    MaxBrakeMoving  = 8,  // judgeGameManner
    HornNoise       = 9,  // judgeNoiseHorn
    ReAccessNear    = 10, // judgeGameManner
    AtcOverSpeed    = 0xB,// judgeAtcOverSpeed
    AtsAckTimeout   = 0xC,// controlAts
    AnnounceFail    = 0xD,// MakeAnnouceQuestion
    WrongDoorSide   = 0xE,// CheckConductorRunDoor/CheckDoorClose
    // Bonus types:
    BonusStopGood   = 100, // inKiraStar/outKiraStar — good stop
    BonusAts        = 101, // setBonusScore — ATS compliance
};

// ── Lecture/tutorial state (BLOCK_I_TUTORIAL.md; see lecture.h for behavior) ──
// Lecture display type (entryLecture's lecture-type gate).
// Modal: freezes gameplay (GameConditionBk |= PAUSE-bit "freeze") while displaying.
enum class LectureType : int {
    Info   = 0,
    Modal  = 1,
};

// procLecture states (BLOCK_I_TUTORIAL.md §3).
enum class LectureMode : int {
    Inactive   = 0,  // not in lecture — no action
    Displaying = 1,  // shows word menu text, advances to WaitingPcm
    WaitingPcm = 2,  // waiting for PCM (or 3000-frame/50s timeout)
    Closing    = 3,  // waiting for word menu close
};

constexpr int kLecturePcmTimeoutFrames = 3000;  // 50s at 60fps

// Lecture runtime state (DAT_006d42bc/DAT_006d42c0 and friends).
// LectDispFlg: per-hint-ID "already shown" flags (64 bytes, resolved from
// LectDispCheck at 0x1c73c8 — see lecture.h).
struct LectDispFlg {
    static constexpr int kSize = 64;
    uint8_t flags[kSize] = {};
    bool shown(int hintId) const {
        if (hintId < 0 || hintId >= kSize) return false;
        return flags[hintId] != 0;
    }
    void setShown(int hintId) {
        if (hintId >= 0 && hintId < kSize) flags[hintId] = 1;
    }
    void reset() {
        for (int i = 0; i < kSize; i++) flags[i] = 0;
    }
};
struct LectureState {
    LectureMode mode = LectureMode::Inactive;  // DAT_006d42bc
    int lectureId = 0;
    LectureType lectureType = LectureType::Info;
    int dispCount = 0;       // DAT_006d42c0 — display/wait frame counter
    int dispMaxCount = 60;   // display duration before advancing to WaitingPcm

    int stoplectType = -1;   // StoplectType: -1=unset, 0 or 1 per entryStopLecture
    bool entryRunStartFired = false;   // EntryRunStartLect::flg
    bool stopApproach10mShown = false; // LectDispFlg for 0x5f (StopTrainLect_Check10m)
    bool introActive = false;   // G11: full-screen lecture text is up
    int  introPage = 0;         // 0..2: text pages before the run starts
    int  introFrames = 0;       // G11: min-display frame counter per page
                                // (BLOCK_I: pages advance only after 30 f)
    bool wordMenuOpened = false;  // the Displaying entry armed the word-menu
                                  // bubble (procLecture state 1's one-shot
                                  // open; reset by entryLecture/endRun)
    LectDispFlg dispFlags;    // per-hint-ID "already shown" flags (64 bytes)
};

// ── Join/coupling state (G7, mainFunc[11] joinMapFunc) ──
// The original's coupling sequence: the two-train join diagram has the
// player bump the lead unit at 2-6 km/h (bonus type 39) and stop 2.75-3.26 m
// short of the coupling marker (bonus type 41); endmode 6 completes the
// route. The clean-room walk reproduces the judgment + completion; the
// runtime entry flag comes from the diagram (DiagramSchedule::joinDiagram).
struct JoinState {
    bool active = false;
    int step = 0;            // 0 approach cue, 1 judged, 2 complete
    int frame = 0;
    float arrivalSpeed = 0.0f;   // speed captured at the final stop (km/h)
    bool hornBonusGiven = false; // BLOCK_F 0x28: 10 pts once if the horn
                                 // sounded during the coupling approach
};


// ── EndRunLecture chain state (BLOCK_I_TUTORIAL.md §5.5/§8) ──
enum class EndRunLectStep : int {
    Inactive = -1,
    StopCtl = 0,     // case 0: freeze time + stop-type lecture
    RunEnd = 1,      // case 1: end-run lecture (stoplectType != 0)
    WaitEnter = 2,   // case 2: BGM + Enter-key wait (<=60 frames)
    EndLect2 = 3,    // case 3: end-run lecture 2 (0x6e)
    FadeOut = 4,     // case 4: outSpSign + fade to menu
};
struct EndRunLectState {
    EndRunLectStep step = EndRunLectStep::Inactive;
    int frame = 0;         // Enter-key wait counter (case 2)
    bool bgmFired = false; // the 0x8b7 BGM fired exactly once
};

// ── Replay menu state (BLOCK_C_MENU.md C7, procReplayMenu 0x1fbe08) ──
struct ReplayMenuState {
    int  diano = 0;            // replay_diano: diagram under selection
    int  startSta = 0;         // start handle (replay_atarrow[0])
    int  endSta = 1;           // end handle (replay_atarrow[1])
    int  stationCount = 0;     // replay_states._24_4_
    int  windowCursor = 0;     // replay_states._20_4_ (windowed cursor)
    int  visibleRows = 5;      // rows on screen at once
    int  exitReason = 0;       // replay_states._8_4_: 1 = confirm, 2 = cancel
    bool active = false;
};

// ── Options screen state (BLOCK_C_MENU.md C1 subproc 1, disp_play) ──
enum class OptionRow : int {
    DispX = 0, DispY = 1, Voice = 2, Bgm = 3, Pcm = 4,
    Driver = 5, Se = 6, Mytrain = 7, Autosave = 8, Count = 9,
};
struct OptionsState {
    bool active = false;          // disp_play session in progress
    bool previewArmed = false;    // one-shot preview BGM on entry
    int  row = 0;                 // current row (OptionRow)
    int  dispX = 0;               // live copies (dispadjman live/backup)
    int  dispY = 0;
    int  dispXBk = 0;             // backup copies for cancel/revert
    int  dispYBk = 0;
    int  sliderBgm = 15;          // slider values (0..20), live
    int  sliderPcm = 15;
    int  sliderDriver = 15;
    int  sliderSe = 15;
    int  sliderMytrain = 15;
    bool voiceDisabled = false;   // +0x20
    bool autosave = false;        // +0x48
    bool dirty = false;           // any live field diverged from optiondata
};

// ── Memory-card state (BLOCK_A_PLATFORM.md A5) ──
enum class MCardStatus : int {
    None = 0,          // no card / not checked
    Exist = 1,         // checkMCardExist success (card present)
    Ok = 3,            // checkMCard success / post-save OK
    DirOk = 4,         // checkMCardDir success (directory present/created)
    Removed = 0xB,     // card removed mid-session (McmSaveAsk decline path)
};
struct CardCheckState {
    int mde = 0;                 // machine state
    int ticks = 0;
    void reset() { mde = 0; ticks = 0; }
};
struct SaveCardState {
    MCardStatus status = MCardStatus::None;
    CardCheckState checkExist;   // checkMCardExist -> Exist(1)
    CardCheckState checkCard;    // checkMCard -> Ok(3)
    CardCheckState checkDir;     // checkMCardDir -> DirOk(4)
    enum class WizStep : int {
        None = 0, Ask = 1, Dir = 2, Icon = 3, Save = 4, Done = 5,
    };
    WizStep wiz = WizStep::None;
    int wizTicks = 0;
    std::string savePath = "/var/lib/save/SaveReg.xml";  // injectable
};

// ── Gameplay-triggered sound events (BLOCK_K_SOUND.md controlGameSe family) ──
// Symbolic markers, not resolved numeric SE IDs — BLOCK_K_SOUND.md documents
// these mechanical-SFX loops' trigger *conditions* precisely (controlBrakeSquealSe's
// G-sensor/speed/window gate) but never resolves the DAT_*/CSWTCH_* volume-curve
// and per-train-type-table constants their audio *content* selection needs, nor a
// public numeric SE-ID for this internal per-slot voice-control-array family
// (gamese_ctlBrakeSqueal etc. are channel-slot indices, not asset IDs). The audio
// layer (main.cpp/sdl2_audio.h) is expected to map these markers to real assets
// once that data is available; this only carries the (fully resolved) trigger
// condition, not the (unresolved) content/volume selection.
enum class GameSeEvent : int {
    BrakeSqueal = 0,  // controlBrakeSquealSe: gsensor>=10, speed!=0, 301-frame window
    DepartureBell,    // first Departure sequence completed (playable slice)
    ArrivalChime,     // stop-line judged at a station (playable slice)
    Penalty,          // any penalty applied (score.penaltyAccum changed)
    Horn,             // driver horn key (X) pressed — on_seHorn: gamese code 100,
                      // engine-type-6 set (DALPlaySound's 100 special case) →
                      // SeTrain06100.asn; sustain + fadeout beneath on_seHorn
    HornRelease,      // horn key released — fadeout_seHorn: stop/ramp the held
                      // horn channel instead of cutting it abruptly
};

// controlBrakeSquealSe's trigger gate (BLOCK_K_SOUND.md): entirely G-sensor-driven,
// not tied to brake-lever/notch state. Edge-triggered on channel activation; the
// 301-frame window re-arms it (so a sustained hard-brake event can fire again if
// it outlasts the window) rather than firing once forever. Returns true exactly
// on the frame a new squeal event should be queued.
inline bool checkBrakeSquealTrigger(float gsensor, float speed, int& activeFrames,
                                     bool& channelActive) {
    if (gsensor >= 10.0f && speed != 0.0f) {
        bool justActivated = false;
        if (!channelActive) {
            channelActive = true;
            activeFrames = 0;
            justActivated = true;
        }
        activeFrames++;
        if (activeFrames >= 301) {
            channelActive = false;  // window expired, re-arm
        }
        return justActivated;
    }
    channelActive = false;
    activeFrames = 0;
    return false;
}

// ── Horn control (BLOCK_F_SCORE.md, resolved from disassembly of controlHorn at 0x1bb80c) ──
// controlHorn checks getPlayKey bits for the horn input, then dispatches
// controlHornSe (0x1e0104) to play the horn SE. The horn key is bit 0x26a8
// in the play-key state (0x6d70a8 + offset). The SE voice slot is managed
// by the audio mixer (slot index 0x290 = horn SE, 0x2a0 = brake squeal SE).
// Horn SE IDs (resolved from controlHornSe at 0x1e0104):
//   0x1e0104 loads SE from [r4 + 0x248] (horn SE slot), plays via SePlay.
//   If [r4 + 0x258] is nonzero and [r4 + 0x25c] is nonzero, it stops the
//   current horn and starts a new one. The SE ID is stored at [r4 + 0x248].
constexpr int kHornPlayKeyId = 0x26a8;  // play-key bit for horn (from controlHorn)
constexpr int kHornSeVoiceSlot = 0;      // voice slot for horn SE (slot 0)
constexpr int kBrakeSquealSeVoiceSlot = 1; // voice slot for brake squeal SE (slot 1)

// ── Brake squeal SE volume-curve constants (resolved from controlBrakeSquealSe at 0x1e0344) ──
// controlBrakeSquealSe uses a speed threshold (DAT_001e045c) and a speed-to-volume
// scale (DAT_001e0460) to compute the brake squeal volume from the current speed.
// The per-train-type table is CSWTCH_2215[trType] (a per-train-type squeal volume table).
// From disassembly:
//   0x1e034e: ldr r3, [r4, #0x290] — load horn SE slot (0x6d6068 + 0x290)
//   0x1e0356: ldr r3, [r4, #0x2b0] — load brake squeal active frame counter
//   0x1e036c: vldr s15, [r4, #0xf0] — load current speed
//   0x1e042a: vldr s14, [pc, #0x30] — load speed threshold (resolved to 10.0 from the literal pool)
//   0x1e0438: movwgt r5, #0x3fff — volume scale (0x3fff = 16383, scaled to 0x3fff/0x8002 * speed)
// The squeal volume is: speed * volumeScale, capped at 0x3fff (16383), stored at [r4 + 0x2a0].
constexpr float kBrakeSquealSpeedThreshold = 10.0f;   // DAT_001e045c: speed below which squeal triggers
constexpr float kBrakeSquealVolumeScale   = 0.5f;     // DAT_001e0460: speed-to-volume scale (0x3fff/0x8002)
constexpr int   kBrakeSquealMaxVolume      = 16383;    // 0x3fff: max squeal volume (scaled)
// Per-train-type squeal volume table: CSWTCH_2215[trType] (from controlBrakeSquealSe)
// Each entry is a float32 volume multiplier per train type (0=Yamanote, 1=Chuo, 2=Osaka, 3=Tokaido)
constexpr float kCSWTCH_2215[4] = {
    1.0f,  // Yamanote (train type 0)
    1.0f,  // Chuo (train type 1)
    1.0f,  // Osaka (train type 2)
    1.0f,  // Tokaido (train type 3)
};

// ── controlHorn input binding (resolved from controlHorn at 0x1bb80c) ──
// controlHorn checks play-key bit 0x26a8 (horn key), then dispatches controlHornSe.
// The horn is triggered by getPlayKey() bit 0x26a8 (key index 0x26a8 in the play-key
// state at 0x6d70a8). When the horn key is pressed, controlHornSe plays the horn SE
// (slot 0x290 in the audio state). When released, the horn SE is stopped (slot set to -1).
// The horn SE ID is stored at [r4 + 0x248] and played via SePlay.
// gamese_ctlHorn (0x1e0104) manages the horn SE voice: on key press, play SE;
// on key release, stop SE. The SE voice slot is 0x290 (horn) and 0x2a0 (brake squeal).
inline int getHornPlayKey(uint32_t playKeys) {
    return (playKeys >> 0) & 1;  // bit 0 of play-keys state (horn key)
}
}  // namespace dgf
