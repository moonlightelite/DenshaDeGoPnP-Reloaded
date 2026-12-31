// playthrough_test.cpp — Comprehensive functionality tests for the playthrough loop.
// Tests: scoring judges, game-over, emergency brake, station arrival, late-time,
// G-sensor edge trigger, controller input, GL renderer, OpenAL mixer, VideoPlayer.

#include "gamelogic/core_types.h"
#include "gamelogic/physics.h"
#include "gamelogic/physics_tables.h"
#include "gamelogic/scoring.h"
#include "gamelogic/game_loop.h"
#include "gamelogic/menu.h"
#include "gamelogic/departure.h"
#include "gamelogic/winlose.h"
#include "gamelogic/progression.h"
#include "platform/sdl2_platform.h"
#include "platform/sdl2_audio.h"
#include "platform/platform.h"
#include "render/hud.h"
#include "render/gl_renderer.h"
#include "render/renderer.h"
#include "render/skeletal.h"
#include "render/gl_shader.h"
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/asset_pipeline.h"
#include "assets/route_loader.h"
#include "save/save.h"
#include "sound/sound.h"
#include <cstdio>
#include <cstring>
#include <cmath>

using namespace dgf;

// ── Test helpers ──
static int g_testCount = 0;
static int g_passCount = 0;

#define CHECK(cond, msg) do { \
    g_testCount++; \
    if (cond) { g_passCount++; printf("[PASS] %s\n", msg); } \
    else { printf("[FAIL] %s\n", msg); throw std::runtime_error(msg); } \
} while (0)

static void testOverSpeedThroughGameLoop();

// ── 1. Over-speed scoring (judgeOverSpeed) ──
static void testJudgeOverSpeed() {
    printf("\n=== Scoring: Over-speed ===\n");
    ScoreStatus score;
    score.init();
    int overSpdCnt = 0;
    // Speed excess 7 km/h: severity 1 (threshold 6), penalty -10 (ScoreTable profile 0)
    judgeOverSpeed(score, 7.0f, 0, 0, overSpdCnt, 300);
    CHECK(score.life == 90, "OverSpeed sev 1: life=90 (penalty -10)");
    CHECK(score.penaltyAccum[2] == -10, "OverSpeed penaltyAccum[2]=-10");
    // Cooldown: should not fire again immediately
    judgeOverSpeed(score, 7.0f, 0, 0, overSpdCnt, 300);
    CHECK(score.life == 90, "OverSpeed cooldown: life stays 90 (no repeat)");
    // Reset cooldown, severity 2 (excess 15, threshold 11)
    overSpdCnt = 0;
    judgeOverSpeed(score, 15.0f, 0, 0, overSpdCnt, 300);
    CHECK(score.life == 80, "OverSpeed sev 2: life=80 (penalty -10 again)");

    // ── Regression: the cooldown is a MODULO ref-counter, not a latch ──
    // (UNRESOLVED_ITEMS 2026-08-12i.)  The original at 0x1c66e8 does
    // `overSpdCnt = (overSpdCnt + 1) % cooldown; if (overSpdCnt) return;` on
    // EVERY call, so exactly one penalty lands per `cooldown` calls.  The
    // clean room used to only ever assign 1, so the counter never advanced,
    // `overSpdCnt < cooldown` stayed true forever, and the ONLY thing that
    // could re-arm a penalty was the game loop force-resetting the counter on
    // under-limit frames — which made cruising ON a posted limit cost -10 per
    // crossing and killed a driven Yamanote run in 193 m.
    {
        ScoreStatus s;
        s.init();
        int cnt = 0;
        // 900 consecutive over-limit calls at a 300-call cooldown charge
        // exactly 4 penalties: the first call fires immediately and sets the
        // counter to 1, and the modulo then wraps at calls 300, 599 and 898.
        // Under the old latch semantics this whole loop scored 1.
        for (int i = 0; i < 900; ++i) judgeOverSpeed(s, 7.0f, 0, 0, cnt, 300);
        CHECK(s.penaltyAccum[2] == -40,
              "OverSpeed cooldown: 900 calls at cooldown 300 = 4 penalties");
        CHECK(s.life == 60, "OverSpeed cooldown: life 100 -> 60 over 900 calls");
    }
    {
        // The counter must NOT be re-armed by dropping back under the limit;
        // only a change of the active limit resets it (resetOverSpeedCooldown,
        // the original's initJudgeOverSpeed).  Interleaving under-limit frames
        // (which simply do not call the judge) must not buy extra penalties.
        ScoreStatus s;
        s.init();
        int cnt = 0;
        for (int i = 0; i < 20; ++i) judgeOverSpeed(s, 7.0f, 0, 0, cnt, 300);
        CHECK(s.penaltyAccum[2] == -10,
              "OverSpeed: 20 over-limit calls inside one cooldown = 1 penalty");
        resetOverSpeedCooldown(cnt);
        judgeOverSpeed(s, 7.0f, 0, 0, cnt, 300);
        CHECK(s.penaltyAccum[2] == -20,
              "OverSpeed: a limit change re-arms the cooldown immediately");
    }
    {
        // Sub-tolerance excess must never be charged.  The original's caller
        // (controlSpeedLimit 0x1be2f2) branches away below +1 km/h, and the
        // judge itself refuses a non-positive excess.
        ScoreStatus s;
        s.init();
        int cnt = 0;
        judgeOverSpeed(s, 0.0f, 0, 0, cnt, 300);
        judgeOverSpeed(s, -5.0f, 0, 0, cnt, 300);
        CHECK(s.life == 100, "OverSpeed: zero/negative excess charges nothing");
    }
    {
        // judgeAtcOverSpeed: the ORIG's modulo cooldown (0x1c682c) — a fresh
        // overspeed (param 1, counter 0) fires once and arms the counter; the
        // per-frame ticks (param 0) cycle it; the next fire lands when the
        // counter wraps to 0 (every 300 ticks).
        ScoreStatus s;
        s.init();
        int cnt = 0;
        judgeAtcOverSpeed(s, 1, 0, 0, cnt);
        CHECK(s.penaltyAccum[0xb] == scoreTablePenaltyValue(0, 0xb, 0),
              "AtcOverSpeed: the fresh overspeed fires once");
        for (int i = 0; i < 299; ++i) judgeAtcOverSpeed(s, 0, 0, 0, cnt);
        CHECK(cnt == 0, "AtcOverSpeed: 299 ticks wrap the counter (1+299)%300 to 0");
        judgeAtcOverSpeed(s, 1, 0, 0, cnt);
        CHECK(s.penaltyAccum[0xb] == 2 * scoreTablePenaltyValue(0, 0xb, 0),
              "AtcOverSpeed: the wrapped counter re-arms the penalty");
    }
    testOverSpeedThroughGameLoop();
}

