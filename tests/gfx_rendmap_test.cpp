// gfx_rendmap_test.cpp — RendMap (0x209784) per-frame map-view driver tests.
//
// Covers the byte-exact driver logic (the state updates):
//   - Gate on _MapRendFlag (early return when 0).
//   - RefleSoff update (fmaf(speed*0.0001, dir, phase), wrapped to [0,1)):
//       dir = +1 when RunDir is backward (-1), -1 when forward (+1).
//   - Side effects (g_wallRendFlag, g_allPolyNum, g_tdbTxmDangerFlag,
//     g_tdbTxmDangerFrame, and the display limits 300/135/500 scaled by
//     RendPow 0.75).
//
// The driver's dispatch callees (rend_map_0 / rend_map_1) are now ported —
// they call the emitters (trackRendRail / trRilRendOki / trRilRendSight)
// with the native cursor/window math. The remaining no-op seams are
// MapTexTrans and the window/light/common-info emitters (ported in their
// own tasks), so the driver-state tests below verify the state updates in
// isolation; test_rend_map_dispatch verifies the rend_map_0/1 cursor/window
// math + sight dispatch via the trace seam (g_rendMapTraceEnabled) and the
// sightDispatchList seam. Pure state-machine work — no GL/audio device
// involved (DGF_NO_RENDER included).

#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/native_ports.h"
#include "../src/graphics/math.h"       // ALVector / sceVu0SubVector
#include "../src/graphics/rend_map.h"   // the driver + module globals
#include <cmath>
#include <cstdio>

using namespace dgf;

static int g_checks = 0;
static int g_fails  = 0;
static void check(bool cond, const char* what) {
    g_checks++;
    if (cond) {
        std::printf("[PASS] %s\n", what);
    } else {
        g_fails++;
        std::printf("[FAIL] %s\n", what);
    }
}

static bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

// Reset the module globals to a known state.
static void resetRendMap() {
    using namespace dgf::gfx;
    g_refleSoff          = 0.0f;
    g_railDispLimit      = 0.0f;
    g_okiDispLimit       = 0.0f;
    g_subRailDispLimit   = 0.0f;
    g_wallDispLimit      = 0.0f;
    g_wallRendFlag       = 0;
    g_allPolyNum         = 0;
    g_tdbTxmDangerFlag   = 0;
    g_tdbTxmDangerFrame  = 0;
    setStageScrollRecords(std::vector<dgf::StageScrollModelRecord>{});
}

// Set up a minimal GameState for the driver.
static void setupState(GameState& s, int mapFlag, int runDir, float speed,
                        int mainTag, int viewTag, int railStart) {
    s = GameState{};
    static unsigned char readyTbl[0x40] = {};
    s.trainReadyTbl = readyTbl;
    s.mapRendFlag   = mapFlag;
    s.train.runDir  = (runDir < 0) ? -1.0f : 1.0f;
    // (2026-10-29) getSpeed() returns km/h since the units fix 697a32cd
    // (the original's 0x1b9d0c returns the Speed register in km/h; the
    // clean room's train.speed is m/s). The speed param = km/h: convert
    // so getSpeed() sees the intended value.
    s.train.speed   = speed / 3.6f;
    s.mainRailTagID = mainTag;
    s.viewRailTagID = viewTag;
    s.railStart     = railStart;
    // The light data (0x84 bytes) — set the channels the clamp touches
    // (offsets 0x60/0x64/0x68) to plausible mid-range values.
    float* li = reinterpret_cast<float*>(s.lightinfoData);
    li[0x60 / 4] = 0.5f;
    li[0x64 / 4] = 0.5f;
    li[0x68 / 4] = 0.5f;
    // The camera eye/look (the dispatch predicate inputs).
    s.specialCamEye[0]  = 0.0f; s.specialCamEye[1]  = 0.0f; s.specialCamEye[2]  = 0.0f;
    s.specialCamLook[0] = 1.0f; s.specialCamLook[1] = 0.0f; s.specialCamLook[2] = 0.0f;
}

