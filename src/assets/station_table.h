// station_table.h - the original's runtime station table of a line map, rebuilt from the map's RAIL_TRIG event table.
//
// The original builds it in two steps at setMapData time (setMapData 0x1ed83c):
//   trEvInitMainEventTable 0x1c1adc   walks the route graph from _StartRoute (the map's base start route) with the stage's _CurrentPoint branch
//       bank, collects every event of the table that lies on a visited route (event gate 0, line direction == (GetStageDir() == 1) or selector 0),
//       gives it the forward route-graph distance from {_StartRoute, 0} (RilGetRoutePosDistForword 0x209104) as position and sorts the list
//       ascending by that position (the _EventList of 0x24-byte EVENT_TAG records).
//   trStInitMainStationTable 0x20ed5c groups the list into 0x500-byte station records: the 0x15 events delimit the stations; inside a station
//       the events fill the per-train-length stop slots (types 3..0x12), the pass position (type 2), the stop limit (type 0x15) and the indexed
//       markers (type 0x16). Unfilled slots take the value of the next higher slot (the final fill pass).
// Both decompiles read in Ghidra and Binary Ninja 2026-10-27; the per-line results were checked against the runtime tables of the original
// (tools/lane/orig_route_multi.sh stations.json) in tools/event_list_probe.cpp.
//
// Not ported (no consumer in the station table): the taikou position shift of the first pass of trEvInitMainEventTable (events whose selector
// checkTaikouTrig accepts are moved by RilMoveRoute; those selectors 0xd2..0x130 are not station events), the 0x35..0x4e type rewrite at its end,
// the join-tag expansion (setJoinTag_sub) of the taikou type 5 triggers.
#pragma once

#include <cstdint>
#include <vector>

#include "map_data.h"

namespace dgf {

// One _EventList record (EVENT_TAG, 0x24 bytes): selector-derived type (+0x08), aux id (+0x0c), forward route distance from the start (+0x18),
// and the source RAIL_TRIG (+0x20) reduced to what the station table reads from it (route id and distance, source +0x08 / +0x0c).
struct StationEvent {
    float pos = 0.0f;
    int type = 0;
    int aux = -1;
    int route = -1;
    float dist = 0.0f;
};

// GetStageStationEventGrp 0x1a1190 -> _StationEventTbl_Kaze 0x4dc668 (the bytes read from the ELF): slots[16] are the event types 3..0x12 of the
// per-train-length stop markers (+0x00..+0x3c); +0x44 = 2 (pass position), +0x48 = 0x15 (stop limit), +0x4c = 0x16 (indexed marker), +0x50 = 0x15
// (the station delimiter).
inline constexpr int kStationSlotTypes[16] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18};
inline constexpr int kStationPassType = 2;
inline constexpr int kStationLimitType = 0x15;
inline constexpr int kStationIndexedType = 0x16;
inline constexpr int kStationBoundaryType = 0x15;

// RilGetRoutePosDistForword 0x209104: the forward route-graph distance from `a` to `b` (-1 when b is not reachable). Same route: b.dist - a.dist.
// Else the walk follows RouteTable +0x20 (Alt0) when _CurrentPoint == 0, otherwise the PointPack +4 mask bit (_CurrentPoint - 1): set -> +0x20,
// clear -> +0x24; every hop adds (pointCount - 1) * 1.25 of the route left plus its edge (+0x44 for Alt0, +0x48 for Alt1).
inline float rilRoutePosDistForward(const MapData& map, int currentPoint, int aRoute, float aDist, int bRoute, float bDist) {
    if (aRoute == bRoute) return bDist - aDist;
    float sum = 0.0f;
    int r = aRoute;
    for (size_t guard = 0; guard <= map.routeTable.count; ++guard) {
        if (r < 0 || static_cast<size_t>(r) >= map.routeTable.count) return -1.0f;
        const RouteTableEntry& e = map.routeTable.entries[static_cast<size_t>(r)];
        const float len = static_cast<float>(e.pointCount - 1) * 1.25f;
        int next;
        float edge;
        if (currentPoint == 0) {
            next = e.forwardLinkAlt0;
            edge = e.cantDivA;
        } else {
            const bool bit = (map.pointPack[static_cast<size_t>(r)].forwardBranchMask >> ((currentPoint - 1) & 0xff)) & 1u;
            next = bit ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
            edge = bit ? e.cantDivA : e.cantDivB;
        }
        if (next < 0) return -1.0f;
        sum += len + edge;
        if (next == bRoute) return (bDist - aDist) + sum;
        r = next;
    }
    return -1.0f;
}

