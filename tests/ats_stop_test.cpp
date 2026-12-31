// ats_stop_test.cpp - the stop ATS of the stop-line overrun (controlAts 0x1bd220, setAtsStop 0x1bcbf8; Ghidra and Binary Ninja pseudo-C agree).
//
// eventStopLine installs setAtsStop (atsHit 1, atsTmp 4, atsChk 2) once DistStop <= -50 m. controlAts counts atsFrm first and then times out at atsFrm >= 300 || atsCTm > 1 || atsTmp == 4: for the
// stop ATS the timeout - subLifePoint(0xc), atsHit 2, the emergency bit, atsFrm 300 - is on the FIRST frame. The original's timeline after the Osaka / Chuo / Tokaido stop-line overruns shows exactly
// that on the frame that crossed -50 m (atstmp 4, atshit 2, atschk 2, atsfrm 300, life -10, GameCondition 5; tools/lane/orig_nat_census.sh holds, local/research/natural_drive_census_2026-11-12.md).
// An over-limit hit of an ordinary restriction (atsTmp 1..3) keeps the 300-frame acknowledgement window.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/scoring.h"

#include <cstdio>
#include <memory>

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { std::printf("[PASS] %s\n", msg); } \
    else { std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); g_fail++; } \
} while (0)

int main() {
    {
        auto s = std::make_unique<GameState>();
        s->gameMode = GameMode::Driver;
        s->score.init();
        s->train.speed = 25.0f / 3.6f;
        s->atsHit = 1; s->atsTmp = 4; s->atsChk = 2;   // setAtsStop 0x1bcbf8
        const int life0 = s->score.life;
        controlAtsStep(*s);
        CHECK(s->atsHit == 2 && s->atsFrm == 300 && s->atsTmp == 4 && s->atsChk == 2, "stop ATS: atsHit 2, atsFrm 300 on the first frame (atsTmp 4, atsChk 2 stay)");
        CHECK((s->gameConditionBk & GameCond::EMERGENCY_BRAKE) != 0, "stop ATS: the emergency bit is set on the first frame");
        CHECK(s->score.life == life0 - 10, "stop ATS: the AtsAckTimeout penalty (-10, Normal) is charged on the first frame");
        const int life1 = s->score.life;
        for (int f = 0; f < 120; ++f) controlAtsStep(*s);
        CHECK(s->atsHit == 2 && s->score.life == life1, "stop ATS: held while the train moves, charged once");
        s->train.speed = 0.0f;
        controlAtsStep(*s);
        CHECK(s->atsHit == 0 && s->atsTmp == 0 && (s->gameConditionBk & GameCond::EMERGENCY_BRAKE) == 0, "stop ATS: released at standstill");
    }
    {
        // an ordinary restriction keeps its window: armed over the limit, 299 frames of waiting, no timeout yet; the 300th frame times out
        auto s = std::make_unique<GameState>();
        s->gameMode = GameMode::Driver;
        s->score.init();
        s->speedLimits.limAts = 65.0f;
        s->atsTmp = 2;
        s->atsChk = 1;
        s->train.speed = 70.0f / 3.6f;
        controlAtsStep(*s);
        CHECK(s->atsHit == 1 && s->atsChk == 2, "restriction: over-limit arms the window");
        const int life0 = s->score.life;
        for (int f = 0; f < 150; ++f) controlAtsStep(*s);
        CHECK(s->atsHit == 1 && s->score.life == life0, "restriction: no timeout inside the window");
        for (int f = 0; f < 200; ++f) controlAtsStep(*s);
        CHECK(s->atsHit == 2 && s->atsFrm == 300 && s->score.life == life0 - 10, "restriction: timeout after 300 frames");
    }
    {
        // setAtcStop 0x1bb03c (the ATC-only Yamanote's stop-line overrun, eventStopLine at DistStop <= -50 m): atcSign = -1, setCommonSpeedLim(1, 0), setCommonSpeedLimNext(1, 0), initJudgeAtcOverSpeed().
        // The original's timeline swf_y02_s1 at DistStop -50.07 m (Yamanote 02): lim1 75 -> 0, comlim 75 -> 0, comatc 75 -> 0, comlimn 0, GameCondition 9 on the next row.
        auto s = std::make_unique<GameState>();
        nativeGameSession() = s.get();
        s->gameMode = GameMode::Driver;
        s->score.init();
        setCommonSpeedLim(1, 75.0f);
        setCommonSpeedLimNext(1, 40.0f);
        s->atcSign = 6;
        s->atcOverSpdCnt = 123;
        CHECK(s->comLim == 75.0f && s->comAtc == 75.0f && s->comLimNext == 40.0f, "setAtcStop: the ATC sources before the overrun (75 / 75 / next 40)");
        setAtcStop();
        CHECK(s->atcSign == -1, "setAtcStop: atcSign = -1");
        CHECK(s->speedLimits.limAtc == 0.0f && s->comAtc == 0.0f && s->train.comAtc == 0.0f && s->comLim == 0.0f, "setAtcStop: the ATC limit source, comAtc and the common limit read 0 (lim1 / comatc / comlim of the original)");
        CHECK(s->comLimNext == 0.0f && s->train.comLimNext == 0.0f, "setAtcStop: the next limit source 1 is 0");
        CHECK(s->atcOverSpdCnt == 0, "setAtcStop: the ATC over-speed judge's cooldown is reset");
        // another source keeps the common limit: the ATS / posted limit sources are not touched
        setCommonSpeedLim(0, 50.0f);
        CHECK(s->comLim == 50.0f, "the posted limit source still sets the common limit after the stop");
        nativeGameSession() = nullptr;
    }
    if (g_fail) { std::printf("%d failure(s)\n", g_fail); return 1; }
    std::printf("ats_stop_test OK\n");
    return 0;
}