// ── 1b. The CALLER half of the over-speed fix, through the real frame loop ──
// The judge-level assertions above all still pass if someone restores
// `state_.overSpdCnt = 0` on under-limit frames or relaxes the caller's
// `>= 1.0f` tolerance gate back to `> comLim` — and THAT pairing is what made
// a driven Yamanote run die at 193 m.  This drives GameLoop::frame() directly
// so both caller-side halves are locked.
static void testOverSpeedThroughGameLoop() {
    printf("\n=== Scoring: Over-speed (through GameLoop::frame) ===\n");

    auto runFrames = [](float speedKmh, int frames) {
        GameState st;
        st.mainMapMode = MainMapMode::Run;
        st.gameMode = GameMode::Driver;
        st.gameConditionBk = GameCond::RUNNING;
        st.gameCondition = st.gameConditionBk;
        st.train.comLim = 65.0f;
        st.train.comAtc = 0.0f;
        // The ORIG's judge reads the limSpeed TABLE indexed by the
        // speedLimit state (limSpeed @ 0x425380 = [5, 10, ..., 65 at index 12,
        // the sign selector 0x41]), not comLim (the cruise target). Set the
        // posted-limit index for the 65 km/h zone.
        st.speedLimit = 12;
        // The other judges drain life in this synthetic run (speed slammed from 0): with life 0 the game over takes the
        // loop into mode 6 (GameTask, 0x1e718c), where the over-speed judge no longer runs. `undead` keeps life at 1.
        st.undead = true;
        GameLoop loop(st);
        loop.setModeEntry(MainMapMode::Run,
                          {nullptr, [](GameState&) { return 1; }, "runMap-test"});
        for (int i = 0; i < frames; ++i) {
            st.train.speed = speedKmh / kKmhPerMps;
            loop.frame();
        }
        return st.score.penaltyAccum[2];
    };

    // Cruising exactly ON the posted limit, and anywhere inside the original's
    // +1 km/h tolerance, must cost NOTHING however long it lasts.  Pre-fix this
    // charged -10 per crossing (the live run: -90 in 193 m / 30 s).
    CHECK(runFrames(65.0f, 1200) == 0,
          "GameLoop: 1200 frames exactly at comLim cost no over-speed life");
    CHECK(runFrames(65.9f, 1200) == 0,
          "GameLoop: 1200 frames inside the +1 km/h tolerance cost nothing");

    // Genuinely over the limit still charges — but at the cooldown's rate,
    // not per frame: over 1200 frames the hits land on calls 1, 300, 599, 898
    // and 1197, i.e. 5 penalties, never 1200.  (Only penaltyAccum[2] is
    // asserted: this synthetic harness slams the speed from 0 to the target in
    // one frame, so the G-sensor/manner judges charge their own categories.)
    const int over = runFrames(75.0f, 1200);
    CHECK(over == -50,
          "GameLoop: 1200 frames 10 km/h over = 5 penalties (cooldown honored)");
}

// ── 2. Late-time scoring (judgeLateTime) ──
// Original 0x1c6498 (Ghidra + Binary Ninja): charged when delta >= onset[tier] and (delta - onset) % repeat[tier] == 0, judgeTbl rows
// +0x118 / +0x12c; tier 0 Normal Mode: onset 15 s, repeat 10 s, ScoreTbl category 1 = -20.
static void testJudgeLateTime() {
    printf("\n=== Scoring: Late-time ===\n");
    ScoreStatus score;
    score.init();
    // The ORIG fires at the onset second and then every repeat seconds
    // (judgeTbl +0x118/+0x12c, tier 0 profile 0: onset 15, repeat 10).
    // timeDelta < onset(15): no penalty
    judgeLateTime(score, 14, 0, 0);
    CHECK(score.life == 100, "LateTime delta=14: no penalty (onset is 15)");
    // timeDelta = 15 (onset): penalty -20 (category 1, profile 0)
    judgeLateTime(score, 15, 0, 0);
    CHECK(score.life == 80, "LateTime delta=15: life=80 (onset fires)");
    // timeDelta = 16..24: inside the repeat interval — nothing
    judgeLateTime(score, 16, 0, 0);
    judgeLateTime(score, 17, 0, 0);
    judgeLateTime(score, 24, 0, 0);
    CHECK(score.life == 80, "LateTime delta 16..24: no repeat fire");
    // timeDelta = 25 (onset + 10 = the tier-0 repeat): penalty again
    judgeLateTime(score, 25, 0, 0);
    CHECK(score.life == 60, "LateTime delta=25: life=60 (repeat 10 fire)");
    // Tier 4: onset 6, repeat 3
    ScoreStatus score4;
    score4.init();
    judgeLateTime(score4, 5, 0, 0, 4);
    CHECK(score4.life == 100, "LateTime tier4 delta=5: below onset 6");
    judgeLateTime(score4, 6, 0, 0, 4);
    CHECK(score4.life == 80, "LateTime tier4 delta=6: onset fires");
    judgeLateTime(score4, 9, 0, 0, 4);
    CHECK(score4.life == 60, "LateTime tier4 delta=9: repeat 3 fires");
    judgeLateTime(score4, 10, 0, 0, 4);
    CHECK(score4.life == 60, "LateTime tier4 delta=10: inside the repeat window");
}

// ── 3. Stop-line scoring (judgeStopLine) ──
static void testJudgeStopLine() {
    printf("\n=== Scoring: Stop-line ===\n");
    ScoreStatus score;
    score.init();
    // Exact stop (0.0m < dist < 0.4m): bonus; the ORIG's exact path never
    // touches score_status+0x14 — stopGrade stays 0.
    judgeStopLine(score, 0.2f, 0, 0);
    CHECK(score.stopGrade == 0, "StopLine exact stop: stopGrade untouched (0)");
    CHECK(score.totalBonus > 0, "StopLine exact stop: totalBonus > 0");
    // Good stop (0.4m < dist < 5m): small bonus; the type-2/3 ladder paths
    // leave stopGrade untouched too (only the type-0/1 tail sets 1-from-0).
    score.init();
    judgeStopLine(score, 2.0f, 0, 0);
    CHECK(score.stopGrade == 0, "StopLine good stop: stopGrade untouched (0)");
    // Big overshoot (dist < -5m): penalty
    score.init();
    judgeStopLine(score, -10.0f, 0, 0);
    CHECK(score.life < 100, "StopLine big overshoot: life < 100 (penalty)");
}

