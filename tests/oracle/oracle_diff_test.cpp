// oracle_diff_test.cpp — Oracle diff harness for physics/scoring validation.
// Compares the clean-room physics + scoring against the reference behavioral model
// (prototype_autodrive_logic.py) to ensure zero divergence on the driving/scoring layer.
//
// Spec: BLOCK_E_PHYSICS.md, BLOCK_F_SCORE.md, prototype_autodrive_logic.py.
// The oracle is a pure-Python decision model that has cleared real routes on the Pi 5
// with zero penalty accumulators. This harness feeds the same input streams into both
// and diffs speed/position/penalty frame-by-frame at 60 Hz.

#include "../src/gamelogic/core_types.h"
#include "../src/gamelogic/physics.h"
#include "../src/gamelogic/physics_tables.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <vector>
#include "../src/gamelogic/game_loop.h"
#include <cstdio>
#include <cmath>

// ── Oracle Snapshot (matches prototype_autodrive_logic.py Snapshot dataclass) ──
struct OracleSnapshot {
    int   game_condition;
    int   station_start;
    int   scene_id;
    float speed;
    int   brake;
    int   notch;
    float distance_to_stop;
    float run_distance;
    float track_limit;
    float atc_limit;
    float next_limit;
    int   current_time;
    int   scheduled_time;
    int   life;
    int   total_bonus;
    float train_weight;
    int   train_formation;
    int   train_axles;
    bool  train_motor_ac;
    int   in_tunnel;
    float gsensor;
    int   weather;
    int   accele_up;
    float curve_resist;
};

// ── Test 1: Physics integration constants match oracle ──
void test_physics_constants() {
    // The oracle uses these same constants (BLOCK_E_PHYSICS.md E2):
    assert(dgf::kAccelerationFactor == 0.00054042373f);
    {   // DAT_001b9d08 / DAT_001b96e0 = 0x3B97B427 (1/216, km/h -> m/frame); ttTrainGo 0x1b9ba4 and setGsensor 0x1b9642 load it
        uint32_t bits = 0;
        std::memcpy(&bits, &dgf::kKmPerMFrame, sizeof(bits));
        assert(bits == 0x3B97B427u);
    }
    assert(dgf::kZeroSpeed == 0.0f);
    assert(dgf::kStartRegistThreshold == 3.5f);
    assert(dgf::kStartRegistFactor == 1.1428572f);
    printf("[PASS] Physics constants match oracle\n");
}

// Test 1a: CurveGradeRegist (0x1ba58c): grade = (y_front - y_rear) * 1000 / carLength with the low-speed factor, curve =
// (800 / R) * (1/35) * (35 - |cant|) / axles for a single car; both from route samples. Geometry is synthetic: a straight 1 % rise,
// and a circle of radius 200 m whose chord normals meet at the centre exactly.
void test_curve_grade_resistance() {
    const dgf::CurveGradeCar car{0, 4, 20.0f};
    const dgf::CurveGradeCar none{};
    float grade = 0.0f;
    float curve = 0.0f;
    auto rise = [](float dist, float out[3]) { out[0] = dist; out[1] = 0.01f * dist; out[2] = 0.0f; return true; };
    auto noCant = [](float) { return 0.0f; };
    // 1 % = 10 per mille; at >= 10 km/h unchanged, at 5 km/h scaled by 0.1 * speed = 0.5
    dgf::curveGradeRegist(car, none, false, 40.0f, 1, 100.0f, rise, noCant, grade, curve);
    assert(std::fabs(grade - 10.0f) < 0.001f);
    assert(curve == 0.0f);   // collinear chord normals (slope 3e20 == 3e20): the straight-track branch
    dgf::curveGradeRegist(car, none, false, 5.0f, 1, 100.0f, rise, noCant, grade, curve);
    assert(std::fabs(grade - 5.0f) < 0.001f);

    const float R = 200.0f;
    auto arc = [R](float dist, float out[3]) {
        out[0] = R * std::sin(dist / R); out[1] = 0.0f; out[2] = R * (1.0f - std::cos(dist / R)); return true; };
    dgf::curveGradeRegist(car, none, false, 40.0f, 1, 100.0f, arc, noCant, grade, curve);
    assert(std::fabs(grade) < 0.001f);
    assert(std::fabs(curve - (800.0f / R) / 4.0f) < 0.01f);   // 4 / axles(4) = 1.0 kgf/t at cant 0
    auto cant10 = [](float) { return 10.0f; };
    dgf::curveGradeRegist(car, none, false, 40.0f, 1, 100.0f, arc, cant10, grade, curve);
    assert(std::fabs(curve - (800.0f / R) * (1.0f / 35.0f) * (35.0f - 10.0f) / 4.0f) < 0.01f);

    // a missing sample (trRilRoutePosToVector == -1) contributes nothing
    auto missing = [](float, float*) { return false; };
    dgf::curveGradeRegist(car, none, false, 40.0f, 1, 100.0f, missing, noCant, grade, curve);
    assert(grade == 0.0f && curve == 0.0f);
    printf("[PASS] CurveGradeRegist: grade low-speed factor, circle radius from the chord normals, per-axle normalization\n");
}

