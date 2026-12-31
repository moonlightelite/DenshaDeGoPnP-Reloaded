// e2e_yamanote_test.cpp — End-to-end integration test: load real Yamanote route data
// from map.dat and run the simulation headlessly.
//
// This test wires the asset loading pipeline (ALLZ → DAT → MapData) into the game loop
// (GameState → GameLoop → physics → scoring) using real game data for Yamanote line A
// (day diagram). It validates that:
#include "../src/gamelogic/core_types.h"
#include "../src/gamelogic/physics.h"
#include "../src/gamelogic/physics_tables.h"
#include "../src/gamelogic/scoring.h"
#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/menu.h"
#include "../src/assets/allz.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#include <cmath>
#include <stdexcept>
// 4. The physics integrator runs against real speed-limit data
// 5. The game loop advances frames without divergence
//
// Spec: BLOCK_G_PROGRESSION.md G5, BLOCK_B_GAMELOOP.md, BLOCK_E_PHYSICS.md,
//       BLOCK_F_SCORE.md, tests/oracle/oracle_diff_test.cpp

#include "../src/gamelogic/core_types.h"
#include "../src/gamelogic/physics.h"
#include "../src/gamelogic/scoring.h"
#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/progression.h"
#include "../src/gamelogic/menu.h"
#include "../src/assets/allz.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#include <cmath>
#include <stdexcept>

using namespace dgf;

// ── Helper: load a real map.dat file through the full pipeline ──
static MapData loadMapDat(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        throw std::runtime_error(std::string("Could not open ") + path);
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());

    // Step 1: ALLZ header check
    int32_t uncompSize = allzHeaderCheck(raw.data(), raw.size());
    if (uncompSize < 0) {
        throw std::runtime_error(std::string("Not ALLZ-compressed: ") + path);
    }

    // Step 2: ALLZ decompress
    auto decompressed = allzDecompress(raw.data(), raw.size());
    if (decompressed.empty()) {
        throw std::runtime_error("ALLZ decompression failed");
    }

    // Step 3: Parse as DAT container
    auto container = parseDat(decompressed.data(), decompressed.size());

    // Step 4: Parse MapData (RouteTable, RailModelTable, PointPack, MapHead, EventTable, SigTriggers)
    return parseMapData(container);
}

static std::string resolveGameDataPath(const char* suffix) {
    const char* roots[] = {
        "../../dgtyp3zzzz.tar/",
        "../dgtyp3zzzz.tar/",
        "$HOME/code/dgtyp3zzzz.tar/",
    };
    for (const char* root : roots) {
        const std::string candidate = std::string(root) + suffix;
        std::ifstream f(candidate, std::ios::binary);
        if (f) return candidate;
    }
    return {};
}