// trEvInitMainEventTable 0x1c1adc (the _EventList): stageDir = GetStageDir() (diagram metadata +0x10), currentPoint = GetStagePointBank().
inline std::vector<StationEvent> buildMainEventList(const MapData& map, int stageDir, int currentPoint) {
    std::vector<StationEvent> list;
    const bool dirFlag = stageDir == 1;
    const size_t routeCount = map.routeTable.count;
    std::vector<char> seen(routeCount, 0);
    int route = map.routeTable.baseStartRoute;   // _StartRoute = GetStartRoute() = the first word of the route bin
    const int startRoute = route;
    // Events grouped by route once (the original rescans the whole table per visited route; the order inside a route is the table order).
    std::vector<std::vector<size_t>> byRoute(routeCount);
    for (size_t i = 0; i < map.eventTable.entries.size(); ++i) {
        const RailTrigEntry& r = map.eventTable.entries[i];
        if (r.routeID < 0) break;
        if (static_cast<size_t>(r.routeID) < routeCount) byRoute[static_cast<size_t>(r.routeID)].push_back(i);
    }
    while (route >= 0 && static_cast<size_t>(route) < routeCount && !seen[static_cast<size_t>(route)]) {
        seen[static_cast<size_t>(route)] = 1;
        for (size_t i : byRoute[static_cast<size_t>(route)]) {
            const RailTrigEntry& r = map.eventTable.entries[i];
            if (r.eventGate != 0) continue;
            if (!((r.lineDirection == (dirFlag ? 1 : 0)) || r.selector == 0)) continue;
            if (list.size() >= 2999) break;   // 0xbb7 events at most (the EventList capacity)
            StationEvent e;
            e.type = r.selector;
            e.aux = r.auxTriggerId;
            e.route = r.routeID;
            e.dist = r.dist;
            e.pos = rilRoutePosDistForward(map, currentPoint, startRoute, 0.0f, route, r.dist);
            list.push_back(e);
        }
        const RouteTableEntry& re = map.routeTable.entries[static_cast<size_t>(route)];
        int bitSel = 0;
        if (currentPoint != 0)
            bitSel = ((map.pointPack[static_cast<size_t>(route)].forwardBranchMask >> ((currentPoint - 1) & 0xff)) ^ 1u) & 1u;
        route = bitSel ? re.forwardLinkAlt1 : re.forwardLinkAlt0;
    }
    // The ascending exchange sort of 0x1c1adc (swap when the later pos is smaller; not stable).
    for (size_t i = 0; i + 1 < list.size(); ++i)
        for (size_t j = i + 1; j < list.size(); ++j)
            if (list[j].pos < list[i].pos) std::swap(list[i], list[j]);
    return list;
}

// One station record (0x500 bytes in the original), the fields the stop logic reads.
struct StationRecord {
    float slotPos[21] = {};        // +0x00: stop-marker slots (types 3..0x12 at 0..15; 16..20 only by the fill pass)
    int slotRoute[21];             // +0x6c + k * 0x18 (route id, -1 = none)
    float slotDist[21] = {};       // +0x70 + k * 0x18
    bool slotSet[21] = {};         // the slot got an event of its own type (before the fill)
    float limPos = 0.0f;           // +0x54 (type 0x15)
    int limRoute = -1;             // +0x264
    float limDist = 0.0f;          // +0x268
    float passPos = 0.0f;          // +0x58 (type 2, else the delimiter)
    int passRoute = -1;            // +0x27c
    float passDist = 0.0f;         // +0x280
    bool hasEv4c4 = false;         // +0x4c4 (indexed marker 0 present)
    bool hasEv4ec = false;         // +0x4ec (indexed marker 2 present)
    StationRecord() { for (int k = 0; k < 21; ++k) slotRoute[k] = -1; }
};