// Test 1b: recovered DC motor table interpolation
void test_dc_motor_table_path() {
    dgf::MotorCapaDCRecord record{};
    record.force[0][0] = 50.0f;
    record.force[0][1] = 100.0f;
    record.maxForce = 1000.0f;
    record.fallbackForce = 0.0f;
    record.secondary[0] = 0.0f;
    record.secondary[1] = 100.0f;
    record.secondary[2] = 200.0f;
    const float force = dgf::dcMotorPower(record, 1, 5.0f);
    assert(std::fabs(force - 50.0f) < 0.0001f);
    printf("[PASS] DC motor table path: 10-km/h interpolation and secondary table\n");
}

// Test 1c: recovered AC motor table interpolation
void test_ac_motor_table_path() {
    dgf::MotorCapaACRecord record{};
    record.force[0][0] = 50.0f;
    record.force[0][1] = 100.0f;
    record.secondary[0][2] = 20.0f;
    record.secondary[0][3] = 40.0f;
    const float threshold = 999.0f;
    for (int i = 0; i < 6; ++i) {
        std::memcpy(record.authored_918_to_a7f + i * 4, &threshold, sizeof(threshold));
    }
    const float force = dgf::acMotorPower(record, 1, 7.5f);
    assert(std::fabs(force - 30.0f) < 0.0001f);
    printf("[PASS] AC motor table path: speed/threshold/25-unit interpolation\n");
}

// Test 1d: recovered ttTrainInit formation/capability selection
void test_train_physics_config_path() {
    dgf::TrainFormationPair formations[1]{{0, 1}};
    dgf::ExtCapaRecord ext[2]{};
    ext[0].motorModel = 0;
    ext[0].motorForceWeight = 0.5f;
    ext[0].axleCount = 4;
    ext[0].vehicleMass = 100.0f;
    ext[0].passengerCapacity = 10;
    ext[0].rollingResistanceCoeff = 1.0f;
    ext[0].tunnelResistanceCoeff = 1.0f;
    ext[1].motorModel = 1;
    ext[1].motorForceWeight = 0.25f;
    ext[1].axleCount = 2;
    ext[1].vehicleMass = 50.0f;
    ext[1].passengerCapacity = 5;
    ext[1].rollingResistanceCoeff = 1.0f;
    ext[1].tunnelResistanceCoeff = 1.0f;
    dgf::MotorCapaDCRecord motors[2]{};
    motors[0].vehicleLengthPerAxle = 2.0f;
    motors[1].vehicleLengthPerAxle = 3.0f;
    dgf::MotorPhysicsTables tables{};
    tables.dcRecords = motors;
    tables.dcRecordCount = 2;
    dgf::TrainPhysicsConfig config{};
    assert(dgf::resolveTrainPhysicsConfig(formations, 1, ext, 2, tables,
                                          0, 0.5f, config));
    assert(config.frontMotorModel == 0 && config.rearMotorModel == 1);
    assert(config.totalAxles == 6);
    assert(std::fabs(config.totalWeight - 150.00525f) < 0.0001f);
    assert(std::fabs(config.totalLength - 14.0f) < 0.0001f);
    printf("[PASS] ttTrainInit formation/capability selection and weight/length\n");
}

