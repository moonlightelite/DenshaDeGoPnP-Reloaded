// continue_series_test.cpp - the Continue after a Game Over on Chuo diagram 13 (Tokyo - Kanda ...), pinned to the series of the ORIGINAL
// (tools/lane/orig_clock_gojn.sh, RPi5 lane, run gojn_c13a, 2026-11-11: a NATURAL Game Over in the Start intro of the second leg, judged flag down).
//
// The original's poll (secs = gameStatus+0x314, sched = +0x318, sSave = SaveStartNowTime, stn / st24 / st28 = stationStat+8 / +0x24 / +0x28, life / score / w08 / w0c /
// retr / w14 = the score block 0x6d3300 .. 0x6d3314):
//   Kanda served (stop judged)   secs 52186 (6 s after the schedule 52180), stn 0, st24 0, st28 1 (the 0xb8 wide-view tag), life 15, score 290, w08 1, w0c 5, retr 0, w14 2
//   walk end, changeStation(0, 1) mmm 0:  stn 1, st24 0 -> 1 (initMapFunc), st28 0 (trStInitMainStation), _RunRoutePos 2233 / 146.019
//   leg 1 Start (normal)         secs 52236 = 52186 + 50 (InitTimeCtl(1): the row's adjust 50, threshold 0), sched 52340; mapstart_DoorClose: sSave 52236, secs 52198 (dwell 38)
//   Game Over (life 0, mmm 6 -> 8 -> 4), Yes:   mmm 0: secs 52180 (InitTimeCtl(-1)), life 90, score 290, w08 0, w0c 5, retr 1, w14 2, timeInit 1, st24 1, stn 1
//   leg 1 Start (the Continue)   secs 52230 = 52180 + 50 (TimeInitFlg == 1: the row's scheduled time + its adjust), timeInit 0, tmode 1; mapstart_DoorClose: sSave 52230, secs 52192
// The score block at the Continue: life = the table's start value (90), w08 (the chain count) 0, the retries + 1, the total bonus / max chain / stop grade of the status
// the snapshot holds (the leg start's).
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/event_system.h"
#include "gamelogic/departure.h"
#include "gamelogic/schedule.h"
#include "gamelogic/continue_retry.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)
#define CHECK_EQ(a, b, msg) do { const long la_ = (long)(a), lb_ = (long)(b); if (la_ != lb_) { std::printf("FAIL %s: %ld != %ld (%s:%d)\n", msg, la_, lb_, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

