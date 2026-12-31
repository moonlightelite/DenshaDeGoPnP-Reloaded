// leg_reseat_test.cpp - the event cursors of a later leg are re-seated at its stop start (trStInitMainStation 0x210780 -> trStSetMainStationEvent 0x20e870, Ghidra and Binary Ninja agree),
// so the tags between the seat and the point a stop-line overrun ended the leg before fire again.
//
// Evidence: the natural-drive hold of Chuo 13 on the unpatched original (shim audit, run r1, 2026-11-13): leg 3 ended in an ATS stop 188 m beyond leg 4's seat (6 462.3 m), inside the dark tunnel
// that starts at the 0xb5 entry at 6 569.3 m. In leg 4 the original's timeline steps from 0.0361176 to 0.0351982 km/h per tick at its row 3896 (L 51771, run 107.24 m of the leg =
// 6 569.5 m): speed 40.9701958 -> 41.005394 (the port, without the tunnel flag: 41.0063095) = TunnelRegist 0x1ba524 (coefficient 1 * 1.7 kgf/t) from that tick on, because the 0xb5 sound-group tag
// (setSideWindSE 0x1bbdd8: setTunnelFlg(1)) fires again. The port's cursors were forward-only: the 0xb5 sat behind the sound cursor the overrun had left, and the flag never came on.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

#include "gamelogic/game_loop.h"
#include "gamelogic/event_system.h"
#include "gamelogic/physics_formation_tables.h"
#include "gamelogic/physics_tables.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

static uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof u);
    return u;
}

static evtsys::EventTag tagAt(int type, float pos, int cls, int id) {
    evtsys::EventTag t;
    std::memset(static_cast<void*>(&t), 0, sizeof t);
    t.type = type;
    t.pos = pos;
    t.sectionIndexOrUse = 0;
    t.eventDispatchClass = cls;
    t.eventDispatchId = id;
    return t;
}

