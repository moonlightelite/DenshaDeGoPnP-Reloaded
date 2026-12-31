// fade_in_map_test.cpp - fadeInMap (0x1e7fe5) / mapFade (0x1e7f40) / procFade (0x1b7a78) against the decompile (Ghidra and Binary Ninja):
// the hold of startMapFunc's prologue calls fadeInMap(-1) once per frame (mapFade(-1): the black curtain and a procFade, then mapFade(0): inFade(0) and a
// second procFade), the fade-in (dispfade 2) advances the counter by 3 per procFade and restarts (dispfade 0 -> inFade(0) again) every 24 frames of hold;
// case 1's fadeInMap(0) reports 0 two calls after the fade ended.
//
// The expected lengths are the independent simulation tools/lane/fade_sim.py (same call sequence); the original's own readout agrees: a run has 61 hold calls
// before case 0 (the -1 init, 59 counted frames, one taikou-read frame) and OpenStationInt came on the frame with morimori_wait 84 = 24 case-1 frames after case 0
// ($HOME/agent_data/hudblend/orig_intro_in1_shots.log, shot intro_000 .. intro_002).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);       \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

static GameState gs;

static void reset() {
    std::memset(static_cast<void*>(&gs), 0, sizeof(gs));
    new (&gs) GameState();
    nativeGameSession() = &gs;
}

// n hold calls, the case-0 call, then the case-1 calls until fadeInMap(0) reports 0: the number of case-1 calls
static int case1Calls(int n) {
    reset();
    for (int i = 0; i < n; ++i) fadeInMap(-1);
    fadeInMap(-1);   // case 0
    int calls = 0;
    while (calls < 200) {
        ++calls;
        if (fadeInMap(0) == 0) break;
    }
    return calls;
}

int main() {
    // the first hold calls: inFade(0) at the first mapFade(0) (counter 0, dispfade 2); every call advances the counter by 6 (two procFade calls)
    reset();
    fadeInMap(-1);
    CHECK(gs.dispfade == 2 && gs.fadeWork2 == 3, "call 1: inFade(0) then one procFade (cnt 0 -> 3)");
    fadeInMap(-1);
    CHECK(gs.dispfade == 2 && gs.fadeWork2 == 9, "call 2: two procFade calls (3 -> 9)");
    for (int i = 3; i <= 25; ++i) fadeInMap(-1);
    CHECK(gs.dispfade == 2 && gs.fadeWork2 == 3, "call 25's first procFade ends the fade (dispfade 0) and its mapFade(0) restarts it (inFade, cnt 3 after the procFade)");
    CHECK(gs.mapFadeLen == 1, "the curtain's mapFade(0) set len = 1");

    // case 1 length by the number of hold calls before it: a 24-call period
    CHECK(case1Calls(60) == 26, "60 hold calls: 26 case-1 calls");
    CHECK(case1Calls(61) == 24, "61 hold calls: 24 case-1 calls (the original's readout: OpenStationInt at morimori_wait 84)");
    CHECK(case1Calls(37) == 24 && case1Calls(85) == 24, "the period of the sawtooth is 24 calls");
    CHECK(case1Calls(59) == 28 && case1Calls(0) == 50, "59 hold calls: 28; none: 50");

    // fadeInMap(0) after the fade: mapFade(0) returns 0 (mode 1), then mode 1 -> 2 (returns 1), then mode 2 -> 0
    reset();
    fadeInMap(-1);
    int r = 1, k = 0;
    while (r != 0 && k < 200) { r = fadeInMap(0); ++k; }
    CHECK(r == 0 && gs.mapFadeMode == 2, "fadeInMap(0) ends in mode 2");
    CHECK(fadeInMap(0) == 0, "and stays 0");
    // a hold frame re-arms it (fadeInMap(-1): mode = 0)
    fadeInMap(-1);
    CHECK(gs.mapFadeMode == 0, "fadeInMap(-1) resets the mode");

    if (failures == 0) {
        std::printf("[PASS] fade_in_map_test\n");
        return 0;
    }
    std::printf("%d FAILURES\n", failures);
    return 1;
}