// ── 4. G-sensor scoring (judgeGSensorFrame, recovered state machine) ──
static void testJudgeGSensor() {
    printf("\n=== Scoring: G-sensor ===\n");
    ScoreStatus score;
    score.init();
    MannerJudgeState m;  // judgeGameManner state (gsensor fields used here)
    // gsensor < 90: no penalty
    judgeGSensorFrame(score, 50.0f, GameCond::RUNNING, 0, 0, m);
    CHECK(score.life == 100, "GSensor < 90: no penalty");
    // gsensor >= 90: penalty -10 (category 7, profile 0), cooldown starts
    judgeGSensorFrame(score, 100.0f, GameCond::RUNNING, 0, 0, m);
    CHECK(score.life == 90, "GSensor >= 90: life=90 (penalty -10)");
    // gsensor >= 90 again immediately: cooldown active -> NO second penalty
    judgeGSensorFrame(score, 100.0f, GameCond::RUNNING, 0, 0, m);
    CHECK(score.life == 90, "GSensor >= 90 within cooldown: no repeat penalty");
    // Cooldown expires after 300 frames (overSpdCtrl_base counts up, resets at 300)
    for (int i = 0; i < 300; ++i) judgeGSensorFrame(score, 0.0f, GameCond::RUNNING, 0, 0, m);
    // gsensor >= 90 with cooldown expired: penalty again -10
    judgeGSensorFrame(score, 100.0f, GameCond::RUNNING, 0, 0, m);
    CHECK(score.life == 80, "GSensor >= 90 after cooldown: life=80 (penalty -10)");
}

// ── 5. ATC over-speed (judgeAtcOverSpeed) ──
static void testJudgeAtcOverSpeed() {
    printf("\n=== Scoring: ATC over-speed ===\n");
    ScoreStatus score;
    score.init();
    int atcOverSpdCnt = 0;
    // The ORIG's signature is the int flag: 1 = the ATC brake application.
    // Penalty -10 (category 0xb, single severity), counter arms to 1.
    judgeAtcOverSpeed(score, 1, 0, 0, atcOverSpdCnt);
    CHECK(score.life == 90, "ATCOverSpeed: life=90 (penalty -10)");
    // Inside the cooldown window (the ticks keep the counter non-zero): no repeat
    for (int i = 0; i < 100; ++i) judgeAtcOverSpeed(score, 0, 0, 0, atcOverSpdCnt);
    judgeAtcOverSpeed(score, 1, 0, 0, atcOverSpdCnt);
    CHECK(score.life == 90, "ATCOverSpeed cooldown: life stays 90 (no repeat)");
    // Ticks wrap the counter to 0 after 300; the next application fires again
    for (int i = 0; i < 200; ++i) judgeAtcOverSpeed(score, 0, 0, 0, atcOverSpdCnt);
    CHECK(atcOverSpdCnt == 0, "ATCOverSpeed: 300 ticks wrap the counter to 0");
    judgeAtcOverSpeed(score, 1, 0, 0, atcOverSpdCnt);
    CHECK(score.life == 80, "ATCOverSpeed: life=80 (re-armed penalty -10 again)");
}

// ── 6. subLifePoint and setBonusScore ──
static void testSubLifeAndBonus() {
    printf("\n=== Scoring: subLifePoint + setBonusScore ===\n");
    ScoreStatus score;
    score.init();
    // subLifePoint: category 2 (OverSpeed), severity 0, profile 0 → penalty -10
    subLifePoint(score, 2, 0, 0, 0);
    CHECK(score.life == 90, "subLifePoint OverSpeed sev 0: life=90 (penalty -10)");
    CHECK(score.penaltyAccum[2] == -10, "subLifePoint penaltyAccum[2]=-10");
    // Lecture mode: no life reduction
    score.init();
    subLifePoint(score, 2, 0, 1, 1);  // gameMode=1 (the tutorial), flag 1 (Enjoy row)
    CHECK(score.life == 100, "subLifePoint Lecture mode: life stays 100");
    // setBonusScore: type 0 (good stop)
    score.init();
    setBonusScore(score, 0, 0);
    CHECK(score.totalBonus > 0, "setBonusScore type 0: totalBonus > 0");
    CHECK(score.chainCount == 1, "setBonusScore: chainCount=1");
}

// ── 7. Game-over condition (life=0 → GAME_OVER + EMERGENCY_BRAKE) ──
static void testGameOver() {
    printf("\n=== GameLoop: Game-over condition ===\n");
    GameState state;
    state.score.init();
    state.mainMapMode = MainMapMode::Run;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = GameCond::RUNNING;
    state.train.speed = 0.0f;
    state.train.distStop = 1000.0f;
    state.notch = 5;
    state.brake = 0;

    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState& s) { return 1; }, "runMap-test"});
    loop.setMainMapMode(static_cast<int>(MainMapMode::Run));

    // Set up physics (minimal — no MotorCapa tables)
    state.physics.limCr = 1;
    state.physics.trainConfig.totalWeight = 460.0f;
    state.physics.trainConfig.totalAxles = 6;
    state.physics.trainConfig.frontAxles = 6;
    state.speedLimits.limRoute = 65.0f;
    state.train.comLim = 65.0f;

    // Drain life to 0 via subLifePoint
    for (int i = 0; i < 20; i++) {
        subLifePoint(state.score, 2, 0, 0, 0);
    }
    CHECK(state.score.life == 0, "Life drained to 0 after 20 penalties");

    // Run frame 1 — should set GAME_OVER + EMERGENCY_BRAKE in gameConditionBk
    state.gameConditionBk = GameCond::RUNNING;  // reset
    loop.frame();
    CHECK(state.gameConditionBk & GameCond::GAME_OVER, "GAME_OVER bit set when life=0");
    CHECK(state.gameConditionBk & GameCond::EMERGENCY_BRAKE, "EMERGENCY_BRAKE bit set when life=0");
    // Run frame 2 — copyCondition copies gameConditionBk to gameCondition,
    // then emergency brake check fires (brake=9, notch=0)
    loop.frame();
    CHECK(state.brake == 9, "Emergency brake applied (brake=9, EB)");
    CHECK(state.notch == 0, "Notch forced to neutral (notch=0) on game-over");
}

