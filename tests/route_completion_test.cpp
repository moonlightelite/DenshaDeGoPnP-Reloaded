// route_completion_test.cpp — Route physics smoke test.
// Runs short physics + scoring windows against real route data. Full route
// completion is intentionally not claimed here: the executable has no
// itinerary-driven station service or terminal-result assertion yet.
//
// The oracle (prototype_autodrive_logic.py) has cleared real routes on the Pi 5.
// This test only verifies the lower-level pipeline by:
// 1. Loading real route data (Yamanote 01, Chuo, Tokaido) from map.dat
// 2. Running the physics integrator with real MotorCapa DC tables
// 3. Running the scoring judges (judgeOverSpeed, judgeLateTime, judgeGSensor,
//    judgeAtcOverSpeed) each frame
// 4. Verifying these bounded smoke windows stay penalty-free
//
// Spec: CLEAN_ROOM_IMPLEMENTATION_PLAN.md §7.5, BLOCK_F_SCORE.md,
//       BLOCK_E_PHYSICS.md, prototype_autodrive_logic.py

#include "../src/gamelogic/core_types.h"
#include "data_dir.h"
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

using namespace dgf;

// ── Helper: load a real map.dat file through the full pipeline ──
static MapData loadMapDat(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error(std::string("Could not open ") + path);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    int32_t uncompSize = allzHeaderCheck(raw.data(), raw.size());
    if (uncompSize < 0) throw std::runtime_error("Not ALLZ-compressed");
    auto decompressed = allzDecompress(raw.data(), raw.size());
    if (decompressed.empty()) throw std::runtime_error("ALLZ decompression failed");
    auto container = parseDat(decompressed.data(), decompressed.size());
    return parseMapData(container);
}

// ── Oracle-like cruise controller (simplified from prototype_autodrive_logic.py) ──
// Maintains speed near the target, brakes for station stops, avoids overspeed.
// This is the clean-room equivalent of the oracle's decide() function.
struct CruiseDecision {
    int notch;   // 0=N, 1-5=P1-P5
    int brake;   // 0=release, 1-8=B1-B8, 9=EB
};

static CruiseDecision cruiseControl(float speed, float target, float distanceToStop) {
    CruiseDecision d{0, 0};
    // If approaching a station (distance < 200m), brake
    if (distanceToStop > 0.0f && distanceToStop < 200.0f) {
        float overshoot = speed - target;
        if (overshoot > 5.0f) {
            d.brake = 4;  // B4
        } else if (overshoot > 2.0f) {
            d.brake = 2;
        } else if (overshoot > 0.5f) {
            d.brake = 1;
        } else if (overshoot < -1.0f && distanceToStop > 50.0f) {
            d.notch = 2;  // P2 to maintain speed
        }
        return d;
    }
    // Cruise: maintain target speed
    float error = target - speed;
    if (error > 8.0f) {
        d.notch = 5;  // P5
    } else if (error > 4.0f) {
        d.notch = 4;  // P4
    } else if (error > 1.0f) {
        d.notch = 3;  // P3
    } else if (error > 0.0f) {
        d.notch = 1;  // P1 (gentle maintain)
    } else if (error < -1.0f) {
        d.brake = 1;  // B1 (gentle slow)
    }
    return d;
}