// trStInitMainStationTable 0x20ed5c. stageDir 1: the forward walk (a record collects the events up to and including its 0x15 delimiter);
// otherwise the backward walk (a record collects its delimiter and the events after it up to the next delimiter). The list ends of either walk
// leave their stray events in no record.
inline std::vector<StationRecord> buildMainStationTable(const std::vector<StationEvent>& ev, int stageDir) {
    std::vector<StationRecord> recs;
    if (ev.empty()) return recs;
    int boundaryCount = 0;
    for (const StationEvent& e : ev) if (e.type == kStationBoundaryType) ++boundaryCount;
    std::vector<StationRecord> work(static_cast<size_t>(boundaryCount) + 1);   // one spare record for the events past the last delimiter
    auto assign = [&](StationRecord& rec, const StationEvent& e, int& slotCount, int& passCount) {
        for (int k = 0; k < 16; ++k) {
            if (e.type == kStationSlotTypes[k]) {
                rec.slotPos[k] = e.pos;
                rec.slotRoute[k] = e.route;
                rec.slotDist[k] = e.dist;
                rec.slotSet[k] = true;
                ++slotCount;
            }
        }
        if (e.type == kStationPassType) {
            ++passCount;
            rec.passPos = e.pos;
            rec.passRoute = e.route;
            rec.passDist = e.dist;
        }
        if (e.type == kStationLimitType) {
            rec.limPos = e.pos;
            rec.limRoute = e.route;
            rec.limDist = e.dist;
        }
        if (e.type == kStationIndexedType) {
            if (e.aux == 0) rec.hasEv4c4 = true;
            if (e.aux == 2) rec.hasEv4ec = true;
        }
    };
    auto closeStation = [&](StationRecord& rec, const StationEvent& e, int& slotCount, int& passCount) {
        if (slotCount == 0) {
            rec.slotPos[15] = e.pos;
            rec.slotRoute[15] = e.route;
            rec.slotDist[15] = e.dist;
        }
        if (passCount == 0) {
            rec.passPos = e.pos;
            rec.passRoute = e.route;
            rec.passDist = e.dist;
        }
        slotCount = 0;
        passCount = 0;
    };
    int finished = 0;
    int slotCount = 0, passCount = 0;
    if (stageDir == 1) {
        size_t cur = 0;
        for (size_t i = 0; i < ev.size(); ++i) {
            const StationEvent& e = ev[i];
            if (cur >= work.size()) break;
            assign(work[cur], e, slotCount, passCount);
            if (e.type == kStationBoundaryType) {
                closeStation(work[cur], e, slotCount, passCount);
                ++cur;
                ++finished;
            }
        }
    } else {
        long cur = static_cast<long>(boundaryCount) - 1;
        for (size_t n = 0; n < ev.size(); ++n) {
            const StationEvent& e = ev[ev.size() - 1 - n];
            if (cur < 0) break;   // records before the first one are not in the table
            assign(work[static_cast<size_t>(cur)], e, slotCount, passCount);
            if (e.type == kStationBoundaryType) {
                closeStation(work[static_cast<size_t>(cur)], e, slotCount, passCount);
                --cur;
                ++finished;
            }
        }
    }
    // The fill pass: from slot 20 down to 0 an empty slot takes the nearest higher slot's value (limit marker for the top ones).
    auto fill = [&](StationRecord& r) {
        float curPos = r.limPos;
        int curRoute = r.limRoute;
        float curDist = r.limDist;
        for (int s = 20; s >= 0; --s) {
            if (r.slotPos[s] == 0.0f) {
                r.slotPos[s] = curPos;
                r.slotRoute[s] = curRoute;
                r.slotDist[s] = curDist;
            } else {
                curPos = r.slotPos[s];
                curRoute = r.slotRoute[s];
                curDist = r.slotDist[s];
            }
        }
    };
    const int count = finished;
    if (stageDir == 1) {
        for (int k = 0; k < count; ++k) { fill(work[static_cast<size_t>(k)]); recs.push_back(work[static_cast<size_t>(k)]); }
    } else {
        // backward walk: finished records are the top `count` ones counted down from index boundaryCount - 1; the table index is the
        // record number itself (records before the first delimiter do not exist)
        for (int k = 0; k < boundaryCount; ++k) { fill(work[static_cast<size_t>(k)]); recs.push_back(work[static_cast<size_t>(k)]); }
    }
    return recs;
}

// trStGetStationStopPos / trStGetStationStopRoutePos 0x20fee4 / 0x20ffac, the plain branch (the join branch with _StationList.train_max == 1 and
// the indexed markers is not ported): scan the slots from 20 down while trainMax <= the examined index; the selected slot is the last examined one
// holding a positive position. Returns the slot index (0-based).
inline int stationStopSlot(const StationRecord& r, int trainMax) {
    int c = 0x15, best = 0;
    for (;;) {
        const int idx = c - 1;
        const int sel = (r.slotPos[idx] <= 0.0f) ? best : c;
        best = sel;
        if (trainMax > idx) return sel - 1 < 0 ? 0 : sel - 1;
        if (idx == 1) return sel - 1 < 0 ? 0 : sel - 1;
        c = idx;
    }
}

}  // namespace dgf