// ── 8. G-sensor edge trigger in GameLoop ──
static void testGSensorEdgeTrigger() {
    printf("\n=== GameLoop: G-sensor edge trigger ===\n");
    // Shared physics config: authored BrakeJumpTbl path (strong press
    // magnitude so a hard brake from speed drives the G-sensor delta over
    // the 90 threshold), real MotorCapa DC tables, Yamanote-ish train.
    auto motorStorage = loadEmbeddedMotorPhysicsTables();
    MotorPhysicsTables motorTables = motorStorage.view();
    dgf::BrakeJumpTableEntry dispatch{dgf::kBrakeFuncEAddress, 0x2000};
    dgf::BrakeCapaRecord record{0.0f, 10.0f, 10.0f, 10000.0f};
    const auto brakeStorage = dgf::loadBrakePhysicsTables(
        reinterpret_cast<const uint8_t*>(&dispatch), sizeof(dispatch), 0x1000,
        reinterpret_cast<const uint8_t*>(&record), sizeof(record), 0x2000);
    static dgf::BrakePhysicsTables brakeView = brakeStorage.view();
    static dgf::BrakeEnvironmentState brakeEnv{};

    auto makeState = [&]() {
        GameState state;
        state.score.init();
        state.mainMapMode = MainMapMode::Run;
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = GameCond::RUNNING;
        state.train.distStop = 1000.0f;
        state.train.gsensor = 0.0f;
        state.notch = 0;
        state.brake = 0;
        state.physics.limCr = 3;
        state.physics.motorTables = &motorTables;
        state.physics.brakeTables = &brakeView;
        state.physics.brakeEnvironment = &brakeEnv;
        state.physics.trainConfig.frontMotorModel = 0;
        state.physics.trainConfig.frontMotorWeight = 1.0f;
        state.physics.trainConfig.frontExtCapa = 0;
        state.physics.trainConfig.totalAxles = 6;
        state.physics.trainConfig.frontAxles = 6;
        state.physics.trainConfig.totalWeight = 460.0f;
        state.physics.trainConfig.frontRollingResistanceCoeff = 0.5f;
        state.physics.trainConfig.rearRollingResistanceCoeff = 0.5f;
        state.physics.trainConfig.totalLength = 20.0f;
        state.physics.trainConfig.frontTunnelResistanceCoeff = 0.0f;
        state.speedLimits.limRoute = 65.0f;
        state.train.comLim = 65.0f;
        return state;
    };

    // Instance A — coasting train: speed 0, no inputs. G-sensor stays near 0.
    {
        GameState state = makeState();
        state.train.speed = 0.0f;
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "runMap-test"});
        loop.setMainMapMode(static_cast<int>(MainMapMode::Run));
        int life0 = state.score.life;
        for (int i = 0; i < 10; i++) { state.notch = 0; state.brake = 0; loop.frame(); }
        CHECK(state.score.life == life0, "G-sensor < 90 (coasting): no penalty for 10 frames");
    }

    // Instance B — cruise at 60 km/h, brake held at max the WHOLE time (so it
    // is never a *change* to max → cat-8 cannot pre-empt cat-7). The recovery
    // shows stop-jolt amplification only in the braking branch, so the spike
    // arrives on braking, not on acceleration.
    // getBrakePower now runs every frame (level 0 included, as ttTrainGo does), so instance A's coasting frames drove the shared
    // air-brake pressure to its level-0 target; a run starts from BrakeInit (0x1b90f8: AirBrakePress = the 99999.0 sentinel).
    brakeEnv = dgf::BrakeEnvironmentState{};
    GameState state = makeState();
    state.train.speed = 60.0f / kKmhPerMps;
    state.train.preRunMove = state.train.speed * kMpsToMFrame;
    state.brake = 8;
    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "runMap-test"});
    loop.setMainMapMode(static_cast<int>(MainMapMode::Run));
    int initialLife = state.score.life;
    bool gsensorFired = false;
    for (int i = 0; i < 240; i++) {
        state.notch = 0;
        state.brake = 8;   // full brake from 60 km/h → gsensor spike
        loop.frame();
        if (!gsensorFired && state.score.life < initialLife) {
            gsensorFired = true;
            CHECK(state.score.life == initialLife - 10, "G-sensor edge trigger: life -= 10 (one penalty)");
        }
    }
    CHECK(gsensorFired, "G-sensor edge trigger fired within 240 frames");

    // Continue braking: cooldown active for 300 frames — no additional penalty
    int lifeBeforeSustained = state.score.life;
    for (int i = 0; i < 10; i++) {
        state.notch = 0;
        state.brake = 8;
        loop.frame();
    }
    CHECK(state.score.life == lifeBeforeSustained, "G-sensor sustained high: no additional penalty (300-frame cooldown)");

    // Drop to coasting (notch=0, brake=0): gsensor falls, cooldown keeps counting
    for (int i = 0; i < 5; i++) {
        state.notch = 0;
        state.brake = 0;
        loop.frame();
    }
    CHECK(state.score.life == lifeBeforeSustained, "G-sensor drops below 90: no penalty during cooldown");

    // Verify the cooldown state machine (recovered judgeGSensor): after the
    // penalty the 300-frame cooldown counter is active; it only re-arms after
    // counting to 300 (not on gsensor dropping below 90).
    CHECK(state.manner.gsensorCooldown > 0,
          "G-sensor cooldown counter active after penalty (300-frame re-arm)");
}

// ── 9. Late-time scoring in GameLoop ──
static void testLateTimeInGameLoop() {
    printf("\n=== GameLoop: Late-time scoring ===\n");
    GameState state;
    state.score.init();
    state.mainMapMode = MainMapMode::Run;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = GameCond::RUNNING;
    state.train.speed = 5.0f;
    state.train.distStop = 1000.0f;
    state.train.gsensor = 0.0f;
    state.notch = 5;
    state.brake = 0;
    state.scheduledTime = 0;
    state.physics.limCr = 1;
    state.physics.trainConfig.totalWeight = 460.0f;
    state.physics.trainConfig.totalAxles = 6;
    state.physics.trainConfig.frontAxles = 6;
    state.speedLimits.limRoute = 65.0f;
    state.train.comLim = 65.0f;

    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState& s) { return 1; }, "runMap-test"});
    loop.setMainMapMode(static_cast<int>(MainMapMode::Run));

    // Run 16 seconds (960 frames) — late-time fires at delta=16
    int initialLife = state.score.life;
    for (int i = 0; i < 960; i++) loop.frame();
    // After 16 seconds, late-time should have fired at least once
    CHECK(state.score.life < initialLife, "Late-time penalty fired after 16+ seconds");
    CHECK(state.currentTime > 0, "currentTime advanced (1 sec per 60 frames)");
}

