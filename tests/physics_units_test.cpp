// physics_units_test.cpp - the train physics runs in the ORIGINAL's units: Speed is km/h (getSpeed 0x1b9d0c, ttTrainGo 0x1b9960).
//
// Evidence sources (all from the original game, 2026-10-20):
//  * ttTrainGo / getMotorPower / DC_MotorPower / getBrakePower / BrakeFunc_E / setGsensor / ttTrainInit pseudo-C in Ghidra AND Binary
//    Ninja: every table and constant consulted is km/h, `_RunMove = Speed * (1/216)` converts to metres per frame.
//  * The RPi5 probe tools/lane/orig_physics_probe.sh (Yamanote diagram 01 from Osaki, E231 formation 23): the live registers read
//    TrnFormation_=23, Josyaritsu_=80, LimCr_=1, isdencon=2, TrnAllWeight=394.6120; with P5 held from standstill the registers
//    Speed [km/h], RunDist [m] and GSensePower follow the anchor table below, and d(RunDist)/dframe == Speed/216 (median error 5e-5 m).
//  * The anchors include the real track grade of the Osaki departure (the headless replay has none), hence the tolerances.
#include "gamelogic/core_types.h"
#include "gamelogic/physics.h"
#include "gamelogic/physics_tables.h"
#include "gamelogic/physics_formation_tables.h"
#include "gamelogic/game_loop.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...) do { if (cond) { std::printf("[PASS] "); } else { std::printf("[FAIL] "); ++g_fail; } \
    std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

struct Anchor { int offset; float speedKmh; float runDist; float gsense; };
// Original game, P5 from standstill, frames after the first live frame (orig_physics_probe.sh run phys2, probe.csv).
static const Anchor kP5[] = {
    {0,    0.0440f,   0.000f, 6.5251f},
    {1,    0.0852f,   0.001f, 10.0175f},
    {60,   2.5604f,   0.366f, 15.7986f},
    {300,  12.9329f,  8.996f, 15.9957f},
    {600,  25.8606f, 35.973f, 15.9212f},
    {900,  38.7185f, 80.858f, 15.8242f},
    {1200, 51.4891f, 143.543f, 15.7057f},
    {1320, 56.5686f, 173.572f, 15.6470f},
};

// One game session wired like main.cpp: embedded MotorCapa/brake tables, ttTrainInit for formation 23 / Josyaritsu 80.
struct Rig {
    MotorPhysicsTableStorage motorStorage = loadEmbeddedMotorPhysicsTables();
    MotorPhysicsTables motorTables = motorStorage.view();
    BrakePhysicsTableStorage brakeStorage = loadEmbeddedBrakePhysicsTables();
    BrakePhysicsTables brakeTables = brakeStorage.view();
    BrakeEnvironmentState brakeEnv;
    GameState state;
    SpeedLimitSystem limits;
    double runDist = 0.0;
    float maxG = 0.0f;
    Rig(int formation, float josyaritsu) {
        state.physics.motorTables = &motorTables;
        state.physics.brakeTables = &brakeTables;
        state.physics.brakeEnvironment = &brakeEnv;
        state.mainMapMode = MainMapMode::Run;
        ttTrainInitPhysics(state, formation, josyaritsu);
    }
    PhysicsOutput frame(int notch, int brake) {
        state.notch = notch;
        state.brake = brake;
        const PhysicsInput in = buildPhysicsInput(state);
        const PhysicsOutput out = physicsStep(state.train, in, limits);
        state.train.speed = out.speed;
        state.train.runMove = out.runMove;
        state.train.gsensor = out.gsensor;
        state.train.preRunMove = out.preRunMove;
        runDist += static_cast<double>(out.runMove);
        if (out.gsensor > maxG) maxG = out.gsensor;
        return out;
    }
};

static void testTables() {
    // ExtCapa @0x58a0a8 row 23 (Yamanote E231): model 16, motor weight 2.4, 11 cars, 296.5 t, 1752 passengers.
    const ExtCapaRecord& e = kExtCapaTable[23];
    CHECK(e.motorModel == 16 && e.axleCount == 11 && e.passengerCapacity == 1752, "ExtCapa[23]: model %d axles %d capacity %d",
          e.motorModel, e.axleCount, e.passengerCapacity);
    CHECK(std::fabs(e.vehicleMass - 296.5f) < 1e-4f && std::fabs(e.motorForceWeight - 2.4f) < 1e-6f &&
          e.rollingResistanceCoeff == 1.0f && e.tunnelResistanceCoeff == 1.0f,
          "ExtCapa[23]: mass %.1f motor weight %.2f rolling %.1f tunnel %.1f", e.vehicleMass, e.motorForceWeight,
          e.rollingResistanceCoeff, e.tunnelResistanceCoeff);
    bool identity = true;
    for (int i = 0; i < kTrainFormationCount; ++i)
        identity = identity && kTrainFormationTable[i].frontExtCapa == i && kTrainFormationTable[i].rearExtCapa == -1;
    CHECK(identity, "TrainFormation @0x58a030: formation i = ExtCapa row i, no rear car (30 rows)");
    // ttTrainInit weight: 296.5 + (80 * 0.0007) * 1752; the original's TrnAllWeight register reads 394.6120 at the Osaki departure.
    Rig rig(23, 80.0f);
    const TrainPhysicsConfig& c = rig.state.physics.trainConfig;
    CHECK(std::fabs(c.totalWeight - 394.612f) < 2e-3f, "TrnAllWeight %.4f (original register 394.6120)", c.totalWeight);
    CHECK(c.frontMotorModel == 16 && c.totalAxles == 11 && c.rearExtCapa == -1 && std::fabs(c.frontCarLength - 20.0f) < 1.0f,
          "formation 23 resolves to motor model %d, %d cars, car length %.1f m", c.frontMotorModel, c.totalAxles, c.frontCarLength);
}

