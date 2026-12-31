// ats_front_test.cpp - the front trains of controlAts 0x1bd220 (getFrontTrainPos 0x1bcfc8, the signal control tables of sigctl_data.h, the record aspects they impose)
// and the record form of setHeisokuEvent / setJyounaiEvent. Real tables (sigctl_data.h from the ELF, kLineSchedules), synthetic stations and records.
// The numbers of the Chuo 13 start are the original's atsSig dump at its first live frame (route audit, tools/lane/ats_compare.py): records 5 / 6 read a8 = 2 / 4.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "../src/assets/map_data.h"
#include "../src/assets/route_loader.h"
#include "../src/gamelogic/event_system.h"

using namespace dgf;

static int g_checks = 0;
static void check(bool cond, const char* what) {
    ++g_checks;
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}
static bool near(float a, float b, float tol = 0.01f) { return std::fabs(a - b) <= tol; }

int main() {
    GameState gs;
    GameLoop loop(gs);   // registers nativeGameSession
    evtsys::AtsSigState& A = evtsys::atsSigState();
    A = evtsys::AtsSigState{};

    // The tables extracted from the ELF.
    check(kSigctlTables[13].count == 31 && kSigctlTables[13].rows[0].offset == 180 && kSigctlTables[13].rows[0].flags == 3, "CHU B02 (global 13): 31 legs, offset 180 s, flags 3 on the first leg");
    check(kSigctlTables[13].rows[2].flags == 2 && kSigctlTables[13].rows[3].flags == 0, "CHU B02: leg 2 flags 2 (start ramp only), leg 3 flags 0 (a passed station)");
    check(kSigctlTables[1].count == 29 && kSigctlTables[1].rows[0].offset == 240, "YAM A01 (global 1): 29 legs, offset 240 s");
    check(kSigctlTables[2].count == 0 && kSigctlTables[65].count == 0, "YAM A02 and the Join maps carry no row");
    check(kSigctlDummy[0] == -1 && kSigctlDummy[1] == -1 && kSigctlDummy[2] == -1 && kSigctlDummy[3] == -1, "dmy_sigtbl = {-1, -1, -1, -1}");

    // Chuo 13 (CHU B02): stations 1200 m apart; the cab stands at the first row, the clock one second before the schedule (52079 = 14:27:59 as in the original dump).
    gs.diagramIndex = 13;
    gs.evPtp = true;
    gs.evStageDir = 1;
    gs.legSeqOffset = 0;
    gs.activeStation = 0;
    gs.currentTime = 52079;
    A.metaValid = true;
    A.chainIds.clear();
    A.stopPos.clear();
    for (int i = 0; i < 32; ++i) { A.chainIds.push_back(i); A.stopPos.push_back(1000.0f + 1200.0f * static_cast<float>(i)); }
    // leg 0 (row 0): the window ended (arrival 14:29:40 - 180 = 52000, dwell 50 s: gone at 52050)
    check(evtsys::atsFrontTrainPos(&gs, 0, 1, 0) == -1.0f, "k = 0 at 52079: the front train of leg 0 has left Kanda (arrival 52000 + dwell 50 <= now)");
    // leg 1 (row 1): start 14:29:40 + 50 - 180 = 52050, arrival 14:32:20 - 180 = 52160, flags 3: t = 29, T = 110 -> the linear part
    const float expect = (1200.0f - 150.0f) - ((1200.0f - 300.0f) * 9.0f) / 70.0f;
    check(near(evtsys::atsFrontTrainPos(&gs, 1, 2, 1), expect), "k = 1 at 52079: the front train runs the middle of leg 1 (L - 150 - (L - 300) * 9 / 70)");
    check(evtsys::atsFrontTrainPos(&gs, 2, 3, 2) == -1.0f, "k = 2 at 52079: the front train of leg 2 has not started (52200 > now)");
    gs.currentTime = 52060;   // t = 10: the start ramp (7.5 m/s)
    check(near(evtsys::atsFrontTrainPos(&gs, 1, 2, 1), 1200.0f - 10.0f * 7.5f), "start ramp: L - 7.5 t");
    gs.currentTime = 52150;   // T - t = 10: the stop ramp
    check(near(evtsys::atsFrontTrainPos(&gs, 1, 2, 1), 150.0f - (100.0f - 90.0f) * 7.5f), "stop ramp: 150 - (t - (T - 20)) * 7.5");
    gs.currentTime = 52170;   // arrived, within the 40 s dwell of the next row
    check(evtsys::atsFrontTrainPos(&gs, 1, 2, 1) == 0.0f, "the front train stands at the station during its dwell: 0.0");
    gs.currentTime = 52200;   // arrival 52160 + dwell 40 <= now
    check(evtsys::atsFrontTrainPos(&gs, 1, 2, 1) == -1.0f, "it leaves after the dwell: -1.0");
    gs.currentTime = 52040;   // before the start 52050
    check(evtsys::atsFrontTrainPos(&gs, 1, 2, 1) == -1.0f, "before its start: -1.0");
    // a diagram without a row: never a front train
    gs.diagramIndex = 2;
    gs.currentTime = 52079;
    check(evtsys::atsFrontTrainPos(&gs, 1, 2, 1) == -1.0f, "a diagram without a signal control row: -1.0");
    gs.diagramIndex = 13;

    // The records of the Chuo 13 start (kind / chain as in the original dump): 8 records, sections 0 (the first leg) and 1 (the second leg),
    // the distance of every event to the end of its section (EVENT_TAG +0x1c).
    struct R { int type, chain, section; float endDist; };
    const R recs[8] = {
        {0, -1, 0, 1100.0f}, {1, 3, 0, 900.0f}, {2, 2, 0, 600.0f}, {1, -3, 0, 300.0f}, {0, -4, 0, 100.0f},
        {0, -1, 0, 20.0f},   {1, 3, 1, 1000.0f}, {2, 2, 1, 500.0f},
    };
    A.meta.section.assign(8, 0);
    A.meta.endDist.assign(8, 0.0f);
    for (int i = 0; i < 64; ++i) { A.rec[i] = evtsys::AtsSigRec{}; A.rec[i].idx = i; }
    for (int i = 0; i < 8; ++i) {
        A.rec[i].type = recs[i].type;
        A.rec[i].chain = recs[i].chain;
        A.rec[i].ev = i;
        A.meta.section[static_cast<size_t>(i)] = recs[i].section;
        A.meta.endDist[static_cast<size_t>(i)] = recs[i].endDist;
    }
    A.rec[5].ac = 4;   // the signal of the next stop station (the original's f5)
    A.atsTop = 0;
    gs.sigChk = 1;
    gs.atsTmp = 9;
    gs.currentTime = 52079;
    evtsys::atsControlFrontTrains(&gs);
    // the front train (934.3 m from the end of leg 1) stands between records 6 (1000 m) and 7 (500 m): record 6 is behind it -> a8 = 4 (stop), record 5 -> 2, record 4 -> 0
    check(A.rec[6].a8 == 4 && A.rec[5].a8 == 2 && A.rec[4].a8 == 0 && A.rec[3].a8 == 0, "the front train sets a8 = 4 / 2 / 0 on the records behind it (original: records 6 / 5 / 4)");
    check(A.rec[7].a8 == 0 && A.rec[0].a8 == 0, "the records ahead of it and the far ones keep a8 = 0");
    // later the front train has left the three legs: every a8 is cleared again
    gs.currentTime = 52400;
    evtsys::atsControlFrontTrains(&gs);
    check(A.rec[6].a8 == 0 && A.rec[5].a8 == 0, "no front train on the three legs: the a8 inputs are cleared");

    // The record form of the handlers: the aspect of the record atsTop stands on.
    gs.diagramIndex = 13;
    A.rec[3].ac = 0; A.rec[3].a8 = 2; A.rec[3].a10 = 0;
    A.atsTop = 3;
    gs.sigChk = 1;
    gs.atsHit = 0;
    EventTagEntry tag{};
    tag.type = 0x24;
    evtsys::setHeisokuEvent(&tag);
    check(gs.sigChk == 0 && gs.atsChk == 1 && gs.atsTmp == 2 && gs.speedLimits.limAts == 45.0f, "setHeisokuEvent: aspect 2 of the record -> atsTmp 2, 45 km/h (the Chuo ATS row)");
    A.rec[3].a8 = 0;
    A.rec[3].ac = 4;
    evtsys::setHeisokuEvent(&tag);
    check(gs.atsTmp == 4 && gs.speedLimits.limAts == 0.0f, "aspect 4 (stop): atsTmp 4, limit 0");
    A.rec[3].ac = 0;
    A.rec[3].a10 = 6;
    A.rec[3].type = 0;
    gs.atsTmp = 7;
    evtsys::setJyounaiEvent(&tag);
    check(gs.atsTmp == 7 && gs.sigChk == 0, "setJyounaiEvent on a record with +0x10 == 6 leaves the restriction alone");

    std::printf("%d checks passed\n", g_checks);
    return 0;
}
