// fade_out_map_test.cpp - the game-over fade-out (graphics/fade_out_map.h, fadeOutMapFunc mode 8 0x1e8248 and mapFade 0x1e7f40)
// against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree):
//   fadeOutMapFunc(-1): fadeOutMap::mode = 0, ::frame = 0, outGameSp(), ::mode = 1
//   mode 1: ++frame; if (frame > 0x3b) mode = 2                      (a 60-frame hold of the scene)
//   mode 2: mapFade(1) until the screen is black (checkFadeMode() == 1), then mode = 3 and RendMapOFF() (0x20975d)
//   mode 3: endMapStation(), the function mode becomes 1; the next call hands over with setMainMapMode(4) (endMapFunc).
// The host side of the retry (mapFade(0) of the next map) and the black hold between the two (nothing is drawn after
// RendMapOFF until the next fade-in) are the port's own seams and are checked for their order only.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/fade_out_map.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(8);
    initSprPool(0x40);

    int outGameSpCalls = 0, endStationCalls = 0;
    std::vector<int> modeReq;
    fadeout::hooks().outGameSp = [&] { ++outGameSpCalls; };
    fadeout::hooks().endMapStation = [&] { ++endStationCalls; };
    fadeout::hooks().setMainMapMode = [&](int m) { modeReq.push_back(m); };

    gs.mapRendFlag = 1;
    fadeout::init();
    CHECK(outGameSpCalls == 1, "fadeOutMapFunc(-1): outGameSp once");
    CHECK(fadeout::st().mode == 1 && fadeout::st().frame == 0 && fadeout::st().funcMode == 0, "mode 1, frame 0");
    CHECK(!fadeout::st().hold && gs.mapRendFlag == 1, "nothing held, the map is live");

    // mode 1: the scene holds for 60 frames (frame > 0x3b), the screen is not dimmed
    int steps = 0;
    while (fadeout::st().mode == 1 && steps < 200) { fadeout::step(); ++steps; }
    CHECK(steps == 0x3c && fadeout::st().mode == 2, "60 steps of hold, then mode 2");
    CHECK(gs.dispfade == 0, "no fade yet");

    // mode 2: mapFade(1): outFade(0) starts the fade (dispfade 4), the box alpha ramps by the frame counter, dispfade 1 = black
    fadeout::step();
    CHECK(gs.dispfade == 4 && gs.mapFadeLen == 1, "mapFade(1): outFade, dispfade 4");
    int fadeSteps = 1;
    while (fadeout::st().mode == 2 && fadeSteps < 400) { fadeout::step(); ++fadeSteps; }
    CHECK(fadeout::st().mode == 3 && gs.dispfade == 1, "the fade ends black (dispfade 1), mode 3");
    CHECK(gs.mapRendFlag == 0, "RendMapOFF at the end of mode 2");
    CHECK(fadeout::st().hold, "the host holds the black from here");
    CHECK(endStationCalls == 0 && modeReq.empty(), "endMapStation / hand-over not yet");

    // mode 3: endMapStation once, then the hand-over to endMapFunc (mode 4); the hold lasts through both
    fadeout::step();
    CHECK(endStationCalls == 1 && fadeout::st().funcMode == 1 && modeReq.empty(), "mode 3: endMapStation, function mode 1");
    CHECK(fadeout::st().hold, "still held");
    fadeout::step();
    CHECK(modeReq.size() == 1 && modeReq[0] == static_cast<int>(MainMapMode::End), "setMainMapMode(4)");
    CHECK(static_cast<int>(MainMapMode::End) == 4, "mode 4 is endMapFunc");
    CHECK(fadeout::st().hold, "still held until the next map fades in");

    // the retry: the next map's startMapFunc(-1) draws the black curtain (fadeInMap(-1) = mapFade(-1) + mapFade(0): inFade(0)) and pumps mapFade(0) every
    // frame; the host releases the hold with the first Start frame (main.cpp), nothing in fade_out_map.h does it by itself
    CHECK(fadeout::st().hold, "still held before the retry's first frame");
    fadeInMap(-1);
    CHECK(gs.dispfade == 2, "mapFade(0): inFade(0), dispfade 2");
    CHECK((gs.mapFadeP[4] >> 24) == 0x80, "the curtain is fully black (alpha 0x80)");
    CHECK((gs.fadeRegpoly[2][4] >> 24) == 0x80, "the first fade-in frame is fully black (alpha 0x80)");
    int pumps = 1;
    while (fadeInMap(0) != 0 && pumps < 400) ++pumps;
    CHECK(pumps < 400 && gs.dispfade == 0, "the fade-in ends with the scene visible");
    CHECK(fadeSteps > 10 && pumps > 10, "both fades take many frames");

    // a second game over starts from a clean state: init() drops a hold left over from the first
    fadeout::st().hold = true;
    fadeout::init();
    CHECK(!fadeout::st().hold && fadeout::st().mode == 1, "init clears the hold");

    if (failures) { std::printf("fade_out_map_test: %d FAILED\n", failures); return 1; }
    std::printf("fade_out_map_test: all checks passed\n");
    return 0;
}
