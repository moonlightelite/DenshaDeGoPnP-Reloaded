// game_view_cant_test.cpp - locks the GameViewProc CANT step port
// (stepGameViewCant, 0x1dc5a6-0x1dcdd8) + the clean->native viewType
// mapping (viewTypeCleanToNative) (2026-08-27).
//
// Provenance (Ghidra program `dgf`, ARM:LE:32:v8; raw
// disasm_GameViewProc_1dc358.txt + GameViewProc_groundtruth.md,
// raw-verified 2026-08-27):
// * dispatch 0x1dc5a6: native VT 1 -> CANT1 (0x1dc7e0), VT 0/2 ->
//   CANT02 (0x1dc748), VT >= 3 -> EPILOGUE (no EMA, no emit).
// * the shared EMA (viewCantStep, bit-identical): f = cantDegrees *
//   0.017453294f (DAT_001dc720); runDir<0 -> f = -(f*0.5);
//   _ViewCant = (_ViewCant + _ViewCant*6 + f) * 0.125.
// * CANT02: PAUSE (GameCondition bit 1) -> rz = cantAngle + 0.0f;
//   else rz = cantAngle + _addviewcant(); rx/ry = _MainViewRot[0/1].
// * CANT1 (no gate): rx = _CockpitEyeRot[t].x + _MainViewRot[0],
//   ry = _CockpitEyeRot[t].y + _MainViewRot[1] (t = _CockpitType;
//   zero-bias for t >= 5, the documented clean-room substitute),
//   rz = cantAngle.
// * the emit: WinSetViewXYZ(win, &CameraVec0 @0x6e17fc, &CameraVec1
//   @0x6e17ec, rx, ry, rz) - the port stores the world-space form
//   (baseVector + base-space CameraVec0/1) in s.viewFinal.
//
// The EMA literals below are the exact float bits of the original's op
// order (independent of viewCantStep's implementation):
//   step(0.1f, 2.0f, +1) = 0x3dbc22d7
//   step(0.1f, 2.0f, -1) = 0x3daebb62

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...) \
 do { \
 if (!(cond)) { \
 std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
 std::printf(__VA_ARGS__); \
 std::printf("\n"); \
 g_fail++; \
 } \
 } while (0)

static uint32_t bits(float f) {
    uint32_t u; std::memcpy(&u, &f, 4);
    return u;
}

// A straight rail line, 8 points at 1.25 m pitch, CONSTANT cant 2.0 deg
// (cantDegQ8 = 512 = 2.0 * 256, the trRilGetRouteCantAngle Q8 encoding):
// sampleCantDegrees returns exactly 2.0f at dist 0 (ca + (cb-ca)*t,
// ca == cb).
static AreaRouteBinding makeCantBinding() {
    static MapData map;
    static AreaPackData area;
    map.hasRouteTable = true;
    area.railStart = 0;
    area.hasSceneryTables = true;
    area.routeTable.count = 1;
    area.routeTable.entries.assign(1, RouteTableEntry{});
    auto& r = area.routeTable.entries[0];
    r.railStartIdx = 0;
    r.railEndIdx = 7;
    r.pointCount = 8;
    r.railTagStartIdx = 0;
    r.railTagEndIdx = 7;
    area.railTable.count = 8;
    area.railTable.entries.assign(8, RailTableEntry{});
    for (int i = 0; i < 8; i++) {
        auto& e = area.railTable.entries[i];
        e.x = static_cast<float>(i) * 1.25f;
        e.cantDegQ8 = 512;   // 2.0 deg Q8
    }
    AreaRouteBinding b;
    b.lineMap = &map;
    b.activeArea = &area;
    return b;
}

static GameState makeState(const AreaRouteBinding& b) {
    GameState s;
    s.gameViewInitPending = false;   // the per-frame tests start a run that GameViewInit has already seeded (test_game_view_init covers it)
    s.route.binding = &b;
    s.route.position.routeId = 0;
    s.train.runDir = 1;
    s.cantAngle = 0.1f;
    s.viewTypeNative = 1;
    s.baseVector[0] = 10.0f;
    s.cameraVec0[0] = 1.0f; s.cameraVec0[1] = 2.0f; s.cameraVec0[2] = 3.0f;
    s.cameraVec1[0] = 4.0f; s.cameraVec1[1] = 5.0f; s.cameraVec1[2] = 6.0f;
    return s;
}

