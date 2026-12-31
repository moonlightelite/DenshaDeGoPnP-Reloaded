// hud_data_test.cpp - locks the HUD value laws recovered from the ORIGINAL (tools/hud_data captures, Ghidra + BinaryNinja
// decompiles): speed-meter needle/marker maths, the real getJudgeTimeColor bands, the Dnoch/Dbrake feed cells, the stop
// strip mode/threshold feed, the teitsu TTmode timeline and the km/h speed cell. Headless, no assets.
#include "render/hud.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        if (!(cond)) { std::fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); ++g_fail; } \
    } while (0)

int main() {
    // ── speed meter (type 9 = Yamanote E231, __meter_atc) ──────────────────────────────────────────
    CHECK(speedMeterNeedleTarget(9, 0.0f) == -1566, "needle target at 0 km/h");
    CHECK(speedMeterNeedleTarget(9, 140.0f) == 1530, "needle target at 140 km/h");
    CHECK(speedMeterNeedleTarget(9, 200.0f) == 1530, "needle clamps at the table max");
    // original captures: speed -> parked needle rotation (the smoothing lags by a few units while accelerating)
    CHECK(speedMeterNeedleTarget(9, 11.119f) == -1321, "11.119 km/h -> -1321 (original)");
    CHECK(speedMeterNeedleTarget(9, 38.605f) == -713, "38.605 km/h -> -713 (original)");
    CHECK(speedMeterNeedleTarget(9, 8.309f) == -1383, "8.309 km/h -> -1383 (original)");
    // truncating half-step: parks one unit above the 0 km/h target (-1565 in the original at standstill)
    CHECK(speedMeterNeedleStep(-1565, -1566) == -1565, "needle parks at -1565 at standstill");
    CHECK(speedMeterNeedleStep(-1565, -1563) == -1564, "half step toward a higher target");
    CHECK(speedMeterNeedleStep(0, 100) == 50, "half step");
    // ATC marker
    CHECK(speedMeterAtcMarker(9, 65.0f) == -129, "ATC marker at 65 km/h (original -129)");
    CHECK(speedMeterAtcMarker(9, 45.0f) == -571, "ATC marker at 45 km/h (original -571)");
    CHECK(std::fabs(speedMeterRotDegrees(-1566) + 137.6f) < 0.1f, "0 km/h is 137.6 deg left of up");

    // ── getJudgeTimeColor (0x1c6410): the original frame has now - sched = -167 s -> band 3 ─────────
    CHECK(judgeTimeBand(-167, true, 0, 0) == 3, "early by 167 s -> 3");
    CHECK(judgeTimeBand(0, true, 0, 0) == 0, "on time -> 0");
    CHECK(judgeTimeBand(10, true, 0, 0) == 0, "inside the +10 s band (tier 0 stop) -> 0");
    CHECK(judgeTimeBand(11, true, 0, 0) == 1, "past the band -> 1 (late)");
    CHECK(judgeTimeBand(15, true, 0, 0) == 2, "late onset 15 s -> 2");
    CHECK(judgeTimeBand(6, true, 0, 4) == 2, "tier 4 late onset 6 s -> 2");
    CHECK(judgeTimeBand(5, false, 0, 0) == 0, "pass station band 5 s");
    CHECK(judgeTimeBand(-6, false, 0, 0) == 3, "pass station early beyond the band");

    // ── feed cells ──────────────────────────────────────────────────────────────────────────────────
    GameState s;
    s.train.speed = 18.0f;                    // m/s
    s.notch = 5;
    s.brake = 0;
    s.gameCondition = 0;
    s.diaDiffTier = 0;
    s.runStationSeqMode = {1, 1, 0, 1};
    s.runStationSeqKeys = {7, 8, 9, 10};
    s.activeStation = 0;
    hudFeedsStep(s);
    CHECK(std::fabs(s.speedKmh - 64.8f) < 1e-3f, "speed cell is km/h");
    CHECK(s.drawNoch == 5 && s.drawBrake == 0 && s.nochMax.dnoch == 5, "Dnoch/Dbrake follow the controller");
    CHECK(s.nochMax.nochMax == 5 && s.nochMax.brakeMax == 9 && s.nochMax.dbrakeMax == 9, "controller type 2 limits");
    CHECK(std::fabs(s.distThreshold - 5.01f) < 1e-6f, "setDistPassRange(getJudgeStopLineDist()) = 5.01 (original)");
    CHECK(s.distMode == 0 && s.distLineId == 8, "next station is a stop: mode 0, name no 8 (original 0x6d4908/0x6d4910)");
    CHECK(s.distLivePtr == &s.distNext, "the strip reads &_DistNext");
    s.notch = 3; s.brake = 2;
    s.gameCondition = 0x2;                    // pause: the display cells hold
    hudFeedsStep(s);
    CHECK(s.drawNoch == 5 && s.drawBrake == 0, "Dnoch/Dbrake frozen while GameCondition & 0x102");
    s.gameCondition = 0;
    s.notch = 0; s.brake = 9;
    hudFeedsStep(s);
    CHECK(s.drawNoch == 0 && s.drawBrake == 9, "EB shows as Dbrake 9");
    s.runStationSeqMode = {1, 0, 1, 1};
    hudFeedsStep(s);
    CHECK(s.distMode == 1, "next station passed: mode 1");
    s.gameMode = GameMode::Conductor;
    hudFeedsStep(s);
    CHECK(s.distMode == 5, "conductor, passing station: mode 5");
    s.gameMode = GameMode::Driver;
    s.diaDiffTier = 2;
    hudFeedsStep(s);
    CHECK(std::fabs(s.distThreshold - 4.01f) < 1e-6f, "tier 2 stop window 4 m");

    // ── teitsu: strip modes while armed and the TTmode timeline ─────────────────────────────────────
    s.diaDiffTier = 0;
    s.diagramIndex = 1;
    s.teitsuRecIdx = kTeitsuChainStart[1];     // {time, Shinagawa, 1520 m, 50 s}
    s.ttEvent = 1;
    s.ttMode = 0;
    hudFeedsStep(s);
    CHECK(s.distMode == 6 && s.distLivePtr == &s.teitsusokuDist, "time challenge armed: strip mode 6 on TeitsusokuDist");
    s.ttEvent = 0;
    s.ttMode = 1; s.ttModePrev = 0; s.ttDispCnt = 0;
    int n = 0;
    while (s.ttMode == 1 && n < 400) { evtsys::teitsuModeStep(s); ++n; }
    CHECK(s.ttMode == 2 && n >= 300 && n <= 306, "PassPointProc shows the result for ~300 frames, then OutProc");
    n = 0;
    while (s.ttMode == 2 && n < 100) { evtsys::teitsuModeStep(s); ++n; }
    CHECK(s.ttMode == -1 && n >= 15 && n <= 22, "OutProc ~16 frames, then idle (-1)");
    GameState fresh;
    CHECK(fresh.ttMode == -1, "TTmode idles at -1 (InitTeitsuTeisoku)");

    // ── clock rows ──────────────────────────────────────────────────────────────────────────────────
    s.currentTime = 52243; s.scheduledTime = 52410;
    const DiatimeRows r = diatimeRows(s);
    CHECK(r.arrTime == 52410 && r.nowTime == 52243 && r.nowBand == 3, "Arr. = scheduled, Now = live, band 3 (original frame)");

    if (g_fail == 0) std::printf("hud_data_test: all checks passed\n");
    return g_fail == 0 ? 0 : 1;
}
