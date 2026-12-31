// nochbrake_shim_test.cpp - DGF_SHIM_COMPAT=1 (older name DGF_SHIM_NOFORCE=1): the setNochBrake gate of the PATCHED original the RPi5 census runs under (event-system study of 2026-11-12, item 5; the shim audit of
// 2026-11-13 made the REAL forced path the default: tests/nochbrake_real_test.cpp).
//
// setNochBrake 0x200630 tests `GameCondition & 0x204` at 0x20067a and, when it is set, forces Notch 0 / Brake brakeMax (and Dnoch 0 / Dbrake brakeMax). The desktop port shim the census originals run under
// ($HOME/dgf-port/port/src/input_shim.c install_departure_patches: byte 0x200681 0xd0 -> 0xe0, the `beq` of 0x200680 becomes an unconditional `b`) always skips that path, so every census timeline
// shows the driver's lever at the ATS emergency bit (gc 5: Chuo 13 hold, 28 281 rows with dnoch 5 / dbrake 0), at the departure sequence (gc 0x104) and at game over (gc 0x205: Yamanote 01, 48 rows, speed
// 34.45 -> 36.56 km/h under notch 5). The knob makes the port follow that patched game, for replays of those timelines; the ATC row (GameCondition & 8) behind the patched branch is untouched.
#include <cstdio>
#include <cstdlib>

#include "../src/gamelogic/game_loop.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { std::printf("[PASS] %s\n", msg); } \
    else { std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); g_fail++; } \
} while (0)

int main() {
    setenv("DGF_SHIM_COMPAT", "1", 1);   // before the first call: the gate reads it once
    {
        GameState gs;
        gs.notch = 5;
        gs.brake = 0;
        gs.gameCondition = GameCond::RUNNING | GameCond::EMERGENCY_BRAKE;   // gc 5: the ATS emergency bit
        setNochBrakeGate(gs);
        CHECK(gs.notch == 5 && gs.brake == 0, "ATS emergency bit (gc 5): the driver's lever stays (the patched original)");
        gs.gameCondition = GameCond::RUNNING | GameCond::EMERGENCY_BRAKE | GameCond::GAME_OVER;   // gc 0x205
        setNochBrakeGate(gs);
        CHECK(gs.notch == 5 && gs.brake == 0, "game over (gc 0x205): the driver's lever stays (Yamanote 01: notch 5 / brake 0 for its 48 rows)");
        gs.notch = 0;
        gs.brake = 1;
        setNochBrakeGate(gs);
        CHECK(gs.notch == 0 && gs.brake == 1, "game over with B1 (Chuo 23, Osaka 33: brake 1 for 181 / 305 rows): B1 stays");
        gs.gameCondition = GameCond::RUNNING | GameCond::ATC_FORCE;
        gs.notch = 5;
        setNochBrakeGate(gs);
        CHECK(gs.notch == 0 && gs.brake == 8, "the ATC row (GameCondition & 8) behind the patched branch still holds B8 / N");
    }
    if (g_fail) { std::printf("%d failure(s)\n", g_fail); return 1; }
    std::printf("nochbrake_shim_test OK\n");
    return 0;
}
