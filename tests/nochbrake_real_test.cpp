// nochbrake_real_test.cpp - setNochBrake 0x200630's forced path as the REAL game runs it (shim audit of 2026-11-13, local/research/shim_audit_2026-11-13.md).
//
// The same program is registered three times (CMakeLists.txt) with the environment that selects the mode of setNochBrakeGate (game_loop.h, levergate::mode()):
//   dgf_nochbrake_real_test      no variable            REAL   (the default): `GameCondition & 0x204` forces Notch 0 / Brake 9 / Dnoch 0 / Dbrake 9, standing train included
//   dgf_nochbrake_compat_test    DGF_SHIM_COMPAT=1      COMPAT (the production shim of the RPi5 census originals patches the branch out: no forced path)
//   dgf_nochbrake_alias_test     DGF_SHIM_NOFORCE=1     COMPAT through its older name
//   dgf_nochbrake_legacy_test    DGF_EB_LEVER=0         LEGACY (the pre-audit default: game over forces a MOVING train only, the ATS bit never)
// Evidence of the real behaviour: the UNPATCHED original (audit shim, hold shimaudit_c13_unpatched): the 913 rows of the departure intro (gc 0x104) read notch 0 / brake 9 / dnoch 0 / dbrake 9 although the
// controller was released; decompile: setNochBrake 0x200630 (Ghidra and Binary Ninja), the `tst.w r2,#0x204` at 0x20067a and the two direct stores at 0x200696 / 0x200698.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../src/gamelogic/game_loop.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { std::printf("[PASS] %s\n", msg); } \
    else { std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); g_fail++; } \
} while (0)

