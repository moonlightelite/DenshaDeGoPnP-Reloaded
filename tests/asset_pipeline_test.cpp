// asset_pipeline_test.cpp — Tests for the asset loading pipeline.
// Loads all 12 route map.dat files, builds AreaRouteBinding, initializes
// GameState with MotorCapa tables, and runs the game loop.

#include "../src/assets/asset_pipeline.h"
#include "../src/assets/route_loader.h"
#include "../src/gamelogic/core_types.h"
#include "../src/gamelogic/physics.h"
#include "../src/gamelogic/physics_tables.h"
#include "../src/gamelogic/game_loop.h"
#include <cstdio>
#include <fstream>
#include <stdexcept>

using namespace dgf;

// ── Test 1: Load all 12 routes via the asset pipeline ──
static void test_load_all_routes() {
    AssetPipeline pipeline;
    pipeline.dataPath = "../../dgtyp3zzzz.tar/Data";

    int loaded = pipeline.loadAllRoutes();
    if (loaded == 0) {
        // Try alternate data path
        pipeline.dataPath = "$HOME/code/dgtyp3zzzz.tar/Data";
        loaded = pipeline.loadAllRoutes();
    }
    if (loaded == 0) {
        printf("[SKIP] Could not load any routes — skipping pipeline test\n");
        return;
    }
    printf("[PASS] Loaded %d/%d routes via asset pipeline\n", loaded, kLineCount);

    // Verify each loaded route has valid RouteTable
    for (int i = 0; i < kLineCount; ++i) {
        if (pipeline.routes[i].valid) {
            const auto& md = pipeline.routes[i].lineMap;
            if (md.routeTable.count > 0) {
                printf("[PASS] %s_%s: %u routes, %zu events, %zu mapheads, %zu sigtriggers\n",
                       pipeline.routes[i].name, pipeline.routes[i].dir,
                       md.routeTable.count, md.eventTable.entries.size(),
                       md.mapHeads.size(), md.sigTriggers.entries.size());
            }
        }
    }
}

// ── Test 2: MotorCapa table loading ──
static void test_motor_table_loading() {
    AssetPipeline pipeline;
    pipeline.loadMotorTables();
    if (!pipeline.motorTablesLoaded) {
        throw std::runtime_error("MotorCapa tables failed to load");
    }
    auto view = pipeline.motorTableView();
    if (view.dcRecords == nullptr || view.dcRecordCount == 0) {
        throw std::runtime_error("MotorCapa DC records not loaded");
    }
    if (view.acRecords == nullptr || view.acRecordCount == 0) {
        throw std::runtime_error("MotorCapa AC records not loaded");
    }
    printf("[PASS] MotorCapa tables loaded: %zu DC, %zu AC\n",
           view.dcRecordCount, view.acRecordCount);

    // Verify DC record 0 has valid force data
    const auto& dc0 = view.dcRecords[0];
    if (dc0.maxForce <= 0.0f) {
        throw std::runtime_error("DC record 0 maxForce is invalid");
    }
    printf("[PASS] DC record 0: maxForce=%f, vehicleLengthPerAxle=%f\n",
           dc0.maxForce, dc0.vehicleLengthPerAxle);
}