// ── 1. viewTypeCleanToNative: the documented mapping ─────────────────────
static void test_mapping() {
    CHECK(viewTypeCleanToNative(0) == 0, "clean 0 (cab) -> native 0 (the original's ViewType in the cab)");
    CHECK(GameState{}.viewTypeNative == 0, "the GameState default is the cab, native ViewType 0");
    CHECK(viewTypeCleanToNative(1) == 2, "clean 1 (overhead) -> native 2");
    for (int vt = 2; vt <= 8; vt++)
        CHECK(viewTypeCleanToNative(vt) == vt, "clean %d identity", vt);
}

// ── 2. CANT1 (native VT 1): the cab emit ─────────────────────────────────
// (2026-11-11) The EMA `(cant + cant * 6.0 + f) * 0.125` ends in a chained VMLA (round(cant + round(cant * 6)), src/graphics/vmla.h), not a fused one: the pinned bits in
// this file are the chained values (0x3dbc22d7 / 0x3daebb62; the single-rounding fmaf gave ...d6 / ...61, DGF_VMLA_FUSED=1).
static void test_cant1() {
    auto b = makeCantBinding();
    auto s = makeState(b);
    stepGameViewCant(s);
    CHECK(bits(s.cantAngle) == 0x3dbc22d7u,
          "CANT1 EMA(0.1f, 2.0f, +1) bits, got 0x%08x", bits(s.cantAngle));
    CHECK(bits(s.cantDegrees) == bits(2.0f), "cantDegrees refreshed");
    CHECK(bits(s.viewFinal.rot[0]) == bits(0.07f),
          "rx = kCockpitEyeRot[0].x + 0, got 0x%08x", bits(s.viewFinal.rot[0]));
    CHECK(bits(s.viewFinal.rot[1]) == 0u, "ry = 0 + _MainViewRot[1]");
    CHECK(bits(s.viewFinal.rot[2]) == bits(s.cantAngle), "rz = cantAngle");
    CHECK(s.viewFinal.set, "viewFinal.set");
    CHECK(bits(s.viewFinal.eye[0]) == bits(11.0f) &&
          bits(s.viewFinal.eye[1]) == bits(2.0f) &&
          bits(s.viewFinal.eye[2]) == bits(3.0f),
          "eye = baseVector + cameraVec0, got (%f,%f,%f)",
          s.viewFinal.eye[0], s.viewFinal.eye[1], s.viewFinal.eye[2]);
    CHECK(bits(s.viewFinal.look[0]) == bits(14.0f) &&
          bits(s.viewFinal.look[1]) == bits(5.0f) &&
          bits(s.viewFinal.look[2]) == bits(6.0f),
          "look = baseVector + cameraVec1, got (%f,%f,%f)",
          s.viewFinal.look[0], s.viewFinal.look[1], s.viewFinal.look[2]);
}

// ── 3. CANT1 reverse: the -(f*0.5) halve ─────────────────────────────────
static void test_cant1_reverse() {
    auto b = makeCantBinding();
    auto s = makeState(b);
    s.train.runDir = -1;
    stepGameViewCant(s);
    CHECK(bits(s.cantAngle) == 0x3daebb62u,
          "CANT1 EMA(0.1f, 2.0f, -1) bits, got 0x%08x", bits(s.cantAngle));
}