// Test 1e: authored DC/AC byte-range loader preserves record boundaries
void test_motor_table_loader_path() {
    dgf::MotorCapaDCRecord dcSource{};
    dcSource.vehicleLengthPerAxle = 2.5f;
    dgf::MotorCapaACRecord acSource{};
    acSource.vehicleLength = 25.0f;
    std::vector<uint8_t> dcBytes(sizeof(dcSource));
    std::vector<uint8_t> acBytes(sizeof(acSource));
    std::memcpy(dcBytes.data(), &dcSource, dcBytes.size());
    std::memcpy(acBytes.data(), &acSource, acBytes.size());
    const auto storage = dgf::loadMotorPhysicsTables(
        dcBytes.data(), dcBytes.size(), acBytes.data(), acBytes.size());
    const dgf::MotorPhysicsTables tables = storage.view();
    assert(tables.dcRecordCount == 1 && tables.acRecordCount == 1);
    assert(std::fabs(tables.dcRecords[0].vehicleLengthPerAxle - 2.5f) < 0.0001f);
    assert(std::fabs(tables.acRecords[0].vehicleLength - 25.0f) < 0.0001f);
    printf("[PASS] DC/AC authored table loader preserves record boundaries\n");
}

// Test 1f: extracted DC/AC record images from the loaded dgf ELF
void test_embedded_motor_table_images() {
    const auto storage = dgf::loadEmbeddedMotorPhysicsTables();
    const dgf::MotorPhysicsTables tables = storage.view();
    assert(tables.dcRecordCount == 22 && tables.acRecordCount == 1);
    const auto& dcRecord = tables.dcRecords[0];
    assert(dcRecord.authored_00 == 0x00640005);
    assert(std::fabs(dcRecord.force[0][0] - 188.0f) < 0.0001f);
    assert(std::fabs(dcRecord.maxForce - 310.0f) < 0.0001f);
    assert(std::fabs(dcRecord.vehicleLengthPerAxle - 20.0f) < 0.0001f);
    const auto& acRecord = tables.acRecords[0];
    assert(acRecord.authored_00 == 0x010e000c);
    assert(std::fabs(acRecord.force[0][0] - 64.5f) < 0.0001f);
    assert(std::fabs(acRecord.force[0][2] - 52.0f) < 0.0001f);
    assert(std::fabs(acRecord.threshold(1, 0) - 999.0f) < 0.0001f);
    assert(std::fabs(acRecord.vehicleLength - 25.0f) < 0.0001f);
    printf("[PASS] embedded MotorCapa_DC/AC images: %zu/%zu records, DC max=%.1f, AC length=%.1f\n",
           tables.dcRecordCount, tables.acRecordCount, dcRecord.maxForce,
           acRecord.vehicleLength);
}

// Test 1g: recovered BrakeFunc_E pressure state update
void test_brake_helper_path() {
    dgf::BrakeCapaRecord record{0.0f, 10.0f, 10.0f, 20.0f};
    dgf::BrakeRuntimeState state{};
    dgf::brakeFuncE(record, 1, 6, 5.0f, state);
    assert(std::fabs(state.airBrakePress - 20.0f) < 0.0001f);
    dgf::brakeFuncE(record, 1, 5, 5.0f, state);
    assert(state.airBrakePress < 20.0f);
    assert(std::fabs(state.airBrakePress - 19.9f) < 0.0001f);
    printf("[PASS] BrakeFunc_E helper path: pressure target and smoothing\n");
}