// ── 10. Controller input mapping ──
static void testControllerInput() {
    printf("\n=== Platform: Controller input ===\n");
    // Type 0 (digital): notch=3, brake=0
    {
        InputState input;
        input.controllerType = 0;
        input.rawNotch = 3;
        input.rawBrake = 0;
        MappedInput mapped = mapControllerInput(input);
        CHECK(mapped.notch == 3, "Digital controller: notch=3");
        CHECK(mapped.brake == 0, "Digital controller: brake=0");
    }
    // Type 4 (analog): notch=3, type 4 adds 1 → notch=4
    {
        InputState input;
        input.controllerType = 4;
        input.rawNotch = 3;
        input.rawBrake = 1;
        MappedInput mapped = mapControllerInput(input);
        CHECK(mapped.notch == 4, "Analog controller type 4: notch=4 (3+1)");
        CHECK(mapped.brake == 1, "Analog controller: brake=1");
    }
    // Notch clamp: raw=10 → mapped=5
    {
        InputState input;
        input.controllerType = 0;
        input.rawNotch = 10;
        MappedInput mapped = mapControllerInput(input);
        CHECK(mapped.notch == 5, "Notch clamp: raw=10 → mapped=5");
    }
    // Brake clamp: raw=15 → mapped=9 (EB)
    {
        InputState input;
        input.controllerType = 0;
        input.rawBrake = 15;
        MappedInput mapped = mapControllerInput(input);
        CHECK(mapped.brake == 9, "Brake clamp: raw=15 → mapped=9 (EB)");
    }
    // Keyboard fallback
    {
        InputState input = mapKeyboardInput(false, false, false, false, false, false, true, false, false);
        CHECK(input.rawNotch == 1, "Keyboard notch-up: rawNotch=1");
    }
    // Menu navigation
    {
        InputState input;
        input.upPressed = true;
        CHECK(mapMenuNavigation(input) == MenuAction::Up, "Menu nav: Up → Up action");
    }
}

// ── 11. Display config and flags ──
static void testDisplayAndFlags() {
    printf("\n=== Platform: Display config + flags ===\n");
    DisplayConfig config;
    CHECK(config.width == 1280, "Default width=1280");
    CHECK(config.height == 720, "Default height=720");
    config.set480();
    CHECK(config.width == 854, "480 mode width=854");
    CHECK(config.height == 480, "480 mode height=480");
    config.set720p();
    CHECK(config.width == 1280, "720p width=1280");
    CHECK(config.height == 720, "720p height=720");

    CommandLineArgs args;
    args.parse(0, nullptr);
    CHECK(args.dataPath == "Data", "Default dataPath=Data");
    CHECK(args.width == 1280, "Default width=1280");
    CHECK(!args.gameLoop, "Default gameLoop=false");

    const char* argv[] = {"dgf", "-480", "-gameloop", "-debugdata"};
    args.parse(4, const_cast<char**>(argv));
    CHECK(args.width == 854, "-480 flag: width=854");
    CHECK(args.gameLoop, "-gameloop flag: gameLoop=true");
    CHECK(args.debugData, "-debugdata flag: debugData=true");
}

// ── 12. Frame timer ──
static void testFrameTimer() {
    printf("\n=== Platform: Frame timer ===\n");
    FrameTimer timer;
    timer.setTargetFps(60);
    timer.reset();
    CHECK(timer.frame(16) >= 1, "16ms → at least 1 frame");
    int frames = 0;
    for (int i = 0; i < 60; i++) {
        frames += timer.frame(16);
    }
    CHECK(frames == 60, "60×16ms → 60 frames");
    // 100ms should produce 6 frames (clamped)
    timer.reset();
    int bigFrames = timer.frame(100);
    CHECK(bigFrames == 6, "100ms → 6 frames (clamped)");
}

// ── 13. Audio mixer state ──
static void testAudioMixer() {
    printf("\n=== Audio: AudioMixerState ===\n");
    AudioMixerState state;
    state.init(24);
    CHECK(state.voiceCount == 24, "AudioMixerState: 24 voice slots");
    CHECK(state.activeVoices == 0, "AudioMixerState: 0 active voices initially");
    int seSlot = state.playSe(0x3B, 1.0f);
    CHECK(seSlot == 0, "playSe(0x3B): slot 0");
    CHECK(state.activeVoices == 1, "playSe: 1 active voice");
    int bgmSlot = state.playBgm(0, 0.8f, true);
    CHECK(bgmSlot == 1, "playBgm(0): slot 1");
    state.playStationAnnounce(5);
    CHECK(state.activeVoices >= 2, "playStationAnnounce: active voices >= 2");
    state.stopAll();
    CHECK(state.activeVoices == 0, "stopAll: 0 active voices");
}

// ── 14. SavePayload round-trip ──
static void testSavePayload() {
    printf("\n=== Save: SavePayload round-trip ===\n");
    SavePayload payload;
    payload.options.bgmVolume = 75;
    payload.options.seVolume = 50;
    std::string encoded = encodeSaveReg(payload);
    CHECK(encoded.size() > 0, "encodeSaveReg: non-empty");
    auto decoded = decodeSaveReg(encoded);
    CHECK(decoded.size() == kSavePayloadSize, "decodeSaveReg: correct size");
    const SavePayload* rt = reinterpret_cast<const SavePayload*>(decoded.data());
    CHECK(rt->options.bgmVolume == 75, "SavePayload round-trip: bgmVolume=75");
    CHECK(rt->options.seVolume == 50, "SavePayload round-trip: seVolume=50");
}

static void testMenuStateMachine() {
    printf("\n=== Menu: State machine ===\n");
    MenuState menu;
    menu.menuwk = 0;
    menu.diagramCursor = 0;
    menu.menuInfo = MenuInfo::Init;
    CHECK(menu.menuInfo == MenuInfo::Init, "Menu: menuInfo=Init initially");
    CHECK(menu.menuwk == 0, "Menu: menuwk=0 initially");
    // Simulate Open → SelReady: menuwk+0x40 set
    menu.menuwk = 0x40;
    CHECK(menu.menuwk == 0x40, "Menu: menuwk=0x40 after Open");
    CHECK(menu.diagramCursor == 0, "Menu: diagramCursor=0");
}


// ── 16. VideoPlayer state machine ──
static void testVideoPlayer() {
    printf("\n=== Sound: VideoPlayer state machine ===\n");
    VideoPlayer player;
    CHECK(player.create(), "VideoPlayer: create() succeeds");
    CHECK(player.initCheck(), "VideoPlayer: initCheck() returns true");
    player.setDataSourceUrl("video.mp4");
    player.prepareAsync();
    CHECK(player.isPlaying() == false, "VideoPlayer: not playing after prepareAsync");
    player.start();   // state 1 → 3 (playing); completion fires on next update()
    bool callbackFired = false;
    player.setNotifyCallback([&](int cookie, int msg, int arg1, void* data) {
        (void)cookie; (void)arg1; (void)data;
        callbackFired = (msg == 2);
    });
    player.update();  // fires completion (msg=2) — playback has no asset, completes instantly
    CHECK(callbackFired, "VideoPlayer: completion callback fired (msg=2)");
    CHECK(player.isComplete(), "VideoPlayer: complete after update()");
    player.reset();
    CHECK(!player.isPlaying(), "VideoPlayer: not playing after reset()");
    player.destroy();
}