// ── 4. CANT02 (native VT 2): the outer emit, non-paused ──────────────────
static void test_cant02() {
    auto b = makeCantBinding();
    auto s = makeState(b);
    s.viewTypeNative = 2;
    nativeGameSession() = &s;   // _addviewcant reads the session
    // runMove = 0 -> _addviewcant returns exactly 0.0f (deterministic:
    // x = 0, wave(0,0,200) = 0, comp stays 0), so rz == cantAngle. The
    // getRand(2) path may add a nondeterministic extra cnt increment, so
    // only the call + the rem==0 cycle setting are asserted.
    stepGameViewCant(s);
    CHECK(bits(s.cantAngle) == 0x3dbc22d7u, "CANT02 EMA bits");
    CHECK(bits(s.viewFinal.rot[2]) == bits(s.cantAngle),
          "rz = cantAngle + _addviewcant(0) == cantAngle (runMove 0)");
    CHECK(bits(s.viewFinal.rot[0]) == 0u, "rx = _MainViewRot[0] = 0");
    CHECK(bits(s.viewFinal.rot[1]) == 0u, "ry = _MainViewRot[1] = 0");
    CHECK(s.addviewcantCnt >= 1,
          "the _addviewcant call advanced cnt, got %d", s.addviewcantCnt);
    CHECK(s.addviewcantCycle == 200,
          "the _addviewcant rem==0 branch set cycle, got %d",
          s.addviewcantCycle);
    nativeGameSession() = nullptr;
}

// ── 5. CANT02 paused: the 0.0f roll, no _addviewcant call ────────────────
static void test_cant02_paused() {
    auto b = makeCantBinding();
    auto s = makeState(b);
    s.viewTypeNative = 2;
    s.gameCondition = GameCond::PAUSE;
    nativeGameSession() = &s;
    stepGameViewCant(s);
    CHECK(bits(s.cantAngle) == 0x3dbc22d7u, "CANT02 EMA bits (paused)");
    CHECK(bits(s.viewFinal.rot[2]) == bits(s.cantAngle),
          "rz = cantAngle + 0.0f");
    CHECK(s.addviewcantCnt == 0,
          "the PAUSE branch skips _addviewcant, got %d", s.addviewcantCnt);
    nativeGameSession() = nullptr;
}

// ── 6. VT >= 3 (EPILOGUE): no EMA, no emit; cantDegrees refreshed ────────
static void test_epilogue() {
    auto b = makeCantBinding();
    auto s = makeState(b);
    s.viewTypeNative = 8;
    stepGameViewCant(s);
    CHECK(bits(s.cantAngle) == bits(0.1f), "no EMA at VT 8");
    CHECK(!s.viewFinal.set, "no emit at VT 8 (stale set cleared)");
    CHECK(bits(s.cantDegrees) == bits(2.0f),
          "cantDegrees refreshed at VT 8");
    s.viewTypeNative = 3;
    s.viewFinal.set = true;
    stepGameViewCant(s);
    CHECK(bits(s.cantAngle) == bits(0.1f), "no EMA at VT 3");
    CHECK(!s.viewFinal.set, "VT 3 clears a stale viewFinal.set");
}

// ── 7. out-of-domain cockpit type: the zero-bias ─────────────────────────
static void test_cockpit_ood() {
    auto b = makeCantBinding();
    auto s = makeState(b);
    s.trainHType = 5;   // past the authored 5 entries
    stepGameViewCant(s);
    CHECK(bits(s.viewFinal.rot[0]) == 0u,
          "rx = 0 (zero-bias) + _MainViewRot[0] for t = 5");
    CHECK(bits(s.viewFinal.rot[1]) == 0u, "ry = 0 for t = 5");
    CHECK(bits(s.cantAngle) == 0x3dbc22d7u, "EMA unaffected by t");
}

// ── 8. no binding: nothing moves ─────────────────────────────────────────
static void test_no_binding() {
    auto b = makeCantBinding();
    auto s = makeState(b);
    s.route.binding = nullptr;
    s.viewFinal.set = true;   // stale
    stepGameViewCant(s);
    CHECK(bits(s.cantAngle) == bits(0.1f), "no EMA without a binding");
    CHECK(bits(s.cantDegrees) == 0u,
          "no cantDegrees refresh without a binding");
    CHECK(s.viewFinal.set, "no CANT dispatch without a route");
}

