// teitsu_start_time_test.cpp - the time challenge's base time is GetStartTime(stationStatus + 8) (getDispData(0) 0x1d9c54, Ghidra: `GetStartTime(*(int *)(getStationStatus() + 8)) + ttdtbl[3]`).
// stationStatus + 8 is the ACTIVE station's schedule row; it steps at every station pass (trStThroughMainStation) as well as at a leg start, so after a pass the base is the passed row's
// time (GetStartTime 0x2135d4: arrival h:m:s + the row's +8 word for every row but the first). The port indexed the STOP list by the stop count: Tokaido 45 (Kyoto -> Takatsuki, four passes)
// showed the designated time 10:03:12 where the original shows 10:08:46 (coverage census 2026-11-12, fz10: 334 s = the rows between Kyoto and the last pass).
#include <cstdio>

#include "gamelogic/game_loop.h"
#include "graphics/hud_teitsu.h"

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
    GameState st;
    st.runStopDepart = {36192, 36600};            // the stop list: Kyoto, Takatsuki
    st.stationIndex = 0;                          // one stop served
    st.scheduledTime = 36595;
    // the rows of the diagram: stop, pass, pass, pass, pass, stop (Tokaido 45 shape); GetStartTime per row
    st.runStationSeqStart = {36192, 36320, 36395, 36460, 36526, 36600};
    st.activeStation = 0;
    CHECK(hudsp::ttStartTime(st) == 36192, "leg start: the active row is the served stop's: its start time");
    st.activeStation = 4;                         // four passes
    CHECK(hudsp::ttStartTime(st) == 36526, "after four passes: the passed row's start time (the stop index still says Kyoto)");
    CHECK(st.getStartTimeActive(7) == 36526, "getStartTimeActive reads the active row");
    st.activeStation = 9;
    CHECK(st.getStartTimeActive(7) == 7, "an active row outside the table: the fallback");
    st.runStationSeqStart.clear();
    st.activeStation = 3;
    CHECK(hudsp::ttStartTime(st) == 36192, "no row times (the Yamanote copies): the stop-indexed value as before");
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