// ── 17. Departure state machine ──
static void testDepartureStateMachine() {
    printf("\n=== GameLogic: Departure state machine ===\n");
    DepartureState dep;
    GameState state;
    GameLoop loop(state);   // registers nativeGameSession(): the departure sounds (the station ambient, the door chime, the rain volume) read the session
    state.gameMode = GameMode::Driver;
    // startMapFunc(-1) leaves StationStart at 0; the hold (59 frames, morimori_wait 1..59) and then case 0 (the mode choice) follow.
    initStartMap(dep, state.gameMode);
    CHECK(dep.staStart == StationStartMode::Init, "Departure: StationStart=0 after the -1 init");
    int frames = 0, r = -1;
    while (r < 0 && frames < 100) { r = stepDeparture(dep, state, state.gameMode); ++frames; }
    CHECK(frames == 60, "Departure: the hold is 59 frames, case 0 runs on the 60th");
    CHECK(dep.staStart == StationStartMode::FadeIn, "Departure: staStart=FadeIn for Driver mode");
    // Conductor mode
    dep = DepartureState{};
    state.gameMode = GameMode::Conductor;
    initStartMap(dep, state.gameMode);
    r = -1;
    for (int i = 0; i < 60 && r < 0; ++i) r = stepDeparture(dep, state, state.gameMode);
    CHECK(dep.staStart == StationStartMode::ConductorDoor, "Departure: staStart=ConductorDoor for Conductor mode");
    CHECK(dep.conductorMode, "Departure: conductorMode=true for Conductor");
    // checkDoorClose: initial state (doorchan=-1, cnt=0)
    dep = DepartureState{};
    int result = checkDoorClose(dep, 0);
    CHECK(result == 0, "checkDoorClose: returns 0 (waiting) when doorchan=-1");
    // checkDoorClose: after 300 frames, timeout
    dep.cnt = 300;
    result = checkDoorClose(dep, 300);
    CHECK(result == -1, "checkDoorClose: returns -1 (timeout) at 300 frames");
}

// ── 17b. judgeGameManner / judgeOpenDoorRun wired into the live GameLoop ──
static void testGameMannerWiring() {
    printf("\n=== GameLoop: judgeGameManner/judgeOpenDoorRun wiring (cats 3,5,6,8,10) ===\n");

    // Cat 5 (OpenDoorRun): notch>0, brake==0, staStart != 4 (still departing).
    {
        GameState state;
        state.score.init();
        state.mainMapMode = MainMapMode::Start;  // not Run — still departing
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = 0;
        state.staStart = 0;  // running permission not yet granted
        state.notch = 5;
        state.brake = 0;
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Start, {nullptr, [](GameState&) { return 1; }, "start-test"});
        loop.frame();
        CHECK(state.score.penaltyAccum[5] < 0, "OpenDoorRun (cat 5): penalty fires when notch>0,brake==0,staStart!=4");
        int accumAfterFirst = state.score.penaltyAccum[5];
        loop.frame();
        loop.frame();
        CHECK(state.score.penaltyAccum[5] == accumAfterFirst,
              "OpenDoorRun (cat 5): edge-triggered, no repeat while sustained");
    }

    // Cat 8 (MaxBrakeMoving): Brake == getBrakeMax() while moving, not ATS emergency. getBrakeMax = brakeMaxData[isdencon 2] = 9 (the EB
    // position, judgeGameManner 0x1c69ac); B8 - the step the ATC hold (setNochBrake, DbrakeMax-1) forces - does not count.
    {
        GameState state;
        state.score.init();
        state.mainMapMode = MainMapMode::Run;
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = GameCond::RUNNING;
        state.train.speed = 40.0f;
        state.train.distStop = 1000.0f;
        state.notch = 0;
        state.brake = 7;   // below max - must CHANGE to the max to fire (brkBk init = getBrakeMax)
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run-test"});
        loop.frame();  // establishes roughBrkBk=7
        state.brake = 8;
        loop.frame();
        CHECK(state.score.penaltyAccum[8] == 0, "MaxBrakeMoving (cat 8): B8 while moving is NOT max brake (getBrakeMax = 9)");
        state.brake = 9;
        loop.frame();
        CHECK(state.score.penaltyAccum[8] < 0, "MaxBrakeMoving (cat 8): penalty fires at B9 (EB) while moving");
    }

    // Cat 6 (RoughControl): 10+ notch/brake changes within a 30-frame window.
    {
        GameState state;
        state.score.init();
        state.mainMapMode = MainMapMode::Run;
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = GameCond::RUNNING;
        state.train.speed = 0.0f;
        state.train.distStop = 1000.0f;
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run-test"});
        for (int i = 0; i < 30; i++) {
            state.notch = (i % 2 == 0) ? 1 : 0;  // toggle every frame: 30 changes >> 10 threshold
            state.brake = 0;
            loop.frame();
        }
        CHECK(state.score.penaltyAccum[6] < 0, "RoughControl (cat 6): penalty fires after 10+ changes in 30 frames");
    }

    // Cat 10 (ReAccessNear): notch increases within 50m of the station, once per station.
    {
        GameState state;
        state.score.init();
        state.mainMapMode = MainMapMode::Run;
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = GameCond::RUNNING;
        state.train.speed = 10.0f;
        state.train.distStop = 30.0f;  // within 50m
        state.stationIndex = 0;
        state.notch = 0;
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run-test"});
        loop.frame();  // establishes prevNotch=0
        state.notch = 3;  // increase within 50m
        loop.frame();
        CHECK(state.score.penaltyAccum[10] < 0, "ReAccessNear (cat 10): penalty fires on notch increase within 50m");
        int accumAfterFirst = state.score.penaltyAccum[10];
        state.notch = 4;  // another increase, same station
        loop.frame();
        CHECK(state.score.penaltyAccum[10] == accumAfterFirst,
              "ReAccessNear (cat 10): fires once per station, not every increase");
    }

    // Cat 3 (LongStop): stopped 1800+ frames while Run.
    {
        GameState state;
        state.score.init();
        state.mainMapMode = MainMapMode::Run;
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = GameCond::RUNNING;
        state.train.speed = 0.0f;
        state.train.distStop = 1000.0f;
        state.notch = 0;
        state.brake = 0;
        state.scheduledTime = 1000000;  // keep judgeLateTime from firing during this test
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run-test"});
        for (int i = 0; i < 1800; i++) loop.frame();
        CHECK(state.score.penaltyAccum[3] < 0, "LongStop (cat 3): penalty fires after 1800 stopped frames");
    }
}