// ── GameViewProc head/dispatch locks (brief tests 1,2,7,8,9,10) ────────────
// Test 1+2: the head gate unsignedness + the macro re-resolution.
static void test_head_dispatch() {
    // VT 0 (outside {2,3}): no macro consult, no rewrite.
    {
        GameState s;
        s.viewTypeNative = 0; s.viewMacroID = 0; s.viewMacroList = nullptr;
        s.cameraScale = 2.0f;
        gameViewHeadDispatch(s);
        CHECK(s.viewTypeNative == 0, "VT 0: no macro consult, no rewrite");
    }
    // VT 3, macro word == 0 -> VT=2.
    {
        GameState s;
        s.viewTypeNative = 3; s.viewMacroID = 1; s.cameraScale = 2.0f;
        static short list[0x30/2 * 2] = {};
        list[1*15 + 1] = 0;  // word2 of entry 1 = 0
        s.viewMacroList = list;
        gameViewHeadDispatch(s);
        CHECK(s.viewTypeNative == 2, "macro 0 -> ViewType = 2");
    }
    // VT 2, macro word != 0 -> VT=3.
    {
        GameState s;
        s.viewTypeNative = 2; s.viewMacroID = 1; s.cameraScale = 2.0f;
        static short list[0x30/2 * 2] = {};
        list[1*24 + 1] = 7;  // word2 of entry 1 (stride 0x30 = 24 shorts) != 0
        s.viewMacroList = list;
        gameViewHeadDispatch(s);
        CHECK(s.viewTypeNative == 3, "macro != 0 -> ViewType = 3");
    }
}

// Test 7: the denkey hold decode (pure function).
static void test_denkey_holds() {
    // flag 0x80000: step = (target - i) >> 5.
    float h = denkeyHoldDecode(0x80000u, -128.0f, false);
    CHECK(h == -124.0f, "bit19: step (-256 - (-128))>>5 = -4 -> -124");
    // flag 0x4000 overrides the target to +256.
    h = denkeyHoldDecode(0x80000u | 0x4000u, 0.0f, false);
    CHECK(h == 8.0f, "bit18: target +256, step 256>>5 = 8");
    // No bit19: step = (0 - i) >> 2 (useShift5 false).
    h = denkeyHoldDecode(0u, -16.0f, false);
    CHECK(h == -12.0f, "normal: (0-(-16))>>2 = 4 -> -12");
    // r1 != 0 -> >>5 shape (useShift5 true): 16>>5 = 0 -> step 0 -> creep.
    h = denkeyHoldDecode(0u, -16.0f, true);
    CHECK(h == -15.0f, "shift5 zero step: creep -1 toward 0");
    // At target: hold unchanged.
    h = denkeyHoldDecode(0u, 0.5f, false);
    CHECK(h == 0.5f, "at target: hold unchanged");
}

// Test 8: WIDE_EMA — gain, clamps, and the resume band.
static void test_wide_ema() {
    // Gain: decay += hold * 7.669904152862728e-05.
    float d = 0.0f, h = 1000.0f;
    bool done = wideEmaStep(d, h, false);
    CHECK(bits(d) == bits(1000.0f * 7.669904152862728e-05f), "wide: the gain step");
    CHECK(!done, "wide: hold != 0 -> not resumed");
    // ry clamp at ±pi/6 zeroes the hold.
    d = 0.6f; h = 1.0f;
    done = wideEmaStep(d, h, false);
    CHECK(bits(d) == bits(0.5235987901687622f), "wide ry: clamp +pi/6");
    CHECK(h == 0.0f, "wide ry: clamped -> hold zeroed");
    // rx clamp [-pi/6, +pi/9].
    d = 0.5f; h = 1.0f;
    wideEmaStep(d, h, true);
    CHECK(bits(d) == bits(0.3490658700466156f), "wide rx: clamp +pi/9");
    d = -0.6f; h = 1.0f;
    wideEmaStep(d, h, true);
    CHECK(bits(d) == bits(-0.5235987901687622f), "wide rx: clamp -pi/6");
    // Resume: holds 0, decay inside the band.
    d = 0.01f; h = 0.0f;
    CHECK(wideEmaStep(d, h, false), "wide: inside band + holds 0 -> resume");
    d = 0.2f; h = 0.0f;
    CHECK(!wideEmaStep(d, h, false), "wide: outside band -> no resume");
    d = 0.1f; h = 0.0f;
    CHECK(!wideEmaStep(d, h, true), "wide rx: 0.1 rad > 5deg band -> no resume");
    d = 0.05f; h = 0.0f;
    CHECK(wideEmaStep(d, h, true), "wide rx: 0.05 rad (~2.9deg) inside 5deg -> resume");
}