static void testPerLegInit() {
    // ttTrainInit runs at every leg start with the load rate of the station the train is stopped at (schedule_Yam_A01 rows 0/1: 80, 65).
    Rig rig(23, 80.0f);
    rig.state.trainFormationId = 23;
    rig.state.runStopRate = {80, 65, 64};
    rig.state.stationIndex = 0;
    ttTrainInitPhysics(rig.state);
    const float w0 = rig.state.physics.trainConfig.totalWeight;
    rig.state.stationIndex = 1;
    rig.state.train.speed = 10.0f;
    rig.state.train.gsensor = 50.0f;
    rig.brakeEnv.runtime.airBrakePress = 1234.0f;
    ttTrainInitPhysics(rig.state);
    const float w1 = rig.state.physics.trainConfig.totalWeight;
    CHECK(std::fabs(w0 - 394.612f) < 2e-3f && std::fabs(w1 - (296.5f + 65.0f * 0.0007f * 1752.0f)) < 2e-3f,
          "leg 0 weight %.3f t (rate 80), leg 1 weight %.3f t (rate 65)", w0, w1);
    CHECK(rig.state.train.speed == 0.0f && rig.state.train.gsensor == 0.0f && rig.brakeEnv.runtime.airBrakePress == 99999.0f,
          "ttTrainInit resets Speed, GSensePower and the air-brake pressure (BrakeInit 0x1b90f8: the 99999.0 sentinel)");
    rig.state.trainFormationId = 99;   // > 0x1d: the original returns before touching the weight
    CHECK(!ttTrainInitPhysics(rig.state) && rig.state.physics.trainConfig.totalWeight == w1, "an invalid formation leaves the config alone");
}

static void testMotorRows() {
    Rig rig(23, 80.0f);
    // getMotorPower's row is the notch clamped to the record's row count (halfword at +0, 5): ttTrainGo 0x1b9c9c.
    const int m = 16;
    CHECK(motorRowForNotch(rig.motorTables, m, 5) == 5 && motorRowForNotch(rig.motorTables, m, 9) == 5 &&
          motorRowForNotch(rig.motorTables, m, 3) == 3 && motorRowForNotch(rig.motorTables, m, 0) == 0 &&
          motorRowForNotch(rig.motorTables, m, -2) == 0, "motor row = clamp(notch, 0, rowCount 5)");
    // The force tables are indexed by km/h in 10 km/h steps, one row per power notch, and P5 > P3 > P1 at 20 km/h.
    float f1 = 0.0f, f3 = 0.0f, f5 = 0.0f;
    trainMotorForce(rig.motorTables, m, -1, 2.4f, 0.0f, 1, 20.0f, 0, f1);
    trainMotorForce(rig.motorTables, m, -1, 2.4f, 0.0f, 3, 20.0f, 0, f3);
    trainMotorForce(rig.motorTables, m, -1, 2.4f, 0.0f, 5, 20.0f, 0, f5);
    // (P3 and P5 saturate at the same table value at 20 km/h: the rows differ only at other speeds.)
    CHECK(f1 > 0.0f && f3 > f1 && f5 >= f3, "motor force at 20 km/h rises with the notch: P1 %.0f P3 %.0f P5 %.0f", f1, f3, f5);
    // DC_MotorPower walks back over zero padding: model 0, row 1 (P1) at 45 km/h extrapolates the last two real samples
    // (89 at 20 km/h, 69 at 30 km/h): 89 + (69 - 89) * 0.1 * (45 - 20) = 39 -> secondary table (idx 0): 500 + (39 - 50) * 0.02 * (1420 - 500).
    const float p1 = dcMotorPower(rig.motorTables.dcRecords[0], 1, 45.0f);
    CHECK(std::fabs(p1 - (500.0f + (39.0f - 50.0f) * 0.02f * (1420.0f - 500.0f))) < 0.05f,
          "DC_MotorPower row-end extrapolation (0x1b9db2 validity band +-0.01): %.2f", p1);
}

