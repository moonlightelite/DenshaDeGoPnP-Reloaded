// station_int_route_test.cpp - the RANGE of the departure intro's route-map panel (graphics/station_int_map.h) against the
// original: InitStationInt 0x1d80a4 takes the route of dia_status+0x08 (0x6d3638) through getStnameToAllSt_Route_direct
// 0x1a1350 and the metadata slots +0x20..+0x34 (kDiagramRouteBoundary); the route comes from Get_CopyGameStates 0x1f0790 with the
// route menu's cursor at inLootMenu's 0 (Ghidra and Binary Ninja read side by side). Original readouts at the Osaki start of
// Yamanote 01 (tools/lane/orig_intro_capture.sh, orig_intro_in2_shots.log): dia04 1, dia08 0, stationIntMode 0, MaxDispStation 11,
// startStation 0, endStation 10, nowStation 0, nextStation 1, DispLineNo 0, DispDiaNo 1. The reveal end (DispStationInt 0x1d8218:
// stIntMapCnt wraps at (MaxDispStation + 8) * 0x1e - 2; CheckStartStationInt 0x1d85e4 mode 0 needs DispEndFlg > 1) is from the
// decompiles: the original's logs stop at stIntMapCnt 193.
#include <cstdint>
#include <cstdio>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/schedule.h"
#include "graphics/station_int_map.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

static bool loadRun(int dia) {
    const DiagramSchedule* d = findDiagram(lineSchedules(0), dia);
    if (!d) return false;
    gs.diagramIndex = dia;
    gs.runStationSeqKeys = d->stationSeqKeys;
    gs.runStationSeqMode = d->stationSeqModes;
    return true;
}

// One departure intro from OpenStationInt on: per frame the startMapFunc gate (CheckStartStationInt, mainMap) runs before
// DispStationInt (GameTask's draw list). Returns the frame (1 = the OpenStationInt frame) whose gate first returns true.
struct Reveal { int openFrame = 0; int end1 = 0; int end2 = 0; int gate = 0; };
static Reveal runReveal(int limit) {
    Reveal r;
    gs.stIntDispMode = 1;                                // OpenStationInt 0x1d7de0
    for (int f = 1; f <= limit; ++f) {
        const bool gate = CheckStartStationInt();
        stint::dispStationInt(gs);
        if (!r.gate && gate) r.gate = f;
        if (!r.openFrame && gs.stIntDispMode == 2) r.openFrame = f;
        if (!r.end1 && gs.dispEndFlg >= 1) r.end1 = f;
        if (!r.end2 && gs.dispEndFlg >= 2) r.end2 = f;
        if (r.gate) break;
    }
    return r;
}