// Test 9+10: the playKey 16-byte reset + the sway ratchet, through GameViewProc.
static void test_gvp_sway_playkey() {
    AreaRouteBinding b = makeCantBinding();
    // Test 10: the ratchet — trainsway rises to the band and NEVER falls.
    {
        GameState s = makeState(b);
        s.viewTypeNative = 0;
        s.route.position.dist = 1.0f;   // 1 m into the route: the sway/cant part of GameViewProc must not need a sample 5 m behind
        s.train.runMove = 0.5f;                    // |0.5*216|-40 = 68 -> clamp 30 -> 0.030
        GameViewProc(s);
        const float band30 = 30.0f * 0.001f;       // the pool-0.001 vmul form
        CHECK(bits(s.trainsway.sway) == bits(band30), "sway: band = min(30, max(0, 68))*0.001");
        s.train.runMove = 0.0f;                    // band 0 this frame
        GameViewProc(s);
        CHECK(bits(s.trainsway.sway) == bits(band30), "sway ratchet: never pulled down");
    }
    // Test 9: playKey bit 0x10000 zeroes ALL 16 bytes of _MainViewRot.
    {
        GameState s = makeState(b);
        s.viewTypeNative = 4;                       // the D block
        s.mainViewRot[0] = 1.0f; s.mainViewRot[1] = 2.0f;
        s.mainViewRot[2] = 3.0f; s.mainViewRot[3] = 4.0f;
        s.playKey = 0x10000u;
        GameViewProc(s);
        CHECK(s.mainViewRot[0] == 0.0f && s.mainViewRot[1] == 0.0f &&
              s.mainViewRot[2] == 0.0f && s.mainViewRot[3] == 0.0f,
              "playKey 0x10000: all 4 floats zeroed (vst1.32 {d16,d17})");
    }
}

// Test 11: the cab roll (cant EMA) keeps running in the first 5 m of a route. GameViewProc used to RETURN when its sample 5 m behind the run
// position failed (dist - 5 < 0, the single-route sampler refuses negatives), skipping the cant EMA: the roll froze for 5 m at every route
// start and caught up afterwards (the roll jerk at the route joins of a banked curve).
static void test_cant_runs_at_route_start() {
    AreaRouteBinding b = makeCantBinding();
    GameState s = makeState(b);
    s.viewTypeNative = 0;
    s.cantAngle = 0.0f;
    s.route.position.dist = 1.0f;
    GameViewProc(s);
    CHECK(s.cantAngle > 0.0f, "cant EMA must advance 1 m into a route (got %f)", s.cantAngle);
    CHECK(bits(s.cantDegrees) == bits(2.0f), "cantDegrees sampled at 1 m");
    const float first = s.cantAngle;
    GameViewProc(s);
    CHECK(s.cantAngle > first, "and keep converging (%f -> %f)", first, s.cantAngle);
}

