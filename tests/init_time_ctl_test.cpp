// init_time_ctl_test.cpp - InitTimeCtl(1) 0x213630 (Ghidra and Binary Ninja agree): the game clock's step at every leg start.
// The served row's +0x08 word (the scheduled stop time, 50 to 60 s on the Yamanote rows) is added to the clock; with a +0x10 tolerance the arrival
// decides how: early keeps the clock + adjust, late beyond the tolerance gains adjust - tolerance, late within it snaps to arrival + adjust.
// The rule is GameLoop::initTimeCtlLegStart (game_loop.h); this test drives it with the extracted Yamanote 01 rows and beginRunFromDiagram.
#include <cstdio>
#include <cstring>

#include "gamelogic/schedule.h"
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/departure.h"
#include "assets/route_loader.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);       \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

// GameLoop::initTimeCtlLegStart for the stop 1 of a two-row table (the Shinagawa row of diagram 1: arrive 52410, adjust 60, tolerance 10)
static int initTimeCtlLegClock(int clock, int arrive, int adjust, int threshold) {
    GameState st;
    GameLoop loop(st);
    st.runStopTimes = {0, arrive};
    st.runStopTimeAdjust = {0, adjust};
    st.runStopTimeThreshold = {0, threshold};
    st.stationIndex = 1;
    st.currentTime = clock;
    loop.initTimeCtlLegStart();
    return st.currentTime;
}
// the same for the stop st.stationIndex of an assembled run state
static void initTimeCtlLegStart(GameState& st) {
    GameLoop loop(st);
    loop.initTimeCtlLegStart();
}

int main() {
    // the four branches (arrive 52410 = 14:33:30, adjust 60, tolerance 10: the Shinagawa row of diagram 1)
    CHECK(initTimeCtlLegClock(52400, 52410, 60, 10) == 52460, "early: clock + adjust");
    CHECK(initTimeCtlLegClock(52410, 52410, 60, 10) == 52470, "on time: arrival + adjust");
    CHECK(initTimeCtlLegClock(52415, 52410, 60, 10) == 52470, "late within the tolerance: arrival + adjust");
    CHECK(initTimeCtlLegClock(52420, 52410, 60, 10) == 52470, "late by exactly the tolerance: arrival + adjust");
    CHECK(initTimeCtlLegClock(52421, 52410, 60, 10) == 52471, "late beyond the tolerance: clock + adjust - tolerance");
    CHECK(initTimeCtlLegClock(52440, 52410, 60, 0) == 52500, "no tolerance (+0x10 = 0): clock + adjust");
    CHECK(initTimeCtlLegClock(52400, 52410, 60, 0) == 52460, "no tolerance, early: clock + adjust");

    // diagram 1 of the authored Yamanote schedules: rows 1 and 2 against the extracted table (Shinagawa 14:33:30 +60 tol 10, Tamachi 14:37:00 +50)
    const DiagramSchedule* d1 = nullptr;
    for (const DiagramSchedule& d : yamanoteSchedules())
        if (d.diagramId == 1) d1 = &d;
    CHECK(d1 != nullptr, "diagram 1 exists");
    if (d1 && d1->stops.size() > 2) {
        CHECK(d1->stops[1].timeAdjust == 60 && d1->stops[1].timeThreshold == 10, "stop 1: adjust 60, tolerance 10");
        CHECK(d1->stops[2].timeAdjust == 50 && d1->stops[2].timeThreshold == 10, "stop 2: adjust 50, tolerance 10");
        CHECK(d1->stops[0].timeAdjust == 0, "stop 0: adjust 0");

        GameState st;
        for (const ScheduleStop& s : d1->stops) {
            st.runStopTimes.push_back(stopScheduledSeconds(s));
            st.runStopTimeAdjust.push_back(s.timeAdjust);
            st.runStopTimeThreshold.push_back(s.timeThreshold);
        }
        // the first leg is seeded elsewhere (beginRunFromDiagram): stationIndex 0 leaves the clock alone
        st.stationIndex = 0;
        st.currentTime = 52260;
        initTimeCtlLegStart(st);
        CHECK(st.currentTime == 52260, "first leg: untouched");
        // arrival at Shinagawa 4 s late: the clock snaps to the scheduled departure 14:34:30
        st.stationIndex = 1;
        st.currentTime = st.runStopTimes[1] + 4;
        st.timecnt = 17;
        initTimeCtlLegStart(st);
        CHECK(st.currentTime == st.runStopTimes[1] + 60, "Shinagawa, 4 s late: clock = arrival + 60");
        CHECK(st.timecnt == 0, "timecnt cleared");
        // arrival at Tamachi 30 s early: the early arrival is kept
        st.stationIndex = 2;
        st.currentTime = st.runStopTimes[2] - 30;
        initTimeCtlLegStart(st);
        CHECK(st.currentTime == st.runStopTimes[2] - 30 + 50, "Tamachi, 30 s early: clock + 50");
        // out of range stays untouched
        st.stationIndex = 99;
        st.currentTime = 123;
        initTimeCtlLegStart(st);
        CHECK(st.currentTime == 123, "station index past the table: untouched");

        // beginRunFromDiagram fills the per-stop vectors (only when the synthetic station positions make an itinerary)
        float pos[32];
        for (int i = 0; i < 32; ++i) pos[i] = 1000.0f * static_cast<float>(i);
        GameState run;
        if (beginRunFromDiagram(*d1, pos, 40000.0f, run)) {
            CHECK(run.runStopTimeAdjust.size() == d1->stops.size() && run.runStopTimeThreshold.size() == d1->stops.size(),
                  "beginRunFromDiagram: per-stop adjust and tolerance lists");
            CHECK(run.runStopTimeAdjust[1] == 60 && run.runStopTimeThreshold[1] == 10, "beginRunFromDiagram: stop 1 values");
            CHECK(run.currentTime == 14 * 3600 + 31 * 60, "beginRunFromDiagram: first clock 14:31:00");
        }
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
