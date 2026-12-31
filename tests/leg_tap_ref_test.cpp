// leg_tap_ref_test.cpp - setEventFuncTblPos runs setFrontSectionSE 0x1bbe60 at EVERY leg start, so the rail-tap reference position (gamese_lowerneeds+0x2c, setRailTapSE 0x1bbd14: _RunPos while frontChk == 1)
// is stamped at a leg start whose event cursors did not move.
//
// Evidence: the natural-drive hold swf_y01_s1 of the original (Yamanote 01, rand.log + timeline.csv, hl3 2026-11-14): in leg 2 the shared libc stream carries one extra draw at the runs 1.014, 26.033,
// 51.399, 76.455, 101.444, 126.471, 151.459 m = the first rail-tap entry (metervol_std[0].dist = 1.0 m) of every 25 m interval of controlRailTapSe 0x1df280 (soundRand(3) = getRand(3)), i.e. the
// reference is the leg's start. The port stamped it only where a cursor moved (`reseated != 0`) and kept leg 1's branch-point stamp (58.756 m), so its first leg-2 tap fell at run 5.80 m
// (kDist 2001.05 over the stale reference) and every later one 44 .. 137 ticks off.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/event_system.h"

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
    // --optout: DGF_LEG_SECTION_SE=0 (set by CMake) keeps the moved-cursor condition
    const bool optOut = argc > 1 && std::strcmp(argv[1], "--optout") == 0;
    GameState gs;
    nativeGameSession() = &gs;
    gs.evt = EventState{};
    evtsys::EventTag end;
    std::memset(static_cast<void*>(&end), 0, sizeof end);
    end.sectionIndexOrUse = -1;
    // the sound list: a rail tap category tag (0x88) behind the leg start, a branch point ahead; no cursor moves at this leg start
    gs.evt.groups[1] = {tagAt(0x88, 2000.0f, -1, -1), tagAt(0x82, 2300.0f, 1, 0), end};
    gs.evt.groups[2] = {end};
    gs.evt.groups[0] = {end};
    gs.evt.groups[3] = {end};
    gs.evt.groupCount[1] = 2;
    gs.evt.monotoneCursor = true;
    gs.evt.built = true;
    gs.evFrameOn = true;
    gs.train.runDir = 1.0f;
    gs.stationTrainLen = 0.0f;
    gs.evt.cursor[1] = gs.evt.backCursor[1] = 1;   // between the tap tag and the branch point, already at its seat
    gs.runPos = 2054.0f;                           // the leg-2 seat
    GameseNeeds& N = gameseNeeds();
    N.setF(ln::kRefPos, 58.7558f);          // leg 1's stamp (the branch point at 58.756 m)
    evtsys::legStartPrime(&gs);
    if (optOut) {
        CHECK(N.f(ln::kRefPos) == 58.7558f, "DGF_LEG_SECTION_SE=0: the reference keeps leg 1's stamp");
    } else {
        CHECK(N.f(ln::kRefPos) == 2054.0f, "the leg start stamps the tap reference = _RunPos (setRailTapSE with frontChk == 1)");
        CHECK(N.i(ln::kTapCat) == 0, "the tap category of the 0x88 tag behind the seat");
    }
    nativeGameSession() = nullptr;
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