// Test 12: the sway oscillators (GameViewProc 0x1dca7e..0x1dcb04), independent re-derivation with doubles.
//   osc2 (C) after set_cantrange: amp 0.13, out 0, phase 0; out += (amp*sin((phase-5000)*3.14/5000) - out)*0.3 per frame (period 10000, step 100);
//   after 100 frames the phase wraps and the amplitude halves (0.065), after 200 it is 0.0325 < 0.05 -> 0 and the oscillator is off.
static void test_sway_oscillators() {
    AreaRouteBinding b = makeCantBinding();
    {
        GameState s = makeState(b);
        s.trainsway.amp2 = 0.13f;
        double out = 0.0, amp = 0.13;
        int phase = 0;
        float maxY = 0.0f;
        for (int i = 0; i < 100; i++) {
            gameViewSwayStep(s);
            const double f = amp * std::sin((phase - 5000) * 3.14 / 5000.0);
            phase += 100;
            out += (f - out) * 0.3;
            CHECK(std::fabs(s.swayOffset[1] - out) < 1e-5, "osc C frame %d: %.7f vs %.7f", i, s.swayOffset[1], out);
            CHECK(s.swayOffset[0] == 0.0f && s.swayOffset[2] == 0.0f, "only y");
            if (std::fabs(s.swayOffset[1]) > maxY) maxY = std::fabs(s.swayOffset[1]);
        }
        CHECK(s.trainsway.phase2 == 0, "phase wraps after 100 frames, got %d", s.trainsway.phase2);
        CHECK(bits(s.trainsway.amp2) == bits(0.13f * 0.5f), "amplitude x0.5 per period, got %f", s.trainsway.amp2);
        CHECK(maxY > 0.1f && maxY < 0.13f, "peak output near the amplitude (%f)", maxY);
        for (int i = 0; i < 100; i++) gameViewSwayStep(s);
        CHECK(s.trainsway.amp2 == 0.0f, "0.0325 < 0.05 -> the oscillator is off, got %f", s.trainsway.amp2);
        gameViewSwayStep(s);
        CHECK(s.swayOffset[1] == 0.0f, "a finished oscillator adds nothing (stale out %f not applied)", s.trainsway.out2);
    }
    {   // osc A: the speed-driven x oscillator: period 12000, step 750 (16 frames), x0.15 per period
        GameState s = makeState(b);
        s.trainsway.sway = 0.03f;
        for (int i = 0; i < 16; i++) gameViewSwayStep(s);
        CHECK(s.trainsway.phase1 == 0, "osc A wraps after 16 frames, got %d", s.trainsway.phase1);
        CHECK(s.trainsway.sway == 0.0f, "0.03*0.15 = 0.0045 < 0.05 -> off, got %f", s.trainsway.sway);
    }
    {   // osc B: raised by _settrainsway_val only, adds to y together with C
        GameState s = makeState(b);
        s.trainsway.amp3 = 0.2f;
        s.trainsway.amp2 = 0.1f;
        gameViewSwayStep(s);
        const double fB = 0.2 * std::sin(-5000 * 3.14 / 5000.0), fC = 0.1 * std::sin(-5000 * 3.14 / 5000.0);
        CHECK(std::fabs(s.swayOffset[1] - (fC * 0.3 + fB * 0.3)) < 1e-6, "B + C add on y: %.7f", s.swayOffset[1]);
        s.trainsway.amp3 = -1.0f;
        gameViewSwayStep(s);
        CHECK(s.trainsway.amp3 == 0.0f, "a negative osc B amplitude is cleared first (0x1dcaa4)");
    }
    {   // set_cantrange / _settrainsink_val / _settrainsway_val reach the oscillators (they wrote unused fields before)
        GameState s = makeState(b);
        GameState* prev = nativeGameSession();
        nativeGameSession() = &s;
        set_cantrange(0);
        CHECK(bits(s.trainsway.amp2) == 0x3e051eb8u && s.trainsway.out2 == 0.0f && s.trainsway.phase2 == 0, "set_cantrange: osc C = 0x3e051eb8");
        _settrainsink_val(0.5f);
        CHECK(s.trainsway.amp2 == 0.5f, "_settrainsink_val -> osc C amplitude");
        _settrainsway_val(0.25f, 0.5f);
        CHECK(s.trainsway.sway == 0.25f && s.trainsway.amp3 == 0.5f, "_settrainsway_val raises osc A / osc B");
        _settrainsway_val(0.1f, 0.1f);
        CHECK(s.trainsway.sway == 0.25f && s.trainsway.amp3 == 0.5f, "...and only raises");
        nativeGameSession() = prev;
    }
}

