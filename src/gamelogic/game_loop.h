// game_loop.h — Game loop and 12-mode state machine (clean-room reimplementation of Block B).
// Spec: BLOCK_B_GAMELOOP.md, spec/tables/main_func_dispatch.md, spec/structs/dgf_state_structs.h.
// This is NEW code written against the spec, not decompiled C.
#pragma once
#include "../graphics/vmla.h"
#include <cstdlib>
#include <functional>
#include "core_types.h"
#include "physics.h"
#include "physics_formation_tables.h"
#include "scoring.h"
#include "conductor.h"
#include "graphics/conductor_ui.h"
#include "replay.h"
#include "station_result.h"
#include "stop_inject.h"   // DGF_STOP_INJECT (audit tooling, default off)
#include "../assets/map_data.h"
#include "../graphics/outer_view.h"   // the exterior (ViewType 3) camera macro system
#include "../graphics/view_chain_types.h"   // the plain inputs of the two-point camera chain (exterior / special views)
#include "bg_time_mode.h"
#include "stage_data.h"
#include "../save/save.h"
#include "menu_flow.h"
#include "schedule.h"
#include "taikou_data.h"
#include "taikou_run.h"   // the original other-train run system (default-off DGF_TAIKOU_RUN)
#include "autorun.h"
#include <utility>
#include <vector>
#include <cstdio>

namespace dgf {

// ── ATC wave (2026-09-10): the 0x6d4ce4 navi-icon frame counter
// (0..0xef). physics_seam_mirrors.h (included from main.cpp) binds the
// atc_detail::p_frameCounter slot to it. The tick lives only in the
// _put_eventtrigger epilogue (naviCounterTick below), as in the original
// (BN 0x1d4ae6-0x1d4b06). Defined HERE (not in the seam header) so test TUs
// that drive frames link.
namespace physatc_detail {
inline int32_t naviFrameCounter = 0;
}
// 0x1d4ae6-0x1d4b06 (BN; Ghidra end of 0x1d49bd): the _put_eventtrigger
// epilogue. When GameCondition bit 1 (GameCond::PAUSE, 0x002) is clear the
// counter (0x6d4ce4) steps +1 and wraps to 0 above 0xef.
inline void naviCounterTick(int gameCondition) {
    if ((gameCondition & 0x002) == 0) {                          // BN 0x1d4af0 lsls #0x1e; bmi 0x1d4b08
        const int nf = physatc_detail::naviFrameCounter + 1;     // BN 0x1d4afe adds #1
        physatc_detail::naviFrameCounter = (nf > 0xef) ? 0 : nf; // BN 0x1d4b00 cmp #0xef; 0x1d4b04 movs #0
    }
}

// Application-owned inputs that the original GameTask/ttTrainGo boundary
// reads from the selected route, formation, and live environment.  Table
// pointers are non-owning: the route/data owner must keep the referenced
// views alive for the duration of frame().  Keeping this boundary explicit
// prevents the one extracted AC record from being mistaken for a complete
// route table.
struct PhysicsFrameState {
    TrainPhysicsConfig trainConfig{};
    const MotorPhysicsTables* motorTables = nullptr;
    const BrakePhysicsTables* brakeTables = nullptr;
    BrakeEnvironmentState* brakeEnvironment = nullptr;

    int limCr = 1;                // LimCr_ (0x6d2476): the brake's BrakeFunc_E factor; ttTrainInit sets 1, nothing else writes it
    bool inTunnel = false;        // legacy mirror; the live flag is GameState::inTunnel (setTunnelFlg)
    int weather = 0;
    float gradeResist = 0.0f;     // CurveGradeRegist outputs of this frame (kgf/t): grade (ttTrainGo local_48) and curve (Rc 0x6d2478)
    float curveResist = 0.0f;
    float acceleUp = 0.0f;
    int direc = 0;
    bool atsEmergency = false;
    bool emergencyBrakeMode = false;
};

// ── _ViewCant one-pole low pass (GameViewProc @0x001dc358 lines 380-385) ──
// One frame of the cab camera's cant smoothing, verbatim from the ARM
// decompilation:
//     fVar15 = trRilGetRouteCantAngle(...) * DAT_001dc720;   // = pi/180
//     if (_RunDir < 0) fVar15 = -(fVar15 * 0.5);
//     _ViewCant = (_ViewCant + _ViewCant * 6.0 + fVar15) * 0.125;
//     (the "prev*6" product is the fused vmla.f32 s15,s15,s13 @0x1dc79a,
//     s13 = 6.0 — ONE rounding, not the two-rounding prev + prev*6; the
//     port uses dgf::vmlaf(previous, 6.0f, previous) — GameViewProc_groundtruth.md
//     item 2).
// DAT_001dc720 reads 0x3c8efa36 = 0.01745329424738884; the literal
// 0.017453294f below compiles to exactly those bits.  The identical body
// appears in CompViewCant2 @0x001dd038 line 26 for the conductor camera, so
// the damping curve is shared rather than per-camera.  Named (rather than
// inlined into the tick) so the RunDir half-scale-and-negate and the 7/8
// pole can be asserted directly -- see tests/scene_camera_test.cpp.
//
// The reverse case is NOT a symmetric mirror: running backwards both HALVES
// and negates the cant, so the steady state is -0.5x the forward one.  That
// asymmetry is the part a naive "just flip the sign" port would lose.
inline float viewCantStep(float previous, float cantDegrees, int runDir) {
    // The literal-pool float at 0x1dc720: exactly 0x3c8efa36
    // (= 0.01745329424738884; the shorter decimal literal is 1 ULP off).
    float f = cantDegrees * 0.01745329424738884f;
    if (runDir < 0) f = -(f * 0.5f);
    return (dgf::vmlaf(previous, 6.0f, previous) + f) * 0.125f;
}

// Optional route-position seam for the clean-room moveMap equivalent. The
// binding and its authored data are owned by the selected route/area loader;
// GameLoop only borrows the view for the duration of frame processing.
struct RouteFrameState {
    const AreaRouteBinding* binding = nullptr;
    RoutePosition position{};
    int currentPoint = 0;
    float positionXYZ[3] = {0.0f, 0.0f, 0.0f};
    bool hasPositionXYZ = false;
    bool traversalFailed = false;
};

// ── Game state (the clean-room's own layout, not the binary's addresses) ──
// ── Event pipeline state (EVENT_TAG pipeline, event_system.h) ──────────────
// Mirrors the original's _EventList/_Event*List/cursor block (0x6d2f..,
// 0x6d30d0..) without the binary's contiguous-array layout: per-group
// vectors with a -1 sectionIndexOrUse sentinel appended (checkEventListUse).
struct EventState {
    std::vector<EventTagEntry> normalized;   // _EventList (all eligible tags)
    std::vector<EventTagEntry> groups[4];    // game/sound/effect/taikou lists
    int  groupCount[4] = {0, 0, 0, 0};       // _Event*Max
    int  cursor[4] = {0, 0, 0, 0};           // front cursors (_EventPoint)
    int  backCursor[4] = {0, 0, 0, 0};       // back cursors (_EventPointBack)
    int  roofTop = -1;                       // roofEventTop (Effect 0xb4..0xb7)
    int  spdTop = -1;                        // spdEventTop (Game speed band)
    int  atcTop = -1;                        // atcEventTop (Game ATC band)
    int  stationEvents[32][4];               // MakeStationEvent anchors
    int  stationCount = 0;
    float runStartChain = 0.0f;              // chain meters at the run start
    int   hornPromptArmed = 0;  // hide-horn prompt (0x30..0x34 dispatch):
                                // armed at the event, window until the end
    int   hornPromptVisible = 0; // selector 0x30 = the VISIBLE/guide horn
                                 // (bonus 0x21, no hide window — binary
                                 // controlHorn mode 1); 0x31..0x34 = the
                                 // hidden window (0x20 + judge distance)
    float hornPromptEnd = 0.0f; // chain-relative position where the window
                                // expires (event pos + judge distance)
    bool built = false;
    // The original's cursor walk (checkEventFunc_sub 0x1bb128 / checkEventFunc 0x1bb3f4, Ghidra + Binary Ninja): an event that is not
    // reached yet ends the call with the cursor unchanged, the sentinel stops the cursor, and a fired event is never re-read. Set by
    // build() when the event frame starts on the original's own list (DGF_EVENT_FRAME + DGF_EVENT_PRIME, the defaults); the legacy
    // 'ring pointer' (skip ahead + wrap to the head, which re-fires every passed event once per ~100 frames) stays for the knobs-off path.
    bool monotoneCursor = false;
    // The reversed event frame (event_system.h build: DGF_EVENT_FRAME + a point-to-point stage direction 0 run):
    // t.pos holds the distance AHEAD of the run start (t.pos = runStartChain - m), so the navi walk
    // (_spnavi_inittag/_spnavi_getnexttag/naviWalkDist) measures d = pos - runPos and walks the list head-first.
    bool posReversed = false;
    // EVENT_TAG +4 (section_index_or_use) of the group lists carries trEvSetEventDist's section (0x210060, run by setEvent 0x1ed7c8 before trEvInitMainEventGrpTable 0x1c18e4 copies it into
    // the four group lists) and _NowSection 0x6ec174 (written only by trStSetMainStationEvent 0x20e870: run start / leg start / Continue / station pass) gates the game (0) and taikou (3)
    // groups' cursor advance. Set by atsComputeMeta when the sections of the lists are known (DGF_EVENT_SECTION, default on).
    bool sectionsValid = false;
    // The event scan compares in the original's absolute float32 frame (event_system.h evRunPosAbs / evTagPosAbs): EVENT_TAG +0x18 and _RunPos = _StopPos - DistStop. Set by atsComputeMeta.
    bool absFrame = false;
    // trEvCheckEventI 0x1c1fb4: a station pass (eventPassLine == 1: changeStation(1, ..)) returns from the frame's event pass BEFORE checkEventFunc(0..3). The port's pass step runs at the
    // end of the sim frame, so the flag skips the next frame's checkEventFunc calls (the event pass of the next frame is the original's one of the pass frame).
    bool passSkipNext = false;
};

// The per-sprite record in the spBuff pool (0x78 stride). Resolved from the
// original's __sortsprite type (120 bytes). Named fields are those the renderer
// (ALSpriteDrawGLESS::Draw) and entrySprite/entrySprite1 touch; the gaps preserve
// the byte-exact layout so the spSearch wrap and the pool stride stay correct.
struct SortSprite {
    uint32_t  gap0;        // +0x00
    int32_t   active;      // +0x04 (0 = free slot)
    int32_t   field08;     // +0x08  (regsprite.field04)
    uint32_t  flags;       // +0x0c
    void*     win;         // +0x10  (H_WIN*)
    uint32_t  gap14;       // +0x14
    int32_t   field18;     // +0x18  (regsprite.field08)
    int32_t   field1c;     // +0x1c  (regsprite.field0c)
    int32_t   width;       // +0x20  (TXM_HEAD.width0)
    int32_t   height;      // +0x24  (TXM_HEAD.height0)
    uint32_t  corners[10]; // +0x28  (4 corner pairs + 2 zero)
    void*     tex;         // +0x50  (TXM_HEAD*)
    uint32_t  crop[9];     // +0x54  (crop + field08/field0c mirror)
};


// The caller-built param block (44 bytes). Resolved from the original's
// _regsprite type. entrySprite reads these to fill a __sortsprite slot.
struct RegSprite {
    uint32_t  flags;       // +0x00 (bit 0 = crop mode; always set by entrySprite)
    int32_t   field04;     // +0x04 -> SortSprite.field08
    int32_t   field08;     // +0x08 -> SortSprite.field18/crop[6]
    int32_t   field0c;     // +0x0c -> SortSprite.field1c/crop[7]
    int32_t   field10;     // +0x10 -> SortSprite corners (y)
    int32_t   field14;     // +0x14 -> SortSprite corners (x)
    int32_t   cropWidth;   // +0x18
    int32_t   cropHeight;  // +0x1c
    int32_t   field20;     // +0x20 -> SortSprite.crop[2]
    int32_t   field24;     // +0x24 -> SortSprite.crop[3]
    int32_t   field28;     // +0x28 -> SortSprite.crop[4]
};
static_assert(sizeof(RegSprite) == 44, "RegSprite is 44 bytes");

// scoresubj (0x6d4dcc) - the score-objective icon queue. A 24-slot
// structure-of-arrays (SoA): each field is a 24-element array and
// procScoresubj strides 4 bytes/slot (the compiler's SoA access pattern,
// field base offsets 0x0/0x60/0xc0/0x120/[0x180]/0x1e0/0x240). Each slot
// has an alpha-fade state machine (0 hidden, 1/4 fade-out, 2/3 fade-in with
// a 0xb3-frame hold, default hold) driven by gameSpAnim; the computed alpha
// (high byte) is written to the 4 quad-vertex colour words (+0x30/0x38/0x40/
// 0x48) of two records (recA/recB) per slot. count (0x6d506c) is the live
// slot count; done24 (0x6d5070) is cleared when 24 slots finish fading.
struct Scoresubj {
    int   state[24] = {0};   // +0x00 (0x6d4dcc)
    int   fade[24] = {0};    // +0x60
    int   decay[24] = {0};   // +0xc0
    void* cond[24] = {};     // +0x120 (reads +0x34)
    void* pad[24] = {};      // +0x180 (not read by procScoresubj/outScoresubj)
    void* recA[24] = {};     // +0x1e0
    void* recB[24] = {};     // +0x240
    int   count = 0;         // +0x2a0 (0x6d506c)
    int   done24 = 0;        // +0x2a4 (0x6d5070)
};
// guide (0x6d4988) - the ATC signal-guide 3-slot rotating icon queue. A
// 3-slot structure-of-arrays (SoA): each field is a 3-element array and
// procGuide strides 4 bytes/slot (field base offsets 0x0/0x18/0x24/0x30/
// 0x3c/0x48/[0x54]/0x60/0x6c). Each slot is a state-1..4 fade copy with a
// case-3 countdown/blink (40-frame ramp 0x80->0); the computed alpha (high
// byte) is written to the 4 quad-vertex colour words (+0x30/0x38/0x40/0x48)
// of the 5 records per slot (recs, 0x6d4a00 = guide+0x78). targetRec (+0x60)
// is the record each icon arms (+0x28=0x1c2, +0x24=0x1d9+slot*0x3c, +0x34=0);
// targetPtr (+0x6c) is the countdown-target pointer (its value = the target).
struct Guide {
    int   state[3] = {0};      // +0x00 (0x6d4988)
    int   pending[3] = {0};    // +0x0c (0x6d4994) outGuideAll/inGuideAll pending flags (inGuide picks its variant)
    int   fade[3] = {0};       // +0x18
    int   blink[3] = {0};      // +0x24 (0x80 - the countdown ramp)
    int   countdown[3] = {0};  // +0x30
    int   counter[3] = {0};    // +0x3c
    int   flag[3] = {0};       // +0x48
    void* attach[3] = {};      // +0x54 the slot's SprAttachGroup (initGuide)
    void* targetRec[3] = {};   // +0x60 (arms +0x28/+0x24/+0x34)
    void* targetPtr[3] = {};   // +0x6c the guidedata entry of the slot's icon (inGuide); word 0 is the countdown target
    void* recs[15] = {};       // +0x78 (0x6d4a00), 5 per slot
};


// 0x6d4d40..0x6d4d6c - the reaction (0x1d5ee4 procReaction) schedule/alpha state.
// The reaction STATE (0x6d4d3c, the state machine value 1..4) is the separate
// GameState::reaction field; this struct holds the rest of the contiguous block.
// States 2/3 cycle a schedule table (tbl, 0x6d4d50, stride 0xc: +0=txm idx,
// +4=duration, +8=total frames, +0xc=last flag (negative = last)); the frame
// counter (0x6d4d44) and entry index (0x6d4d48) track position within the
// table, and a txm head is loaded onto rec3 (rec4 for non-first entries) on
// each entry change (frame==0). The epilogue computes baseAlpha =
// round(gameSpAnim * fade / 128) and per-icon alpha = round(alphatbl[i] *
// baseAlpha / 128), writing the alpha byte onto the 4 colour words (+0x30..
// +0x48, stride 8) of each of the count (0..4) icon records (rec1..rec4).
struct Reaction {
    int   fade   = 0;       // +0x04 (0x6d4d40) fade value (0..0x80)
    int   frame  = 0;       // +0x08 (0x6d4d44) frame within the current entry
    int   entry  = 0;       // +0x0c (0x6d4d48) current schedule entry index
    void* tbl    = nullptr; // +0x14 (0x6d4d50) schedule table pointer
    void* target = nullptr; // +0x1c (0x6d4d58) target record pointer
    void* rec1   = nullptr; // +0x20 (0x6d4d5c) icon 1 record
    void* rec2   = nullptr; // +0x24 (0x6d4d60) icon 2 record
    void* rec3   = nullptr; // +0x28 (0x6d4d64) icon 3 record
    void* rec4   = nullptr; // +0x2c (0x6d4d68) icon 4 record
    int   count  = 0;       // +0x30 (0x6d4d6c) icon count (0..4)
};


// 0x6d4a40..0x6d4a5c - the intro-text overlay (0x1d00f8 procIntroduction) state.
// A 128-frame (0x80) linear fade: state 2 (fade-in) counts frame +1/frame up to
// 0x80 then latches state 3; state 4 (fade-out) counts frame -2/frame, and when
// it crosses below 0 sets frame=0, state=1, and the 0x80000000 hidden bit on the
// 4 text records (+0xc each). States 1/3 (and 0) hold the frame. Each frame the
// epilogue writes alpha = floor(gameSpAnim*frame/128) (floor, not round - the
// product is always >= 0) into the high byte of the 4 quad-vertex colour words
// (+0x30/0x38/0x40/0x48) of all 4 records. The mode word (state) is the block's
// +0x00; rec0..rec3 are the 4 intro-text sprite records (created by inIntroduction).
struct Intro {
    int   mode   = 0;         // +0x00 (0x6d4a40) state word (0/1 hidden, 2 in, 3 held, 4 out)
    int   frame  = 0;         // +0x04 (0x6d4a44) fade frame counter (0..0x80)
    int   pad    = 0;         // +0x08 (not read by procIntroduction)
    void* rec0   = nullptr;   // +0x10 (0x6d4a50) intro text record 0
    void* rec1   = nullptr;   // +0x14 (0x6d4a54) intro text record 1
    void* rec2   = nullptr;   // +0x18 (0x6d4a58) intro text record 2
    void* rec3   = nullptr;   // +0x1c (0x6d4a5c) intro text record 3
};




// procKiraStar (0x1d7c08) walks 2 struct-of-arrays instances, stride 0x204:
// B0 = 0x6d508c (_ZL8kirastar), B1 = 0x6d5290; end literal *(0x1d7dd8) =
// 0x6d54f4. Field ORDER mirrors the original exactly (original B-relative
// offsets in the comments). NOTE: on 64-bit the widened pointers add padding
// after the +0x20 int block, so sizeof(KiraStar) != 0x204 — the port is
// named-member access only (the 0x204 stride belongs to the original's
// 32-bit memory image); do NOT static_assert the size.
struct KiraStar {
    int   mode = 0;            // +0x00: 0/1 idle, 2/3 spawning/active, 4 drain
    int   originX = 0;         // +0x04 spawn origin x
    int   originY = 0;         // +0x08 spawn origin y
    int   spreadX = 0;         // +0x0c getRandom() arg for x
    int   spreadY = 0;         // +0x10 getRandom() arg for y
    int   kind = 0;            // +0x14 index into maxno[]/size[]/palette
    int   spawnGate = 0;       // +0x18 vs maxno[kind]/2 -> getRand(8|0x20)
    int   durationLimit = 0;   // +0x1c (>= 0 gate; <= counter -> mode 4)
    int   durationCnt = 0;     // +0x20 incremented each active frame
    void* sprite[24] = {};     // +0x24..+0x83 per-slot sprite records
    int   alpha[24] = {};      // +0x84..+0xe3 (0x80 on spawn; __drawstar decay)
    int   spawned[24] = {};    // +0xe4..+0x143 (1 = live, blocks re-spawn)
    float fx[24] = {};         // +0x144..+0x1a3 drift accumulator (__drawstar)
    float fy[24] = {};         // +0x1a4..+0x203
};

struct GameState {
    // Map dispatch
    MainMapMode mainMapMode  = MainMapMode::Init;
    MainMapMode mainMapModeBk = MainMapMode::Init;
    int endmode = 0;
    // The End entry's leg-advance marker (the port's setEndMapMode(0)
    // disambiguation): endMapFunc's case 0 (changeStation(0, station+1) ->
    // the next leg) is only reached from the conductor's ConductDoorFunc
    // exit fade chain; the walk's final hand-off enters End with the
    // default endmode and must NOT re-arm a leg.
    bool endLegAdvance = false;
    // The frame that just ran was a hand-over WAITING frame of GameTask 0x1e718c (mainMap() returned 0: no ttTrainGo .. GameViewProc .. RendMap .. procGameSp .. procSprShade block, only
    // ttDelayTask(1)): the End mode's frames C and D after the game-over Continue / the pause restart (gamelogic/end_hold.h) and the station-result walk's C and D (station_result.h
    // walkFrameIsActive). Set by those mode entries when they return 0, cleared at the start of every GameLoop::frame(); the host's per-frame tail (main.cpp: DispFallRain, drawEffectAll,
    // the HUD's procGameSp family, procSprMove / Attach / Shade) is skipped on such a frame (DGF_HANDOVER_TAIL=0 runs it as before). The sprite lists keep their records: the
    // original's draw task presents the retained sprites every frame, only the state updates are missing.
    bool handoverWait = false;

    // Condition flags
    int gameCondition   = 0;  // copy of GameConditionBk each frame
    int gameConditionBk = 0;  // source of truth

    // Overrun protection (BLOCK_H eventStopLine)
    int  signalSystem = 0;          // dia_status+0x00: 0=ATC, nonzero=ATS
    int  overRunAtsFlg = 0;         // blew past the line ≥ 50 m: the
                                    // ATC/ATS stop fired (authority cut)
    int  overRunReactionFlg = 0;    // −30..−50 m overrun reaction (once)

    // Game mode
    GameMode gameMode = GameMode::Driver;

    // Train state
    TrainState train;
    SpeedLimitSystem speedLimits;
    float limNext[3] = {0.0f, 0.0f, 0.0f};   // lim_n_0[0..2] (0x6d2e30): the next-limit sources (setCommonSpeedLimNext 0x1bdde4: 0 = posted-limit announce, 1 = ATC, 2 = ATS)
    PhysicsFrameState physics;
    PhysicsOutput lastPhysicsOutput{};
    RouteFrameState route;
    EventState evt;                 // EVENT_TAG pipeline (event_system.h)

    // Score
    ScoreStatus score;

    // Persisted player progression (credits, diagram unlock/clear state, options).
    // Owned here so menu subprocesses (trainbuyq_choice, saveload_choice, ...)
    // can read/write it directly — see menu_subproc.h.
    SavePayload save;

    // Time (gameStatus+0x314/+0x318)
    int currentTime   = 0;  // gameStatus+0x314 (seconds)
    int scheduledTime = 0;  // gameStatus+0x318 (seconds)
    int timecnt       = 0;  // TimeCtl frame counter (0..59)
    int nowHour = 0, nowMin = 0, nowSec = 0;  // TimeCtl derived clock display
    // PassNow / PassArv / PassCnt (InitTimeCtl(0) 0x213630, TimeCtl 0x2137ec): after a PASSED station (a mode-0 row) the clock widget shows, for 300 clock frames,
    // the passed row's scheduled time in its "Arr." row and the clock FROZEN at the passing moment in its "Now" row (setDiatimeInfo(PassArv, &PassNow)); TimeCtl then
    // re-points it at the live clock. passNow == 0: no pass is being shown.
    int passNow = 0, passArv = 0, passCnt = 0;

    // Station
    int stationIndex  = 0;
    int staStart      = 0;  // startMapFunc::StationStart
    int saveStartNowTime = 0;

    // Frame counter
    int sysCount      = 0;  // _SysCount

    // Physics input cache (set by setNochBrake each frame)
    int notch  = 0;
    int brake  = 0;
    int controllerType = 0;  // 0=digital, 2/3=detent, 4=analog

    // Over-speed cooldown (modulo ref-counters — see scoring.h judgeOverSpeed).
    // prevComLim/prevComAtc drive initJudgeOverSpeed: the original clears the
    // counter when the ACTIVE LIMIT CHANGES (controlSpeedLimit), never merely
    // because the train dipped back under it.
    int overSpdCnt = 0;
    int atcOverSpdCnt = 0;
    float prevComLim = -1.0f;
    float prevComAtc = -1.0f;

    // -undead / UndeadFlag: debug no-fail. Never set outside the CLI flag.
    bool undead = false;
    // -unlockall: diagnostic-only diagram-select unlock. The menu law and the
    // route-menu display read it; the save card itself is never written.
    bool unlockAll = false;

    // Combined manner-judgment state machine (judgeGameManner + judgeGSensor,
    // recovered 0x1c69ac/0x1c5eec — see scoring.h MannerJudgeState). Holds the
    // binary's persistent counters for cats 3/6/7/8/10: longStay cnt/frm,
    // roughControl cnt/frm/nchBk/brkBk, stReaccess flg/nchBk, gsensor
    // sysPass/cooldown/flg. Reset (equivalent of judgeGameManner(-1)) at map
    // init / station-stop init.
    MannerJudgeState manner;

    bool openDoorRunTriggered = false;  // cat 5: edge trigger (fires once per violation, not per frame)

    // Pause key state, set by the platform layer each frame (edge-triggered by the
    // caller before assignment — see checkPause/BLOCK_H_WINLOSE.md H5).
    bool pauseKeyPressed = false;

    // ── Native-port mirrors (original data objects; see native_globals.h) ──
    // Per-run state the original binary held in process globals; the native
    // accessor ports resolve through nativeGameSession().
    int  playKey = 0;            // 0x6d5574 plkey — normalized play key mask
    int  playKeyJust = 0;        // 0x6d5578 plkey_just — edge-triggered keys
    int  gameseLowerNeeds = 0;   // 0x6d6158 gamese_lowerneeds.code — SE needs
    int  gameseLowerNeeds1c = 0; // 0x6d6174 gamese_lowerneeds+0x1c — _addviewcant gate
    int  menuTopNeeds = 0;       // 0x6dcb2c menu_topneeds — menu build needs
    void* curMenuWork = nullptr; // 0x219148 menuwk — current menu-work pointer
    void* beginGs = nullptr;     // 0x6d39d0 beginGs — join/restore backup
    char  gameStatusContinueBuf[0x36c] = {};  // 0x6d3664 continueGs snapshot
    void* taikouStopRp = nullptr;       // 0x6d2e84 TaikouStopRp — opposing train
    char  lightinfoData[0x84] = {};  // 0x5c8a00 lightinfo — direction/color (0x84 B)
    int  movieMasterVolume = 100;// 0x567388 _MovieMasterVolume — movie volume
    int  moviecancelOk = 0;      // 0x6cd2a0 moviecancel_ok — dead flag (BLOCK_G)
    int  playlistSeVol = 100;    // 0x567de8 playlistSeVol — PCM SE list volume
    int  soundFadeTarget = 255;  // SoundFade (0x201a79) master-volume target
    int  soundFadeMs = 0;        // SoundFade fade duration (ms)
    // Wave-8 mode-state instance pointers + scalar flags (original globals).
    void* conStates = nullptr;     // 0x1f2d61 get_constates — conductor states
    void* examStates = nullptr;    // 0x1f4809 get_examstates
    void* modelStates = nullptr;   // 0x1faf15 get_modelstates
    void* photoStates = nullptr;   // 0x1fb785 get_photostates
    void* replayStates = nullptr;  // 0x1fc6e9 get_replaystates
    void* taikenStates = nullptr;  // 0x1fe1d1 get_taikenstates
    void* introStates = nullptr;   // 0x1f66b1 get_introstates
    void* lootStates = nullptr;    // 0x1fa529 get_lootstates
    void* movieStates = nullptr;   // 0x1fafb1 get_moviestates
    void* saveloadStates = nullptr;// 0x1fd33d get_saveloadstates
    void* hwinSpBg = nullptr;      // 0x1aa5e9 com_getBgPicWindow — bg window
    void* hwin2D = nullptr;        // 0x1af229 getDefault2DWin — 2D window
    void* icon = nullptr;          // freeIconData (0x1ad6c5) icon buffer
    void* polyBuff = nullptr;      // freePoly (0x1ae629) polygon buffer
    void* spBuff = nullptr;        // freeSprite (0x1b15c1) sprite buffer
    void* sortWin[12] = {};        // CRgetSortMan (0x1af71c) — 12 sort-manager window tokens
    void* endmanageTxm = nullptr;  // freeEndManage/getEndManageTxm (0x1b803d)
    int  dispfade = 0;             // 0x1b7a0d checkFadeMode — display fade state
    int  secFlg = 0;               // 0x1bbc31 getSectionStatus — section flag
    int  atsSig20 = 0;             // 0x1bcfbd getStartSignalType — atsSig+0x20
    int  taikouListNum = 0;        // 0x1bed4d getTaikouList_num
    void* taikouListAddr = nullptr;// 0x1bed59 getTaikouListAddr
    int  strainDemo = 0;           // 0x1bed6d getSTaikouDemo
    int  itemWScore = 0;           // datItem+0x18 (0x6d4258): the double-score flag funcItemWScore raises, checkItemWScore 0x1c5ee0 returns
    int  overTakeFlg = 0;          // 0x1ca711 CheckOverTakeProc
    int  overTakeTblNo = -1;       // 0x6d43bc OverTakeTblNo — matched overtake script entry (0-13)
    void* rainPdbCtl = nullptr;    // 0x1caed9 getRainPdbCtl — rain PDB control
    int  joinTimeMode = 0;         // 0x1d0d25 getJoinTimeMode
    int  speedMeterType = 0;       // 0x1d28b9 setSpeedMeterType
    int  reaction = 0;             // 0x1d5ea1 checkReaction
    Reaction reactionSt;          // 0x6d4d40..0x6d4d6c procReaction schedule/alpha state (state is `reaction`)
    int  spSign = 0;               // 0x6d5074 (spsign) sign mode: 2=entrance, 3=shown, 4=exit
    int  spSignT = 0;              // 0x6d5078 (+0x04) tween counter t (0..0x1e)
    int  spSignSe = 0;             // 0x6d507c (+0x08) SePlay selector (1->SePlay(4), 2->SePlay(0x23))
    void* spSignA = nullptr;       // 0x6d5080 (+0x0c) part A (colour +0x30/38/40/48, scale +0x5c/+0x60, width +0x64)
    void* spSignB = nullptr;       // 0x6d5084 (+0x10) part B (same layout as A)
    void* spSignC = nullptr;       // 0x6d5088 (+0x14) part C (colour +0x1c/+0x28/+0x34/+0x40)
    int  ttMode = -1;              // 0x1daf9d GetTeitsuTeisokuSpMode (TTmode): -1 idle (InitTeitsuTeisoku), 0 InProc, 1 PassPointProc, 2 OutProc
    int  ttDispCnt = 0;            // frames spent in the current ttMode (PassPointProc DispCnt / OutProc dispcnt mirror)
    int  ttModePrev = -1;          // ttMode seen by the previous teitsuModeStep (transition detector)
    float speedKmh = 0.0f;         // _Speed 0x6d2470 in KM/H (getSpeedP): the cell the speed meter HUD binds; train.speed is m/s
    int  userViewType = 0;         // 0x1dc2a1 getUserGameViewType
    int  drawNoch = 0;           // 0x6e17b8 — notch HUD cell
    int  drawBrake = 0;          // 0x6e17bc — brake HUD cell
    // Wave-9 mirrors: map/route/fade/menu/scalar globals.
    void* fadePm = nullptr;        // 0x1e4431 freeStartDemoFade — fade poly manager
    void* replayInfo = nullptr;    // 0x1ec821 freeSReplay
    // Clean-room station-result machinery (shortReplayMapFunc/procSReplay,
    // BLOCK_H): the always-on approach ring + the per-stop result walk.
    StationReplayClip srClip;      // 600-slot route-position ring
    StationResultState srFlow;     // per-stop grade/replay/advance walk
    float srGhostDist = 0.0f;      // last instant-replay ghost position
    float srGhostKmh = 0.0f;       // ghost train speed (render record)
    int   srGhostRoute = 0;
    int   srGhostNotch = 0;        // D6: replay ghost's per-slot play-key
    int   srGhostBrake = 0;        // capture (notch/brake carried by the clip)
    void* mTrainAddr = nullptr;    // 0x1eca89 getMapTrainAddr
    void* routeTableAll = nullptr; // 0x1ed20d getRouteTableAll
    bool resultSkipPressed = false;  // Enter/A edge — advance station result
    bool resultSkipHeld = false;     // Enter/A hold — fast-forward the clip
    uint32_t denconLamps = 0;    // computeDenconLamps() mirror — HUD LED strip
    void* routeBinAddr = nullptr;  // 0x1ed9d1 getRouteBinAddr
    int   readMode = 0;            // 0x1ee39d getLoadMapMode
    int   setMapFlag = 0;          // 0x1ee65d CheckReadMap (_SetMapFlag)
    int   readingMapFlag = 0;      // 0x1ee669 CheckReadingMap
    int   menuNextProc = 0;        // 0x6dca6c menu_get/setNextProc
    int   menuBootNumber = 0;      // 0x6dca68 menu_getBootNumber
    int   controlerNo = 0;         // 0x1f2d69 Set/Get_Contol_no
    int   photono = 0;             // 0x6dce5c Get_Photono
    int   introstepNo = 0;         // 0x6dce48 set_introstep_no
    int   introinitFlg = 0;        // 0x6dce70 set_introinit_flg
    int   saveloadReturn = 0;      // 0x60d858 Set_Saveloadretrun
    int   cameraNo = 0;            // 0x605528 cameraNo — camera index
    void* sprmove = nullptr;       // 0x20da0d freeSprMove
    // nochMax gauge package (getDrawNoch/getDrawBrake/getNochMax/... 0x2005xx)
    struct NochMaxState {
        int dnoch = 0; int dbrake = 0; int nochMax = 0;
        int dbrakeMax = 0; int brakeMax = 0;
    } nochMax;
    int hardBrakeFlg = 0;          // 0x6e17c4 setNochBrake()::hardBrakeFlg: set while the ATC hold (GameCondition bit 8) is active, one-shot release after
    // The physical lever behind the registers. The original's Notch / Brake registers are re-derived from the controller every frame (ReadControl 0x1b633c, before GameTask); setNochBrake's forced path
    // (GameCondition & 0x204: Notch 0, Brake brakeMax) only overrides the registers of that frame, so the lever is back at its physical position the frame the bits clear. The port's keyboard latches the lever in
    // notch / brake themselves: setNochBrakeGate keeps the position here while it forces and gives it back when it stops (main.cpp restores it before the keys are read).
    bool leverForced = false;
    int  leverRawNotch = 0;
    int  leverRawBrake = 0;
    // Wave-10 mirrors.
    int   modelInfoBufferNumber = 0; // 0x195145 ClearModelInfoBuffer
    int   isTransImage = 0;          // 0x1a3509 stopTransImage
    int   restartFlg = 0;            // 0x1a4fa9 auto_onesflg
    int   bgPicR = 0, bgPicG = 0, bgPicB = 0; // 0x1aa719 com_setBgPicRGB
    int   creditInfoCount = 0;       // 0x1aad81 setCreditInfo
    void* creditInfoPtr = nullptr;   // 0x1aad81 setCreditInfo
    int   explmsg = 0;               // 0x1ab959/0x1ab969 explain-message state
    int   pnpNotch = 0;              // 0x1b711d ReadPnPNotch
    int   pnpBrake = 0;              // 0x1b712d ReadPnPBrake
    void* dispadjDecideSound = nullptr;  // 0x1b79a1 soundDispAdjust hooks
    void* dispadjFrameCounter = nullptr; // 0x1b79a1
    int   airBrakePress = 0;         // 0x1b9135 getAirBrakePress
    int   trainRc = 0;               // 0x1b9d25 getTrainRc
    int   flareDispFlg = 0;          // 0x2118d5 SetFlareDispFlg
    int   timeInitFlg = 0;           // 0x2135c9 InitTimeFlg
    int   timePassFlg = 0;           // 0x213935 GetTimePassFlg
    int   timeCtlMode = 0;           // 0x213961 GetTimeCtlMode
    int   stopNowTime = 0;           // 0x2139e9 GetStopStationTime
    int   prevProc = 0;              // 0x6f0410 getPrevProc
    int   nextProc = 0;              // 0x6f040c setNextProc/getRsevProc
    int   rsevProc = 0;              // 0x6f0414 setRsevProc
    int   curProc = 0;               // 0x213a39 getCurProc (2=GameTask, 3=MenuTask)
    int   trainNo = 0;               // 0x219cdd Get/Set_TrainNo (train_senno)
    int   titleRetFlg = 0;           // 0x219cf5 Title_Retflg
    void* stationList = nullptr;     // 0x20ed51 trStDeleteMainStationTable
    float runPos = 0.0f;             // 0x1bb229 getRunPos (_RunPos)
    float distNext = 0.0f;           // 0x1bb2b9 getDistNext
    float teitsusokuDist = 0.0f;     // 0x1c13d5 GetTeitsusokuDist
    void* lifeInfoPtr = nullptr;     // 0x1d0fd9 setLifeInfo
    int   lifeInfoVal = 0;           // 0x1d0fd9
    int   gameSpFlg = 0;             // 0x6d4ba4 onGameSp/offGameSp
    int   gameSpAnim = 0;            // 0x6d4ba0 speed-meter/title fade (±4/frame, clamp 0..0x80)
    int   atcFlash = 0;              // 0x6d4be4 resetAtcFlash
    int   itemFlash = 0;             // 0x6d4be8 initItemFlash
    // procSpeedMeter (0x1d30a9) — the per-frame speedometer HUD state.
    float speedValA = 0.0f;          // 0x6d4bcc the main speed value
    float* speedValB = nullptr;      // 0x6d4bfc the optional speed value (if smaller)
    int   spFadeState = 0;           // 0x6d4bf0 the fade state (1-4)
    int   spFadeVal = 0;             // 0x6d4bf8 the fade value (0..0x80)
    void* spGamePtr = nullptr;       // 0x6d4c08 the game state (reads +0x34)
    void* spFadeCb = nullptr;        // 0x6d4c00 the fade callback
    int   speedMeter = 0;            // the train type ID (digit style)
    int   spDigitA = 0;              // 0x6d4bdc the digit value A
    int   spDigitB = 0;              // 0x6d4be0 the digit value B
    int   spDigitCount = 0;          // 0x6d4c50 the digit count
    void* spAlphaTbl = nullptr;      // alphatbl the alpha table
    void* spLimspno = nullptr;       // limspno the limit speed numbers
    void* spBasePtr = nullptr;       // 0x6d4c04 the base pointer (DAT_006d4c04[3])
    void* spDigitRec = nullptr;      // 0x6d4c0c the digit records
    void* spDigitTex = nullptr;      // 0x6d4c20 the digit texture offsets
    void* gameSpMan = nullptr;       // gamespman the sprite manager
    void* spManTxmBig = nullptr;     // 0x6d4b98 = gamespman+0x04 (gamespman is a 20-byte object at 0x6d4b94) the digit/unit TXM package (__update_distmeter: digits 0x15-0x1d, unit 0x20/0x21); [REVISIT] (reviewed 2026-09-12) the +4 binding
    void* spWarnBase = nullptr;      // 0x6d4c3c the warning icon base