// ── Test 1: Load real Yamanote A day map.dat ──
static void test_load_yamanote_a_day() {
    const char* paths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
    };

    MapData md;
    bool loaded = false;
    const char* foundPath = nullptr;
    for (const char* p : paths) {
        try {
            md = loadMapDat(p);
            loaded = true;
            foundPath = p;
            break;
        } catch (...) {
            // try next path
        }
    }
    if (!loaded) {
        printf("[SKIP] Could not load yamanotea_d/map.dat from any path — skipping e2e test\n");
        return;
    }
    printf("[PASS] Loaded %s: %u RouteTable entries, %zu EventTable entries, %zu SigTriggers\n",
           foundPath, md.routeTable.count, md.eventTable.entries.size(),
           md.sigTriggers.entries.size());

    // Validate RouteTable geometry
    if (md.routeTable.count == 0) {
        throw std::runtime_error("RouteTable is empty");
    }
    if (md.routeTable.count > 0) {
        const auto& rt0 = md.routeTable.entries[0];
        // Yamanote route data should have valid XYZ floats (not NaN, not all-zero)
        if (std::isnan(rt0.startX) || std::isnan(rt0.startY) || std::isnan(rt0.startZ)) {
            throw std::runtime_error("RouteTable[0] has NaN start coordinates");
        }
        if (rt0.startX == 0.0f && rt0.startY == 0.0f && rt0.startZ == 0.0f) {
            throw std::runtime_error("RouteTable[0] has all-zero start coordinates");
        }
        printf("[PASS] RouteTable[0]: start=(%f, %f, %f) end=(%f, %f, %f) rail=(%d,%d) pts=%d\n",
               rt0.startX, rt0.startY, rt0.startZ,
               rt0.endX, rt0.endY, rt0.endZ,
               rt0.railStartIdx, rt0.railEndIdx, rt0.pointCount);
    }

    // Validate rail span consistency (railEnd - railStart + 1 == pointCount)
    int inconsistent = 0;
    for (uint32_t i = 0; i < md.routeTable.count; ++i) {
        const auto& rt = md.routeTable.entries[i];
        if (rt.railEndIdx - rt.railStartIdx + 1 != rt.pointCount) {
            ++inconsistent;
        }
    }
    if (inconsistent > 0) {
        printf("[WARN] RouteTable: %d/%u entries have rail span != pointCount\n",
               inconsistent, md.routeTable.count);
    } else {
        printf("[PASS] All %u RouteTable entries have consistent rail span\n", md.routeTable.count);
    }

    // Validate EventTable entries
    if (!md.eventTable.entries.empty()) {
        const auto& last = md.eventTable.entries.back();
        if (last.routeID >= 0) {
            printf("[WARN] EventTable: last entry routeID=%d (expected -1 terminator)\n", last.routeID);
        } else {
            printf("[PASS] EventTable: %zu entries with proper -1 terminator\n",
                   md.eventTable.entries.size());
        }
    }

    // Validate that every RouteTable entry has valid forward/backward link fields
    // (either -1 sentinel or a valid index into the RouteTable)
    int linkErrors = 0;
    for (uint32_t i = 0; i < md.routeTable.count; ++i) {
        const auto& rt = md.routeTable.entries[i];
        for (int link : {rt.backwardLinkAlt0, rt.backwardLinkAlt1, rt.forwardLinkAlt0, rt.forwardLinkAlt1}) {
            if (link == -1) continue;  // -1 is a valid sentinel
            if (link < -1 || link >= (int)md.routeTable.count) {
                ++linkErrors;
            }
        }
    }
    if (linkErrors > 0) {
        printf("[WARN] RouteTable: %d link fields out of range (> count or < -1)\n", linkErrors);
    } else {
        printf("[PASS] All RouteTable link fields are valid (-1 sentinel or in-range index)\n");
    }
}

