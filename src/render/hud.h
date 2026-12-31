// hud.h — HUD rendering state and layout (speedometer, conductor, grade, station, menu text).
// Spec: BLOCK_B_GAMELOOP.md (procGameSp, procDispConductor, procGradeStg, DispStationInt, procWordMenu).
// This module computes the HUD state values that the renderer draws.
// The actual GL drawing is in gl_renderer.h; this module provides the data.

#pragma once
#include "../gamelogic/core_types.h"
#include "../gamelogic/game_loop.h"
#include "../gamelogic/teitsu_data.h"
#include "../gamelogic/physics.h"
#include "../gamelogic/scoring.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <vector>

namespace dgf {

// ── HUD state (computed each frame from GameState) ──
struct HudState {
    // Speedometer (procGameSp)
    float speed = 0.0f;           // current speed in km/h
    int   notch = 0;              // current notch (0=N, 1-5=P1-P5)
    int   brake = 0;              // current brake (0=release, 1-8=B1-B8, 9=EB)
    float speedLimit = 0.0f;      // current speed limit (comLim)
    float atcLimit = 0.0f;        // ATC speed limit (comAtc)
    bool  overSpeed = false;       // speed > speedLimit
    float gSensor = 0.0f;         // G-sensor value
    float distToStop = 0.0f;      // distance to next station (m)
    float runDistance = 0.0f;      // total run distance (m)

    // Score (procGameSp)
    int   life = 100;             // life points (starts at 100, deducts)
    int   totalBonus = 0;         // accumulated bonus
    int   penaltyCount = 0;       // penalty accumulator count
    int   chainCount = 0;         // chain count (resets on penalty)
    int   maxChain = 0;            // max chain
    int   stopGrade = 0;           // stop position grade (0=none, 1=bonus, 2=penalty)

    // Conductor display (procDispConductor)
    bool  conductorActive = false;  // conductor display active
    int   conductorMode = 0;       // 0=normal, 1=conductor, 2=conductor2

    // Grade/stage display (procGradeStg)
    int   currentGrade = 0;        // current grade/stage
    int   targetGrade = 0;         // target grade/stage

    // Station interior display (DispStationInt)
    int   stationIndex = 0;        // current station index
    int   nextStationIndex = 0;    // next station index
    bool  stationIntActive = false; // station interior display active

    // Word menu (procWordMenu)
    bool  wordMenuActive = false;   // word menu active
    int   wordMenuSelection = 0;    // current selection