    // procDiatime (0x1ce161) + procDist (0x1cecc9) — the draw-time / distance
    // meter HUD. The original keeps each as a contiguous 32-bit block; the port
    // mirrors the field order with pointers widened to void* (64-bit).
    int   diatime = 0;              // 0x6d4890 (diatime) the fade state (1-4); in/freeDiatime, outDiatime
    int   diatimeVal = 0;           // 0x6d4894 the fade value (0..0x80)
    int   diatimeClockFlag = 0;      // 0x6d48a0 (+0x10) clock-A recompute flag (setDiatimeInfo)
    int   diatimeTime = 0;           // 0x6d48a4 (+0x14) current time, seconds (setDiatimeInfo)
    void* diatimeSchedPtr = nullptr; // 0x6d48a8 (+0x18) schedule-time pointer (setDiatimeInfo)
    void* diatimeHudPtr = nullptr;  // 0x6d48b0 the clock structure (flag +0x34)
    void* diatimeObjarr[18] = {};   // 0x6d48b4..0x6d48fb the record pointer array
    int   diatimeCount = 0;         // 0x6d48fc the record count
    int   distmeter = 0;            // 0x6d4900 (distmeter) the fade state (1-4); in/freeDist, outDistInfo
    int   distVal = 0;              // 0x6d4904 the fade value (0..0x80)
    int   distMode = 0;             // 0x6d4908 the display mode (__update_distmeter: approach-state switch)
    int   distStationId = 0;        // 0x6d490c the next-station id (getStationTxmNo arg)
    int   distLineId = 0;           // 0x6d4910 the next-station line id (getStationTxmNo arg)
    float distThreshold = 0.0f;     // 0x6d4914 the approach/overshot threshold (float)
    void* distLivePtr = nullptr;    // 0x6d4918 the live distance float pointer
    void* distPosPtr = nullptr;     // 0x6d491c the digit position block (writes +4..+0x54)
    void* distPtr = nullptr;        // 0x6d4920 the target (reads +0x34)
    void* distObjarr[8] = {};       // 0x6d4924..0x6d4943 the record array (8 records)
    int   distCount = 0;            // 0x6d4944 the record count

    // procGSensor (0x1cf2a5) — the G-sensor shock-gauge HUD. State block at
    // 0x6d4958: mode +0x00, val +0x04, a live shock-value pointer +0x0c
    // (dereferenced as a float for __update_shockgauge), a gauge structure
    // pointer +0x1c (flag at +0x34), three record pointers +0x20..+0x28, and
    // count +0x2c.
    int   gsensorDisp = 0;          // 0x6d4958 (gsensorDisp) the fade state (1-4); in/freeGSensor
    int   gsensorVal = 0;            // 0x6d495c the fade value (0..0x80)
    void* gsensorShockPtr = nullptr; // 0x6d4964 live shock value (float, states 2/3)
    void* gsensorHudPtr = nullptr;   // 0x6d4974 the gauge structure (flag +0x34)
    void* gsensorRec[3] = {};        // 0x6d4978..0x6d4980 three sprite records
    int   gsensorCount = 0;          // 0x6d4984 the record count

    // procNavi (0x1d39ed) — the navigation-events strip HUD leaf. State block
    // at 0x6d4ca0 (navisys): mode +0x00 (1=fade-out disarm, 2=manual scroll,
    // 3=auto scroll, 4=fade-down), fade +0x04, scroll wrap modulus +0x10, a
    // live scroll-position float pointer +0x14, a widget pointer +0x1c (flag
    int   navisys = 0;               // 0x6d4ca0 (navisys) the state (1-4); in/freeNavi, outNavi
    // doubles as the strip whose +0x2c receives the scroll index, and count
    // +0x40. inkeyP (0x6d18c8) is the pad-state pointer; its +0x2c word
    // (bit 2 = scroll down, bit 3 = scroll up) drives the manual nudge.
    int   naviMode = 0;              // 0x6d4ca0 (navisys) the state (1-4)
    int   naviFade = 0;              // 0x6d4ca4 the fade value (0..0x80)
    int   naviWrapCount = 0;         // 0x6d4cb0 the scroll wrap modulus
    void* naviScrollPtr = nullptr;   // 0x6d4cb4 live scroll position (float)
    void* naviWidget = nullptr;      // 0x6d4cbc the widget struct (flag +0x34)
    void* naviRecords[8] = {};       // 0x6d4cc0..0x6d4cdc; slot[3] = the strip
    int   naviCount = 0;             // 0x6d4ce0 the record count
    void* inkeyP = nullptr;          // 0x6d18c8 pad state; +0x2c = pressed word

    // procLife (0x1d1254) — the life-gauge HUD leaf. State block at 0x6d4b18
    // (Points); the per-field comments carry the exact original addresses.
    // The shared alpha table 0x5bd990 is READ-ONLY here (another leaf fills
    // it): words [0..10) = 0x6c bar-segment multipliers, [10..20) = 0x30
    // overlay multipliers read at +0x28+4i.
    int   Points = 0;                // 0x6d4b18 (Points) mode 1..4 (+default)
    int   lifeVal = 0;               // 0x6d4b1c fade accumulator (0..0x80)
    int   lifeHold = 0;              // 0x6d4b24 20-frame (0x14) hold counter
    void* lifeLivePtr = nullptr;     // 0x6d4b2c real life value (nullable -> 100)
    int   lifeDispVal = 0;           // 0x6d4b30 damped displayed value
    int   lifeThresh = 0;            // 0x6d4b34 colour-ramp threshold
    void* lifeBarDataPtr = nullptr;  // 0x6d4b38 bar data (its +0xc = texture
                                     //   array base; stride 0x10, +8 crop)
    void* lifeFlagPtr = nullptr;     // 0x6d4b3c flag struct (+0x34 latch == 1)
    void* lifeRec[10] = {};          // 0x6d4b40..0x6d4b64 segment records
    void* lifeOverlayRec[10] = {};   // 0x6d4b68..0x6d4b8c overlay records
    int   lifeOverlayCnt = 0;        // 0x6d4b90 overlay count (gate > 10)
    void* lifeAlphaTbl = nullptr;    // 0x5bd990 shared alpha table (read-only)

    // procGameItem (0x1d0790) — the item HUD leaf. State block at 0x6d4a60
    // (Ghidra names the mode scalar `gameitem`; the field here is
    // gameItemMode); per-field comments carry the exact addresses. The
    // whole block is the ONE store of the item HUD: setGameItem (0x1d03a1),
    // initGameItem (0x1d03b9), inGameItem (0x1d06c9), outGameItem (0x1d0705),
    // changeGameItemStatus (0x1d0731: flag/timer of a slot), freeGameItem
    // (0x1d0751) and procGameItem (0x1d0790) all read and write these fields
    // (graphics/hud_gameitem.h). The
    // shared "alphatbl" 0x5bd850 is DUAL-USE and distinct from procLife's
    // 0x5bd990: words [0..count) are the epilogue multipliers; aux slot i
    // lives at words [7i+2] scale / [7i+3] flash / [7i+4] pulse; words [2]
    // and [9] are scratch-cleared every frame before the epilogue reads.
    int   gameItemMode = 0;          // 0x6d4a60 (gameitem) mode 1..4 (+default)
    int   gameItemVal = 0;           // 0x6d4a64 fade accumulator (0..0x80)
    void* gameItemSlotValPtr[2] = {}; // 0x6d4a70+4i item-kind int* per slot
    int   gameItemSlotFlag[2] = {};  // 0x6d4a78+4i slot active flag
    int   gameItemSlotTimer[2] = {}; // 0x6d4a80+4i per-slot timer (frozen on PAUSE)
    int   gameItemTimer60 = 0;       // 0x6d4a88 shared slot timer (0..0x3c inclusive)
    void* gameItemAttach = nullptr;  // 0x6d4a8c the sprattach group of the 14 item sprites (entrySprAttachID(-1, 240, -180, 14))
    void* gameItemFlagPtr = nullptr; // 0x6d4a90 the slowdown _sprmove of the group (done latch == 1)
    void* gameItemSprites[14] = {};  // 0x6d4a94..0x6d4acb the 14 sprite records (7 per slot); gameItemRec points here once the HUD is built
    void* gameItemRec = nullptr;     // 0x6d4a94 epilogue record-pointer array
    void* gameItemSlotRec[2] = {};   // 0x6d4aa4+0x1c*i slot records (scale +0x5c/+0x60)
    void* gameItemCntRec[2] = {};    // 0x6d4aac+0x1c*i __itemcnt records
    int   gameItemCount = 0;         // 0x6d4acc epilogue record count (gate > 0)
    void* gameItemAlphaTbl = nullptr; // 0x5bd850 shared "alphatbl" (dual-use)
    // The .data image of the "alphatbl" (rd.py 0x5bd850, 16 words): the per-sprite alpha multipliers of the item panel; the animator rewrites
    // words [3] [4] [10] [11] in place and procGameItem clears [2] [9] each frame. The original's table is a static (not re-initialised by
    // initGameItem); this one is the session's copy of it.
    int   gameItemAlpha[16] = {0x40, 0x60, 0x70, 0x80, 0x70, 0x70, 0x60, 0x40, 0x60, 0x70, 0x80, 0x70, 0x70, 0x60, 0x11a, 0};