// ── rend_map_0/1 dispatch test (the byte-exact cursor/window math) ──────
// The emitters cull with the PENDING model tables, so the modelCommandList
// never reflects the dispatch window. The trace seam (g_rendMapTraceEnabled)
// records the cursor/window math directly; the sightDispatchList seam proves
// the sight dispatch.
static void test_rend_map_dispatch() {
    using namespace dgf::gfx;

    // Synthetic bound area: enough records for the windows to be computed.
    static MapData lineMap;
    static AreaPackData area;
    lineMap.hasRouteTable = true;
    area.railStart = 0;
    area.hasSceneryTables = true;
    area.routeTable.count = 1;
    area.routeTable.entries.assign(1, RouteTableEntry{});
    auto& r = area.routeTable.entries[0];
    r.railStartIdx = 0; r.railEndIdx = 199;
    r.pointCount = 200; r.railTagStartIdx = 0; r.railTagEndIdx = 199;
    // Rail table: 200 records (the reverse-pass clamp needs railMax < 280).
    area.railTable.count = 200;
    area.railTable.entries.assign(200, RailTableEntry{});
    for (int i = 0; i < 200; ++i)
        area.railTable.entries[i].x = static_cast<float>(i) * 1.25f;
    // Sight tables (forward uses sightPtrTable2/sightTable2; reverse uses
    // sightPtrTable/sightTable). The first SIGHT_TAG carries the terminator
    // (bit 15) so trRilRendSight stops after one dispatch.
    area.sightPtrTable2.entries.assign(16, SightTableIndex{});
    area.sightTable2.entries.assign(1, SightTableEntry{});
    area.sightTable2.entries[0].flags = 0x8000;  // terminator, RAIL_SUB
    area.sightPtrTable.entries.assign(16, SightTableIndex{});
    area.sightTable.entries.assign(1, SightTableEntry{});
    area.sightTable.entries[0].flags = 0x8000;   // terminator, RAIL_SUB

    static AreaRouteBinding binding{&lineMap, &area};
    check(binding.isValid(), "dispatch: synthetic binding valid");

    static unsigned char readyTbl[0x40] = {};
    GameState s;
    s.route.binding = &binding;
    s.viewTypeNative = 1;  // cab view (<= 2)
    s.train.runDir = 1.0f;
    s.trainReadyTbl = readyTbl;
    nativeGameSession() = &s;

    // Display limits (300/500 scaled by RendPow 0.75).
    g_railDispLimit = 225.0f;
    g_okiDispLimit  = 375.0f;

    const int arg1 = 100;

    // ── rend_map_1 (forward) ─────────────────────────────────────────
    g_rendMapTraceEnabled = true;
    clearSightDispatch();
    rend_map_1(arg1);
    // railCount = round(225.0*0.8) = 180; railCursor = max(100-180+6, 0)
    check(g_rendMapTrace.pass == 1, "dispatch: rend_map_1 pass = 1");
    check(g_rendMapTrace.railCount == 180, "dispatch: rend_map_1 railCount = 180");
    check(g_rendMapTrace.railCursor == 0, "dispatch: rend_map_1 railCursor = 0");
    // okiCount = round(375.0*0.1) = 38; stride = 8 (VT 1 <= 2);
    // okiSlot = ((8+100+7)>>3) - 37 + 3 = 14 - 37 + 3 = -20
    check(g_rendMapTrace.okiCount == 38, "dispatch: rend_map_1 okiCount = 38");
    check(g_rendMapTrace.okiSlotCount == 8, "dispatch: rend_map_1 okiSlotCount = 8");
    check(g_rendMapTrace.okiSlots[0] == -20, "dispatch: rend_map_1 okiSlot[0] = -20");
    check(g_rendMapTrace.okiSlots[7] == -13, "dispatch: rend_map_1 okiSlot[7] = -13");
    // Sight (forward): pointerSlot = (100>>4) + 2 = 8; sightIndex = 0
    check(g_rendMapTrace.sightSlot == 8, "dispatch: rend_map_1 sightSlot = 8");
    check(g_rendMapTrace.sightIndex == 0, "dispatch: rend_map_1 sightIndex = 0");
    check(sightDispatchCount() == 1, "dispatch: rend_map_1 sight dispatch = 1");
    check(sightDispatchList()[0].kind == SightDispatch::RAIL_SUB,
          "dispatch: rend_map_1 sight kind = RAIL_SUB");

    // ── rend_map_0 (reverse) ─────────────────────────────────────────
    clearSightDispatch();
    rend_map_0(arg1);
    // r10 = 100; railCursor = 100 (VT 1 <= 2, no -10); railCount = 180;
    // 180 + 100 = 280 >= 200 (railMax) -> railCount = 200 - 100 = 100
    check(g_rendMapTrace.pass == 0, "dispatch: rend_map_0 pass = 0");
    check(g_rendMapTrace.railCount == 100, "dispatch: rend_map_0 railCount = 100 (clamped)");
    check(g_rendMapTrace.railCursor == 100, "dispatch: rend_map_0 railCursor = 100");
    // okiCount = 38; stride = 0 (VT 1 <= 2);
    // okiSlot = 38 - 6 + ((100 - 0 + 7)>>3) = 32 + 13 = 45 (descending)
    check(g_rendMapTrace.okiCount == 38, "dispatch: rend_map_0 okiCount = 38");
    check(g_rendMapTrace.okiSlots[0] == 45, "dispatch: rend_map_0 okiSlot[0] = 45");
    check(g_rendMapTrace.okiSlots[1] == 44, "dispatch: rend_map_0 okiSlot[1] = 44 (descending)");
    // Sight (reverse): pointerSlot = (100>>4) - 3 = 3; sightIndex = 0
    check(g_rendMapTrace.sightSlot == 3, "dispatch: rend_map_0 sightSlot = 3");
    check(g_rendMapTrace.sightIndex == 0, "dispatch: rend_map_0 sightIndex = 0");
    check(sightDispatchCount() == 1, "dispatch: rend_map_0 sight dispatch = 1");
    check(sightDispatchList()[0].kind == SightDispatch::RAIL_SUB,
          "dispatch: rend_map_0 sight kind = RAIL_SUB");

    g_rendMapTraceEnabled = false;
    clearSightDispatch();
}