int main() {
    const bool compat = std::getenv("DGF_SHIM_COMPAT") != nullptr || std::getenv("DGF_SHIM_NOFORCE") != nullptr;
    const bool legacy = std::getenv("DGF_EB_LEVER") != nullptr && std::getenv("DGF_EB_LEVER")[0] == '0';
    const bool real = !compat && !legacy;
    std::printf("mode: %s\n", real ? "REAL" : (compat ? "COMPAT" : "LEGACY"));
    const levergate::Mode m = levergate::mode();
    CHECK((real && m == levergate::Mode::Real) || (compat && m == levergate::Mode::Compat) || (legacy && m == levergate::Mode::Legacy), "levergate::mode() matches the environment");

    // The ATS emergency bit (gc 5): the stop-line overrun of the Chuo 13 hold.
    {
        GameState gs;
        gs.train.speed = 100.0f / kKmhPerMps;
        gs.notch = 5;
        gs.brake = 0;
        gs.gameCondition = GameCond::RUNNING | GameCond::EMERGENCY_BRAKE;
        setNochBrakeGate(gs);
        if (real) {
            CHECK(gs.notch == 0 && gs.brake == 9, "ATS emergency bit (gc 5): N / B9 (the unpatched original keeps brake 9 / notch 0 for the whole runaway window)");
            CHECK(gs.nochMax.dnoch == 0 && gs.nochMax.dbrake == 9, "ATS emergency bit: Dnoch 0 / Dbrake 9 (0x200696 / 0x200698)");
        } else {
            CHECK(gs.notch == 5 && gs.brake == 0, "ATS emergency bit (gc 5): the driver's lever stays (patched original / pre-audit port)");
        }
        // the window ends: ReadControl's registers are the physical lever again (the unpatched original: the lever is the driver's the frame the bit clears)
        gs.gameCondition = GameCond::RUNNING;
        setNochBrakeGate(gs);
        CHECK(gs.notch == 5 && gs.brake == 0, "the bit clears: the lever is back at its physical position (notch 5 / brake 0)");
        CHECK(!gs.leverForced, "no forced window left");
    }
    // The departure intro (initMapFunc: GameConditionBk = 0x104, a STANDING train, the controller released): the 913 rows of the unpatched hold read notch 0 / brake 9 / dnoch 0 / dbrake 9.
    {
        GameState gs;
        gs.train.speed = 0.0f;
        gs.notch = 0;
        gs.brake = 0;
        gs.nochMax.dnoch = 0;
        gs.nochMax.dbrake = 0;
        gs.gameCondition = GameCond::BOARDING_INIT;
        setNochBrakeGate(gs);
        if (real) {
            CHECK(gs.notch == 0 && gs.brake == 9, "departure intro (gc 0x104): N / B9 although the controller is released");
            CHECK(gs.nochMax.dbrake == 9 && gs.nochMax.dnoch == 0, "departure intro: Dbrake 9 is written directly, also while GameCondition & 0x102 freezes the tail update");
        } else {
            CHECK(gs.notch == 0 && gs.brake == 0 && gs.nochMax.dbrake == 0, "departure intro (gc 0x104): the driver's lever, Dbrake stays 0 (patched original)");
        }
        // mapstart_DoorClose: GameConditionBk &= 0xfffffefb -> the next frame's GameCondition carries neither 0x4 nor 0x100
        gs.gameCondition = 0;
        setNochBrakeGate(gs);
        CHECK(gs.notch == 0 && gs.brake == 0, "after mapstart_DoorClose the lever is the controller's again (N / B0)");
    }
    // Game over (0x200 | 0x4 = 0x204 in GMOVER_SET; the census holds show gc 0x205): moving and standing.
    {
        GameState gs;
        gs.gameCondition = GameCond::RUNNING | GameCond::EMERGENCY_BRAKE | GameCond::GAME_OVER;   // gc 0x205
        gs.train.speed = 34.0f / kKmhPerMps;
        gs.notch = 5;
        gs.brake = 0;
        setNochBrakeGate(gs);
        if (!compat) CHECK(gs.notch == 0 && gs.brake == 9, "game over, moving: N / B9 (the real game brakes at EB x4: Yamanote 01's 48 rows ended 4.64 km/h below the patched run; the legacy port forced it too)");
        else CHECK(gs.notch == 5 && gs.brake == 0, "game over, moving: the driver's lever (patched original)");
        gs.gameCondition = GameCond::RUNNING | GameCond::GAME_OVER;   // 0x201: the pure game-over bit
        gs.train.speed = 34.0f / kKmhPerMps;
        gs.notch = 5;
        gs.brake = 0;
        gs.leverForced = false;
        setNochBrakeGate(gs);
        if (compat) CHECK(gs.notch == 5 && gs.brake == 0, "game-over bit alone, moving: the driver's lever (patched original)");
        else CHECK(gs.notch == 0 && gs.brake == 9, "game-over bit alone, moving: N / B9");
        gs.train.speed = 0.0f;
        gs.notch = 0;
        gs.brake = 0;
        gs.leverForced = false;
        setNochBrakeGate(gs);
        if (real) CHECK(gs.notch == 0 && gs.brake == 9, "game over, STANDING: N / B9 (setNochBrake has no speed test; the overlay captures nrc1 / nrc2 / hrfgo were taken under the patched branch)");
        else CHECK(gs.notch == 0 && gs.brake == 0, "game over, standing: the driver's lever (patched original / pre-audit port)");
    }
    // The raw lever survives a forced window: keys change it during the window (main.cpp gives the position back before the keys are read).
    if (real) {
        GameState gs;
        gs.train.speed = 80.0f / kKmhPerMps;
        gs.notch = 4;
        gs.brake = 2;
        gs.gameCondition = GameCond::RUNNING | GameCond::EMERGENCY_BRAKE;
        setNochBrakeGate(gs);
        CHECK(gs.notch == 0 && gs.brake == 9 && gs.leverForced && gs.leverRawNotch == 4 && gs.leverRawBrake == 2, "window start: the physical lever (4 / 2) is kept");
        setNochBrakeGate(gs);   // a second sim frame of the same loop iteration must not overwrite the saved position with the forced one
        CHECK(gs.leverRawNotch == 4 && gs.leverRawBrake == 2, "a second forced frame keeps the saved position");
        gs.notch = gs.leverRawNotch; gs.brake = gs.leverRawBrake; gs.leverForced = false;   // what main.cpp does before the key edges
        gs.brake = 1;                                                                        // the player releases one step during the window
        setNochBrakeGate(gs);
        CHECK(gs.notch == 0 && gs.brake == 9 && gs.leverRawNotch == 4 && gs.leverRawBrake == 1, "a key moves the lever during the window: the saved position follows it, the registers stay forced");
        gs.gameCondition = GameCond::RUNNING;
        setNochBrakeGate(gs);
        CHECK(gs.notch == 4 && gs.brake == 1, "window end: notch 4 / brake 1");
    }
    // The ATC row (gc & 8) sits behind the forced path in every mode.
    {
        GameState gs;
        gs.gameCondition = GameCond::RUNNING | GameCond::ATC_FORCE;
        gs.train.speed = 80.0f / kKmhPerMps;
        gs.notch = 5;
        setNochBrakeGate(gs);
        CHECK(gs.notch == 0 && gs.brake == 8 && gs.hardBrakeFlg == 1, "the ATC row (GameCondition & 8) holds B8 / N");
    }
    if (g_fail) { std::printf("%d failure(s)\n", g_fail); return 1; }
    std::printf("nochbrake_real_test OK\n");
    return 0;
}
