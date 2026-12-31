// event_section_test.cpp - the section gate of the event cursors (checkEventFunc_sub 0x1bb128 / checkEventFunc 0x1bb3f4 / trEvCheckEventI 0x1c1fb4, Ghidra and Binary Ninja read):
//   * EVENT_TAG +4 carries trEvSetEventDist's section (0x210060, copied into every group list by trEvInitMainEventGrpTable 0x1c18e4) and _NowSection (0x6ec174, written only by
//     trStSetMainStationEvent 0x20e870: a run / leg start and a non-stop pass) gates the cursor advance of the GAME (0) and TAIKOU (3) groups only, in the head scan AND the tail scan: the gate
//     word handed to checkEventFunc_sub is CSWTCH.4466 @0x425278 = {0, 1, 1, 0} (`param_5 == 0` = gated). Natural-drive census 2026-11-12: after a stop-line overrun (Osaka 32 tick 11161, Chuo 13
//     11532, Tokaido 44 leg 2 18917) the original's group-0 cursor stays on the first event of the next station's section and fires nothing; the port fired the signal behind the stop marker.
//   * the comparison follows the original's _RunDir: stage direction 0 (a reverse run) numbers its sections downwards and gates `section < _NowSection`.
//   * checkEventFunc advances the head cursor by ONE event per frame (the port used to skip the handler-less events behind the train in one frame: the third pass of the original works on the
//     dead *Point1000 cursor, whose +0xc handler words are all 0).
//   * trEvCheckEventI returns before checkEventFunc(0..3) on the frame of a station pass (eventPassLine == 1).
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

// a handler-less event of group g (the station-band selectors of the game group: id 0..21 have no handler; the sound group's 0x15 is id 0)
static evtsys::EventTag tagAt(int g, float pos, int section) {
    evtsys::EventTag t;
    std::memset(static_cast<void*>(&t), 0, sizeof t);
    t.type = (g == 0) ? 0x15 : 0x15;
    t.pos = pos;
    t.sectionIndexOrUse = section;
    t.eventDispatchClass = g;
    t.eventDispatchId = 0;
    return t;
}
static evtsys::EventTag sentinel() {
    evtsys::EventTag e;
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    e.sectionIndexOrUse = -1;
    return e;
}

// four events, sections {0, 0, 1, 1}, at 100 / 200 / 300 / 400 m
static void setup(GameState& gs, int g, const int (&sec)[4], bool reverse) {
    gs.evt = EventState{};
    const float pos[4] = {100.0f, 200.0f, 300.0f, 400.0f};
    for (int i = 0; i < 4; ++i) gs.evt.groups[g].push_back(tagAt(g, pos[i], sec[i]));
    gs.evt.groups[g].push_back(sentinel());
    gs.evt.groupCount[g] = 4;
    gs.evt.monotoneCursor = true;
    gs.evt.built = true;
    gs.evt.sectionsValid = true;
    gs.evt.posReversed = reverse;
    gs.evStageDir = reverse ? 0 : 1;
    gs.evPtp = true;
    gs.train.runDir = reverse ? -1.0f : 1.0f;
    gs.runPos = 1000.0f;   // far beyond every event: an overrun
    gs.stationTrainLen = 0.0f;
}