static void testP5Launch() {
    Rig rig(23, 80.0f);
    size_t next = 0;
    float firstSpeed = 0.0f;
    bool allOk = true;
    for (int k = 0; k <= 1320 && next < sizeof(kP5) / sizeof(kP5[0]); ++k) {
        const PhysicsOutput out = rig.frame(5, 0);
        // runMove is Speed * (1/216) per frame (ttTrainGo 0x1b9ba4) and the runtime m/s value is Speed / 3.6.
        if (std::fabs(out.runMove - out.speedKmh * kKmPerMFrame) > 1e-7f || std::fabs(out.speed * kKmhPerMps - out.speedKmh) > 1e-4f)
            allOk = false;
        if (k == 0) firstSpeed = out.speedKmh;
        if (static_cast<int>(kP5[next].offset) == k) {
            const Anchor& a = kP5[next];
            const float dv = out.speedKmh - a.speedKmh;
            const float dd = static_cast<float>(rig.runDist) - a.runDist;
            const float dg = out.gsensor - a.gsense;
            // The real Osaki grade is not modelled here: allow 0.15 km/h and 0.6 m (<0.3 % of the launch) and 0.5 of G.
            const bool ok = std::fabs(dv) < 0.15f && std::fabs(dd) < 0.6f && std::fabs(dg) < 0.5f;
            CHECK(ok, "P5 launch +%4d frames: %.4f km/h (original %.4f), %.3f m (%.3f), G %.2f (%.2f)", k, out.speedKmh,
                  a.speedKmh, rig.runDist, a.runDist, out.gsensor, a.gsense);
            ++next;
        }
    }
    CHECK(allOk, "runMove == Speed * (1/216) and speed[m/s] == Speed[km/h] / 3.6 on every frame");
    CHECK(std::fabs(firstSpeed - 0.0440f) < 2e-4f, "first live frame: %.6f km/h (original register 0.044045)", firstSpeed);
    CHECK(rig.maxG < 90.0f, "a normal P5 departure keeps the G-sensor at %.1f (< the 90 penalty threshold; it used to read 213 -> cap 100)",
          rig.maxG);
}

static void testBrake() {
    Rig rig(23, 80.0f);
    // Reach 60 km/h on P5, then brake B3 and B8; the rates follow getBrakePower / TrnAllWeight * 0.00054042373 per frame.
    for (int k = 0; k < 1500 && rig.state.train.speed * kKmhPerMps < 60.0f; ++k) rig.frame(5, 0);
    const float v0 = rig.state.train.speed * kKmhPerMps;
    CHECK(std::fabs(v0 - 60.0f) < 0.1f, "reached %.2f km/h on P5", v0);
    // B3: pressure target 0.5 * (9800 - 35.2 + v) per car pair, built at A/150 per frame; steady state ~2.3 km/h/s at 60 km/h.
    float vb = v0;
    for (int k = 0; k < 600; ++k) rig.frame(0, 3);   // 10 s
    vb = rig.state.train.speed * kKmhPerMps;
    const float decel = (v0 - vb) / 10.0f;
    CHECK(decel > 1.9f && decel < 2.4f, "B3 over 10 s from 60 km/h: %.2f km/h/s (steady 2.3 once the brake pressure has built)", decel);
    // Releasing leaves the air-brake pressure to decay (getBrakePower runs every frame at level 0): the brake still bites for a while.
    const PhysicsOutput rel = rig.frame(0, 0);
    CHECK(rel.brakeForce > 0.0f, "one frame after the B3 release the brake term is still %.2f kgf/t (smoothed release)", rel.brakeForce);
    for (int k = 0; k < 400; ++k) rig.frame(0, 0);
    CHECK(rig.frame(0, 0).brakeForce == 0.0f, "the pressure has fully released after 400 frames");
    // The service-brake G-sensor stays below the penalty threshold at highway speed, B8 at low speed spikes it (stop-jolt factor).
    Rig low(23, 80.0f);
    for (int k = 0; k < 900 && low.state.train.speed * kKmhPerMps < 40.0f; ++k) low.frame(5, 0);
    low.maxG = 0.0f;
    for (int k = 0; k < 600; ++k) low.frame(0, 8);
    CHECK(low.maxG > 60.0f && low.maxG <= 100.0f, "B8 from 40 km/h: G-sensor peak %.1f (original B8 run read 74.4 at 21 km/h)", low.maxG);
}

static void testGrade() {
    // CurveGradeRegist: a 1 % rise costs 10 kgf/t and slows the P5 launch.
    Rig flat(23, 80.0f);
    Rig hill(23, 80.0f);
    for (int k = 0; k < 600; ++k) {
        flat.frame(5, 0);
        hill.state.physics.gradeResist = 10.0f;
        hill.frame(5, 0);
    }
    CHECK(hill.state.train.speed < flat.state.train.speed, "uphill: %.2f km/h vs flat %.2f km/h after 10 s",
          hill.state.train.speed * kKmhPerMps, flat.state.train.speed * kKmhPerMps);
}

int main() {
    testTables();
    testPerLegInit();
    testMotorRows();
    testP5Launch();
    testBrake();
    testGrade();
    std::printf("\n%s (%d failures)\n", g_fail == 0 ? "ALL PASSED" : "FAILED", g_fail);
    return g_fail == 0 ? 0 : 1;
}
