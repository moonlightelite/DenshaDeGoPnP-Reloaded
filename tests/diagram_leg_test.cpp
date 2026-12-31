// diagram_leg_test.cpp - the route (chip) of a diagram as a schedule slice (gamelogic/diagram_leg.h): the rows
// getStnameToAllSt_Route_direct (0x1a1350) selects out of the diagram's authored sequence, against the original's readout at the
// Yamanote 01 boundaries {7, 17, 0, 7, -1} (Osaki -> key 17 -> key 0 -> Osaki; tests/station_int_route_test.cpp: route 0 = rows 0..10,
// route 1 = 10..22, route 2 = 22..29 of the 30 records) and the structural invariants over every shipped diagram.
#include <cstdio>
#include <vector>

#include "gamelogic/diagram_leg.h"
#include "gamelogic/menu_flow.h"
#include "gamelogic/schedule.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

int main() {
    const std::vector<DiagramSchedule>& all = lineSchedules(0);
    const DiagramSchedule* y01 = findDiagram(all, 1);
    CHECK(y01 != nullptr && y01->stops.size() == 30, "Yamanote 01: 30 stops");
    if (!y01) return 1;

    // ── Yamanote 01: the three routes of {7, 17, 0, 7, -1} ──
    {
        DiagramSchedule leg;
        int seq = -1, stop = -1;
        CHECK(diagramLeg(*y01, 0, &leg, &seq, &stop), "route 0 exists");
        CHECK(seq == 0 && stop == 0 && leg.stops.size() == 11 && leg.stationSeqKeys.size() == 11, "route 0: rows 0..10 (11 stops)");
        CHECK(leg.startStationKey == 7 && leg.endStationKey == 17 && leg.stops.front().stationKey == 7 && leg.stops.back().stationKey == 17,
              "route 0: Osaki (7) -> key 17");
        CHECK(leg.diagramId == 1 && leg.stops.front().hour == y01->stops.front().hour, "the slice keeps the diagram id and the schedule rows");

        CHECK(diagramLeg(*y01, 1, &leg, &seq, &stop), "route 1 exists");
        CHECK(seq == 10 && stop == 10 && leg.stops.size() == 13 && leg.startStationKey == 17 && leg.endStationKey == 0,
              "route 1: rows 10..22, key 17 -> key 0");
        CHECK(leg.stops[0].hour == y01->stops[10].hour && leg.stops[0].minute == y01->stops[10].minute, "route 1 starts at the row 10 time");
        // the original's game clock at the start of chip 1 of Yamanote 01 (tools/lane/orig_submenu_capture.sh sm5): 53780 = 14:56:20, the
        // next stop's scheduled arrival 53940 = 14:59:00 (the shipped record's arrival time; the hand-typed table said 14:56:30)
        CHECK(stopScheduledSeconds(leg.stops[0]) == 53780 && stopScheduledSeconds(leg.stops[1]) == 53940,
              "route 1 of Yamanote 01 starts the clock at 14:56:20, the next stop at 14:59:00");

        // the rows' parallel arrays follow the slice (the run indexes them with its own row number): row 0 of the slice = row 10 of the diagram
        CHECK(leg.stationSeqTimes.size() == leg.stationSeqKeys.size() || y01->stationSeqTimes.empty(), "route 1: the schedule times follow the sliced keys");
        CHECK(y01->stationSeqTimes.empty() || (leg.stationSeqTimes.front() == y01->stationSeqTimes[10] && leg.stationSeqTimes.back() == y01->stationSeqTimes[22]),
              "route 1: slice row 0 / last = the diagram's row 10 / 22 time");

        CHECK(diagramLeg(*y01, 2, &leg, &seq, &stop), "route 2 exists");
        CHECK(seq == 22 && stop == 22 && leg.stops.size() == 8 && leg.startStationKey == 0 && leg.endStationKey == 7,
              "route 2: rows 22..29, key 0 -> the SECOND Osaki");
        CHECK(!diagramLeg(*y01, 3, &leg), "route 3: the slot after it is -1");
        CHECK(!diagramLeg(*y01, -1, &leg), "route -1 is the whole diagram (no slice)");
        CHECK(diagramLegStartAdjust(*y01, 10) == y01->stops[10].timeAdjust && diagramLegStartAdjust(*y01, 0) == 0,
              "GetStartTime adds the row word for every row but the first");
    }

    // ── the in-game clock at the start of a chip run (InitTimeCtl 0x213630, start branch param != -1: clock = the row's scheduled time + time_adjust_seconds_08) ──
    // The original's `secs` (game_status+0x314) during the departure intro of the flows of /code/agent_refs/menus_orig/fr_y1c1 / fr_t1c2 / fr_o6c1 (the
    // frame_probe logs; chip 0 starts have no adjust): Yamanote row 1 chip 1 53840, Tokaido row 1 chip 2 41520, Osaka row 6 chip 1 17290.
    {
        struct Case { int line, row, chip, secs; };
        const Case cases[] = {{0, 1, 1, 53840}, {3, 1, 2, 41520}, {2, 6, 1, 17290}};
        for (const Case& c : cases) {
            const DiagramSchedule* fp = diagramForCursor(c.line, c.row);   // the menu row's diagram (the list's cursor)
            if (!fp) { CHECK(false, "the line has the row"); continue; }
            const DiagramSchedule& full = *fp;
            DiagramSchedule leg;
            int seq = 0, stop = 0;
            if (!diagramLeg(full, c.chip, &leg, &seq, &stop)) { CHECK(false, "the chip is a playable slice"); continue; }
            std::printf("line %d row %d (diagram %d) chip %d: stop offset %d scheduled %d + adjust %d (the original's start clock %d)\n", c.line, c.row, full.diagramId, c.chip,
                        stop, stopScheduledSeconds(leg.stops[0]), diagramLegStartAdjust(full, stop), c.secs);
            CHECK(stopScheduledSeconds(leg.stops[0]) + diagramLegStartAdjust(full, stop) == c.secs,
                  "the start clock of a chip run is the first row's scheduled time plus its time adjust (the original's secs during the intro)");
        }
    }

    // ── every shipped diagram: the routes tile the diagram and every slice is a self-consistent schedule ──
    int diagrams = 0, routes = 0, unplayable = 0;
    for (const DiagramSchedule& d : all) {
        ++diagrams;
        int count = 0;
        while (count < 6 && kDiagramRouteBoundary[d.diagramId][count] != -1) ++count;
        for (int route = 0; route + 1 < count; ++route) {
            DiagramSchedule leg;
            int seq = 0, stop = 0;
            if (!diagramLeg(d, route, &leg, &seq, &stop)) {
                // a boundary the diagram's sequence does not contain (or a pass row): reported, the host falls back to the whole diagram
                std::printf("note: diagram %d route %d has no slice\n", d.diagramId, route);
                ++unplayable;
                continue;
            }
            ++routes;
            CHECK(leg.stops.size() >= 2 && leg.stationSeqKeys.size() >= leg.stops.size() &&
                  leg.stationSeqKeys.size() == leg.stationSeqModes.size(), "a slice has two or more stops and a parallel sequence");
            CHECK(leg.stops.front().stationKey == leg.stationSeqKeys.front() && leg.stops.back().stationKey == leg.stationSeqKeys.back(),
                  "a slice runs from a stop row to a stop row");
            CHECK(stop + static_cast<int>(leg.stops.size()) <= static_cast<int>(d.stops.size()), "the slice lies inside the stop list");
        }
    }
    std::printf("%d diagrams, %d route slices, %d routes without a slice\n", diagrams, routes, unplayable);
    CHECK(routes > 0, "slices were built");

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("PASS\n");
    return 0;
}