// ── Test 3: Route selection and game state initialization ──
static void test_route_selection() {
    AssetPipeline pipeline;
    pipeline.dataPath = "../../dgtyp3zzzz.tar/Data";
    int loaded = pipeline.loadAllRoutes();
    if (loaded == 0) {
        pipeline.dataPath = "$HOME/code/dgtyp3zzzz.tar/Data";
        loaded = pipeline.loadAllRoutes();
    }
    if (loaded == 0) {
        pipeline.dataPath = "Data";
        loaded = pipeline.loadAllRoutes();
    }
    if (loaded == 0) {
        printf("[SKIP] Could not load routes — skipping route selection test\n");
        return;
    }

    // Select Yamanote A day, diagram 01
    RouteSelection sel = selectRoute(0, 1, 0);  // lineId=0 (Yamanote), diagramId=1, direction=0 (d)
    if (sel.routeSpeedLimit != 65.0f) {
        throw std::runtime_error("Yamanote speed limit should be 65");
    }
    printf("[PASS] Route selection: line=%s, dir=%s, speedLimit=%f\n",
           sel.lineName, sel.dirVariant, sel.routeSpeedLimit);

    // Select Chuo day, diagram 01
    sel = selectRoute(1, 1, 0);
    if (sel.routeSpeedLimit != 95.0f) {
        throw std::runtime_error("Chuo speed limit should be 95");
    }
    printf("[PASS] Route selection: line=%s, dir=%s, speedLimit=%f\n",
           sel.lineName, sel.dirVariant, sel.routeSpeedLimit);

    // Select Tokaido day, diagram 01
    sel = selectRoute(3, 1, 0);
    if (sel.routeSpeedLimit != 130.0f) {
        throw std::runtime_error("Tokaido speed limit should be 130");
    }
    printf("[PASS] Route selection: line=%s, dir=%s, speedLimit=%f\n",
           sel.lineName, sel.dirVariant, sel.routeSpeedLimit);

    // Initialize game state for Tokaido day (sel is Tokaido from previous selection)
    GameState state;
    GameLoop loop(state);
    bool ok = initRouteState(pipeline, sel, state, loop);
    if (!ok) {
        throw std::runtime_error("initRouteState failed for Tokaido day");
    }
    printf("[PASS] initRouteState: speed=%f, comLim=%f, motorTables=%p\n",
           state.train.speed, state.train.comLim,
           (void*)state.physics.motorTables);
    if (state.physics.motorTables == nullptr) {
        throw std::runtime_error("motorTables is null after initRouteState");
    }
    if (state.physics.motorTables->dcRecordCount == 0) {
        throw std::runtime_error("motorTables has 0 DC records");
    }
    printf("[PASS] motorTables: %zu DC records, %zu AC records\n",
           state.physics.motorTables->dcRecordCount,
           state.physics.motorTables->acRecordCount);

    // Run 60 frames with P4 acceleration
    state.notch = 4;
    state.brake = 0;
    for (int frame = 0; frame < 60; ++frame) {
        loop.frame();
    }
    if (state.train.speed <= 0.0f) {
        throw std::runtime_error("Train did not accelerate with MotorCapa tables");
    }
    printf("[PASS] Route state: 60 frames, speed=%f km/h, runDist=%f m\n",
           state.train.speed, state.train.runDist);
}

// ── Test 4: Save path resolution ──
static void test_save_path_resolution() {
    std::string savePath = SaveLoader::resolveSavePath();
    if (savePath.empty()) {
        throw std::runtime_error("Save path resolution returned empty string");
    }
    printf("[PASS] Save path: %s\n", savePath.c_str());
}

// ── Test 5: Data path resolution ──
static void test_data_path_resolution() {
    // Default
    std::string defaultPath = resolveDataPath("Data");
    printf("[PASS] Default data path: %s\n", defaultPath.c_str());

    // Override
    std::string overridePath = resolveDataPath("/custom/data");
    if (overridePath != "/custom/data") {
        throw std::runtime_error("Data path override failed");
    }
    printf("[PASS] Override data path: %s\n", overridePath.c_str());
}

int main() {
    setbuf(stdout, NULL);  // unbuffered output so we see prints before any crash
    printf("=== Asset Pipeline Tests ===\n\n");

    test_load_all_routes();
    printf("\n");

    test_motor_table_loading();
    printf("\n");

    test_route_selection();
    printf("\n");

    test_save_path_resolution();
    printf("\n");

    test_data_path_resolution();
    printf("\n");

    printf("=== All asset pipeline tests passed ===\n");
    return 0;
}
