// navi_signal_aspect_test.cpp - the aspect the navi strip's _put_signal (0x1d45b4) reads: getTriggerSignal 0x1bcc2c (the runtime signal table of 0x1c-byte slots; the scan ends at the first slot
// whose +0x14 word is 0; a slot is the one whose EVENT_TAG is the event) and choiceSinal 0x1bcf08 (max of the three inputs, 5 / 6 read as 4; no slot -> 0). Coverage census 2026-11-12: the port drew
// every strip signal with aspect group 0 (green); the original shows the red lamp (aspect 4) of the stop station's signal.
#include <cstdio>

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

int main() {
    evtsys::AtsSigState& A = evtsys::atsSigState();
    A = evtsys::AtsSigState{};
    A.rec[0].chain = -1; A.rec[0].ev = 5;  A.rec[0].ac = 4;                       // the stop station's signal: +0xc = 4
    A.rec[1].chain = -2; A.rec[1].ev = 9;  A.rec[1].a8 = 2; A.rec[1].a10 = 1;     // the train ahead: +8 = 2
    A.rec[2].chain = 2;  A.rec[2].ev = 12; A.rec[2].a10 = 6;                      // 6 reads as 4
    A.rec[3].chain = 0;  A.rec[3].ev = 15; A.rec[3].ac = 4;                       // a dead slot ends the scan
    A.rec[4].chain = 1;  A.rec[4].ev = 20; A.rec[4].ac = 4;                       // behind the dead slot: never found
    CHECK(evtsys::atsSignalAspectOfEvent(5) == 4, "the stop station's signal: aspect 4 (red)");
    CHECK(evtsys::atsSignalAspectOfEvent(9) == 2, "max(+8, +0xc, +0x10) = 2 (yellow group)");
    CHECK(evtsys::atsSignalAspectOfEvent(12) == 4, "an input of 6 reads as 4");
    CHECK(evtsys::atsSignalAspectOfEvent(7) == 0, "an event without a record: 0 (green group)");
    CHECK(evtsys::atsSignalAspectOfEvent(15) == 0, "the dead slot itself ends the scan");
    CHECK(evtsys::atsSignalAspectOfEvent(20) == 0, "a record behind the dead slot is not found (getTriggerSignal returns at the first +0x14 == 0)");
    A = evtsys::AtsSigState{};
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