    // procNochBrake (0x1d5959) + __update_drawparts (0x1d505d) — the notch/brake
    // gauge HUD. The original keeps the state as a contiguous 32-bit block at
    // 0x6d4cf0..0x6d4d38, indexed via (&DAT_006d4cf0)[N]. The port mirrors the
    // field order; scalar fields are int, pointer fields are widened to void*
    // (64-bit) since the render records are heap-allocated here.
    struct NochBrakeState {
        int   state = 0;          // 0x6d4cf0 fade state (1-4)
        int   notch = 0;          // 0x6d4cf4 notch needle (damped toward live value)
        int   brake = 0;          // 0x6d4cf8 brake needle (damped toward live value)
        void* notchPtr = nullptr; // 0x6d4cfc live notch value pointer (setNochBrakeInfo)
        void* brakePtr = nullptr; // 0x6d4d00 live brake value pointer (setNochBrakeInfo)
        int   fade = 0;           // 0x6d4d04 fade value (0..0x80)
        int   color = 0;          // 0x6d4d08 gauge colour (0x40..0x80)
        void* tblPtr = nullptr;   // 0x6d4d0c nochbraketbl entry pointer
        void* base1 = nullptr;    // 0x6d4d10 gauge base (reads +0xc)
        void* gatePtr = nullptr;  // 0x6d4d14 gate pointer (reads +0x34)
        void* rec[4] = {};        // 0x6d4d18..0x6d4d24 four sprite records
        void* aux[2] = {};        // 0x6d4d28..0x6d4d2c two aux icon records
        void* r30 = nullptr;      // 0x6d4d30 (record block word 6)
        void* r34 = nullptr;      // 0x6d4d34 (record block word 7)
        int   recCount = 0;       // 0x6d4d38 record count (final fade; <= 8)
    } nochBrake;
    // procScore (0x1d6551) — the score HUD state machine. The original keeps the
    // state as a contiguous 32-bit block at 0x6d4d74..0x6d4dc8, plus the `score`
    // state global. The port mirrors the fields; pointer fields are widened to
    // void* (64-bit) since the render records are heap-allocated here.
    struct ScoreState {
        int   state = 0;              // the `score` global (0-4)
        int   fade = 0;               // 0x6d4d74 the fade alpha (0..0x80)
        void* countVal = nullptr;   // 0x6d4d80 pointer to the live count value (dereferenced)
        void* target = nullptr;       // 0x6d4d84 the score target pointer
        int   scoreVal = 0;           // 0x6d4d88 the animated score value
        int   countMax = 0;           // 0x6d4d8c the count max
        int   initial = 0;            // 0x6d4d90 the initial score value
        void* digitBase = nullptr;    // 0x6d4d94 the digit record base (reads +0xc)
        void* cond = nullptr;         // 0x6d4d98 the condition (reads +0x34)
        void* digit[6] = {};          // 0x6d4d9c..0x6d4db0 the 6 digit records
        void* countRec[3] = {};       // 0x6d4dbc..0x6d4dc4 the 3 count records
        int   recCount = 0;           // 0x6d4dc8 the record count (alpha loop)
    } scoreHud;
    // getGameStatus() (0x1c3d50) returns &game_status (0x6d32f8). The two
    // decoded gates on the status pair: the HUD (status[0]==3 &&
    // status[1]==0) and the padtype mapping suppression (status[0]==3 &&
    // status[1]==1 — the writer 0x1dbcb8) — DIFFERENT submode phases.
    int gameStatus0 = 0;     // game_status+0x0 (the mode: 3 = MenuTask)
    int gameStatus1 = 0;     // game_status+0x4 (the submode/phase)
    int gameStatusLectBit = 0;   // game_status+0x338 (0x6d3630): lecture condition bit index (entryLecture filter, __sub_entrymlecture 0x1c6e90)
    int gameStatusModeBit = 0;   // game_status+0x34c (0x6d3644): non-lecture condition filter bit (entryLecture filter)
    // nochbrake gauge skin/table (separate globals, not in the 0x6d4cf0 block):
    // nochbrake = current skin index (0-4), nochbraketbl = the 0xb0-stride table base.
    int   nochBrakeSkin = 0;       // the nochbrake global (current skin index)
    int*  nochBrakeTbl = nullptr;  // the nochbraketbl global (0xb0-stride table base)
    int   stIntDispMode = 0;         // 0x1d7de1 OpenStationInt
    int   playKeyLock = 0;           // 0x6d5570 plkeylock
    float trainTopOffset = 0.0f;     // 0x6d577c TrainTopOffset — 0x1dd311/0x1dd321 set/getOuterViewOffset
    float globalBri = 0.0f;          // 0x1e2c61 setLightBright
    int   loadcnt = 0;               // 0x1e3251 endLoadPut
    int   useDiaNo = 0;              // 0x1ec2f1 checkReplayDiaNo
    int   useRouteNo = 0;            // 0x1ec301 checkReplayRouteNo
    int   toTitleFlag = 0;           // 0x6dcbb4 initToTitle
    int   beforeConno = 0;           // 0x1f2d81 Set_Before_No
    int   gloDiaNo = 0;              // 0x6df100 Get/Set_Glo_Dia_No
    int   introMedelFlg = 0;         // 0x1faf49 Intro_Medel_Check (model_states+0)
    int   replayStartNo = 0;         // 0x1fc719 get_replaystarttrainno
    int   replayEndNo = 0;           // 0x1fc729 get_replayendtrainno
    void* railModelTable = nullptr;  // 0x205c45 trRilSetModelTable
    void* wallModelTable = nullptr;
    void* okiModelTable = nullptr;
    float okiDistArg = 0.0f;         // 0x205d85 SetOkiDistArg
    float routeAllLen = 0.0f;        // 0x20ed09 trSetRouteAllLen
    int   autoSaveFlg = 0;          // 0x2221d1 Get/Set_Autoflg
    int   wordMenuDone = 0;         // 0x224835 getWordMenuDone (wordmenu+0x160)
    int   drawS_Time = 0;           // 0x195379 TmInitTimer
    int   coreS_Time = 0;           // 0x195379
    void* trainSeDat = nullptr;     // 0x4dc6c0 trainSeDat table (0x14 stride)
    void* circleMenu = nullptr;     // 0x1f2b7d mn_outCircleMenu
    char  mcardMem[0x54] = {};      // 0x6cf448 mem — memory-card state (84 B)
    void* trainMdl = nullptr;       // 0x1b5bc1 getTrainMdl (0xb4 stride)
    int   fadeWork2 = 0;            // 0x6d2220 freeFade second clear
    // 0x5892dc fade _regpoly block — three contiguous 19-word (0x4c-byte)
    // records: record[0] @0x5892dc (__hide, dispfade==1), record[1] @0x589328
    // (__out02, dispfade==4 fade-in), record[2] @0x589374 (__in02, dispfade==2
    // fade-out). procFade (0x1b7a78) writes w[1]=fadeParam and the four alpha
    // copies w[4]/w[7]/w[10]/w[13], then issues entryFastBox1 (0x1ac01c) per
    // record. Persistent (not reset each frame).
    uint32_t fadeRegpoly[3][19] = {};
    // mapFade(int)'s statics (0x1e7f40): mode 0x6d74e0 (the last argument), len 0x6d74e4, rot 0x6d74e8, and its black box `p` (0x60552c,
    // 19 words, written on first use: native_ports.h ensureFadeRecords). fadeInMap(int)'s statics: mode = mapFadeMode (0x6d74ec), frame = fadeMapFrame.
    int   mapFadeSt = 0;
    int   mapFadeLen = 0;
    int   mapFadeRot = 0;
    uint32_t mapFadeP[19] = {};
    int   joinLineEvent = 0;        // 0x1beba1 clearJoinLine
    int   joinLineFlg = 0;          // 0x1beba1
    int   oikosiFlg = 0;            // 0x1bed11 TaikouOikosiFunc
    int   dispCond = 0;             // 0x1c2fbd changeStatusDispConductor
    int   stCondScratch = 0;        // 0x6d315c changeStatusDispConductor
    int   saveViewMode = -1;        // 0x1cb695 ClearSaveViewMode (0xffffffff = none)
    int   carLightMode = -1;        // 0x1cc949 ResetCarLight
    // InCarLight() request raised by the departure code (mapstart_DoorClose and
    // the conductor StationStart 3 entry); ProcCarLight consumes it in-frame.
    bool  carLightInRequest = false;
    // inGameSp() request raised by mapstart_DoorClose (0x1e98c0): the HUD widgets slide in when the departure intro closes.
    // The host (main.cpp) consumes it before the HUD frame while the HUD's own entry was deferred (hud_gamesp.h hudStart).
    bool  inGameSpRequest = false;
    // changeStartSignalGo() + setSigEventFront() request raised by mapstart_DoorClose (0x1e98b8: both run right after GameConditionBk &= ~0x104); the
    // event pass (evtsys::evtCheck, the commonMapFunc step that holds the signal state) consumes it in the next frame.
    bool  startSignalRequest = false;
    int   stStartMode = -1;         // 0x1d9249 ResetStartStation
    int   dMesOffset = 0;           // 0x1d9185 InStationStatrt (D_Mes_Offset)
    int   stStartType = 0;           // 0x1d9185 (StStartType)
    int   mnkey[4] = {};            // 0x1dbbf1 getMenuKey rows
    int   mninkey[4] = {};          // 0x1dbc59 getMenuInKey rows
    int   carOnOff = 0;             // 0x1e4969 onCar
    int   startRouteDown = 0;       // 0x1ee611 SetBaseStartRoute
    int   startRouteUp = 0;         // 0x1ee611
    int   stenflg = 0;              // 0x1fa625 Loot_Stenflg_Zero
    void* railModelDatTag = nullptr;// 0x2074b9 trRilGetRailModelAddress (8B stride)
    void* okiModelDatTag = nullptr; // 0x2074c9/0x2074d9 (8B stride)
    int   replayTime = 0;           // 0x2135b9 SetReplayTime
    int   wmDefmenu[0x50] = {};     // 0x2245e9 entryWM* word-menu slot array
    float winClipX = 0.0f;          // 0x196e25 SetWinClipXY
    float winClipY = 0.0f;          // 0x196e25
    int   gradeStgState = 0;        // 0x6d40f8 DGF_GradeStg.state (0x1c5ac1/0x1c5af5 chk/exitGradeStg)
    int   gradeStgFrame = 0;        // 0x6d40fc DGF_GradeStg.frame_counter
    // pad_08 @0x6d4100 (8B)
    int   gradeStgDistStopCm = 0;   // 0x6d4108 DGF_GradeStg.dist_stop_cm
    int   gradeStgChainTotal = 0;   // 0x6d410c DGF_GradeStg.chain_total
    int   gradeStgSubjC0 = 0;       // 0x6d4110 DGF_GradeStg.subj_c0
    int   gradeStgSubjC4 = 0;       // 0x6d4114 DGF_GradeStg.subj_c4
    int   gradeStgSubjC8 = 0;       // 0x6d4118 DGF_GradeStg.subj_c8
    int   gradeStgSubjCc = 0;       // 0x6d411c DGF_GradeStg.subj_cc
    int   gradeStgSubjD0 = 0;       // 0x6d4120 DGF_GradeStg.subj_d0
    int   gradeStgSubjD4 = 0;       // 0x6d4124 DGF_GradeStg.subj_d4
    int   gradeStgSubjD8 = 0;       // 0x6d4128 DGF_GradeStg.subj_d8
    int   gradeStgSubjDc = 0;       // 0x6d412c DGF_GradeStg.subj_dc
    int   gradeStgSubjE0 = 0;       // 0x6d4130 DGF_GradeStg.subj_e0
    int   gradeStgSubjE4 = 0;       // 0x6d4134 DGF_GradeStg.subj_e4
    int   gradeStgSubjE8 = 0;       // 0x6d4138 DGF_GradeStg.subj_e8
    int   gradeStgSubjEc = 0;       // 0x6d413c DGF_GradeStg.subj_ec
    int   gradeStgSubjF0 = 0;       // 0x6d4140 DGF_GradeStg.subj_f0
    int   gradeStgSubjF4 = 0;       // 0x6d4144 DGF_GradeStg.subj_f4
    int   gradeStgSubjF8 = 0;       // 0x6d4148 DGF_GradeStg.subj_f8
    int   gradeStgMannerPenaltyTotal = 0; // 0x6d414c DGF_GradeStg.manner_penalty_total
    int   endscore = 0;             // 0x1b89f9 outEndScore (4 = fade-out)
    int   endScoreScratch = 0;      // 0x6d23b8 outEndScore
    int   hornDat = 0;              // 0x1bb781 initHornEvent
    int   hornScratch = 0;          // 0x6d26ac initHornEvent
    int   hornEventTop = 0;         // 0x1bb781
    int   overTakeTime = 0;         // 0x1ca6ed InitOverTake
    int   maskCnt = 0;              // 0x1ca6ed
    int   carLightMode2 = -1;       // 0x5bc658 CarLightMode2: static initial -1 (memory-verified)
    int   guide[0x20] = {};         // 0x1cfbcd flushoffGuide (+0x12 slot flag)
    int   atcFlash2 = 0;            // 0x6d4bf4 setAtcFlash
    float mainViewRotX = 0.0f;      // 0x1dce91 SetMoveView
    float mainViewRotY = 0.0f;      // 0x1dce91
    int   kankoStopFlg = 0;         // 0x1de879 InitKankoFlg
    int   kankoLateFlg = 0;         // 0x1de879
    int   kanjiSys8 = 0;            // 0x1e1f31 checkKanjiProcess
    int   mbCurX = 0, mbLocateX = 0, mbLocateY = 0, mbLocateZ = 0;  // 0x1e26b9 KSetLocate
    char  lightBackup[0x84] = {};   // push/popLight (0x1e2c39/0x1e2c4d)
    short readMapStatus[2] = {};    // 0x1ee695/0x1ee6a9 InitMapRead/getReadMapStatus
    int   openShinkobe = 0;         // 0x1ef121/0x1ef135/0x1ef149 MapAnim_Shinkobe*
    int   menuTrainModel = 0;       // 0x1feda1/0x1fef3d menu train model FSM
    int   menuTrainModel2 = 0;      // 0x6e16cc
    void* sesys = nullptr;          // 0x20cf41 getSeSys (7-word records)
    void* trainform = nullptr;      // 0x1b5b71 getTrainForm (99-word records)
    void* trainsys = nullptr;       // 0x1b3949 getTrainSys (0x2ac-byte records)
    int32_t hm_cnt[3] = {0,0,0};   // 0x6d15f8 procTrainModel headmark per-slot counter
    int32_t hm_pat[3] = {0,0,0};   // 0x6d1608 procTrainModel headmark per-slot pattern index
    void* trainFileTbl = nullptr;  // 0x6d0ea0 procTrainModel teardown file-handle table (0x2ac stride)
    void* fileQueue = nullptr;     // 0x6ce5c0 file-queue global (+4 number, +0x40 entries stride 0x28)
    void* lectdat = nullptr;        // 0x1c6fe1 getLectDat (0x14-byte records)
    int   stagePointBank = 0;       // 0x1a0fbd GetStagePointBank (metadata +0x14)
    int   bgpicEntryMode[0x80] = {}; // 0x1a9611 _checkbgpic_entrymode (0x2e stride)
    void* mcardFname = nullptr;    // 0x1ad4cd readMCard statics
    void* mcardBuff = nullptr;
    int   mcardSize = 0;
    void* trainJoin = nullptr;     // 0x1c01a5 freeTaikouJoin (TrainJoin)
    int   evTeitsu = 0;            // 0x1c0ff1 InitTeitsuTeisokuEvent
    int   ttEvent = 0;
    int   fallRain = -1;           // 0x6d43e8 OffFallRain
    int   carLightOutDisp = 0;     // 0x1cc8a9 InitCarLight statics
    int   carLightInDisp = 0;
    int   carLightBrightDisp = 0;
    void* gsensorInfoPtr = nullptr;// 0x1cf0ed setGSensorInfo
    float gsensorInfoA = 0.0f;
    float gsensorInfoB = 0.0f;
    int   itemFlash2 = 0;          // 0x6d4bec setItemFlash
    int   naviId = 0;              // 0x1d3739 setNavi (clamped >= 2)
    void* naviPtr = nullptr;
    int   kankoAnnounce = -1;       // 0x1de88d PlayKanko* announcement slot
    int   kankoToneRow = -1;       // active kandat chime row (-1 = idle)
    int   kankoToneIdx = 0;        // tone index into the row
    int   kankoToneDelay = 0;      // frames until the next tone
    int   kankoSingleTone = 0;      // direct Voice-id slot (the
                                    // signal-announce tones, which are
                                    // not kandat rows); played once
    int   loadx = 0;               // 0x1e2ed1 startLoadPut
    int   loady = 0;
    // The load-spinner sprite block (the static RegSprite the decompile splits
    // into DAT_ globals; procLoadPut @0x1e2ee4 writes, entrySprite1 consumes):
    int      loadBright = 0;        // 0x5c8a8c blade brightness class (0/1/2)
    int      loadSprX = 0;          // 0x5c8a90 sprite X (loadx + 0x1b8)
    int      loadSprY = 0;          // 0x5c8a94 sprite Y (loady + 0x17c)
    uint64_t loadColor = 0;         // 0x5c8a98 color word (RGB 0x305464 | a<<24)
    int      loadScaleA = 0x1000;   // 0x5c8aa8 blade-2 scale (0x1000 = 1.0)
    int      loadScaleB = 0x1000;   // 0x5c8aac blade-3 scale
    void*    comMem = nullptr;      // com_mem — the HUD TXM package (dot sprites)
    int   readCheck = 0;           // 0x1ed9a9 __readchk_mapRead / checkLoadMap
    int   trainUno = 0;            // 0x1f77f9 set_init_uflg
    int   initUflg = 0;
    int   mnCurAbsSM[0x80] = {};   // 0x1fdb71 mn_setCurAbsoluteSM (0x70-word rows)
    void* movieTxmno = nullptr;    // 0x200191 movie_libGetThumbnail
    void* libraryMoviesort = nullptr;
    int   flareAlpha = 0;          // 0x202d8d GetFlareAlpha
    int   wmXYZ[3] = {};           // 0x2245f9 entryWM_XYZ
    int   wmWordPos[2] = {};       // 0x22460d entryWM_wordPos
    int   scoreAccum[57] = {};     // score_status+0x18..+0xFC (initStSectionStatus)
    void* taikouDataSlot = nullptr;// 0x4253fc getTaikouDataTbl (0x14-stride slots)
    int   stageMetaC = 0;          // diagram metadata +0xc (Tableset_Star* source)
    short permitYam[0x40] = {};    // Tableset_Star_Yam (0x222305) tables
    short permitChu[0x40] = {};
    short permitOsa[0x40] = {};
    short permitTok[0x40] = {};
    short permitCon[0x40] = {};
    int   wordMenuRes = 0;          // 0x224845 getWordMenuRes (read+clear)
    unsigned char trFogColor[3] = {}; // 0x19519d trSetFogColor
    int   viewType = 0;            // 0x1dce79 checkWideView
    int   autoRunFlg = 0;          // 0x1e631d SetAutoRunFlg
    // DiaStatus difficulty tier = dia_status+0x14 (0..4; the H3 ladder +
    // DAT_00425FD8 overrun rows). The arcade sources it from the operator/
    // system setting; the clean-room holds the field (default 0 = the
    // easiest ladder) so the stop judges are tier-aware.
    int   diaDiffTier = 0;
    int   movieMenuPhoto = 0;      // 0x1faf59 inMovieMenu (DAT_006df328)
    int   moviestateWord = 0;      // movie_states low word
    int   mnSqMenu[0x80] = {};     // 0x1fdf85 mn_outSquareMenu (0x1c-word rows)
    void* sprshade = nullptr;      // 0x20dcfd freeSprShade
    void* sprshadeEnd = nullptr;  // 0x6ec130 initSprShade: end pointer = sprshade + n*0x148
    void* taikouJoinTrig = nullptr;// 0x1c018d freeTaikouJoinTrig
    int   stChainData[3] = {};     // 0x1a0b9d getChainData
    void* schedPtr14 = nullptr;    // gameData+0x14 schedule pointer (getHomeDir)
    int   isCountVblank = 0;       // 0x1a34f1 endDisplay
    int   frd = 0;                 // 0x1a34f1
    int   taikouRendFlg = 0;       // 0x1bed35 setTaikouRend
    int   contactFlg = 0;          // 0x1bed35
    int   taikouDemoFlg = 0;        // 0x1bedb1 setTaikouDemoFlg
    int   joinBackFlg = 0;           // 0x1c01d5 getJoinBackFlg
    int   throughJsig = 0;         // 0x6d2e18+0x720 checkThroughJoinSignal
    int   teituTeisokuTblDia[0x80] = {};  // 0x1c13e5 getTeituTeisokuTbl
    int   endStationMax = 0;       // getStationStatus()+0x10 (GetEndStationMax)
    int   atsHit = 0;              // 0x1bcc15 getAtsCheckTimming (scoring.h home)
    int   passStationRain = 0;     // 0x6d441c SetPassStationRain
    char  gameStatusBeginBuf[0x36c] = {};   // 0x6d39d0 beginGs snapshot
    char  gameStatusRetryBuf[0x36c] = {};   // retryGs snapshot (0x1c3d9d)
    int   distInfoP1 = 0;           // 0x1ce7fd setDistInfo
    int   distInfoP2 = 0;
    int   distInfoP3 = 0;
    void* distInfoPtr = nullptr;
    int   gameItemA = 0;            // 0x1d03a1 setGameItem(a, p1, c, p2): a = item index of slot A BY VALUE (state block 0x6d4a68)
    int   gameItemC = 0;            //   c = item index of slot B by value (0x6d4a6c); p1/p2 (the count cells) are gameItemSlotValPtr[0/1]
    void* scoreInfoPtr1 = nullptr;  // 0x1d62f1 setScoreInfo
    void* scoreInfoPtr2 = nullptr;
    int   scoreInfoP3 = 0;
    int   scoreInfoP4 = 0;
    int   trainLight = 0;           // 0x6d5568 train-light flag (On/OffTrainLight)
    int   lightAlpha = 0;           // 0x5bfe00 LightAlpha — the cab-view
                                    //  headlight patch alpha, ramped +/-2 per
                                    //  frame to 0x14 by DispTrainLight
                                    //  (0x001db78c).  0 = the patch is off.
    int   gameseCtlKankyoChannel = -1;  // 0x1e1335 fadeout_seKankyo
    int   gameseCtlKankyoVolA = 0;
    char  replayGrpData[0x4000] = {};  // 0x1ebba5 setReplayClearStation (0x70 rows)
    int   onoffFlg = 0;             // 0x1ece11 on/offMapTrain
    int   bgwordman = 0;            // 0x1aa8ed offBgWord
    int   emergencyBrakeMode = 0;   // 0x1b90f9
    int   spsignScratch = 0;        // 0x6d5078 outSpSign
    float mainViewRotZ = 0.0f;      // 0x1dce5d ClearMoveView
    float mainViewRotW = 0.0f;
    // ── setCameraLib @0x1de1c4 special-view camera state ──
    // Per-frame producer for native ViewType 4/5/6/8 (stepSetCameraLib,
    // native_ports.h); the scene pass consumes it via
    // sceneCameraPoseFromView.
    bool   specialCamActive = false;
    float  specialCamEye[3]  = {0.0f, 0.0f, 0.0f};  // _CameraVec      @0x6d55e4
    float  specialCamLook[3] = {0.0f, 0.0f, 0.0f};  // _CameraVec + 0x10 @0x6d55f0
    float  specialCamRx = 0.0f, specialCamRy = 0.0f, specialCamRz = 0.0f;
    // The same camera as the inputs of the original's chain (BaseVector = A, CameraVec0 / 1 from the offsets; view_chain_types.h): set with specialCam* by outerViewApplyPose
    // (ViewType 3) and stepSetCameraLib (4 / 5 / 6 / 8); the renderer's two-point chain (al_camera_chain.h twoPointCameraMvp) reads it.
    gfx::TwoPointCameraIn viewTwoPoint;
    // ── GameViewProc @0x1dc358 per-frame view state (2026-08-26 port) ──
    // Native view block @0x6d55a0 (r4 in GameViewProc) + the camera
    // staging region @0x6d5748 (shared by ViewComSet/GameViewUpdate).
    // Offsets raw-verified from the ELF disasm (the raw dumps in
    // local/research/dumps; GameViewProc_groundtruth.md).
    // _MainViewRot @0x6d5604 — {+0: rx decay, +4: ry decay, +8: ryHold,
    // +12: rxHold} (the denkey look holds + the wide-EMA decay slots).
    float  mainViewRot[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    // ViewType @0x6d55dc — the NATIVE view type: clean-room viewType
    // 0 (cab) -> 0, 1 (overhead) -> 2, 3/4/5/6/8 identity. VT3 is only
    // produced by the head dispatch's VT2/3 macro re-resolution.
    // (2026-10-27) The cab is native ViewType 0: the original's probe reads vt=0 for the whole cab run (orig_physics_probe.sh CAM=1,
    // the view block @0x6d55a0 +0x3c). It used to be mapped to 1, the cockpit branch of GameViewProc's CANT dispatch, which has no
    // _addviewcant roll rocking and adds _CockpitEyeRot; the two are the same everywhere else (every other consumer tests a threshold).
    int    viewTypeNative = 0;
    // The sway oscillators' output of the last GameViewProc (trainsway below): the terms the original adds to the world run position
    // (local_120.x += outA, local_120.y += outB + outC) before it builds the (eye - look) basis the eye offset is rotated by. World axes.
    float  swayOffset[3] = {0.0f, 0.0f, 0.0f};
    // _BaseLW @0x6f0464 — the sway COMMON_TAIL's 3x4 basis matrix
    // (GameViewProc 0x1dcd04: ZVectorToMatrix(eye-look) 0x199804 then
    // sceVu0CopyMatrix 0x199258; row-major, 12 floats, translation col 0).
    float  baseLW[12] = {};
    // _ViewRailTagID @0x6d56f0 / _MainRailTagID @0x6f045c — the
    // RailTable tag ids the RiGet sweeps maintain.
    int    viewRailTagID = 0;
    int    mainRailTagID = 0;
    // RailStart @0x6f049c — the main route id (set with the binding).
    int    railStart = 0;
    // _NowRouteID @0x6f0460 — the sway route lookups' result.
    int    nowRouteID = 0;
    // BaseVector (trRilSetBaseVector @0x205c54) @0x6f0464 — the train-
    // origin offset. The original's camera math runs in train-BASE
    // space; world = baseVector + baseSpaceVec (the viewFinal below).
    float  baseVector[3] = {0.0f, 0.0f, 0.0f};
    // _addviewcant @0x1dc030 statics (view-block offsets, raw-verified):
    int    addviewcantRilPoint = 0;   // @0x6d55a0
    float  addviewcantCantRange = 0.0f; // cant_comprange @0x6d55a4
    // trainsway @0x6d55a8..0x6d55c8 — GameViewProc's three sway oscillators (0x1dca2c..0x1dce1e), each (amplitude, smoothed output, phase):
    //   osc1 (A) 0x6d55a8/ac/b0: world X, period 12000 / step 750; the amplitude ratchets up with the speed (GameViewProc), x0.15 per period
    //   osc3 (B) 0x6d55b4/b8/bc: world Y, period 10000 / step 100; raised by _settrainsway_val (never called in the binary), x0.15 per period
    //   osc2 (C) 0x6d55c0/c4/c8: world Y, period 10000 / step 100; set by set_cantrange (startMapFunc's random 'yurasi' sway while the
    //            doors are open) and _settrainsink_val, re-seeded 0.15 by _addviewcant at a branch point; x0.5 per period
    // (The member names keep the numbering of the first port; the addresses are the authority.)
    struct {
        float  sway = 0.0f;    // 0x6d55a8 osc1 amplitude (the speed ratchet)
        float  out1 = 0.0f;    // 0x6d55ac osc1 out
        int    phase1 = 0;     // 0x6d55b0 osc1 phase
        float  amp3 = 0.0f;    // 0x6d55b4 osc3 amp
        float  out3 = 0.0f;    // 0x6d55b8 osc3 out
        int    phase3 = 0;     // 0x6d55bc osc3 phase
        float  amp2 = 0.0f;    // 0x6d55c0 osc2 amp
        float  out2 = 0.0f;    // 0x6d55c4 osc2 out
        int    phase2 = 0;     // 0x6d55c8 osc2 phase
    } trainsway;
    int    addviewcantCnt = 0;     // @0x6d55cc
    int    addviewcantCycle = 0;   // @0x6d55d0
    float  addviewcantVal = 0.0f;  // @0x6d55d4
    float  addviewcantComp = 0.0f; // @0x6d55d8
    // GameViewInit (0x1dc2ac, MapInit 0x1ed990) still has to run for this run: gameViewInitEnsure (game_view.h) does it at the first
    // view frame that has a route (the run's start position is not bound when the run is started). Set by every run start.
    bool   gameViewInitPending = true;
    // ── outer-view (setOuterView/ViewComSet) staging @0x6d5748 ──
    // One 0x150-byte camera staging region; both ViewComSet (writer)
    // and GameViewUpdate (reader) address it directly.
    int    areaStartRouteID = 0;   // +0x00 AreaStartRoutepos.id
    float  areaStartDist = 0.0f;   // +0x04 (DAT_006d574c)
    int    areaRouteID = 0;        // +0x18 AreaRoutepos.id (segment end)
    float  areaRouteDist = 0.0f;   // +0x1c
    float  areaPos = 0.0f;         // +0x30 @0x6d5778
    // +0x34 @0x6d577c = trainTopOffset (declared up top, 0x1dd311/0x1dd321)
    float  viewMacroMul = 0.0f;    // +0x38 @0x6d5780
    float  cameraRunMove[2] = {0.0f, 0.0f}; // +0x40/0x44 @0x6d5788/c
    float  cameraMove[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
                                     // +0x48..0x64 @0x6d5790..0x6d57ac
    int    cameraRunRidA = 0;      // +0x68 @0x6d57b0
    float  cameraRunDistA = 0.0f;  // +0x6c @0x6d57b4
    unsigned char cameraStagingPad0[16] = {}; // +0x70..0x7f
    int    cameraRunRidB = 0;      // +0x80 @0x6d57c8
    float  cameraRunDistB = 0.0f;  // +0x84 @0x6d57cc
    unsigned char cameraStagingPad1a[4] = {}; // +0x88..0x8b @0x6d57d0..0x6d57d3
    int    cameraRunRidBExact = 0;  // +0x8c @0x6d57d4 = _CameraRunRoutepos._24_4_
    float  cameraRunDistBExact = 0.0f; // +0x90 @0x6d57d8 = _CameraRunRoutepos._28_4_
    unsigned char cameraStagingPad1b[4] = {}; // +0x94..0x97 @0x6d57dc..0x6d57df
    float  cameraOfs[3] = {0.0f, 0.0f, 0.0f}; // +0x98..0xa4 @0x6d57e0..0x6d57e8 = _CameraOfs+0x00
    unsigned char cameraStagingPad3[4] = {};   // +0xa5..0xa8 @0x6d57ec..0x6d57ef = _CameraOfs+0x0c
    float  cameraOfsB[3] = {0.0f, 0.0f, 0.0f}; // +0xa9..0xb4 @0x6d57f0..0x6d57f8 = _CameraOfs+0x10
    float  cameraScale = 0.0f;     // +0xb8 @0x6d5800
    float  cameraRoll = 0.0f;      // +0xbc @0x6d5804
    unsigned char cameraStagingPad2[8] = {};  // +0xc0..0xc7
    // ViewMacroID @0x6d5810 — the macro cursor (segment index) the head
    // dispatch advances / walks backward.
    int    viewMacroID = 0;
    // ── exterior view (runMapFunc 0x1e940c toggle, setOuterView 0x1dd89c, GameViewUpdate 0x1ddaa4; graphics/outer_view.h) ──
    // viewButtonEdge = the rising edge of the exterior-view button (denkeyP[0]+0x34 bit 4, the cabinet's KEY_S) latched by the
    // input layer for the Run step; viewChWait = ch_wait (0x6d795c), the 3-frame debounce runMapFunc sets after a toggle.
    bool   viewButtonEdge = false;
    // itemKeyEdge = the item buttons' rising edges (bit 0 = slot A, bit 1 = slot B) latched by the input layer (C / B keys, main.cpp) for the next
    // Run step: setPlayKey (0x1dbb14, isdencon 2) turns the pad's just-bits 0x80 / 0x40 into plkey_just bits 0 / 1, which controlItem
    // (0x1c5d78) reads through getPlayKey_just(). The Run step moves it into playKeyJust, once, around the controlItem call.
    int    itemKeyEdge = 0;
    int    viewChWait = 0;
    outerview::OuterView outerView;   // the vcamera macro data + the staged camera of the current run
    bool   outerViewInitTried = false;  // InitOuterView ran (or failed) for this run
    RoutePosition outerFirst{};       // the part's first station route position (macro 0 start): the run's start route
    bool   outerFirstValid = false;
    // _CameraVec0/1 @0x6e17fc/0x6e17ec — the base-space eye/look the CANT
    // emit's WinSetViewXYZ takes (raw-verified 2026-08-27: the
    // 0x1dc7be-0x1dc7ce / 0x1dc836-0x1dc84e movw/movt pairs). Filled by
    // the head phase (GameViewInit/InitOuterView + the VT>2 VEC branch) —
    // a later phase; zero until then. viewFinal below is their
    // world-space form (baseVector + these).
    float  cameraVec0[3] = {0.0f, 0.0f, 0.0f};  // @0x6e17fc (eye)
    float  cameraVec1[3] = {0.0f, 0.0f, 0.0f};  // @0x6e17ec (look)

    // ── the camera final: the WinSetView/WinSetViewXYZ arguments in
    // WORLD space (the original's base-space CameraVec0/1 + the
    // BaseVector). set = produced this frame by GameViewProc; the
    // scene pass consumes it via sceneCameraPoseFromFinal.
    struct {
        float eye[3] = {0.0f, 0.0f, 0.0f};
        float look[3] = {0.0f, 0.0f, 0.0f};
        float rot[3] = {0.0f, 0.0f, 0.0f};  // {rx, ry, rz}
        bool  set = false;
    } viewFinal;
    // The roll the draw hands WinSetViewXYZ as its last argument: viewFinal.rot[2] = _ViewCant (+ _addviewcant's rocking on native
    // ViewType 0/2) once GameViewProc produced it, the cant EMA alone before the first one.
    float viewRoll() const { return viewFinal.set ? viewFinal.rot[2] : cantAngle; }
    // _OldViewType @0x6d5744 — the previous frame's ViewType (written by
    // GameTask/MapInit, once per frame); case 4 re-inits on the change.
    int    oldViewType = 0;
    // _NextRoutePos @0x6ec184/0x6ec188 — the next stop's ROUTE_POS. The
    // original maintains it in the stop-target setup; here derived in the
    // tick from the DistStop just computed (the stop lies runDir*DistStop
    // ahead on the same route — the itinerary carries no per-stop route
    // ids).
    int    nextRoutePosRid = 0;
    float  nextRoutePosDist = 0.0f;
    // replay_Camera()::statics — case 4's over-run target + search flag.
    int    replayCamOverRunRid = 0;
    float  replayCamOverRunDist = 0.0f;
    int    replayCamSearchPer = 0;
    int   engineType = -1;          // 0x1e1591 GetEngineType (train SE profile; -1 outside a run: set by seman::beginRun)
    int   resultput = 0;            // 0x1fce99 outGameResult
    int   titput = 0;               // 0x1fe771 outTitPut
    int   titputScratch = 0;        // 0x6e169c
    void* movieFileno = nullptr;    // 0x2001a5 movie_libPlay
    int   readStageDataAddr = 0;    // 0x1a0e4d getReadStageDataAddr
    int   bgpicMode[0x400] = {};    // 0x1a95f5 _checkbgpic_mode
    void* polyBuffEnd = nullptr;    // 0x1ae645 cancelPolyAll
    void* spBuffEnd = nullptr;      // 0x1b15dd cancelSpriteAll
    int   inTunnel = 0;             // 0x1b919d setTunnelFlg
    int   atcSign = 0;              // atcSign (getAtcLimitKanko)
    void* kankoNoBase = nullptr;    // kanko_no table (0x1bb021)
    int   atsTmp = 0;               // 0x1bcbf9 setAtsStop
    int   atsChk = 0;               // 0x1bcbf9
    int   rainScratch = 0;          // 0x6d4418 OnFallRain
    float distPassRange = 0.0f;     // 0x1ce7e1 setDistPassRange
    int   kankoStartSignal = 0;     // 0x1de985 PlayKanko_StartSignal
    uint8_t mapTexTransData[0x78] = {};   // 0x6dc9e8 MapTexTransData (10 x 12-byte slots; 0x1ef4b5)
    void* sectionTextureDatTag = nullptr; // 0x6f0564 _SectionTextureDatTag (value word; MapTexTrans)
    void* sectionTextureDatHead = nullptr;  // 0x6f0568 _SectionTextureDatHead (value word)
    void* replayEndDia = nullptr;   // 0x1fc739 get_replayendtrainno_dic
    int   replayStates20 = 0;       // replay_states word 8
    // _ZL10replayData @ 0x6d58b0 — setCameraLib's replay camera record
    // table (ReplayCamRecord stride 0x24; the original allocates 0x528
    // bytes). Filled by the replay init path; while null, case 4 runs
    // with an all-zero record (zero offsets/dist-deltas — the camera
    // then sits on the raw route position).
    void* replayCamRecords = nullptr;
    int   replayCamRecordCount = 0;
    char  playerDataBegin[0x178c] = {};  // 0x205b5d copyPlayerDataBegin
    void* wgpctl = nullptr;         // 0x224495 freeWgpManager
    int   wgpEnd = 0;
    int   trainMax = 0;             // 0x20ec2d setStationTrainMax
    int   menuDiano = 0;            // 0x1e4311 setMenuDiano (static)
    int   titleman = 0;             // 0x1f0de5 __tm_init1
    int   titlemanS1 = 0;           // 0x6dcbb0
    int   titlemanS2 = 0;           // 0x6dcbb4
    void* choiceMenu = nullptr;     // 0x1a9ce5 openChoiceMenu slots
    void* choiceMenu2 = nullptr;    // DAT_006ce190
    void* wmDrawF[7] = {};          // 0x224649 entryWM_drawF
    int   wideStopFlag = 0;         // stationStatus+0x28 (0x6ec164), the "judged" flag endMapFunc case 2 reads: raised by setWideView (selector 0xb8, GameLoop::legStartRegisters clears it at every leg start)
    int   wideView = 0;             // 0x1dcea5 getWideView
    int   startdemoFlg = 0;         // 0x1e432d checkStartDemo
    int   gameseCtlHornChannel = -1;// 0x1e00ad fadeout_seHorn
    int   gameseCtlHornFlag20 = 0;
    int   seEnginePlay = 0;         // 0x1e15ad on_seEngine
    int   trType = 0;               // 0x6d64b0 train sound type
    void* routeTable = nullptr;     // 0x207ead trRilCheckArea (0x4c stride)
    void* maskL = nullptr;          // 0x1ef649 HideMenuMask
    void* maskR = nullptr;
    int   stationStartInDisp = 0;   // 0x1d9165 InitStationStart
    int   stationStartOutDisp = 0;
    int   isFrameEnd = 0;           // 0x1a34a1 handler_endimage
    void* voBuf = nullptr;
    int   mde = 0;                  // 0x1adf41 McmFormat
    int   mcardStatus = 0;          // getMCardStatus (McmFormat)
    int   lecAtcA = 0;              // 0x6d4320/0x6d4324 ATCLect_Pass
    int   lecAtcB = 0;
    int   gradeStgStopCm = 0;       // 0x1c40e9 setStopLine
    int   joinTimeFrame = 0;        // 0x1d0d05 setJoinTimeMode
    int   weatherMot = 0;           // 0x1b973d setEngineWeather
    int   bgMapTimeMode = 0;        // GetBgMapTimeMode (stage accessors)
    int   bgLightNo = 0;            // diagram metadata +0x08 (bg_light_no,
                                    //  BgReadData; 0 -> env 7)
    int   gameStatus354 = 0;        // gameStatus+0x354 (BgReadData far-BG
                                    //  texture tier: 3 -> 0x500010 base)
    int   optMeterDisp = 1;         // 0x1d1c8d checkDisp_meter (options)
    int   optDistDisp = 1;          // 0x1d1cad checkDisp_dist
    int   optGsensorDisp = 1;       // 0x1d1c69 checkDisp_Gsensor
    int   optNaviDisp = 1;          // 0x1d1ccd checkDisp_navi
    int   optGuideDisp = 1;         // 0x1d1cf1 checkDisp_guide
    int   optTeitsuTeisoku = 1;     // getOptionData()+0x14: teitsu system
                                   // toggle (default enabled — the binary
                                   // reads this word to kill TT_TblCnt)
    Scoresubj scoresubj;               // 0x6d4dcc the 24-slot SoA icon queue (outScoresubj/procScoresubj)
    Guide signalGuide;                  // 0x6d4988 the 3-slot SoA ATC signal-guide icon queue (procGuide)
    void* viewFileTable = nullptr;  // 0x1ddd05 getViewFileNo
    void* mdprocF = nullptr;        // 0x1a9351 entryBgPicFunc
    int   mcardDirStat = 0;         // 0x6cf44c makeMCardDir
    int   mcardDirExists = 0;       // makeMCardDir first branch
    int   brakeFd = -1;             // 0x1b618d EndPnPCon
    int   masconFd = -1;            // 0x1b618d
    int   itemJustTime = 0;         // datItem+0x14 (0x6d4254): funcItemJustTime's frame counter (0 = idle); endItemJustTime 0x1c5ebc sets it to 0x708
    int   diaStatus20 = 0;          // getDiaStatus()+0x20 (VA 0x6d3650 = game_status+0x358): the ENJOY-MODE flag, 1 = Enjoy Mode / 0 = Normal Mode (NOT a lecture profile); the row of judgeTbl / ScoreTbl (judge_tbl.h judgeProfile)
    int   diaStatus08 = -1;         // DiaStatus+0x08 (0x6d3638): the route of the diagram, -1 = the whole
                                    //   diagram (Get_CopyGameStates 0x1f0790; set at the run start, stint::defaultDiaRoute)
    int   diaStatusBgEnvId = 0;     // DiaStatus+0x04 — the bg env id
                                    //   (drawEffectAll feeds it to
                                    //   GetBgUnitenv; the feather/focus
                                    //   values are dead on the ARM port)
    // setItem item-slot words (dia-status +0x24..+0x30, decompiled 0x1c5c79):
    // +0x24 item A index, +0x28 item-kazu count for A, +0x2c item B index,
    // +0x30 item-kazu count for B. item_kazu (0x425f30) = {5,5,5,5,5}.
    int   itemSlotA = -1;           // dia-status +0x24 (-1 = none)
    int   itemSlotACount = 0;       // dia-status +0x28
    int   itemSlotB = -1;           // dia-status +0x2c (-1 = none)
    int   itemSlotBCount = 0;       // dia-status +0x30
    int   judgeNaviDist = 0;        // 0x1c6d5d getJudgeNaviDist
    int   judgeDist = 0;            // 0x1c5fa1 getJudgeDist
    void* lecTxmDat = nullptr;      // 0x6d42d4 queueCancelLecture
    int   lecTxmState = 0;          // 0x6d42dc
    int   lectman = 0;            // 0x6d42d8 getLectMan (0x1c6fd4) — current lecture ID (entryLecture stamps it with the entry id; the door-close departure polls it for 0x87)
    int   lectState = 0;          // 0x6d42bc checkLectureMode — procLecture state (1 displaying / 2 PCM wait / 3 closing)
    int   lectDispCnt = 0;        // 0x6d42c0 — procLecture display counter (the 3000 cap)
    int   lectRecDisp = 0;        // the record +0x4c display counter (the ORIG keeps it in the record RAM; the port shadows it for the current record)
    bool  lectSkipKey = false;    // denkeyF[sel]+0x34 & 0x60 = df_just[sel], a ONE-TICK RISING EDGE of X / Z (latchLectSkipKey, lecture_native.h; procLecture 0x1c70ec state 2)
    bool  lectSkipDown = false;   // the previous sim frame's X / Z level (the edge detector of lectSkipKey)
    int   lectMinDisp = 0;        // 0x6d42b8 — entryLecture min-display-count filter
    int   lectBitIdx = 0;         // 0x6d42c4 — condition bit index (game_status+0x338 at entry)
    int   lectPcmFrm = 0;         // 0x6d42d0 — PCM frame counter
    void* lectRec = nullptr;      // 0x6d42e0 — current DGF_LectRecord in lectdat (stride 0x50)
    int   lectOobWord = 0;        // 0x5bb750 — _lect_navi0m static out-of-band word
    int   joinGameMode = 0;         // 0x1e8901 setJoinGame static
    int   itemFlg4254 = 0;          // (reserved)
    void* viewOuterAddr = nullptr;  // 0x1ddd8d ViewComDeleteWork
    void* viewCommandList = nullptr;
    void* viewMacroList = nullptr;
    void* trainrouteAddr0 = nullptr;// 0x1de795 setReplayCamera
    void* trainrouteAddr1 = nullptr;
    int   mapRendFlag = 0;          // 0x209735 RendMapON/OFF
    void* flarePdbctl = nullptr;    // 0x210c6d readSunFlare
    int   fadeParam = 0;            // 0x6d2224 inFade/outFade
    int   riltrainRunState = 1;     // 0x1b5865 checkRTFreeReady
    int   m6d16b4 = 0;
    int   m6d1728 = 0;
    int   continueMd = 0;           // 0x1c3e49 checkContinueGame static
    int   maxLife = 100;            // 0x1cbefd getMaxLife
    bool  secretDiaOpened = false;  // checkSecretDiaOpen (0x1c23d4) ran in this run's setClearData: MenuTopNeeds[4]
    int   runRetries = 0;           // game_status+0x18 (0x6d3310): retries of this run (setStartScore 0x1cb6a4 adds one per retry, max 100); MenuTopNeeds[5]
    int   highScoreTop = 0;         // 0x1c24a1 setHighScore
    int   lifeDisp = 0;             // outLife Points
    int   scoreDisp = 0;            // outScore score
    int   outPos28 = 0;             // out* widget pos/size resets
    int   outPos34 = 0;
    void* replayDataBase = nullptr; // 0x1fc6f1 get_replaystrainno
    void* titCircBase = nullptr;    // 0x1fe321 freeTitCircle
    int   trainInfoYam[0x140] = {}; // Tableset_Traininfo_* slots (0x50 words)
    int   trainInfoChu[0x140] = {};
    int   trainInfoOsa[0x140] = {};
    int   trainInfoTok[0x140] = {};
    int   trainInfoCon[0x140] = {};
    void* otTraininfo = nullptr;    // OT_traininfo table
    // 0x6cbe38 stAllData — the station chain initGameData (0x1a078c) builds
    // by walking gameDataAll[diagram] -> +0x20.  33 rows in the original
    // (Xcalloc(0x210) / 0x10); see stage_data.h for the layout note.
    std::vector<StationChainRow> stAllData;
    int   stAllStationMax = 0;      // 0x6cbe3c stationMax (chain length)
    int   changeGameDataNo = 0;     // 0x6cbe30
    int   changeReadGameDataNo = 0; // 0x6cbe34
    // useItem[2] (0x6d4268 / 0x6d426c = datItem+0x28/+0x2c): 1 while the item of slot A / B runs (controlItem 0x1c5d78, gamelogic/item_system.h).
    int   useItem[2] = {0, 0};
    int   lectPcmState = 0;         // 0x6d42cc checkLecturePcmPlay
    int   pcmCheck = 0;             // PcmCheck mirror
    int   lectOnceFlg = 0;          // 0x6d4314 SpeedLimitLect_Pass
    int   lectFlg30 = 0;            // 0x6d4310 CheckEventLecture tag-0x30 latch
    int   lectShownFlg = 0;
    void* mapOkiAnim = nullptr;     // 0x1ef0f9 GetAnimOkiID
    int   atsSig8 = 0;              // 0x1bcf95 getStartSignalColor
    int   atsSig16 = 0;
    void* semem = nullptr;          // 0x20d4e1 freeSeMem
    void* voiceStatus = nullptr;    // 0x20ce01 setVoiceEndflag
    void* ifcode = nullptr;         // 0x1ad69d queueIconData (ifcode+4)
    void* carPdbctl = nullptr;      // 0x1e48cd readCar
    int   trainInfoIdx = 0;         // diagram metadata +0x40 (Traininfo)
    int   speedOverLectFlg = 0;     // 0x6d42f8 checkSpeedOverLect
    int   kankoLongNoProFlg = 0;    // (reserved)
    void* objctl = nullptr;         // 0x200b95 freeObjectAll
    int   objEnd = 0;
    int   objSearch = 0;
    void* tMovieset = nullptr;      // 0x1faf71 procMovieMenu
    int   fadeMode = 0;             // 0x1e44b5 checkStartDemoFade
    int   fadeCol = 0;
    int   keyinfo = 0;              // 0x219c15 MMenu_Getkey
    int   keybuffercnt = 0;
    int   farBGNo = 0;              // 0x1a51d1 changeBg
    int   chgMode = 0;
    int   oldTimNo = 0;
    void* camRotX = nullptr;        // 0x1de7e9 setSTrainDemoCamera
    void* camRotY = nullptr;
    void* camLen = nullptr;
    int   camerasp = 0;             // 0x1cc0b9 outCameraSp
    // procCameraSp (0x1cc128) — the camera-view-changed popup fade driver.
    // State block at 0x6d45e8 (_ZL8camerasp): mode +0x00 (the `camerasp`
    // field above), val +0x04, frame counter +0x08 (unconditional ++, wraps
    // >0x27 -> 0), flag-ptr +0x14, shade ptr +0x18, record 1 +0x1c,
    // record 2 +0x20, count +0x24. Offsets +0x0c..+0x10 unreferenced.
    int   cameraSpVal = 0;           // 0x6d45ec (+0x04) fade accumulator 0..0x80
    int   cameraSpFrameCtr = 0;      // 0x6d45f0 (+0x08) 0..0x27 wrap counter
    void* cameraSpFlagPtr = nullptr; // 0x6d45fc (+0x14) flag struct: latch +0x34, icon X +0x24
    void* cameraSpShade = nullptr;   // 0x6d4600 (+0x18) _sprshade* for shadeAlpha
    void* cameraSpRec1 = nullptr;    // 0x6d4604 (+0x1c) colour record 1 (base*0x60)
    void* cameraSpRec2 = nullptr;    // 0x6d4608 (+0x20) colour record 2 (base*0x40)
    int   cameraSpCount = 0;         // 0x6d460c (+0x24) record count
    int   creditput = 0;            // 0x1ab62d outCredit
    int   explmsgX = 0;             // 0x1ab92d entryExplainMsg
    int   explmsgY = 0;
    void* explmsgDataBase = nullptr;// explmsgdata table (0x10 stride)
    Intro intro;                 // 0x6d4a40..0x6d4a5c intro-text overlay (procIntroduction)
    int   eventTagIdx = 0;          // 0x6d4ce8 event_tag (BN 0x1d4ffc / 0x1d5028): index into evt.groups[0]
    int*  menuKeySrc = nullptr;     // 0x1dbc69 setMenuInKey source keys
    // ── track cant / camera roll (2026-08-12u) ────────────────────────────
    // cantDegrees is the RAW trRilGetRouteCantAngle @0x00208e40 result at the
    // current run position, in DEGREES (RailTable +0x0c, signed Q8).  It is
    // the input SetViewCant2/CompViewCant2 consume.
    //
    // cantAngle is `_ViewCant` @0x006d5614, in RADIANS: GameViewProc
    // @0x001dc358 line 385 keeps its own smoothed copy and hands it to
    // WinSetViewXYZ as param_6 = ROLL.  This is the CAB camera's roll.
    // (Provenance corrected 2026-08-12u: the old `0x1dd00d SetViewCant2`
    // comment here was wrong -- SetViewCant2's only caller is
    // setShashouCamera @0x001de819, the CONDUCTOR camera, and SetViewCant2
    // does no smoothing at all.  The cab path is the GameViewProc inline
    // chain, whose state is _ViewCant.)
    float cantDegrees = 0.0f;       // 0x208e40 trRilGetRouteCantAngle (deg)
    float cantAngle = 0.0f;         // 0x6d5614 _ViewCant (rad, smoothed)
    void* kmBuff = nullptr;         // 0x1e1f05 exitKanji
    void* kanjiSys8Ptr = nullptr;   // kanjiSys +0x8 data ptr
    int   kanjiSysC = 0;
    void* kanjiSys10 = nullptr;
    int   kanjiSys20 = 0;
    int   kanjiSys24 = 0;
    void* replayTimeData = nullptr; // 0x1ec189 setReplayTimeData
    int   replayStartNoWk = 0;      // 0x1ec7f1 initSReplay
    int   replayMode = 0;
    int   replayFrameAdd = 1;
    void* mapFileTbl = nullptr;     // 0x1ee755 GetMapFile
    void* mapTexFileTbl = nullptr;  // 0x1ee785 GetMapTexFile
    void* titputData = nullptr;     // 0x1fe741 inTitPut (titputdata)
    void* scheduleTbl2 = nullptr;   // 0x2135d5 GetStartTime rows
    int   tablesetTimeVal = 0x1c9;  // Tableset_Time base offset
    int   tEntryCmdYam[0x140] = {}; // Tableset_Time entry-command slots
    int   tEntryCmdChu[0x140] = {};
    int   tEntryCmdOsa[0x140] = {};
    int   tEntryCmdTok[0x140] = {};
    int   tEntryCmdCon[0x140] = {};
    int   lightDisp = 0;            // 0x17ca11 DispLight
    int   lightDisp2 = 0;
    void* trainReadyTbl = nullptr;  // 0x1b3919 checkTrainReady (0xab-word rows)
    void* okiFlareList = nullptr;   // RilOkiCheck* model lists
    void* okiDeleteList = nullptr;
    void* wallWireList = nullptr;
    void* okiHumanList = nullptr;
    void* okiReflList = nullptr;
    void* okiMoveList = nullptr;
    void* okiScrollList = nullptr;
    // 0x6d8b60 SpecialModel — 16000-byte (0x3e80) model-slot bitmask. The
    // CheckSpecialModel port (check_special_model.h) walks all 16000 slots,
    // zeroing each up front + marking 1 when the slot id is a special model.
    // The session owns the mirror; the port's p_specialModel seam binds here.
    uint8_t specialModel[0x3e80] = {};
    static_assert(sizeof(specialModel) == 0x3e80, "specialModel is 16000 bytes (0x3e80)");
    void* libTrainModels = nullptr; // 0x1f77cd procLibTrainModel
    int   libTrainCount = 0;
    int   itemWCount = 0;           // datItem+0x1c (0x6d425c): funcItemWScore's frame counter
    int   scheduleMode02 = 0;       // 0x20ec75 getStationStop
    int   trainLen = 0;             // 0x6d5de8 _ZL8trainLen: the camera code's static (setCameraLib / clearCameraLib, native_ports.h), NOT the station train length
    // 0x6ec178 _ZL8trainLen: the STATION train length in metres (setStationTrainLen 0x20ec49 writes it, only setGameData 0x1a0cd0 calls the setter: trainStatus+0xc =
    // getTrainLen_direct's total of 2 * trainmdl +0x20 over the cars of the train form, 0x41a00000 = 20.0 without a train row). checkEventFunc 0x1bb3f4 reads it for the
    // tail position (_RunPos - trainLen * _RunDir), getRunPos_back 0x1bb239, trStSetMainStationEvent 0x20e870. The port kept both statics in `trainLen`: setGameData
    // wrote 1101004800 (the float's bits converted as an int), and clearCameraLib (the end of the replay camera) zeroed it.
    float stationTrainLen = 0.0f;
    int   outPos24 = 0;             // HUD in/out position fields
    int   gamesePassTrainVolA = 0;  // 0x1e11fd clrPassTrainSeData
    int   gamesePassTrainFlag20 = 0;
    int   ttlBk0 = 0;               // ttlBk scratch
    int   ttlBk4 = 0;
    int   keyModel0 = 0;            // Model_Key0/Photo_Key0
    int   keyPhoto0 = 0;
    void* introStatesPtr = nullptr; // (reserved)
    int   titlemanS = 0;           // 0x6dcbb0 title state (S2 variant at +4)
    int   debugStartLine = 0;       // 0x1efef1 debug start line
    void* segstatus = nullptr;      // 0x20ab2d _getSeStatus
    void* vpheadBase = nullptr;     // 0x6ebf08 _getVPheadG
    void* sememBase = nullptr;      // 0x20d435 CancelSeMem
    void* bgPicBase = nullptr;      // 0x6cdc20 entryBgPic
    void* endmanageBase = nullptr;  // 0x1b7c31 setEndManageInfo
    int   titCircleSrc[4] = {};     // 0x6e1604..0x6e1610
    int   titCircleDst[4] = {};     // 0x6e1624..0x6e1630
    void* mapMusicList = nullptr;   // 0x1d927d MapMusicPlay
    int   timeZonePolicy04 = 0;     // MapMusicPlay selector
    // Counts the run starts: beginRunFromDiagram (route_loader.h) bumps it, the sun flare (render/sun_flare_glue.h) runs InitSunFlare when it changed
    // (the original calls InitSunFlare from initMapMainAfter 0x1e78cc at every map start; the port's area pack swaps are not map starts).
    uint32_t runSerial = 0;
    void* spsign = nullptr;         // 0x1d7385 freeSpSign
    int   condModeFlg = 0;          // 0x1e5e29 conductor reset
    int   conStTbl = 0;
    int   condFuncFlg = 0;
    int   dispQuestionFlg = 0;
    int   fadeMFlg = 0;             // 0x1ea02d pFuncWinIn
    int   pfuncWinMde = 0;          // pFuncWinIn()::mde
    int   pfunc = 0;                // pFuncWinIn() pFunc
    int   saveloadState = 0;        // 0x1efded save/load subprocess state
    int   gameseCtlFumikiriCh = -1; // gamese channel controls
    int   gameseCtlHornCh = -1;
    int   gameseCtlAtsCh = -1;
    int   gameseCtlBrakeSqCh = -1;
    int   gameseCtlKankyoCh = -1;
    int   gameseCtlPassTrainCh = -1;
    void* _lectWordMenu = nullptr;  // (reserved)
    void* extCapa = nullptr;        // 0x1b96fd getExtCapa
    void* polySearch = nullptr;
    void* spSearch = nullptr;
    int   spMax = 0;
    int*  guideTbl = nullptr;       // 0x1cf9dd outGuide
    void* denkeyF = nullptr;        // 0x1fa825 Model_Key2 denkeyF
    int   routeDispCnt = 0;         // 0x1d85e5 CheckStartStationInt
    int   dispEndFlg = 0;
    void* weatherTbl = nullptr;     // 0x432b4c Tableset_Weather base
    void* otEnginform = nullptr;    // Tableset_Enginform base
    void* lootEntryname = nullptr;  // _T_loot_entryname rows
    // 0x6cbe2c readGameDataAddr / mainGameDataAddr — indices into
    // kGameDataRecs (the original stores DGF_GameData*), -1 == NULL.
    int   mainGameDataAddr = -1;    // 0x1a0b39 freeGameData
    int   readGameDataAddr = -1;
    int   stChainDataMax[3] = {};   // 0x6cbe40 (array of 3, stride 4)
    int   introPhoto4c = 0;         // 0x6dce4c set_introphoto_init
    int   introPhoto50 = 0;
    int   introPhoto54 = 0;
    int   titlemanS3 = 0;           // 0x6dcbb8
    int   moviecnt = 0;             // 0x1f12b9 __tm_movie
    int   endmanage0 = 0;           // 0x1b7c69 initEndManage fast slot
    int   endmanage4 = 0;
    int   saveLoadStates = 0;       // 0x1fd2e1 procSaveloadMenu
    int   fastlg12 = 0;             // 0x21e48d Farst_Flg_Zero
    int   resultputBk = 0;          // 0x6e137c
    int   endscoreBk = 0;           // 0x6d23b8
    // procKiraStar (0x1d7c08) — the exact-stop ★ sparkle instances
    // (0x6d508c / 0x6d5290, stride 0x204, end 0x6d54f4) and the shared
    // maxno/size tables (inKiraStar 0x1d7b11 / initKiraStar populate these).
    KiraStar kiraStarInst[2];    // 0x6d508c + 0x6d5290
    void* delayfree = nullptr;      // 0x1b1e11 initDelayFree
    void* dfreecur = nullptr;
    int   delayfreemax = 0;
    int   itemBrakeCount = 0;       // datItem+0x0c (0x6d424c): funcItemBrakeUp's frame counter
    int   itemAccelCount = 0;       // datItem+0x04 (0x6d4244): funcItemSpeedChange's frame counter
    void* speedMeterPtr[4] = {};    // 0x6d4bd0 setSpeedMeter
    void* mapWork[2] = {};          // 0x1e18b9 InitMapWorkD
    void* itemKazu = nullptr;       // setItem counts
    void* bgunity = nullptr;        // 0x1a5009 GetBgTrainTimeMode
    int   bgwordmanState = 0;       // 0x1aad31 freeBgWord
    int   dispcond = 0;             // 0x1c37f9 freeDispConductor
    int   passDiff = 0;             // Teitsu pass-display fields
    int   passSpeed = 0;
    int   passExpectTime = 0;
    int   queueGameSpState = 0;     // 0x6d4b9c freeGameSp
    void* kankoList = nullptr;      // 0x1de9a1 PlayKanko_HeisokuSignal
    int   wgpmax = 0;
    void* mapAreaTbl = nullptr;     // 0x209601 PosToMapArea
    void* titleTex = nullptr;       // 0x6dcbc0 freeTitle
    void* gsBack = nullptr;         // 0x1e8755 copyJoinGameStatus
    void* eventGrpList[5] = {};      // 0x1c1539 group addr sets
    void* eventGrpListBottom[5] = {};
    void* eventGrpPoint[5] = {};
    void* eventGrpPoint1000[5] = {};
    void* eventGrpPointBack[5] = {};
    int   eventGrpMax[5] = {};       // getEventGrpMax per group
    int   demoWaitMax = 0;           // play2DDemo0/1 wait frame
    float trainCant = 0.0f;          // 0x1de819 setShashouCamera
    int   jumpStationNo = -1;        // 0x1ee519 checkMapChg
    int   systemTime = 0;            // 0x1eefdd ChangeMapBank
    int   mapBank = 0;
    int   weatherMapFlag = 0;        // MapMapping gates
    void* ttrSearch = nullptr;       // 0x2141f1 initTxmTrans
    void* ttrEnd = nullptr;
    int   ttrmax = 0;
    int   atsCTm = 0;                // 0x1bc6d9 initSignal
    int   atsFrm = 0;
    int   atsTop = -1;
    int   sigEventTop = 0;
    int   atsTopAspect = 0;         // ATS aspect mirror (event signals)
    int   slopeGuide = 0;           // 0x1bb0d5 setSlopeEvent guide slot
    int   hornEventArm = 0;         // 0x1bb7e9 setHornEvent latch
    int   evtHornLatched = 0;
    uint32_t seEventQueue = 0;      // sound-group event flags (setRailTapSE..)
    int   padBuf = 0;
    void* entry1 = nullptr;          // 0x1abf4d freeEntry1
    int   entry1cnt = 0;
    int   kankoSEChannel = -1;       // 0x1df22d stopKanko
    int   kankoPlaylst = 0;
    int   kankoPlaySE = 0;
    int   kankoGapTime = 0;
    int   kankoEndflag = 0;
    int   gameseCtlRainVolA = 0;     // 0x1e1385 changeRainVol
    int   gameseCtlRainUnk18 = 0;
    int   lootrainStates32 = 0;      // 0x1fa535 set_train_states
    int   lootrainStates36 = 0;
    int   mapFadeMode = 0;           // 0x1e7fe5 fadeInMap
    // ── Demo fade _regpoly (initStartDemoFade 0x1e43d5) ──────────────────
    // The original's _regpoly fade box @ 0x5c8c90 (19 words, 0x4c bytes), passed
    // to entryFastBox (0x1ae870). The fade CONTROL globals @ 0x6d67f4 are the
    // existing s->fadeMode/fadeCol/fadeDist/fadePm fields (above), read by
    // drawStartDemoFade/checkStartDemoFade/freeStartDemoFade.
    uint32_t demoFadeRegpoly[19] = {};  // 0x5c8c90 _regpoly (0x4c bytes)
    static_assert(sizeof(demoFadeRegpoly) == 0x4c, "demoFadeRegpoly is 19 words");
    int   engineVol[8] = {};         // 0x1e15cd off_seEngine
    int   enginePlay = 0;
    int   titleMenuTex = 0;          // 0x1f1661 initTitle
    int   movieDca70 = 0;            // movie_play extras
    int   movieDca64 = 0;
    int   setFastAnnounceFlg = 0;    // 0x1e5d71 SetFastAnnounce
    int   seintWords[8] = {};        // 0x1e1525 initEngineSe
    int   stoplectType = 0;          // 0x1c7619 entryStopLecture
    int   endRunLectFlg = 0;
    int   endRunLectCnt = 0;
    void* carSlotsBase = nullptr;    // 0x6d6850 car slots
    int   joinEndMode = 0;           // 0x17cd71 writeJoinEnd
    int   joinEndFrame = 0;
    void* sechanBase = nullptr;      // 0x20d70d playSeLoop rows
    int   objmax = 0;
    int   stationListUnk18 = 0;      // trStCheckStationJoin state
    int   fadeDist = 0;              // 0x1e443d setStartDemoFadeMode
    void* cantAngleTbl = nullptr;    // 0x208bd5 trRilGetCantAngle rows
    void* atsSignalTbl = nullptr;    // 0x1bcf29 changeStartSignalGo
    int   ttaiOkCnt = 0;            // 0x1c1005 GetTeitsuTeisokuEventTop
    int   ttaiFlg = 0;
    int   ttTblCnt = 0;
    int   teitsuRecIdx = -1;         // current teitsu record (-1 = none);
    // 2026-10-15: the ORIG's TrnFormation_ mirror (DGF_TrainDataRecord
    // .train_formation_id_08) — the route walker's _CurrentPoint source
    // (___run sets _CurrentPoint = trainType around every RilMoveRoute).
    int   trainFormationId = 0;
                                    // evteitsu = &kTeitsuRecords[recIdx]
    int   teitsuStationKey = -1;    // station the chain is latched to
    int   fadeMapMode = 0;          // fadeOutMap/mapFade state
    int   fadeMapFrame = 0;
    int   sanKyoriFlg = 0;          // 0x1a4f21 AutoRun_NextStation
    int   kmSpeed = 0;
    int   sanKyoriHo = 0;
    float eventKyori = 0.0f;
    float maxSpeed = 0.0f;
    float himaxSpeed = 0.0f;
    void* deadLineEvent = nullptr;  // 0x1be9cd setDeadLineEventPointTop
    int   menuinfo = 0;             // 0x1ef711 MenuInit
    int   menuSubProc = 0;
    int   selMenu = 0;              // 0x1e9ec1 pFuncSoundSet
    float stopPos = 0.0f;           // 0x1ee579 moveMap
    float distStopMax = 0.0f;
    void* overtakeTbl = nullptr;    // 0x1ca3fd OverTake_Init
    void* wordmenu = nullptr;       // 0x224859 cancelWordMenu
    void* defmenu = nullptr;
    void* railTagTbl = nullptr;     // 0x208fd1 trRilGetRouteRailType
    void* sesysBase = nullptr;      // 0x20d3a9 CancelSe
    int   entry1max = 0;            // 0x1abebd initEntry1
    int   mcmWait = 0;              // 0x1ad999 McmLastAsk
    int   startStationDispFlg = 0;  // 0x1d91ad EntryDispStartStation
    int   stationStartDispCnt = 0;
    int   stationStartOutCnt = 0;
    void* judgeTbl = nullptr;       // 0x1c6411 getJudgeTimeColor rows
    int   movieDca6c = 0;             // movie_play secondary slot
    int   setReplay = 0;             // 0x1e75c1 initMapStationStop
    void* pdbctl = nullptr;          // 0x204e15 freePdbCtl/initPdbCtl
    float comLim = 0.0f;             // 0x1bdd19 setCommonSpeedLim
    float comAtc = 0.0f;
    void* rainTblBase = nullptr;     // 0x1cb011 SetStationRain
    void* wgpGroups = nullptr;       // 0x196b81 WgpOpen
    int   windowGroupNum = 0;
    int   rendPow = 0;               // 0x209d5d SetRendPow
    void* kankoLst = nullptr;        // 0x1df055 EntryKankoList
    void* lootPointstation = nullptr;// Tableset_Statin_Yam
    void* otStatinYam = nullptr;
    void* secretDiaTbl = nullptr;    // 0x1c23d5 checkSecretDiaOpen
    int   nowSection = 0;            // 0x1bb5bd checkTriggerPass
    int   gameseCtlFumikiriVolB = 0; // gamese voice volumes
    int   gameseCtlHornVolA = 0;
    int   gameseCtlAtsVolA = 0;
    int   gameseCtlCouplingCh = -1;
    int   gameseCtlCouplingVolB = 0;
    int   lowerneeds20 = 0;
    int   lowerneeds2c = 0;       // 0x6d6184 gamese_lowerneeds+0x2c - _RunPos snapshot at branch
    // 0x6d556c TrainHType — InitTrainLight (0x001db768) loads it from
    // getTrain_direct2()+0x1c (DGF_TrainDataRecord.train_se_selector_1c,
    // authored domain 0..7) and DispTrainLight indexes YPos_L @0x0042a3c0
    // with it.  It is also `_CockpitType` (GameViewInit @0x001dc2ac reads the
    // same +0x1c), which indexes _DefaultEyePos for the cab's eye height.
    // The authored train-data records themselves are not loaded, but the
    // field is extracted per diagram (kDiagramTrainHType,
    // diagram_meta_data.h) and latched at run start in main.cpp beside
    // bgLightNo (2026-10-17; before that it was a hard 0).  The default 0 is
    // only what a GameState carries before a run starts.
    int   trainHType = 0;
    void* riltrainBase = nullptr;    // entryRilTrainNoQueue
    float gSensePower = 0.0f;        // 0x1b9621 setGsensor
    float preRunMove = 0.0f;
    float preDiff = 0.0f;
    int   dpat16 = 0;               // 0x1ea201 changeDispPattern
    int   kankoStopFlg2 = 0;        // PlayKanko_StationStart
    int   airBrakePressBk = 0;      // 0x1b94fd BrakeFunc_400
    int   randCursor[2] = {};       // Allmenu_Arrow_Inmove
    int   atcLecPass = 0;           // 0x1ba941 setAtcLimit
    int   ttaiOkCntBk = 0;          // (reserved)
    int   itemChoiceNo = 0;         // 0x1f02f9 item_choice2
    int   taikenStates4 = 0;         // 0x1fe0b1 procTaikenMenu counter
    int   getMcInfoWord = 2;        // loadGameData mcard info
    int   speedLimit = 0x1a;          // 0x1bdab9 setSpeedLimit (0x1a = no posted limit; initCommonSpeedLim sets it)
    float comLimNext = 0.0f;        // initCommonSpeedLim next-limit
    int   bFrm = 0;                 // setSpeedLimit frame gate
    int   spdEventTop = 0;          // setSpeedEventPointTop
    int   sigEventTop2 = 0;         // setSigEventFront
    int   kankoEndflagBk = 0;       // KankoMan
    int   stationIntMode = 0;       // 0x1d80a5 InitStationInt
    int   timeMode = 0;             // setJoinTimeAlpha
    int   timeAlpha = 0;
    int   kaizyoFlg = 0;            // 0x1a3fa9 AutoRun_Init
    int   railTagId2 = 0;           // playDemo MainRailTag
    int   mdeConn = 0;              // connectionImpact
    float s_cameraRollOverride = 0.0f; // ViewComSetMacro(_Per)
    int   joinTime = 0;              // 0x1d0b51 initJoinTime
    void* fumikiriTop = nullptr;     // 0x1bc0cd controlFumikiriEvent
    int   onFumikiri = 0;
    int   useBuff = 0;               // 0x1ec569 entryReplay
    int   titCircleFrame = 0;        // 0x1fe37d procTitCircle
    int   flareOn = 0;               // 0x210cd5 InitSunFlare
    int   modelInfoBufferID = 0;     // 0x1950f1 ClearModelBuffer
    int   mapMoveFlg = 0;           // (reserved)
    int   readMapDataNext = 0;      // map loads
    int   animDataID = 0;
    int   mapDataID = 0;
    void* optionMenuTex = nullptr;   // 0x1ef691 MenuQueue
    void* sprattachPool = nullptr;   // 0x20d801 initSprAttach
    int   sprattachMax = 0;
    // procChainScore (0x1cd070) — the chain-score presentation. The original
    // state block 0x6d4628 is ONE int array (&chainscore[n] = base+4n) with
    // overlapping scalar/array views; the port mirrors it as named members
    // (pointers widened to void* — the original's 32-bit pointer words cannot
    // hold host pointers). Layout: mode [0], phase [1], score cells [2..0x31]
    // (chain i: score [i+2], arrival count [i+0x1a], cumulative [i+0x1b];
    // the mode-2 init memsets words [2..0x19] = cell[0..23]), pending [0x32],
    // idx [0x33], lastIdx [0x34], particle mode [0x35], count [0x36], se code
    // [0x37], angle step [0x38], particle angles [0x39..0x3d], velocities
    // [0x49..0x4d], the cfg POINTER [0x5b] (float storage: mode 2 =
    // 900/160/0x17c/0xa0/0, mode 4 = 380/160/-20/0xa0/0), per-chain spawn
    // records [0x5c..0x60], sprites [0x61..0x66] (master [0]), and the 24
    // record pointers [0x67..0x7e] the epilogue walks (0..2 score digits,
    // 3 bonus width, 4..8 arrival digits + per-chain recs, 9..23 particles).
    int   chainscoreMode = 0;        // 0x6d4628 (chainscore) mode 1..4
    int   chainscorePhase = 0;       // 0x6d462c
    int   chainCell[48] = {};        // 0x6d4630..0x6d46ef (&chainscore[2..0x31])
    int   chainPending = 0;          // 0x6d46f0
    int   chainIdx = 0;              // 0x6d46f4
    int   chainLastIdx = 0;          // 0x6d46f8
    int   chainPMMode = 0;           // 0x6d46fc particle mode (0/1/2)
    int   chainCount = 0;            // 0x6d4700 particle count
    int   chainSeCode = 0;           // 0x6d4704
    int   chainAngStep = 0;          // 0x6d4708
    int   chainPAngle[16] = {};      // 0x6d470c..0x6d4748 (+0xe4+4k, one per particle: chainCount is up to 0x10)
    int   chainPVel[16] = {};        // 0x6d474c..0x6d4788 (+0x124+4k)
    void* chainAttach[2] = {};       // 0x6d478c / 0x6d4790: the two attach groups (A: the "N chain" caption, B: the points digits; hud_chain.h)
    void* chainCfg = nullptr;        // 0x6d4794 pointer to the float cfg storage
    void* chainRec[5] = {};          // 0x6d4798..0x6d47a7 (+0x170+4n) per-chain
                                     //   spawn records (floats +0/+4, ints
                                     //   +0x24/+0x28/+0x34)
    void* chainSprite[6] = {};       // 0x6d47a8..0x6d47c0 (+0x180+4i; master [0])
    void* chainRecPtr[25] = {};      // 0x6d47c4..0x6d4824 (25 entries; chainAlphaTbl starts at 0x6d4828): 0..2 score digits,
                                     //   3 bonus width, 4..8 arrival digits +
                                     //   per-chain recs, 9..24 particles
    int   chainAlphaTbl[25] = {};    // 0x6d4828..0x6d488c the chain fade array
    int   subProc = 0;               // 0x1f00c5 movie_play
    int   ttlMde = 0;                // 0x1e6b31 goFuncEndLast
    int   trainDir = 0;             // 0x1de739 clearCameraLib
    int   replayEnjoyData0 = 0;     // 0x1ebc95 setReplayEnjoyData_sub
    int   sprmovemax = 0;           // 0x20d9e1 initSprMove
    void* lvlTxmDir = nullptr;      // 0x205921 initLvlTxmTexture
    void* lvlPdbDir = nullptr;      // 0x2058ad initLvlPdbTexture
    int   lvlCount = 0;
    int   sigAnimSlot[0x80] = {};   // 0x213c09 SetSigAnim (8-byte slots)
    int   wmWordSize[4] = {};       // 0x224621 entryWM_wordSize
    int   wordMenuState = 0;        // 0x224951 checkOpenWordMenu (wordmenu+0x74)
    int   wordMenuState2 = 0;       // 0x224969 checkCloseWordMenu (wordmenu+0x8644)
    int   sigChk = 0;              // 0x1bcef1 setChuukeiEvent (BLOCK_D)

    // Tutorial/lecture engine state (BLOCK_I_TUTORIAL.md, see lecture.h).
    LectureState lecture;

    // Menu-flow states (BLOCK_C/BLOCK_H/BLOCK_I clean-room ports; structs in
    // core_types.h — end-of-run lecture chain, replay station-
    // range picker, options screen, memory-card save state; the pause menu is graphics/pause_menu.h).
    EndRunLectState endRunLect;
    ReplayMenuState replayMenu;
    JoinState join;              // G7: two-train coupling walk (JoinMap)
    bool joinOnNextStop = false; // set by the run layer when the diagram joins
    OptionsState options;
    SaveCardState saveCard;

    // Gameplay-triggered sound-event queue (BLOCK_K_SOUND.md controlGameSe
    // family): pushed here so game_loop.h stays free of any audio-backend
    std::vector<GameSeEvent> pendingSeEvents;
    int prevPenaltySum = 0;              // penaltyAccum snapshot for SE edge detect
    int brakeSquealActiveFrames = 0;   // controlBrakeSquealSe's 301-frame window
    bool brakeSquealChannelActive = false;
    // Lecture display check flags (BLOCK_I_TUTORIAL.md, lecture.h)
    // Per-hint-ID "already shown" flags for LectDispCheck (64-byte flag array).
    LectDispFlg lectDispFlg;
    // Diagram index for setClearData/setRouteRunDone (progression)
    int diagramIndex = 0;
    // Route index within the diagram for setRouteRunDone
    int routeIndex = 0;
    // Route max selector (inclusive bound for route completion)
    int routeMaxSelector = 0;
    // A run of one route (a chip of the route-select page, dia_status+0x08 >= 0) plays the slice [legSeqOffset ..] of the diagram's
    // authored sequence and [legStopOffset ..] of its stop list (diagram_leg.h): the diagram's per-station save bytes keep the full
    // table's indices, so the leg adds these to its own station indices. 0 for a whole-diagram run.
    int legSeqOffset = 0;
    int legStopOffset = 0;

    // ── Playable vertical slice (docs/PLAYABLE_SLICE.md) ──
    // Menu/flow state: title → route/diagram select → departure → run →
    // game-over/route-complete screens. Rendered by render/menu_overlay.h.
    MenuFlowState menuFlow;

    // Run itinerary for the selected diagram (binary-faithful StopPos model;
    // see route_loader.h): runStopDist[i] = cumulative meters from the run
    // start to stop i ALONG THE TRAVEL DIRECTION (monotone; a reverse
    // diagram — stage direction 0, the train runs against the route links —
    // walks the chain DOWN one station spacing per leg, runTravelStep's
    // negated wrap), runStopKeys[i] = the station key. runProgress is the
    // meters traveled so far in the travel direction (starts 0 at the first
    // stop's platform). DistStop = runStopDist[next] - runProgress,
    // recomputed each frame like trStUpdateDist.
    std::vector<float> runStopDist;     // cumulative travel meters per stop
    // Full authored station sequence for this run (mode 0 = pass station,
    // 1 = stop) — eventPassLine (0x1be958) advances the active station at
    // pass stations so teitsu/taikou chains keyed there can arm; the
    // itinerary stop list (runStopDist/runStopKeys) covers mode-1 only.
    std::vector<int>   runStationSeqKeys;   // keys, authored run order
    std::vector<int>   runStationSeqTime;   // parallel: the schedule rows' time of day (s); empty without pass stations (judgePassStationTime)
    std::vector<int>   runStationSeqStart;  // parallel: GetStartTime 0x2135d4 of every schedule row (arrival h:m:s + the row's +8 word, none for the diagram's first row); empty like runStationSeqTime
    // GetStartTime(stationStatus + 8): the time challenge's base (getDispData(0) 0x1d9c54, Ghidra: `GetStartTime(*(int *)(getStationStatus() + 8)) + ttdtbl[3]`). stationStatus + 8 is the active
    // station's row, which steps at every station PASS (trStThroughMainStation) as well as at a leg start, so after a pass the base is the passed row's time, not the last stop's.
    // `fallback` = the old stop-indexed value, for the runs whose sequence carries no row times (the Yamanote copies).
    int getStartTimeActive(int fallback) const {
        static const bool off = [] { const char* e = std::getenv("DGF_TT_START_ACTIVE"); return e != nullptr && e[0] == '0'; }();   // DGF_TT_START_ACTIVE=0 opts out (the stop-indexed base of before 2026-11-12)
        if (off) return fallback;
        if (activeStation >= 0 && activeStation < static_cast<int>(runStationSeqStart.size())) return runStationSeqStart[static_cast<size_t>(activeStation)];
        return fallback;
    }
    std::vector<int>   runStationSeqCam;    // parallel: the schedule rows' word +0x1c (replay camera record / side flag; scheduleRowWord1c)
    std::vector<float> runStationSeqPos;    // cumulative meters per entry
    std::vector<int>   runStationSeqMode;   // 0 = pass, 1 = stop
    // trStUpdateDist (0x2105e4) targets: the authored stop marker route
    // positions (sel-0x15 events) per itinerary stop (parallel to
    // runStopKeys) and per authored station (parallel to runStationSeqKeys);
    // routeId < 0 = no authored marker for that station -> the chain-metre
    // fallback. stationTargets keeps the original's mutable _SerchDirNext /
    // _SerchDirStop (flipped when a target falls behind the train).
    std::vector<RoutePosition> runStopRoute;
    std::vector<RoutePosition> runStationSeqRoute;
    StationRouteTargets stationTargets{};
    int stationTargetsStop = -1;   // itinerary index stationTargets.stop was loaded for
    int stationTargetsNext = -1;   // sequence index stationTargets.next was loaded for
    bool distFromRouteGraph = false;  // this frame's distStop/distNext came from trStUpdateDist
    int activeStation   = 0;   // index into runStationSeq* (the NEXT
                               // authored station ahead of the train)
    int activeStationKey = -1; // its schedule key (getStationStatus+…)
    std::vector<int>   runStopKeys;     // station key per stop (0..28)
    std::vector<int>   runStopDwell;    // per stop: the arrival-jingle
                                        // tone (dwell + 2183, the
                                        // PlayKanko_Station family)
    std::vector<int>   runStopDwellSec; // per stop: schedule_ptr_14[stop].dwell_seconds_14 (+0x14), raw seconds (mapstart_DoorClose 0x1e98b8)
    std::vector<int>   runStopRate;     // per stop: schedule_ptr_14[stop].rate_display_value_0c (+0x0c) = ttTrainInit's Josyaritsu_ (passenger load %)
    std::vector<int>   runStopTimes;    // scheduled arrival seconds-of-day per stop
    std::vector<int>   runStopTimeAdjust;     // per stop: schedule record +0x08 (time_adjust_seconds_08), InitTimeCtl's clock advance at the leg start
    std::vector<int>   runStopTimeThreshold;  // per stop: schedule record +0x10 (time_adjust_threshold_seconds_10), InitTimeCtl's lateness limit
    std::vector<int>   runStopDepart;   // per stop: GetStartTime (0x2135d5) = scheduled arrival + the row's +8 word (stop 0: the arrival), the
                                        // time-challenge target base (getDispData(0): GetStartTime(station) + target)
    bool               ttNativeDrive = false;   // the native Teitsu panel (hud_teitsu.h) advances TTmode: teitsuModeStep stands down
    int itineraryIndex = 0;             // next stop to serve
    // Taikou chain latch (BLOCK_G checkTaikouEvent, commonMapFunc step 17):
    // the per-station pass/join chain state of the current diagram.
    const char* taikouDiagramTitle = nullptr;  // diagram title -> table name
    std::shared_ptr<tkrun::Sys> tkSys;         // DGF_TAIKOU_RUN=1: the other-train system (TaikouControl port); null = off
    int         taikouEventCount = 0;          // chain records at the station
    int         taikouTrainForm = 0;           // +0x0c train form
    float       taikouRouteScale = 0.f;        // +0x34 RilMoveRoute scale
    int         taikouLineDirection = 0;       // fired trigger's line_direction (RailTrigEntry +0x06; TaikouControl 0x1bf84a)
    uint32_t    taikouPointPack = 0;           // +0x18 PointPack branch bits
    float       taikouPassPos = 0.0f;          // run meters of the last
                                               // taikou-class crossing (the
                                               // passing-train render anchor)
    uint32_t    taikouMode = 0;                // +0x24 join/mode word
    bool        taikouJoinArea = false;        // mode == 5 (Join00..12 chairs)
    bool arrivalJudged = false;         // host latch: the stop line was judged (gm_over.h's final-stop test); NOT the original's judged flag (that is wideStopFlag)
    // The ORIG's Continue registers (stationStat, base 0x6ec13c; Ghidra and Binary Ninja agree, see GameLoop::continueSeatRow): activeStation is stationStat+8
    // (0x6ec144, the current ordinal in the authored rows, pass rows included: 0 at the map start, ++ per pass by trStThroughMainStation, the served row at the
    // walk end by changeStation(0, stn + 1) -> setGameData 0x1a0cd0), wideStopFlag is +0x28 (0x6ec164), contStation is +0x24 (0x6ec160).
    int  contStation = 0;               // stationStat+0x24 (0x6ec160) "ContinueStation": initMapFunc 0x1e76c0 stores activeStation here at every leg start
    bool departureDone = false;         // first Departure sequence completed
    float runStartAbs = 0.0f;           // absolute loop meters of the run start
    // DGF_EVENT_FRAME (knob, default on, =0 opts out; evtsys::build): the knob-on event frame. evStartRoute/evStartDist/
    // evCurrentPoint are set by the keyed run start (main.cpp); evFrameOn/evAbsStart are set by build().
    bool  evFrameOn = false;            // build() listed the events in the original frame
    float evAbsStart = 0.0f;            // the run start's absolute meters in that frame (the event base)
    int   evStartRoute = -1;            // keyed start route (-1: no keyed start, master frame)
    float evStartDist = 0.0f;           // keyed start dist
    int   evCurrentPoint = 0;           // the run's _CurrentPoint (kDiagramPointBank), the origin walk's hop rule
    // Chuo / Osaka / Tokaido runs on the original's station table (assets/run_stations.h): the event list is the original's _EventList also on these
    // point-to-point maps (trEvInitMainEventTable 0x1c1adc: the walk from the base start route, line direction == (GetStageDir() == 1) or selector 0).
    bool  evPtp = false;
    bool  hostEventPass = false;        // the host (main.cpp) runs trEvCheckEventI itself after every loop.frame(): frame() then skips its own event pass (DGF_EVT_ONCE)
    int   evStageDir = -1;              // GetStageDir() of the run (diagram metadata +0x10); read with evPtp
    // Segmented runs (assets/run_stations.h; changeLoadMap 0x1ee3a8): a diagram of several segments plays on one map per segment. The train drives to the
    // seam stop of the segment's table (the first row of the next segment, answered by stChainData [k]), stops there, and the segment change
    // (changeStation -> changeLoadMap, readMode 1 / 2) loads the next segment's map and re-seats it at that row's station of the new table.
    std::vector<int> runSegStops;       // itinerary index (runStopKeys) of each seam stop, in run order
    int   runSegment = 0;               // the segment the cab is on (index into kDiagramSegments[diagram])
    int   runSegNext = 0;               // index into runSegStops of the next seam to serve
    float evSegBase = 0.0f;             // the travel metres of the run at the last segment change: the event list of the new map is listed from there (evtsys::build)
    float runProgress = 0.0f;           // meters traveled (travel direction)
    bool  runReverse = false;           // reverse diagram (A06-A10: -1 dir)
    float loopLength = 0.0f;            // full loop length (meters)
    float lineLoopLength = 0.0f;        // the loaded line's loop length (loadLineAssets); loopLength is the run's (0 on the station table starts)
    // Conductor-mode station window (ConductDoorFunc judging, BLOCK_F):
    // runDoorSides[i] = the schedule +0x24 door flag per stop; the window
    std::vector<int>  runDoorSides;     // door flag per stop (0/1)
    ConductorStationState conductor;    // per-station conductor judging
    // ConductDoorFunc (0x1e5f5c) statics: the window's own mode machine
    // (::mode 0x6d73e4 / ::frame 0x6d73e8) — 0 the door window, 1 the
    // 181-frame close wait, 2 the 61-frame tail wait, 3 the wide-view
    // transition, 4 the final-stop sign window (folded into the port's
    // ShortReplay walk, see the ConductDoor step).
    int condDoorMode = 0;
    int condDoorFrame = 0;
    gfx::DispCond condUi;               // the conductor UI overlay state
                                        // (the dispcond mirror; BLOCK_D D7)
    gfx::AttensionPalette condAttA{};   // the __attension palette A
    gfx::AttensionPalette condAttB{};   // the __attension palette B
    gfx::MenuMsgPalette condMsg[3][2] = {};  // the __menumsginout's three
                                             //   objects (from/to)
    gfx::SelectTable condSelTbl = {
        0, 0, 0, 0, 0, 0, 0, 0};
    bool condSelTblValid = false;           // the wraparound-row validity
                                            //   (the 0 entries are legit
                                            //   wrap targets — the
                                            //   validity is separate)            // the raw nexttbl8 at 0x425d08
                                            //   — UNDECODED; the zeros
                                            //   until the table bytes are
                                            //   read (the guessed ring was
                                            //   withdrawn)
    uint32_t condUiScreen[2] = {};          // the per-frame screen out
    int conductorQuizSalt = 0;  // G13: per-run quiz-rotation salt (time-seeded
                                // at run start; the same stop yields different
                                // correct buttons across runs)
    int atsAckKey = 0;       // D6: the ATS-acknowledge pad bit (play-key
                             // 0x100, BLOCK_A) — captured into the clip slots
    int atsAckJust = 0;      // D6: ATS-ack just-edge word (binary packs
                             // getPlayKey_just() & 0x123 into a second slot
                             // word; the platform latches the edge here)
    bool departureAutoDecide = false;   // an autonomous run (-autostart, the -gameloop attract loop, DGF_AUTODRIVE: no human at the keys)
                                        // presses the decide key at the first frame startMapFunc case 2 reads it (cnt 61), like the lane's
                                        // original-game scripts (key("Return") as soon as the run is at the start); a normal menu run does not
    int hornDownNow = 0;     // judgeNoiseHorn: horn held this frame (SE queue
                             // Horn edge down / HornRelease up)
    int hornPressedNow = 0;   // hide-horn prompt input: 1 on the frame a
                              // Horn press lands (the D11 press scan sets
                              // it; the reward window reads it)

    int hornPressCnt = 0;    // judgeNoiseHorn: press count cnt (fires at == 5;
                             // the ORIG never resets it on the fire — only the
                             // 300-frame release path or a horn-event -1 does)
    int hornHoldCnt = 0;     // judgeNoiseHorn: held frames frm2 (limit 300,
                             // judgeTbl +0x180; the fire resets it to 0)
    int hornReleaseFrm = -1; // judgeNoiseHorn: frm — the release counter (-1 =
                             // idle; 0 on the first press; at 300 it resets cnt
                             // and latches back to -1)
    // Run recording/playback (entryReplay/replayProc VCR, BLOCK_B): the
    // fresh driver run is recorded frame-by-frame; replay mode re-injects.
    ReplayRun replay;
    // Edge-triggered platform inputs consumed by the ConductDoor mode step:
    bool doorLeftPressed = false;       // left door switch (Q / gamepad X)
    bool doorRightPressed = false;      // right door switch (E / gamepad Y)
    int  quizAnswer = -1;               // quiz option 1..8, -1 = none this frame
    bool conductorSequenceDone = false; // stageInfoResult consumed this stop
    // Per-station stop positions indexed by station key (0..N-1, N <= 32:
    // Yamanote 29, Chuo 32, Osaka 19, Tokaido 28), meters along the line
    // from rail 0. Built once per route load.
    float stationChainPos[32] = {};
    int   stationChainCount = 0;   // stations placed (0 = invalid)
    bool  stationChainPosValid = false;
    // SCHEDULE-chain station positions (the original's station runtime tag
    // +0x58 values — trStInitMainStationTable 0x20ed5c copies the event
    // source's +0xc chain metres). These are the AUTHORED timetable
    // distances the HUD 停車 display and the itinerary consume; they live
    // in the same space as runProgress (real travel metres). Kept SEPARATE
    // from stationChainPos (the impl's route-walk chain used for the run
    // start, pack windows and camera anchoring) because the two spaces
    // differ (the impl's Yamanote B walk measures OSAKI→SHINAGAWA at
    // ~589 m where the authored schedule says 2052 m).
    float stationSchedPos[32] = {};
    bool  stationSchedPosValid = false;
    // The stations' AUTHORED (routeID, dist) from the sel-0x15 events, in
    // the same key order. The run's start route must be the START
    // STATION's authored route (the original's _StartRoute): the route
    // walker's Alt0 branch selection (RilForwordRoute with _CurrentPoint =
    // GetStagePointBank) follows the run path from the authored start
    // route; from a chain-meters-converted route it lands on the B map's
    // siding stubs (route 33 is a forward dead end) and the run freezes.
    std::vector<int>   stationRouteIds;
    std::vector<float> stationRouteDists;
    // (2026-10-22) The FULL sel-0x15 marker list (no dedup): each entry =
    // (rail position, routeId, dist). The start-route resolution picks the
    // marker nearest the start station's chain position — the deduped
    // arrays' index alignment with the station keys breaks whenever the
    // 100 m rule drops a multi-track station's extra markers (the A map:
    // 54 authored markers dedup to 36, and stationRouteIds[25] pointed at
    // another station's platform, whose route chain dead-ends).
    std::vector<float> stationMarkerPos;
    std::vector<int>   stationMarkerRoutes;
    std::vector<float> stationMarkerDists;
};

// The route cursor's _CurrentPoint (the PointPack mask-bit selector) exactly
// as the moveMap/RilMoveRoute block of GameLoop::frame() uses it
// (DGF_ROUTE_POINT=N overrides it for diagnosis); trStUpdateDist's
// RilGetRoutePosDistForword walks the same links with the same value.
inline int liveRoutePoint(const GameState& s) {
    int routePoint = s.route.currentPoint;
    if (const char* rp = std::getenv("DGF_ROUTE_POINT")) {
        static int cached = -1;
        if (cached < 0) cached = std::atoi(rp);
        routePoint = cached;
    }
    return routePoint;
}

// ── ttTrainInit (0x1b975c) - the physics state initialisation ──
// The original runs it from initMapStationStop (0x1e75c0) at the start of every leg (and from mapViewer3). It resolves
// TrnFormation_ (DGF_TrainDataRecord.train_formation_id_08, here GameState::trainFormationId) through TrainFormation @0x58a030 to the
// ExtCapa rows, then TrnAllWeight = frontMass + rearMass + (Josyaritsu_ * 0.0007) * (frontCapacity + rearCapacity) with
// Josyaritsu_ = schedule_ptr_14[station].rate_display_value_0c of the station the train is stopped at (GameState::runStopRate), and
// TrnAllLength; it also resets LimCr_ = 1, Speed = 0, Rc = 0, Direc_ = 0, AcceleUp = 0, dist5, _RunMove, BrakeInit (AirBrakePress =
// 99999.0 sentinel, in_tunnel = 0, EmergencyBrakeMode = 0), Weather_mot = 0 and setGsensor(1) (PreDiff = PreRunMove = GSensePower = 0).
// Returns false (config untouched) for an out-of-range formation (> 0x1d: the original returns before touching the weight) or
// when the motor tables are unbound.
inline bool ttTrainInitPhysics(GameState& s, int formation, float josyaritsu) {
    if (s.physics.motorTables == nullptr) return false;
    TrainPhysicsConfig cfg{};
    if (!resolveTrainPhysicsConfig(kTrainFormationTable, kTrainFormationCount, kExtCapaTable, kExtCapaCount,
                                   *s.physics.motorTables, formation, josyaritsu, cfg)) {
        return false;
    }
    s.physics.trainConfig = cfg;
    // One line per leg (the lane logs compare it with the original's TrnFormation_ / Josyaritsu_ / TrnAllWeight registers).
    std::fprintf(stderr, "[ttTrainInit] formation %d josyaritsu %.0f -> TrnAllWeight %.4f t, %d cars, motor model %d\n", formation,
                 static_cast<double>(josyaritsu), static_cast<double>(cfg.totalWeight), cfg.totalAxles, cfg.frontMotorModel);
    s.physics.limCr = 1;
    s.physics.direc = 0;
    s.physics.acceleUp = 0.0f;
    s.train.acceleUp = 0;           // AcceleUp = 0 (the item's boost does not outlive the leg)
    s.emergencyBrakeMode = 0;       // BrakeInit: EmergencyBrakeMode = 0 (the brake-up item's flag; physics reads GameState::emergencyBrakeMode)
    s.physics.gradeResist = 0.0f;
    s.physics.curveResist = 0.0f;
    s.physics.weather = 0;
    s.physics.inTunnel = false;
    s.physics.emergencyBrakeMode = false;
    s.inTunnel = 0;
    if (s.physics.brakeEnvironment != nullptr) s.physics.brakeEnvironment->runtime.airBrakePress = 99999.0f;
    s.train.speed = 0.0f;
    s.train.runMove = 0.0f;
    s.train.gsensor = 0.0f;
    s.train.preRunMove = 0.0f;
    return true;
}
// The run's own call: the formation of the diagram's train record and the load rate of the station the train is stopped at.
inline bool ttTrainInitPhysics(GameState& s) {
    const float josyaritsu = (s.stationIndex >= 0 && s.stationIndex < static_cast<int>(s.runStopRate.size()))
        ? static_cast<float>(s.runStopRate[static_cast<size_t>(s.stationIndex)]) : 0.0f;
    return ttTrainInitPhysics(s, s.trainFormationId, josyaritsu);
}

// CurveGradeRegist (0x1ba58c) on the live route: grade (ttTrainGo's local_48) and curve (Rc) resistance of this frame from the route
// geometry around _RunRoutePos. The samples are trRilRoutePosToVector(route, dist): dist != 0 is first normalised across route
// boundaries (RilForwordRoute / RilBackwordRoute with the walker's _CurrentPoint), then the rail tag interpolation. Zero when no route
// binding is live (attract / tests without map data).
inline void updateCurveGradeResist(GameState& s) {
    s.physics.gradeResist = 0.0f;
    s.physics.curveResist = 0.0f;
    const AreaRouteBinding* b = s.route.binding;
    if (b == nullptr || s.route.traversalFailed || s.route.position.routeId < 0) return;
    const TrainPhysicsConfig& c = s.physics.trainConfig;
    const CurveGradeCar front{c.frontMotorModel, c.frontAxles, c.frontCarLength};
    const CurveGradeCar rear{c.rearMotorModel, c.rearAxles, c.rearCarLength};
    const int cp = liveRoutePoint(s);
    const RoutePosition base = s.route.position;
    auto vec = [&](float dist, float out[3]) -> bool {
        RoutePosition p = base;
        p.dist = dist;
        if (dist != 0.0f) {
            const bool ok = dist < 0.0f ? b->moveBackward(p, cp) : b->moveForward(p, cp);
            if (!ok) return false;
        }
        return tkrun::routePosAt(*b, p.routeId, p.dist, out);
    };
    auto cant = [&](float dist) -> float {
        RoutePosition p = base;
        p.dist = dist;
        return b->sampleCantDegrees(p, cp);
    };
    float grade = 0.0f;
    float curve = 0.0f;
    // Train_updown (GetStageDir) only swaps front/rear, which is a no-op for the single-car formations of this build.
    curveGradeRegist(front, rear, false, s.train.speedKmh(), s.train.runDir < 0.0f ? -1 : 1, base.dist, vec, cant, grade,
                     curve);
    s.physics.gradeResist = grade;
    s.physics.curveResist = curve;
}

// The inputs ttTrainGo (0x1b9960) reads for one frame: the controller (getEngineNoch/getEngineBrake), ttTrainInit's formation data
// (TrnAllWeight, ExtCapa coefficients and axles, motor models), the tunnel flag (setTunnelFlg), the ATS emergency bit (GameCondition & 4 -> the
// brake force x4) and the brake-up item (EmergencyBrakeMode == 1 -> x2). Shared by GameLoop::frame() and the headless physics trace tool.
inline PhysicsInput buildPhysicsInput(const GameState& s) {
    PhysicsInput physIn{};
    physIn.notch = s.notch;
    physIn.brake = s.brake;
    const PhysicsFrameState& frameState = s.physics;
    const TrainPhysicsConfig& trainConfig = frameState.trainConfig;
    physIn.motorModel = trainConfig.frontMotorModel;
    physIn.limCr = frameState.limCr;
    physIn.motorTables = frameState.motorTables;
    physIn.brakeTables = frameState.brakeTables;
    physIn.brakeEnvironment = frameState.brakeEnvironment;
    physIn.frontMotorModel = trainConfig.frontMotorModel;
    physIn.rearMotorModel = trainConfig.rearMotorModel;
    physIn.frontMotorWeight = trainConfig.frontMotorWeight;
    physIn.rearMotorWeight = trainConfig.rearMotorWeight;
    physIn.frontBrakeCapability = trainConfig.frontExtCapa;
    physIn.rearBrakeCapability = trainConfig.rearExtCapa;
    physIn.frontBrakeAxles = trainConfig.frontAxles;
    physIn.rearBrakeAxles = trainConfig.rearAxles;
    physIn.trnAllWeight = trainConfig.totalWeight;
    physIn.axles = trainConfig.totalAxles;
    // PhysicsInput uses these two fields for the selected rolling/tunnel
    // capability coefficients; the resolver keeps the corresponding
    // values separate in TrainPhysicsConfig.
    physIn.frontExtCapa = trainConfig.frontRollingResistanceCoeff;
    physIn.rearExtCapa = trainConfig.rearRollingResistanceCoeff;
    physIn.frontTunnelResistanceCoeff = trainConfig.frontTunnelResistanceCoeff;
    physIn.rearTunnelResistanceCoeff = trainConfig.rearTunnelResistanceCoeff;
    // setTunnelFlg's flag (0x6d2450): TunnelRegist's resistance and RunRegist/BrakeFunc's weather terms. The original sets it in
    // setSideWindSE 0x1bbdd8 / setFrontSectionSE 0x1bbe60 (selectors 0xb4/0xb5, only the Chuo map carries any, 8 x 0xb5; the port: evtsys::setSideWindSE and
    // primeSectionSEAtStart, re-run at every non-stop station pass by evtsys::passStationPrime) and clears it in
    // controlRoofEvent 0x1bba94 (0xb7) / setRoofEventPointTop 0x1bb9cc, so on the Yamanote/Osaka/Tokaido maps the flag is never 1 in either build.
    physIn.inTunnel = s.inTunnel != 0;
    physIn.weather = frameState.weather;
    physIn.gradeResist = frameState.gradeResist;
    physIn.curveResist = frameState.curveResist;
    // AcceleUp (0x6d247c): setAcceleUp (0x1b9d34, the speed-change item) stores the int in TrainState::acceleUp; ttTrainGo doubles the motor force while it is nonzero.
    physIn.acceleUp = (s.train.acceleUp != 0) ? 1.0f : frameState.acceleUp;
    physIn.direc = frameState.direc;
    // getBrakePower 0x1b9288: GameCondition bit 2 (ATS emergency / game over) x4, else EmergencyBrakeMode == 1 (brake-up item) x2.
    physIn.atsEmergency = (s.gameCondition & GameCond::EMERGENCY_BRAKE) != 0;
    physIn.emergencyBrakeMode = s.emergencyBrakeMode == 1;
    return physIn;
}

// ── setNochBrake controller gate (BLOCK_E B1 row 0x8) ──
// setNochBrake (0x200630, dual-decompiled Ghidra + Binary Ninja 2026-10-20 and again 2026-11-13), the part before the controller dispatch:
//   GameCondition & 0x204 (EB / game over)  : Notch = 0, Brake = brakeMax, Dnoch = 0, Dbrake = brakeMax (EB; Dnoch / Dbrake are written DIRECTLY at 0x200696 / 0x200698, also while GameCondition & 0x102)
//   GameCondition & 0x008 (controlAtc latch): Notch = 0, Brake = DbrakeMax-1 (when 0 <= it <= brakeMax), hardBrakeFlg = 1
//   otherwise                               : if (hardBrakeFlg == 1) { Notch = 0; Brake = 0 }   <- the one-shot release when the ATC
//                                             hold ends; hardBrakeFlg = 0; then the controller input is read as usual
// The limits are the nochMaxData @0x4306e0 / brakeMaxData @0x4306f8 / DbrakeMaxData @0x430710 rows of the controller type
// (isdencon @0x6d557c = 2, read from the running original; the getIsDencon stub): 5 / 9 / 9, so the ATC hold brakes at B8 (9 - 1).
// Exposed as a free function so tests can lock the gate without driving a full frame.
//
// THE THREE MODES (decided once per process; local/research/shim_audit_2026-11-13.md):
//   REAL    (default since 2026-11-13): the decompile's forced path for BOTH bits, 0x4 (the ATS emergency bit, and the departure state GameConditionBk = 0x104 of initMapFunc until mapstart_DoorClose clears
//           0xfffffefb) and 0x200 (game over), a standing train included. Proven on the UNPATCHED original (the audit shim without the 0x200681 patch, holds shimaudit_c13_*): gc 0x104 rows of the
//           departure intro: notch 0 / brake 9 / dnoch 0 / dbrake 9 in all 913 rows (the harness had released the lever), after the stop-line overrun: the registers stay 0 / 9, the train brakes at EB x4.
//   COMPAT  (DGF_SHIM_COMPAT=1; DGF_SHIM_NOFORCE=1 is the older name of the same switch; ON by default while DGF_LEVER_REPLAY replays an RPi5 timeline of the PRODUCTION shim, =0 opts out): no forced path at all.
//           The production shim (~/dgf-port/port/src/input_shim.c install_departure_patches) turns the `beq` at 0x200680 into an unconditional branch (byte 0x200681 d0 -> e0), so every census original captured
//           before 2026-11-13 and every frame of the orig_p0 family shows the driver's lever there: gc 0x104 (Dbrake stays 0), the ATS emergency bit (gc 5: notch 5 / brake 0, the train runs away), game over (gc 0x205).
//   LEGACY  (DGF_EB_LEVER=0): the pre-audit default, kept only to reproduce the old port output: the game-over bit forces for a MOVING train, the ATS bit never.
// (The older DGF_EB_LEVER=1 is the REAL mode and is now the default. DGF_GAMEOVER_EB=1 is the REAL mode's standing-train forcing, now the default too.)
namespace levergate {
enum class Mode { Real, Compat, Legacy };
inline Mode mode() {
    static const Mode m = [] {
        const char* c = std::getenv("DGF_SHIM_COMPAT");
        if (c == nullptr) c = std::getenv("DGF_SHIM_NOFORCE");
        const bool compat = c != nullptr ? c[0] != '0' : std::getenv("DGF_LEVER_REPLAY") != nullptr;
        if (compat) return Mode::Compat;
        const char* e = std::getenv("DGF_EB_LEVER");
        if (e != nullptr && e[0] == '0') return Mode::Legacy;
        return Mode::Real;
    }();
    return m;
}
}  // namespace levergate
inline void setNochBrakeGate(GameState& gs) {
    constexpr int kBrakeMaxType2 = 9;    // brakeMaxData[2]
    constexpr int kDbrakeMaxType2 = 9;   // DbrakeMaxData[2]
    const levergate::Mode mode = levergate::mode();
    const int forceMask = mode == levergate::Mode::Compat ? 0 : (mode == levergate::Mode::Real ? GameCond::GMOVER_SET : (GameCond::GMOVER_SET & ~GameCond::EMERGENCY_BRAKE));
    // LEGACY keeps the pre-audit exemption of a standing train at game over (the patched overlay captures nrc1 / nrc2 / hrfgo showed the released lever; the real game forces there too).
    const bool standing = gs.train.speed == 0.0f;
    const bool forced = (gs.gameCondition & forceMask) != 0 && (mode != levergate::Mode::Legacy || !standing || std::getenv("DGF_GAMEOVER_EB") != nullptr);
    if (forced) {
        if (!gs.leverForced) { gs.leverRawNotch = gs.notch; gs.leverRawBrake = gs.brake; gs.leverForced = true; }
        gs.brake = kBrakeMaxType2;   // EB (emergency brake)
        gs.notch = 0;                // N (neutral)
        gs.nochMax.dnoch = 0;        // 0x200696 / 0x200698: Dnoch / Dbrake are written by the forced path itself
        gs.nochMax.dbrake = kBrakeMaxType2;
        return;
    }
    if (gs.leverForced) {            // the forced window ended: ReadControl's registers are the physical lever again
        gs.notch = gs.leverRawNotch;
        gs.brake = gs.leverRawBrake;
        gs.leverForced = false;
    }
    if ((gs.gameCondition & GameCond::ATC_FORCE) != 0) {
        // The bit is owned by controlAtc 0x1baa4c (GameConditionBk |= 8 at speed - limit >= 1.0 km/h, cleared when speed <= limit);
        // copyCondition carries it into GameCondition each frame. (It used to be derived here from the stale train.comAtc without the
        // 1 km/h tolerance, which kept clamping the train at the ATC sign that was primed at the start.)
        const int hold = kDbrakeMaxType2 - 1;
        gs.notch = 0;
        gs.brake = (hold >= 0 && hold <= kBrakeMaxType2) ? hold : kBrakeMaxType2;   // B8
        gs.hardBrakeFlg = 1;
    } else {
        if (gs.hardBrakeFlg == 1) {   // the ATC hold just ended: lever back to N / brake released (once)
            gs.notch = 0;
            gs.brake = 0;
        }
        gs.hardBrakeFlg = 0;
    }
}
}  // namespace dgf
#include "winlose.h"  // uses GameState; must follow its definition above
#include "lecture.h" // uses GameState; must follow its definition above
#include "lecture_native.h" // the ORIG lecture engine (0x1c6e90/0x1c70ec) over kLectDat; uses GameState + the native_ports word-menu/VoicePlay seams above
namespace dgf {
// The per-event passing latch (makeTaikouList 0x1bed20): the EventTable row
// matched via taikouMatch propagates the chain record's train form, route
// scale, point-pack branch and join mode onto the GameState. Forward
// declared so event_system.h's dispatch can call it; the body follows.
inline void taikouFireEvent(GameState& gs, const TaikouRecord& r, int lineDirection);
// The record half of controlAts (the front trains and the passing of the signal events, evtsys::atsRecordsFrame in event_system.h): registered by evtsys::build,
// called right before controlAtsStep (the enforcement half) in the frame.
using AtsRecordsFn = void (*)(GameState&);
inline AtsRecordsFn& atsRecordsHook() { static AtsRecordsFn f = nullptr; return f; }
// controlAtc's buffer half (evtsys::atcAnnounceFrame): the ranking of the ATC sign slots behind the front trains and the announce of the next sign; called right before impl_controlAtc.
inline AtsRecordsFn& atcAnnounceHook() { static AtsRecordsFn f = nullptr; return f; }
}  // namespace dgf
#include "event_system.h" // uses GameState; must follow its definition above
#include "../graphics/game_view.h" // uses GameState; must follow its definition above
namespace dgf {
// ── HUD feed cells (hud_data) ───────────────────────────────────────────────
// The values the original's HUD procs read, in the original's units, written
// once per sim frame (initGameSp 0x1d1898 binds the pointers to these cells):
//  * speedKmh      _Speed 0x6d2470 (getSpeedP) is KM/H; train.speed is m/s.
//  * drawNoch/Brake (nochMax.dnoch/dbrake) Dnoch 0x6e17b8 / Dbrake 0x6e17bc,
//    the tail of setNochBrake 0x200630: Dnoch = min(Notch, 5), Dbrake = Brake,
//    held while GameCondition & 0x102 (pause / boarding); the limits are the
//    nochMaxData/brakeMaxData/DbrakeMaxData rows of the keyboard controller
//    type (getIsDencon() stub = 2): 5 / 9 / 9.
//  * the stop strip (distmeter) cells: mode (setMapDistInfo 0x1e9800: 0 stop,
//    1 pass; teitsu armed -> 6 time / 7 speed / 8 belt before the zone / 9
//    belt inside, CheckTeitsuTeisokuEvent 0x1c1088), the live distance cell
//    (&_DistNext, or &TeitsusokuDist while a challenge is armed), the
//    approach threshold setDistPassRange(getJudgeStopLineDist()) = tier
//    stop window + 0.01 (5.01 m at tier 0, observed in the original) and the
//    next station's name number.
inline void hudFeedsStep(GameState& s) {
    s.speedKmh = s.train.speedKmh();
    s.speedValA = s.speedKmh;
    s.nochMax.nochMax = 5;
    s.nochMax.brakeMax = 9;
    s.nochMax.dbrakeMax = 9;
    if ((s.gameCondition & 0x102) == 0) {
        s.nochMax.dnoch = s.notch > 4 ? 5 : s.notch;
        s.nochMax.dbrake = s.brake;
    }
    s.drawNoch = s.nochMax.dnoch;
    s.drawBrake = s.nochMax.dbrake;
    int tier = s.diaDiffTier;
    if (tier < 0) tier = 0;
    if (tier > 4) tier = 4;
    s.distThreshold = stopLineTier(judgeProfile(s.diaStatus20), tier).outer + 0.01f;   // getJudgeStopLineDist 0x1c6234 + 0.01 (setDistPassRange)
    int mode = 0;
    const int next = s.activeStation + 1;
    if (s.ttEvent == 1 && s.teitsuRecIdx >= 0 && s.teitsuRecIdx < kTeitsuRecordCount) {
        const TeitsuRecord& rec = kTeitsuRecords[s.teitsuRecIdx];
        mode = (rec.ttFlg == 1) ? 7
             : (rec.ttFlg == 2) ? ((rec.distM < s.distNext) ? 8 : 9)
             : 6;
        s.distLivePtr = &s.teitsusokuDist;
    } else {
        const bool stops = next >= static_cast<int>(s.runStationSeqMode.size()) ||
                           s.runStationSeqMode[next] != 0;
        if (s.gameMode == GameMode::Conductor) mode = stops ? 3 : 5;
        else if (s.gameMode == GameMode::Conductor2) mode = stops ? 4 : 5;
        else mode = stops ? 0 : 1;
        s.distLivePtr = &s.distNext;
    }
    s.distMode = mode;
    if (next < static_cast<int>(s.runStationSeqKeys.size()))
        s.distLineId = s.runStationSeqKeys[next];
    evtsys::teitsuModeStep(s);
}

// The per-event passing latch (makeTaikouList 0x1bed20): the EventTable row
// matched via taikouMatch propagates the chain record's train form, route
// scale, point-pack branch and join mode onto the GameState.
inline void taikouFireEvent(GameState& gs, const TaikouRecord& r, int lineDirection) {
    gs.taikouLineDirection = lineDirection;
    gs.taikouTrainForm = r.trainForm;
    gs.taikouRouteScale = r.routeScale;
    gs.taikouPointPack = r.pointPack;
    gs.taikouMode = r.mode;
    gs.taikouPassPos = gs.runPos;
    if (r.mode == 5) gs.taikouJoinArea = true;
    gs.taikouEventCount++;
}


// ── mainFunc dispatch table (spec/tables/main_func_dispatch.md) ──
// Each mode returns: 0 = done/transition, nonzero = still active.
// The clean-room implements these as function objects, not function pointers.

// Mode function signatures: init(-1) for initialization, step(0) per-frame.
using ModeInitFunc = std::function<void(GameState&)>;
using ModeStepFunc = std::function<int(GameState&)>;

struct MainFuncEntry {
    ModeInitFunc init;
    ModeStepFunc step;
    const char* name;
};

// The per-frame station-pass latch (BLOCK_G commonMapFunc step 17, taikou).
// Propagates the current diagram's chain state for the station the run is
// at onto the GameState; join-area chairs (mode 5) come from the Join table.
// B6 AutoRun per-frame (the conductor-mode autopilot, bypassing the
// traction sim): the target = min(diagram-class cap, nearest speed event,
// stop-approach ramp); Notch/Brake per the doc; the speed steps toward the
// target (stand-in curve), _RunMove derived directly from the speed.
inline void autorunStep(GameState& s) {
    const int line = s.menuFlow.routeCursor;  // diagram class 0..3
    float target = static_cast<float>(kAutoMaxSpeedKmh[line]);
    const int lim = autorunNearestSpeedLimit(s.evt.normalized.data(),
                                             s.evt.normalized.size(),
                                             s.runPos);
    if (lim >= 0) target = std::min(target, static_cast<float>(lim));
    const float rem = s.train.distStop;
    if (rem >= 0.0f && rem <= kAutoStopBandM) {
        const float ramp = (rem / kAutoStopBandM) * (target - kAutoStopMinKmh) +
                           kAutoStopMinKmh;
        target = std::min(target, ramp);
        // The stop itself: eventStopLine (0x1be6cc) judges the arrival only when _RunMove == 0.0, so the autopilot's speed has to
        // reach exactly 0 (the original AutoRun's stop state targets km 0.0, AutoRun 0x1a40cc). Stand-in: the crawl is braked to 0
        // once the line is within kAutoStopHoldM (autorun.h: the distance braking the crawl takes at the stand-in's own 3 km/h per
        // frame; std::max keeps the floor at an exact 0.0f).
        if (rem <= kAutoStopHoldM) target = 0.0f;
    }
    const float kmh = s.train.speedKmh();
    if (kmh < target - 0.5f) {
        s.notch = 5;
        s.brake = 0;
    } else if (kmh > target + 0.5f) {
        s.notch = 0;
        s.brake = (target <= 30.0f) ? 40 : 1;  // strong brake under 30 km/h
    } else {
        s.notch = 0;
        s.brake = 0;
    }
    float decel = kAutoDecelKmhPerFrame;
    if (target < kmh && target <= 0.5f && rem >= 0.0f) {
        // Stop hold: once the platform is inside the hold window the speed
        // step must be strong enough to stop inside the remaining distance.
        // Required constant decel d: d >= v^2 * (m/frame per km/h) / (2*rem).
        const float needed = 2.0f * kmh * kmh * 0.00462963013f /
                             (2.0f * std::max(rem, 0.02f));
        decel = std::max(decel, std::min(needed, 0.6f));
    }
    const float step = (target < kmh) ? decel : kAutoAccelKmhPerFrame;
    const float next = kmh + (target < kmh ? -step : step);
    const float nextKmh = (kmh < target) ? std::min(next, target)
                                         : std::max(next, target);
    // Feed the autopilot's speed change through the same setGsensor ramp as
    // ttTrainGo. The old `(nextKmh - kmh) / 3.6` stored a per-frame velocity
    // delta (not the jerk value) and never updated PreRunMove, so the G-sensor
    // gauge stayed constant while the automatic speed step changed abruptly.
    {
        GSensorState gs{s.train.gsensor, s.train.preRunMove};
        updateGSensor(gs, nextKmh);
        s.train.gsensor = gs.value;
        s.train.preRunMove = gs.preRunMove;
    }
    const float nextMps = nextKmh / 3.6f;
    s.train.speedKmhShadow = nextKmh;
    s.train.speedKmhShadowMps = nextMps;
    s.train.speed = nextMps;
    // Stage direction 0 (the reverse diagrams: conductor 61/64, Tokaido 48..59, …) runs against the route links:
    // startDiagramRun seats runDir = -1 (GetStageDir -> _RunDir), and the autopilot must keep that sign — forcing +1
    // walked the route graph the wrong way (route 671 -> the map-end dead end 2746, 13 km past every stop) and
    // updateStationDistances then returned a negative DistStop (dir * searchDir), so the train never braked at a stop.
    if (const char* e = std::getenv("DGF_RUNDIR")) {
        s.train.runDir = e[0] == '-' ? -1.0f : 1.0f;
    } else {
        s.train.runDir = s.runReverse ? -1.0f : 1.0f;
    }
    s.train.runMove = (s.train.speed / 60.0f) * s.train.runDir;    // signed meters per frame (physics' runMove = baseMove * runDir)
}

// controlAts 0x1bd220 (BLOCK_E): the per-frame ATS enforcement around the
// signal events' posted aspect limit — the 300-frame acknowledgement
// window, the judgeOverSpeedATS ladder at the over-limit arm, the timeout
// penalty (PenaltyCat 0xc) + emergency brake, and the emergency release
// (speed <= limit / stop). Runs every Run frame like the original.
// ATS voice triggers (defined in sound/se_voice.h, included at the end of
// native_ports.h — after this header — so forward-declare here for the
// controlAtsStep binding). on_seAts = the repeating alarm tone (guard: only
// re-claims the channel if not already playing code 0x16); change_seAts = the
// "player responded" acknowledgement tone (unconditional re-claim, code 0x1e).
inline void on_seAts();
inline void change_seAts();
inline void controlAtsStep(GameState& s) {
    if ((s.gameConditionBk & 0x302) != 0) return;   // the doc's skip mask
    const float lim = s.speedLimits.limAts;
    if (std::getenv("DGF_LIFE_DBG")) {   // diagnostic (default off): every change of the ATS words along the run (tools/lane/orig_route_multi.sh logs the same words as ats=Tmp/Hit/Chk/CTm/Frm)
        static int lastTmp = -99, lastHit = -99, lastChk = -99;
        if (s.atsTmp != lastTmp || s.atsHit != lastHit || s.atsChk != lastChk) {
            std::fprintf(stderr, "[atswords] runDist=%.1f kmh=%.1f atsTmp=%d->%d atsHit=%d->%d atsChk=%d->%d atsCTm=%d atsFrm=%d lim=%.1f\n",
                         static_cast<double>(s.train.runDist), static_cast<double>(s.train.speed * 3.6f), lastTmp, s.atsTmp, lastHit, s.atsHit,
                         lastChk, s.atsChk, s.atsCTm, s.atsFrm, static_cast<double>(lim));
            lastTmp = s.atsTmp; lastHit = s.atsHit; lastChk = s.atsChk;
        }
    }
    // 1. ATS hit: over the posted limit (+1 tolerance) arm the window and
    // judge the overspeed ladder (no tolerance on the ATS side).
    // *km (m/s) vs lim (km/h): the doc compares km/h values.
    const float kmh = s.train.speed * 3.6f;
    // DGF_ATS_CTM=1 (audit, default OFF: decompile only, no runtime data of a restriction in the census holds): the controlAts counter rules below (atsCTm counts, the window shuts for it,
    // the first restriction frame earns the 0x23 bonus). The stop ATS's immediate timeout (atsTmp == 4) is the default (DGF_ATS_STOP_NOW=0 opts out), see the window below.
    static const bool ctmRules = [] { const char* e = std::getenv("DGF_ATS_CTM"); return e != nullptr && e[0] == '1'; }();
    static const bool stopNow = knobDefaultOn("DGF_ATS_STOP_NOW");
    if (ctmRules) {
        // controlAts 0x1bd220 (Ghidra and Binary Ninja pseudo-C agree). The arm block: while (atsChk & ~2) == 1 and a restriction is posted (atsTmp != 0), outside the conductor mode (getGameMode() == 2):
        //   atsTmp == 4 (the stop ATS: setAtsStop 0x1bcbf8 sets atsHit 1, atsTmp 4, atsChk 2 at DistStop <= -50 m, eventStopLine): armed when the train moves (atsChk 2, atsHit 1, judgeOverSpeedATS(speed));
        //   atsTmp 1..3: the line's limit (-1: no arm, no count); over it by 1 km/h: atsChk 2, atsHit 1, judgeOverSpeedATS(excess); atsChk == 3: atsChk 4, atsHit 1; otherwise the first
        //   frame of a restriction (atsCTm == 0) obeyed it: setBonusScore(0x23);
        //   then atsCTm counts to 2 (the frames since the restriction was posted: setHeisokuEvent / setJyounaiEvent reset it).
        if ((s.atsChk & ~2) == 1 && s.gameMode != GameMode::Conductor && s.atsTmp != 0) {   // getGameMode() != 2 (GameMode::Conductor)
            const int profile = judgeProfile(s.diaStatus20);
            bool count = true;
            if (s.atsTmp == 4) {
                if (kmh > 0.0f) {
                    s.atsChk = 2;
                    s.atsHit = 1;
                    judgeOverSpeedATS(s.score, kmh, static_cast<int>(s.gameMode), profile, s.gameCondition);
                }
            } else {
                const float limit = s.atsTmp < 4 ? lim : 0.0f;
                if (s.atsTmp < 4 && limit == -1.0f) {
                    count = false;   // `goto LAB_001bd356`: no limit posted for this aspect: nothing armed, nothing counted
                } else if (kmh - limit >= 1.0f) {
                    s.atsChk = 2;
                    s.atsHit = 1;
                    judgeOverSpeedATS(s.score, kmh - limit, static_cast<int>(s.gameMode), profile, s.gameCondition);
                } else if (s.atsChk == 3) {
                    s.atsChk = 4;
                    s.atsHit = 1;
                } else if (s.atsCTm == 0) {
                    setBonusScore(s.score, 0x23, profile);
                }
            }
            if (count && s.atsCTm < 2) s.atsCTm++;
        }
    } else {
        if (s.atsChk == 1 && s.atsTmp != 0 && kmh >= lim + 1.0f) {
            s.atsChk = 2;
            s.atsHit = 1;
            if (std::getenv("DGF_LIFE_DBG"))   // diagnostic (default off): the ATS arm - speed, the aspect limit, the aspect and where
                std::fprintf(stderr, "[atshit] kmh=%.2f lim=%.1f atsTmp=%d atsCTm=%d runPos=%.1f runDist=%.1f\n", static_cast<double>(kmh),
                             static_cast<double>(lim), s.atsTmp, s.atsCTm, static_cast<double>(s.runPos), static_cast<double>(s.train.runDist));
            const int profile = judgeProfile(s.diaStatus20);   // the ScoreTbl row = the Enjoy flag
            // judgeOverSpeedATS (0x1c6798) has no cooldown counter — the ORIG
            // fires the severity ladder at every arm transition (0x1bd8a6); the
            // clean room used to route it through judgeOverSpeed's modulo
            // counter (overSpdCntAtc), which is never ticked on this path and so
            // swallowed every arm after the first.
            judgeOverSpeedATS(s.score, kmh - lim, static_cast<int>(s.gameMode),
                              profile, s.gameCondition);   // controlAts 0x1bd220 -> judgeOverSpeedATS 0x1c6798
        } else if (s.atsChk == 3) {
            s.atsChk = 4;
            s.atsHit = 1;
        }
    }
    // 2. the acknowledgement window: key bit 0x100 AND brake applied
    if (!ctmRules && s.atsHit == 1 && s.atsFrm < 300 && s.atsCTm < 2 && s.atsTmp != 4) {
        if (s.atsAckKey != 0 && s.brake != 0) {
            // controlAts 0x1bd220 (Ghidra + Binary Ninja): `if (atsChk == 4) { atsHit = 0; atsChk = 1; } else { atsHit = -1;
            // GameConditionBk |= 4; SetEntryLecture(0x51); } change_seAts(); PlayKanko_Etc(2); atsFrm = 0`. The acknowledge of a fresh
            // over-limit hit (atsChk == 2) is the EMERGENCY HOLD (atsHit -1, bit 2 of the condition) that lasts until the speed is under
            // the limit; it does not re-arm (the arm test is (atsChk & ~2) == 1). The port used to go straight back to atsHit 0 / atsChk 1,
            // which re-armed and re-charged judgeOverSpeedATS every frame once that judge lost its (wrong) cooldown.
            if (s.atsChk == 4) {
                s.atsHit = 0;
                s.atsChk = 1;
            } else {
                s.atsHit = -1;
                s.gameConditionBk |= GameCond::EMERGENCY_BRAKE;
            }
            s.atsFrm = 0;
            change_seAts();
        }
    }
    if (s.atsHit == 1) {
        on_seAts();
        s.atsFrm++;
        // The window (controlAts 0x1bd220, Ghidra and Binary Ninja agree): atsFrm counts first; the timeout fires at the 300th frame, but at ONCE when atsTmp == 4 (the stop ATS of the stop-line overrun) or
        // atsCTm > 1 (DGF_ATS_CTM=1): subLifePoint(0xc), atsHit 2, the emergency-brake bit, atsFrm 300. DATA: the original's timeline after the Osaka, Chuo and Tokaido stop-line overruns (DistStop -50.06 m):
        // atstmp 4, atshit 2, atschk 2, atsfrm 300, life -10 and GameCondition 5 on the very first frame (the port waited for the 300th: local/research/natural_drive_census_2026-11-12.md).
        if (s.atsFrm >= 300 || (stopNow && s.atsTmp == 4) || (ctmRules && s.atsCTm > 1)) {
            const int profile = judgeProfile(s.diaStatus20);
            subLifePoint(s.score, 0xC /*AtsAckTimeout*/, 0,
                         static_cast<int>(s.gameMode), profile);
            s.atsHit = 2;
            s.atsFrm = 300;
            s.gameConditionBk |= GameCond::EMERGENCY_BRAKE;
        } else if (ctmRules && s.atsAckKey != 0 && s.brake != 0) {
            if (s.atsChk == 4) {
                s.atsHit = 0;
                s.atsChk = 1;
            } else {
                s.atsHit = -1;
                s.gameConditionBk |= GameCond::EMERGENCY_BRAKE;
            }
            s.atsFrm = 0;
            change_seAts();
        }
    } else if (s.atsHit == -1) {
        // emergency hold release (controlAts 0x1bd220): limit = atsTmp <= 0 ? -1 : atsTmp <= 3 ? the aspect's limit : 0;
        // `if (speed <= limit || atsTmp == 0) { atsHit = 0; atsChk = 1; GameConditionBk &= ~4; }` - the ATS keeps watching
        // (atsTmp and the panel limit stay; they are cleared by the stop-signal branch below).
        const float releaseLim = s.atsTmp <= 0 ? -1.0f : (s.atsTmp <= 3 ? lim : 0.0f);
        if (kmh <= releaseLim || s.atsTmp == 0) {
            s.gameConditionBk &= ~GameCond::EMERGENCY_BRAKE;
            s.atsHit = 0;
            s.atsChk = 1;
        }
    } else if (s.atsHit == 2) {
        // stop-signal hold: clear at a full stop
        if (s.train.speed == 0.0f) {
            s.gameConditionBk &= ~GameCond::EMERGENCY_BRAKE;
            s.atsHit = 0;
            s.atsTmp = 0;
            s.atsFrm = 0;   // controlAts: atsFrm = 0 with the release
            setCommonSpeedLim(2, -1.0f);   // ... and setCommonSpeedLim(2, -1.0f): the ATS panel limit goes with the stop signal
        }
    }
}

// HUD "NEXT:" label (the seam the GL renderer draws through).  Lives here,
// not in gl_renderer.h, so the *caller's* line/key selection is reachable
// headlessly — the 2026-08-13c bug was entirely in the caller (it passed the
// running line's schedule keys to the Yamanote-only stationName()), so a test
// that only exercises the name resolver cannot catch a regression.
// Returns false when there is no itinerary and the label must not be drawn.
inline bool hudNextStationLabel(const GameState& s, char* out, size_t n) {
    if (out == nullptr || n == 0) return false;
    out[0] = '\0';
    if (s.runStopKeys.empty()) return false;
    const int last = static_cast<int>(s.runStopKeys.size()) - 1;
    const int idx = s.itineraryIndex < last ? s.itineraryIndex : last;
    if (idx < 0) return false;
    std::snprintf(out, n, "NEXT: %s",
                  lineStationDisplayName(s.menuFlow.routeCursor,
                                         s.runStopKeys[static_cast<size_t>(idx)]));
    return true;
}

// SetAutoRunFlg (0x1e631c): station-start-sign display trigger + flag.
inline void setAutoRunFlg(GameState& s, int v) {
    s.stationStartDispCnt = 1;   // InStationStatrt(0) display trigger
    s.autoRunFlg = v != 0 ? 1 : 0;
}

inline void refreshTaikouLatch(GameState& state) {
    const TaikouTable* tt =
        taikouTableForDiagramName(state.taikouDiagramTitle);
    // (2026-10-02 fix) Key by the ACTIVE STATION's schedule key via the
    // authored run sequence — the old stationIndex indexed the KEY-ordered
    // stationChainPos array with a run-order index (stationIndex=1 read
    // KANDA's chain for Shinagawa — the 97.4 m pass anchor). The authored
    // run sequence (runStationSeqKeys/Pos) carries both the key and the
    // cumulative run meters, matching runPos's space.
    // With NO authored run loaded (menu/harness probes seed only
    // stationIndex), stationIndex IS the key-ordered chain index
    // (trStInitMainStationTable semantics) — resolve the key from it and
    // skip the run-sequence forward scan below.
    const bool haveRun = !state.runStationSeqKeys.empty();
    const TaikouLatch tl = taikouLatchAt(
        tt, haveRun ? state.activeStationKey : state.stationIndex);
    state.taikouEventCount = tl.count;
    state.taikouTrainForm = tl.trainForm;
    state.taikouRouteScale = tl.routeScale;
    state.taikouMode = tl.mode;
    state.taikouJoinArea = tl.joinArea;
    if (!haveRun) return;
    // (2026-10-02) FORWARD SCAN: the first station at-or-ahead of the run
    // whose latch carries records. The previous rule (arm the next station
    // only when the current key's count == 0) deadlocked whenever the run's
    // OWN station had a record (the departure crossing): the key-24 latch
    // (count 1, seqPos 0) then pinned taikouPassPos at 0 forever and the
    // 501 m pass at the next key never armed — the render's passRel went
    // negative, the route sample failed, and no opposing train ever drew.
    int passIdx = -1;
    for (int s = state.activeStation; s < static_cast<int>(
                                           state.runStationSeqKeys.size());
         ++s) {
        if (state.runStationSeqPos[s] < state.runProgress - 320.0f)
            continue;  // the pass already behind the draw window
        const TaikouLatch t = taikouLatchAt(tt, state.runStationSeqKeys[s]);
        if (t.count > 0) {
            state.taikouEventCount = t.count;
            state.taikouTrainForm = t.trainForm;
            state.taikouRouteScale = t.routeScale;
            state.taikouMode = t.mode;
            state.taikouJoinArea = t.joinArea;
            passIdx = s;
            break;
        }
    }
    if (passIdx < 0) {
        state.taikouEventCount = 0;
    }
    // The pass position: the active station's cumulative run meters (the
    // runStationSeqPos space = runPos's space). The render draws the
    // opposing train while the player is within +-320 m.
    if (state.taikouEventCount > 0 && passIdx >= 0 &&
        passIdx < static_cast<int>(state.runStationSeqPos.size())) {
        const float passRun = state.runStationSeqPos[passIdx];
        // (2026-10-02) passRun >= 0: the departure crossing (the A1 record
        // at the run's own station, seqPos 0) is a legitimate pass — the
        // opposing train crosses as the player departs.
        if (passRun >= 0.0f) state.taikouPassPos = passRun;
        // (diag) the armed sequence context, once per arm
        static int lastArmKey = -999;
        if (state.activeStationKey != lastArmKey) {
            lastArmKey = state.activeStationKey;
            std::fprintf(stderr,
                         "[taikou] arm key=%d idx=%d passIdx=%d "
                         "seqPos[passIdx]=%.1f seq:",
                         state.activeStationKey, state.activeStation,
                         passIdx, passRun);
            for (size_t i = 0; i < state.runStationSeqKeys.size() && i < 12;
                 ++i)
                std::fprintf(stderr, " %d:%.0f", state.runStationSeqKeys[i],
                             state.runStationSeqPos[i]);
            std::fprintf(stderr, "\n");
        }
    }
}



// ── The 12-mode state machine ──
// DGF_DIAG_DIST_NEXT=1 (diagnostic only, default off): prints the route-graph inputs
// of DistStop and DistNext every 60 frames. It does not change any value.
inline bool diagDistNextOn() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_DIAG_DIST_NEXT");
        return e != nullptr && e[0] == '1' && e[1] == '\0';
    }();
    return on;
}

// setClearData (0x1c2238) plus the flag checkSecretDiaOpen (0x1c23d4) leaves in MenuTopNeeds[4]: 1 when this call opened a hidden
// diagram (availability 3 -> 2); the result screen shows its popup. A nonzero retry count (game_status+0x18) forces clear rank 1.
inline void setClearDataTracked(GameState& st) {
    int before[78];
    for (int i = 0; i < 78; ++i) before[i] = st.save.diagrams[i].availability_state;
    setClearData(st.save, st.diagramIndex, st.save.diagrams[st.diagramIndex].station_grade, st.routeMaxSelector,
                 st.save.diagrams[st.diagramIndex].route_complete, st.runRetries != 0);
    for (int i = 0; i < 78; ++i)
        if (before[i] == 3 && st.save.diagrams[i].availability_state == 2) st.secretDiaOpened = true;
}

// DGF_ARRIVE_DBG=1 (diagnostic only, default off): one stderr line on the frame the station stop is judged.
inline bool arrivalDiagOn() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_ARRIVE_DBG");
        return e != nullptr && e[0] == '1' && e[1] == '\0';
    }();
    return on;
}