int main() {
    std::memset(static_cast<void*>(&gs), 0, sizeof(gs));
    new (&gs) GameState();
    nativeGameSession() = &gs;
    GameLoop loop(gs);

    const DiagramSchedule* d13 = nullptr;
    for (const DiagramSchedule& d : lineSchedules(-1))
        if (d.diagramId == 13) d13 = &d;
    CHECK(d13 != nullptr, "Chuo diagram 13 is in the schedule table");
    if (!d13 || d13->stops.size() < 3) return 1;
    for (const ScheduleStop& s : d13->stops) {
        gs.runStopTimes.push_back(stopScheduledSeconds(s));
        gs.runStopTimeAdjust.push_back(s.timeAdjust);
        gs.runStopTimeThreshold.push_back(s.timeThreshold);
        gs.runStopDwellSec.push_back(s.dwellSeconds);
    }
    gs.runStationSeqTime = d13->stationSeqTimes;   // the authored rows incl. the pass rows (beginRunFromDiagram): the late reference moves to the next RECORD, a pass row included
    gs.gameMode = GameMode::Driver;
    CHECK_EQ(gs.runStopTimes[0], 52080, "Chuo 13 row 0 (Tokyo) 14:28:00 (original: secs 52080 at the first Start)");
    CHECK_EQ(gs.runStopTimes[1], 52180, "Chuo 13 row 1 (Kanda) 14:29:40 (original: sched 52180)");
    CHECK_EQ(gs.runStopTimeAdjust[1], 50, "Kanda adjust (+0x08) 50 (original: 52186 -> 52236)");
    CHECK_EQ(gs.runStopTimeThreshold[1], 0, "Kanda threshold 0: the late branch of InitTimeCtl is `clock += adjust`");
    CHECK_EQ(gs.runStopDwellSec[1], 38, "Kanda dwell 38 (original: mapstart_DoorClose 52236 -> 52198)");
    CHECK_EQ(gs.runStopTimes[2], 52340, "row 2 14:32:20 (original: sched 52340 after the Kanda leg start)");

    // a normal leg 1 start: the stop judged at 52186
    gs.stationIndex = 1; gs.itineraryIndex = 2; gs.activeStation = 1;
    gs.currentTime = 52186;
    loop.initTimeCtlLegStart();
    CHECK_EQ(gs.currentTime, 52236, "normal leg 1 start: InitTimeCtl(1) = 52186 + 50 (original secs 52236)");
    CHECK_EQ(gs.scheduledTime, 52340, "normal leg 1 start: gs+0x318 = the next record 52340");
    DepartureState dep;
    gs.timeCtlMode = 1;
    mapStartDoorClose(dep, gs, gs.runStopDwellSec[1], gs.gameMode);
    CHECK_EQ(dep.saveStartNowTime, 52236, "normal leg 1: SaveStartNowTime 52236");
    CHECK_EQ(gs.currentTime, 52198, "normal leg 1: rewound by the dwell 38 to 52198 (original)");

    // the Continue (judged flag down: seat row = st24 = 1): the clock is the TimeInitFlg == 1 branch
    gs.currentTime = 52200;               // the Game Over's clock (secs 52200 at mmm 6)
    gs.timeInitFlg = 1;
    gs.stationIndex = 1; gs.itineraryIndex = 2; gs.activeStation = 1;
    loop.initTimeCtlLegStart();
    if (gs.timeInitFlg == 1) { loop.initTimeCtlSeat(); gs.timeInitFlg = 0; }   // the Start entry's sequence (main.cpp)
    CHECK_EQ(gs.currentTime, 52230, "Continue: clock = row 1's time 52180 + its adjust 50 (original secs 52230)");
    CHECK_EQ(gs.timecnt, 0, "Continue: timecnt 0");
    CHECK_EQ(gs.timeCtlMode, 1, "Continue: TimeCtlMode 1 (frozen through the intro)");
    CHECK_EQ(gs.scheduledTime, 52340, "Continue: gs+0x318 = 52340 (original sched 52340)");
    gs.timeCtlMode = 1;
    mapStartDoorClose(dep, gs, gs.runStopDwellSec[1], gs.gameMode);
    CHECK_EQ(dep.saveStartNowTime, 52230, "Continue: SaveStartNowTime 52230 (original sSave 52230)");
    CHECK_EQ(gs.currentTime, 52192, "Continue: rewound by the dwell 38 to 52192 (original secs 52192)");

    // The same Continue in LEG 2 (original run gojn_c13c, 2026-11-11: life poked to 0 at runDist 401 of the third leg, judged flag down, Yes): row 2's time 52340 + its adjust 40 = 52380 at the
    // Start (frozen, timeInit 1 -> 0), mapstart_DoorClose: sSave 52380, secs 52358 (dwell 22), sched 52455 (the next record); the score block 480 -> 470 (the leg start's), life 0 -> 90, w08 1 -> 0, retr 0 -> 1.
    {
        gs.stationIndex = 2; gs.itineraryIndex = 3; gs.activeStation = 2;
        gs.currentTime = 52421;               // the Game Over's clock (secs 52421)
        gs.timeInitFlg = 1;
        loop.initTimeCtlLegStart();
        if (gs.timeInitFlg == 1) { loop.initTimeCtlSeat(); gs.timeInitFlg = 0; }
        CHECK_EQ(gs.runStopTimes[2], 52340, "Chuo 13 row 2 14:32:20");
        CHECK_EQ(gs.runStopTimeAdjust[2], 40, "row 2 adjust 40");
        CHECK_EQ(gs.runStopDwellSec[2], 22, "row 2 dwell 22");
        CHECK_EQ(gs.currentTime, 52380, "leg 2 Continue: clock 52380 (original secs 52380 at mmm 1)");
        CHECK_EQ(gs.scheduledTime, 52455, "leg 2 Continue: gs+0x318 = 52455 (original sched 52455)");
        gs.timeCtlMode = 1;
        mapStartDoorClose(dep, gs, gs.runStopDwellSec[2], gs.gameMode);
        CHECK_EQ(dep.saveStartNowTime, 52380, "leg 2 Continue: SaveStartNowTime 52380 (original sSave 52380)");
        CHECK_EQ(gs.currentTime, 52358, "leg 2 Continue: rewound by the dwell 22 to 52358 (original secs 52358)");
        ScoreStatus legStart; legStart.life = 90; legStart.totalBonus = 470; legStart.chainCount = 0; legStart.maxChain = 5; legStart.stopGrade = 2;
        int retries = 0, hist[kRetryHistRows][kRetryHistSlots] = {}, slot = 0;
        RetryGsSnap snap;
        retrySnapshot(snap, legStart, retries, hist, slot);
        ScoreStatus live = legStart; live.life = 0; live.totalBonus = 480; live.chainCount = 1;    // the Game Over: 10 points and a chain count later
        retryRestore(snap, live, retries, hist, slot);
        setStartScoreRetry(live, retries, 90);
        CHECK_EQ(live.totalBonus, 470, "leg 2 Continue: the score of the LEG START (470), not the Game Over's (480) - original poll 1937.128 -> 1937.462");
        CHECK_EQ(live.life, 90, "leg 2 Continue: life 90");
        CHECK_EQ(live.chainCount, 0, "leg 2 Continue: w08 0");
        CHECK_EQ(retries, 1, "leg 2 Continue: retr 1");
    }

    // the registers of the Continue (initMapFunc stores st24 = stn, trStInitMainStation clears the judged flag)
    gs.wideStopFlag = 1;
    gs.activeStation = 1;
    loop.legStartRegisters();
    CHECK_EQ(gs.contStation, 1, "st24 = 1 at the Continue's leg start (original st24 1)");
    CHECK_EQ(gs.wideStopFlag, 0, "st28 = 0 at the Continue's leg start (original st28 0)");
    CHECK_EQ(loop.continueSeatRow(), 1, "a second Game Over in the resumed leg seats row 1 again (flag down: st24)");

    // the score block: the status of the leg start comes back, setStartScore(1) refills life
    {
        ScoreStatus legStart; legStart.life = 15; legStart.totalBonus = 290; legStart.chainCount = 1; legStart.maxChain = 5; legStart.stopGrade = 2;
        int retries = 0, hist[kRetryHistRows][kRetryHistSlots] = {}, slot = 0;
        RetryGsSnap snap;
        retrySnapshot(snap, legStart, retries, hist, slot);
        ScoreStatus live = legStart; live.life = 0; live.chainCount = 0;     // the Game Over's life 0 and the chain the intro's penalty cleared (original mmm 6: w08 0)
        retryRestore(snap, live, retries, hist, slot);
        setStartScoreRetry(live, retries, 90);
        CHECK_EQ(live.life, 90, "score block: life 90 (original life 90 at mmm 0)");
        CHECK_EQ(live.totalBonus, 290, "score block: score 290");
        CHECK_EQ(live.chainCount, 0, "score block: w08 0");
        CHECK_EQ(live.maxChain, 5, "score block: w0c 5");
        CHECK_EQ(live.stopGrade, 2, "score block: w14 2");
        CHECK_EQ(retries, 1, "score block: retr 1");
    }
    // the seat row -> itinerary stop index (GameLoop::stopIndexOfSeqRow): the authored rows count pass rows (stationStat+8), the itinerary only the stops; a key repeated in the sequence
    // (the first and the last stop of a loop) is told apart by the row.
    {
        GameState st; st.gameMode = GameMode::Driver;
        GameLoop lp2(st);
        st.runStationSeqKeys = {5, 6, 7, 5};
        st.runStationSeqMode = {1, 0, 1, 1};
        st.runStopKeys = {5, 7, 5};
        CHECK_EQ(lp2.stopIndexOfSeqRow(0), 0, "row 0 = the run's first stop");
        CHECK_EQ(lp2.stopIndexOfSeqRow(1), -1, "a pass row is no stop (a Continue never seats one: the leg start rows are stops)");
        CHECK_EQ(lp2.stopIndexOfSeqRow(2), 1, "row 2 (after one pass row) = stop 1");
        CHECK_EQ(lp2.stopIndexOfSeqRow(3), 2, "row 3 = the loop's last stop (key 5 again) = stop 2, not stop 0");
        CHECK_EQ(lp2.stopIndexOfSeqRow(4), -1, "a row outside the sequence");
        st.wideStopFlag = 1; st.activeStation = 2; st.contStation = 0;
        CHECK_EQ(lp2.continueSeatRow(), 3, "judged flag up: stationStat+8 + 1");
        st.wideStopFlag = 0; st.contStation = 2;
        CHECK_EQ(lp2.continueSeatRow(), 2, "judged flag down: stationStat+0x24");
        nativeGameSession() = &gs;
    }
    // trStSetMainStationEvent 0x20e870 sets the cursors of EVERY list (game, sound, effect, taikou) from the seat station's record, so no list fires the tags behind the seat
    // (Ghidra and Binary Ninja agree; the port moved only the effect list before, the others caught up one tag per frame and the priming scanned back from the run start).
    {
        GameState st; st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        auto tagAt = [](int type, float pos) {
            evtsys::EventTag t;
            std::memset(static_cast<void*>(&t), 0, sizeof t);
            t.type = type; t.pos = pos; t.sectionIndexOrUse = 0; t.eventDispatchClass = -1; t.eventDispatchId = -1;
            return t;
        };
        evtsys::EventTag end;
        std::memset(static_cast<void*>(&end), 0, sizeof end);
        end.sectionIndexOrUse = -1;
        st.evt = EventState{};
        st.evt.groups[0] = {tagAt(0x40, 100.0f), tagAt(0x41, 300.0f), tagAt(0x42, 600.0f), end};          // game: speed signs
        st.evt.groups[1] = {tagAt(0x85, 120.0f), tagAt(0x86, 500.0f), end};                              // sound: rail tap
        st.evt.groups[3] = {tagAt(0xd2, 150.0f), tagAt(0xd3, 450.0f), end};                              // taikou: train triggers
        for (int g : {0, 1, 3}) st.evt.cursor[g] = st.evt.backCursor[g] = 0;
        st.evt.groupCount[0] = 3; st.evt.groupCount[1] = 2; st.evt.groupCount[3] = 2;
        st.evt.monotoneCursor = true;
        st.evt.built = true;
        st.train.runDir = 1.0f; st.stationTrainLen = 227.0f;
        evtsys::skipEffectEventsBehind(&st, 400.0f);
        CHECK_EQ(st.evt.cursor[0], 2, "seat at 400 m: game list head cursor on the 600 m sign (100 / 300 behind)");
        CHECK_EQ(st.evt.backCursor[0], 1, "seat at 400 m: game list tail (173 m) past the 100 m sign only");
        CHECK_EQ(st.evt.cursor[1], 1, "seat at 400 m: sound list head cursor on the 500 m tag");
        CHECK_EQ(st.evt.backCursor[1], 1, "seat at 400 m: sound list tail past the 120 m tag");
        CHECK_EQ(st.evt.cursor[3], 1, "seat at 400 m: taikou list head cursor on the 450 m trigger");
        CHECK_EQ(st.evt.backCursor[3], 1, "seat at 400 m: taikou list tail past the 150 m trigger");
        nativeGameSession() = &gs;
    }
    std::printf(failures == 0 ? "continue_series_test: ok\n" : "continue_series_test: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