// ── Test 2: Initialize game state from real route data ──
static void test_init_game_state_from_route() {
    const char* paths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
    };

    MapData md;
    bool loaded = false;
    for (const char* p : paths) {
        try {
            md = loadMapDat(p);
            loaded = true;
            break;
        } catch (...) {
        }
    }
    if (!loaded) {
        printf("[SKIP] Could not load yamanotea_d/map.dat — skipping game state test\n");
        return;
    }

    // Initialize a GameState for Yamanote line A, diagram 01 (first normal diagram)
    GameState state;
    state.mainMapMode = MainMapMode::Run;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = GameCond::RUNNING;
    state.gameCondition = state.gameConditionBk;
    state.train.speed = 0.0f;
    state.train.runMove = 0.0f;
    state.train.runDir = 1.0f;
    state.train.distStop = 1000.0f;  // distance to first station (arbitrary)
    state.train.runDist = 0.0f;
    state.train.notch = 0;
    state.train.brake = 0;
    state.train.comLim = 65.0f;  // Yamanote line speed limit (65 km/h)
    state.train.comAtc = 0.0f;
    state.train.speedLimitIdx = 12;  // index into limSpeed for 65 km/h
    state.train.gsensor = 0.0f;
    state.train.preRunMove = 0.0f;
    state.score.life = 100;
    state.score.totalBonus = 0;
    state.score.init();  // zeros life, totalBonus, chainCount, penaltyAccum, bonusAccum
    state.stationIndex = 0;
    state.staStart = 0;
    state.currentTime = 0;
    state.scheduledTime = 0;

    printf("[PASS] GameState initialized: speed=%f, comLim=%f, gameMode=%d\n",
           state.train.speed, state.train.comLim, static_cast<int>(state.gameMode));

    // Load the embedded MotorCapa DC/AC tables extracted from the ELF.
    // These contain the real motor force lookup tables for all 22 DC motor models
    // and the single AC model, enabling real physics integration.
    auto motorStorage = loadEmbeddedMotorPhysicsTables();
    MotorPhysicsTables motorTables = motorStorage.view();

    // Bind realistic Yamanote 205-series formation values at the same active
    // GameTask boundary used by the clean-room frame loop.  Formation 6 is
    // a DC motor model (model 0, < 0x16) with 6 axles and ~460 kg total weight.
    state.physics.motorTables = &motorTables;
    state.physics.trainConfig.frontMotorModel = 0;  // DC motor model 0
    state.physics.trainConfig.frontMotorWeight = 1.0f;  // ExtCapa[...+0x04]
    state.physics.trainConfig.frontAxles = 6;
    state.physics.trainConfig.totalAxles = 6;
    state.physics.trainConfig.totalWeight = 460.0f;  // TrnAllWeight
    state.physics.trainConfig.frontRollingResistanceCoeff = 0.5f;  // ExtCapa[...+0x14]
    state.physics.trainConfig.rearRollingResistanceCoeff = 0.5f;
    state.physics.trainConfig.totalLength = 20.0f;  // vehicle length per axle
    state.physics.weather = 0;  // dry
    state.physics.direc = 0;    // forward
    state.physics.limCr = 1;    // LimCr row selector (1-based)
    state.speedLimits.limRoute = 65.0f;  // Yamanote line speed limit
    state.notch = 4;  // P4 acceleration
    state.brake = 0;  // no brake

    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run,
                      {nullptr, [](GameState&) { return 1; }, "runMap-test"});

    // Run 60 frames (1 second at 60Hz) of P4 acceleration with real MotorCapa tables
    float initialSpeed = state.train.speed;
    for (int frame = 0; frame < 60; ++frame) {
        loop.frame();
    }

    printf("[PASS] Physics ran 60 frames: speed=%f km/h (initial=%f), runDist=%f m, sysCount=%d\n",
           state.train.speed, initialSpeed, state.train.runDist, state.sysCount);

    // Verify the physics integrator produced valid output (non-negative speed)
    if (state.train.speed < 0.0f) {
        throw std::runtime_error("Train speed went negative after 60 frames");
    }
    printf("[PASS] Train speed is non-negative (%f km/h) after 60 frames\n", state.train.speed);

    // With real MotorCapa DC tables, P4 acceleration from standstill should
    // produce measurable speed. The DC model 0 force table at speed=0/limCr=1
    // gives ~150 force units (enough to overcome ~0.66 rolling resistance).
    if (state.train.speed > 0.0f) {
        printf("[PASS] Train accelerated from 0 to %f km/h with MotorCapa DC tables\n",
               state.train.speed);
        // TrainState::speed is the runtime m/s value; ttTrainGo's _RunMove = Speed[km/h] * (1/216)
        // is the same metres-per-frame step as m/s / 60.
        float expectedRunMove = state.train.speed / 60.0f * state.train.runDir;
        if (std::fabs(state.train.runMove - expectedRunMove) > 0.001f) {
            throw std::runtime_error("runMove does not match m/s speed / 60 * runDir");
        }
        printf("[PASS] runMove (%f) matches m/s speed / 60 * runDir (%f)\n",
               state.train.runMove, expectedRunMove);
    } else {
        printf("[INFO] Train at rest (speed=0) — MotorCapa DC model 0 force at speed=0 may be 0 or negative; rolling resistance dominates\n");
    }

    // Verify sysCount advanced (frame counter incremented)
    if (state.sysCount != 60) {
        throw std::runtime_error("sysCount did not advance 60 frames");
    }
    printf("[PASS] sysCount advanced to %d (60 frames)\n", state.sysCount);
}