class GameLoop {
public:
    explicit GameLoop(GameState& state) : state_(state) { nativeGameSession() = &state; }
    // Install one mode's clean-room dispatcher entry.  The original binary
    // uses a fixed 12-entry mainFunc table; this is the test/application seam
    // that supplies the corresponding callbacks without copying function
    // pointers from the binary.
    void setModeEntry(MainMapMode mode, MainFuncEntry entry) {
        const int index = static_cast<int>(mode);
        if (index < 0 || index >= 12) return;
        modes_[index] = std::move(entry);
    }

    // The selected map/formation owner may replace the current authored table
    // view at a route transition.  The view is non-owning and must outlive the
    // GameLoop frames that consume it.
    void setMotorPhysicsTables(const MotorPhysicsTables* tables) {
        state_.physics.motorTables = tables;
    }

    // Bind the selected line/area route view at the same seam as the native
    // moveMap(_RunRoutePos, _RunMove) call. The data remains externally owned.
    // `newMap` = false at the progressive area-pack re-bind of a run in progress (main.cpp, nextLoadAreaPack's port): the original's pack change does not touch
    // the cab lamps (InitTrainLight runs in initMapMainBefore only), so the switch and the alpha keep their values. With the reset at every swap the night diagrams'
    // headlight patch went dark at the first swap (Tokaido 48: lit at the start, off from route 2707 / 52 m on, where the original's frames at 500 m and 1000 m
    // have it lit: patch zone mean 47 in the original, 14.6 in the port).
    void setRouteBinding(const AreaRouteBinding* binding, RoutePosition start,
                         int currentPoint = 0, bool newMap = true) {
        state_.route.binding = binding;
        state_.route.position = start;
        state_.route.currentPoint = currentPoint;
        state_.route.traversalFailed = false;
        state_.route.hasPositionXYZ = false;
        if (binding != nullptr) {
            state_.route.hasPositionXYZ =
                binding->samplePosition(start.routeId, start.dist, state_.route.positionXYZ);
        }
        // Map-init half of the cab-view headlight patch, at the same seam:
        // `initMapMainBefore` (0x001e7864) calls `InitTrainLight`, which
        // clears the switch and the alpha, and `startMapFunc` (0x001e9b80)
        // then calls `ForceOnTrainLight` when `GetBgTrainTimeMode(-1) == 1`,
        // i.e. on a night diagram.  Inlined rather than calling the ports
        // (native_ports.h sits above this header in the include order).
        //
        // `bgLightNo` IS now sourced from the diagram metadata (+0x08),
        // populated per diagram in main.cpp from `kDiagramBgLightNo`
        // (tools/extract_difficulty.py).  Env slots {5,10,11,14} carry
        // trainTimeMode == 1, so the sixteen night diagrams
        // {3,5,6,10,21,23,29,35,37,40,46,48,55,56,57,58} take this branch and
        // start with the cab headlights lit.  The tunnel branch
        // (controlRoofEvent -> OnTrainLight) remains live for day diagrams.
        if (newMap) {
            state_.trainLight = 0;
            state_.lightAlpha = 0;
        }
        // ForceOnTrainLight (the night branch) is startMapFunc's case 0 (departure.h stepDeparture, 0x1e9b80): the lamps stay off
        // through the taikou-read wait and the 59-frame hold, as in the original.
    }