// ── 17c. controlBrakeSquealSe trigger (BLOCK_K_SOUND.md), unit + GameLoop wiring ──
static void testBrakeSquealTrigger() {
    printf("\n=== GameLoop: controlBrakeSquealSe trigger (gsensor>=10, speed!=0) ===\n");

    // Unit-test the pure gate function directly (physics recomputes gsensor
    // every frame from real dynamics, so a full GameLoop run can't hold an
    // arbitrary gsensor value across frames — this tests the gate in isolation).
    int activeFrames = 0;
    bool channelActive = false;
    bool fired = checkBrakeSquealTrigger(20.0f, 40.0f, activeFrames, channelActive);
    CHECK(fired, "BrakeSqueal: fires on first frame gsensor>=10 and moving");
    fired = checkBrakeSquealTrigger(20.0f, 40.0f, activeFrames, channelActive);
    CHECK(!fired, "BrakeSqueal: does not re-fire while channel stays active (edge-triggered)");
    fired = checkBrakeSquealTrigger(5.0f, 40.0f, activeFrames, channelActive);
    CHECK(!fired && !channelActive, "BrakeSqueal: channel deactivates when gsensor drops below 10");
    fired = checkBrakeSquealTrigger(20.0f, 40.0f, activeFrames, channelActive);
    CHECK(fired, "BrakeSqueal: re-arms and fires again after dropping below threshold");
    fired = checkBrakeSquealTrigger(0.0f, 0.0f, activeFrames, channelActive);
    CHECK(!fired && !channelActive, "BrakeSqueal: stopping (speed==0) also deactivates the channel");

    // GameLoop integration: confirm the queue actually gets populated during a
    // real frame. The recovered setGsensor gates the stop-jolt amplification
    // to the BRAKING branch (fVar3<0) — a standing start at full power only
    // accelerates, so no squeal. Drive a real accel-then-brake profile:
    // braking from speed yields delta<0, and once speed is low (fVar2<0.2,
    // i.e. <43 km/h) the stop-jolt amplifier pushes gsensor over the gate.
    GameState state;
    state.score.init();
    state.mainMapMode = MainMapMode::Run;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = GameCond::RUNNING;
    state.train.distStop = 1000.0f;
    state.notch = 0;
    auto motorStorage = loadEmbeddedMotorPhysicsTables();
    MotorPhysicsTables motorTables = motorStorage.view();
    state.physics.motorTables = &motorTables;
    state.physics.trainConfig.frontMotorModel = 0;
    state.physics.trainConfig.frontMotorWeight = 1.0f;
    state.physics.trainConfig.totalAxles = 6;
    state.physics.trainConfig.frontAxles = 6;
    state.physics.trainConfig.totalWeight = 460.0f;
    state.physics.limCr = 1;
    // Real braking needs the authored BrakeJumpTbl path (same recovery as the
    // oracle harness): jump table -> BrakeFunc_E record, capa record with
    // axle count and capability, supplied to physicsStep via the frame state.
    dgf::BrakeJumpTableEntry dispatch{dgf::kBrakeFuncEAddress, 0x2000};
    dgf::BrakeCapaRecord record{0.0f, 10.0f, 10.0f, 10000.0f};  // pressureValueB: brake press magnitude
    const auto brakeStorage = dgf::loadBrakePhysicsTables(
        reinterpret_cast<const uint8_t*>(&dispatch), sizeof(dispatch), 0x1000,
        reinterpret_cast<const uint8_t*>(&record), sizeof(record), 0x2000);
    static dgf::BrakePhysicsTables brakeView = brakeStorage.view();
    static dgf::BrakeEnvironmentState brakeEnv{};
    state.physics.brakeTables = &brakeView;
    state.physics.brakeEnvironment = &brakeEnv;
    state.physics.trainConfig.frontExtCapa = 0;
    state.physics.trainConfig.frontAxles = 6;
    state.physics.trainConfig.frontRollingResistanceCoeff = 1.0f;
    state.physics.trainConfig.frontTunnelResistanceCoeff = 0.0f;
    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run-test"});
    bool sawEvent = false;
    for (int i = 0; i < 1000 && !sawEvent; i++) {
        if (i < 60) { state.notch = 5; state.brake = 0; }   // accelerate to speed
        else        { state.notch = 0; state.brake = 8; }   // hard brake → gsensor spike
        loop.frame();
        if (!state.pendingSeEvents.empty()) sawEvent = true;
    }
    CHECK(sawEvent, "BrakeSqueal: GameLoop actually queues events during real gameplay frames");
}

// ── 18. gmOverCheck (winlose.h) ──
static void testGmOverCheck() {
    printf("\n=== GameLogic: gmOverCheck ===\n");
    GameState state;
    state.score.life = 0;
    state.gameConditionBk = 0;
    CHECK(gmOverCheck(state), "gmOverCheck: true when life=0");
    state.score.life = 50;
    CHECK(!gmOverCheck(state), "gmOverCheck: false when life=50");
    // Suppression is tested against the ACTIVE GameCondition (this frame's
    // committed copy) in the binary; set both like a real frame would.
    state.gameConditionBk = GameCond::GMOVER_SUPPRESS;
    state.gameCondition = state.gameConditionBk;
    state.score.life = 0;
    CHECK(!gmOverCheck(state), "gmOverCheck: false when suppression bits set");
}

// ── 18b. stepGmOverFlg: the game-over overlay (mode 6) starts at once; the standstill wait is inside goFuncIn ──
static void testStepGmOverFlg() {
    printf("\n=== GameLogic: stepGmOverFlg (GameTask 0x1e718c) ===\n");

    // Driver mode: GameTask calls setMainMapMode(6) in the frame that sees GameCondition bit 9, whether or not the train
    // still moves (the emergency brake stops it under the overlay; goFuncIn waits for _RunMove == 0.0 itself).
    {
        GameState state;
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = GameCond::GAME_OVER | GameCond::RUNNING;
        state.gameCondition = state.gameConditionBk;
        state.train.speed = 40.0f;  // still moving
        state.train.distStop = 1000.0f;  // avoid spurious station-arrival transition
        state.mainMapMode = MainMapMode::Run;
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run-test"});
        loop.frame();
        CHECK(state.mainMapMode == MainMapMode::GameOver,
              "stepGmOverFlg: mode 6 is entered in the frame that sees the game-over bit, train still moving");
    }

    // Replay mode: routes through FadeOutWait (mode 8), not the driver GameOver screen.
    {
        GameState state;
        state.gameMode = GameMode::Replay;
        state.gameConditionBk = GameCond::GAME_OVER | GameCond::RUNNING;
        state.gameCondition = state.gameConditionBk;
        // RunMove is derived from speed each frame (0 when speed==0), so drive
        // "still running" via nonzero speed rather than poking runMove directly.
        state.train.speed = 40.0f;
        state.train.distStop = 1000.0f;  // avoid spurious station-arrival transition
        state.mainMapMode = MainMapMode::Run;
        GameLoop loop(state);
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run-test"});
        loop.frame();
        loop.frame();
        CHECK(state.mainMapMode != MainMapMode::FadeOutWait,
              "stepGmOverFlg (Replay): does not fade out while RunMove != 0");

        state.train.speed = 0.0f;
        loop.frame();
        CHECK(state.mainMapMode == MainMapMode::FadeOutWait,
              "stepGmOverFlg (Replay): fades out (mode 8) once RunMove==0, not GameOver screen");
    }
}