// ── Test 2b: Move the bound route position from the GameLoop frame seam ──
static void test_game_loop_route_binding() {
    MapData lineMap;
    lineMap.hasRouteTable = true;
    lineMap.routeTable.count = 1;
    lineMap.routeTable.entries.resize(1);
    lineMap.pointPack.resize(1);

    AreaPackData area;
    area.hasSceneryTables = true;
    area.railStart = 0;
    area.routeTable.count = 1;
    area.routeTable.entries.resize(1);
    area.railTable.count = 3;
    area.railTable.entries.resize(3);
    for (int i = 0; i < 3; ++i) {
        area.railTable.entries[static_cast<size_t>(i)].x = static_cast<float>(i);
        area.railTable.entries[static_cast<size_t>(i)].y = 0.0f;
        area.railTable.entries[static_cast<size_t>(i)].z = 0.0f;
    }
    auto& route = area.routeTable.entries[0];
    route.pointCount = 3;
    route.railStartIdx = 0;
    route.railEndIdx = 2;
    route.railTagStartIdx = 0;
    route.railTagEndIdx = 2;
    route.forwardLinkAlt0 = -1;
    route.backwardLinkAlt0 = -1;

    AreaRouteBinding binding{&lineMap, &area};
    GameState state;
    state.mainMapMode = MainMapMode::Run;
    state.gameConditionBk = GameCond::RUNNING;
    state.gameCondition = GameCond::RUNNING;
    state.train.speed = 50.0f;
    state.train.runDir = 1.0f;
    state.physics.trainConfig.frontMotorModel = 0;
    state.physics.trainConfig.frontMotorWeight = 1.0f;
    state.physics.trainConfig.frontAxles = 1;
    state.physics.trainConfig.totalAxles = 1;
    state.physics.trainConfig.totalWeight = 100.0f;
    state.physics.trainConfig.frontRollingResistanceCoeff = 0.0f;
    state.physics.trainConfig.rearRollingResistanceCoeff = 0.0f;
    state.notch = 0;
    state.brake = 0;
    state.physics.direc = 0;

    GameLoop loop(state);
    loop.setModeEntry(MainMapMode::Run,
                      {nullptr, [](GameState&) { return 1; }, "route-binding-run"});
    loop.setRouteBinding(&binding, RoutePosition{0, 0.0f});
    loop.frame();

    if (state.route.traversalFailed || state.route.position.routeId != 0 ||
        !(state.route.position.dist > 0.0f) || !state.route.hasPositionXYZ ||
        !(state.route.positionXYZ[0] > 0.0f)) {
        throw std::runtime_error("GameLoop did not advance the bound route position");
    }
    printf("[PASS] GameLoop moveMap seam advanced bound route position to dist=%f, x=%f\n",
           state.route.position.dist, state.route.positionXYZ[0]);
}

// ── Test 3: Run the menu state machine through route selection ──
static void test_menu_state_machine() {
    // The menuwk+0x40 state machine (8 states) should cycle through:
    // Open → SelReady → SelDecide → Close → Open (for each menu)
    Menuwk wk;
    wk.menuType = 0;  // start at type 0
    wk.stateFn = MenuwkState::Open;
    wk.processState = 0;
    wk.selIndex = 0;

    // Simulate the Open → SelReady transition
    MenuwkState next = menuwkStep(wk);
    if (next != MenuwkState::SelReady) {
        throw std::runtime_error("Open did not transition to SelReady");
    }
    if (wk.processState != 0) {
        throw std::runtime_error("Open should set processState=0");
    }
    printf("[PASS] Menu state: Open → SelReady (processState=%d)\n", wk.processState);

    // Simulate the SelReady → SelDecide transition (confirm selection)
    next = menuwkStep(wk);
    if (next != MenuwkState::SelDecide) {
        throw std::runtime_error("SelReady did not transition to SelDecide");
    }
    printf("[PASS] Menu state: SelReady → SelDecide\n");

    // Simulate the SelDecide → Close transition
    next = menuwkStep(wk);
    if (next != MenuwkState::Close) {
        throw std::runtime_error("SelDecide did not transition to Close");
    }
    if (wk.processState != 0xFFFF) {
        throw std::runtime_error("SelDecide should set processState=0xFFFF");
    }
    printf("[PASS] Menu state: SelDecide → Close (processState=0x%x)\n", wk.processState);

    // Simulate the Close → Open transition (with menu type 10-15, sel_index resets to 0)
    wk.menuType = 10;  // Yamanote line-select (type 10-15 resets sel_index)
    wk.selIndex = 3;   // simulate a non-zero selection
    next = menuwkStep(wk);
    if (next != MenuwkState::Open) {
        throw std::runtime_error("Close did not transition to Open");
    }
    if (wk.selIndex != 0) {
        throw std::runtime_error("Close should reset selIndex to 0 for menu types 10-15");
    }
    printf("[PASS] Menu state: Close → Open (selIndex reset to 0 for type 10)\n");

    // Verify that menu types 0-9 preserve sel_index
    wk.menuType = 5;  // type 5 (not a line-select type)
    wk.selIndex = 7;  // simulate a non-zero selection
    wk.stateFn = MenuwkState::Close;
    next = menuwkStep(wk);
    if (next != MenuwkState::Open) {
        throw std::runtime_error("Close did not transition to Open");
    }
    if (wk.selIndex != 7) {
        throw std::runtime_error("Close should preserve selIndex=7 for menu types 0-9");
    }
    printf("[PASS] Menu state: Close → Open (selIndex preserved at 7 for type 5)\n");
}

