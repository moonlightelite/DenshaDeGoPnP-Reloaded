// clock_audit_test.cpp - the HUD clock at a station departure, pinned to the ORIGINAL's series (the 2026-11-10 clock audit,
// tools/lane/orig_clock_run.sh, tools/lane/clock_trace_cmp.py).
//
// The original's chain at a leg start, in the order the registers move (Ghidra and Binary Ninja agree on every function):
//   stop judged (eventStopLine)        StopTimeCtl: TimeCtlMode 1, the clock stands at the stop time c  (the HUD still shows c: outDiatime comes 180 frames later)
//   initMapFunc(0) -> InitTimeCtl(1)   clock = c + adjust (the late / early rules), timecnt 0, TimeCtlMode 1, setDiatimeInfo(NEXT stop's time, &clock)
//   startMapFunc case 2 exit           mapstart_DoorClose: inGameSp() (the clock widget slides in), SaveStartNowTime = clock, clock -= dwell, MoveTimeCtl
//   startMapFunc case 3                the clock runs up to SaveStartNowTime, then mode 4 (the departure)
// so the widget (hidden from the walk's outGameSp until mapstart_DoorClose) first shows save - dwell, and the first visible value is never below the last one
// the HUD showed at the stop on any Yamanote 01 row.
//
// Measured series of the original (RPi5 lane):
//   Osaki   (departure 1, clk1 poll.log):  Start entry clk 52260 tcnt 0 tmode 1 (frozen through the intro; HUD widget state 4, fade 0) -> mapstart_DoorClose at sMode 3:
//           clk 52240 tcnt 1 tmode 0 sSave 52260, widget state 2 fade 8 in the SAME frame -> departure (sMode 4) at clk 52260.
//   Shinagawa (stopsta4, 2026-10-20): stop 52437 (27 s late) -> InitTimeCtl(1) 52487 -> mapstart_DoorClose 52463 (save 52487, dwell 24) -> departure at 52487.
//   goj (the judged continue, 2026-11-03 capture): the resumed Shinagawa platform reads 14:34:11 = 52410 + 60 - 24 + 5 s (TimeInitFlg == 1 branch).
//   goj2 (a NATURAL Game Over in the second leg's Start intro, no poke; tools/lane/orig_clock_goj2.sh, 2026-11-11): stationStat+8 (0x6ec144, "stn") 0 -> 1 at the first walk's
//           end (mmm 4), +0x28 (0x6ec164, the judged flag) raised by the approach of Shinagawa (runDist 1827.0, 227 m before the stop mark of leg 0) and back to 0 at
//           the next leg's mainMapMode 0, +0x24 (0x6ec160, ContinueStation) 0 -> 1 at that leg's Start entry (initMapFunc 0x1e76c0). The Game Over (secs 52454, flag
//           down) -> Yes: mmm 6 -> 8 -> 4 secs = 52410 (InitTimeCtl(-1), TimeInitFlg 1), mmm 0 -> 1 secs = 52470 (the seat row's time + its +0x08 word 60), tcnt 0,
//           TimeCtlMode 1, SaveStartNowTime 52470, sched 52620, st24 = 1 (the Shinagawa platform = the leg's start, NOT the first stop by a counter), then
//           mapstart_DoorClose: secs 52446 (dwell 24), TimeCtlMode 0, the widget slides in the same frame; the clock counts 52447 ... 52470 and the train departs.
#include <cstdio>
#include <cstring>
#include <utility>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/event_system.h"
#include "gamelogic/departure.h"
#include "gamelogic/schedule.h"
#include "graphics/hud_gamesp.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)
#define CHECK_EQ(a, b, msg) do { const long la_ = (long)(a), lb_ = (long)(b); if (la_ != lb_) { std::printf("FAIL %s: %ld != %ld (%s:%d)\n", msg, la_, lb_, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

// A Yamanote 01 run state: the stop rows of the extracted table (what the host assembles in startDiagramRun).
static void yamanoteRun(GameState& st) {
    const DiagramSchedule* d1 = nullptr;
    for (const DiagramSchedule& d : yamanoteSchedules())
        if (d.diagramId == 1) d1 = &d;
    st.runStopTimes.clear(); st.runStopTimeAdjust.clear(); st.runStopTimeThreshold.clear(); st.runStopDwellSec.clear();
    if (!d1) return;
    for (const ScheduleStop& s : d1->stops) {
        st.runStopTimes.push_back(stopScheduledSeconds(s));
        st.runStopTimeAdjust.push_back(s.timeAdjust);
        st.runStopTimeThreshold.push_back(s.timeThreshold);
        st.runStopDwellSec.push_back(s.dwellSeconds);
    }
}