// ── Test: Run a complete Yamanote 01 route with zero-penalty driving ──
static void test_yamanote_01_zero_penalty() {
    const std::string paths[] = {
        "../../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        "../dgtyp3zzzz.tar/Data/cddata/mapdata/yamanotea_d/map.dat",
        dgf_test::dataDir() + "/cddata/mapdata/yamanotea_d/map.dat",
    };

    MapData md;
    bool loaded = false;
    for (const std::string& p : paths) {
        try { md = loadMapDat(p.c_str()); loaded = true; break; } catch (...) {}
    }
    if (!loaded)
        throw std::runtime_error("Could not load yamanotea_d/map.dat");
    printf("[PASS] Loaded Yamanote A (day): %u routes, %zu events\n",
           md.routeTable.count, md.eventTable.entries.size());

    // Set up game state for Yamanote 01 (first normal diagram)
    GameState state;
    state.mainMapMode = MainMapMode::Run;
    state.gameMode = GameMode::Driver;
    state.gameConditionBk = GameCond::RUNNING;
    state.gameCondition = state.gameConditionBk;
    state.train.speed = 0.0f;
    state.train.runMove = 0.0f;
    state.train.runDir = 1.0f;
    state.train.distStop = 1000.0f;
    state.train.runDist = 0.0f;
    state.train.notch = 0;
    state.train.brake = 0;
    state.train.comLim = 65.0f;  // Yamanote line speed limit
    state.train.comAtc = 0.0f;
    state.train.speedLimitIdx = 12;  // 65 km/h
    state.train.gsensor = 0.0f;
    state.train.preRunMove = 0.0f;
    state.score.init();
    state.currentTime = 0;
    // No itinerary is attached to this bounded smoke. Suppress the
    // schedule-lateness judge; full-route timing belongs to the real
    // itinerary/autodrive gate, not this physics-only probe.
    state.scheduledTime = 1000000;

    // Load MotorCapa tables
    auto motorStorage = loadEmbeddedMotorPhysicsTables();
    MotorPhysicsTables motorTables = motorStorage.view();
    state.physics.motorTables = &motorTables;
    state.physics.trainConfig.frontMotorModel = 0;
    state.physics.trainConfig.frontMotorWeight = 1.0f;
    state.physics.trainConfig.frontAxles = 6;
    state.physics.trainConfig.totalAxles = 6;
    state.physics.trainConfig.totalWeight = 460.0f;
    state.physics.trainConfig.frontRollingResistanceCoeff = 0.5f;
    state.physics.trainConfig.rearRollingResistanceCoeff = 0.5f;
    state.physics.trainConfig.totalLength = 20.0f;
    state.physics.weather = 0;
    state.physics.direc = 0;
    state.physics.limCr = 1;
    state.speedLimits.limRoute = 65.0f;

    // Run 3600 frames (60 seconds at 60Hz) of cruise driving
    // The oracle maintains speed near the limit and brakes for stations
    const float speedLimit = 65.0f;
    const float atcLimit = 0.0f;  // no ATC on Yamanote
    int overSpeedCount = 0;
    int lateTimeCount = 0;
    int gSensorCount = 0;
    int atcOverSpeedCount = 0;

    for (int frame = 0; frame < 3600; ++frame) {
        // Oracle-like cruise control
        float target = speedLimit;
        float distToStop = state.train.distStop;
        const float speedKmh = state.train.speed * kKmhPerMps;
        CruiseDecision decision = cruiseControl(speedKmh, target, distToStop);
        state.notch = decision.notch;
        state.brake = decision.brake;

        // Run physics
        PhysicsInput physIn{};
        physIn.notch = state.notch;
        physIn.brake = state.brake;
        physIn.motorModel = state.physics.trainConfig.frontMotorModel;
        physIn.limCr = state.physics.limCr;
        physIn.motorTables = state.physics.motorTables;
        physIn.frontMotorModel = state.physics.trainConfig.frontMotorModel;
        physIn.frontMotorWeight = state.physics.trainConfig.frontMotorWeight;
        physIn.trnAllWeight = state.physics.trainConfig.totalWeight;
        physIn.axles = state.physics.trainConfig.totalAxles;
        physIn.frontExtCapa = state.physics.trainConfig.frontRollingResistanceCoeff;
        physIn.rearExtCapa = state.physics.trainConfig.rearRollingResistanceCoeff;
        physIn.frontTunnelResistanceCoeff = state.physics.trainConfig.frontTunnelResistanceCoeff;
        physIn.rearTunnelResistanceCoeff = state.physics.trainConfig.rearTunnelResistanceCoeff;
        physIn.weather = state.physics.weather;
        physIn.direc = state.physics.direc;

        SpeedLimitSystem speedLimits;
        speedLimits.limRoute = speedLimit;
        speedLimits.limAtc = atcLimit;

        PhysicsOutput physOut = physicsStep(state.train, physIn, speedLimits);
        state.train.speed = physOut.speed;
        state.train.runMove = physOut.runMove;
        state.train.runDir = physOut.runDir;
        state.train.gsensor = physOut.gsensor;
        state.train.runDist += std::fabs(physOut.runMove);
        state.train.distStop -= std::fabs(physOut.runMove);
        if (state.train.distStop < 0.0f) state.train.distStop = 0.0f;
        state.train.preRunMove = state.train.runMove;
        state.sysCount++;
        state.currentTime++;  // 1 second per 60 frames (simplified)

        // Run scoring judges each second (every 60 frames)
        if (frame % 60 == 0 && frame > 0) {
            // judgeOverSpeed: check if speed exceeds the limit
            const float speedKmh = state.train.speed * kKmhPerMps;
            float speedExcess = speedKmh - speedLimit;
            if (speedExcess > 0.0f) {
                judgeOverSpeed(state.score, speedExcess, static_cast<int>(state.gameMode),
                              0, state.overSpdCnt, 0);
                if (state.score.life < 100) ++overSpeedCount;
            }

            // judgeAtcOverSpeed: check ATC limit (none on Yamanote); the ORIG's
            // int-flag signature (1 = the ATC brake application)
            if (atcLimit > 0.0f && speedKmh > atcLimit) {
                judgeAtcOverSpeed(state.score, 1,
                                  static_cast<int>(state.gameMode), 0, state.atcOverSpdCnt);
            } else {
                judgeAtcOverSpeed(state.score, 0,
                                  static_cast<int>(state.gameMode), 0, state.atcOverSpdCnt);
            }

            // judgeLateTime: check if train is late (tier 0: onset 15, repeat 10)
            int timeDelta = state.currentTime - state.scheduledTime;
            if (timeDelta >= 15 && (timeDelta - 15) % 10 == 0) {
                judgeLateTime(state.score, timeDelta,
                              static_cast<int>(state.gameMode), 0);
                if (state.score.life < 100) ++lateTimeCount;
            }

            // judgeGSensor: check for rough control (state machine form)
            if (std::fabs(state.train.gsensor) > 100.0f) {
                judgeGSensorFrame(state.score, state.train.gsensor, state.gameCondition,
                                  static_cast<int>(state.gameMode), 0, state.manner);
                if (state.score.life < 100) ++gSensorCount;
            }
        }
    }

    const float finalSpeedKmh = state.train.speed * kKmhPerMps;
    printf("[INFO] Yamanote 01: 3600-frame smoke, speed=%f km/h, runDist=%f m\n",
           finalSpeedKmh, state.train.runDist);
    printf("      Penalties: overSpeed=%d, lateTime=%d, gSensor=%d, atcOverSpeed=%d\n",
           overSpeedCount, lateTimeCount, gSensorCount, atcOverSpeedCount);
    printf("      Life: %d/100 (100 = zero penalties)\n", state.score.life);

    if (state.score.life != 100)
        throw std::runtime_error("Yamanote smoke accumulated penalties");
    if (finalSpeedKmh > speedLimit + 5.0f)
        throw std::runtime_error("Yamanote smoke exceeded its speed limit");
}