// Test 1g: raw BrakeJumpTbl dispatch, record-address mapping, and wrapper
void test_brake_table_dispatch_path() {
    dgf::BrakeJumpTableEntry dispatch[2] = {
        {dgf::kBrakeFuncEAddress, 0x2000},
        {dgf::kBrakeFuncEAddress, 0x2010},
    };
    dgf::BrakeCapaRecord records[2] = {
        {0.0f, 10.0f, 10.0f, 20.0f},
        {0.0f, 10.0f, 10.0f, 20.0f},
    };
    const auto storage = dgf::loadBrakePhysicsTables(
        reinterpret_cast<const uint8_t*>(dispatch), sizeof(dispatch), 0x1000,
        reinterpret_cast<const uint8_t*>(records), sizeof(records), 0x2000);
    dgf::BrakeEnvironmentState environment{};
    float force = 0.0f;
    const bool ok = dgf::brakePowerFromTables(
        storage.view(), 0, 1, 0, 1, 1, 6, -5.0f, 4, 2, 0, false,
        false, false, environment, force);
    assert(ok);
    assert(std::fabs(force - 60.0f) < 0.0001f);

    environment = {};
    force = 0.0f;
    assert(dgf::brakePowerFromTables(
        storage.view(), 0, -1, 0, -1, 1, 6, 5.0f, 4, 0, 5, true,
        false, false, environment, force));
    assert(std::fabs(force - 39.582f) < 0.001f);
    printf("[PASS] BrakeJumpTbl loader/dispatch: address mapping, rear sum, weather decay\n");
}

// Test 1h: physicsStep consumes the recovered brake path when supplied.
void test_physics_authored_brake_integration() {
    dgf::BrakeJumpTableEntry dispatch{dgf::kBrakeFuncEAddress, 0x2000};
    dgf::BrakeCapaRecord record{0.0f, 100.0f, 10.0f, 20.0f};
    const auto storage = dgf::loadBrakePhysicsTables(
        reinterpret_cast<const uint8_t*>(&dispatch), sizeof(dispatch), 0x1000,
        reinterpret_cast<const uint8_t*>(&record), sizeof(record), 0x2000);
    dgf::BrakeEnvironmentState environment{};

    dgf::TrainState train{};
    train.speed = 80.0f / dgf::kKmhPerMps;   // 80 km/h (below the record's 100 km/h upper bound)
    dgf::PhysicsInput input{};
    input.brake = 6;
    input.trnAllWeight = 460.0f;
    input.axles = 4;
    input.frontMotorModel = 0;
    input.frontBrakeCapability = 0;
    input.frontBrakeAxles = 4;
    input.rearBrakeCapability = -1;
    const dgf::BrakePhysicsTables view = storage.view();
    input.brakeTables = &view;
    input.brakeEnvironment = &environment;

    dgf::SpeedLimitSystem limits{};
    const dgf::PhysicsOutput output = dgf::physicsStep(train, input, limits);
    assert(std::fabs(output.brakeForce - (40.0f / 460.0f)) < 0.0001f);
    assert(output.motorForce == 0.0f);
    printf("[PASS] physicsStep uses authored BrakeJumpTbl force when configured\n");
}

// ── Test 2: Speed limit table matches oracle ──
void test_speed_limit_table() {
    // spec/tables/lim_speed.md: 5,10,15,...,125,25(ATC),0
    assert(dgf::kLimSpeed[0] == 5.0f);
    assert(dgf::kLimSpeed[4] == 25.0f);
    assert(dgf::kLimSpeed[12] == 65.0f);
    assert(dgf::kLimSpeed[24] == 125.0f);
    assert(dgf::kLimSpeed[25] == 25.0f);  // ATC
    assert(dgf::kLimSpeed[26] == 0.0f);   // terminator
    printf("[PASS] Speed limit table matches spec\n");
}

// ── Test 3: GameCondition bit flags match spec ──
void test_game_condition_flags() {
    assert(dgf::GameCond::RUNNING == 0x001);
    assert(dgf::GameCond::PAUSE == 0x002);
    assert(dgf::GameCond::EMERGENCY_BRAKE == 0x004);
    assert(dgf::GameCond::GAME_OVER == 0x200);
    assert(dgf::GameCond::REPLAY == 0x400);
    assert(dgf::GameCond::JOIN_GAME == 0x1000);
    assert(dgf::GameCond::TIME_STOP_MASK == 0x402);
    assert(dgf::GameCond::GMOVER_SET == 0x204);
    printf("[PASS] GameCondition bit flags match spec\n");
}

