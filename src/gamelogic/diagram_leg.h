// diagram_leg.h - the route (chip) of a diagram: the slice of the diagram's schedule a run of one route covers.
//
// The route-select page ("Normal Mode", graphics/loot_menu.h) offers one chip per route section of the diagram and a last chip for
// the whole route. Get_CopyGameStates (0x1f0790, Ghidra and Binary Ninja) leaves the confirmed chip in dia_status+0x08 (0x6d3638):
// the cursor, or -1 when it stands on the last chip. GameTask then plays only that route: getStnameToAllSt_Route_direct (0x1a1350)
// resolves the route's two ends to rows of the diagram's authored sequence (schedule_ptr_14), and setStationStatus(dia, start row,
// start row, end row + 1, ...) starts the run at the start row and ends it after the end row (GetEndStationMax = end row + 1).
//
// The port builds a run from a DiagramSchedule (its stop list and its authored sequence of stops and passes), so a route is a
// DiagramSchedule holding the rows [start .. end] of both lists. The offsets tell the run where the slice sits in the full diagram:
// the per-station save bytes (the grade of every stop) keep the full table's indices.
#pragma once

#include <vector>

#include "diagram_meta_data.h"
#include "schedule.h"
#include "../graphics/station_int_map.h"

namespace dgf {

// The authored sequence as the schedule-pointer view getStnameToAllSt_Route_direct reads (keys of the rows, -1 past the end).
struct SeqKeysView {
    const std::vector<int>* keys = nullptr;
    int n = 0;
    int key(int i) const { return (keys && i >= 0 && i < n) ? (*keys)[static_cast<size_t>(i)] : -1; }
};

// The route `route` (0..4) of diagram `dia`: the rows [start .. end] of its authored sequence, the stops among them. Returns false
// (and leaves *out alone) when the route does not exist, its ends are not found in the sequence, or an end is not a stop row.
// seqOffset / stopOffset: the first row of the slice in the sequence / in the stop list.
inline bool diagramLeg(const DiagramSchedule& dia, int route, DiagramSchedule* out, int* seqOffset = nullptr,
                       int* stopOffset = nullptr) {
    if (route < 0 || dia.stationSeqKeys.empty()) return false;
    SeqKeysView view;
    view.keys = &dia.stationSeqKeys;
    view.n = static_cast<int>(dia.stationSeqKeys.size());
    int rs = -1, re = -1;
    if (!stint::getStnameToAllStRoute(dia.diagramId, route, view, &rs, &re)) return false;
    if (rs < 0 || re <= rs || re >= view.n) return false;
    const auto modeAt = [&](int i) {
        return (static_cast<size_t>(i) < dia.stationSeqModes.size()) ? dia.stationSeqModes[static_cast<size_t>(i)] : 1;
    };
    if (modeAt(rs) == 0 || modeAt(re) == 0) return false;      // a route runs from a stop to a stop
    int stopsBefore = 0, stopsThrough = 0;                     // stops in rows [0, rs) / [0, re]
    for (int i = 0; i <= re; ++i) {
        if (modeAt(i) != 0) {
            if (i < rs) ++stopsBefore;
            ++stopsThrough;
        }
    }
    if (stopsThrough > static_cast<int>(dia.stops.size()) || stopsThrough - stopsBefore < 2) return false;
    // the stop list must be the authored sequence's stop rows, in order
    for (int i = rs, k = stopsBefore; i <= re; ++i) {
        if (modeAt(i) == 0) continue;
        if (dia.stops[static_cast<size_t>(k)].stationKey != dia.stationSeqKeys[static_cast<size_t>(i)]) return false;
        ++k;
    }
    DiagramSchedule leg = dia;
    leg.stationSeqKeys.assign(dia.stationSeqKeys.begin() + rs, dia.stationSeqKeys.begin() + re + 1);
    // the rows' parallel arrays (the schedule time of day, the +0x1c word) follow the same rows: the run indexes them with the slice's own row
    // number (activeStation), like the keys; the copy of the whole diagram's arrays misaligned them for every slice that starts after row 0.
    if (dia.stationSeqTimes.size() == dia.stationSeqKeys.size())
        leg.stationSeqTimes.assign(dia.stationSeqTimes.begin() + rs, dia.stationSeqTimes.begin() + re + 1);
    if (dia.stationSeqStart.size() == dia.stationSeqKeys.size())
        leg.stationSeqStart.assign(dia.stationSeqStart.begin() + rs, dia.stationSeqStart.begin() + re + 1);
    if (dia.stationSeqCamWords.size() == dia.stationSeqKeys.size())
        leg.stationSeqCamWords.assign(dia.stationSeqCamWords.begin() + rs, dia.stationSeqCamWords.begin() + re + 1);
    leg.stationSeqModes.clear();
    for (int i = rs; i <= re; ++i) leg.stationSeqModes.push_back(modeAt(i));
    leg.stops.assign(dia.stops.begin() + stopsBefore, dia.stops.begin() + stopsThrough);
    leg.startStationKey = leg.stops.front().stationKey;
    leg.endStationKey = leg.stops.back().stationKey;
    if (seqOffset) *seqOffset = rs;
    if (stopOffset) *stopOffset = stopsBefore;
    *out = std::move(leg);
    return true;
}

// The first stop of a leg that is not the diagram's first row carries GetStartTime's row word (timeAdjust, 0x2135d4: "plus this
// word for every row but the first"): beginRunFromDiagram skips it for the slice's first stop, so the caller adds it to the
// departure time of the run's stop 0.
inline int diagramLegStartAdjust(const DiagramSchedule& full, int stopOffset) {
    return (stopOffset > 0 && static_cast<size_t>(stopOffset) < full.stops.size()) ? full.stops[static_cast<size_t>(stopOffset)].timeAdjust : 0;
}

}  // namespace dgf