int main() {
    // 1. forward run, game group: the cursor stops at the first section-1 event while _NowSection is 0 and goes on when it becomes 1 (head and tail cursor alike)
    {
        GameState gs;
        nativeGameSession() = &gs;
        const int sec[4] = {0, 0, 1, 1};
        setup(gs, 0, sec, false);
        gs.nowSection = 0;
        for (int k = 0; k < 10; ++k) evtsys::checkEventFunc(0);
        CHECK(gs.evt.cursor[0] == 2, "game group: the head cursor rests on the first event of section 1 while _NowSection = 0 (the overrun)");
        CHECK(gs.evt.backCursor[0] == 2, "game group: the tail cursor is gated by the same section (the gate word of group 0 covers both scans)");
        gs.nowSection = 1;
        for (int k = 0; k < 10; ++k) evtsys::checkEventFunc(0);
        CHECK(gs.evt.cursor[0] == 4 && gs.evt.backCursor[0] == 4, "game group: both cursors reach the sentinel once _NowSection = 1");
    }
    // 2. one event per frame (the head scan only; the port's bulk skip of handler-less events behind the train is gone)
    {
        GameState gs;
        nativeGameSession() = &gs;
        const int sec[4] = {0, 0, 0, 0};
        setup(gs, 0, sec, false);
        evtsys::checkEventFunc(0);
        CHECK(gs.evt.cursor[0] == 1, "one frame moves the head cursor by one event (checkEventFunc_sub steps one record per call)");
        evtsys::checkEventFunc(0);
        CHECK(gs.evt.cursor[0] == 2, "the second frame by one more");
    }
    // 3. sound and effect groups are never section-gated; the taikou group is
    for (int g = 1; g <= 3; ++g) {
        GameState gs;
        nativeGameSession() = &gs;
        const int sec[4] = {0, 0, 1, 1};
        setup(gs, g, sec, false);
        gs.nowSection = 0;
        for (int k = 0; k < 10; ++k) evtsys::checkEventFunc(g);
        if (g == 3) CHECK(gs.evt.cursor[3] == 2, "taikou group: gated (CSWTCH.4466[3] = 0)");
        else CHECK(gs.evt.cursor[g] == 4, g == 1 ? "sound group: never gated (CSWTCH.4466[1] = 1)" : "effect group: never gated (CSWTCH.4466[2] = 1)");
    }
    // 4. reverse run (stage direction 0, _RunDir -1): sections count down and the gate is `section < _NowSection`; the port's lists of this frame ascend in distance ahead
    {
        GameState gs;
        nativeGameSession() = &gs;
        const int sec[4] = {2, 2, 1, 1};
        setup(gs, 0, sec, true);
        gs.nowSection = 2;
        for (int k = 0; k < 10; ++k) evtsys::checkEventFunc(0);
        CHECK(gs.evt.cursor[0] == 2, "reverse run: events of a section below _NowSection are held back (stage direction 0: `section < _NowSection` returns)");
        gs.nowSection = 1;
        for (int k = 0; k < 10; ++k) evtsys::checkEventFunc(0);
        CHECK(gs.evt.cursor[0] == 4, "reverse run: they pass once _NowSection has come down to their section");
    }
    // 5. sections not known (sectionsValid = false): nothing is gated, as before
    {
        GameState gs;
        nativeGameSession() = &gs;
        const int sec[4] = {0, 0, 1, 1};
        setup(gs, 0, sec, false);
        gs.evt.sectionsValid = false;
        gs.nowSection = 0;
        for (int k = 0; k < 10; ++k) evtsys::checkEventFunc(0);
        CHECK(gs.evt.cursor[0] == 4, "no sections (DGF_EVENT_SECTION=0 / no station frame): no gate");
    }
    // 6. the frame of a station pass returns before checkEventFunc(0..3) (trEvCheckEventI: eventPassLine() == 1)
    {
        GameState gs;
        nativeGameSession() = &gs;
        const int sec[4] = {0, 0, 0, 0};
        setup(gs, 0, sec, false);
        gs.evt.passSkipNext = true;
        evtsys::evtCheck(&gs);
        CHECK(gs.evt.cursor[0] == 0 && !gs.evt.passSkipNext, "the pass frame advances no cursor and clears the flag");
        evtsys::evtCheck(&gs);
        CHECK(gs.evt.cursor[0] == 1, "the next frame advances it");
    }
    // 7. checkTriggerPass's section half (controlSpeedLimit / controlHorn / controlAts / controlAtc): with no station frame, or sections unknown, the section does not hold an event back
    {
        GameState gs;
        nativeGameSession() = &gs;
        gs.evt.sectionsValid = false;
        gs.nowSection = 0;
        CHECK(evtsys::evTriggerSectionOk(&gs, 5), "evTriggerSectionOk: sections unknown -> true");
        gs.evt.sectionsValid = true;
        gs.evPtp = false;   // no station ids
        CHECK(evtsys::evTriggerSectionOk(&gs, 5), "evTriggerSectionOk: no station frame -> true");
    }
    // 8. the original's event frame (moveMap 0x1ee579: _RunPos = _StopPos - DistStop, EVENT_TAG +0x18 = the absolute walk position, both float32): evRunPosAbs / evTagPosAbs
    {
        GameState gs;
        nativeGameSession() = &gs;
        evtsys::AtsSigState& A = evtsys::atsSigState();
        A.metaValid = true;
        A.stopPos = {100.0f, 500.0f, 900.0f, 1300.0f};
        A.chainIds = {0, 1, 2, 3};
        gs.evPtp = true;
        gs.evStageDir = 1;
        gs.legSeqOffset = 0;
        gs.activeStation = 0;
        gs.runStationSeqKeys = {10, 11, 12, 13};
        gs.runStationSeqMode = {1, 1, 1, 1};
        gs.evt.absFrame = true;
        gs.train.distStop = 80.0f;
        float out = 0.0f;
        CHECK(evtsys::evRunPosAbs(&gs, out) && out == 420.0f, "_RunPos = _StopPos - DistStop with _StopPos the next stop's marker (station 1 at 500 m, 80 m to go)");
        gs.runStationSeqMode = {1, 0, 1, 1};
        CHECK(evtsys::evRunPosAbs(&gs, out) && out == 820.0f, "a pass station between is skipped: _StopPos is the next STOP's marker (station 2 at 900 m)");
        gs.runStationSeqMode = {1, 1, 1, 1};
        gs.train.distStop = -30.0f;
        CHECK(evtsys::evRunPosAbs(&gs, out) && out == 530.0f, "after an overrun (DistStop -30 m) the position is beyond the marker");
        gs.evStageDir = 0;
        gs.activeStation = 3;
        gs.train.distStop = 80.0f;
        CHECK(evtsys::evRunPosAbs(&gs, out) && out == 980.0f, "reverse run: _RunPos = DistStop + _StopPos (the next stop is station 2 at 900 m)");
        gs.evt.absFrame = false;
        CHECK(!evtsys::evRunPosAbs(&gs, out), "no absolute frame -> the port's relative frame stays");
        // the head scan: the relative position says 'reached', the absolute one does not
        GameState g2;
        nativeGameSession() = &g2;
        const int sec[4] = {0, 0, 0, 0};
        setup(g2, 1, sec, false);
        for (int i = 0; i < 4; ++i) evtsys::evTagSetPosAbs(g2.evt.groups[1][static_cast<size_t>(i)], 600.0f + 100.0f * i);
        g2.evt.absFrame = true;
        g2.legSeqOffset = 0; g2.activeStation = 0;
        g2.runStationSeqKeys = {10, 11}; g2.runStationSeqMode = {1, 1};
        g2.train.distStop = 80.0f;   // _RunPos = 500 - 80 = 420: no event (600 ..) reached in the absolute frame although runPos 1000 passes every relative position
        A.stopPos = {100.0f, 500.0f};
        A.chainIds = {0, 1};
        evtsys::checkEventFunc(1);
        CHECK(g2.evt.cursor[1] == 0, "absolute frame: an event at 600 m is not reached at _RunPos 420 m (the relative 100 m / runPos 1000 m would fire it)");
        g2.train.distStop = -150.0f;   // _RunPos = 650: the first event (600) is reached, the second (700) is not
        evtsys::checkEventFunc(1);
        evtsys::checkEventFunc(1);
        CHECK(g2.evt.cursor[1] == 1, "absolute frame: _RunPos 650 m passes the event at 600 m only");
    }
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