    void clearRouteBinding() {
        state_.route = RouteFrameState{};
    }

    // Copy condition backup to active (frame step 1)
    void copyCondition() {
        // Bit 8 (DOORS, the station-result bit eventStopLine sets with the stop) and RUNNING never coexist in the original: every path that sets
        // RUNNING again clears it first (mapstart_DoorClose `&= 0xfffffefb`, startMapFunc case 3's conductor branch `&= 0xfffffeff`, case 5 `&=
        // 0xfffffefb`). The conductor / attract departures of the port reach RUNNING without those calls, so the stale bit would keep the
        // pause key, the game-over check (0x7c2), controlAts (0x302) and the manner judges (0x1302) off for the whole next leg. The same
        // paths call MoveTimeCtl (0x213950) right with the clear, releasing the clock eventStopLine stopped (StopTimeCtl) - done here too, or
        // the clock of a conductor / attract run would stand still after its first stop.
        if ((state_.gameConditionBk & GameCond::RUNNING) != 0 && (state_.gameConditionBk & GameCond::DOORS) != 0) {
            state_.gameConditionBk &= ~GameCond::DOORS;
            state_.timeCtlMode = 0;
        }
        state_.gameCondition = state_.gameConditionBk;
        // (The Continue's registers - activeStation = stationStat+8, contStation = +0x24, wideStopFlag = +0x28 - are described at
        // GameLoop::continueSeatRow; arrivalJudged is only the host's final-stop latch for gm_over.h.)
    }

    // InitTimeCtl(1) at a leg start (initMapStationStop 0x1e75c0 -> InitTimeCtl 0x213630, TimeInitFlg == 0, Ghidra and Binary Ninja agree). With
    // i = the station just served (record +0x08 = time_adjust_seconds, +0x10 = time_adjust_threshold_seconds, sched = its scheduled time, which is
    // also the late-time reference gs+0x318 until this call advances it to the next record):
    //     timecnt = 0
    //     threshold == 0:           clock += adjust
    //     late = clock - sched:     late < 0 (early)        -> clock += adjust
    //                               late > threshold        -> clock += adjust - threshold
    //                               0 <= late <= threshold  -> clock = sched + adjust
    // The timetable's arrival-to-arrival time includes the stop (Yamanote 01 Shinagawa: 210 s between the 14:33:30 and 14:37:00 arrivals, the
    // stop's record adjusts by 60): the original's clock gains the adjust at every stop. The port's clock never did (the dwell is only the
    // rewind-and-recount of mapstart_DoorClose, net zero), so the arrival-minus-schedule column drifted early by ~55-60 s per stop (Windows
    // autodrive: -6, -63, -120, -181, -231, -287, -361 s). Replay runs take the recorded time (TimeInitFlg == 2) and are left alone.
    // The scheduled time of the NEXT RECORD of the diagram's schedule (row activeStation + 1 of the full authored sequence, pass rows included): what InitTimeCtl
    // 0x213630 stores in gs+0x318 at a leg start (param 1 / -1: `schedule[idx + 1]` at 0x213650..) and at every pass (param 0: the same row, after
    // trStThroughMainStation stepped idx). `fallback` = the next stop's time, for the runs whose sequence has no times (the hand tables).
    int nextRecordSchedTime(int fallback) const {
        const int n = state_.activeStation + 1;
        if (n >= 1 && n < static_cast<int>(state_.runStationSeqTime.size())) return state_.runStationSeqTime[static_cast<size_t>(n)];
        return fallback;
    }

    void initTimeCtlLegStart() {
        // The end of InitTimeCtl (every TimeInitFlg path, replay included): gs+0x318, the late reference, moves to the next record's scheduled
        // time - the next RECORD, a pass row included (the original's schedule rows are walked one by one; the late reference of a leg that
        // starts before a pass station is the pass's time, and the "Arr." row shows it). Until this call it holds the served stop's time.
        if (state_.itineraryIndex >= 1 && state_.itineraryIndex < static_cast<int>(state_.runStopTimes.size()))
            state_.scheduledTime = nextRecordSchedTime(state_.runStopTimes[static_cast<size_t>(state_.itineraryIndex)]);
        if (std::getenv("DGF_LIFE_DBG"))   // diagnostic (default off): the late reference / "Arr." row at every leg start (gs+0x318; tools/lane/orig_route_multi.sh logs "sched")
            std::fprintf(stderr, "[sched] leg start: stationIndex %d activeStation %d scheduledTime=%d currentTime=%d\n", state_.stationIndex, state_.activeStation,
                         state_.scheduledTime, state_.currentTime);
        const int k = state_.stationIndex;
        if (state_.gameMode == GameMode::Replay || k <= 0) return;
        if (k >= static_cast<int>(state_.runStopTimeAdjust.size()) || k >= static_cast<int>(state_.runStopTimes.size())) return;
        const int adj = state_.runStopTimeAdjust[static_cast<size_t>(k)];
        const int thr = k < static_cast<int>(state_.runStopTimeThreshold.size()) ? state_.runStopTimeThreshold[static_cast<size_t>(k)] : 0;
        const int sched = state_.runStopTimes[static_cast<size_t>(k)];
        state_.timecnt = 0;
        if (thr == 0) {
            state_.currentTime += adj;
        } else {
            const int late = state_.currentTime - sched;
            if (late < 0) state_.currentTime += adj;
            else if (thr < late) state_.currentTime = state_.currentTime + adj - thr;
            else state_.currentTime = sched + adj;
        }
    }