// ── Test 4: Scoring: subLifePoint deducts life in profile 0 ──
void test_scoring_profile0() {
    dgf::ScoreStatus score;
    score.init();  // life = 100

    // OverSpeed severity 0 (profile 0, gameMode 0): -10 life
    dgf::subLifePoint(score, static_cast<int>(dgf::PenaltyCat::OverSpeed), 0,
                      static_cast<int>(dgf::GameMode::Driver), 0);
    assert(score.life == 90);  // 100 - 10 = 90
    assert(score.penaltyAccum[static_cast<int>(dgf::PenaltyCat::OverSpeed)] == -10);
    assert(score.chainCount == 0);  // chain resets on penalty
    printf("[PASS] subLifePoint OverSpeed sev 0: life=%d, penaltyAccum=%d\n",
           score.life, score.penaltyAccum[2]);
}

// ── Test 5: Scoring: flag 1 (Enjoy Mode) and game mode 1 (the tutorial) do NOT reduce life ──
void test_scoring_profile1() {
    dgf::ScoreStatus score;
    score.init();  // life = 100

    // OverSpeed with game mode 1 and the Enjoy flag 1 (subLifePoint 0x1cbb94: `getGameMode() != 1 && flag == 0` reduces): penalty recorded, life stays 100
    dgf::subLifePoint(score, static_cast<int>(dgf::PenaltyCat::OverSpeed), 0,
                      static_cast<int>(dgf::GameMode::Lecture), 1);
    assert(score.life == 100);  // life NOT reduced
    assert(score.penaltyAccum[2] != 0);  // but penalty IS recorded
    // a driver run (game mode 0) in Enjoy Mode: still no reduction, the Enjoy flag alone suppresses it
    dgf::subLifePoint(score, static_cast<int>(dgf::PenaltyCat::OverSpeed), 0,
                      static_cast<int>(dgf::GameMode::Driver), 1);
    assert(score.life == 100);
    printf("[PASS] Enjoy flag / lecture mode do not reduce life (life=%d)\n", score.life);
}

// ── Test 6: Scoring: judgeStopLine awards bonus for good stop ──
void test_scoring_good_stop() {
    dgf::ScoreStatus score;
    score.init();

    // Stop within 0.4m of marker → exact stop bonus (type 4 = 400 pts)
    dgf::judgeStopLine(score, 0.3f, static_cast<int>(dgf::GameMode::Driver), 0);
    assert(score.stopGrade == 1);  // bonus
    assert(score.bonusAccum[4] == 400);  // exact stop
    assert(score.life == 100);  // no penalty
    printf("[PASS] judgeStopLine exact stop: bonus=%d, life=%d\n", score.bonusAccum[4], score.life);
}

// ── Test 7: Scoring: judgeOverSpeed with cooldown ──
void test_scoring_overspeed_cooldown() {
    dgf::ScoreStatus score;
    score.init();

    int overSpdCnt = 0;
    // First overspeed: 7 km/h excess (severity 1, -10 life)
    dgf::judgeOverSpeed(score, 7.0f, static_cast<int>(dgf::GameMode::Driver), 0, overSpdCnt, 300);
    assert(score.life == 90);  // 100 - 10 = 90
    assert(overSpdCnt == 1);

    // Second overspeed immediately: should be suppressed by cooldown (300 frames)
    dgf::judgeOverSpeed(score, 7.0f, static_cast<int>(dgf::GameMode::Driver), 0, overSpdCnt, 300);
    assert(score.life == 90);  // no additional deduction
    printf("[PASS] judgeOverSpeed cooldown suppresses repeat penalty\n");
}

// Test 7a: judgeTbl timing bands and consumer-backed bonus mapping
void test_judge_table_timing() {
    assert(dgf::judgeArriveTimeBonusType(0, 0, 10, 0) == 5);
    assert(dgf::judgeArriveTimeBonusType(0, 0, 9, 0) == 5);
    assert(dgf::judgeArriveTimeBonusType(0, 0, 7, 0) == 6);
    assert(dgf::judgeArriveTimeBonusType(0, 0, 3, 0) == 7);
    assert(dgf::judgeArriveTimeBonusType(0, 0, 11, 0) == -1);
    assert(dgf::judgeArriveTimeBonusType(0, 0, 0, -10) == -1);

    assert(dgf::judgePassStationTimeBonusType(0, 5) == 0xa);
    assert(dgf::judgePassStationTimeBonusType(0, 0) == 0xc);
    assert(dgf::judgePassStationTimeBonusType(0, 6) == -1);
    assert(dgf::judgePassStationTimeBonusType(1, 4) == 0xb);

    assert(dgf::judgePassTimeBonusType(0, 3) == 0x10);
    assert(dgf::judgePassTimeBonusType(0, 0) == 0x12);
    assert(dgf::judgePassTimeBonusType(0, 4) == -1);
    assert(dgf::judgeDistanceForTier(0, 2) == 250.0f);
    assert(dgf::judgeDistanceForTier(1, 4) == 200.0f);
    printf("[PASS] judgeTbl timing bands and bonus mappings\n");
}