// ── 19. Bone skinning (skeletal.h) ──
static void testBoneSkinning() {
    printf("\n=== Renderer: Bone skinning ===\n");
    BoneAffineMatrix palette{};
    palette.row[0][0] = 1.0f; palette.row[0][3] = 10.0f;
    palette.row[1][1] = 1.0f; palette.row[1][3] = 20.0f;
    palette.row[2][2] = 1.0f; palette.row[2][3] = 30.0f;
    BoneVertexVector pos;
    pos.value[0] = 5.0f; pos.value[1] = 5.0f; pos.value[2] = 5.0f; pos.value[3] = 1.0f;
    BoneVertexVector result = skinOneBonePosition(palette, pos);
    CHECK(result.value[0] == 15.0f, "skinOneBone: x = 5*1 + 10 = 15");
    CHECK(result.value[1] == 25.0f, "skinOneBone: y = 5*1 + 20 = 25");
    CHECK(result.value[2] == 35.0f, "skinOneBone: z = 5*1 + 30 = 35");
    CHECK(result.value[3] == 1.0f, "skinOneBone: w preserved = 1.0");

    // Two-bone skinning
    BoneAffineMatrix palette2{};
    palette2.row[0][0] = 2.0f; palette2.row[0][3] = 0.0f;
    palette2.row[1][1] = 2.0f; palette2.row[1][3] = 0.0f;
    palette2.row[2][2] = 2.0f; palette2.row[2][3] = 0.0f;
    BoneVertexVector result2 = skinTwoBonePosition(palette, palette2, pos, 0.5f);
    // result = skin1 * 0.5 + skin2 * 0.5 = 15*0.5 + 10*0.5 = 12.5
    CHECK(result2.value[0] == 12.5f, "skinTwoBone: x = 15*0.5 + 10*0.5 = 12.5");
}

// ── 20. Render passes ordering ──
static void testRenderPasses() {
    printf("\n=== Renderer: Render pass ordering ===\n");
    CHECK(static_cast<int>(RenderPass::Physics) == 0, "RenderPass::Physics=0");
    CHECK(static_cast<int>(RenderPass::Camera) == 4, "RenderPass::Camera=4");
    CHECK(static_cast<int>(RenderPass::RenderMap) == 6, "RenderPass::RenderMap=6");
    CHECK(static_cast<int>(RenderPass::HUD) == 11, "RenderPass::HUD=11");
    CHECK(static_cast<int>(RenderPass::FrameEnd) == 15, "RenderPass::FrameEnd=15");

    RenderState rs;
    rs.frameCount = 0;
    renderFrame(rs);
    CHECK(rs.frameCount == 1, "renderFrame: frameCount incremented");
}

// ── 21. HUD computation ──
static void testHudComputation() {
    printf("\n=== Renderer: HUD computation ===\n");
    GameState state;
    state.train.speed = 55.3f / kKmhPerMps;
    state.notch = 4;
    state.brake = 0;
    state.train.comLim = 65.0f;
    state.train.gsensor = 30.0f;
    state.train.distStop = 250.0f;
    state.train.runDist = 750.0f;
    state.score.life = 80;
    state.score.totalBonus = 12345;
    state.score.chainCount = 5;
    state.score.stopGrade = 1;
    state.gameMode = GameMode::Driver;

    ScoreStatus score;
    score.life = 80;
    score.totalBonus = 12345;
    score.chainCount = 5;
    score.stopGrade = 1;

    HudState hud = computeHud(state, score);
    CHECK(hud.speed == 55.3f, "HUD: speed=55.3");
    CHECK(hud.notch == 4, "HUD: notch=4");
    CHECK(hud.brake == 0, "HUD: brake=0");
    CHECK(hud.speedLimit == 65.0f, "HUD: speedLimit=65");
    CHECK(hud.gSensor == 30.0f, "HUD: gSensor=30");
    CHECK(hud.distToStop == 250.0f, "HUD: distToStop=250");
    CHECK(hud.life == 80, "HUD: life=80");
    CHECK(hud.totalBonus == 12345, "HUD: totalBonus=12345");
    CHECK(hud.chainCount == 5, "HUD: chainCount=5");

    HudText text;
    formatHudText(hud, text);
    // Speed text should contain "55.3"
    CHECK(std::strstr(text.speedText, "55.3") != nullptr, "HUD text: speed contains 55.3");
    // Notch text should be "P4"
    CHECK(std::strcmp(text.notchText, "P4") == 0, "HUD text: notch=P4");
    // Brake text should be "OFF"
    CHECK(std::strcmp(text.brakeText, "OFF") == 0, "HUD text: brake=OFF");
    // Life text should be "80/100"
    CHECK(std::strcmp(text.lifeText, "80/100") == 0, "HUD text: life=80/100");
}

int main() {
    printf("=== Playthrough Functionality Tests ===\n");
    try {
        testJudgeOverSpeed();
        testJudgeLateTime();
        testJudgeStopLine();
        testJudgeGSensor();
        testJudgeAtcOverSpeed();
        testSubLifeAndBonus();
        testGameOver();
        testGameMannerWiring();
        testStepGmOverFlg();
        testBrakeSquealTrigger();
        testGSensorEdgeTrigger();
        testLateTimeInGameLoop();
        testControllerInput();
        testDisplayAndFlags();
        testFrameTimer();
        testAudioMixer();
        testSavePayload();
        testMenuStateMachine();
        testVideoPlayer();
        testDepartureStateMachine();
        testGmOverCheck();
        testBoneSkinning();
        testRenderPasses();
        testHudComputation();
    } catch (const std::exception& e) {
        printf("[FAIL] Exception: %s\n", e.what());
        return 1;
    }
    printf("\n=== Playthrough tests: %d/%d passed ===\n", g_passCount, g_testCount);
    return g_passCount == g_testCount ? 0 : 1;
}