int main(int argc, char** argv) {
    // --optout: DGF_LEG_EVRESEAT=0 (set by CMake) keeps the forward-only cursors
    const bool optOut = argc > 1 && std::strcmp(argv[1], "--optout") == 0;
    // 1. The step of the original's row 3896: the same ttTrainGo inputs with and without the tunnel flag (grade 0, curve resistance 0.0981656015, notch 5, formation 6 at Josyaritsu 85).
    {
        MotorPhysicsTableStorage motorStorage = loadEmbeddedMotorPhysicsTables();
        MotorPhysicsTables motorTables = motorStorage.view();
        BrakePhysicsTableStorage brakeStorage = loadEmbeddedBrakePhysicsTables();
        BrakePhysicsTables brakeTables = brakeStorage.view();
        BrakeEnvironmentState brakeEnv;
        SpeedLimitSystem limits;
        for (int tunnel = 0; tunnel < 2; ++tunnel) {
            GameState gs;
            gs.physics.motorTables = &motorTables;
            gs.physics.brakeTables = &brakeTables;
            gs.physics.brakeEnvironment = &brakeEnv;
            gs.mainMapMode = MainMapMode::Run;
            ttTrainInitPhysics(gs, 6, 85.0f);
            CHECK(std::fabs(gs.physics.trainConfig.totalWeight - 467.047f) < 1e-3f, "formation 6 at Josyaritsu 85: TrnAllWeight 467.047 t");
            const float v0 = 40.9701958f;   // the original's Speed at row 3895
            gs.train.speed = v0 / kKmhPerMps;
            gs.train.speedKmhShadow = v0;
            gs.train.speedKmhShadowMps = gs.train.speed;
            gs.notch = 5;
            gs.brake = 0;
            gs.inTunnel = tunnel;
            gs.physics.gradeResist = 0.0f;
            gs.physics.curveResist = 0.0981656015f;
            const PhysicsOutput out = physicsStep(gs.train, buildPhysicsInput(gs), limits);
            if (tunnel == 0)
                CHECK(bits(out.speedKmh) == bits(41.0063095f), "no tunnel flag: 41.0063095 km/h (the port's value in the hold's leg 4 before the fix)");
            else
                CHECK(bits(out.speedKmh) == bits(41.005394f), "tunnel flag on: 41.005394 km/h, bit for bit the original's row 3896");
        }
    }

    // 2. The cursors at the start of leg 4: the sound list holds the 0xb5 entry of the 420 m tunnel ahead of the seat, the leg before ended beyond it (cursor on the list sentinel).
    {
        GameState gs;
        nativeGameSession() = &gs;
        gs.evt = EventState{};
        evtsys::EventTag end;
        std::memset(static_cast<void*>(&end), 0, sizeof end);
        end.sectionIndexOrUse = -1;
        // sound list: a rail tap behind the seat, the 0xb5 entry at 6 569.3 m (registry row 24 = sel - 0xb4 + 23), the tunnel's end is a roof-band (effect group) 0xb7 at 6 989 m
        gs.evt.groups[1] = {tagAt(0x85, 6300.0f, -1, -1), tagAt(0xb5, 6569.3f, 1, 24), end};
        gs.evt.groups[2] = {tagAt(0xb6, 6355.0f, 2, 0), tagAt(0xb7, 6373.6f, 2, 0), tagAt(0xb6, 6464.0f, 2, 0), tagAt(0xb7, 6532.0f, 2, 0), tagAt(0xb7, 6989.0f, 2, 0), end};
        gs.evt.groupCount[1] = 2;
        gs.evt.groupCount[2] = 5;
        gs.evt.groups[0] = {end};
        gs.evt.groupCount[0] = 0;
        gs.evt.groups[3] = {end};
        gs.evt.groupCount[3] = 0;
        gs.evt.monotoneCursor = true;
        gs.evt.built = true;
        gs.evFrameOn = true;
        gs.train.runDir = 1.0f;
        gs.stationTrainLen = 0.0f;
        // the end of the previous leg: both cursors past the whole sound list / the roof band up to the 6 532 m exit
        gs.evt.cursor[1] = gs.evt.backCursor[1] = 2;
        gs.evt.cursor[2] = gs.evt.backCursor[2] = 4;
        gs.runPos = 6462.302f;   // leg 4's seat
        gs.inTunnel = 0;
        evtsys::legStartPrime(&gs);
        if (optOut) {
            CHECK(gs.evt.cursor[1] == 2 && gs.evt.backCursor[1] == 2, "DGF_LEG_EVRESEAT=0: the cursors keep the overrun's positions");
            nativeGameSession() = nullptr;
            std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
            return g_failures == 0 ? 0 : 1;
        }
        CHECK(gs.evt.cursor[1] == 1 && gs.evt.backCursor[1] == 1, "sound cursors back on the 0xb5 entry ahead of the seat (not on the list sentinel the overrun left)");
        CHECK(gs.evt.cursor[2] == 2 && gs.evt.backCursor[2] == 2, "effect cursors back on the 0xb6 canopy entry ahead of the seat (6 464 m)");
        CHECK(gs.inTunnel == 0, "the seat is outside any tunnel: the section-SE prime (nearest 0xb4/0xb5 behind: none) and the roof scan (0xb7 behind) leave the flag clear");
        CHECK(gs.evt.roofTop == 2, "the roof cursor rests on the 0xb6 ahead");
        gs.runPos = 6569.4f;   // the tick the 0xb5 is reached
        evtsys::checkEventFunc(1);
        CHECK(gs.inTunnel == 1, "the 0xb5 fires again in the new leg: setSideWindSE -> setTunnelFlg(1)");

        // a stop SHORT of the seat keeps the port's cursors (never moved forward by the re-seat)
        GameState g2;
        nativeGameSession() = &g2;
        g2.evt = EventState{};
        g2.evt.groups[1] = {tagAt(0x85, 6300.0f, -1, -1), tagAt(0xb5, 6569.3f, 1, 24), end};
        g2.evt.groups[2] = {end};
        g2.evt.groups[0] = {end};
        g2.evt.groups[3] = {end};
        g2.evt.groupCount[1] = 2;
        g2.evt.monotoneCursor = true;
        g2.evt.built = true;
        g2.evFrameOn = true;
        g2.train.runDir = 1.0f;
        g2.evt.cursor[1] = g2.evt.backCursor[1] = 0;
        g2.runPos = 6462.302f;
        evtsys::legStartPrime(&g2);
        CHECK(g2.evt.cursor[1] == 0 && g2.evt.backCursor[1] == 0, "a cursor that stands behind the seat's first-ahead tag stays where it is");
        nativeGameSession() = nullptr;
    }
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