    // GameTask 0x1e718c: startMapFunc case 4 (the frame that runs setMainMapMode(2)) returns 1, so the active frame - commonMapFunc's TimeCtl 0x2137ec included -
    // runs in the very frame that leaves the Start mode. The port's Start-mode handler returns 0 for it (the Run frame body starts one frame later), which left the
    // timecnt one frame behind the original for the whole run: the original's first mainMapMode 2 row reads timecnt 2 after the Start rows' 1 (clock audit clk1
    // poll.log, both departures: tcnt 1 (sMode 4, mmm 1) -> 2 (mmm 2, gc 0)), the port's read 1. Only the clock is stepped here; GameCondition (the RUNNING bit
    // copied at the next frame's start) still has the train standing in that frame in the original, so the physics have nothing to do in it.
    void departureFrameTimeCtl() {
        if (knobDefaultOn("DGF_DWELL_REWIND")) timeCtlStep();
        // DGF_START_EXIT_VIEW=1 (audit pin, default off; natural-drive census, local/research/natural_drive_census_2026-11-12.md): the same original frame (GameTask 0x1e718c, mainMap() = 1) also runs
        // GameViewProc, i.e. _addviewcant's getRand(2) draw, its cnt step and the cab oscillators, which the port's Start-mode handler (returning 0) skips for this one frame. The original's rand.log
        // draws one number in every tick including this one (Yamanote 01 hold N1, f = 2028: original 1 draw, port 0), so from here on the port's libc / rand stream and the roll rocking's phase are one
        // draw behind. Default off: a one-draw shift of the std::rand stream moves the random HUD cells of the gate frames, which no original frame can judge.
        static const bool exitView = std::getenv("DGF_START_EXIT_VIEW") != nullptr;
        if (exitView) gameViewCabStartFrame(state_);
    }

    // InitTimeCtl(1) with TimeInitFlg == 1 (0x213630; endMapFunc 0x1e7adc case 2 = the Continue after a game over raises it with InitTimeFlg(1), Ghidra and
    // Binary Ninja agree): the clock becomes the scheduled time of the row the cab is seated at PLUS that row's time_adjust_seconds_08 (stationIndex = that row),
    // timecnt = 0 and TimeCtlMode = 1 (the intro runs on a frozen clock; mapstart_DoorClose then rewinds it by the row's dwell). The late/early rules of
    // initTimeCtlLegStart are the TimeInitFlg == 0 branch and do not apply here.
    void initTimeCtlSeat() {
        const int k = state_.stationIndex;
        if (k < 0 || k >= static_cast<int>(state_.runStopTimes.size())) return;
        const int adj = k < static_cast<int>(state_.runStopTimeAdjust.size()) ? state_.runStopTimeAdjust[static_cast<size_t>(k)] : 0;
        state_.currentTime = state_.runStopTimes[static_cast<size_t>(k)] + adj;
        state_.timecnt = 0;
        state_.timeCtlMode = 1;
    }

    // The leg-start half of the Continue registers (stationStat, base 0x6ec13c). Ghidra and Binary Ninja agree on both writers:
    //  * trStInitMainStation 0x210780's main branch (run by changeLoadMap 0x1ee3a8 at EVERY changeStation(0, N): each walk end and each Continue) stores
    //    stationStat+0x28 (0x6ec164) = 0 at 0x2107f0 (with 0x6ec168): the judged flag does not survive a leg start;
    //  * initMapFunc 0x1e76c0 stores stationStat+0x24 (0x6ec160, "ContinueStation") = stationStat+8 (0x6ec144, the current ordinal) right after
    //    initMapStationStop, at every leg start (the original's poll, tools/lane/orig_clock_goj2.sh: st24 0 -> 1 at the second leg's Start entry, st28 back to 0
    //    at its mainMapMode 0).
    // Called by the Start-mode entry after the leg's re-seat (activeStation = the served row) and by the Continue after its seat.
    void legStartRegisters() {
        state_.wideStopFlag = 0;
        state_.contStation = state_.activeStation;
        // judgeGameManner(-1) (initMapStationStop 0x1e75c0, the call after startRunSe; Ghidra) clears the long-stay / rough-control / re-access / G-sensor / open-door-run
        // counters at the start of EVERY leg, not only of the run: the port's long-stay frame counter kept the one speed-0 Run frame of the previous leg's stop (the frame
        // that judged it), so the 1800th-frame -20 of a leg >= 2 came one tick early (Tokaido 44, Yamanote 02 / 06 leg 2: j 1799 against the original's 1800; leg 1 matched).
        // judgeOpenDoorRun's latch is cleared by the same sweep (once per leg, not once per run). DGF_LEG_MANNER_RESET=0 opts out.
        static const bool mannerReset = [] { const char* e = std::getenv("DGF_LEG_MANNER_RESET"); return !(e != nullptr && e[0] == '0'); }();
        if (mannerReset) {
            state_.manner.reset();
            state_.openDoorRunTriggered = false;
        }
    }

    // endMapFunc 0x1e7adc case 2 (the Continue after a Game Over "Yes"; Ghidra and Binary Ninja agree): `if (stationStat+0x28 == 0) changeStation(0, stationStat+0x24)
    // else { stageInfoResult(); copyGameStatusRetry(); changeStation(0, stationStat+8 + 1) }`, then setGameStatusRetry, InitTimeFlg(1), InitTimeCtl(-1) and, in
    // initMapFunc, InitTimeCtl(1) (the TimeInitFlg == 1 branch: clock = the seat row's time + its +0x08 word, initTimeCtlSeat) - the seat is the authored ROW
    //  * judged flag raised (the 0xb8 wide-view tag fired, setWideView 0x1bb084: the next station is a stop and the train is inside its approach, about 227 m before
    //    the stop mark on Yamanote 01 leg 0; it stays up through the stop and its walk, until the next leg's changeStation clears it): the NEXT row,
    //    stationStat+8 + 1 - the failed section is skipped, the run goes on from the platform it was approaching;
    //  * flag down (anywhere else in a leg, the intro included): stationStat+0x24 = the row the CURRENT leg started from - leg 0 restarts the diagram, leg k starts
    //    again from the stop that leg k left.
    // Original runtime evidence (tools/lane/orig_clock_goj2.sh, a natural Game Over in the second leg's Start intro, flag down): st24 = 1 = stn, the resumed
    // platform is the second leg's start (Shinagawa), the clock 52470 frozen through the intro then 52446 after mapstart_DoorClose; the 2026-11-03 "goj" capture
    // poked the flag at the Osaki standstill (stn 0 -> seat 1). A Continue after a Game Over in leg >= 2 is decompile + register evidence only: no capture.
    int continueSeatRow() const {
        return state_.wideStopFlag != 0 ? state_.activeStation + 1 : state_.contStation;
    }

    // The itinerary stop index (runStopKeys / runStopTimes / runStopRoute) of an authored row: the number of stop rows up to it, minus one. -1 for a pass row or a row outside
    // the sequence; 0 = the run's first stop (the diagram restart). The key check keeps a host whose stop list is not the mode-1 subset of the sequence honest.
    int stopIndexOfSeqRow(int row) const {
        const int n = static_cast<int>(state_.runStationSeqKeys.size());
        if (row < 0 || row >= n) return -1;
        if (row == 0) return 0;
        int c = -1;
        for (int i = 0; i <= row; ++i)
            if (i >= static_cast<int>(state_.runStationSeqMode.size()) || state_.runStationSeqMode[static_cast<size_t>(i)] != 0) ++c;
        if (state_.runStationSeqMode.size() > static_cast<size_t>(row) && state_.runStationSeqMode[static_cast<size_t>(row)] == 0) return -1;
        const int key = state_.runStationSeqKeys[static_cast<size_t>(row)];
        const int stops = static_cast<int>(state_.runStopKeys.size());
        if (c >= 0 && c < stops && state_.runStopKeys[static_cast<size_t>(c)] == key) return c;
        int best = -1;
        for (int k = 0; k < stops; ++k)
            if (state_.runStopKeys[static_cast<size_t>(k)] == key && (best < 0 || std::abs(k - c) < std::abs(best - c))) best = k;
        return best;
    }

    // judgePassStationTime 0x1c65cc, reached when the train passes an authored mode-0 station: eventPassLine 0x1be958 -> changeStation(1) 0x1e7a04 ->
    // initMapStationNext 0x1e7660 -> InitTimeCtl(0) 0x213630 (Ghidra and Binary Ninja agree), with arg = clock - the passed row's scheduled time
    // (gs+0x314 - gs+0x318; the port's late reference tracks the stops only, so the row's own time comes from runStationSeqTime). In conductor mode
    // (getGameMode() == 2) it announces PlayKanko_StationMini(0) and returns. Otherwise: outside the stationTimeBand[0] window (judgeTbl +0x140)
    // only PlayKanko_Station(0, arg, early / late); inside it the bonus 0xa / 0xb / 0xc (bands +0x144 / +0x148) and PlayKanko_Station(0, arg, 0).
    // trEvCheckEventI 0x1c1fb4 runs eventPassLine only without GameCondition & 0x1400 (REPLAY | JOIN_GAME).
    void passStationTime(int cand) {
        if ((state_.gameCondition & (GameCond::REPLAY | GameCond::JOIN_GAME)) != 0) return;
        if (cand < 0 || cand >= static_cast<int>(state_.runStationSeqTime.size()) ||
            cand >= static_cast<int>(state_.runStationSeqKeys.size())) return;
        const int key = state_.runStationSeqKeys[static_cast<size_t>(cand)];
        const int diff = state_.currentTime - state_.runStationSeqTime[static_cast<size_t>(cand)];
        // InitTimeCtl(0) (0x213630, after judgePassStationTime): PassNow = the clock, PassArv = the passed row's time, PassCnt = 0; the widget is re-pointed at them
        // (hud_gamesp.h hudFeedUpdate) until TimeCtl's 300th clock frame (timeCtlStep).
        state_.passNow = state_.currentTime;
        state_.passArv = state_.runStationSeqTime[static_cast<size_t>(cand)];
        state_.passCnt = 0;
        if (state_.gameMode == GameMode::Conductor) {
            if (p_passStationSoundHook) p_passStationSoundHook(key, diff, -2);
            return;
        }
        const int profile = (state_.gameMode == GameMode::Lecture) ? 1 : 0;
        const JudgeTimingProfile* t = judgeTimingProfile(profile);
        if (!t) return;
        const int band = t->stationTimeBand[0];
        if (diff > band || diff < -band) {
            if (p_passStationSoundHook) p_passStationSoundHook(key, diff, diff >= 0 ? 1 : -1);
            return;
        }
        const int bonus = judgePassStationTimeBonusType(profile, diff);
        if (bonus >= 0) setBonusScore(state_.score, bonus, profile);
        if (p_passStationSoundHook) p_passStationSoundHook(key, diff, 0);
    }

    // The tail of eventStopLine (0x1be6cc) after judgeStopLine returned 1 (Ghidra and Binary Ninja): StopTimeCtl() unless
    // getGameMode() == 3 (the clock stands still until mapstart_DoorClose's MoveTimeCtl), then
    // GameConditionBk = (GameConditionBk & ~1) | 0x100 - RUNNING cleared, the station-result bit set. The next frame's GameTask
    // (0x1e718c) sees mainMapMode 2 with RUNNING clear and switches mode (SaveStationStopTime, then ShortReplay / ConductDoor).
    void stationStopJudged() {
        if (state_.gameMode != GameMode::Conductor2) state_.timeCtlMode = 1;   // StopTimeCtl 0x213940
        state_.gameConditionBk = (state_.gameConditionBk & ~GameCond::RUNNING) | GameCond::DOORS;
    }

    // Get game mode (frame step 2)
    GameMode getGameMode() const { return state_.gameMode; }

    // Get current mainMapMode (frame step 3/10)
    MainMapMode getMainMapMode() const { return state_.mainMapMode; }

    // Set main map mode (setMainMapMode equivalent)
    // If mode != current and mode >= 0, saves backup, sets mode, calls init(-1).
    int setMainMapMode(int mode) {
        if (mode < 0) return static_cast<int>(state_.mainMapMode);
        if (static_cast<MainMapMode>(mode) != state_.mainMapMode) {
            state_.mainMapModeBk = state_.mainMapMode;
            state_.mainMapMode = static_cast<MainMapMode>(mode);
            // Call the mode's init function
            auto& entry = modes_[static_cast<int>(state_.mainMapMode)];
            if (entry.init) entry.init(state_);
        }
        return static_cast<int>(state_.mainMapMode);
    }

    // Dispatch mainMap (mainMap equivalent) — calls the current mode's step function
    // Returns nonzero if mode is still active, 0 if done/transition
    int mainMap() {
        auto& entry = modes_[static_cast<int>(state_.mainMapMode)];
        if (entry.step) return entry.step(state_);
        return 0;
    }

    // ── Leg start re-seat (changeLoadMap 0x1ee3a8 -> trStInitMainStation 0x210780) ──
    // Every station stop ends the "map" (endMapFunc 0x1e7adc endmode 0 -> changeStation(0, station+1) ->
    // changeLoadMap) and the next leg is initialised by trStInitMainStation(station): _RunRoutePos and
    // _RunPos/_StartPos are SET to the served station's stop position (trStGetStationStopRoutePos /
    // trStGetStationStopPos, the same _StopRoutePos marker the previous leg's DistStop aimed at),
    // _RunDist = 0 and _DistStopMax = the route-graph length of the leg. The overshoot of the stop
    // (the original's distStop reads -0.82 m at the Shinagawa stop, runDist 2054.827 vs the marker's
    // 2054.003) is discarded; the next leg starts exactly on the marker (distStop 2233.977 at its first
    // frame). Without it the cab keeps the stop error for the rest of the run. Port: the route cursor
    // moves to the marker of stop `stationIndex`, runProgress (route metres from the run start) moves by
    // the same signed route-graph distance, and the active-station cursor is brought to that station.
    // Markers exist for the Yamanote B map only (runStopRoute), so other maps are untouched. Returns the
    // applied shift in metres (the distance to the marker, negative = the stop was past it), 0 when nothing
    // was done. train.runDist stays cumulative in the port (the original zeroes _RunDist here).
    float reseatAtServedStop() {
        const int idx = state_.stationIndex;
        // The active-station cursor sync runs for EVERY leg (the original's
        // changeLoadMap -> trStInitMainStation at the walk end re-targets the
        // current/next station pair on reverse runs too): the served station
        // becomes the current authored station and the arm key / DistNext
        // target the station after it. Before this sync the stop advance
        // happened at the marker crossing (the per-frame loop), which flipped
        // _DistNext to the next station while the train was still braking
        // into the stop — the distance box showed the served station's name
        // with the next station's distance through the whole stop. The
        // original pins _DistNext to the leg's stop target until this
        // transition (past the marker it reads negative = 行き過ぎ).
        const int syncKey = idx < static_cast<int>(state_.runStopKeys.size())
                                ? state_.runStopKeys[static_cast<size_t>(idx)] : -1;
        for (int i = state_.activeStation;
             i < static_cast<int>(state_.runStationSeqKeys.size()); ++i) {
            if (state_.runStationSeqKeys[static_cast<size_t>(i)] == syncKey) {
                state_.activeStation = i;
                break;
            }
        }
        const int syncNext = state_.activeStation + 1;
        if (syncNext < static_cast<int>(state_.runStationSeqKeys.size()))
            state_.activeStationKey =
                state_.runStationSeqKeys[static_cast<size_t>(syncNext)];
        if (state_.route.binding == nullptr || state_.route.traversalFailed ||
            state_.route.position.routeId < 0 || idx < 1 ||
            idx >= static_cast<int>(state_.runStopRoute.size()) ||
            state_.runStopRoute[static_cast<size_t>(idx)].routeId < 0) {
            // No authored marker seat (a run whose diagram has no station table, DGF_REVERSE_MARKERS=0 reverse runs): the distances
            // still re-target at the transition (the original's trStInitMainStation
            // ends with trStUpdateDist 0x210a16 before startMapFunc runs).
            initRunStationDistances();
            return 0.0f;
        }
        const RoutePosition marker = state_.runStopRoute[static_cast<size_t>(idx)];
        const int dirI = state_.train.runDir < 0.0f ? -1 : 1;
        StationRouteTargets t;
        t.stop = marker;
        t.searchDirStop = dirI;
        StationDistanceState d;
        if (!state_.route.binding->updateStationDistances(state_.route.position, t, dirI, d,
                                                          liveRoutePoint(state_))) {
            return 0.0f;
        }
        const float shift = d.distStop;
        RoutePosition seated = marker;
        float xyz[3] = {0.0f, 0.0f, 0.0f};
        if (!state_.route.binding->samplePosition(seated.routeId, seated.dist, xyz)) return 0.0f;
        state_.route.position = seated;
        state_.route.positionXYZ[0] = xyz[0];
        state_.route.positionXYZ[1] = xyz[1];
        state_.route.positionXYZ[2] = xyz[2];
        state_.route.hasPositionXYZ = true;
        state_.baseVector[0] = xyz[0];
        state_.baseVector[1] = xyz[1];
        state_.baseVector[2] = xyz[2];
        state_.runProgress += shift;
        // The port's cumulative run distance (events, the capture trigger, the overlay) follows the cab; the
        // original zeroes _RunDist and re-inits the event tables (trEvSetEventDist) at this point.
        state_.train.runDist += shift;
        state_.runPos = state_.train.runDist;
        // trStInitMainStation re-derives the stop target (_StopRoutePos) for the next leg.
        state_.stationTargetsStop = -1;
        // The cursor sync ran at the head (before the early return); the
        // re-seat shift above moved the cab onto the served marker.
        // trStInitMainStation ends with trStUpdateDist(&_RunRoutePos) (0x210a16): DistNext/DistStop from the new seat.
        initRunStationDistances();
        return shift;
    }

    // DGF_TELEPORT harness (main.cpp, audit tooling only: nothing in a normal run calls it). The teleport moves the cab along the rails but the leg
    // counters still describe the run start, so the HUD names the first stop with a negative distance and the stop judge sees a stopped train
    // past the marker (the station-result walk starts on the standing frame). This brings the counters to the leg that holds the cab: the first
    // authored stop marker that is AHEAD along the travel direction (trStUpdateDist's route-graph distance, the same test the per-frame block
    // uses) becomes the next stop; the departure station index and the active-station cursor follow it like reseatAtServedStop. Maps without
    // authored markers (runStopRoute empty — the Chuo-class point-to-point tables) resolve the stop ahead from the itinerary distances alone:
    // runStopDist is the run-start-relative chain, the same space the per-frame DistStop fallback uses, so the first entry past the cab's
    // progress is the next stop (a 1-stop inter-city itinerary kept the run-start state here and the teleport's stop box kept the departure's
    // stale DistStop/DistNext). Returns the itinerary index of the next stop, or -1 when neither source can say (the run-start state stays).
    int syncLegToTeleport(int seatRow = -1) {
        const int n = static_cast<int>(state_.runStopRoute.size());
        // The route-graph search below runs for reverse runs too now (runStopRoute holds the table's markers of a reverse run, main.cpp startDiagramRun;
        // the search direction is runDir, trStUpdateDist 0x2105e4); a marker-less run takes the fallback, which is direction-agnostic (runStopDist is
        // monotone along the travel direction for reverse itineraries too).
        if (state_.route.binding == nullptr || state_.route.traversalFailed ||
            state_.route.position.routeId < 0) {
            return -1;
        }
        int k = -1;
        if (n >= 2) {
            const int dirI = state_.train.runDir < 0.0f ? -1 : 1;
            k = 1;
            for (; k < n; ++k) {
                if (state_.runStopRoute[static_cast<size_t>(k)].routeId < 0) return -1;
                StationRouteTargets t;
                t.stop = state_.runStopRoute[static_cast<size_t>(k)];
                t.searchDirStop = dirI;
                StationDistanceState d;
                if (state_.route.binding->updateStationDistances(state_.route.position, t, dirI, d, liveRoutePoint(state_)) &&
                    d.distStop > 0.5f) {   // a cab standing on a marker (a leg start, runDist 0) has left that stop: 0.5 m of float slack
                    break;
                }
            }
            if (k >= n) return -1;
        } else {
            const int stops = static_cast<int>(state_.runStopDist.size());
            if (stops < 1) return -1;
            k = state_.itineraryIndex > 0 ? state_.itineraryIndex : 1;
            while (k < stops && state_.runStopDist[static_cast<size_t>(k)] <= state_.runProgress + 0.5f) ++k;
            if (k >= stops) return -1;
        }
        state_.itineraryIndex = k;
        state_.stationIndex = k - 1;
        state_.stationTargetsStop = -1;
        // InitTimeCtl's end (initTimeCtlLegStart): gs+0x318, the schedule reference of the "Arr." row, is the next record's scheduled time (set below
        // once the active station is known; the next stop's time where the sequence has none).
        if (k < static_cast<int>(state_.runStopTimes.size())) state_.scheduledTime = state_.runStopTimes[static_cast<size_t>(k)];
        const int key = (k - 1) < static_cast<int>(state_.runStopKeys.size()) ? state_.runStopKeys[static_cast<size_t>(k - 1)] : -1;
        if (seatRow >= 0 && seatRow < static_cast<int>(state_.runStationSeqKeys.size())) {
            state_.activeStation = seatRow;   // the Continue names the seat row itself (a key repeated in the sequence is ambiguous: a loop's first and last stop)
        } else {
            for (int i = 0; i < static_cast<int>(state_.runStationSeqKeys.size()); ++i) {
                if (state_.runStationSeqKeys[static_cast<size_t>(i)] == key) {
                    state_.activeStation = i;
                    break;
                }
            }
        }
        state_.scheduledTime = nextRecordSchedTime(state_.scheduledTime);
        const int next = state_.activeStation + 1;
        if (next < static_cast<int>(state_.runStationSeqKeys.size()))
            state_.activeStationKey = state_.runStationSeqKeys[static_cast<size_t>(next)];
        initRunStationDistances();
        return k;
    }

    // ── Per-frame pipeline (GameTask, BLOCK_B_GAMELOOP.md B1) ──
    // Run-start route-graph distances. The original's trStInitMainStation (0x210780) calls
    // trStUpdateDist(&_RunRoutePos) at 0x210a16 when a run starts. trStUpdateDist (0x2105e4)
    // stores _DistNext (0x210636, when _NextRoutePos >= 0) and DistStop (0x21068e, when
    // _StopRoutePos.route_id >= 0), so the HUD's next-stop distance (the Dist widget, _DistNext
    // at 0x6ec1a0) and the judges' DistStop (0x6ec1c4) are the route-graph values before the
    // first frame. The per-frame block in frame() computes the same values, but only in
    // MainMapMode::Run (the early return at the mode gate), so before the first Run frame
    // DistNext stayed at its default 0 and DistStop kept the chain value from beginRunFromDiagram.
    // This runs the same two computations once at run start, after the route binding and the
    // station markers exist (main.cpp startDiagramRun). frame() is unchanged and recomputes both
    // every Run frame.
    void initRunStationDistances() {
        if (!state_.runStationSeqPos.empty()) {
            const int next = state_.activeStation + 1;
            if (next < static_cast<int>(state_.runStationSeqPos.size())) {
                float routeDist = 0.0f;
                // runStationSeqPos is monotone ALONG THE TRAVEL DIRECTION (buildRunStationSequence: cumulative |delta|), also for a reverse run, so the
                // distance ahead is the plain difference. (It was multiplied by -1 for reverse runs: the Dist widget read overshot at the start.)
                float distNext = state_.runStationSeqPos[next] - state_.runProgress;
                if (routeGraphDistNext(next, routeDist)) distNext = routeDist;
                state_.distNext = distNext;
            } else {
                state_.distNext = 0.0f;  // route end: no further stations
            }
        }
        if (!state_.runStopDist.empty()) {
            const int target = state_.itineraryIndex < static_cast<int>(state_.runStopDist.size())
                                   ? state_.itineraryIndex
                                   : static_cast<int>(state_.runStopDist.size()) - 1;
            float stopDist = state_.runStopDist[target] - state_.runProgress;
            state_.distFromRouteGraph = false;
            if (state_.route.binding != nullptr && !state_.route.traversalFailed &&
                state_.route.position.routeId >= 0 &&
                target < static_cast<int>(state_.runStopRoute.size()) &&
                state_.runStopRoute[target].routeId >= 0) {
                StationRouteTargets& t = state_.stationTargets;
                const int dirI = state_.train.runDir < 0.0f ? -1 : 1;
                if (state_.stationTargetsStop != target) {
                    t.stop = state_.runStopRoute[target];
                    t.searchDirStop = dirI;
                    state_.stationTargetsStop = target;
                }
                StationRouteTargets probe = t;
                probe.next.routeId = -1;
                probe.stopLimit.routeId = -1;
                StationDistanceState d;
                if (state_.route.binding->updateStationDistances(
                        state_.route.position, probe, dirI, d,
                        liveRoutePoint(state_))) {
                    t.searchDirStop = probe.searchDirStop;
                    stopDist = d.distStop;
                    state_.distFromRouteGraph = true;
                }
            }
            state_.train.distStop = stopDist;
        }
    }

    // _RunRoutePos = {routeId, dist}, written by procSReplay's playback (setSReplayMode(2)): the world position of the replayed point and the
    // camera base follow it (the parked train has _RunMove == 0, so moveMap moves nothing of its own), and DistStop is re-derived from the
    // replayed position towards the served stop's marker (the original's timeline: DistStop 4.579 at the first replayed slot, back to the judged
    // 2.470 at the last; the VT 4 camera reads it, `DistStop >= -5` picks the replayed position, below that the over-run target).
    void applyReplayPosition(int routeId, float dist) {
        state_.route.position.routeId = routeId;
        state_.route.position.dist = dist;
        if (state_.route.binding == nullptr) return;
        if (state_.route.binding->samplePosition(routeId, dist, state_.route.positionXYZ)) {
            state_.route.hasPositionXYZ = true;
            state_.baseVector[0] = state_.route.positionXYZ[0];
            state_.baseVector[1] = state_.route.positionXYZ[1];
            state_.baseVector[2] = state_.route.positionXYZ[2];
        }
        if (!state_.runStopDist.empty() && !state_.route.traversalFailed && state_.stationTargetsStop >= 0) {
            StationRouteTargets probe = state_.stationTargets;   // the served stop's marker (the last Run frame's target)
            probe.next.routeId = -1;
            probe.stopLimit.routeId = -1;
            StationDistanceState d;
            const int dirI = state_.train.runDir < 0.0f ? -1 : 1;
            if (state_.route.binding->updateStationDistances(state_.route.position, probe, dirI, d, liveRoutePoint(state_)))
                state_.train.distStop = d.distStop;
        }
    }

    // GameTask's active frame under shortReplayMapFunc (0x1e9520, Ghidra and Binary Ninja: every call after the init returns 1, so the whole
    // frame runs through the walk, the standstill included): ttTrainGo / moveMap of the parked train change nothing, procSReplay writes the
    // replayed slot into _RunRoutePos, then GameViewProc (the _WideView decay after getWideView(0), the cab / exterior views, and from
    // setReplayCamera on setCameraLib's ViewType 4 rig). The Run-only event, judge and lecture blocks do not run (GameCondition 0x1400).
    // _NextRoutePos is not re-derived here: it keeps the Run frame's value (the stop marker), as the original's static.
    // procSReplay's record branch (0x1ec914, mode 1): {routeID, dist} of _RunRoutePos into the 600-cell ring, one cell per Run frame. The original's call sits after ttTrainGo and
    // moveMap in GameTask's active frame (0x1e718c: ttTrainGo, moveMap, procSReplay, MainGameMapCheck, GameViewProc ...), so the recorded slot is the position at the END of the frame;
    // the port recorded before the physics step (one frame stale). Measured on the original's gate rows of hold swf_y01_s1 (_RunRoutePos per tick in the replay: the first replayed
    // slot is 147.479 at the original's row 290, the port's was 147.30 = two frames older with the stale record and the 600-slot window of station_result.h).
    void recordReplaySlot() {
        state_.srClip.record(state_.route.position.routeId,
                             state_.route.position.dist,
                             state_.train.speed,
                             state_.notch, state_.brake,
                             (state_.hornDownNow ? 0x20u : 0u) |
                                 (state_.atsAckKey ? 0x100u : 0u),
                             (state_.hornPressedNow ? 0x20u : 0u) |
                                 (state_.atsAckJust ? 0x100u : 0u));
    }

    void shortReplayActiveFrame() {
        if (static_cast<int>(state_.srFlow.step) >= static_cast<int>(StationResultStep::ReplayFadeIn) && state_.srClip.size() > 0)
            applyReplayPosition(state_.srGhostRoute, state_.srGhostDist);
        GameViewProc(state_);
        if (state_.viewType >= 4) {
            stepSetCameraLib(state_);
        } else if (state_.viewType == 3 && state_.viewTypeNative == 3) {
            outerViewApplyPose(state_);   // as the Run frame: the exterior view's staged macro pose
        } else {
            state_.specialCamActive = false;
        }
        state_.oldViewType = state_.viewType;
    }

    // The active frames of the End mode's hand-over (endMapFunc 0x1e7adc returning 1): GameTask 0x1e718c runs GameViewProc (-> _addviewcant's getRand draw) on them like on every active frame.
    // The game-over Continue's hand-over is B (endMapFunc(-1), draws), C, D (changeStation's two waiting frames, mainMap() == 0: no draw), E (setMainMapMode(0), draws): the original's
    // nrc2 rows L 7711 .. 7714 (draw counts 1, 0, 0, 1 in rand.log; row 7715 = the first intro tick).
    void endActiveFrame() {
        GameViewProc(state_);
        if (state_.viewType >= 4) {
            stepSetCameraLib(state_);
        } else if (state_.viewType == 3 && state_.viewTypeNative == 3) {
            outerViewApplyPose(state_);
        } else {
            state_.specialCamActive = false;
        }
        state_.oldViewType = state_.viewType;
    }

    // DGF_STOP_INJECT (stop_inject.h, audit tooling, default off): the original's state at its first stop written around the judgement. Before
    // judgeStopLine: the clock and the stop distance (the train is moved along the route: the camera, the ring's last slot and runDist follow).
    void stopInjectPre() {
        StopInject& si = stopInject();
        si.preDone = true;
        if (si.secs >= 0) state_.currentTime = si.secs;
        if (si.tcnt >= 0) state_.timecnt = si.tcnt;
        // judgeGSensor(int)::flg (0x6d4278) before eventStopLine's judgeGSensor(-2) (0x1c6c14: setBonusScore(0x26) only while the flag is clear): the original's stop program brakes hard,
        // the flag is set and the stop gets the stop award alone; the autodrive's gentle stop would add the smooth-ride award = a second chain cell = a restarted popup (stop_inject.h).
        if (si.gsensorFlg >= 0) state_.manner.gsensorFlg = si.gsensorFlg;
        // The chain count BEFORE the judge: the stop's bonus is a chained one (setBonusScore raises the chain, then hands (chain, points) to setChainScore, the "N chain" popup of the
        // standstill HUD), so the original's chain N after the judge (the capture's `chain`) was N - 1 before it; the autodrive's own run has collected other chained bonuses on the way
        // (6 chains 620 against the original's 1 chain 100). DGF_STOP_INJECT_CHAIN_PRE=0 keeps the autodrive's count (A/B).
        if (si.chainPre >= 0) {
            state_.score.chainCount = si.chainPre;   // `chain_pre`: the capture's chain count of the last row before the judge (a judge with two awards, stop + arrival time: Chuo 13, chain 0 -> 2)
        } else if (si.chain >= 1) {
            static const bool chainPre = [] { const char* e = std::getenv("DGF_STOP_INJECT_CHAIN_PRE"); return !(e != nullptr && e[0] == '0' && e[1] == '\0'); }();
            if (chainPre) state_.score.chainCount = si.chain - 1;
        }
        if (si.haveDist) {
            const float shift = state_.train.distStop - si.distStop;   // > 0: the train has to move forward
            const int dirI = state_.train.runDir < 0.0f ? -1 : 1;
            if (state_.route.binding != nullptr) {
                RoutePosition p = state_.route.position;
                if (state_.route.binding->move(p, static_cast<float>(dirI) * shift, liveRoutePoint(state_))) {
                    state_.route.position = p;
                    if (state_.route.binding->samplePosition(p.routeId, p.dist, state_.route.positionXYZ)) {
                        state_.route.hasPositionXYZ = true;
                        for (int i = 0; i < 3; ++i) state_.baseVector[i] = state_.route.positionXYZ[i];
                    }
                    state_.train.runDist += shift;
                    state_.runProgress += shift;
                }
            }
            state_.train.distStop = si.distStop;
            // _DistNext (the HUD's distance box, the navi strip's stop marker) is computed by the Run frames from the route position and is not refreshed after the judge (mainMapMode leaves Run): the
            // autodrive's own stop left it at ITS stop error (0.512 m in the 2026-11-12 walk) while the injection puts the train 4.384 m short, so the standstill box read "38 cm" (hundreds digit
            // hidden) and the stop marker of the strip sat 2 canvas units low where the original shows "438 cm". In the original DistNext == DistStop at a stop (both are the distance to the
            // stop marker: the approach lines of the port's own HUD dump are equal to the last digit), so the injected stop error is written to both.
            state_.distNext = si.distStop;
        }
        if (si.gsensorVal >= 0.0f) state_.train.gsensor = si.gsensorVal;   // getGsensor() 0x1b9610 (0x6d245c): the gauge's reading at the stop (the autodrive stops with a speed step, G 34.28 held; the original's B1 roll-out ends at ~0)
        std::fprintf(stderr, "[stopinject] judge %d frames after the arm (approach_frames)\n", si.armFrames);
        std::fprintf(stderr, "[stopinject] pre: distStop %.6f clock %d/%d pos %d,%.4f\n", static_cast<double>(state_.train.distStop), state_.currentTime, state_.timecnt,
                     state_.route.position.routeId, static_cast<double>(state_.route.position.dist));
    }
    // After the judge: the score words of the grade stage (stageInfoResult reads them at initGradeStg), the lever, the replay window.
    // The score words (life, total, chain, the chain total's accumulators, the penalty sums), written once after the judge.
    void stopInjectScore() {
        StopInject& si = stopInject();
        if (si.life >= 0) state_.score.life = si.life;
        if (si.bonus >= 0) state_.score.totalBonus = si.bonus;
        if (si.chain >= 0) state_.score.chainCount = si.chain;
        if (si.bonusAccum >= 0) {
            for (int& v : state_.score.bonusAccum) v = 0;
            state_.score.bonusAccum[0] = si.bonusAccum;
        }
        if (!si.pen.empty()) {
            for (int& v : state_.score.penaltyAccum) v = 0;
            for (const auto& pv : si.pen)
                if (pv.first >= 0 && pv.first < 16) state_.score.penaltyAccum[pv.first] = pv.second;
        }
    }
    void stopInjectPost() {
        StopInject& si = stopInject();
        si.postDone = true;
        stopInjectScore();
        if (si.notch >= 0) { state_.notch = si.notch; state_.drawNoch = si.notch; }
        if (si.brake >= 0) { state_.brake = si.brake; state_.drawBrake = si.brake; }
        if (!si.ring.empty()) {
            StationReplayClip& c = state_.srClip;
            const int n = static_cast<int>(si.ring.size() < static_cast<size_t>(StationReplayClip::kSlots) ? si.ring.size() : StationReplayClip::kSlots);
            const int route = si.ringRoute >= 0 ? si.ringRoute : state_.route.position.routeId;
            for (int i = 0; i < StationReplayClip::kSlots; ++i) {
                const int k = i < n ? i : n - 1;
                c.routeId[i] = route;
                c.dist[i] = si.ring[static_cast<size_t>(k)];
                c.speedKmh[i] = 0.0f;
                c.notch[i] = 0;
                c.brake[i] = 0;
                c.keys[i] = 0;
                c.keysJust[i] = 0;
            }
            c.head = 0;
            c.count = StationReplayClip::kSlots;
        }
        std::fprintf(stderr, "[stopinject] post: life %d bonus %d chain %d stopCm %d ring %zu\n", state_.score.life, state_.score.totalBonus, state_.score.chainCount,
                     state_.gradeStgDistStopCm, si.ring.size());
    }

