// weather_test.cpp — FallRain family port tests: InitFallRain/EndFallRain/
// RestartFallRain/On/Off + DispFallRain's per-frame driver (zone lookup over
// the embedded rain_tbl/zone tables, intensity ramp, 4-state particle
// dispatch, live-count caps, direction counter balance, streak angle, fog
// alpha gate). Pure state-machine work — no GL/audio device involved, so the
// tests run in any build (DGF_NO_RENDER included).

#include "../src/gamelogic/game_loop.h"
#include "../src/render/weather.h"
#include "../src/platform/sdl2_platform.h"   // FrameTimer (the main loop's sim-frame accumulator)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace dgf;

static int g_checks = 0;

static void check(bool cond, const char* what) {
    g_checks++;
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}

// Scripted RNG: return 0 for every bound (spawn gates getRand(5)==0 etc.;
// spawn math fully deterministic: baseZ = 5.5, baseY = camY+5, fallSpeed
// exact -0.4 / -0.2).
static int zeroRand(int) { return 0; }

static void resetAll() {
    wea::setRng(zeroRand);
    wea::setActive(0);
    wea::rainOn = -1;
    wea::zoneOn = -1;
    wea::intensity = 0;
    wea::rainLive = wea::fogLive = 0;
    wea::rainDirCnt[0] = wea::rainDirCnt[1] = 0;
    wea::fogDirCnt[0] = wea::fogDirCnt[1] = 0;
    wea::lagX = wea::lagY = wea::lagZ = 0.0f;
    wea::streakAngle = 0.0f;
    wea::lineState = 0;
    wea::lastRunDist = 0.0f;
    wea::rainfallVec[0] = wea::rainfallVec[1] = wea::rainfallVec[2] = 0.0f;
    // The camera block the spawn handlers read (DispRain_init / DispFog_init: camera+0x30 view, camera+0x20 eye): the identity view at the origin with eye y 1.5, so the spawn math
    // stays hand-checkable (position = eye + R * (0, 0, d))
    {
        const float view[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        const float eye[3] = {0.0f, 1.5f, 0.0f};
        wea::publishCamera(view, eye);
    }
    wea::saveViewMode = -1;
    wea::g_objCount = 0;
    for (auto& s : wea::raininf) s = wea::RainSlot{};
    for (auto& s : wea::foginf) s = wea::RainSlot{};
    GameState* gs = nativeGameSession();
    if (gs) {
        gs->userViewType = 0;
        gs->train.runDir = 1.0f;
        gs->train.runMove = 1.0f;
        gs->train.runDist = 0.0f;
        gs->distNext = 1000.0f;
        gs->diagramIndex = 1;                       // -> diagram id 2 (A02)
        gs->route.hasPositionXYZ = true;
        gs->route.positionXYZ[0] = gs->route.positionXYZ[1] =
            gs->route.positionXYZ[2] = 0.0f;
    }
}

int main() {
    GameState gs;
    GameLoop loop(gs);   // registers nativeGameSession
    resetAll();

    // ── 1. InitFallRain: inactive (no RainPdbctl) → everything off ──
    wea::setActive(0);
    InitFallRain();
    check(wea::rainOn == -1 && wea::zoneOn == -1, "init without pdb keeps flags off (-1)");
    check(wea::g_objCount == 0, "no objects created without pdb gate");

    // ── 2. InitFallRain: active + metadata >= 2 → pools live, rain on ──
    resetAll();
    wea::setActive(1);
    InitFallRain();
    check(wea::rainOn == 1 && wea::zoneOn == 1, "init sets both active flags to 1");
    check(wea::g_objCount == 10, "init opens 10 particle objects (4 rain + 6 fog)");
    check(wea::rainLive == 0 && wea::fogLive == 0, "live counters start at zero");
    check(wea::intensity == 0, "intensity starts at zero");
    check(wea::saveViewMode == -1, "SaveViewMode primed for first view change");
    bool allPending = true;
    for (auto& s : wea::raininf) if (s.state != 1) allPending = false;
    for (auto& s : wea::foginf) if (s.state != 1) allPending = false;
    check(allPending, "all slots spawn-pending (state 1) after init");

    // ── 3. InitFallRain: metadata < 2 disables the whole system ──
    resetAll();
    wea::setActive(1);
    wea::setRainMeta(1);
    InitFallRain();
    check(wea::rainOn == -1 && wea::zoneOn == -1 && wea::g_objCount == 0,
          "diagram metadata < 2 disables rain");
    wea::setRainMeta(2);
    resetAll();
    wea::setActive(1);
    InitFallRain();

    // ── 4. Intensity ramp + spawn caps (cab view, rainOn=1) ──
    // Rain spawns 1+2 — then the countSum==2 gate blocks while the intensity
    // ramps — and resumes at the intensity cap, to the 4-slot cap. Fog spawns
    // freely to its 6-slot cap.
    for (int i = 0; i < 19; ++i) DispFallRain();
    check(wea::intensity == 0x13, "intensity ramps by one per frame");
    check(wea::rainLive == 2, "rain spawn gated at 2 during the intensity ramp");
    check(wea::fogLive == 6, "fog live count caps at 6");
    DispFallRain();   // intensity reaches 0x14 -> the count-sum gate opens
    check(wea::intensity == 0x14, "intensity ramps to cap 0x14 while active");
    check(wea::rainLive == 4, "rain live count caps at 4 once intensity saturates");
    check(wea::rainDirCnt[0] == 2 && wea::rainDirCnt[1] == 2,
          "rain direction counters balanced by the spawn picker");
    check(wea::fogDirCnt[0] == 3 && wea::fogDirCnt[1] == 3,
          "fog direction counters balanced (6 spawns, rand(2)==0 first -> dir1)");
    check(std::fabs(wea::raininf[0].baseZ - 5.5f) < 1e-5f,
          "drop spawns at view-space Z 5.5 (camera matrix result)");
    bool rainVisible = true, fogVisible = true;
    for (auto& s : wea::raininf) if ((s.obj->attrs & wea::kAttrHide) != 0) rainVisible = false;
    for (auto& s : wea::foginf) if ((s.obj->attrs & wea::kAttrHide) != 0) fogVisible = false;
    check(rainVisible, "all raindrops un-hidden after spawn (cab view)");
    check(fogVisible, "fog patches visible in cab view while falling");

    // ── 5. Lean, parallax drift + streak angle from the route delta ──
    {
        const wea::RainSlot& r = wea::raininf[0];
        check(r.state == 2, "raindrop state 2 while falling");
        check(std::fabs(r.obj->rot[0] - 1.5f) < 1e-5f,
              "raindrop lean uses clamped runMove*1.5 (cab view)");
        gs.route.positionXYZ[0] = 3.0f;
        gs.route.positionXYZ[2] = 4.0f;   // route delta vs zero lag vector
        DispFallRain();
        // 0x1cb60c: blx __atan2f_finite with s0 = lag x, s1 = lag z (hard-float ABI: atan2f(y = s0, x = s1)): atan2(lagX, lagZ), and lag z when both are zero
        check(wea::streakAngle == std::atan2(3.0f, 4.0f),
              "streak angle = atan2(dx, dz) of the route delta (DispFallRain 0x1cb60c)");
        check(std::fabs(wea::raininf[0].driftX + 1.5f) < 1e-5f,
              "driftX halves the lagged motion delta (-3.0 * 0.5)");
        check(std::fabs(wea::raininf[0].driftZ + 2.0f) < 1e-5f,
              "driftZ halves the lagged motion delta (-4.0 * 0.5)");
        gs.route.positionXYZ[0] = gs.route.positionXYZ[2] = 0.0f;
        DispFallRain();
        check(wea::streakAngle == std::atan2(-3.0f, -4.0f),
              "negative route delta mirrors the streak angle");
        DispFallRain();
        check(wea::streakAngle == 0.0f, "streak angle zeroes with no delta");
    }

    // ── 6. Fog alpha gate: distNext < 250 → lineState 0 → fog alpha 0 ──
    gs.distNext = 100.0f;
    DispFallRain();
    check(wea::lineState == 0, "near-station distNext forces lineState 0");
    check(wea::foginf[0].obj->rgba[3] == 0, "fog alpha 0 near a station");
    gs.distNext = 1000.0f;
    gs.train.runDist = 150.0f;   // >= 100m past lastRunDist
    DispFallRain();
    check(wea::lineState == 1, "moved >= 100m sets lineState 1");
    check(wea::foginf[0].obj->rgba[3] == 1, "fog alpha 1 while moving away");

    // ── 7. Expiry: drops fall past targetExtent → state 3 → erase → reuse ──
    OffFallRain();   // spawn gate blocks while the intensity ramps down
    int guard = 0;
    while ((wea::rainLive > 0 || wea::fogLive > 0) && guard++ < 100000)
        DispFallRain();
    check(guard < 100000, "all particles eventually expire (no respawn while off)");
    check(wea::rainLive == 0 && wea::fogLive == 0, "live counters drained after expiry");
    check(wea::rainDirCnt[0] == 0 && wea::rainDirCnt[1] == 0,
          "direction counters drained with live counts");
    DispFallRain();   // expired (state 3) slots erase -> spawn-pending
    bool erased = true;
    for (auto& s : wea::raininf)
        if (s.state != 1 || (s.obj->attrs & wea::kAttrHide) == 0) erased = false;
    // Fog parity with the original's cab-view loop: erased fog is *not*
    // re-hidden (the spawn attempt fails while off and the loop unhides the
    // zero-position patch — it is invisible regardless).
    for (auto& s : wea::foginf)
        if (s.state != 1 || (s.obj->attrs & wea::kAttrHide) != 0) erased = false;
    check(erased, "expired slots erase back to spawn-pending (rain hidden)");
    check(wea::g_objCount == 10, "particle objects are reused, not leaked");

    // ── 8. Off/On transitions re-arm the intensity ramp ──
    OnFallRain();
    check(wea::rainOn == 1 && wea::intensity == 0,
          "OnFallRain re-arms and resets the ramp");
    for (int i = 0; i < 40; ++i) DispFallRain();
    check(wea::intensity == 0x14, "intensity re-ramps after OnFallRain");
    OffFallRain();
    for (int i = 0; i < 40; ++i) DispFallRain();
    check(wea::intensity == 0, "intensity ramps down to zero while inactive");

    // ── 9. Zone walk: outer view consults rain_tbl + the real zone lists ──
    gs.userViewType = 1;                  // outer view
    gs.diagramIndex = 1;                  // diagram id 2 (A02)
    gs.train.runDir = 1.0f;
    gs.train.runDist = 0.0f;
    wea::saveViewMode = -1;
    wea::zoneOn = -1;
    DispFallRain();                       // first non-cab frame walks zones
    check(wea::saveViewMode == 1, "SaveViewMode latches the outer view");
    // A02's list (verbatim 0x5bc590) has no zone below railTag 0, and the
    // slice feeds _MainRailTagID = 0 -> the walk backs off without a match,
    // leaving the stale flag untouched.
    check(wea::zoneOn == -1,
          "rail tag below all zones -> no match, zoneOn stale");
    // Same-view frames must not re-walk.
    DispFallRain();
    check(wea::saveViewMode == 1, "zone lookup runs once per view change");
    check(wea::intensity == 0, "zoneOn stale(-1) keeps ramping intensity down");
    // Active-flag select: outer view uses zoneOn, not rainOn.
    wea::rainOn = 1;
    wea::zoneOn = 1;
    DispFallRain();
    check(wea::intensity == 1, "outer view intensity follows zoneOn");
    wea::zoneOn = -1;

    // ── 10. Backward walk path (runDir = -1, dirB list selection) ──
    gs.train.runDir = -1.0f;
    gs.diagramIndex = 1;                  // diagram 2 has NO dirB list
    wea::saveViewMode = -1;
    wea::zoneOn = -1;
    DispFallRain();
    check(wea::zoneOn == -1, "diagram without a dirB list skips the walk");
    // Diagram 0x0a has both lists; backward selects dirB (0x5bc408). The
    // decompiled backward branch's terminal fallback matches the last node
    // when tag <= its tagLo -> flag 1 (mechanical, verbatim).
    // diagramIndex is the global rain-table key, not the zero-based menu
    // row.  The table entry is 0x0a, so use that value directly.
    gs.diagramIndex = 0x0a;
    wea::saveViewMode = -1;
    DispFallRain();
    check(wea::zoneOn == 1,
          "backward branch terminal fallback matches the last zone node");
    gs.train.runDir = 1.0f;

    // ── 11. EndFallRain: teardown closes objects and deactivates ──
    check(wea::rainOn == 1, "rain active before end");
    EndFallRain();
    check(wea::rainOn == -1, "EndFallRain deactivates (43e8 = -1)");
    check(wea::g_objCount == 0, "EndFallRain releases the object pool");
    int states = 0;
    for (auto& s : wea::raininf) if (s.obj != nullptr) states++;
    for (auto& s : wea::foginf) if (s.obj != nullptr) states++;
    check(states == 0, "EndFallRain nulls every slot object pointer");
    int intensityBefore = wea::intensity;
    DispFallRain();   // must be a no-op now
    check(wea::intensity == intensityBefore, "disp after end is inert (rainOn == -1)");

    // ── 12. RestartFallRain: visual-only reset while active ──
    resetAll();
    wea::setActive(1);
    InitFallRain();
    for (int i = 0; i < 10; ++i) DispFallRain();
    check(wea::rainLive > 0 && wea::fogLive > 0, "particles live before restart");
    RestartFallRain();
    check(wea::rainLive > 0, "restart is visual-only (live counts kept)");
    bool hidden = true;
    for (auto& s : wea::raininf) if ((s.obj->attrs & wea::kAttrHide) == 0) hidden = false;
    for (auto& s : wea::foginf) if ((s.obj->attrs & wea::kAttrHide) == 0) hidden = false;
    check(hidden, "restart hides every particle");
    bool pending = true;
    for (auto& s : wea::raininf) if (s.state != 1) pending = false;
    for (auto& s : wea::foginf) if (s.state != 1) pending = false;
    check(pending, "restart returns every slot to spawn-pending");
    // Restart while inactive is a no-op (activeFlag() == -1 gate).
    EndFallRain();
    RestartFallRain();
    check(wea::rainOn == -1, "restart after end is inert");

    // ── 13. Main-loop pacing: the host's sim-frame loop (FrameTimer, k sim frames per loop iteration) calls DispFallRain once
    // per sim frame. The counter after N sim frames must not depend on the loop step (the lane's DGF_FIXED_DT_MS=100 gives 6-7
    // sim frames per iteration, a 16 ms loop gives 1): +1 per call up to 0x14, -1 per call down to 0 (0x1cb395). The off
    // event is raised inside sim frame 30, like the tunnel event of the event scan.
    {
        auto runLoop = [](int dtMs, std::vector<int>& seq) {
            resetAll();
            wea::setActive(1);
            InitFallRain();
            FrameTimer ft;
            ft.reset();
            int simFrame = 0;
            while (simFrame < 60) {
                const int k = ft.frame(dtMs);
                for (int i = 0; i < k && simFrame < 60; ++i, ++simFrame) {
                    if (simFrame == 30) OffFallRain();
                    DispFallRain();
                    seq.push_back(wea::intensity);
                }
            }
        };
        std::vector<int> at100, at16;
        runLoop(100, at100);
        runLoop(16, at16);
        check(at100 == at16, "rain ramp per sim frame is the same at 100 ms and 16 ms loop steps");
        bool ramp = at100.size() == 60;
        for (int n = 0; ramp && n < 60; ++n) {
            const int want = n < 30 ? std::min(n + 1, 0x14) : std::max(0x14 - (n - 29), 0);
            if (at100[static_cast<size_t>(n)] != want) ramp = false;
        }
        check(ramp, "ramp is +1 per sim frame to 0x14, then -1 per sim frame after the off event");
    }

    std::printf("weather: %d checks passed\n", g_checks);
    return 0;
}
