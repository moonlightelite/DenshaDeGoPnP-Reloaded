// cam_pin_test.cpp - locks the two audit pins of the cab roll (default off): DGF_VCANT_PIN (_ViewCant, 0x6d5614) and DGF_COMP_PIN (comp_addviewcant, 0x6d55d8).
//
// The moving-frame camera audit (local/research/moving_frame_camera_2026-11-10.md) compares the implementation with a frame of the ORIGINAL at the registers the
// frame gate (tools/lane/orig_cam_sync.sh) snapshots for that very frame. The roll of GameViewProc's CANT02 emit is _ViewCant + comp_addviewcant (0x1dc748; Ghidra and
// Binary Ninja agree); in a fixed-step lane the port draws no rocking (cabRollDrawnFor), and its random phase can never equal the original's, so the audit pins the
// two registers of the compared frame: the draw's roll is exactly pin_vcant + pin_comp, while the logic (the cant EMA state, _addviewcant's statics and getRand draw)
// keeps running on its own state. Without the pins nothing changes (test_game_view_cant_test).
//
// Measured on the original (Tokaido 44 p1300, frame stamped by the gate; shift-field fit of the Windows-lane frame at the right placement): the picture's comp is
// -0.168 deg = -0.00293 rad, the frame's roll residual vanishes (-0.000 deg, 0.15 px rms, masked MAE 15.8 -> 3.8) with DGF_COMP_PIN=-0.0029.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/game_view.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__); \
            std::printf("\n"); \
            g_fail++; \
        } \
    } while (0)

static uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

// A straight rail line, 8 points at 1.25 m pitch, constant cant 2.0 deg (as game_view_cant_test.cpp).
static AreaRouteBinding makeCantBinding() {
    static MapData map;
    static AreaPackData area;
    map.hasRouteTable = true;
    area.railStart = 0;
    area.hasSceneryTables = true;
    area.routeTable.count = 1;
    area.routeTable.entries.assign(1, RouteTableEntry{});
    auto& r = area.routeTable.entries[0];
    r.railStartIdx = 0;
    r.railEndIdx = 7;
    r.pointCount = 8;
    r.railTagStartIdx = 0;
    r.railTagEndIdx = 7;
    area.railTable.count = 8;
    area.railTable.entries.assign(8, RailTableEntry{});
    for (int i = 0; i < 8; i++) {
        auto& e = area.railTable.entries[i];
        e.x = static_cast<float>(i) * 1.25f;
        e.cantDegQ8 = 512;
    }
    AreaRouteBinding b;
    b.lineMap = &map;
    b.activeArea = &area;
    return b;
}

int main() {
    // the pins are read once (function-local statics): set them before the first GameViewProc; DGF_FIXED_DT_MS=100 makes the policy say "no rocking" (cabRollDrawnFor)
    setenv("DGF_FIXED_DT_MS", "100", 1);
    setenv("DGF_VCANT_PIN", "0.00117", 1);
    setenv("DGF_COMP_PIN", "-0.0029", 1);
    const float vPin = static_cast<float>(std::atof("0.00117"));
    const float cPin = static_cast<float>(std::atof("-0.0029"));

    AreaRouteBinding b = makeCantBinding();
    GameState s;
    s.gameViewInitPending = false;
    s.route.binding = &b;
    s.route.position.routeId = 0;
    s.route.position.dist = 1.0f;
    s.train.runDir = 1;
    s.train.runMove = 0.2f;           // 43.2 km/h: _addviewcant's cantRange (x - 10) * 0.00011428572 = 3.79e-3 rad
    s.cantAngle = 0.1f;
    s.viewTypeNative = 0;
    nativeGameSession() = &s;
    std::srand(1);
    float ema = 0.1f;                 // the cant EMA the logic must keep running on its own state (viewCantStep: (v + v * 6 + f) * 0.125 of the route's 2.0 deg)
    int rockingMoved = 0;
    for (int i = 0; i < 60; i++) {
        ema = viewCantStep(ema, 2.0f, 1);
        GameViewProc(s);
        CHECK(bits(s.cantAngle) == bits(ema), "frame %d: the cant EMA runs on its own state (%g vs %g)", i, s.cantAngle, ema);
        CHECK(s.viewFinal.set, "frame %d: viewFinal.set", i);
        CHECK(bits(s.viewFinal.rot[2]) == bits(vPin + cPin), "frame %d: roll = pin_vcant + pin_comp exactly (%g)", i, s.viewFinal.rot[2]);
        CHECK(bits(s.viewRoll()) == bits(s.viewFinal.rot[2]), "frame %d: viewRoll() is the emitted roll", i);
        if (s.addviewcantComp != 0.0f) rockingMoved++;
    }
    CHECK(rockingMoved > 30, "_addviewcant's own state keeps running under the pins (%d of 60 frames with a non-zero comp)", rockingMoved);
    // paused: CANT02 adds 0.0 instead of the rocking, the pinned _ViewCant is still the roll
    s.gameCondition = GameCond::PAUSE;
    GameViewProc(s);
    CHECK(bits(s.viewFinal.rot[2]) == bits(vPin), "paused: roll = pin_vcant (no rocking term)");
    nativeGameSession() = nullptr;
    if (g_fail) {
        std::printf("cam_pin_test: %d FAILURES\n", g_fail);
        return 1;
    }
    std::printf("cam_pin_test: all passed\n");
    return 0;
}