    void frame() {
        state_.handoverWait = false;   // set again by the End / ShortReplay mode entries on their waiting frames (C, D)
        // DGF_DIAG_DIST_NEXT=1 (diagnostic only, default off): the route-graph inputs of
        // DistNext/DistStop at EVERY mode. The per-frame update below is gated on
        // MainMapMode::Run (the early return in this function), so the door-closed
        // standstill is only visible from here.
        if (diagDistNextOn()) {
            static int diagFrameN = 0;
            if ((diagFrameN++ % 60) == 0) {
                const int seqN = static_cast<int>(state_.runStationSeqPos.size());
                const int nxt = state_.activeStation + 1;
                float rd = 0.0f;
                const bool rgOk = (nxt >= 0 && nxt < seqN) && routeGraphDistNext(nxt, rd);
                const int stopN = static_cast<int>(state_.runStopDist.size());
                const int stopT = state_.itineraryIndex < stopN ? state_.itineraryIndex : stopN - 1;
                const int seqRouteN = static_cast<int>(state_.runStationSeqRoute.size());
                const int stopRouteN = static_cast<int>(state_.runStopRoute.size());
                std::fprintf(stderr,
                    "[distnext] standstill f=%d mode=%d bind=%d posRouteId=%d activeStation=%d next=%d "
                    "seqPos=%d seqRoute=%d seqRouteId=%d routeGraphOk=%d routeDist=%.3f distNext=%.3f "
                    "distStop=%.3f itinerary=%d stopT=%d runStopDist=%d runStopRoute=%d stopRouteId=%d\n",
                    diagFrameN - 1, static_cast<int>(state_.mainMapMode),
                    state_.route.binding != nullptr ? 1 : 0, state_.route.position.routeId,
                    state_.activeStation, nxt, seqN, seqRouteN,
                    (nxt >= 0 && nxt < seqRouteN) ? state_.runStationSeqRoute[nxt].routeId : -99,
                    rgOk ? 1 : 0, static_cast<double>(rd), static_cast<double>(state_.distNext),
                    static_cast<double>(state_.train.distStop), state_.itineraryIndex, stopT, stopN,
                    stopRouteN,
                    (stopT >= 0 && stopT < stopRouteN) ? state_.runStopRoute[stopT].routeId : -99);
            }
        }
        // 0. Game-over check: if life has reached 0, set GAME_OVER + EMERGENCY_BRAKE
        // (BLOCK_H_WINLOSE.md H3: life==0 → game-over trigger, emergency brake)
        // `undead` (the original's UndeadFlag, 1-byte .bss global at 0x6c8748,
        // reached by the `-undead` argv string — both are present in the
        // shipped binary but neither is referenced by any code there, so this
        // is a DEBUG-ONLY clean-room divergence, default off) holds life at a
        // floor of 1 so a capture/verification run cannot end in GAME OVER.
        if (state_.undead && state_.score.life < 1) state_.score.life = 1;
        {
            // DGF_LIFE_DBG=1 (diagnostic, default off): one line per life change and a 20-frame status trace while moving.
            static const bool lifeDbg = std::getenv("DGF_LIFE_DBG") != nullptr;
            static int lastLife = -12345, dbgFrame = 0;
            if (lifeDbg) {
                ++dbgFrame;
                const float kmh = state_.train.speedKmh();
                if (state_.score.life != lastLife || (kmh > 0.1f && dbgFrame % 20 == 0))
                    std::fprintf(stderr,
                        "[ldbg] f=%d life %d -> %d spd=%.1f comLim=%.1f comAtc=%.1f next=%.1f atcSign=%d notch=%d brake=%d cond=%#x bk=%#x run=%.1f\n",
                        dbgFrame, lastLife, state_.score.life, kmh, state_.train.comLim, state_.train.comAtc, state_.train.comLimNext,
                        state_.atcSign, state_.notch, state_.brake, (unsigned)state_.gameCondition, (unsigned)state_.gameConditionBk,
                        state_.train.runDist);
                lastLife = state_.score.life;
            }
        }
        if (state_.score.life <= 0 && (state_.gameConditionBk & GameCond::RUNNING)) {
            state_.gameConditionBk |= GameCond::GAME_OVER | GameCond::EMERGENCY_BRAKE;
        }
        // 1. GameCondition = GameConditionBk
        copyCondition();
        // 0.5 judgeNoiseHorn (BLOCK_F category 9, judgeTbl +0x17C/+0x180):
        // the ORIG's counter law (0x1c6884 decompile): a press edge bumps cnt
        // and fires only when cnt == 5 exactly — cnt is NOT reset by the fire
        // (5 further presses never re-fire until a reset). The hold counter
        // frm2 counts while the horn is held and fires at 300, resetting to 0.
        // The release counter frm runs while the horn is NOT held; at 300 it
        // resets cnt = 0 and latches frm = -1 (idle). A horn event trigger
        // pass resets all three (controlHorn's judgeNoiseHorn(-1)) — the
        // event side is the guide system's, not modeled here.
        const bool hornJudging =
            (state_.gameConditionBk & GameCond::RUNNING) != 0 &&
            (state_.gameConditionBk & GameCond::GAME_OVER) == 0;
        state_.hornPressedNow = 0;   // per-frame press latch (hide-horn)
        for (const GameSeEvent ev : state_.pendingSeEvents) {
            if (ev == GameSeEvent::Horn) {
                // press edge (0x1c6884): frm2 = 0; if (frm == -1) frm = 0;
                // cnt++; the fire is the cnt == limit EDGE of the same branch —
                // cnt is NOT reset (5 further presses never re-fire until the
                // 300-frame release reset or a horn-event -1).
                state_.hornHoldCnt = 0;
                if (state_.hornReleaseFrm == -1) state_.hornReleaseFrm = 0;
                ++state_.hornPressCnt;
                state_.hornPressedNow = 1;
                state_.hornDownNow = 1;   // held latch for the hold tally
                if (hornJudging && state_.hornPressCnt == judgeTblRow(state_.diaStatus20).hornPressLimit) {   // judgeTbl +0x17c (5 in both rows)
                    const int profile = judgeProfile(state_.diaStatus20);
                    if (p_inReactionHook) p_inReactionHook(3);
                    subLifePoint(state_.score,
                                 static_cast<int>(PenaltyCat::HornNoise), 0,
                                 static_cast<int>(state_.gameMode), profile,
                                 state_.gameCondition);
                }
            } else if (ev == GameSeEvent::HornRelease) {
                state_.hornDownNow = 0;
            }
        }
        if (hornJudging && state_.hornDownNow) {
            // held: frm2++; at 300 fire + frm2 = 0
            ++state_.hornHoldCnt;
        }
        // limits: judgeTbl[flag] +0x17c (presses) / +0x180 (hold frames) = 5 / 300 in both ELF rows (judge_tbl.h)
        if (hornJudging && state_.hornHoldCnt >= judgeTblRow(state_.diaStatus20).hornHoldLimit) {
            const int profile = judgeProfile(state_.diaStatus20);
            // judgeNoiseHorn 0x1c6884: inReaction(3) precedes subLifePoint(9, 0) at both limits
            if (p_inReactionHook) p_inReactionHook(3);
            subLifePoint(state_.score,
                         static_cast<int>(PenaltyCat::HornNoise), 0,
                         static_cast<int>(state_.gameMode), profile,
                         state_.gameCondition);
            state_.hornHoldCnt = 0;    // frm2 = param (0)
        }
        if (hornJudging && !state_.hornDownNow && state_.hornReleaseFrm != -1) {
            // released: frm++; frm2 = -1... (the impl keeps hornHoldCnt >= 0;
            // the hold tally only runs while held) — at 300 reset cnt, latch frm
            ++state_.hornReleaseFrm;
            if (state_.hornReleaseFrm >= 300) {
                state_.hornReleaseFrm = -1;
                state_.hornPressCnt = 0;
            }
        }
        // outKiraStar window: the ★ flash ticks down each frame after the
        // exact-stop bonus (BLOCK_F: star set before the bonus, animated,
        // then cleared — the 30-frame flash window).
        if (state_.score.kiraStarFlash > 0) --state_.score.kiraStarFlash;

        // 6. Station stop transition
        if (state_.mainMapMode == MainMapMode::Run &&
            !(state_.gameCondition & GameCond::RUNNING)) {
            // Train stopped at station.
            // SaveStationStopTime (0x1e718c, before the mode switch; 0x2139d1): StopNowTime = the game time of the stop, the grade stage's
            // 0x6d4104 (the readout's +00:27) subtracts the scheduled time from it.
            state_.stopNowTime = state_.currentTime;
            state_.saveStartNowTime = state_.currentTime;
            if (!state_.runStopDist.empty()) {
                // Playable slice: EVERY stop (intermediate and final) goes
                // through the station-result walk first (shortReplayMapFunc
                // 0x1e9520, BLOCK_H): grade panel + the procSReplay approach
                // clip, then the next departure (Start) or the route-complete
                // handoff (final stop — the arrival block persisted the
                // save; the run layer's saveWritten watcher finishes the
                // walk after srFlow reaches Done).
                const bool finalStop =
                    state_.itineraryIndex >=
                    static_cast<int>(state_.runStopDist.size());
                state_.srFlow.reset(
                    finalStop,
                    (state_.gameCondition & GameCond::DEADLINE_EVENT) != 0);
                if (finalStop && state_.joinOnNextStop) {
                    // G7: the diagram's final leg is a two-train coupling —
                    // enter the join walk (approach cue → coupling judgment
                    // → endmode 6 completion) instead of the result panel.
                    state_.join.active = true;
                    state_.join.step = 0;
                    state_.join.frame = 0;
                    // Arm the join-game condition: manner/G-sensor judges
                    // gate on the 0x1302 mask while it is set (original
                    // semantics — the coupling finale is not manner-scored).
                    state_.gameConditionBk |= GameCond::JOIN_GAME;
                    // Approach speed: the run layer may seed the join with
                    // the pre-braking speed (the train parks at the line);
                    // fall back to the current speed.
                    state_.join.arrivalSpeed =
                        state_.join.arrivalSpeed > 0.0f
                            ? state_.join.arrivalSpeed
                            : state_.train.speed;
                    setMainMapMode(static_cast<int>(MainMapMode::JoinMap));
                } else if (state_.gameMode == GameMode::Conductor ||
                           state_.gameMode == GameMode::Conductor2) {
                    // ORIG GameTask 0x1e7312 (the station-stop transition,
                    // decompile-verified): with mainMapMode 2 and RUNNING
                    // clear, SaveStationStopTime() then switch(gameMode):
                    // case 2/3 -> setMainMapMode(10) — the ConductDoorFunc
                    // window; the driver's ShortReplay walk is NOT run for
                    // the conductor. The window's own phases (door judging,
                    // the close waits, the wide-view transition) live in the
                    // ConductDoor mode step (main.cpp). The FINAL stop's
                    // in-window sign phase (ConductDoorFunc mode 4,
                    // BgmPlay(0x8b7) + inSpSign) folds into the port's
                    // ShortReplay walk's own final branch (the identical
                    // sequence) so the route-complete hand-off stays on the
                    // walk — the ConductDoor exit routes the final stop
                    // there for both conductor modes.
                    setMainMapMode(static_cast<int>(MainMapMode::ConductDoor));
                } else if (state_.gameMode == GameMode::Driver || finalStop) {
                    setMainMapMode(static_cast<int>(MainMapMode::ShortReplay));
                } else {
                    setMainMapMode(static_cast<int>(MainMapMode::Start));
                }
            } else {
                switch (state_.gameMode) {
                    case GameMode::Lecture: {
                        // BLOCK_I §5.5/§8: EndRunLecture chain (StopCtl →
                        // run-end lecture → Enter wait → lecture 2 → fade).
                        // Started on the first completion frame, stepped every
                        // frame after; the 60-frame Enter wait times out
                        // automatically in pure-state runs, then control
                        // returns to the ShortReplay/result path.
                        if (state_.endRunLect.step == EndRunLectStep::Inactive) {
                            entryEndRunLecture(state_.endRunLect);
                        }
                        if (state_.endRunLect.step != EndRunLectStep::Inactive) {
                            const bool done = !stepEndRunLecture(
                                state_.endRunLect, state_.lecture, state_,
                                state_.lecture.stoplectType,
                                /*enterPressed=*/false);
                            if (done) {
                                state_.srFlow.reset(
                                    /*finalStop=*/true,
                                    (state_.gameCondition &
                                     GameCond::DEADLINE_EVENT) != 0);
                                setMainMapMode(
                                    static_cast<int>(MainMapMode::ShortReplay));
                            }
                        }
                        }
                        break;
                    case GameMode::Replay:
                        // fadeOutMapWait
                        state_.endmode = 0;
                        setMainMapMode(static_cast<int>(MainMapMode::FadeOutWait));
                        break;
                    default:
                        state_.srFlow.reset(
                            /*finalStop=*/true,
                            (state_.gameCondition &
                             GameCond::DEADLINE_EVENT) != 0);
                        setMainMapMode(static_cast<int>(MainMapMode::ShortReplay));
                        break;
                }
            }
        }

        // 7. setNochBrake — controller input gate (EB row 0x204 and the
        // ATC enforcement row 0x8; decision in setNochBrakeGate above).
        setNochBrakeGate(state_);

        // 8. Pause check (BLOCK_H_WINLOSE.md H5): only while actively running,
        // not replay/lecture, and the pause key was pressed this frame.
        if (checkPause(state_, state_.pauseKeyPressed)) {
            // The pause key edge belongs to this one sim frame (a loop runs several sim frames: the level must not be read again).
            state_.pauseKeyPressed = false;
            initPause(state_);   // setMainMapMode(7): the backup mode, the mode, GameConditionBk |= PAUSE
            auto& pauseEntry = modes_[static_cast<int>(MainMapMode::Pause)];
            if (pauseEntry.init) {
                pauseEntry.init(state_);   // pauseFunc(-1) = initPause 0x1eb43c (graphics/pause_menu.h): the banner, the page, the sounds, the dark box
            } else if (p_gameSoundHook) {
                p_gameSoundHook(GsPause, 0);   // headless: initPause 0x1eb43c: SePlay(4); stopNoiseSe(); PcmStop(); stopKanko();
            }
        }
        // While paused the menu (pauseFunc, mainMap below) decides: the pause key (menu key bit 11) resumes in every page, see graphics/pause_menu.h.

        // judgeOpenDoorRun (Category 5): notch>0 with brake==0 while the doors
        // are open, before departure permission. The ORIG's judgeOpenDoorRun
        // latches its flg=1 for the WHOLE RUN (the only reset is the
        // judgeGameManner(-1) sweep at initMapStationStop — run start and
        // game-over retry; the single caller, startMapFunc, always passes 0),
        // so a second power-up after releasing the notch does NOT re-fire.
        if (state_.mainMapMode != MainMapMode::Run) {
            const bool violating = state_.notch > 0 && state_.brake == 0 && state_.staStart != 4;
            if (violating && !state_.openDoorRunTriggered) {
                state_.openDoorRunTriggered = true;
                const int profile = judgeProfile(state_.diaStatus20);
                judgeOpenDoorRun(state_.score, state_.notch, state_.brake, state_.staStart,
                                 static_cast<int>(state_.gameMode), profile);
            }
        }

        // 10-11. Non-runMap dispatch or active frame
        int modeResult = mainMap();
        // freeMapFunc (mainFunc[5] 0x1e7724) returns 0: the frames of the run-end hand-over in mode 5 run no active block (hold hl4no, the game-over "No" path: the guide block keeps its blink / fade
        // words on the mmm 5 rows 7882 .. 7883 and the plates keep their alpha; GameEnd then frees the HUD). DGF_HANDOVER_TAIL=0 (main.cpp) ignores the flag.
        if (state_.mainMapMode == MainMapMode::Free) state_.handoverWait = true;
        // GameTask 0x1e7410 tail (both dispatch paths converge on it whenever
        // mainMap() returns nonzero): LectDispCheck + procLecture + the
        // word-menu engine run every mainMap()-active frame — Start mode
        // included. The conductor door-close lecture (startMapFunc case 8,
        // departure.h) advances HERE, while the departure's mode-8 poll only
        // arms entryLecture(0x70) and tests the exit condition — the ORIG's
        // exact split between startMapFunc and the GameTask tail. The
        // clean-room lecture engine (Lecture mode, the Run block below) keeps
        // its own procLecture call; its word-menu drive moved to this site so
        // the engine is driven once per frame like the raw's procWordMenu.
        if (modeResult != 0) {
            nativeProcLecture(state_);
            impl_putWordMenuMsg();
        }
        // trEvCheckEventI (0x1c1fb5): per-frame event-driven scenery scan.
        // The game/sound/effect/taikou handler tables fire at their map
        // triggers as the train passes (pause-class bits gate inside).
        // The original runs ONE trEvCheckEventI per frame, after the physics step (commonMapFunc 0x1e777c); main.cpp calls it after loop.frame() (hostEventPass: with the _RunPos of the new
        // position), so the port ran it twice per tick: a second cursor step per frame and two bFrm countdown steps (the 30 frame pause after an applied limit lasted 15 ticks: Chuo 13 / Chuo 23
        // announced the next limit 14 ticks early). A host that does not run the pass itself (the tests that call frame() alone) keeps this call. DGF_EVT_ONCE=0 opts out.
        static const bool evtOnce = knobDefaultOn("DGF_EVT_ONCE");
        if (state_.mainMapMode == MainMapMode::Run) {
            if (!(evtOnce && state_.hostEventPass)) evtsys::evtCheck(&state_);
            // Taikou chain latch (2026-10-02): per-frame refresh — the
            // latch tracks the CURRENT station (the itinerary cursor
            // advances at both stops and the mode-0 passes), so the pass
            // position arms on approach for pass-through stations too.
            refreshTaikouLatch(state_);
            // Tunnel entry/exit (controlRoofEvent, roof band 0xb4..0xb7 —
            // 78..518 real events per pack): train lights + rain + weather
            // adapters step with the roof cursor.
            evtsys::controlRoofEvent();
            // hide-horn reward (BLOCK_F 0x20/0x21 split, decoded from
            // controlHorn 0x1bb80d): the 0x30..0x34 dispatch arms the
            // prompt — selector 0x30 pays the VISIBLE-horn 0x21 bonus at
            // once (worker in sight), 0x31..0x34 the hidden-window 0x20
            // via judgeHideHorn on a blast inside the judge window;
            // crossing the end unblown = missed (the original imposes no
            // life penalty for misses).
            if (state_.evt.hornPromptArmed) {
                if (state_.hornPressedNow) {
                    const int hprofile =
                        judgeProfile(state_.diaStatus20);
                    if (state_.evt.hornPromptVisible) {
                        // selector 0x30: the visible/guide horn pays the
                        // 0x21 bonus at once (no hide window — binary
                        // controlHorn mode 1 -> setBonusScore(0x21)).
                        setBonusScore(state_.score, 0x21, hprofile);   // the full award (accumulator, chain, multiplier), not a raw total += value
                        state_.evt.hornPromptArmed = 0;
                    } else {
                        judgeHideHorn(state_.score, hprofile);
                        state_.evt.hornPromptArmed = 0;
                    }
                } else if (state_.runPos > state_.evt.hornPromptEnd ||
                           !(state_.gameConditionBk & GameCond::RUNNING)) {
                    state_.evt.hornPromptArmed = 0;   // window expired
                }
            }
            // procSReplay (0x1f8fc0): the always-on 600-slot route-position
            // ring — one slot per Run frame. Pause is its own mode, so the
            // ring automatically excludes paused frames; the window ends
            // GameTask 0x1e718c calls procSReplay AFTER ttTrainGo and moveMap of the frame (the slot is the end-of-frame _RunRoutePos): the record is made there below
            // (recordReplaySlot, DGF_REPLAY_RING); DGF_REPLAY_RING=0 keeps this pre-physics call (the slot then lags a frame).
            if (!knobDefaultOn("DGF_REPLAY_RING")) recordReplaySlot();
        }

        // GameTask 0x1e718c: mainMap() != 0 continues into commonMapFunc (TimeCtl) in the Start mode too
        // (startMapFunc returns 1). DGF_DWELL_REWIND=0 opts out together with the dwell rewind.
        if (state_.mainMapMode == MainMapMode::Start && modeResult != 0 && knobDefaultOn("DGF_DWELL_REWIND")) {
            timeCtlStep();
            // commonMapFunc (0x1e777e): controlEventFunc, and with it controlAts' front train block and controlAtc's rank / announce half, runs in the Start mode too (the original's
            // departure frames after mapstart_DoorClose cleared GameCondition 0x100: the ATC plates of the navi strip and the signal lamps of the first live frame carry the ranks / aspects
            // of the front trains at the intro's clock; Yamanote 4 start: the original's strip plates are 65 / 0 where the unranked signs read 75 / 55). The passing block stays Run only.
            if (atsRecordsHook() != nullptr) atsRecordsHook()(state_);
            if (atcAnnounceHook() != nullptr) atcAnnounceHook()(state_);
        }
        // 10-11. Non-runMap dispatch or active frame. GameTask 0x1e718c runs the whole active frame (ttTrainGo,
        // moveMap, GameViewProc, commonMapFunc, ...) whenever mainMap() returns nonzero. gameOverMapFunc (mode 6,
        // 0x1e774c) returns 1, so the scene keeps running under the game-over overlay (the emergency brake stops the
        // train, the world and the camera go on): mode 6 takes the active frame like Run. The Run-only blocks above and
        // below (event scan, arrival judge, manner judges, lecture) stay Run-gated as before.
        if ((state_.mainMapMode != MainMapMode::Run && state_.mainMapMode != MainMapMode::GameOver) ||
            modeResult == 0) {
            // GameTask continues into the active frame when mainMap() != 0, in the Start mode too (startMapFunc returns 1,
            // see timeCtlStep above): the exterior camera (setOuterView + the ViewType 2/3 resolution + GameViewUpdate) must
            // keep following the train through the station departure, so that part of GameViewProc runs here as well. It is
            // inert while the cab view is active (ViewType 0/1).
            if (state_.mainMapMode == MainMapMode::Start && modeResult != 0) {
                outerViewStartFrame(state_);
                gameViewCabStartFrame(state_);   // the cab sway oscillators (set_cantrange in startMapFunc) + the cant EMA
                // The special-camera pose is a per-frame product: the ORIG's GameViewProc emits it only on the
                // ViewType 3 / setCameraLib paths of the SAME frame. The frame() tail below applies the same law
                // (viewType >= 4 -> stepSetCameraLib, 3/3 -> outerViewApplyPose, else specialCamActive = false) but
                // this early-return branch never reaches it, so the demo's exterior pose stayed latched over the
                // cab-view intro (the departure intro showed the platform from the demo camera until the panel
                // closed). Mirror the law here.
                if (state_.viewType >= 4) {
                    stepSetCameraLib(state_);
                } else if (!(state_.viewType == 3 && state_.viewTypeNative == 3)) {
                    state_.specialCamActive = false;
                }
            }
            // shortReplayMapFunc returns 1 from every call after its init: the active frame runs under the station-result walk too.
            if (state_.mainMapMode == MainMapMode::ShortReplay && modeResult != 0) shortReplayActiveFrame();
            if (state_.mainMapMode == MainMapMode::End && modeResult != 0) endActiveFrame();
            // A Run mode that yields no active frame (modeResult == 0: only the unit-test / harness loops without a registered runMapFunc; the real runMapFunc returns 1) kept feeding the ring before
            // DGF_REPLAY_RING moved the record behind the physics step: keep that for them (tests/station_result_test.cpp "Run frames feed the instant-replay ring").
            if (state_.mainMapMode == MainMapMode::Run && modeResult == 0 && knobDefaultOn("DGF_REPLAY_RING")) recordReplaySlot();
            // Non-run or mode returned 0: yield frame
            return;
        }

        // 12. Active frame (mainMapMode == Run and mainMap returned nonzero)
        // ttTrainGo — physics step
        updateCurveGradeResist(state_);
        const PhysicsInput physIn = buildPhysicsInput(state_);
        // B6 (BLOCK_B): ttTrainGo branches ENTIRELY to AutoRun in conductor
        // mode while RUNNING — the autopilot steers the train directly
        // toward its computed target (notch/brake + derived _RunMove),
        // bypassing the traction-force simulation.
        const bool autoDriving =
            (state_.gameMode == GameMode::Conductor ||
             state_.gameMode == GameMode::Conductor2 ||
             // The attract/capture A/B boot (DGF_ATTRACT_*) is a Driver-mode
             // run with no input; the original auto-drives the train there.
             // Arm it explicitly via setAutoRunFlg (the conductor default).
             (state_.gameMode == GameMode::Driver && state_.autoRunFlg != 0)) &&
            (state_.gameConditionBk & GameCond::RUNNING) != 0 &&
            state_.autoRunFlg != 0;
        PhysicsOutput physOut{};
        if (autoDriving) {
            // B6: the autopilot's own speed/runMove already landed on the
            // train state; keep physOut's move fields consistent for the
            // dist/runDist plumbing below.
            autorunStep(state_);
            physOut.runMove = state_.train.runMove;
            physOut.speed   = state_.train.speed;
            physOut.runDir  = state_.train.runDir;
            physOut.gsensor = state_.train.gsensor;
            state_.lastPhysicsOutput = physOut;
        } else {
            physOut = physicsStep(state_.train, physIn, state_.speedLimits);
            state_.lastPhysicsOutput = physOut;
            state_.train.speed   = physOut.speed;
            {
                static const bool shadow = [] { const char* e = std::getenv("DGF_SPEED_KMH_SHADOW"); return !(e != nullptr && e[0] == '0'); }();
                if (shadow) {
                    state_.train.speedKmhShadow = physOut.speedKmh;      // ttTrainGo's own km/h result (0x1b9960: Speed is km/h, the position step multiplies by 1/216)
                    state_.train.speedKmhShadowMps = physOut.speed;
                }
            }
            state_.train.runMove = physOut.runMove;
            state_.train.runDir  = physOut.runDir;
            state_.train.gsensor = physOut.gsensor;
            state_.train.preRunMove = physOut.preRunMove;
        }

        // moveMap/RilMoveRoute seam: physics produces the signed distance
        // travelled this frame, then the active area binding advances the
        // route cursor and refreshes its world-space position. Keeping this
        // immediately after physics preserves the native ordering used by
        // event scans, scenery, weather, replay capture, and HUD consumers.
        if (state_.route.binding != nullptr && physOut.runMove != 0.0f) {
            const int preRoute = state_.route.position.routeId;
            const float preDist = state_.route.position.dist;
            // 2026-10-15: the native law — ___run (0x1b5548) sets
            // _CurrentPoint = trainType (+0x70, a per-train constant) around
            // every RilMoveRoute; RilForwordRoute reads the PointPack +4
            // mask bit (CurrentPoint-1 & 0xff) per hop. The clean room's
            // currentPoint historically seeded from kDiagramPointBank (the
            // map-init bank — the ORIG only seeds it there for the
            // non-train walks). DGF_ROUTE_POINT=N overrides for diagnosis.
            int routePoint = state_.route.currentPoint;
            if (const char* rp = std::getenv("DGF_ROUTE_POINT")) {
                static int cached = -1;
                if (cached < 0) cached = std::atoi(rp);
                routePoint = cached;
            }
            const bool moved = state_.route.binding->move(state_.route.position,
                                                          physOut.runMove,
                                                          routePoint);
            // DGF_MOVE_TRACE=1: the first 40 route-walker moves (pre, delta,
            // post) — the run-4.9 jump from r193 to r100 is invisible at the
            // 0.5 s trace cadence.
            if (std::getenv("DGF_MOVE_TRACE")) {
                static int moveDbgN = 0;
                if (moveDbgN < 40) {
                    std::fprintf(stderr,
                                 "[mv%02d] delta=%+.3f r%d d%.2f -> r%d d%.2f "
                                 "%s\n",
                                 moveDbgN, physOut.runMove, preRoute, preDist,
                                 state_.route.position.routeId,
                                 state_.route.position.dist,
                                 moved ? "ok" : "FAIL");
                    ++moveDbgN;
                }
                // Every route change (the first 80): where the walker crosses
                // a route end, e.g. the Osaki start 2336 -> 2265 -> 2493.
                static int routeChgN = 0;
                if (moved && state_.route.position.routeId != preRoute &&
                    routeChgN < 80) {
                    std::fprintf(stderr,
                                 "[routechg] r%d -> r%d d%.2f (runProgress "
                                 "%.1f, point %d)\n",
                                 preRoute, state_.route.position.routeId,
                                 state_.route.position.dist,
                                 state_.runProgress, routePoint);
                    ++routeChgN;
                }
            }
            const bool sampled = moved && state_.route.binding->samplePosition(
                    state_.route.position.routeId,
                    state_.route.position.dist,
                    state_.route.positionXYZ);
            if (!moved || !sampled) {
                if (!state_.route.traversalFailed) {
                    std::printf("[routefail] %s r%d d%.2f -> r%d d%.2f "
                                "runProgress=%.1f runMove=%.3f cp=%d\n",
                                moved ? "samplePosition" : "move",
                                preRoute, preDist,
                                state_.route.position.routeId,
                                state_.route.position.dist,
                                state_.runProgress, physOut.runMove, routePoint);
                    std::fflush(stdout);
                }
                state_.route.traversalFailed = true;
                // 2026-10-01: DON'T clear hasPositionXYZ on failure. The
                // previous behaviour zeroed it, which made the render pass
                // early-out and show a blank/checkerboard frame for every
                // tick the pack swap's route cursor took to re-anchor
                // (the "empty segments" defect — the 3D pass, track
                // ribbon, oki objects AND weather all vanish together).
                // The pin path already forces hasPositionXYZ=true on the
                // same principle ("keep the last-good world point"). Keep
                // the last-good positionXYZ so the render draws from the
                // stale position until the traversal recovers — the
                // geometry snaps back when the sample succeeds.
            } else {
                state_.route.hasPositionXYZ = true;
                // 2026-11-02: the latch must heal. The window-boundary frame
                // (the cursor rail one rail below the active pack's window
                // start — measured Yamanote d06: start=-1 against
                // areaRailStart=11285) fails the sample for exactly the
                // frames before the swap-back commit re-anchors the bank;
                // without the recovery the 2026-10-01 pin kept the LAST-GOOD
                // position but traversalFailed stayed set for the rest of
                // the run and every traversal-gated pass (the 3D world, the
                // track ribbon, the oki objects) stayed dark — the
                // "blank area with nothing" the playtest reported. The next
                // successful sample (the commit lands the same frame, one
                // frame later at worst) resumes everything.
                state_.route.traversalFailed = false;
                // _CurrentPoint stays at its set value here. The native
                // 2026-10-02: the baseVector must follow the train EVERY
                // frame, like the original's GameViewProc
                // (trRilSetBaseVector(&local_120) at 0x1dc358 sets it from
                // the live run position each frame). The port only updated
                // baseVector in the teleport/pin paths, so the camera base
                // stayed at the run-start position for the whole drive —
                // at the later packs (whose track Y differs from the start
                // by metres) the camera eye ended up ~7 m too high, which
                // reads as buildings at eye level ("in the middle of the
                // tracks") and hides the rails from the extreme angle.
                if (state_.route.hasPositionXYZ) {
                    state_.baseVector[0] = state_.route.positionXYZ[0];
                    state_.baseVector[1] = state_.route.positionXYZ[1];
                    state_.baseVector[2] = state_.route.positionXYZ[2];
                }
                // semantics (RilForwordRoute 0x207ecd decompile): _CurrentPoint
                // == 0 walks Alt0 at every hop; != 0 reads the PointPack mask
                // bit (CurrentPoint-1) — bit set -> Alt0, clear -> Alt1. The
                // PERSISTENT setter is the event dispatch for the switch
                // selectors 0xb4..0xb7 (setTrainEventTbl_sub's writes are
                // save/restore pairs around RilGetRoutePosDistForword walks,
                // not the runtime setter; the 65-reference xref sweep found
                // no other persistent writer). The switch-event dispatch is
                // not ported yet, so the cursor stays at its init value —
                // the Alt0 walk drives ~10.3 km of the B loop before the
                // stub dead-end at route 33 (the FULLLOOP audit's t=637+
                // flat window). An earlier experiment advancing the index
                // from the within-route distance selected wrong branches
                // immediately (route 2374 at 192 m) and was reverted.
            }
        }

        // ── _ViewCant (GameViewProc @0x001dc358 lines 379-390, 2026-08-12u) ──
        // The CANT dispatch (ViewType 0/1/2; the cab is 0) does, every frame:
        //     f = trRilGetRouteCantAngle(_RunRoutePos.routeID,
        //                                _RunRoutePos.dist) * (pi/180)
        //     if (_RunDir < 0) f = -(f * 0.5)
        //     _ViewCant = (_ViewCant + _ViewCant * 6.0 + f) * 0.125
        // i.e. a one-pole low pass with weight 7/8 on the old value
        // (tau ~= 7.5 frames).  It lives HERE, in the game tick, and not in
        // the render thread, because it is per-frame state that the replay
        // determinism invariant covers: a render-thread write would make the
        // camera history depend on frame pacing.
        //
        // The full CANT step (the shared CANT02/CANT1 EMA + the
        // per-ViewType WinSetViewXYZ emit + the _addviewcant roll on the
        // VT 0/2 branch) is ported as stepGameViewCant (native_ports.h,
        // GameViewProc 0x1dc5a6-0x1dcdd8). The _ViewType mirror is derived
        // per frame first (the original's GameTask writes it once per
        // frame; the head phase's VT2/3 macro re-resolution overwrites it
        // with VT3 when that phase lands).
        //
        // GameViewInit @0x001dc2ac (Ghidra and Binary Ninja agree; ported as gameViewInitEnsure, called by GameViewProc at the run's first
        // frame) samples trRilGetRouteCantAngle at the start position and SEEDS _ViewCant with it (halved and negated for RunDir < 0),
        // and resets `_addviewcant`'s ril_point / cant_comprange / addviewcant / cnt (not cycle, not comp_addviewcant).
        GameViewProc(state_);

        // 17 (commonMapFunc, BLOCK_B_GAMELOOP.md B1). Game-over / replay-end
        // check: the real gmOverFlg 0->1->2 state machine (BLOCK_H_WINLOSE.md
        // H1) — runs after physics (ttTrainGo, step 12) so speed/runMove are
        // this frame's fresh values, not the previous frame's. Waits for the
        // train to actually stop before switching screens, and routes Replay
        // through the fade-out path (mode 8) instead of the driver game-over
        // screen (mode 6).
        stepGmOverFlg(gmOver_, state_, [this](int m) { setMainMapMode(m); });
        // controlAts (BLOCK_E): the ATS signal records (front trains, the passing of the signals), then the signal window + ack + emergency.
        if (atsRecordsHook() != nullptr) atsRecordsHook()(state_);
        controlAtsStep(state_);
        // [ATC wave 2026-09-10] controlAtc (0x1baa4c, physics.h): the
        // original controlEventFunc frame order is controlAts -> controlAtc
        // (the 0xB ATC overspeed judge + 300-frame cooldown, DenLevelAtc,
        // atcSigBuf lookahead, the atcGrp fallback walk). Runs after the
        // clean-room ATS step so it sees this frame's speed, exactly as the
        // original (ttTrainGo precedes controlEventFunc in the frame).
        // The 0x6d4ce4 navi counter is NOT ticked here: the original ticks it
        // only in the _put_eventtrigger epilogue (naviCounterTick, BN 0x1d4ae6).
        if (atcAnnounceHook() != nullptr) atcAnnounceHook()(state_);
        impl_controlAtc();

        // trStUpdateDist equivalent (binary-faithful, moveMap 0x1ee5b8):
        // DistStop is the distance from the current position to the next
        // stop's route position along the travel direction, recomputed every
        // frame (NOT a monotone decrement — the value derives from
        // route positions each time, so the train can roll back and forth
        // near the stop line without corrupting the measurement). The legacy
        // scalar `distStop -= runMove` path is retained for tests that drive
        // the loop without an itinerary (attract/oracle harnesses); the
        // itinerary-based path takes over when a stop list is present.
        if (!state_.runStopDist.empty()) {
            const int target = state_.itineraryIndex < static_cast<int>(state_.runStopDist.size())
                                   ? state_.itineraryIndex
                                   : static_cast<int>(state_.runStopDist.size()) - 1;
            float stopDist = state_.runStopDist[target] - state_.runProgress;
            // trStUpdateDist (0x2105e4): when the stop has an authored marker
            // the original's DistStop is the ROUTE-GRAPH distance
            // RunDir * SerchDirStop * RilGetRoutePosDistForword(_RunRoutePos,
            // _StopRoutePos) (the HUD's 2054 m at the Osaki departure), not
            // the timetable-chain difference (2052.2). The chain-metre value
            // above stays the fallback for stops without a marker.
            state_.distFromRouteGraph = false;
            if (state_.route.binding != nullptr && !state_.route.traversalFailed &&
                state_.route.position.routeId >= 0 &&
                target < static_cast<int>(state_.runStopRoute.size()) &&
                state_.runStopRoute[target].routeId >= 0) {
                StationRouteTargets& t = state_.stationTargets;
                const int dirI = state_.train.runDir < 0.0f ? -1 : 1;
                if (state_.stationTargetsStop != target) {
                    // trStInitMainStation / the stop advance: a new
                    // _StopRoutePos with _SerchDirStop = _RunDir.
                    t.stop = state_.runStopRoute[target];
                    t.searchDirStop = dirI;
                    state_.stationTargetsStop = target;
                }
                StationRouteTargets probe = t;
                probe.next.routeId = -1;
                probe.stopLimit.routeId = -1;
                StationDistanceState d;
                if (state_.route.binding->updateStationDistances(
                        state_.route.position, probe, dirI, d,
                        liveRoutePoint(state_))) {
                    t.searchDirStop = probe.searchDirStop;
                    stopDist = d.distStop;
                    state_.distFromRouteGraph = true;
                }
            }
            if (diagDistNextOn()) {
                static int diagStopN = 0;
                if ((diagStopN++ % 60) == 0)
                    std::fprintf(stderr,
                        "[distnext] stop f=%d bind=%d traversalFailed=%d posRouteId=%d target=%d "
                        "runStopDist=%zu runStopRoute=%zu stopRouteId=%d routeStop=%d stopDist=%.3f "
                        "chainStop=%.3f\n",
                        diagStopN - 1, state_.route.binding != nullptr ? 1 : 0,
                        state_.route.traversalFailed ? 1 : 0, state_.route.position.routeId, target,
                        state_.runStopDist.size(), state_.runStopRoute.size(),
                        target < static_cast<int>(state_.runStopRoute.size())
                            ? state_.runStopRoute[target].routeId : -99,
                        state_.distFromRouteGraph ? 1 : 0, static_cast<double>(stopDist),
                        static_cast<double>(state_.runStopDist[target] - state_.runProgress));
            }
            state_.train.distStop = stopDist;
            state_.runProgress += std::fabs(physOut.runMove);
        } else {
            state_.train.distStop -= physOut.runMove;  // legacy scalar path
        }
        state_.train.runDist  += std::fabs(physOut.runMove);

                // Active-station cursor + DistNext (trStUpdateDist feed): the
        // binary's _DistNext is the distance to the NEXT AUTHORED station
        // (not just the next stop) and the active station advances at
        // EVERY authored station — mode-1 stops via the arrival chain,
        // mode-0 pass stations via eventPassLine (0x1be958, gated on a
        // selector-2/0x15 event at that position). Chains keyed on pass
        // stations (29 diagrams carry teitsu data there) arm only once the
        // cursor walks them, so the full sequence must drive both.
        // activeStation = CURRENT authored station (seq[0] = departure);
        // the arm key and DistNext target seq[activeStation+1].
        if (!state_.runStationSeqPos.empty()) {
            // Advance past every authored station the train has crossed.
            // Mode-0 pass stations step when the authored pass-line trigger
            // (eventPassLine's selector 2/0x15 gate) sits at that position —
            // binary-faithful. Mode-1 (stop) stations DO NOT step here: the
            // original's stop-target pair (_StationList +0x18/+0x1c, the
            // DistNext feed and the arm key) only re-targets at the leg
            // transition (endMapFunc case 0 -> changeLoadMap ->
            // trStInitMainStation, the walk end). Stepping at the marker
            // crossing flipped _DistNext to the next station while the train
            // was still braking into the stop, and the distance box showed the
            // served station's name with the next station's distance through
            // the whole stop (the ORIG pins the distance: past the marker it
            // reads negative = 行き過ぎ). The stop advance lives in
            // reseatAtServedStop's cursor sync (the leg-start entry).
            while (state_.activeStation + 1 <
                   static_cast<int>(state_.runStationSeqPos.size())) {
                const int cand = state_.activeStation + 1;
                // "Crossed" = the train reached the station's marker: the
                // route-graph DistNext <= 0 where an authored marker exists
                // (so the cursor and the HUD distance agree to the metre),
                // else the chain-metre progress.
                float routeDist = 0.0f;
                const bool crossed = routeGraphDistNext(cand, routeDist)
                    ? (routeDist <= 0.0f)
                    : (state_.runStationSeqPos[cand] <= state_.runProgress);
                if (!crossed) break;
                const int mode =
                    (cand < static_cast<int>(state_.runStationSeqMode.size()))
                        ? state_.runStationSeqMode[cand]
                        : 1;
                if (mode != 0) break;   // stop station: advances at the leg transition
                if (!evtsys::passLineTriggerAt(
                        state_, state_.runStationSeqPos[cand])) {
                    break;   // untriggered pass station: cursor stalls
                }
                if (mode == 0) passStationTime(cand);
                ++state_.activeStation;
                // InitTimeCtl(0) 0x213630 (initMapStationNext, after trStThroughMainStation stepped the station index): the late reference gs+0x318
                // becomes the scheduled time of the next record (PassArv = the passed row's time, which judgePassStationTime just used).
                if (std::getenv("DGF_LIFE_DBG"))   // diagnostic (default off): the pass step of the late reference
                    std::fprintf(stderr, "[sched] pass row %d (key %d): scheduledTime %d -> %d, clock %d\n", cand,
                                 state_.runStationSeqKeys[static_cast<size_t>(cand)], state_.scheduledTime, nextRecordSchedTime(state_.scheduledTime), state_.currentTime);
                state_.scheduledTime = nextRecordSchedTime(state_.scheduledTime);
                // The ORIG's stationStat+8 (0x6ec144) is stepped in the same transition (trStThroughMainStation: data_6ec144 + 1): it is activeStation.
                // The ORIG's pass chain (eventPassLine -> changeStation(1,
                // 0x1e7a04) -> trStThroughMainStation + initMapStationNext +
                // setMapDistInfo) re-targets the HUD distance box RIGHT at
                // the pass moment: setMapDistInfo (0x1e9800) reads the
                // station name from activeStation+1, so the box flips to the
                // passed station's next target immediately. The stop
                // stations keep the d4f83897 law (the box re-targets at the
                // leg transition, not the marker crossing).
                setMapDistInfo();
                // changeStation(1) -> initMapStationNext 0x1e7660 -> setEventFuncTblPos 0x1bb72c: the sound band's setFrontSectionSE 0x1bbe60 and the roof band's
                // setRoofEventPointTop 0x1bb9cc re-prime at the pass (the tunnel flag of a pass behind a 0xb5 entry: coverage census 2026-11-12). DGF_PASS_PRIME=0 opts out.
                evtsys::passStationPrime(&state_);
            }
            const int next = state_.activeStation + 1;
            if (next < static_cast<int>(state_.runStationSeqKeys.size())) {
                state_.activeStationKey = state_.runStationSeqKeys[next];
            }
            // DistNext = signed distance to the next authored station
            // ahead (positive while approaching, negative after crossing).
            if (next < static_cast<int>(state_.runStationSeqPos.size())) {
                // (runStationSeqPos is monotone along the travel direction, also for a reverse run: no direction factor.)
                float distNext =
                    state_.runStationSeqPos[next] - state_.runProgress;
                // trStUpdateDist's _DistNext: the route-graph distance to
                // the next authored station's marker (RunDir * SerchDirNext
                // * RilGetRoutePosDistForword(_RunRoutePos, _NextRoutePos));
                // the chain-metre value above is the fallback. The HUD strip
                // (setMapDistInfo -> setDistInfo(.., &_DistNext)) and the
                // navi strip read this cell.
                float routeDist = 0.0f;
                const bool rgOk = routeGraphDistNext(next, routeDist);
                if (rgOk) distNext = routeDist;
                state_.distNext = distNext;
                if (diagDistNextOn()) {
                    static int diagNextN = 0;
                    if ((diagNextN++ % 60) == 0)
                        std::fprintf(stderr,
                            "[distnext] next f=%d bind=%d posRouteId=%d next=%d activeStation=%d "
                            "seqPos=%zu seqRoute=%zu seqRouteId=%d routeGraphOk=%d routeDist=%.3f "
                            "chainNext=%.3f distNext=%.3f\n",
                            diagNextN - 1, state_.route.binding != nullptr ? 1 : 0,
                            state_.route.position.routeId, next, state_.activeStation,
                            state_.runStationSeqPos.size(), state_.runStationSeqRoute.size(),
                            next < static_cast<int>(state_.runStationSeqRoute.size())
                                ? state_.runStationSeqRoute[next].routeId : -99,
                            rgOk ? 1 : 0, static_cast<double>(routeDist),
                            static_cast<double>(state_.runStationSeqPos[next] - state_.runProgress),
                            static_cast<double>(state_.distNext));
                }
            } else {
                state_.distNext = 0.0f;   // route end: no further stations
            }
        }
        if (diagDistNextOn() && state_.runStationSeqPos.empty()) {
            static int diagEmptyN = 0;
            if ((diagEmptyN++ % 60) == 0)
                std::fprintf(stderr,
                    "[distnext] seqEmpty f=%d bind=%d posRouteId=%d runStopDist=%zu distNext=%.3f\n",
                    diagEmptyN - 1, state_.route.binding != nullptr ? 1 : 0,
                    state_.route.position.routeId, state_.runStopDist.size(),
                    static_cast<double>(state_.distNext));
        }
        // _NextRoutePos (0x6ec184/0x6ec188): the next stop's route
        // position (see the field comment) — must precede setCameraLib
        // (case 4 re-inits overRunPos from it on the first VT4 frame).
        if (!state_.runStopDist.empty()) {
            state_.nextRoutePosRid = state_.route.position.routeId;
            state_.nextRoutePosDist = state_.route.position.dist +
                static_cast<float>(state_.train.runDir) * state_.train.distStop;
        }
        // setCameraLib @0x1de1c4 — every frame for the special views
        // (native ViewType 4/5/6/8), after the station cursor advance
        // (its branches read the station-status index + this frame's
        // DistStop/cant). The pose lands in specialCam*; the scene pass
        // consumes it via sceneCameraPoseFromView. Driving views (0/1)
        // fall through to sceneCameraPose as before.
        if (state_.viewType >= 4) {
            stepSetCameraLib(state_);
        } else if (state_.viewType == 3 && state_.viewTypeNative == 3) {
            // Native ViewType 3 (the exterior view): the staged macro camera's pose (game_view.h outerViewApplyPose).
            outerViewApplyPose(state_);
        } else {
            state_.specialCamActive = false;
        }
        state_.oldViewType = state_.viewType;

        // Tutorial/lecture engine (BLOCK_I_TUTORIAL.md, lecture.h): only active in
        // Lecture mode; no-ops otherwise.
        const float speedKmh = state_.train.speedKmh();
        entryRunStartLect(state_.lecture, state_, state_.gameMode, speedKmh);
        stopTrainLectCheck10m(state_.lecture, state_, state_.gameMode,
                              state_.train.distStop, speedKmh);
        // pcmDone/wordMenuClosed: the sound/menu UI layers don't yet expose live
        // completion signals to this header, so a modal lecture holds until the
        // 50s PCM timeout (WaitingPcm state) rather than closing early on cue.
        procLecture(state_.lecture, state_, /*pcmDone=*/false, /*wordMenuClosed=*/true);

        // The lecture word-menu engine drive (the raw's procWordMenu,
        // 0x224989) moved to the GameTask-tail site above (mainMap() != 0,
        // every mainMap()-active frame — the ORIG drives it there on both
        // dispatch paths); this Run-only block ran it a second time in Run,
        // double-stepping the word-menu state machine against the raw.

        // controlBrakeSquealSe (BLOCK_K_SOUND.md): gate condition is fully
        // resolved by spec; the volume curve/per-train-type scale constants are
        // not (see GameSeEvent's comment).
        if (checkBrakeSquealTrigger(state_.train.gsensor, state_.train.speed,
                                    state_.brakeSquealActiveFrames,
                                    state_.brakeSquealChannelActive)) {
            state_.pendingSeEvents.push_back(GameSeEvent::BrakeSqueal);
        }

        // 14-32. Scoring, station arrival, game-over, route completion
        // Over-speed scoring (Category 2): judge every frame when speed exceeds limit
        // The original's controlSpeedLimit (0x1be2f2) computes
        // `excess = getSpeed() - limitTable[idx]` and BRANCHES AWAY when
        // `excess < 1.0f` — judgeOverSpeed is not called at all inside the
        // 1 km/h tolerance.  The clean room used to call it for any excess > 0
        // and then force the cooldown counter back to 0 on every under-limit
        // frame; together those two made cruising ON a posted limit cost -10
        // life per crossing (a driven Yamanote run died at 193 m).  Neither
        // reset exists in the original: the counter is only cleared when the
        // active limit changes (initJudgeOverSpeed).
        if (state_.train.comLim != state_.prevComLim) {
            state_.prevComLim = state_.train.comLim;
            resetOverSpeedCooldown(state_.overSpdCnt);
        }
        // The ATC counter (state_.atcOverSpdCnt == nativeGameSession()->atcOverSpdCnt) belongs to the native controlAtc port
        // (physics.h impl_controlAtc -> judgeAtcOverSpeed 0x1c682c; initJudgeAtcOverSpeed from setAtcLimit). The clean-room
        // per-frame ATC judge that used to sit here has no counterpart in the original (decompiled, Ghidra+BN: judgeAtcOverSpeed
        // has exactly two call sites, both in controlAtc 0x1baa4c, behind the atcHit latch and the speed - limit >= 1.0 km/h test).
        // It shared the native counter, which the native per-frame tick used to zero, so it deducted -10 life EVERY overspeed
        // frame once DGF_EVENT_PRIME made train.comAtc non-zero (game over ~0.15 s after the train passed the ATC limit).
        state_.prevComAtc = state_.train.comAtc;
        // The ORIG's controlSpeedLimit (0x1be2f2) judges against the
        // limSpeed TABLE indexed by the speedLimit state (the sign
        // selector 0x35..0x4D -> setSpeedLimit(sel-0x35)), NOT against
        // comLim (the cruise target = the announced-next-inclusive =
        // LOWER than the current posted limit -> the false overspeed
        // deductions when cruising at the current posted limit). The
        // table = the ORIG's limSpeed @ 0x425380 (27 floats, the selector
        // 0x35..0x4D -> 5..125 km/h, the 25 = the 25, the 26 = the 0).
        const unsigned limIdx = static_cast<unsigned>(state_.speedLimit);
        if (limIdx < 0x1a && state_.gameMode != GameMode::Conductor) {
            const float posted = kLimSpeedTable[limIdx];
            if (speedKmh - posted >= 1.0f) {
                float excess = speedKmh - posted;
                int profile = judgeProfile(state_.diaStatus20);   // the Enjoy flag picks the judgeTbl row
                if (std::getenv("DGF_LIFE_DBG"))
                    std::fprintf(stderr, "[ospd] posted=%.1f idx=%u comLim=%.1f limAts=%.1f excess=%.2f\n",
                                 static_cast<double>(posted), limIdx,
                                 static_cast<double>(state_.train.comLim),
                                 static_cast<double>(state_.speedLimits.limAts),
                                 static_cast<double>(excess));
                judgeOverSpeed(state_.score, excess, static_cast<int>(state_.gameMode),
                              profile, state_.overSpdCnt, overSpeedCooldown(profile));   // judgeTbl +0x170: 300 (Normal) / 600 (Enjoy)
            }
        }

        // ATC over-speed (Category 0xB): judged only by controlAtc (impl_controlAtc, called above); see the note at prevComAtc.

        // judgeGameManner + judgeGSensor (Categories 3, 6, 7, 8, 10):
        // per-frame state machine recovered from the binary (0x1c69ac/0x1c5eec).
        // Runs while actively running — the binary gates on gameMode != conductor
        // && none of JOIN_GAME|GAME_OVER|DOORS|PAUSE (0x1302); the clean-room
        // approximates the non-active-mode mask via mainMapMode == Run.
        if (state_.mainMapMode == MainMapMode::Run &&
            state_.gameMode != GameMode::Conductor && state_.gameMode != GameMode::Conductor2) {
            const int profile = judgeProfile(state_.diaStatus20);
            judgeGameMannerFrame(state_.score,
                                 state_.notch, state_.brake,
                                 state_.train.speed, state_.train.distStop,
                                 state_.train.gsensor,
                                 state_.gameCondition,
                                 static_cast<int>(state_.gameMode), profile,
                                 state_.manner);
        }

        // procSReplay (0x1ec914, record branch): after ttTrainGo and moveMap of this frame, before GameViewProc / commonMapFunc (GameTask 0x1e718c order). The last Run frame
        // (the judged one) is the newest slot: the walk's frames (mainMapMode ShortReplay) take the early return above and never record.
        if (state_.mainMapMode == MainMapMode::Run && knobDefaultOn("DGF_REPLAY_RING")) recordReplaySlot();

        // Station arrival = eventStopLine (0x1be6cc, Ghidra and Binary Ninja agree). It runs from trEvCheckEventI (0x1c1fb4,
        // commonMapFunc) AFTER ttTrainGo and moveMap of the same frame, unless GameCondition & 0x1400 (REPLAY | JOIN_GAME), and
        // judges the stop on exactly this condition:
        //     _RunMove == 0.0 && (GameCondition & 1) && judgeStopLine(DistStop) == 1
        // _RunMove is 0.0 only when ttTrainGo's speed step has floored Speed to exactly 0 (the brake term overshoots zero: B1 at
        // 1 km/h/s ends ... 0.0114 -> 0.0 km/h on the original, local/research/stop_judgement_2026-10-20.md); a creeping train is
        // never judged, whatever its distance to the line. judgeStopLine returns 0 for a stop outside the tier's outer window (the
        // train stands, RUNNING stays set, nothing happens) and while GameCondition & 0x200 (game over). The clean room used
        // `speed < 1.0f` (TrainState::speed is m/s: 3.6 km/h) inside a fixed 5 m window, so a train still rolling at up to 3.6 km/h
        // jumped to the station-stop summary. There is no latch other than the RUNNING bit: the judged frame clears it and sets
        // bit 8 (0x100), the next frame's GameTask enters the station-result mode.
        // Itinerary runs (playable slice) serve stop after stop; the final stop hands control to the route-complete screen. The
        // legacy single-arrival transition is retained for harnesses without an itinerary.
        const int profile = judgeProfile(state_.diaStatus20);
        // DGF_SWEEP_LATE=L1,L2,... (clock regression sweep 2026-11-10, audit tooling, default off): the clock of the k-th stop of the run (k counts the stops
        // reached, cycling through the list) is set to the stop's scheduled time + Lk seconds (timecnt 0) the first frame the train stands at it, before
        // the judge reads it, so a leg start is exercised with an early (Lk < 0), on-time (0..threshold) or late arrival by value; "x" leaves the clock.
        {
            static const std::vector<int> sweepLate = [] {
                std::vector<int> v;
                if (const char* e = std::getenv("DGF_SWEEP_LATE")) {
                    for (const char* p = e; *p;) {
                        v.push_back(*p == 'x' ? 0x7fffffff : std::atoi(p));
                        const char* c = std::strchr(p, ',');
                        if (!c) break;
                        p = c + 1;
                    }
                }
                return v;
            }();
            if (!sweepLate.empty() && state_.mainMapMode == MainMapMode::Run && sweepLateAt_ != state_.itineraryIndex &&
                state_.train.distStop < 30.0f && state_.train.distStop > -30.0f && (state_.gameCondition & GameCond::RUNNING) != 0 &&
                (state_.gameCondition & (GameCond::REPLAY | GameCond::JOIN_GAME)) == 0 && state_.train.runMove == 0.0f) {
                sweepLateAt_ = state_.itineraryIndex;
                const int L = sweepLate[static_cast<size_t>(sweepLateN_++) % sweepLate.size()];
                std::fprintf(stderr, "[sweep] stop %d (itinerary %d): clock %d, sched %d, late %+d -> %s\n", sweepLateN_ - 1, state_.itineraryIndex, state_.currentTime,
                             state_.scheduledTime, state_.currentTime - state_.scheduledTime, L == 0x7fffffff ? "unchanged" : "set");
                if (L != 0x7fffffff) {
                    state_.currentTime = state_.scheduledTime + L;
                    state_.timecnt = 0;
                }
            }
        }
        if (stopInject().on && !stopInject().preDone && state_.mainMapMode == MainMapMode::Run &&   // the approach emulation (stop_inject.h arm_m / life_pre / react): per Run frame
            state_.train.distStop < 400.0f && state_.train.distStop > -30.0f && (state_.gameCondition & (GameCond::REPLAY | GameCond::JOIN_GAME)) == 0) {
            StopInject& si = stopInject();
            if (!si.armed && state_.train.distStop < si.armM) {
                si.armed = true;
                si.armFrames = 0;
                if (si.lifePre >= 0) state_.score.life = si.lifePre;
                std::fprintf(stderr, "[stopinject] approach armed: distStop %.3f speed %.3f life %d\n", static_cast<double>(state_.train.distStop), static_cast<double>(state_.train.speedKmh()), state_.score.life);
            }
            if (si.armed) {
                if (si.reactSeq >= 0 && !si.reactDone && si.approachFrames > 0 && si.armFrames >= si.approachFrames - si.reactBefore) {
                    si.reactDone = true;
                    if (p_inReactionHook) p_inReactionHook(si.reactSeq);
                    std::fprintf(stderr, "[stopinject] inReaction(%d) %d frames before the judge (arm + %d)\n", si.reactSeq, si.reactBefore, si.armFrames);
                }
                ++si.armFrames;
            }
        }
        if (stopInject().on && !stopInject().preDone && state_.mainMapMode == MainMapMode::Run &&   // (the run's FIRST judge: preDone latches)
            state_.train.distStop < 30.0f && state_.train.distStop > -30.0f &&   // (not the standstill at the run's start: DistStop is the whole leg there)
            (state_.gameCondition & GameCond::RUNNING) != 0 && (state_.gameCondition & (GameCond::REPLAY | GameCond::JOIN_GAME)) == 0 &&
            state_.train.runMove == 0.0f)
            stopInjectPre();
        if (state_.mainMapMode == MainMapMode::Run &&
            (state_.gameCondition & GameCond::RUNNING) != 0 &&
            (state_.gameCondition & (GameCond::REPLAY | GameCond::JOIN_GAME)) == 0 &&
            state_.train.runMove == 0.0f &&
            judgeStopLine(state_.score, state_.train.distStop, static_cast<int>(state_.gameMode), profile,
                          state_.diaDiffTier, state_.gameCondition) == 1) {
            state_.arrivalJudged = true;  // host latch: this stop was judged; the ORIG's flag stays set through later legs (endMapFunc case 2)
            // The exact stop's star burst. judgeStopLine (0x1c61da..0x1c61ee) does outKiraStar(0); outKiraStar(1); inKiraStar(0, 5, 0x5a);
            // inKiraStar(1, 5, 0x5a); PcmPlay(0x8a4): two pools of 24 additive stars, kind 5 (random pastel), 90 frames. The port's own exact-stop
            // flash (score.kiraStarFlash, drawn by the legacy HUD) stays the default until the burst is compared with a capture of the original:
            // DGF_KIRA_EXACT=1 (default off) plays the real burst instead and silences the flash.
            if (state_.score.kiraStarFlash == 30) {
                static const bool kiraExact = [] { const char* v = std::getenv("DGF_KIRA_EXACT"); return v != nullptr && v[0] == '1'; }();
                if (kiraExact) {
                    state_.score.kiraStarFlash = 0;
                    outKiraStar(0);
                    outKiraStar(1);
                    inKiraStar(0, 5, 0x5a);
                    inKiraStar(1, 5, 0x5a);
                }
            }
            const float stopDist = state_.train.distStop;  // negative = overshoot
            // setStopLine (0x1c40e8, eventStopLine right after judgeStopLine): gradestg.dist_stop_cm = (int)(DistStop * -100.0f)
            // (`vcvt.s32.f32` at 0x1c40f8 truncates; Binary Ninja's roundf is a lifter artifact) - the grade stage's stop-position readout.
            state_.gradeStgDistStopCm = static_cast<int>(stopDist * -100.0f);
            // eventStopLine 0x1be6cc: judgeArriveTime(diff) (its announcement; diff = Time[0] - Time[1], and for the global diagram 0x1e
            // (0x41 - Time[1]) + Time[0]), judgeGSensor(-2), then stopNoiseSe() (the horn is muted, the brake squeal and the ATS tone released).
            if (p_gameSoundHook) {
                const int arriveDiff = (state_.diagramIndex == 0x1e) ? (0x41 - state_.scheduledTime) + state_.currentTime
                                                                     : state_.currentTime - state_.scheduledTime;
                p_gameSoundHook(GsArriveTime, arriveDiff);
                p_gameSoundHook(GsStopNoise, 0);
            }
            if (arrivalDiagOn()) {   // DGF_ARRIVE_DBG=1 (diagnostic, default off): the judged frame, to compare with the original's probe
                std::fprintf(stderr,
                             "[arrive] f=%d speed=%.6f km/h runMove=%.6f distStop=%.3f runDist=%.3f gc=%#x bk=%#x mode=%d life=%d\n",
                             state_.currentTime * 60 + state_.timecnt, static_cast<double>(state_.train.speedKmh()),
                             static_cast<double>(state_.train.runMove), static_cast<double>(stopDist),
                             static_cast<double>(state_.train.runDist), static_cast<unsigned>(state_.gameCondition),
                             static_cast<unsigned>(state_.gameConditionBk), static_cast<int>(state_.mainMapMode), state_.score.life);
            }
            // judgeArriveTime (BLOCK_F/BLOCK_G cross-ref): persist THIS stop's
            // grade byte (0-3) into the save record the moment it is judged —
            // the same diagram*0x4c + playerData + 0xc + station_index byte
            // setClearData reads back at route end. Only real driving/
            // conductor runs (tutorial/replay skip, BLOCK_G G4a 1).
            if (state_.gameMode != GameMode::Lecture &&
                state_.gameMode != GameMode::Replay &&
                state_.diagramIndex >= 0 && state_.diagramIndex < 78 &&
                state_.stationIndex + state_.legStopOffset >= 0 && state_.stationIndex + state_.legStopOffset < 36) {
                const int arrivalBonus = judgeArriveTimeBonusType(
                    profile, state_.diaDiffTier,
                    state_.currentTime - state_.scheduledTime,
                    state_.score.penaltyAccum[static_cast<int>(PenaltyCat::StopLine)] != 0);
                state_.save.diagrams[state_.diagramIndex]
                    .station_grade[state_.stationIndex + state_.legStopOffset] = static_cast<uint8_t>(
                        judgeArriveStationGrade(state_.score.stopBonusType,
                                                arrivalBonus,
                                                state_.score.stopOverrun));
            }
            // BLOCK_F rows 5-9: AWARD the arrival-timing bonus of judgeArriveTime (0x1c6260; eventStopLine 0x1be6cc calls it unconditionally for
            // the judged stop, decompile: no door-side or pass branch). -1 (band missed or a stop-line penalty disqualified the stop) pays nothing.
            // The station-pass timing (judgePassStationTime, types 0xa-0xc) belongs to the pass-through event path (passStationTime), not here.
            // Until 2026-11-12 a stop whose schedule doorSide was 0 (the RIGHT door switch, StationScheduleData +0x24: 0 or 1) was taken for a
            // pass-through and paid the pass bonus (type 0xa, 20 pts) instead of the arrival bonus (original capture, Chuo diagram 13 first stop,
            // 5 s late: +120 = type 7 value 60 at chain 2); DGF_STOP_PASSTHRU_BONUS=1 restores that (opt-out until the gate has passed).
            const int timeError = state_.currentTime - state_.scheduledTime;
            static const bool oldPassThru = std::getenv("DGF_STOP_PASSTHRU_BONUS") != nullptr;
            const bool passThru =
                oldPassThru && state_.itineraryIndex >= 0 &&
                state_.itineraryIndex <
                    static_cast<int>(state_.runDoorSides.size()) &&
                state_.runDoorSides[state_.itineraryIndex] == 0;
            const int timingBonus = passThru
                ? judgePassStationTimeBonusType(profile, timeError)
                : judgeArriveTimeBonusType(
                      profile, state_.diaDiffTier, timeError,
                      state_.score.penaltyAccum[static_cast<int>(PenaltyCat::StopLine)] != 0);
            if (timingBonus >= 5) {
                setBonusScore(state_.score, timingBonus, profile);
            }
            // Smooth-ride bonus (BLOCK_F 0x26, judgeGSensor(-2)): a clean-leg arrival — the G-sensor disqualify flag never raised this
            // leg — pays 10 pts; the flag re-arms here. eventStopLine calls judgeArriveTime first, then judgeGSensor(-2).
            maybeAwardSmoothRide(state_.score, state_.manner.gsensorFlg,
                                 profile);
            // Conductor modes (2/3, autorun): the stop-line judge bypassed
            // (mode 2 returns 1, BLOCK_H H3). The stop's conductor window
            // (door operation + station quiz, ConductDoorFunc 0x1e5f5c) is
            // seeded in the ConductDoor mode entry (main.cpp) — the ORIG
            // seeds it there too (ConductDoorFunc(-1) reads the schedule
            // row and score_status+0xC0 at the mode switch, not at the
            // stop-line judge).
            state_.pendingSeEvents.push_back(GameSeEvent::ArrivalChime);

            if (!state_.runStopDist.empty()) {
                // Itinerary-driven run: advance to the next stop.
                state_.itineraryIndex++;
                state_.stationIndex++;
                // Replay VCR: stamp the recorded frame at this stop so a
                // station-range playback can seek to it (entryReplay mode 3).
                if (state_.replay.recording &&
                    state_.stationIndex >= 0 &&
                    state_.stationIndex < ReplayRun::kMaxStations) {
                    state_.replay.arrivalFrames[state_.stationIndex] =
                        state_.replay.frameCount;
                }
                    replaySealGroup(state_.replay, state_.stationIndex);
                // Schedule clock: the next stop's scheduled arrival becomes the late-time reference (judgeLateTime compares the game clock
                // against it once per simulated second) - NOT here: eventStopLine never writes gs+0x318, InitTimeCtl advances it at the end of
                // the next leg's start (initTimeCtlLegStart), so the HUD's "Arr." row keeps the served stop's time through the walk.
                if (std::getenv("DGF_LIFE_DBG")) {   // diagnostic (default off): the schedule clock at every stop (scheduledTime = the NEXT stop's, as before)
                    const int nextSched = state_.itineraryIndex < static_cast<int>(state_.runStopTimes.size())
                                              ? state_.runStopTimes[static_cast<size_t>(state_.itineraryIndex)] : state_.scheduledTime;
                    std::fprintf(stderr, "[sched] stop reached: itineraryIndex now %d stationIndex %d scheduledTime=%d currentTime=%d times:", state_.itineraryIndex,
                                 state_.stationIndex, nextSched, state_.currentTime);
                    for (size_t q = 0; q < state_.runStopTimes.size() && q < 8; ++q) std::fprintf(stderr, " %d", state_.runStopTimes[q]);
                    std::fprintf(stderr, "\n");
                }
                if (state_.itineraryIndex >= static_cast<int>(state_.runStopDist.size())) {
                    // Route end: replay finalized, then the completion chain
                    // (BLOCK_G G4a 1 + BLOCK_F mode 7). Only a REAL driving
                    // or conductor run with life >= 1 persists: a life-0
                    // finish clears the continue bit (score check) and the
                    // player must restart the map — route_complete, the
                    // clear_rank and any unlocks stay untouched and the run
                    // layer's GameOver watcher takes the result screen.
                    replayStopRecording(state_.replay);
                    const bool realRun =
                        state_.gameMode != GameMode::Lecture &&
                        state_.gameMode != GameMode::Replay;
                    if (realRun && state_.score.life >= 1 &&
                        state_.diagramIndex >= 0 &&
                        state_.diagramIndex < 78) {
                        if (state_.routeIndex < 0) {
                            // Full route (no segment selected): weakest-link
                            // rank + unlock chain + ending-movie permit.
                            setClearDataTracked(state_);
                            grantEndingMoviePermit(state_.save);
                        } else {
                            setRouteRunDone(state_.save, state_.diagramIndex,
                                            state_.routeIndex,
                                            state_.routeMaxSelector);
                        }
                        state_.menuFlow.saveWritten = true;
                        state_.menuFlow.finalStopsServed = state_.stationIndex;
                    }
                }
                // Every stop clears RUNNING (and sets bit 8, the station-result bit): the top-of-frame station-stop
                // transition then re-enters the departure sequence for the
                // intermediate legs (Start mode) or ends the run (itinerary
                // exhausted → ShortReplay).
                stationStopJudged();
                // Taikou chain latch (BLOCK_G commonMapFunc step 17): the
                // per-station pass/join state of the current diagram.
                // (2026-10-02) moved to the per-frame path below — the
                // stop-transition-only refresh missed every pass-through
                // station (the pass stations are mode-0 passes, not stops).
            } else {
                // Legacy scalar path (no itinerary): original stop transition.
                replayStopRecording(state_.replay);
                stationStopJudged();
                state_.stationIndex++;
                // Completion chain (BLOCK_G G4a, BLOCK_F mode 7): only a real
                // run with life >= 1 persists — the fail path leaves the
                // record untouched and the run layer's GameOver watcher takes
                // the result screen.
                const bool realRun =
                    state_.gameMode != GameMode::Lecture &&
                    state_.gameMode != GameMode::Replay;
                if (realRun && state_.score.life >= 1 &&
                    state_.diagramIndex >= 0 && state_.diagramIndex < 78) {
                    if (state_.routeIndex < 0) {
                        setClearDataTracked(state_);
                        grantEndingMoviePermit(state_.save);
                    } else {
                        setRouteRunDone(state_.save, state_.diagramIndex,
                                        state_.routeIndex,
                                        state_.routeMaxSelector);
                    }
                }
            }
            if (stopInject().on && stopInject().preDone && !stopInject().postDone) stopInjectPost();
        }

        // Overrun protection (BLOCK_H eventStopLine): a train that blows
        // past the stop line keeps rolling — ≥ 50 m over → the ATC/ATS stop
        // (authority cut, overRunAtsFlg); the −30..−50 m band arms the
        // overrun reaction once; inside −30 m the reaction re-arms.
        if (state_.mainMapMode == MainMapMode::Run &&
            state_.train.distStop < 0.0f) {
            if (state_.train.distStop <= -50.0f) {
                // once per overrun: eventStopLine 0x1be6cc tests the static overRunAtsFlg before setAtsStop / setAtcStop (the ATC stop plays a sound)
                if (!state_.overRunAtsFlg) {
                    // eventStopLine 0x1be6cc (Ghidra): `if (*getDiaStatus() == 0) setAtcStop(); else setAtsStop();` - getDiaStatus()[0] is the LINE band (the row of the ATS limit table DAT_00425294,
                    // event_system.h atsAspectLimit: 0 = the ATC-only Yamanote, 1 Chuo, 2 Osaka, 3 Tokaido). `signalSystem` was never written (always 0), so every line took the ATC stop (ATC_FORCE: the
                    // brake forced); the original's Osaka, Chuo and Tokaido stop-line overruns (DistStop -50.06 m) show the ATS words atstmp 4, atshit 2, atsfrm 300 and the lever untouched
                    // (local/research/natural_drive_census_2026-11-12.md). DGF_ATS_LINEBAND=0 opts out.
                    static const bool lineBand = knobDefaultOn("DGF_ATS_LINEBAND");
                    const int line = diagramLineId(state_.diagramIndex);
                    const bool atcLine = lineBand ? !(line >= 1 && line < 4) : (state_.signalSystem == 0);
                    if (atcLine) setAtcStop();
                    else {
                        setAtsStop();
                        // the original's frame runs eventStopLine BEFORE controlAts: its timeline shows atshit 2 / atsfrm 300 / life -10 on the very row where DistStop first reads < -50
                        // (Osaka L 14219; the port's controlAtsStep ran earlier in the frame and answered one frame late)
                        if (knobDefaultOn("DGF_ATS_STOP_NOW")) controlAtsStep(state_);
                    }
                }
                state_.overRunAtsFlg = 1;
            } else {
                state_.overRunAtsFlg = 0;   // DistStop > -50 m re-arms it (0x1be6cc)
                if (state_.train.distStop > -30.0f) {
                    state_.overRunReactionFlg = 0;
                } else if (state_.overRunReactionFlg == 0 &&
                           (state_.gameCondition & 0x204) == 0) {
                    // inReaction(2) — overrun reaction (HUD hook)
                    state_.overRunReactionFlg = 1;
                }
            }
        } else {
            state_.overRunAtsFlg = 0;   // DistStop > -50 m (0x1be6cc)
        }

        // LectDispCheck (item 2: resolved from disassembly at 0x1c73c8)
        // Compares distance-to-next-station against threshold constants.
        // Only active in Lecture mode; no-ops otherwise.
        if (state_.gameMode == GameMode::Lecture && state_.mainMapMode == MainMapMode::Run) {
            float distNext = state_.train.distStop;  // DistNext (distance to next station)
            float speedStandard = kSpeedStandardLect[0];  // per-diagram speed standard
            // Cycle through lecture hint IDs: 0x53, 0x58, 0x5a, 0x1f, 0x1c, 0x5e, 0x57, 0x61
            static const int hintIds[] = {0x53, 0x58, 0x5a, 0x1f, 0x1c, 0x5e, 0x57, 0x61};
            for (int hintId : hintIds) {
                if (!state_.lectDispFlg.shown(hintId)) {
                    if (lectDispCheck(distNext, state_.train.speedKmh(), speedStandard,   // km/h (getSpeed)
                                       hintId, state_.lectDispFlg,
                                       static_cast<int>(state_.gameMode))) {
                        // Hint was shown — could trigger SE announcement here
                    }
                }
            }
        }
        // 34. TimeCtl (0x2138b0): see timeCtlStep().
        timeCtlStep();

        // Penalty SE edge detect: any penaltyAccum change (overspeed, late
        // time, door, …) queues one Penalty event per violation.
        int penaltySum = 0;
        for (int v : state_.score.penaltyAccum) penaltySum += v;
        if (penaltySum != state_.prevPenaltySum) {
            state_.pendingSeEvents.push_back(GameSeEvent::Penalty);
            state_.prevPenaltySum = penaltySum;
        }
        hudFeedsStep(state_);   // HUD input cells (km/h speed, Dnoch/Dbrake, stop strip mode)
        state_.sysCount++;
    }

private:
    // TimeCtl (0x2137ec), called from commonMapFunc (0x1e777c). The original's GameTask runs the full active frame
    // (commonMapFunc included) whenever mainMap() returns nonzero, and startMapFunc (0x1e9968) returns 1 in every
    // state, so the game clock also runs through the station-start sequence (the DoorClose wait for
    // SaveStartNowTime). Called from the Run frame (step 34) and from the Start mode (see the Start gate).
    void timeCtlStep() {
        // recovered 2026-08-07: per-frame timecnt;
        // every 60th frame advances currentTime by 1s and calls judgeLateTime
        // (a late-time charge at the tier's onset second and every lateRepeat seconds after it, scoring.h). Freezes while
        // PAUSE|REPLAY (GameCondition & 0x402), the just-time item freeze
        // (STOP: funcItemJustTime halts the game clock), or TimeCtlMode==1.
        // TimeCtlMode == 1 (StopTimeCtl 0x213941, called by gmOverInit 0x1e6bbc) freezes it too (TimeCtl 0x2137ec).
        if ((state_.gameCondition & 0x402) == 0 && state_.itemJustTime == 0 && state_.timeCtlMode != 1) {  // itemJustTime != 0 <=> funcItemJustTime's StopTimeCtl is in force (TimeCtlMode 1 as well)
            state_.timecnt++;
            if (state_.timecnt == 60) {
                state_.timecnt = 0;
                state_.currentTime++;
                if (state_.mainMapMode == MainMapMode::Run) {
                    const int profile = judgeProfile(state_.diaStatus20);
                    judgeLateTime(state_.score, state_.currentTime - state_.scheduledTime,
                                  static_cast<int>(state_.gameMode), profile, state_.diaDiffTier);   // judgeTbl row = Enjoy flag, tier = dia_status+0x14
                }
            }
            // NowHour/NowMin/NowSec derived clock (display-only, recovered
            // from TimeCtl; hour is 24-hr, MINUTES/SECONDS as-is)
            state_.nowHour = state_.currentTime / 3600;
            if (24 < state_.nowHour) state_.nowHour -= 24;
            // Diatime dual-clock feed. The ORIGINAL binds
            // setDiatimeInfo(*(gs+0x318) BY VALUE = the scheduled arrival
            // time of the next stop, &gs[0x314] = the live game clock)
            // (initGameSp 0x1d1898, InitTimeCtl 0x213630, TimeCtl
            // 0x2137ec): the top "Arr." row shows the scheduled value, the
            // bottom "Now" row shows the live clock and is the row tinted
            // by getJudgeTimeColor(now - sched) (__update_drawtime
            // 0x1cdb48). The previous call had the two arguments swapped.
            setDiatimeInfo(state_.scheduledTime, &state_.currentTime);
            state_.nowMin = (state_.currentTime % 3600) / 60;
            state_.nowSec = state_.currentTime % 60;
            // TimeCtl 0x2137ec: if PassNow != 0 and ++PassCnt > 299: PassArv = 0, PassNow = 0, PassCnt = 0 and setDiatimeInfo(gs+0x318, &clock).
            if (state_.passNow != 0 && ++state_.passCnt > 299) {
                state_.passArv = 0;
                state_.passNow = 0;
                state_.passCnt = 0;
            }
        }
    }