int main() {
    std::printf("== RendMap driver tests ==\n");

    // ── Test 1: Gate (mapRendFlag = 0 → early return) ─────────────────
    {
        resetRendMap();
        GameState s;
        setupState(s, /*mapFlag=*/0, /*runDir=*/1, /*speed=*/100.0f,
                    /*mainTag=*/10, /*viewTag=*/20, /*railStart=*/5);
        using namespace dgf::gfx;
        g_refleSoff  = 0.5f;   // non-zero, so the early return is observable
        g_wallRendFlag = 0;
        nativeGameSession() = &s;
        rendMap();
        check(approx(g_refleSoff, 0.5f), "gate: mapRendFlag=0 → early return (RefleSoff unchanged)");
        check(g_wallRendFlag == 0, "gate: g_wallRendFlag unchanged");
        check(g_allPolyNum == 0, "gate: g_allPolyNum unchanged");
    }

    // ── Test 2: RefleSoff backward, no wrap ─────────────────────────────
    {
        resetRendMap();
        GameState s;
        setupState(s, /*mapFlag=*/1, /*runDir=*/-1, /*speed=*/5000.0f,
                    /*mainTag=*/10, /*viewTag=*/20, /*railStart=*/5);
        using namespace dgf::gfx;
        g_refleSoff = 0.4f;
        nativeGameSession() = &s;
        rendMap();
        // dir=+1 (backward): 5000*0.0001 + 0.4 = 0.5 + 0.4 = 0.9 (no wrap)
        check(approx(g_refleSoff, 0.9f), "RefleSoff: backward, no wrap (0.4 → 0.9)");
    }

    // ── Test 3: RefleSoff backward, wraps ───────────────────────────────
    {
        resetRendMap();
        GameState s;
        setupState(s, /*mapFlag=*/1, /*runDir=*/-1, /*speed=*/8000.0f,
                    /*mainTag=*/10, /*viewTag=*/20, /*railStart=*/5);
        using namespace dgf::gfx;
        g_refleSoff = 0.4f;
        nativeGameSession() = &s;
        rendMap();
        // dir=+1 (backward): 8000*0.0001 + 0.4 = 0.8 + 0.4 = 1.2 → 1.2 - 1.0 = 0.2
        check(approx(g_refleSoff, 0.2f), "RefleSoff: backward, wraps (0.4 → 1.2 → 0.2)");
    }

    // ── Test 4: RefleSoff forward, no wrap ──────────────────────────────
    {
        resetRendMap();
        GameState s;
        setupState(s, /*mapFlag=*/1, /*runDir=*/1, /*speed=*/5000.0f,
                    /*mainTag=*/10, /*viewTag=*/20, /*railStart=*/5);
        using namespace dgf::gfx;
        g_refleSoff = 0.6f;
        nativeGameSession() = &s;
        rendMap();
        // dir=-1 (forward): 5000*0.0001*(-1) + 0.6 = -0.5 + 0.6 = 0.1 (no wrap)
        check(approx(g_refleSoff, 0.1f), "RefleSoff: forward, no wrap (0.6 → 0.1)");
    }

    // ── Test 5: RefleSoff forward, wraps ────────────────────────────────
    {
        resetRendMap();
        GameState s;
        setupState(s, /*mapFlag=*/1, /*runDir=*/1, /*speed=*/8000.0f,
                    /*mainTag=*/10, /*viewTag=*/20, /*railStart=*/5);
        using namespace dgf::gfx;
        g_refleSoff = 0.2f;
        nativeGameSession() = &s;
        rendMap();
        // dir=-1 (forward): 8000*0.0001*(-1) + 0.2 = -0.8 + 0.2 = -0.6 → -0.6 + 1.0 = 0.4
        check(approx(g_refleSoff, 0.4f), "RefleSoff: forward, wraps (0.2 → -0.6 → 0.4)");
    }

    // ── Test 6: Side effects (the per-frame reset + display limits) ─────
    {
        resetRendMap();
        GameState s;
        setupState(s, /*mapFlag=*/1, /*runDir=*/1, /*speed=*/100.0f,
                    /*mainTag=*/10, /*viewTag=*/20, /*railStart=*/5);
        using namespace dgf::gfx;
        g_allPolyNum        = 5678;
        g_tdbTxmDangerFlag  = 1;
        g_tdbTxmDangerFrame = 42;
        g_railDispLimit     = 99.0f;
        g_wallDispLimit     = 99.0f;
        g_okiDispLimit      = 99.0f;
        g_subRailDispLimit  = 99.0f;
        nativeGameSession() = &s;
        rendMap();
        // railTag = mainRailTagID = 10 (viewTypeNative=0, not >2); 10 >= railStart=5
        check(g_wallRendFlag == 1, "side effects: g_wallRendFlag = 1");
        check(g_allPolyNum == 0, "side effects: g_allPolyNum = 0");
        check(g_tdbTxmDangerFlag == 0, "side effects: g_tdbTxmDangerFlag = 0");
        check(g_tdbTxmDangerFrame == 0, "side effects: g_tdbTxmDangerFrame = 0");
        // Display limits: 300/135/500 scaled by RendPow 0.75
        check(approx(g_railDispLimit, 225.0f),  "side effects: g_railDispLimit = 300*0.75 = 225");
        check(approx(g_wallDispLimit, 101.25f), "side effects: g_wallDispLimit = 135*0.75 = 101.25");
        check(approx(g_subRailDispLimit, 225.0f), "side effects: g_subRailDispLimit = 300*0.75 = 225");
        check(approx(g_okiDispLimit, 375.0f), "side effects: g_okiDispLimit = 500*0.75 = 375");
        check(approx(s.okiDistArg, 0.4f), "side effects: okiDistArg = 0.4");
    }

    // ── Test 7: Scroll walk — the sentinel is exact -1 (not < 0) ───────
    {
        // A non-(-1) negative ID must NOT terminate the walk.
        std::vector<StageScrollModelRecord> recs(2);
        recs[0].modelId   = -2;  // a non-sentinel negative ID
        recs[0].speedBits = stageModelFloatToBits(0.1f);
        recs[0].phaseBits = stageModelFloatToBits(0.5f);
        recs[1].modelId   = 0;   // a valid record after the negative ID
        recs[1].speedBits = stageModelFloatToBits(0.2f);
        recs[1].phaseBits = stageModelFloatToBits(0.5f);
        advanceStageScrollModels(recs);
        // Both records processed (the -2 ID does not terminate the walk).
        check(approx(stageModelBitsToFloat(recs[0].phaseBits), 0.6f),
              "scroll walk: non-sentinel negative ID (-2) is processed");
        check(approx(stageModelBitsToFloat(recs[1].phaseBits), 0.7f),
              "scroll walk: walk continues past a non-sentinel negative ID");

        // The -1 sentinel terminates the walk (the following record is NOT
        // processed).
        std::vector<StageScrollModelRecord> recs2(2);
        recs2[0].modelId   = -1;  // the sentinel
        recs2[0].speedBits = stageModelFloatToBits(0.1f);
        recs2[0].phaseBits = stageModelFloatToBits(0.5f);
        recs2[1].modelId   = 0;   // a valid record after the sentinel
        recs2[1].speedBits = stageModelFloatToBits(0.2f);
        recs2[1].phaseBits = stageModelFloatToBits(0.5f);
        const float phaseBefore = stageModelBitsToFloat(recs2[1].phaseBits);
        advanceStageScrollModels(recs2);
        check(approx(stageModelBitsToFloat(recs2[1].phaseBits), phaseBefore),
              "scroll walk: the -1 sentinel terminates the walk");
    }
    // ── Test 8: setLight state update (the byte-exact light/fog scaling) ──
    // bri = globalBri * (1/128). Use 64.0 -> bri = 0.5 (non-unity, so the
    // scaling is observable). win=nullptr skips WinAddPacketDBCommonInfo; the
    // trSetFogColor/SetFog/ttTrSetLightColor callees write globals (safe), and
    // the ttTrSetLightMatrix seam is null-guarded (skipped when unbound).
    {
        resetRendMap();
        GameState s;
        setupState(s, /*mapFlag=*/1, /*runDir=*/1, /*speed=*/100.0f,
                    /*mainTag=*/10, /*viewTag=*/20, /*railStart=*/5);
        using namespace dgf::gfx;
        nativeGameSession() = &s;
        s.globalBri = 64.0f;  // bri = 64 * (1/128) = 0.5
        auto* li = reinterpret_cast<unsigned char*>(s.lightinfoData);
        // Fog colour bytes (u8 at +0x70/71/72).
        li[0x70] = 200; li[0x71] = 100; li[0x72] = 50;
        // 16 colour components (floats at +0x30..+0x6f).
        auto* col = reinterpret_cast<float*>(li + 0x30);
        for (int i = 0; i < 16; ++i) col[i] = static_cast<float>(i + 1);
        setLight(nullptr);
        // Fog colour scaling: (v * 0.5) as u8.
        check(li[0x70] == 100, "setLight: fog R 200*0.5 = 100");
        check(li[0x71] == 50,  "setLight: fog G 100*0.5 = 50");
        check(li[0x72] == 25,  "setLight: fog B 50*0.5 = 25");
        // trFogColor is written by trSetFogColor (the scaled fog bytes).
        check(s.trFogColor[0] == 100, "setLight: trFogColor R = 100");
        check(s.trFogColor[1] == 50,  "setLight: trFogColor G = 50");
        check(s.trFogColor[2] == 25,  "setLight: trFogColor B = 25");
        // Colour component scaling: col[i] *= 0.5.
        for (int i = 0; i < 16; ++i)
            check(approx(col[i], 0.5f * static_cast<float>(i + 1)),
                  "setLight: colour component scaled by bri");
        // The sign-preserving clamp: a fog byte that would scale below 0 is
        // impossible with u8 inputs + positive bri, but a zero input stays 0
        // and the (v > 0) guard is exercised by a byte that rounds to < 0.5.
        li[0x70] = 0; li[0x71] = 0; li[0x72] = 0;
        setLight(nullptr);
        check(li[0x70] == 0 && li[0x71] == 0 && li[0x72] == 0,
              "setLight: zero fog bytes stay zero");
    }

    test_rend_map_dispatch();
    std::printf("== %d checks, %d failures ==\n", g_checks, g_fails);
    return (g_fails == 0) ? 0 : 1;
}