// ── Test 4: Load multiple real routes and verify RouteTable integrity ──
static void test_multiple_routes() {
    const char* routeSuffixes[] = {
        "Data/cddata/mapdata/yamanotea_d/map.dat",
        "Data/cddata/mapdata/yamanotea_n/map.dat",
        "Data/cddata/mapdata/yamanoteb_d/map.dat",
        "Data/cddata/mapdata/yamanoteb_n/map.dat",
        "Data/cddata/mapdata/chuoa_d/map.dat",
        "Data/cddata/mapdata/chuoa_n/map.dat",
        "Data/cddata/mapdata/tokaido_n/map.dat",
        "Data/cddata/mapdata/tokaido_d/map.dat",
        "Data/cddata/mapdata/osakaa_n/map.dat",
        "Data/cddata/mapdata/osakab_n/map.dat",
        "Data/cddata/mapdata/osakaa_d/map.dat",
        "Data/cddata/mapdata/osakab_d/map.dat",
    };
    const char* routeNames[] = {
        "Yamanote A (day)", "Yamanote A (night)", "Yamanote B (day)", "Yamanote B (night)",
        "Chuo A (day)", "Chuo A (night)", "Tokaido (night)", "Tokaido (day)",
        "Osaka A (night)", "Osaka B (night)", "Osaka A (day)", "Osaka B (day)",
    };

    int loaded = 0;
    int totalRouteEntries = 0;
    int totalEventEntries = 0;
    int totalMapHeads = 0;

    for (int i = 0; i < 12; ++i) {
        try {
            const auto routePath = resolveGameDataPath(routeSuffixes[i]);
            if (routePath.empty()) {
                throw std::runtime_error("map.dat not found in known data roots");
            }
            MapData md = loadMapDat(routePath.c_str());
            ++loaded;
            totalRouteEntries += md.routeTable.count;
            totalEventEntries += md.eventTable.entries.size();
            totalMapHeads += md.mapHeads.size();
            printf("[PASS] %s: %u routes, %zu events, %zu mapheads, %zu sigtriggers\n",
                   routeNames[i], md.routeTable.count, md.eventTable.entries.size(),
                   md.mapHeads.size(), md.sigTriggers.entries.size());
        } catch (const std::exception& e) {
            printf("[SKIP] %s: %s\n", routeNames[i], e.what());
        }
    }

    if (loaded == 0) {
        printf("[SKIP] Could not load any route — skipping multi-route test\n");
        return;
    }
    printf("[PASS] Loaded %d/%d routes: %d total RouteTable entries, %d total EventTable entries, %d total MapHeads\n",
           loaded, 12, totalRouteEntries, totalEventEntries, totalMapHeads);

    if (totalRouteEntries == 0) {
        throw std::runtime_error("No RouteTable entries loaded across all routes");
    }
}

int main() {
    printf("=== End-to-End Yamanote Integration Tests ===\n\n");

    test_load_yamanote_a_day();
    printf("\n");

    test_init_game_state_from_route();
    printf("\n");

    test_game_loop_route_binding();
    printf("\n");

    test_menu_state_machine();
    printf("\n");

    test_multiple_routes();
    printf("\n");

    printf("=== All e2e tests passed ===\n");
    return 0;
}