    // trStUpdateDist's _DistNext for the authored station `idx` through the
    // route graph (AreaRouteBinding::updateStationDistances, the port of
    // 0x2105e4 / RilGetRoutePosDistForword 0x209104). The persistent
    // _SerchDirNext lives in stationTargets. False = no marker / no route
    // data for that station (the caller keeps the chain-metre value).
    bool routeGraphDistNext(int idx, float& out) {
        if (state_.route.binding == nullptr || state_.route.traversalFailed ||
            state_.route.position.routeId < 0 || idx < 0 ||
            idx >= static_cast<int>(state_.runStationSeqRoute.size()) ||
            state_.runStationSeqRoute[idx].routeId < 0) {
            return false;
        }
        StationRouteTargets& t = state_.stationTargets;
        const int dirI = state_.train.runDir < 0.0f ? -1 : 1;
        if (state_.stationTargetsNext != idx) {
            t.next = state_.runStationSeqRoute[idx];
            t.searchDirNext = dirI;
            state_.stationTargetsNext = idx;
        }
        StationRouteTargets probe = t;
        probe.stop.routeId = -1;
        probe.stopLimit.routeId = -1;
        StationDistanceState d;
        if (!state_.route.binding->updateStationDistances(
                state_.route.position, probe, dirI, d,
                liveRoutePoint(state_))) {
            return false;
        }
        t.searchDirNext = probe.searchDirNext;
        out = d.distNext;
        return true;
    }

    GameState& state_;
    int sweepLateAt_ = -1, sweepLateN_ = 0;   // DGF_SWEEP_LATE: the itinerary index it last fired at, the stops counted
    MainFuncEntry modes_[12] = {};
    GameOverState gmOver_;
};

}  // namespace dgf