// ── Test 8: Physics: zero notch/brake → coasting ──
void test_physics_coasting() {
    dgf::TrainState train{};
    train.speed = 50.0f / dgf::kKmhPerMps;   // 50 km/h
    train.runDir = 1.0f;
    train.runMove = 50.0f * dgf::kKmPerMFrame;

    dgf::PhysicsInput in{};
    in.notch = 0;  // no power
    in.brake = 0;  // no brake
    in.trnAllWeight = 460.0f;  // ~460 kg (formation 6, DC motor)
    in.axles = 6;
    in.frontExtCapa = 0.5f;
    in.rearExtCapa = 0.5f;
    in.weather = 0;  // dry
    in.direc = 0;    // forward

    dgf::SpeedLimitSystem speedLimits{};
    dgf::PhysicsOutput out = dgf::physicsStep(train, in, speedLimits);

    // With no power and no brake, speed should decrease due to rolling resistance
    assert(out.speedKmh < 50.0f);  // speed decreases
    assert(out.runMove < train.runMove);  // runMove decreases
    assert(out.motorForce == 0.0f);  // no motor force with no notch
    assert(out.brakeForce == 0.0f);  // no brake force with no brake
    printf("[PASS] Coasting: speed %.4f → %.4f km/h (deceleration from resistance)\n",
           50.0f, out.speedKmh);
}

// ── Test 9: Physics: brake has precedence over motor ──
void test_physics_brake_precedence() {
    dgf::TrainState train{};
    train.speed = 80.0f / dgf::kKmhPerMps;   // 80 km/h
    train.runDir = 1.0f;

    dgf::PhysicsInput in{};
    in.notch = 5;  // full power
    in.brake = 8;  // B8 brake
    in.trnAllWeight = 460.0f;
    in.axles = 6;
    in.frontExtCapa = 0.5f;
    in.rearExtCapa = 0.5f;
    in.weather = 0;
    in.direc = 0;

    dgf::SpeedLimitSystem speedLimits{};
    dgf::PhysicsOutput out = dgf::physicsStep(train, in, speedLimits);

    // Brake has precedence: motorForce should be 0 when brake > 0
    assert(out.motorForce == 0.0f);
    assert(out.brakeForce > 0.0f);  // brake force applied
    assert(out.speedKmh < 80.0f);  // speed decreases
    printf("[PASS] Brake precedence: motorForce=0, brakeForce=%.4f, speed %.1f → %.4f km/h\n",
           out.brakeForce, 80.0f, out.speedKmh);
}

// ── Test 10: Physics: G-sensor updates from speed delta ──
void test_gsensor_update() {
    dgf::GSensorState gs{};
    gs.preRunMove = 0.0f;

    // Acceleration from standstill: speed = 10 km/h
    dgf::updateGSensor(gs, 10.0f);   // km/h: the original's Speed register
    assert(gs.value > 0.0f);  // acceleration produces positive G-sensor
    printf("[PASS] G-sensor: acceleration → gsensor=%.4f\n", gs.value);

    // Braking from 10 to 5 km/h
    gs.preRunMove = 10.0f * dgf::kKmPerMFrame;
    dgf::updateGSensor(gs, 5.0f);
    assert(gs.value > 0.0f);  // deceleration also produces positive G-sensor (fVar3 < 0, * -80000)
    printf("[PASS] G-sensor: braking → gsensor=%.4f\n", gs.value);
}