int main() {
    nativeGameSession() = &gs;                           // CheckStartStationInt reads the session; no sprite ledger (entry1 null)
    const stint::State& m = stint::st();

    // ── 1. dia_status+0x08 at the run start: route 0 unless the diagram has a single route ──
    CHECK(stint::defaultDiaRoute(0) == -1, "tutorial 00 {7, 8, -1}: one route -> -1 (the whole diagram)");
    CHECK(stint::defaultDiaRoute(1) == 0, "Yamanote 01 {7, 17, 0, 7, -1}: route 0 (readout dia08 = 0)");
    CHECK(stint::defaultDiaRoute(3) == -1, "Yamanote 03 {7, 8, -1}: -1");
    CHECK(stint::defaultDiaRoute(44) == 0, "Tokaido 44 (five slots): route 0");

    // ── 2. getStnameToAllSt_Route_direct on the Yamanote 01 schedule (7..28, 0..7: 30 records) ──
    CHECK(loadRun(1), "Yamanote 01 schedule");
    CHECK(gs.runStationSeqKeys.size() == 30 && gs.runStationSeqKeys.front() == 7 && gs.runStationSeqKeys[10] == 17 &&
          gs.runStationSeqKeys[22] == 0 && gs.runStationSeqKeys.back() == 7, "the port's A01 keys are the ELF's schedule_ptr_14");
    {
        const stint::Sched sc = stint::sched(gs);
        int p = -2, n = -2;
        CHECK(stint::getStnameToAllStRoute(1, 0, sc, &p, &n) && p == 0 && n == 10, "route 0: Osaki (0) .. key 17 (10)");
        CHECK(stint::getStnameToAllStRoute(1, 1, sc, &p, &n) && p == 10 && n == 22, "route 1: key 17 (10) .. key 0 (22)");
        CHECK(stint::getStnameToAllStRoute(1, 2, sc, &p, &n) && p == 22 && n == 29, "route 2: key 0 .. the SECOND Osaki (29)");
        CHECK(stint::getStnameToAllStRoute(1, -1, sc, &p, &n) && p == 0 && n == -1, "route -1: 0 / -1, true");
        CHECK(!stint::getStnameToAllStRoute(1, 3, sc, &p, &n) && p == 29 && n == -1, "route 3: slot 4 is -1 -> next -1, false");
    }

    // ── 3. InitStationInt, first leg (stationStat+8 = 0), route 0 = the original's readout ──
    gs.activeStation = 0;
    gs.gameCondition = 0;
    gs.diaStatus08 = stint::defaultDiaRoute(1);
    stint::initStationInt(gs, /*departureIntro=*/true);
    CHECK(gs.stationIntMode == 0, "first leg: stationIntMode 0");
    CHECK(m.maxDisp == 11 && m.startStation == 0 && m.endStation == 10, "route 0: MaxDispStation 11, startStation 0, endStation 10");
    CHECK(m.nowStation == 0 && m.nextStation == 1, "nowStation 0, nextStation 1");
    CHECK(m.dispLine == 0 && m.dispDia == 1, "DispLineNo 0, DispDiaNo 1");
    CHECK(gs.stIntDispMode == 0 && gs.dispEndFlg == 0 && gs.routeDispCnt == 0 && m.mapCnt == 0 && m.openCnt == 0,
          "InitStatonInt2 resets the panel counters");
    {
        // the items revealed: dots of the 11 route keys get ordinals 0..10, the other dots stay hidden (100)
        int shown[64] = {};
        int hidden = 0, maxOrd = -1;
        const stint::MapItem* it = m.items[0];
        for (int k = 0; k < stint::kItemCount[0]; ++k) {
            const int tex = it[k].tex;
            const bool dot = (static_cast<uint32_t>(tex - 0x303) <= 3u) || (static_cast<uint32_t>(tex - 0x2e0) <= 1u);
            if (!dot) continue;
            if (it[k].ord == 100) { ++hidden; continue; }
            if (it[k].ord >= 0 && it[k].ord < 64) ++shown[it[k].ord];
            if (it[k].ord > maxOrd) maxOrd = it[k].ord;
        }
        CHECK(maxOrd == 10, "route 0: the last dot ordinal is 10");
        for (int o = 0; o <= 10; ++o) CHECK(shown[o] >= 1, "route 0: one dot per ordinal 0..10");
        CHECK(hidden > 0, "route 0: the dots outside the route stay hidden");
    }

    // the reveal: the panel opens in 52 frames, stIntMapCnt wraps at (11 + 8) * 30 - 2 = 568 (DispEndFlg 1) and again 569
    // frames later (DispEndFlg 2); the gate sees it on the next frame.
    {
        const Reveal r = runReveal(4000);
        CHECK(r.openFrame == 52, "the panel is open (StIntDispMode 2) on frame 52");
        CHECK(r.end1 == 619, "route 0: DispEndFlg 1 on frame 619");
        CHECK(r.end2 == 1188, "route 0: DispEndFlg 2 on frame 1188");
        CHECK(r.gate == 1189, "route 0: CheckStartStationInt true on frame 1189");
        std::printf("route 0 reveal: open %d, DispEndFlg 1 at %d, 2 at %d, gate %d\n", r.openFrame, r.end1, r.end2, r.gate);
    }

    // ── 4. the whole diagram (dia_status+0x08 = -1): 30 stops, the old range ──
    gs.diaStatus08 = -1;
    stint::initStationInt(gs, true);
    CHECK(gs.stationIntMode == 0, "whole diagram: stationIntMode 0");
    // a == b == 7 (the loop): InitStatonInt2 0x1d7e04's walk sets startStation on EVERY record of key a (Ghidra
    // `if (iVar5 == param_3) startStation = iVar11`, Binary Ninja `startStation_1 = startStation_3`), so the loop's second
    // Osaki (29) is the start; the walk ends there too.
    CHECK(m.maxDisp == 30 && m.startStation == 29 && m.endStation == 29, "route -1: MaxDispStation 30, start 29, end 29");
    {
        const Reveal r = runReveal(4000);
        CHECK(r.end2 == 52 + 2 * ((30 + 8) * 30 - 2) && r.gate == r.end2 + 1, "whole diagram: DispEndFlg 2 on frame 2328");
        std::printf("whole diagram reveal: DispEndFlg 2 at %d, gate %d\n", r.end2, r.gate);
    }

    // ── 5. later legs (stationIntMode 1) and the other routes ──
    gs.diaStatus08 = 0;
    gs.activeStation = 3;
    stint::initStationInt(gs, true);
    CHECK(gs.stationIntMode == 1 && m.nowStation == 3 && m.nextStation == 4 && m.maxDisp == 11 && m.endStation == 10,
          "route 0, leg from index 3: mode 1, nowStation 3, nextStation 4");
    gs.diaStatus08 = 2;
    gs.activeStation = 22;
    stint::initStationInt(gs, true);
    CHECK(gs.stationIntMode == 0, "route 2 starting on its first key: mode 0 (0x1d81f0)");
    CHECK(m.startStation == 22 && m.endStation == 29 && m.maxDisp == 8 && m.nowStation == 0 && m.nextStation == 1,
          "route 2: 22 .. 29, 8 stops");
    gs.activeStation = 25;
    stint::initStationInt(gs, true);
    CHECK(gs.stationIntMode == 1 && m.nowStation == 3 && m.nextStation == 4, "route 2, leg from index 25: nowStation 3");

    // ── 6. the game-over prompt (GameCondition bit 9) keeps mode 2; the departure intro ignores the bit ──
    gs.diaStatus08 = 0;
    gs.activeStation = 0;
    gs.gameCondition = GameCond::GAME_OVER;
    stint::initStationInt(gs, false);
    CHECK(gs.stationIntMode == 2 && m.maxDisp == 11, "game over: mode 2 on the route's range");
    stint::initStationInt(gs, true);
    CHECK(gs.stationIntMode == 0, "retry intro: mode 0");
    gs.gameCondition = 0;

    // ── 7. a schedule with pass records (Chuo 13 = B02 {0, 10, 19, 31}): MaxDispStation counts the stops only ──
    CHECK(loadRun(13), "Chuo 13 schedule");
    gs.diaStatus08 = stint::defaultDiaRoute(13);
    gs.activeStation = 0;
    stint::initStationInt(gs, true);
    CHECK(gs.diaStatus08 == 0 && m.startStation == 0 && m.endStation == 10 && m.maxDisp == 5 && m.dispLine == 1,
          "Chuo 13 route 0: records 0 .. 10, 5 stops (keys 0 1 2 6 10)");

    if (failures == 0) std::printf("[PASS] station_int_route_test\n");
    return failures == 0 ? 0 : 1;
}
