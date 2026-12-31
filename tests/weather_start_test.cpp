// weather_start_test.cpp - the rain / fog particle draws of a rain diagram's first intro ticks against the original's rand.log (hl4, 2026-11-14).
//
// Evidence: the original's hold nro02 (Osaka C02, global diagram 32, rain; sequence lane + libc rand() logger, tools/lane/rand_log.c): the draws per logic tick from the first intro row
// (mmm 1, sMode 0), stamped with the sys count of the NEXT row (tick 0 below = initMapFunc 0x1e76c0's tick: _addviewcant's getRand(2) + the first DispFallRain call, intensity 1).
// The shared libc stream is glibc's seed-1 sequence; the first intro row's first draw is index 59. DispFallRain 0x1cb394 (only caller GameTask's active block 0x1e7440) spawns a rain drop
// when getRand(5) == 0 (DispRain_init 0x1ca9dc: getRand(5), [getRand(2)], getRand(0x17), getRand(300), getRandom(500) = two draws, getRand(500)) and a fog patch when getRand(8) == 0
// (DispFog_init 0x1cac54: getRand(8), [getRand(2)], getRand(0x26), getRand(1000), getRandom(500), getRand(100)); every idle slot draws its gate in every call. The test replays the port's
// weather module on the same stream from index 59 and checks the draw count of every one of the first 169 ticks (the 17 / 26 / 5 / 5 / 16 / 3 .. burst of the first ticks: the particles
// fill up, the rain drops stall at two live while the intensity counter ramps 1 .. 20, the first fog patch falls out at tick ~170, where startMapFunc's cab-sway draw joins).
// The port's pre-fix behaviour (DispFallRain ran in the start demo's frames, and the spawn returned before its gate draws while no renderer camera block was published) fails this test.
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/libc_rand.h"
#include "../src/render/weather.h"

using namespace dgf;

static int g_failures = 0;
static void check(bool cond, const char* what) {
    if (!cond) {
        ++g_failures;
        std::printf("[FAIL] %s\n", what);
    } else {
        std::printf("[PASS] %s\n", what);
    }
}

static libcrand::GlibcRand g_stream;
static int g_draws = 0;
static int streamRand(int bound) {
    ++g_draws;
    return bound > 0 ? g_stream.next() % bound : 0;
}

// the original's draws per tick (hold nro02, rand.log stamp = sys of the row; tick 0 = the first intro row's stamp)
static const int kTickDraws[169] = {
    17, 26, 5, 5, 16, 3, 3, 3, 9, 7, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 8, 3, 14, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 7, 1, 1, 1, 1, 7, 1, 1, 1, 2, 2, 2, 2, 8, 1, 2, 2, 7, 1, 1, 1, 1, 1, 1, 3,
    3, 3, 3, 9, 2, 2, 2, 2, 2, 2, 7, 1, 1, 1, 2, 2, 3, 3, 3, 3, 3, 9, 2, 2, 7, 2, 7, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 8, 7, 1, 1, 2, 3, 8, 2, 2, 3, 3, 3, 3, 3, 5, 5, 5, 11, 9,
    3, 3, 11, 9, 3, 3, 4, 9, 9, 2, 2, 2, 2, 2, 2, 7, 1, 1, 1, 1, 1, 2, 7, 1, 2, 3, 9, 2, 2, 2, 2, 2, 2, 7, 2, 3, 3, 3, 3, 8, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3};

int main() {
    GameState gs;
    GameLoop loop(gs);   // registers nativeGameSession
    GameState* s = nativeGameSession();
    // the state of a diagram start: nothing alive, intensity 0, the cab view, the train standing
    wea::setRng(streamRand);
    wea::setActive(1);
    wea::setRainMeta(2);
    wea::rainOn = -1;
    wea::zoneOn = -1;
    wea::intensity = 0;
    wea::rainLive = wea::fogLive = 0;
    wea::rainDirCnt[0] = wea::rainDirCnt[1] = 0;
    wea::fogDirCnt[0] = wea::fogDirCnt[1] = 0;
    wea::lagX = wea::lagY = wea::lagZ = 0.0f;
    wea::streakAngle = 0.0f;
    wea::lineState = 0;
    wea::lastRunDist = 0.0f;
    wea::rainfallVec[0] = wea::rainfallVec[1] = wea::rainfallVec[2] = 0.0f;
    wea::saveViewMode = -1;
    wea::g_objCount = 0;
    for (auto& r : wea::raininf) r = wea::RainSlot{};
    for (auto& r : wea::foginf) r = wea::RainSlot{};
    if (s) {
        s->userViewType = 0;
        s->train.runDir = 1.0f;
        s->train.runMove = 0.0f;
        s->train.runDist = 0.0f;
        s->distNext = 1000.0f;
        s->diagramIndex = 1;
        s->route.hasPositionXYZ = true;
        s->route.positionXYZ[0] = s->route.positionXYZ[1] = s->route.positionXYZ[2] = 0.0f;
    }
    InitFallRain();
    check(wea::rainOn == 1 && wea::zoneOn == 1, "InitFallRain arms the rain (rainOn = zoneOn = 1)");

    // NO renderer camera block is published here: the original reads the window's camera block whatever it holds and always draws its gates
    check(!wea::g_cam.valid, "no camera block published (the sim-only / first-frame case)");

    g_stream.advanceTo(59);   // the draw index of the first intro row of nro02
    int firstBad = -1, got = -1;
    for (int t = 0; t < 169; ++t) {
        g_draws = 0;
        (void)streamRand(2);   // _addviewcant's getRand(2) of GameViewProc, earlier in the tick
        DispFallRain();
        if (g_draws != kTickDraws[t] && firstBad < 0) { firstBad = t; got = g_draws; }
    }
    if (firstBad >= 0) std::printf("first tick with another draw count: %d (port %d, original %d)\n", firstBad, got, kTickDraws[firstBad]);
    check(firstBad < 0, "the draws of the first 169 ticks equal the original's per tick (17, 26, 5, 5, 16, 3 ..)");
    check(wea::intensity == 20, "the intensity counter ramped to 20 (+1 per call)");

    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