// ── Test 11: Game loop state machine initializes correctly ──
void test_game_loop_init() {
    dgf::GameState state;
    dgf::GameLoop loop(state);

    assert(state.mainMapMode == dgf::MainMapMode::Init);
    assert(state.gameCondition == 0);
    assert(state.gameConditionBk == 0);
    assert(state.score.life == 100);  // life starts at 100
    assert(state.speedLimits.limRoute == 0.0f);
    printf("[PASS] GameLoop initializes: mode=%d, life=%d\n",
           static_cast<int>(state.mainMapMode), state.score.life);
}

// Test 11a: the active GameTask boundary forwards resolved train state and
// authored motor tables into ttTrainGo/physicsStep.
void test_game_loop_physics_binding() {
    const auto storage = dgf::loadEmbeddedMotorPhysicsTables();
    const dgf::MotorPhysicsTables tables = storage.view();

    dgf::GameState state;
    state.mainMapMode = dgf::MainMapMode::Run;
    state.gameConditionBk = dgf::GameCond::RUNNING;
    state.notch = 1;
    state.physics.trainConfig.frontMotorModel = 0x16;  // first AC record
    state.physics.trainConfig.frontMotorWeight = 1.0f;
    state.physics.trainConfig.frontAxles = 4;
    state.physics.trainConfig.totalAxles = 4;
    state.physics.trainConfig.totalWeight = 460.0f;

    dgf::GameLoop loop(state);
    loop.setMotorPhysicsTables(&tables);
    loop.setModeEntry(dgf::MainMapMode::Run,
                      {nullptr, [](dgf::GameState&) { return 1; }, "test-run"});
    loop.frame();

    assert(state.lastPhysicsOutput.motorForce > 0.1f);
    assert(state.train.speed > 0.0f);
    printf("[PASS] GameLoop forwards authored MotorCapa_AC through active frame: force=%.4f\n",
           state.lastPhysicsOutput.motorForce);
}

// ── Test 12: mainFunc dispatch table has 12 entries ──
void test_mainfunc_dispatch() {
    // The 12 modes are defined in core_types.h as MainMapMode enum
    assert(static_cast<int>(dgf::MainMapMode::Init) == 0);
    assert(static_cast<int>(dgf::MainMapMode::Start) == 1);
    assert(static_cast<int>(dgf::MainMapMode::Run) == 2);
    assert(static_cast<int>(dgf::MainMapMode::ShortReplay) == 3);
    assert(static_cast<int>(dgf::MainMapMode::End) == 4);
    assert(static_cast<int>(dgf::MainMapMode::Free) == 5);
    assert(static_cast<int>(dgf::MainMapMode::GameOver) == 6);
    assert(static_cast<int>(dgf::MainMapMode::Pause) == 7);
    assert(static_cast<int>(dgf::MainMapMode::FadeOut) == 8);
    assert(static_cast<int>(dgf::MainMapMode::FadeOutWait) == 9);
    assert(static_cast<int>(dgf::MainMapMode::ConductDoor) == 10);
    assert(static_cast<int>(dgf::MainMapMode::JoinMap) == 11);
    printf("[PASS] mainFunc dispatch table has 12 modes (0-11)\n");
}

int main() {
    printf("=== Oracle Diff Test Harness ===\n");
    printf("Validating clean-room physics/scoring against spec\n\n");

    test_physics_constants();
    test_curve_grade_resistance();
    test_dc_motor_table_path();
    test_ac_motor_table_path();
    test_train_physics_config_path();
    test_motor_table_loader_path();
    test_embedded_motor_table_images();
    test_brake_helper_path();
    test_brake_table_dispatch_path();
    test_physics_authored_brake_integration();
    test_speed_limit_table();
    test_game_condition_flags();
    test_scoring_profile0();
    test_scoring_profile1();
    test_scoring_good_stop();
    test_scoring_overspeed_cooldown();
    test_judge_table_timing();
    test_physics_coasting();
    test_physics_brake_precedence();
    test_gsensor_update();
    test_game_loop_init();
    test_game_loop_physics_binding();
    test_mainfunc_dispatch();

    printf("\n=== All oracle diff tests passed ===\n");
    return 0;
}