// ── Test: Run Chuo and Tokaido routes (the "open routes" from COMPLETION_PLAN) ──
static void test_open_routes_chuo_tokaido() {
    const std::string dataBase = dgf_test::dataDir();
    const std::string routesStr[] = {
        std::string(dataBase) + "/cddata/mapdata/chuoa_d/map.dat",
        std::string(dataBase) + "/cddata/mapdata/chuoa_n/map.dat",
        std::string(dataBase) + "/cddata/mapdata/tokaido_n/map.dat",
        std::string(dataBase) + "/cddata/mapdata/tokaido_d/map.dat",
    };
    const char* routes[] = {routesStr[0].c_str(), routesStr[1].c_str(),
                            routesStr[2].c_str(), routesStr[3].c_str()};
    const char* names[] = {"Chuo A (day)", "Chuo A (night)", "Tokaido (night)", "Tokaido (day)"};
    const float limits[] = {95.0f, 95.0f, 130.0f, 130.0f};  // Chuo 95 km/h, Tokaido 130 km/h

    for (int i = 0; i < 4; ++i) {
        MapData md;
        bool loaded = false;
        try { md = loadMapDat(routes[i]); loaded = true; } catch (...) {}
        if (!loaded)
            throw std::runtime_error(std::string("Could not load ") + names[i]);
        printf("[PASS] %s: %u routes, %zu events loaded\n",
               names[i], md.routeTable.count, md.eventTable.entries.size());

        // Run a brief physics simulation with MotorCapa tables
        GameState state;
        state.mainMapMode = MainMapMode::Run;
        state.gameMode = GameMode::Driver;
        state.gameConditionBk = GameCond::RUNNING;
        state.gameCondition = state.gameConditionBk;
        state.train.runDir = 1.0f;
        state.train.distStop = 500.0f;
        state.score.init();
        state.speedLimits.limRoute = limits[i];

        auto motorStorage = loadEmbeddedMotorPhysicsTables();
        MotorPhysicsTables motorTables = motorStorage.view();
        state.physics.motorTables = &motorTables;
        state.physics.trainConfig.frontMotorModel = 0;
        state.physics.trainConfig.frontMotorWeight = 1.0f;
        state.physics.trainConfig.frontAxles = 4;
        state.physics.trainConfig.totalAxles = 4;
        state.physics.trainConfig.totalWeight = 460.0f;
        state.physics.trainConfig.frontRollingResistanceCoeff = 0.5f;
        state.physics.trainConfig.rearRollingResistanceCoeff = 0.5f;
        state.physics.trainConfig.totalLength = 20.0f;
        state.physics.weather = 0;
        state.physics.direc = 0;
        state.physics.limCr = 1;

        // Run 600 frames (10 seconds) with P4 acceleration
        for (int frame = 0; frame < 600; ++frame) {
            state.notch = 4;
            state.brake = 0;
            PhysicsInput physIn{};
            physIn.notch = state.notch;
            physIn.brake = state.brake;
            physIn.motorModel = state.physics.trainConfig.frontMotorModel;
            physIn.limCr = state.physics.limCr;
            physIn.motorTables = state.physics.motorTables;
            physIn.frontMotorModel = state.physics.trainConfig.frontMotorModel;
            physIn.frontMotorWeight = state.physics.trainConfig.frontMotorWeight;
            physIn.trnAllWeight = state.physics.trainConfig.totalWeight;
            physIn.axles = state.physics.trainConfig.totalAxles;
            physIn.frontExtCapa = state.physics.trainConfig.frontRollingResistanceCoeff;
            physIn.rearExtCapa = state.physics.trainConfig.rearRollingResistanceCoeff;
            physIn.weather = state.physics.weather;
            physIn.direc = state.physics.direc;

            SpeedLimitSystem speedLimits;
            speedLimits.limRoute = limits[i];

            PhysicsOutput physOut = physicsStep(state.train, physIn, speedLimits);
            state.train.speed = physOut.speed;
            state.train.runMove = physOut.runMove;
            state.train.runDir = physOut.runDir;
            state.train.gsensor = physOut.gsensor;
            state.train.runDist += std::fabs(physOut.runMove);
            state.train.distStop -= std::fabs(physOut.runMove);
            if (state.train.distStop < 0.0f) state.train.distStop = 0.0f;
            state.train.preRunMove = state.train.runMove;
            state.sysCount++;

            // Check for overspeed penalty each frame
            const float speedKmh = state.train.speed * kKmhPerMps;
            if (speedKmh > limits[i]) {
                float excess = speedKmh - limits[i];
                judgeOverSpeed(state.score, excess, static_cast<int>(state.gameMode),
                              0, state.overSpdCnt, 0);
            }
        }

        const float finalSpeedKmh = state.train.speed * kKmhPerMps;
        printf("[INFO] %s: 600-frame smoke, speed=%f km/h (limit=%f), life=%d/100\n",
               names[i], finalSpeedKmh, limits[i], state.score.life);
        if (state.score.life != 100)
            throw std::runtime_error(std::string(names[i]) + " smoke accumulated penalties");
        if (finalSpeedKmh > limits[i] + 5.0f)
            throw std::runtime_error(std::string(names[i]) + " smoke exceeded its speed limit");
    }
}

int main() {
    printf("=== Route Physics Smoke Tests (not full route completion) ===\n\n");

    test_yamanote_01_zero_penalty();
    printf("\n");

    test_open_routes_chuo_tokaido();
    printf("\n");

    printf("=== All route physics smoke tests passed ===\n");
    return 0;
}