// Test 13: the cab is native ViewType 0, whose CANT02 emit adds _addviewcant's rocking to _ViewCant (0x1dcd10): the roll the draw gets is
// viewFinal.rot[2] = cantAngle + comp_addviewcant, the cockpit eye rotation is NOT added, and a paused frame neither rocks nor consumes
// _addviewcant's state (cnt) or the global random sequence.
static void test_cab_vt0_roll() {
    AreaRouteBinding b = makeCantBinding();
    GameState s = makeState(b);
    s.viewTypeNative = 0;
    s.route.position.dist = 1.0f;
    s.train.runMove = 0.2f;            // 43.2 km/h: cantRange (x-10)*0.00011428572 = 3.79e-3 rad at the cycle start
    nativeGameSession() = &s;
    std::srand(1);
    float peak = 0.0f;
    int nonzero = 0;
    for (int i = 0; i < 700; i++) {
        GameViewProc(s);
        CHECK(s.viewFinal.set, "frame %d: viewFinal.set", i);
        CHECK(bits(s.viewFinal.rot[2]) == bits(s.cantAngle + cabRollRocking(s.addviewcantComp)), "frame %d: rz = cantAngle + comp_addviewcant (the draw's share by policy)", i);
        CHECK(bits(s.viewRoll()) == bits(s.viewFinal.rot[2]), "frame %d: viewRoll() is the emitted rz", i);
        CHECK(bits(s.viewFinal.rot[0]) == 0u && bits(s.viewFinal.rot[1]) == 0u, "frame %d: no _CockpitEyeRot at ViewType 0", i);
        if (std::fabs(s.addviewcantComp) > peak) peak = std::fabs(s.addviewcantComp);
        if (s.addviewcantComp != 0.0f) nonzero++;
    }
    CHECK(peak > 1.0e-3f && peak < 4.0e-3f, "the rocking peaks inside the cycle's cantRange (%g)", peak);
    CHECK(nonzero > 500, "the rocking is on in %d of 700 frames", nonzero);
    CHECK(s.addviewcantCnt >= 700 && s.addviewcantCnt <= 1400, "cnt advanced 1 or 2 per frame: %d", s.addviewcantCnt);
    // paused: no rocking, no cnt, no random draw
    const int cnt = s.addviewcantCnt;
    s.gameCondition = GameCond::PAUSE;
    std::srand(5);
    const int expect = std::rand();
    std::srand(5);
    GameViewProc(s);
    CHECK(s.addviewcantCnt == cnt, "paused: cnt unchanged");
    CHECK(bits(s.viewFinal.rot[2]) == bits(s.cantAngle + 0.0f), "paused: rz = cantAngle + 0.0");
    CHECK(std::rand() == expect, "paused: the global random sequence is not advanced");
    nativeGameSession() = nullptr;
}

// Test 14: a standstill adds exactly 0.0 (x = 0 -> cantRange 0 -> every wave sample 0): the standstill cab frames stay bit-identical to the
// ones without the rocking (the Osaki gate frame), whatever the random draws do to cnt.
static void test_cab_vt0_roll_standstill() {
    AreaRouteBinding b = makeCantBinding();
    GameState s = makeState(b);
    s.viewTypeNative = 0;
    s.route.position.dist = 1.0f;
    s.train.runMove = 0.0f;
    nativeGameSession() = &s;
    for (int i = 0; i < 1200; i++) {
        GameViewProc(s);
        CHECK(s.addviewcantComp == 0.0f, "standstill frame %d: comp = %g", i, s.addviewcantComp);
        CHECK(s.viewFinal.rot[2] == s.cantAngle, "standstill frame %d: rz = cantAngle exactly", i);
    }
    nativeGameSession() = nullptr;
}

