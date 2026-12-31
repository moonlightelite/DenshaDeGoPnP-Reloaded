// stop_judgement_test.cpp - the station-stop judgement (eventStopLine 0x1be6cc / judgeStopLine 0x1c5fc8) against the original.
//
// The rule (Ghidra and Binary Ninja agree on both functions; eventStopLine is called by trEvCheckEventI 0x1c1fb4 from commonMapFunc,
// after ttTrainGo and moveMap of the same frame, unless GameCondition & 0x1400):
//
//     _RunMove == 0.0 && (GameCondition & 1) && judgeStopLine(DistStop) == 1
//         -> setStopLine, judgeArriveTime, judgeGSensor(-2), stopNoiseSe, StopTimeCtl() unless getGameMode() == 3,
//            GameConditionBk = (GameConditionBk & ~1) | 0x100
//
// judgeStopLine returns 0 for DistStop >= stop_window[tier][0] + 0.01 (judgeTbl 0x425f60 + tier*0x18: 5, 5, 4, 3, 2) and for
// GameCondition & 0x200, and 1 on every other path. _RunMove is exactly 0.0 only when ttTrainGo's speed step floored Speed to 0:
// measured on the original (local/research/stop_judgement_2026-10-20.md, B1 from 49.76 km/h, 1 km/h/s) the Speed series ends
// ... 0.0614 / 0.0448 / 0.0281 / 0.0114 / 0.0 km/h, so a train 1 cm from the line at 0.01 km/h is NOT judged and a train 3 m from
// the line at 2 km/h is NOT judged either. The clean room judged at `speed < 1.0f` (m/s) inside a fixed 5 m window.
#include "gamelogic/game_loop.h"
#include "gamelogic/departure.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/scoring.h"

#include <cmath>
#include <cstdio>
#include <utility>

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { std::printf("[PASS] %s\n", msg); } \
    else { std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); g_fail++; } \
} while (0)

// A Run-mode leg without an itinerary or route: ttTrainGo's fallback physics, the legacy scalar distStop (distStop -= runMove).
struct Leg {
    GameState s;
    GameLoop loop;
    Leg() : loop(s) {
        loop.setModeEntry(MainMapMode::Run, {nullptr, [](GameState&) { return 1; }, "run"});
        s.mainMapMode = MainMapMode::Run;
        s.gameConditionBk = GameCond::RUNNING;
        s.gameCondition = GameCond::RUNNING;
    }
    bool judged() const { return (s.gameConditionBk & GameCond::RUNNING) == 0; }
};