// One leg start of the port as the host runs it: InitTimeCtl(1) at the Start entry, then mapstart_DoorClose at the Announce exit. Returns the clock after the rewind.
struct LegClock { int start; int save; int rewound; };
static LegClock legStart(GameState& st, GameLoop& loop, DepartureState& dep, int stop, int clockAtStop) {
    st.stationIndex = stop;
    st.itineraryIndex = stop + 1;
    st.currentTime = clockAtStop;
    st.timeCtlMode = 1;                       // StopTimeCtl at the judgement
    loop.initTimeCtlLegStart();               // InitTimeCtl(1)
    st.timeCtlMode = 1;                       // the Start entry's TimeCtlMode = 1 (frozen intro)
    LegClock r{};
    r.start = st.currentTime;
    mapStartDoorClose(dep, st, st.runStopDwellSec[static_cast<size_t>(stop)], st.gameMode);
    r.save = dep.saveStartNowTime;
    r.rewound = st.currentTime;
    return r;
}

int main() {
    std::memset(static_cast<void*>(&gs), 0, sizeof(gs));
    new (&gs) GameState();
    nativeGameSession() = &gs;
    GameLoop loop(gs);
    yamanoteRun(gs);
    CHECK(gs.runStopTimes.size() == 30, "Yamanote 01: 30 stop rows");
    if (gs.runStopTimes.size() < 3) return 1;
    gs.gameMode = GameMode::Driver;
    DepartureState dep;

    // --- departure 1, Osaki: the first leg's clock is seeded by the run start (52260 = row 0's time, adjust 0); mapstart_DoorClose: save 52260, clock 52240, MoveTimeCtl
    gs.stationIndex = 0;
    gs.currentTime = 52260; gs.timeCtlMode = 1;
    mapStartDoorClose(dep, gs, gs.runStopDwellSec[0], gs.gameMode);
    CHECK_EQ(dep.saveStartNowTime, 52260, "Osaki: SaveStartNowTime = 52260 (original clk1: sSave 52260)");
    CHECK_EQ(gs.currentTime, 52240, "Osaki: the clock is rewound by the dwell 20 to 52240 (original: secs 52240 at sMode 3)");
    CHECK_EQ(gs.timeCtlMode, 0, "Osaki: MoveTimeCtl releases the clock");

    // --- the Announce wait does not move the clock (shim audit 2026-11-13, local/research/shim_audit_2026-11-13.md section 3.2): the intro runs with TimeCtlMode 1 (the clock frozen at the leg-start value) and
    //     mapstart_DoorClose rewinds by the dwell whenever the Announce exits. Four unpatched holds of the original (Chuo 13, legs 1 - 4) and the patched one show the same phases whatever the panel / playlist
    //     length (828 / 539 / 570 / 539 panel rows; secs 52080 -> 52061 at the exit, -19 s dwell). The port's rewind must not read the Announce counter either.
    {
        int rewound[2] = {0, 0};
        const int cnts[2] = {0x3d, 1400};
        for (int k = 0; k < 2; ++k) {
            GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
            GameLoop lp(st);
            DepartureState d;
            d.cnt = cnts[k];
            d.morimoriWait = 60 + cnts[k];
            rewound[k] = legStart(st, lp, d, 1, 52412).rewound;
        }
        CHECK_EQ(rewound[0], rewound[1], "the dwell rewind does not depend on the length of the Announce wait");
    }
    // --- departure 2, Shinagawa, the late branch the original measured (stopsta4): 52437 -> 52487 -> 52463, departure at 52487
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        GameLoop lp(st);
        DepartureState d;
        const LegClock c = legStart(st, lp, d, 1, 52437);
        CHECK_EQ(c.start, 52487, "Shinagawa 27 s late: InitTimeCtl(1) = clock + adjust 60 - threshold 10 = 52487 (original stopsta4)");
        CHECK_EQ(c.save, 52487, "Shinagawa: SaveStartNowTime = 52487");
        CHECK_EQ(c.rewound, 52463, "Shinagawa: the clock is rewound by the dwell 24 to 52463 (original stopsta4)");
    }
    // --- departure 2, Shinagawa, the on-time branch (late within the tolerance) the original measured in the 2026-11-10 run (clk1 poll.log): the stop judged at
    //     52412 (2 s late), InitTimeCtl(1) -> 52470 = 52410 + 60 with gs+0x318 -> 52620 (Tamachi), TimeCtlMode 1; the rewind -> 52446, departure at 52470.
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        GameLoop lp(st);
        DepartureState d;
        const LegClock c = legStart(st, lp, d, 1, 52412);
        CHECK_EQ(c.start, 52470, "Shinagawa 2 s late: InitTimeCtl(1) = scheduled 52410 + adjust 60 = 52470 (original clk1: secs 52470 at the leg start)");
        CHECK_EQ(st.scheduledTime, 52620, "Shinagawa: gs+0x318 moves to Tamachi 52620 at the leg start (original: sched 52620)");
        CHECK_EQ(c.save, 52470, "Shinagawa: SaveStartNowTime = 52470");
        CHECK_EQ(c.rewound, 52446, "Shinagawa: the clock is rewound by the dwell 24 to 52446");
    }

    // --- every Yamanote 01 stop row, early / on time / late: the first value the widget shows (save - dwell) is above the last value it showed at the stop
    //     (the original never steps the visible clock back at a departure on this diagram: net = adjust - dwell (- threshold or lateness) is 14 .. 41 s)
    {
        int minNet = 1 << 30;
        for (int stop = 1; stop < 29; ++stop) {
            const int sched = gs.runStopTimes[static_cast<size_t>(stop)];
            for (int off : {-60, -30, -1, 0, 4, 10, 11, 30, 90}) {
                GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
                GameLoop lp(st);
                DepartureState d;
                const int c0 = sched + off;
                const LegClock c = legStart(st, lp, d, stop, c0);
                const int net = c.rewound - c0;
                if (net < minNet) minNet = net;
                CHECK(net > 0, "Yamanote 01: the first visible clock of a leg is above the clock shown at the stop");
                CHECK(c.rewound == c.save - st.runStopDwellSec[static_cast<size_t>(stop)], "the rewind is exactly the served row's dwell (applied once)");
            }
        }
        CHECK(minNet >= 14, "Yamanote 01: the smallest visible gain at a departure is 14 s (row 20, late by the threshold)");
    }

    // --- the continue (endMapFunc case 2: InitTimeFlg(1); InitTimeCtl(-1) -> the TimeInitFlg == 1 branch): clock = seat row time + adjust, frozen, then the dwell rewind.
    //     The original's clk1 run (2026-11-10) went through exactly this by accident: GAME OVER at secs 52461 (mmm 6, TimeCtlMode 1), Yes -> mmm 8 -> mmm 1 with
    //     secs 52470 = 52410 + 60, tcnt 0, TimeCtlMode 1, sched 52620 (poll.log); then the dwell rewind to 52446. The goj capture (2026-11-03): the resumed
    //     Shinagawa platform reads 14:34:11 = 52451 = 52446 + 5 s.
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        GameLoop lp(st);
        DepartureState d;
        st.stationIndex = 1;
        st.currentTime = 52461;                // the clock the game over froze at (the original's clk1 run: GAME OVER at secs 52461 tcnt 27 in the Shinagawa intro): NOT kept
        st.timecnt = 27; st.timeCtlMode = 1;
        lp.initTimeCtlSeat();
        CHECK_EQ(st.currentTime, 52470, "continue: clock = 52410 + 60 (the seat row's time + its adjust), not the game-over clock 52461 (original clk1: secs 52470)");
        CHECK_EQ(st.timecnt, 0, "continue: timecnt 0");
        CHECK_EQ(st.timeCtlMode, 1, "continue: TimeCtlMode 1 (frozen intro)");
        mapStartDoorClose(d, st, st.runStopDwellSec[1], st.gameMode);
        CHECK_EQ(st.currentTime, 52446, "continue: mapstart_DoorClose rewinds by the dwell 24 to 52446 = 14:34:06 (+5 s = the capture's 14:34:11)");
    }

    // --- WHICH station a Continue seats (endMapFunc 0x1e7adc case 2: `judged (0x6ec164) ? changeStation(0, stn + 1) : changeStation(0, 0x6ec160)`; GameLoop::continueSeatRow).
    //     The registers move as the original's do: stn (= activeStation) 0 at the map start, the served row at the walk end; st24 (contStation) = stn at every leg start
    //     (initMapFunc 0x1e76c0); the judged flag (wideStopFlag) raised by the 0xb8 wide-view tag on the approach of a stopping station and cleared at every leg start
    //     (trStInitMainStation 0x2107f0). The earlier port seated EVERY Continue after the first stop at stop 1 (a pass-only counter + a latched flag): the clock went
    //     back to the first stop's row, up to 685 s on Yamanote 01 - the owner's "clock resets itself".
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        GameLoop lp(st);
        const DiagramSchedule* d1 = nullptr;
        for (const DiagramSchedule& d : yamanoteSchedules()) if (d.diagramId == 1) d1 = &d;
        st.runStopKeys.clear(); st.runStationSeqKeys.clear(); st.runStationSeqMode.clear();
        for (const ScheduleStop& sp : d1->stops) { st.runStopKeys.push_back(sp.stationKey); st.runStationSeqKeys.push_back(sp.stationKey); st.runStationSeqMode.push_back(1); }
        const int nStops = static_cast<int>(st.runStopKeys.size());
        auto seatClock = [&](int stop) {           // the Continue's clock chain at a seat: InitTimeCtl(1), then mapstart_DoorClose at the Announce exit
            st.stationIndex = stop; st.itineraryIndex = stop + 1;
            st.currentTime = 52454;                 // the clock of the Game Over: never kept
            lp.initTimeCtlSeat();
            const int frozen = st.currentTime;
            DepartureState d;
            mapStartDoorClose(d, st, st.runStopDwellSec[static_cast<size_t>(stop)], st.gameMode);
            return std::make_pair(frozen, st.currentTime);
        };

        // the map start: stn 0, st24 0, flag down: a Game Over in the first leg restarts the diagram (the original's go2)
        st.activeStation = 0; st.wideStopFlag = 1; st.contStation = 99;
        lp.legStartRegisters();
        CHECK(st.wideStopFlag == 0 && st.contStation == 0, "map start: the judged flag is 0, ContinueStation = stn = 0 (original goj2 poll: st24 0, st28 0)");
        CHECK_EQ(lp.continueSeatRow(), 0, "leg 0, flag down: the seat is row 0 (a restart)");
        CHECK_EQ(lp.stopIndexOfSeqRow(lp.continueSeatRow()), 0, "leg 0, flag down: stop 0 = the full restart");

        // the 0xb8 wide-view tag (setWideView 0x1bb084): the next station is a stop and the view is not wide yet -> the flag; the tag is also the camera icon's
        getWideView(0);
        setWideViewSel(0xb8);
        CHECK_EQ(st.wideStopFlag, 1, "the 0xb8 tag on the approach of a stop raises the judged flag (original goj2: st28 1 at runDist 1827.0, 227 m before the stop)");
        CHECK_EQ(lp.continueSeatRow(), 1, "judged in leg 0: the NEXT row (changeStation(0, stn + 1) = Shinagawa; the 2026-11-03 goj capture)");
        CHECK_EQ(lp.stopIndexOfSeqRow(lp.continueSeatRow()), 1, "judged in leg 0: stop 1");
        // the stop is judged (the port steps stationIndex / itineraryIndex at the judgement; the original's stn only at the walk end): the seat does not move
        st.stationIndex = 1; st.itineraryIndex = 2;
        CHECK_EQ(lp.continueSeatRow(), 1, "judged and stopped (walk not over): still the arrival row");

        // the walk's end -> changeStation(0, 1): stn = 1, flag 0; initMapFunc: st24 = 1
        st.activeStation = 1;
        lp.legStartRegisters();
        CHECK(st.wideStopFlag == 0 && st.contStation == 1, "leg 1 start: flag 0, st24 = stn = 1 (original goj2 poll: st24 0 -> 1, st28 back to 0)");

        // goj2's Game Over in the second leg's intro (flag down): seat = st24 = 1; the series is the original's
        CHECK_EQ(lp.stopIndexOfSeqRow(lp.continueSeatRow()), 1, "leg 1, flag down: the seat is Shinagawa (original goj2: st24 = 1)");
        {
            const auto c = seatClock(1);
            CHECK_EQ(c.first, 52470, "goj2: the resumed leg's clock = 52410 + 60, frozen (original: secs 52470, tcnt 0, TimeCtlMode 1)");
            CHECK_EQ(st.timeCtlMode, 0, "goj2: mapstart_DoorClose released the clock");
            CHECK_EQ(c.second, 52446, "goj2: the dwell rewind 24 -> 52446 (original: secs 52446 at the Announce exit)");
        }

        // legs >= 2 (decompile + registers; no capture): the seat is the stop the CURRENT leg left, not the first stop
        for (int leg = 2; leg < nStops - 1; ++leg) {
            st.activeStation = leg;
            lp.legStartRegisters();
            const int row = lp.continueSeatRow();
            CHECK_EQ(row, leg, "leg k, flag down: the seat row is the row the leg started from");
            CHECK_EQ(lp.stopIndexOfSeqRow(row), leg, "leg k, flag down: stop k (the earlier port: stop 1 for every k)");
            const auto c = seatClock(leg);
            CHECK_EQ(c.first, st.runStopTimes[static_cast<size_t>(leg)] + st.runStopTimeAdjust[static_cast<size_t>(leg)], "leg k: the clock is row k's time + its adjust");
            CHECK(c.first > 52470, "leg k >= 2: the seat clock is later than the first stop's row (no 685 s step back to Shinagawa)");
            CHECK_EQ(c.second, c.first - st.runStopDwellSec[static_cast<size_t>(leg)], "leg k: the dwell rewind of the seat row");
            // the flag up (the approach of the next stop): the NEXT row
            getWideView(0);
            setWideViewSel(0xb8);
            CHECK_EQ(st.wideStopFlag, 1, "leg k: the 0xb8 tag raises the flag");
            CHECK_EQ(lp.stopIndexOfSeqRow(lp.continueSeatRow()), leg + 1, "leg k, flag up: stop k + 1 (changeStation(0, stn + 1))");
            st.wideStopFlag = 0;
        }
        nativeGameSession() = &gs;
    }

    // --- pass rows (the stn register counts every authored row, the stop index only the stops): rows {A stop, B stop, C pass, D stop, E stop}
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        GameLoop lp(st);
        st.runStationSeqKeys = {10, 11, 12, 13, 14};
        st.runStationSeqMode = {1, 1, 0, 1, 1};
        st.runStopKeys = {10, 11, 13, 14};
        st.activeStation = 1; lp.legStartRegisters();          // the leg B -> D, with the pass C on the way
        getWideView(0);
        setWideViewSel(0xb8);
        CHECK_EQ(st.wideStopFlag, 0, "the 0xb8 tag before a PASS row does not raise the flag (getStationStop(next) != 1)");
        CHECK_EQ(lp.stopIndexOfSeqRow(lp.continueSeatRow()), 1, "before the pass: the seat is B (stop 1)");
        st.activeStation = 2;                                   // trStThroughMainStation: stn + 1 at the pass; st24 stays the leg's start
        CHECK_EQ(st.contStation, 1, "the pass leaves ContinueStation at the leg's start row");
        CHECK_EQ(lp.stopIndexOfSeqRow(lp.continueSeatRow()), 1, "after the pass, flag down: still B (stop 1), not C");
        getWideView(0);
        setWideViewSel(0xb8);
        CHECK_EQ(st.wideStopFlag, 1, "the 0xb8 tag before the stop D raises the flag");
        CHECK_EQ(lp.continueSeatRow(), 3, "flag up after the pass: row stn + 1 = D");
        CHECK_EQ(lp.stopIndexOfSeqRow(3), 2, "row D is the third STOP (stop index 2, not row index 3)");
        CHECK_EQ(lp.stopIndexOfSeqRow(2), -1, "a pass row is not a seat");
        CHECK_EQ(lp.stopIndexOfSeqRow(9), -1, "a row outside the sequence is not a seat");
        nativeGameSession() = &gs;
    }

    // --- a loop's last stop repeats the first key: the seat is named by its row, not by the key
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        GameLoop lp(st);
        st.runStationSeqKeys = {5, 6, 7, 5};
        st.runStationSeqMode = {1, 1, 1, 1};
        st.runStopKeys = {5, 6, 7, 5};
        CHECK_EQ(lp.stopIndexOfSeqRow(3), 3, "the last row (key 5 again) is stop 3, not stop 0");
        CHECK_EQ(lp.stopIndexOfSeqRow(0), 0, "the first row is stop 0");
        nativeGameSession() = &gs;
    }

    // --- the tail cursor never fires an effect-group handler (eventEffectTypeFunc 0x595d80: every record's +8 word is 0, so checkEventFunc_sub 0x1bb128's back scan only
    //     advances). The port ran setWideView a second time one train length behind the head: the stale 0xb8 raised the judged flag again at the next leg's re-seat
    //     (the Windows trace: st28 0 -> 1 in the first frame of leg 1) and a Continue in that leg's intro seated the NEXT stop (the original's goj2 poll: st28 = 0 throughout).
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        GameLoop lp(st);
        st.runStationSeqKeys = {1, 2, 3}; st.runStationSeqMode = {1, 1, 1}; st.runStopKeys = {1, 2, 3};
        evtsys::EventTag b8, b9, end;
        std::memset(static_cast<void*>(&b8), 0, sizeof b8); std::memset(static_cast<void*>(&b9), 0, sizeof b9); std::memset(static_cast<void*>(&end), 0, sizeof end);
        b8.type = 0xb8; b8.pos = 100.0f; b8.sectionIndexOrUse = 0; b8.eventDispatchClass = 2; b8.eventDispatchId = 5;   // the 227 m approach tag
        b9.type = 0xb9; b9.pos = 330.0f; b9.sectionIndexOrUse = 0; b9.eventDispatchClass = 2; b9.eventDispatchId = 6;   // the end tag
        end.sectionIndexOrUse = -1;
        st.evt = EventState{};
        st.evt.groups[2] = {b8, b9, end};
        st.evt.groupCount[2] = 2;
        st.evt.cursor[2] = st.evt.backCursor[2] = 0;
        st.evt.monotoneCursor = true;
        st.evt.built = true;
        st.train.runDir = 1.0f; st.nowSection = 0; st.stationTrainLen = 227.0f;
        st.activeStation = 0;
        getWideView(0);
        st.runPos = 120.0f;                                   // the head passes the 0xb8: the flag goes up (the tail is 227 m behind: nothing)
        evtsys::checkEventFunc(2);
        CHECK_EQ(st.wideStopFlag, 1, "the head cursor fires the 0xb8 tag: judged flag up");
        lp.legStartRegisters();                               // the next leg's start (the walk's re-seat): the flag is cleared
        st.runPos = 567.0f;                                   // the head passes the 0xb9, the tail (340 m) passes the 0xb8
        evtsys::checkEventFunc(2);
        CHECK_EQ(st.wideStopFlag, 0, "the tail cursor does not run setWideView again: the judged flag stays 0 through the new leg (original goj2: st28 0)");
        CHECK_EQ(getWideView(-1), 0, "the 0xb9 of the head turned the wide view off");

        // the Continue's seat (changeStation(0, N): trStSetMainStationEvent sets the cursors from the seat's table): the tags behind the seat do not fire in the new leg.
        // The list is rebuilt at the run start (cursors on tag 0) and the cab teleports to the seat at 400 m, between the b9 (330) and the next b8 (500).
        evtsys::EventTag b8b = b8;
        b8b.pos = 500.0f;
        st.evt = EventState{};
        st.evt.groups[2] = {b8, b9, b8b, end};
        st.evt.groupCount[2] = 3;
        st.evt.cursor[2] = st.evt.backCursor[2] = 0;
        st.evt.monotoneCursor = true;
        st.evt.built = true;
        getWideView(0);
        st.wideStopFlag = 0;
        evtsys::skipEffectEventsBehind(&st, 400.0f);
        CHECK_EQ(st.evt.cursor[2], 2, "seat at 400 m: the head cursor is on the next 0xb8 (500 m), the 0xb8 / 0xb9 behind it never fire");
        CHECK_EQ(st.evt.backCursor[2], 1, "seat at 400 m: the tail (173 m) has passed the first 0xb8 only");
        st.runPos = 400.0f;
        for (int i = 0; i < 4; ++i) evtsys::checkEventFunc(2);
        CHECK_EQ(st.wideStopFlag, 0, "the continued leg starts with the judged flag down (original goj2: st28 0 through the leg)");
        st.runPos = 520.0f;
        for (int i = 0; i < 4; ++i) evtsys::checkEventFunc(2);
        CHECK_EQ(st.wideStopFlag, 1, "the approach after the seat raises it again (the 0xb8 at 500 m)");
        st.evt = EventState{};
        nativeGameSession() = &gs;
    }

    // --- the tail cursor of the SOUND group never fires a handler either (eventSoundTypeFunc 0x595be0 +8 words are all 0): the branch point 0x82 (setBranchPoint 0x1bbced:
    //     gamese_lowerneeds+0x1c, the _addviewcant re-seed of the cab's second oscillator) is set by the head pass only. The port fired it on the tail pass: with the station
    //     train length at 1101004800 (setGameData's bits-as-int) the tail never ran in a leg 1, and with it zeroed (clearCameraLib) the tail stood on the head in every leg >= 2,
    //     so the first frame of a leg 2 set the flag of the branch point 2054 m behind (Yamanote 01: osc2 bobbing the camera 0.145 m for 1 800 ticks, the original's g1c is 1
    //     only at the real branch point). A reversed event frame (stage direction 0) counts travelled metres: its tail is len BEHIND the head, not ahead.
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        evtsys::EventTag br, end;
        std::memset(static_cast<void*>(&br), 0, sizeof br); std::memset(static_cast<void*>(&end), 0, sizeof end);
        br.type = 0x82; br.pos = 100.0f; br.sectionIndexOrUse = 0; br.eventDispatchClass = 1; br.eventDispatchId = 1;   // selectorToId(1, 0x82) = 1
        end.sectionIndexOrUse = -1;
        const auto arm = [&](bool rev, float dir) {
            st.evt = EventState{};
            st.evt.groups[1] = {br, end};
            st.evt.groupCount[1] = 1;
            st.evt.cursor[1] = st.evt.backCursor[1] = 0;
            st.evt.monotoneCursor = true;
            st.evt.posReversed = rev;
            st.evt.built = true;
            st.train.runDir = dir; st.nowSection = 0;
            gameseNeeds().clearCur();
        };
        arm(false, 1.0f); st.stationTrainLen = 220.0f;
        st.runPos = 120.0f;
        evtsys::checkEventFunc(1);
        CHECK_EQ(gameseNeeds().i(ln::kBranch), 1, "the head pass fires setBranchPoint");
        gameseNeeds().i(ln::kBranch) = 0;
        st.runPos = 400.0f;                                   // the tail (180 m) passes the tag
        evtsys::checkEventFunc(1);
        CHECK_EQ(gameseNeeds().i(ln::kBranch), 0, "the tail pass does not fire setBranchPoint again (+8 word 0)");
        CHECK_EQ(st.evt.backCursor[1], 1, "the tail cursor advanced past the tag");
        arm(false, 1.0f); st.stationTrainLen = 0.0f;          // a leg >= 2 of the old port: tail == head; the cursor was never advanced by the tail in leg 1
        st.runPos = 2054.0f;
        st.evt.cursor[1] = 1;                                 // the head has passed it long ago
        evtsys::checkEventFunc(1);
        CHECK_EQ(gameseNeeds().i(ln::kBranch), 0, "a tail standing on the head fires nothing at a leg start");
        // reverse run (reversed event frame): the tail is `len` behind: at runPos 0 nothing is reached, whatever the length
        arm(true, -1.0f); st.stationTrainLen = 220.0f;
        st.runPos = 0.0f;
        evtsys::checkEventFunc(1);
        CHECK_EQ(gameseNeeds().i(ln::kBranch), 0, "reverse run: nothing fires at the run start (the tail was 220 m AHEAD of the head: every tag fired in the intro)");
        CHECK_EQ(st.evt.backCursor[1], 0, "reverse run: the tail cursor stays at the first tag at the run start");
        st.runPos = 120.0f;
        evtsys::checkEventFunc(1);
        CHECK_EQ(gameseNeeds().i(ln::kBranch), 1, "reverse run: the head pass fires the tag at 100 m");
        st.evt = EventState{};
        nativeGameSession() = &gs;
    }

    // --- the leg-start sweeps of initMapStationStop 0x1e75c0 (Ghidra): judgeGameManner(-1) clears the long-stay / rough-control / re-access / open-door-run counters at the start of EVERY leg
    //     (the port kept the one speed-0 Run frame of the stop that judged the previous leg: the 1800th-frame -20 of a leg >= 2 came one tick early on Tokaido 44 / Yamanote 02 / 06),
    //     and setEventFuncTblPos 0x1bb72c (the 8 lookahead scanners) does NOT run initSignal / initCommonSpeedLim (initEventFunc 0x1bb711, the map-load family): the ATS words of the
    //     leg before stay (Tokaido 44 timeline: atschk 1 through the leg change).
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        GameLoop lp(st);
        st.manner.longStayFrm = 1; st.manner.roughCnt = 3; st.manner.reaccessFlg = 1; st.openDoorRunTriggered = true;
        lp.legStartRegisters();
        CHECK_EQ(st.manner.longStayFrm, 0, "a leg start clears the long-stay frame counter (judgeGameManner(-1))");
        CHECK_EQ(st.manner.roughCnt, 0, "a leg start clears the rough-control counter");
        CHECK_EQ(st.manner.reaccessFlg, 0, "a leg start clears the re-access latch");
        CHECK(!st.openDoorRunTriggered, "a leg start clears the open-door-run latch (once per leg, not per run)");
        st.evt = EventState{};
        st.evt.built = true; st.evFrameOn = true;
        st.atsChk = 1; st.sigChk = 0;
        evtsys::legStartPrime(&st);
        CHECK_EQ(st.atsChk, 1, "the leg-start priming does not run initSignal: atsChk keeps the leg before's value");
        st.evt = EventState{};
        nativeGameSession() = &gs;
    }

    // --- the "Arr." row (setDiatimeInfo(next stop's time, &clock) in InitTimeCtl(1)) is re-seeded at the Start-mode entry, not at the departure.
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        GameLoop lp(st);
        nativeGameSession() = &st;
        // the widget was seeded at the leg's start with the served stop's value (hudInitGameSp / the Start entry of the previous leg) and the walk of the stop at
        // Shinagawa keeps it: even if gs+0x318 had moved already, the walk (mainMapMode ShortReplay, the widget still up) must NOT re-seed the Arr row.
        hudsp::setDiatimeInfoHud(52410, &hudsp::hudFeed().diaNow);
        st.stationIndex = 1; st.itineraryIndex = 1;
        st.scheduledTime = 52620;
        st.mainMapMode = MainMapMode::ShortReplay;
        hudsp::hudFeedUpdate(st);
        CHECK_EQ(hudsp::diah().sched, 52410, "walk: the Arr row keeps the served stop (14:33:30), no re-seed while the widget is up");
        st.scheduledTime = st.runStopTimes[1];
        // the leg start: InitTimeCtl(1) moves gs+0x318 to the next row; the Start mode re-seeds the widget at once (the slide-in then shows it)
        st.currentTime = 52437;
        st.itineraryIndex = 2;                 // the next stop (the port's itinerary index of the stop after Shinagawa)
        lp.initTimeCtlLegStart();
        st.mainMapMode = MainMapMode::Start;
        st.staStart = 0;
        hudsp::hudFeedUpdate(st);
        CHECK_EQ(st.scheduledTime, 52620, "leg start: gs+0x318 = the next stop (Tamachi 14:37:00)");
        CHECK_EQ(hudsp::diah().sched, 52620, "Start mode: the Arr row is the NEXT stop (original poll: arr = next stop at the slide-in)");
        CHECK(hudsp::diah().dirty == 1, "Start mode: the widget's dirty flag is up (the first __update_drawtime writes the digits)");
        nativeGameSession() = &gs;
    }

    // --- the frame that leaves the Start mode (startMapFunc case 4 returns 1: GameTask runs commonMapFunc's TimeCtl in it): the original's rows read timecnt 1 (sMode 4,
    //     mmm 1) -> 2 (mmm 2, gc 0) at both departures of the clk1 run (secs 52260 / 52470). The port's Start handler returns 0 for that frame; departureFrameTimeCtl is the tick.
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        GameLoop lp(st);
        st.currentTime = 52260; st.timecnt = 1; st.timeCtlMode = 0; st.gameCondition = 0;
        lp.departureFrameTimeCtl();
        CHECK_EQ(st.timecnt, 2, "departure frame: timecnt 1 -> 2 (original clk1: tcnt 2 on the first mainMapMode 2 row)");
        CHECK_EQ(st.currentTime, 52260, "departure frame: no second boundary crossed");
        st.timecnt = 59;
        lp.departureFrameTimeCtl();
        CHECK(st.timecnt == 0 && st.currentTime == 52261, "departure frame: the 60th frame ticks the second");
        st.timecnt = 5; st.timeCtlMode = 1;
        lp.departureFrameTimeCtl();
        CHECK_EQ(st.timecnt, 5, "departure frame: TimeCtlMode 1 still freezes the clock");
    }

    // --- PassNow (InitTimeCtl(0): setDiatimeInfo(PassArv, &PassNow); TimeCtl's expiry re-points the widget at gs+0x318 and the live clock): the widget's two cells
    {
        GameState st; yamanoteRun(st); st.gameMode = GameMode::Driver;
        nativeGameSession() = &st;
        st.mainMapMode = MainMapMode::Run; st.staStart = 4;
        st.currentTime = 52000; st.scheduledTime = 52620;
        st.passNow = 51990; st.passArv = 51960;
        hudsp::hudFeedUpdate(st);
        CHECK_EQ(hudsp::hudFeed().diaSched, 51960, "pass shown: the Arr row is the passed row's time");
        CHECK_EQ(hudsp::hudFeed().diaNow, 51990, "pass shown: the Now row is the clock frozen at the passing moment");
        st.passNow = st.passArv = st.passCnt = 0;
        hudsp::hudFeedUpdate(st);
        CHECK_EQ(hudsp::hudFeed().diaSched, 52620, "after the 300 frames: the Arr row is gs+0x318 again");
        CHECK_EQ(hudsp::hudFeed().diaNow, 52000, "after the 300 frames: the Now row is the live clock again");
        nativeGameSession() = &gs;
    }

    if (failures == 0) std::printf("clock_audit_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