// Test 15: GameViewInit 0x1dc2ac (Ghidra + Binary Ninja): at the run's first view frame the view cant is SEEDED with the start position's
// cant (halved and negated when RunDir < 0) instead of ramping in from the previous run's value, _CameraVec and _MainViewRot are zeroed,
// and _addviewcant's ril_point / cant_comprange / addviewcant / cnt restart (cycle and comp_addviewcant are left alone).
static void test_game_view_init() {
    AreaRouteBinding b = makeCantBinding();
    for (int dir : {1, -1}) {
        GameState s = makeState(b);
        s.gameViewInitPending = true;
        s.viewTypeNative = 0;
        s.train.runDir = dir;
        s.route.position.dist = 1.0f;
        s.cantAngle = 0.5f;                       // the previous run's cant
        s.mainViewRot[0] = 1.0f; s.mainViewRot[3] = 4.0f;
        s.addviewcantCnt = 77; s.addviewcantRilPoint = 1; s.addviewcantCantRange = 0.3f; s.addviewcantVal = 0.2f;
        s.addviewcantComp = 0.01f; s.addviewcantCycle = 100;
        nativeGameSession() = &s;
        GameViewProc(s);
        float f = 2.0f * 0.01745329424738884f;
        if (dir < 0) f = -(f * 0.5f);
        CHECK(!s.gameViewInitPending, "run %d: GameViewInit ran once", dir);
        CHECK(std::fabs(s.cantAngle - f) < 1.0e-6f, "run dir %d: _ViewCant seeded with the start cant %g, got %g", dir, f, s.cantAngle);
        CHECK(s.mainViewRot[0] == 0.0f && s.mainViewRot[3] == 0.0f, "_MainViewRot zeroed");
        CHECK(s.addviewcantCnt >= 1 && s.addviewcantCnt <= 2, "cnt restarted at 0 (1 or 2 after the frame), got %d", s.addviewcantCnt);
        CHECK(bits(s.addviewcantComp) == bits(0.01f + (0.0f - 0.01f) * 0.2f), "comp_addviewcant is not reset (decays by 0.2): %g", s.addviewcantComp);
        const int cnt1 = s.addviewcantCnt;
        s.cantAngle = 0.25f;
        GameViewProc(s);
        CHECK(s.cantAngle != f && s.addviewcantCnt > cnt1, "run %d: only the first view frame of a run initialises", dir);
        nativeGameSession() = nullptr;
    }
}

// Test 16: the host policy for the rocking in the draw's roll (cabRollDrawnFor; the logic always runs _addviewcant): on in real-time play, off in
// the fixed-step lanes, DGF_CAB_ROLL decides explicitly. The process-wide switch itself is read once from the environment (the unit tests run
// without DGF_FIXED_DT_MS / DGF_CAB_ROLL, so test_cab_vt0_roll above sees the rocking).
static void test_cab_roll_policy() {
    CHECK(cabRollDrawnFor(nullptr, nullptr), "unset, real time: drawn");
    CHECK(cabRollDrawnFor(nullptr, "0"), "unset, DGF_FIXED_DT_MS=0: drawn");
    CHECK(!cabRollDrawnFor(nullptr, "33"), "unset, DGF_FIXED_DT_MS=33: not drawn");
    CHECK(!cabRollDrawnFor("", "100"), "empty DGF_CAB_ROLL counts as unset");
    CHECK(cabRollDrawnFor("1", "33"), "DGF_CAB_ROLL=1 forces it on in a fixed-step lane");
    CHECK(!cabRollDrawnFor("0", nullptr), "DGF_CAB_ROLL=0 forces it off in real time");
    CHECK(bits(cabRollRocking(0.0f)) == 0u, "no rocking stays +0.0");
}

int main() {
    test_cab_roll_policy();
    test_game_view_init();
    test_cab_vt0_roll();
    test_cab_vt0_roll_standstill();
    test_cant_runs_at_route_start();
    test_sway_oscillators();
    test_mapping();
    test_head_dispatch();
    test_denkey_holds();
    test_wide_ema();
    test_gvp_sway_playkey();
    test_cant1();
    test_cant1_reverse();
    test_cant02();
    test_cant02_paused();
    test_epilogue();
    test_cockpit_ood();
    test_no_binding();
    if (g_fail) {
        std::printf("game_view_cant_test: %d FAILURES\n", g_fail);
        return 1;
    }
    std::printf("game_view_cant_test: all passed\n");
    return 0;
}