int main() {
    // ── judgeStopLine return value (BN 0x1c5fc8) ──
    {
        ScoreStatus sc; sc.init();
        CHECK(judgeStopLine(sc, 5.0f, 0, 0, 0) == 1, "tier 0: 5.0 m short is inside the outer window (< 5.0 + 0.01)");
        CHECK(judgeStopLine(sc, 5.02f, 0, 0, 0) == 0, "tier 0: 5.02 m short is outside (>= 5.0 + 0.01): not judged");
        CHECK(judgeStopLine(sc, 4.02f, 0, 0, 2) == 0 && judgeStopLine(sc, 3.9f, 0, 0, 2) == 1,
              "tier 2: outer window 4.0 (judgeTbl row 0x425f60 + 2*0x18)");
        CHECK(judgeStopLine(sc, 3.02f, 0, 0, 3) == 0 && judgeStopLine(sc, 2.9f, 0, 0, 3) == 1, "tier 3: outer window 3.0");
        CHECK(judgeStopLine(sc, 2.5f, 0, 0, 4) == 0 && judgeStopLine(sc, 1.9f, 0, 0, 4) == 1, "tier 4: outer window 2.0");
        const int lifeBefore = sc.life;
        CHECK(judgeStopLine(sc, 0.0f, 0, 0, 0, 0x200) == 0 && sc.life == lifeBefore,
              "GameCondition & 0x200 (game over): not judged, returns 0");
        CHECK(judgeStopLine(sc, 1.0f, 2, 0, 0) == 1, "conductor mode 2 bypass returns 1");
        ScoreStatus sv; sv.init();
        CHECK(judgeStopLine(sv, 3.0f, 0, 0, 0, 0x40000) == 1 && sv.life < 100 && sv.stopGrade == 2,
              "GameCondition & 0x40000: severe override returns 1, life penalty, grade 2");
        ScoreStatus so; so.init();
        CHECK(judgeStopLine(so, -15.0f, 0, 0, 0) == 1 && so.life < 100 && so.stopGrade == 2,
              "a 15 m overrun is judged (returns 1) with the severe-overrun penalty");
        ScoreStatus sg; sg.init();
        CHECK(judgeStopLine(sg, 0.2f, 0, 0, 0) == 1 && sg.stopBonusType == 3, "0.2 m short: judged, near-exact band (type 3)");
    }

    // ── the near-stop ladder and the overrun severities with the original's 0.01 bias (DAT_001c6230; BN 0x1c5fc8 and Ghidra: every
    //    window edge is edge + 0.01, every overrun threshold is threshold - 0.01). Tier 0: stop_window {5, 5, 4, 3, 0.3, 0}, over {-5, -10, -20}. ──
    {
        auto bonusAt = [](float d, int tier = 0) {
            ScoreStatus s; s.init();
            const int rc = judgeStopLine(s, d, 0, 0, tier);
            return rc == 1 ? s.stopBonusType : -99;
        };
        CHECK(bonusAt(0.005f) == 4 && bonusAt(-0.005f) == 4, "|d| < 0.01: exact stop (bonus 4)");
        CHECK(bonusAt(0.309f) == 3 && bonusAt(-0.309f) == 3, "|d| = 0.309 (< 0.3 + 0.01): bonus 3");
        CHECK(bonusAt(0.311f) == 2 && bonusAt(-0.311f) == 2, "|d| = 0.311 (>= 0.3 + 0.01): bonus 2");
        CHECK(bonusAt(3.009f) == 2 && bonusAt(3.011f) == 1, "3.0 + 0.01 edge: bonus 2 / 1");
        CHECK(bonusAt(4.009f) == 1 && bonusAt(4.011f) == 0, "4.0 + 0.01 edge: bonus 1 / 0");
        CHECK(bonusAt(5.009f) == 0 && bonusAt(5.011f) == -99, "5.0 + 0.01 edge: bonus 0 / not judged");
        CHECK(bonusAt(-5.005f) == 0, "5.005 m PAST the line is still inside the ladder (not severe: -5.005 > -5.0 - 0.01)");
        CHECK(bonusAt(1.9f, 4) == 0 && bonusAt(1.1f, 4) == 0 && bonusAt(0.9f, 4) == 1 && bonusAt(0.5f, 4) == 2,
              "tier 4 {2, 2, 1, 0.6, 0.3, 0}: 1.9 -> 0, 0.9 -> 1, 0.5 -> 2");
        // overrun severities: (-10.01, -5.01] -> 0, (-20.01, -10.01] -> 1, below -> 2. The penalty table (StopLine row) is -10 / -20 / -20,
        // so severity 0 vs 1 is visible in the life lost and 1 vs 2 is not.
        auto penaltyAt = [](float d) {
            ScoreStatus s; s.init();
            const int rc = judgeStopLine(s, d, 0, 0, 0);
            return rc == 1 && s.stopGrade == 2 ? s.penaltyAccum[static_cast<int>(PenaltyCat::StopLine)] : 12345;
        };
        const int pen0 = scoreTablePenaltyValue(0, static_cast<int>(PenaltyCat::StopLine), 0);
        const int pen1 = scoreTablePenaltyValue(0, static_cast<int>(PenaltyCat::StopLine), 1);
        const int pen2 = scoreTablePenaltyValue(0, static_cast<int>(PenaltyCat::StopLine), 2);
        CHECK(pen0 != pen1, "the StopLine table separates severity 0 from 1");
        CHECK(penaltyAt(-5.02f) == pen0 && penaltyAt(-10.0f) == pen0, "overrun -5.02 .. -10.0: severity 0");
        CHECK(penaltyAt(-10.02f) == pen1 && penaltyAt(-20.0f) == pen1, "overrun -10.02 .. -20.0: severity 1");
        CHECK(penaltyAt(-20.02f) == pen2 && penaltyAt(-80.0f) == pen2, "overrun beyond -20.01: severity 2");
        // the cat-10 accumulator (score_status+0xE8): a stop inside the window loses the whole ladder and is graded 2 with NO life penalty;
        // a severe overrun still takes its distance severity first.
        ScoreStatus c; c.init();
        c.penaltyAccum[static_cast<int>(PenaltyCat::ReAccessNear)] = -20;
        CHECK(judgeStopLine(c, 0.2f, 0, 0, 0) == 1 && c.stopGrade == 2 && c.stopBonusType == -1 && c.life == 100,
              "cat-10 accumulated: 0.2 m stop is graded 2, no bonus, no life penalty (entryStopLecture 0x6c)");
        ScoreStatus c2; c2.init();
        c2.penaltyAccum[static_cast<int>(PenaltyCat::ReAccessNear)] = -20;
        CHECK(judgeStopLine(c2, -12.0f, 0, 0, 0) == 1 && c2.life < 100 &&
              c2.penaltyAccum[static_cast<int>(PenaltyCat::StopLine)] == scoreTablePenaltyValue(0, static_cast<int>(PenaltyCat::StopLine), 1),
              "cat-10 accumulated + 12 m overrun: the distance severity 1 applies");
    }

    // ── a train standing inside the window is judged on that frame (eventStopLine tail) ──
    {
        Leg l;
        l.s.train.speed = 0.0f;
        l.s.train.distStop = 3.0f;
        l.loop.frame();
        CHECK(l.judged(), "standstill 3 m short (tier 0): judged, RUNNING cleared");
        CHECK((l.s.gameConditionBk & GameCond::DOORS) != 0, "the judged frame sets GameConditionBk bit 8 (0x100)");
        CHECK(l.s.timeCtlMode == 1, "StopTimeCtl: the game clock stands still (TimeCtlMode = 1)");
        CHECK(l.s.arrivalJudged, "the host latch is set");
        l.loop.frame();
        CHECK(l.s.mainMapMode == MainMapMode::ShortReplay,
              "the NEXT frame's GameTask (RUNNING clear in mode 2) enters the station-result mode (setMainMapMode(3))");
    }

    // ── RUNNING and the station-result bit never coexist: a departure that sets RUNNING without mapstart_DoorClose (the port's conductor /
    //    attract path) must not leave bit 8 on (pause, game-over check, controlAts and the manner judges key on it) ──
    {
        Leg l;
        l.s.gameConditionBk = GameCond::RUNNING | GameCond::DOORS;
        l.s.timeCtlMode = 1;                                  // the clock eventStopLine stopped
        l.s.train.speed = 20.0f / kKmhPerMps;
        l.s.train.distStop = 500.0f;
        l.loop.frame();
        CHECK((l.s.gameCondition & GameCond::DOORS) == 0 && (l.s.gameCondition & GameCond::RUNNING) != 0,
              "RUNNING set again: the station-result bit is cleared with it");
        CHECK(l.s.timeCtlMode == 0, "... and the clock is released (MoveTimeCtl)");
    }

    // ── eventStopLine: `if (getGameMode() != 3) StopTimeCtl();` (mode 3 = the second conductor mode keeps its clock) ──
    {
        Leg l;
        l.s.gameMode = GameMode::Conductor2;
        l.s.train.speed = 0.0f;
        l.s.train.distStop = 2.0f;
        l.loop.frame();
        CHECK(l.judged() && l.s.timeCtlMode == 0, "game mode 3: judged, the clock is not stopped");
        Leg c;
        c.s.gameMode = GameMode::Conductor;
        c.s.train.speed = 0.0f;
        c.s.train.distStop = 2.0f;
        c.loop.frame();
        CHECK(c.judged() && c.s.timeCtlMode == 1 && c.s.score.life == 100,
              "game mode 2: judged through the judgeStopLine bypass (return 1, no score), the clock stops");
    }

    // ── the clock the judgement stopped runs again at mapstart_DoorClose (startMapFunc calls MoveTimeCtl right after it) ──
    {
        Leg l;
        l.s.train.speed = 0.0f;
        l.s.train.distStop = 2.0f;
        l.loop.frame();
        CHECK(l.s.timeCtlMode == 1, "stopped by the judgement (StopTimeCtl)");
        const int t0 = l.s.currentTime;
        for (int f = 0; f < 200; ++f) l.loop.frame();      // the walk / intro frames: the clock stands still
        CHECK(l.s.currentTime == t0, "the stop-time clock does not tick during the station-result walk");
        DepartureState dep;
        mapStartDoorClose(dep, l.s);
        CHECK(l.s.timeCtlMode == 0 && dep.saveStartNowTime == t0, "mapStartDoorClose: SaveStartNowTime = the stop time, the clock released");
    }

    // ── InitTimeCtl(1) at the leg start (0x213630): the clock gains the served stop's schedule adjust. Yamanote 01 (extracted rows): Osaki 14:31:00
    //    adj 0, Shinagawa 14:33:30 adj 60 threshold 10, Tamachi 14:37:00 adj 50 threshold 10. ──
    {
        auto legStart = [](int clock, int k, int thr1 = 10) {
            Leg l;
            l.s.runStopTimes = {52260, 52410, 52620};
            l.s.runStopTimeAdjust = {0, 60, 50};
            l.s.runStopTimeThreshold = {0, thr1, 10};
            l.s.stationIndex = k;
            l.s.currentTime = clock;
            l.s.timecnt = 37;
            l.loop.initTimeCtlLegStart();
            return std::make_pair(l.s.currentTime, l.s.timecnt);
        };
        CHECK(legStart(52404, 1).first == 52404 + 60, "early at the stop (late < 0): clock += adjust (Windows autodrive: 52404 at Shinagawa -> 52464)");
        CHECK(legStart(52410, 1).first == 52410 + 60 && legStart(52420, 1).first == 52410 + 60,
              "on time or late within the threshold (0..10 s): clock = scheduled time + adjust");
        CHECK(legStart(52421, 1).first == 52421 + 60 - 10 && legStart(52450, 1).first == 52450 + 60 - 10,
              "late beyond the threshold: clock += adjust - threshold");
        CHECK(legStart(52404, 1, /*thr1=*/0).first == 52404 + 60 && legStart(52450, 1, 0).first == 52450 + 60,
              "threshold 0: clock += adjust whatever the lateness");
        CHECK(legStart(52404, 1).second == 0, "timecnt = 0");
        CHECK(legStart(52557, 2).first == 52557 + 50, "Tamachi (adjust 50): 52557 -> 52607");
        {   // gs+0x318: eventStopLine never writes it; InitTimeCtl advances it at the leg start (the HUD's "Arr." keeps the served stop's time in between)
            Leg q;
            q.s.runStopDist = {0.0f, 1000.0f, 2000.0f};
            q.s.runStopTimes = {52260, 52410, 52620};
            q.s.runStopTimeAdjust = {0, 60, 50};
            q.s.runStopTimeThreshold = {0, 10, 10};
            q.s.itineraryIndex = 1;
            q.s.scheduledTime = 52410;
            q.s.currentTime = 52404;
            q.s.runProgress = 1000.0f - 2.0f;
            q.s.train.speed = 0.0f;
            q.loop.frame();
            CHECK(q.judged() && q.s.itineraryIndex == 2 && q.s.scheduledTime == 52410,
                  "the judged frame leaves the late reference at the served stop's time");
            q.loop.initTimeCtlLegStart();
            CHECK(q.s.scheduledTime == 52620 && q.s.currentTime >= 52404 + 60 - 1,
                  "InitTimeCtl at the leg start moves it to the next stop (and the clock gains the adjust)");
        }
        Leg r;
        r.s.gameMode = GameMode::Replay;
        r.s.runStopTimes = {52260, 52410};
        r.s.runStopTimeAdjust = {0, 60};
        r.s.runStopTimeThreshold = {0, 10};
        r.s.stationIndex = 1;
        r.s.currentTime = 52404;
        r.loop.initTimeCtlLegStart();
        CHECK(r.s.currentTime == 52404, "replay runs take the recorded time: untouched");
    }

    // ── a standstill outside the window is NOT judged: RUNNING stays, nothing happens, however long the train stands ──
    {
        Leg l;
        l.s.train.speed = 0.0f;
        l.s.train.distStop = 6.0f;
        for (int f = 0; f < 600; ++f) l.loop.frame();
        CHECK(!l.judged() && l.s.mainMapMode == MainMapMode::Run, "standstill 6 m short: not judged for 600 frames");
        CHECK(l.s.stationIndex == 0 && l.s.timeCtlMode == 0, "no arrival chain, the clock keeps running");
        l.s.train.distStop = 5.02f;
        l.loop.frame();
        CHECK(!l.judged(), "standstill 5.02 m short: still outside the window (5.0 + 0.01)");
        l.s.train.distStop = 5.0f;
        l.loop.frame();
        CHECK(l.judged(), "standstill 5.0 m short: judged");
    }
    {
        Leg l;
        l.s.diaDiffTier = 4;     // outer window 2.0 m
        l.s.train.speed = 0.0f;
        l.s.train.distStop = 3.0f;
        for (int f = 0; f < 5; ++f) l.loop.frame();
        CHECK(!l.judged(), "tier 4: standstill 3 m short is outside the 2.0 m window: not judged, RUNNING kept");
        l.s.train.distStop = 1.5f;
        l.loop.frame();
        CHECK(l.judged(), "tier 4: standstill 1.5 m short: judged");
    }
    {
        Leg l;
        l.s.train.speed = 0.0f;
        l.s.train.distStop = -15.0f;
        l.loop.frame();
        CHECK(l.judged(), "standstill 15 m past the line is judged too (severe-overrun path, judgeStopLine returns 1)");
    }

    // ── the user's report: a train still rolling is never judged, however slowly and however close to the line ──
    {
        Leg l;
        l.s.train.speed = 0.5f / kKmhPerMps;      // 0.5 km/h (the old rule judged below 1 m/s = 3.6 km/h)
        l.s.train.distStop = 1.0f;
        l.loop.frame();
        CHECK(l.s.train.runMove != 0.0f && !l.judged(), "creeping at 0.5 km/h, 1 m short: not judged");
    }
    {
        // The last frames of a stop: ttTrainGo floors Speed to exactly 0 when the resistance (no brake term) or the brake term overshoots zero.
        // The original's B1 series ends ... 0.0614 / 0.0448 / 0.0281 / 0.0114 / 0.0 km/h; here the port's own physics rolls a 0.1 km/h train
        // out under the starting resistance (3.5 - v) * 1.1428 + the rolling terms. It is judged on the frame with _RunMove == 0.0 and on none
        // before it - the old rule (speed < 1 m/s) judged this train on its FIRST frame, ~46 frames before the stop.
        Leg l;
        l.s.train.speed = 0.1f / kKmhPerMps;
        l.s.train.distStop = 1.0f;
        int judgedAt = -1, rolling = 0;
        for (int f = 0; f < 4000 && judgedAt < 0; ++f) {
            l.loop.frame();
            if (l.judged()) judgedAt = f; else if (l.s.train.runMove != 0.0f) ++rolling;
        }
        std::printf("[INFO] roll-out stop: judgedAt=%d rolling=%d speed=%.6f km/h runMove=%.6f distStop=%.4f\n", judgedAt, rolling,
                    static_cast<double>(l.s.train.speed * kKmhPerMps), static_cast<double>(l.s.train.runMove),
                    static_cast<double>(l.s.train.distStop));
        CHECK(judgedAt > 3 && rolling == judgedAt, "rolling out: every frame with _RunMove != 0 was not judged");
        CHECK(l.s.train.runMove == 0.0f && l.s.train.speed == 0.0f, "the judged frame is the one with _RunMove == 0.0 (Speed == 0.0)");
        CHECK(l.s.train.distStop > 0.9f && l.s.train.distStop < 1.0f, "the stop ended a few cm along the way, still short of the line");
    }

    // ── REPLAY / JOIN_GAME (trEvCheckEventI skips eventStopLine when GameCondition & 0x1400) and game over ──
    {
        Leg l;
        l.s.gameConditionBk |= GameCond::REPLAY;
        l.s.train.speed = 0.0f;
        l.s.train.distStop = 2.0f;
        l.loop.frame();
        CHECK(!l.judged() || l.s.mainMapMode != MainMapMode::Run, "REPLAY: eventStopLine does not run");
        Leg j;
        j.s.gameConditionBk |= GameCond::JOIN_GAME;
        j.s.train.speed = 0.0f;
        j.s.train.distStop = 2.0f;
        j.loop.frame();
        CHECK(!j.judged(), "JOIN_GAME: eventStopLine does not run");
        Leg g;
        g.s.gameConditionBk |= GameCond::GAME_OVER;
        g.s.train.speed = 0.0f;
        g.s.train.distStop = 2.0f;
        g.loop.frame();
        CHECK((g.s.gameConditionBk & GameCond::DOORS) == 0, "GAME_OVER: judgeStopLine returns 0, no station-result bit");
    }

    // ── itinerary run: the arrival advances the stop list on the judged frame only ──
    {
        Leg l;
        l.s.runStopDist = {0.0f, 1000.0f};
        l.s.itineraryIndex = 1;
        l.s.stationIndex = 0;
        l.s.runProgress = 1000.0f - 2.0f;           // 2 m short
        l.s.train.speed = 0.5f / kKmhPerMps;        // creeping
        l.loop.frame();
        CHECK(l.s.itineraryIndex == 1 && !l.judged(), "itinerary: a creeping train does not advance the stop list");
        l.s.train.speed = 0.0f;
        l.loop.frame();
        CHECK(l.s.itineraryIndex == 2 && l.s.stationIndex == 1 && l.judged(), "itinerary: the standing train does");
    }

    // ── the autopilot stand-in (conductor modes / attract demo) reaches an exact 0 at the line ──
    {
        GameState a;
        a.menuFlow.routeCursor = 2;
        a.autoRunFlg = 1;
        a.train.speed = 8.0f / kKmhPerMps;
        float rem = 0.3f;
        a.train.distStop = rem;
        int frames = 0;
        while (frames < 300) {
            a.train.distStop = rem;
            autorunStep(a);
            rem -= a.train.runMove;
            ++frames;
            if (a.train.runMove == 0.0f) break;
        }
        CHECK(a.train.runMove == 0.0f && a.train.speed == 0.0f && rem > 0.0f && rem <= kAutoStopHoldM,
              "autopilot: the 8 km/h crawl brakes to an exact 0 inside the last 0.1 m (stand-in)");
    }

    std::printf("\n%s (%d failure(s))\n", g_fail == 0 ? "ALL PASS" : "FAILURES", g_fail);
    return g_fail == 0 ? 0 : 1;
}