    // Sprite systems (procSprMove/Attach/Shade)
    bool  spritesActive = false;    // sprite systems active
};

// ── Compute HUD state from game state ──
inline HudState computeHud(const GameState& state, const ScoreStatus& score) {
    HudState hud;
    hud.speed = state.train.speedKmh();
    hud.notch = state.notch;
    hud.brake = state.brake;
    hud.speedLimit = state.train.comLim;
    hud.atcLimit = state.train.comAtc;
    hud.overSpeed = (hud.speed > state.train.comLim && state.train.comLim > 0.0f);
    hud.gSensor = state.train.gsensor;
    hud.distToStop = state.train.distStop;
    hud.runDistance = state.train.runDist;

    hud.life = score.life;
    hud.totalBonus = score.totalBonus;
    hud.penaltyCount = 0;  // penaltyAccum has no count field; computed elsewhere
    hud.chainCount = score.chainCount;
    hud.maxChain = score.maxChain;
    hud.stopGrade = score.stopGrade;

    hud.conductorActive = (state.gameMode == GameMode::Conductor ||
                           state.gameMode == GameMode::Conductor2);
    hud.conductorMode = static_cast<int>(state.gameMode);

    hud.stationIndex = state.stationIndex;
    hud.stationIntActive = (state.mainMapMode == MainMapMode::Run);

    return hud;
}

// ── HUD text formatting (for the renderer to draw) ──
struct HudText {
    char speedText[16];      // "  65.3 km/h"
    char notchText[8];       // "P4" or "N" or "B3"
    char brakeText[8];       // "B4" or "EB" or "OFF"
    char lifeText[8];        // "100/100"
    char scoreText[16];      // "BONUS 12345"
    char distText[16];       // " 1234.5 m"
    char chainText[8];       // "x12"
    char gradeText[8];       // "A" or "B" etc.
};

inline void formatHudText(const HudState& hud, HudText& text) {
    // Speed: "  65.3 km/h"
    std::snprintf(text.speedText, sizeof(text.speedText), "%5.1f km/h", hud.speed);

    // Notch: "P4" or "N" or "B3"
    if (hud.notch == 0) {
        std::snprintf(text.notchText, sizeof(text.notchText), "N");
    } else if (hud.notch > 0 && hud.notch <= 5) {
        std::snprintf(text.notchText, sizeof(text.notchText), "P%d", hud.notch);
    } else {
        std::snprintf(text.notchText, sizeof(text.notchText), "P?");
    }

    // Brake: "B4" or "EB" or "OFF"
    if (hud.brake == 0) {
        std::snprintf(text.brakeText, sizeof(text.brakeText), "OFF");
    } else if (hud.brake == 9) {
        std::snprintf(text.brakeText, sizeof(text.brakeText), "EB");
    } else if (hud.brake >= 1 && hud.brake <= 8) {
        std::snprintf(text.brakeText, sizeof(text.brakeText), "B%d", hud.brake);
    } else {
        std::snprintf(text.brakeText, sizeof(text.brakeText), "B?");
    }

    // Life: "100/100"
    std::snprintf(text.lifeText, sizeof(text.lifeText), "%d/100", hud.life);

    // Score: "BONUS 12345"
    std::snprintf(text.scoreText, sizeof(text.scoreText), "BONUS %d", hud.totalBonus);

    // Distance: " 1234.5 m"
    std::snprintf(text.distText, sizeof(text.distText), "%6.1f m", hud.distToStop);

    // Chain: "x12"
    std::snprintf(text.chainText, sizeof(text.chainText), "x%d", hud.chainCount);

    // Grade: "A" or "B" etc. (simplified)
    char grade = 'A';
    if (hud.stopGrade == 1) grade = 'A';
    else if (hud.stopGrade == 2) grade = 'B';
    else grade = '-';
    std::snprintf(text.gradeText, sizeof(text.gradeText), "%c", grade);
}

// ── Original in-game HUD element logic ─────────────────────────────────────
// Ported from the original's HUD leaf decompilations (Ghidra program `dgf`);
// the renderer draws these as procedural quads/text at the original's screen
// layout (see gl_renderer.h writeHudPackets). The original renders these
// elements as gamespman sprite art (the game2d package); the clean room keeps
// the original's VALUES, thresholds and animation law, procedural geometry.

// __meter_digital (0x1d1d19): the speedometer readout colour. limit <= 0 or
// speed < limit-3 -> gold 0x6c6040; limit-3 <= speed < limit+1 -> teal
// 0x2c7878 (the "at the limit" band); speed >= limit+1 -> blue 0x202464.
inline void speedReadoutColor(float speedKmh, float limitKmh, float rgb[3]) {
    uint32_t c = 0x6c6040;
    if (limitKmh > 0.0f && speedKmh - limitKmh >= -3.0f)
        c = (speedKmh - limitKmh < 1.0f) ? 0x2c7878 : 0x202464;
    rgb[0] = static_cast<float>((c >> 16) & 0xff) / 255.0f;
    rgb[1] = static_cast<float>((c >> 8) & 0xff) / 255.0f;
    rgb[2] = static_cast<float>(c & 0xff) / 255.0f;
}

// setChainScore (0x1cc998): the 5-tier chain-rank digit colour (both the
// large points group and the small rank group take this tint; the label is
// the 0xeaeaea white from the second shade pass).
inline void chainRankColor(int rank, float rgb[3]) {
    uint32_t c;
    if (rank < 10) c = 0x4d616b;
    else if (rank < 0x14) c = 0x397561;
    else if (rank < 0x1e) c = 0x6b614d;
    else if (rank < 0x28) c = 0x9a9a9a;
    else c = 0x70ecbb;
    rgb[0] = static_cast<float>((c >> 16) & 0xff) / 255.0f;
    rgb[1] = static_cast<float>((c >> 8) & 0xff) / 255.0f;
    rgb[2] = static_cast<float>(c & 0xff) / 255.0f;
}

// __update_drawtime (0x1cdb49): the scheduled-clock (Arr.) tint, selected by
// getJudgeTimeColor(sched - now) from the 0x5bc690 table (4 entries,
// 12-byte stride): 0 on-time / 1 late / 2 very late / 3 early. The Now clock
// keeps its neutral color (the colour pass covers only the sched records).
inline void judgeTimeColor(int band, float rgb[3]) {
    static const uint32_t kCol[4] = {0x409ca6, 0x95951e, 0xbd5d49, 0x619686};
    const uint32_t c = kCol[band & 3];
    rgb[0] = static_cast<float>((c >> 16) & 0xff) / 255.0f;
    rgb[1] = static_cast<float>((c >> 8) & 0xff) / 255.0f;
    rgb[2] = static_cast<float>(c & 0xff) / 255.0f;
}

// Speed-limit compliance banner (the original's top-left
// "○ 制限速遵守" / "× 制限速度オーバー" pair): over when a limit is posted
// and the speed exceeds it.
inline bool speedLimitOver(float speedKmh, float limitKmh) {
    return limitKmh > 0.0f && speedKmh > limitKmh;
}

// procLife (0x1d1254): the 10-segment life gauge, one person icon per 10
// life points, filled RIGHT-TO-LEFT (record 0 = the rightmost icon gets
// min(life,10)/10 of its fill). Returns the fully-filled icon count (0..10)
// and the boundary icon's fill fraction (0..1).
inline void lifeIconFill(int life, int& full, float& partial) {
    if (life < 0) life = 0;
    if (life > 100) life = 100;
    full = life / 10;
    partial = static_cast<float>(life % 10) / 10.0f;
}

// PassPointProc_TeitsuTeisoku display: the "定通ポイント" (regular point)
// 3-row panel — 指定 (target), 予想 (predicted), 誤差 (error, 延通/早通).
// Active while a chain record is armed for the current station
// (teitsuRecIdx >= 0, set by teitsuArmTop via teitsuCheck). Target/predicted
// follow teitsuPassError's projection (getDispData): target = scheduledTime +
// rec.target (time challenges), predicted = now + dist/speed, error = the
// difference. Speed/belt challenges carry the target km/h instead.
struct TeitsuPanelData {
    bool  active = false;
    bool  timeChallenge = true;   // ttFlg 0 time / 1 speed / 2 belt
    int   targetTime = 0;         // 指定 seconds-of-day
    int   predictedTime = 0;      // 予想 seconds-of-day
    int   errorSec = 0;           // 誤差, + = 延通 (late)
    int   targetSpeed = 0;        // speed/belt target km/h
    float distToPt = 0.0f;        // distance to the point (m)
};
inline TeitsuPanelData teitsuPanelData(const GameState& s);

// HUD stop line (the original's "停車 <駅名> NNNm" / "定通ポイント まで
// NNN m" pair): while a teitsu point is ahead the panel distance row shows,
// otherwise the next-stop name + distStop. The name is the schedule's
// display name (clean-room ASCII, as hudNextStationLabel).
struct StopLineData {
    bool     active = false;
    bool     teitsu = false;      // regular-point variant
    float    dist = 0.0f;
    char     station[32] = {0};
};
inline StopLineData stopLineData(const GameState& s);
// ── Speed meter value law (hud_data) ────────────────────────────────────────
// The Yamanote E231 (train record +0x14 = 9) uses __meter_atc (0x1d2185); the
// angle unit is 1/4096 of a turn, 0 = straight up (clockwise positive).
// spdmetertbl (0x5bda28) row 9 = {max 140.0 km/h, angle at 0 = -1566, angle at
// max = +1530}; rows 1..8 share -1566/+1530 except type 4 (+1250); the max is
// 120/140/160/150/220/120/160/120 km/h for types 1..8.
//   target = (int)(clamp(speed, max) * (a1 - a0) / max) + a0
//   rot    = (int)(rot + (target - rot) * 0.5f)   (truncating, so it parks one
//            unit above the 0 km/h target: -1565 at standstill, observed)
//   ATC marker (unsmoothed) = a0 + (int)((a1 - a0) * comAtc / max)
// Verified on the original (tools/hud_data run 1): needle -1565 at 0, -1321 at
// 11.119 km/h, -713 at 38.6 km/h; marker -129 at comAtc 65, -571 at 45.
struct SpeedMeterRow { float maxKmh; int a0; int a1; };
inline SpeedMeterRow speedMeterRow(int type) {
    static const SpeedMeterRow kRows[10] = {
        {0.0f, 0, 0},         {120.0f, -1566, 1530}, {140.0f, -1566, 1530}, {160.0f, -1566, 1530},
        {150.0f, -1566, 1250}, {220.0f, -1566, 1530}, {120.0f, -1566, 1530}, {160.0f, -1566, 1530},
        {120.0f, -1566, 1530}, {140.0f, -1566, 1530}};
    return kRows[(type >= 0 && type < 10) ? type : 9];
}
inline int speedMeterNeedleTarget(int type, float kmh) {
    const SpeedMeterRow r = speedMeterRow(type);
    if (kmh > r.maxKmh) kmh = r.maxKmh;   // *DAT_006d4bfc clamp (procSpeedMeter)
    const float span = static_cast<float>(r.a1 - r.a0);
    return static_cast<int>((kmh * span) / r.maxKmh) + r.a0;
}
inline int speedMeterNeedleStep(int rot, int target) {
    const float cur = static_cast<float>(rot);
    return static_cast<int>(cur + (static_cast<float>(target) - cur) * 0.5f);
}
inline int speedMeterAtcMarker(int type, float comAtc) {
    const SpeedMeterRow r = speedMeterRow(type);
    const float span = static_cast<float>(r.a1 - r.a0);
    return r.a0 + static_cast<int>((span * comAtc) / r.maxKmh);
}
inline float speedMeterRotDegrees(int rot) { return static_cast<float>(rot) * (360.0f / 4096.0f); }

// ── Clock rows (hud_data) ───────────────────────────────────────────────────
// __update_drawtime 0x1cdb48 / setDiatimeInfo 0x1cdeb8: the top "Arr." row is
// the scheduled arrival of the next stop (given BY VALUE, static), the bottom
// "Now" row is the live game clock and the only row tinted, by
// getJudgeTimeColor(now - sched) (band 0 on time .. 3, neutral while the
// just-time item freezes the clock).
struct DiatimeRows { int arrTime; int nowTime; int nowBand; };
// getJudgeTimeColor (0x1c6410) for p = now - sched: late onset (judgeTbl
// +0x118: 15/15/10/10/6 s by tier, both profiles) -> 2 (very late); else the
// grading band is the arrival band [tier][0] (+0xb4, 10/10/8/8/5) when the
// next station stops, or the station band [0] (+0x140, 5) when it is passed;
// p > band -> 1 (late), p >= -band -> 0 (on time), else 3 (early).
// (The earlier port in native_ports.h approximated this with fixed 0/3 s
// bands; the original frame has p = -167 s at the Osaki start -> band 3.)
inline int judgeTimeBand(int p, bool nextStationStops, int profile, int tier) {
    return judgeTimeColorBand(p, nextStationStops, profile, tier);   // scoring.h: the shared port of getJudgeTimeColor
}
inline DiatimeRows diatimeRows(const GameState& s) {
    DiatimeRows r;
    r.arrTime = s.scheduledTime;
    r.nowTime = s.currentTime;
    const int next = s.activeStation + 1;
    const bool stops = next >= static_cast<int>(s.runStationSeqMode.size()) ||
                       s.runStationSeqMode[next] != 0;
    r.nowBand = s.itemJustTime != 0
        ? -1
        : judgeTimeBand(s.currentTime - s.scheduledTime, stops,
                        judgeProfile(s.diaStatus20), s.diaDiffTier);
    return r;
}

// ── Validation harness (hud_data) ──────────────────────────────────────────
// DGF_HUD_SCRIPT="frame:notch:brake,frame:notch:brake,..." injects the
// controller from the given RUN frame (frames counted while the run is live,
// mainMapMode == Run && staStart == 4, i.e. the original's "live" state), so
// the same control timeline can be replayed on the original (tools/hud_data)
// and on the clean room. DGF_HUD_DUMP=N prints one `[hud]` line every N live
// frames with every value the original HUD reads (initGameSp 0x1d1898 feeds,
// original units: km/h), diffable against the original's memory cells.
inline void hudDebugScript(GameState& s) {
    static bool parsed = false;
    static std::vector<std::array<int, 3>> script;
    static int liveFrame = 0;
    if (!parsed) {
        parsed = true;
        if (const char* e = std::getenv("DGF_HUD_SCRIPT")) {
            int f = 0, n = 0, b = 0, used = 0;
            const char* p = e;
            while (*p && std::sscanf(p, "%d:%d:%d%n", &f, &n, &b, &used) == 3) {
                script.push_back({f, n, b});
                p += used;
                if (*p == ',') ++p;
            }
        }
    }
    if (script.empty()) return;
    if (!(s.mainMapMode == MainMapMode::Run && s.staStart == 4)) return;
    const std::array<int, 3>* cur = nullptr;
    for (const auto& e : script) {
        if (liveFrame >= e[0]) cur = &e;
    }
    if (cur) { s.notch = (*cur)[1]; s.brake = (*cur)[2]; }
    ++liveFrame;
}

// DGF_CAM_SCRIPT="loop[,loop...]" (default off): presses the exterior-view button once the main loop has reached each given
// iteration count (the loop counter of main()), so a lane capture can reach the exterior view at a fixed swap. In the Run step
// the press is the same latch the S key sets and runMapFuncViewButton (runMapFunc 0x1e940c, with its ch_wait debounce)
// consumes it. The lane's standstill capture is taken before the departure machine reaches the Run step (staStart 3), where
// the original has no handler at all; there the script calls the handler directly, which is capture-harness behaviour only.
// DGF_CAM_DBG_LIVE=1 prints the loop count at each press.
inline void camDebugScript(GameState& s, long loopCount) {
    static bool parsed = false;
    static std::vector<long> frames;
    static std::vector<bool> fired;
    if (!parsed) {
        parsed = true;
        if (const char* e = std::getenv("DGF_CAM_SCRIPT")) {
            const char* p = e;
            while (*p) {
                char* end = nullptr;
                const long f = std::strtol(p, &end, 10);
                if (end == p) break;
                frames.push_back(f);
                fired.push_back(false);
                p = end;
                if (*p == ',') ++p;
            }
        }
    }
    for (size_t i = 0; i < frames.size(); ++i) {
        if (fired[i] || loopCount < frames[i]) continue;
        fired[i] = true;
        s.viewButtonEdge = true;
        if (s.mainMapMode != MainMapMode::Run) {
            s.viewChWait = 0;
            runMapFuncViewButton(s);
        }
        if (std::getenv("DGF_CAM_DBG_LIVE"))
            std::fprintf(stderr, "[camscript] exterior-view button at loop %ld (mode %d staStart %d) -> viewType %d native %d\n", loopCount,
                         static_cast<int>(s.mainMapMode), s.staStart, s.viewType, s.viewTypeNative);
    }
}

// DGF_FORCE_LIFE0=N (diagnostic, default off): life is set to 0 once the run has been live (mainMapMode == Run and
// staStart == 4) for N frames, so the game-over overlay (graphics/gm_over.h) can be captured at a known state. The
// original's equivalent is writing life (0x6d3300) to 0 at the live standstill (tools/lane/orig_gameover_capture.sh).
inline void gameOverDebugForce(GameState& s) {
    // DGF_FORCE_LIFE0_LEG=<k>[:<n>] (diagnostic, default off): life is set to 0 once, n live frames (default 300) into the leg with stationIndex k (the number of stops
    // served so far: leg 0 is the diagram's first leg), for the Continue audit of the later legs (tools/lane/orig_clock_gojn.sh pokes life 0 the same way).
    {
        static const int legK = [] {
            const char* e = std::getenv("DGF_FORCE_LIFE0_LEG");
            return (e && *e) ? std::atoi(e) : -1;
        }();
        static const int legN = [] {
            const char* e = std::getenv("DGF_FORCE_LIFE0_LEG");
            const char* c = e ? std::strchr(e, ':') : nullptr;
            return c ? std::atoi(c + 1) : 300;
        }();
        static int legLive = 0, legSeen = -1;
        static bool legDone = false;
        if (legK >= 0 && !legDone) {
            if (s.mainMapMode == MainMapMode::Run && s.staStart == 4 && s.stationIndex == legK) {
                if (legSeen != s.stationIndex) { legSeen = s.stationIndex; legLive = 0; }
                static const bool atWide = std::getenv("DGF_FORCE_LIFE0_AT_WIDE") != nullptr;   // the judged branch: wait for the 0xb8 wide-view tag (stationStat+0x28 up)
                ++legLive;
                if (atWide ? (legLive > 300 && s.wideStopFlag != 0) : legLive == legN) {   // (> 300: the arrival frame of the stop before still has the old leg's flag up)
                    legDone = true;
                    std::fprintf(stderr, "[gameover] DGF_FORCE_LIFE0_LEG: life %d -> 0 in leg %d at live frame %d (runDist %.1f)\n", s.score.life, legK, legN,
                                 static_cast<double>(s.train.runDist));
                    s.score.life = 0;
                    s.undead = false;   // the -undead floor (life < 1 -> 1) would swallow the poke: the audit run drives with -undead and needs the one Game Over
                }
            }
        }
    }
    static const int atFrame = [] {
        const char* e = std::getenv("DGF_FORCE_LIFE0");
        return (e && *e) ? std::atoi(e) : -1;
    }();
    if (atFrame < 0) return;
    static int liveFrame = 0;
    if (!(s.mainMapMode == MainMapMode::Run && s.staStart == 4)) return;
    if (++liveFrame == atFrame + 1) {
        std::fprintf(stderr, "[gameover] DGF_FORCE_LIFE0: life %d -> 0 at live frame %d\n", s.score.life, atFrame);
        s.score.life = 0;
    }
}

inline void hudDebugDump(const GameState& s) {
    static int period = -1;
    static int liveFrame = 0;
    if (period < 0) {
        const char* e = std::getenv("DGF_HUD_DUMP");
        period = (e && *e) ? std::max(1, std::atoi(e)) : 0;
    }
    if (period == 0) return;
    const bool live = (s.mainMapMode == MainMapMode::Run && s.staStart == 4);
    if (!live && liveFrame == 0 && (s.mainMapMode != MainMapMode::Run)) return;
    static bool eventsDumped = false;
    if (!eventsDumped && std::getenv("DGF_HUD_EVENTS")) {
        // One-shot list of the Game-group events that drive the limit cells (selector 0x22/0x23 slow, 0x35..0x4e
        // posted limit, 0x4f..0x55 ATC), in list order, with their run-relative chain position and section.
        eventsDumped = true;
        std::fprintf(stderr, "[hudev] group0 count=%d runStartChain=%.2f runPos=%.2f\n", s.evt.groupCount[0],
                     s.evt.runStartChain, s.runPos);
        // Base-offset check (knob-on analysis): the train's route position on the chain, in the same units as the
        // event pos, against runStartChain. diff = the constant the event markers are shifted by.
        if (s.route.binding && s.route.binding->lineMap) {
            MapData& lm = const_cast<MapData&>(*s.route.binding->lineMap);
            const float chainAtPos = evtsys::chainMetersAt(lm, s.route.position.routeId, s.route.position.dist);
            std::fprintf(stderr, "[hudev] routePos=(%d,%.2f) chainAtRoutePos=%.2f runStartChain=%.2f diff=%.2f\n",
                         s.route.position.routeId, s.route.position.dist, chainAtPos, s.evt.runStartChain,
                         chainAtPos - s.evt.runStartChain);
        }
        for (int i = 0; i < s.evt.groupCount[0]; ++i) {
            const auto& e = s.evt.groups[0][static_cast<size_t>(i)];
            const int t = e.type;
            if (t == 0x22 || t == 0x23 || (t >= 0x35 && t <= 0x55))
                std::fprintf(stderr, "[hudev] i=%d type=%#x pos=%.2f sec=%d aux=%d\n", i, t, e.pos, e.sectionIndexOrUse, e.auxTriggerId);
        }
    }
    if ((liveFrame++ % period) != 0) return;
    std::fprintf(stderr,
        "[hud] f=%d gc=%#x kmh=%.4f cell=%.4f mps=%.4f notch=%d brake=%d dnoch=%d dbrake=%d "
        "lim=%.1f atc=%.1f next=%.1f g=%.3f distNext=%.6f distStop=%.6f dmode=%d dthr=%.6f "
        "runDist=%.4f life=%d score=%d chain=%d now=%d sched=%d ttMode=%d ttEvent=%d staStart=%d "
        "atcSign=%d spdIdx=%d limR=%.0f limA=%.0f limS=%.0f bFrm=%d runPos=%.2f\n",
        liveFrame - 1, static_cast<unsigned>(s.gameCondition),
        s.train.speedKmh(), s.speedKmh, s.train.speed, s.notch, s.brake,
        s.drawNoch, s.drawBrake,
        s.train.comLim, s.train.comAtc, s.train.comLimNext, s.train.gsensor,
        s.distNext, s.train.distStop, s.distMode, s.distThreshold, s.train.runDist, s.score.life,
        s.score.totalBonus, s.score.chainCount, s.currentTime, s.scheduledTime,
        s.ttMode, s.ttEvent, s.staStart,
        s.atcSign, s.speedLimit, s.speedLimits.limRoute, s.speedLimits.limAtc, s.speedLimits.limAts,
        s.bFrm, s.runPos);
}

// ── Definitions (full GameState + the teitsu record tables above) ──

inline TeitsuPanelData teitsuPanelData(const GameState& s) {
    TeitsuPanelData d;
    if (s.teitsuRecIdx < 0 || s.teitsuRecIdx >= kTeitsuRecordCount) return d;
    const TeitsuRecord& rec = kTeitsuRecords[s.teitsuRecIdx];
    d.active = true;
    d.timeChallenge = (rec.ttFlg == 0);
    d.targetSpeed = rec.target;
    d.distToPt = s.teitsusokuDist;
    if (rec.ttFlg == 0) {
        // getDispData time projection (teitsuPassError, 0x1c1089): expected
        // arrival = now + TeitsusokuDist/speed, target = scheduled + target.
        d.targetTime = s.scheduledTime + rec.target;
        const float kmh = s.train.speedKmh();
        const int secs = (kmh > 1.0f)
            ? static_cast<int>(s.teitsusokuDist * 3.6f / kmh) : 0;
        d.predictedTime = s.currentTime + secs;
        d.errorSec = d.predictedTime - d.targetTime;
    }
    return d;
}

inline StopLineData stopLineData(const GameState& s) {
    StopLineData d;
    if (s.runStopKeys.empty()) return d;
    const int last = static_cast<int>(s.runStopKeys.size()) - 1;
    const int idx = s.itineraryIndex < last ? s.itineraryIndex : last;
    if (idx < 0) return d;
    std::snprintf(d.station, sizeof(d.station), "%s",
                  lineStationDisplayName(s.menuFlow.routeCursor,
                                         s.runStopKeys[static_cast<size_t>(idx)]));
    d.dist = s.train.distStop;
    d.active = true;
    // The regular-point variant of the strip shows only while the train is
    // moving toward the point (the ORIG's stopped stop capture shows the
    // station strip alone), the same motion gate as the teitsu panel.
    const TeitsuPanelData tp = teitsuPanelData(s);
    const bool moving = s.train.speedKmh() > 1.0f;
    d.teitsu = moving && tp.active && tp.distToPt > 0.0f && d.dist > 200.0f;
    if (d.teitsu) d.dist = tp.distToPt;
    return d;
}

}  // namespace dgf
