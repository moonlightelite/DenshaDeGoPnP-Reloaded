// run_stations.h - the stop markers of a diagram run on the Chuo / Osaka / Tokaido maps, from the original's station table.
//
// The line-level heuristic of loadLineAssets (the sorted sel-0x15 positions of BOTH track directions, a 100 m dedup, key k = k-th position) puts
// most runs on the wrong platform with wrong leg lengths (the route audit: Chuo diagram 13 starts at Yoyogi's platform 799.5 m before a stop where
// the original stands at Tokyo with Kanda 1181.944 m ahead). The original gives every schedule row its station ID, takes that station's record
// from the station table (station_table.h) and stops at the record's marker for the train length:
//   * initGameData 0x1a078c: chain row r of a diagram = station ID start + r (direction 1) or start - r (direction 0) of the diagram's metadata
//     (diagram_segments.h; the rows of a multi-segment diagram continue over its segments);
//   * setGameData 0x1a0cd0: the start station is the first row's ID (trStStationNameToID 0x20ece8 is the identity), trainMax =
//     getTrainLen_direct's car count (setStationTrainMax 0x20ec2c);
//   * trStInitMainStation 0x210780: a stop row (schedule mode 1..3) uses trStGetStationStopPos / RoutePos (slot of trainMax), a pass row the
//     record's pass marker (+0x58 / +0x27c).
// Verified against the runtime records of the original (tools/event_list_probe.cpp, station_table.h): all records of the Chuo (3 diagrams, both
// directions), Tokaido (2) and Osaka (2) runs captured identical.
#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../gamelogic/diagram_meta_data.h"
#include "../gamelogic/diagram_segments.h"
#include "../gamelogic/schedule.h"
#include "../gamelogic/stage_data.h"
#include "map_data.h"
#include "station_table.h"
#include "train_model.h"

namespace dgf {

// The authored map-data directory of a diagram, derived from its stage-data archive list [0] (the model archive: "YamanoteBModel.aar" encodes the
// areapac variant YamanoteB -> yamanoteb_d/_n); "" outside the corpus. Osaka ships two pack directories that both carry OsakaModel.aar, so the
// stage row picks one: rows 8/9 (DGF_StageDataTable +0x48 -> OSAKAA_D_IDList) = osakaa_*, rows 6/7 (OSAKAB_D_IDList) = osakab_* (Ghidra struct
// DGF_StageDataTable; BN GetStageMapDatFile reads the same row). The scene atlas selection reads the same list, so map and scene agree.
// The game-data record of segment `seg` of a diagram (gameDataAll[i] and its +0x20 links, initGameData 0x1a078c); nullptr past the last segment.
inline const GameDataRec* diagramSegmentRec(int diagramId, int seg) {
    if (diagramId < 0 || diagramId >= kDiagramCountStage || seg < 0) return nullptr;
    int idx = kGameDataRoot[diagramId];
    for (int s = 0; s < seg && idx >= 0; ++s) idx = kGameDataRecs[idx].next_index;
    return idx >= 0 ? &kGameDataRecs[idx] : nullptr;
}

// The map directory of segment `seg` (each segment's game data carries its own stage-data rows, +0x0c day / +0x10 night: the segments of Yamanote 1 / 4 / 5 / 9 / 10 and of
// the multi-segment Osaka diagrams play on two different maps, changeLoadMap 0x1ee3a8 readMode 1 reads the second one at the segment change).
inline std::string segmentMapDirName(int diagramId, int seg) {
    const GameDataRec* gd = diagramSegmentRec(diagramId, seg);
    if (!gd) return {};
    const int mode = stageTimeModeForDiagram(diagramId);
    const int row = stageRowFor(*gd, mode);
    const char* const* list = stageArchiveList(row);
    if (!list || !list[0]) return {};
    std::string model = archiveBaseName(list[0]);
    const std::string suffix = "Model.aar";
    if (model.size() <= suffix.size() || model.compare(model.size() - suffix.size(), suffix.size(), suffix) != 0) return {};
    std::string base = model.substr(0, model.size() - suffix.size());
    for (auto& c : base) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (base == "chuo") base = "chuoa";  // the shipped dir is chuoa_d/n
    if (base == "osaka") {
        if (row == 8 || row == 9) base = "osakaa";
        else if (row == 6 || row == 7) base = "osakab";
    }
    return base + (mode == 1 ? "_n" : "_d");
}

inline std::string diagramMapDirName(int diagramId) { return segmentMapDirName(diagramId, 0); }

// The stage archive list of segment `seg` (entry [0] the map model archive, [1..] the scene texture atlases): the list its map read hands to the archive engine.
inline const char* const* segmentArchiveList(int diagramId, int seg) {
    const GameDataRec* gd = diagramSegmentRec(diagramId, seg);
    if (!gd) return nullptr;
    return stageArchiveList(stageRowFor(*gd, stageTimeModeForDiagram(diagramId)));
}

struct RunStationMarker {
    int key = -1;          // the schedule row's station key
    int id = -1;           // station ID (record index of the station table of the row's segment)
    bool stop = false;     // the row's mode (stop: the train-length slot, pass: the pass marker)
    float pos = 0.0f;      // route-graph metres from the base start route of the row's segment map (the original's _EventList position)
    int route = -1;        // marker route id (in the row's segment map)
    float dist = 0.0f;     // marker distance on the route
    int segment = 0;       // the row's segment of the diagram (initGameData's stAllData word 2)
    float framePos = 0.0f; // pos in the run's continuous frame: the metres of the segment's table plus the segment's frame offset (see below)
    // The first row of a segment k > 0 (the seam): its stop as the PREVIOUS segment's table has it (the record of the first station ID past the previous
    // segment's rows, which getScheduleToStNo answers with this row's schedule through stChainData [k-1]), in the previous segment's map: the position the
    // train drives to before the segment change. vRoute < 0 on every other row.
    int vRoute = -1;
    float vDist = 0.0f;
    float vPos = 0.0f;
};

// initGameData 0x1a078c: the chain rows of a diagram (rows of consecutive segments follow each other; at most 0x20 rows): the station ID and the segment
// (stAllData word 1 / word 2) of every row.
struct ChainRow {
    int id = -1;
    int seg = 0;
};

inline std::vector<ChainRow> diagramChainRows(int diagramId) {
    std::vector<ChainRow> out;
    if (diagramId < 0 || diagramId >= kDiagramCount) return out;
    const int segCount = kDiagramSegmentCount[diagramId];
    int rows = 0;
    for (int s = 0; s < segCount && s < kDiagramSegmentMax; ++s) {
        const DiagramSegment& g = kDiagramSegments[diagramId][s];
        const bool hasNext = s + 1 < segCount;
        const int boundary = hasNext ? g.boundary : -1;
        if (g.direction == 1) {
            const int n = (g.end - g.start) + (hasNext ? 0 : 1);
            if (n > 0 && rows != boundary) {
                for (int j = 0;;) {
                    out.push_back({g.start + j, s});
                    ++j;
                    rows = static_cast<int>(out.size());
                    if (j == n || rows == boundary) break;
                }
            }
        } else {
            const int n = g.start - g.end;
            if (n >= 0 && boundary < rows + n) {
                const int rows0 = rows;
                for (int j = 0;;) {
                    out.push_back({g.start - j, s});
                    ++j;
                    rows = static_cast<int>(out.size());
                    if (j == n + 1) break;
                    if (!(boundary < (rows0 + n) - j)) break;
                }
            }
        }
        if (rows > 0x20) break;
    }
    return out;
}

inline std::vector<int> diagramChainStationIds(int diagramId) {
    std::vector<int> ids;
    for (const ChainRow& r : diagramChainRows(diagramId)) ids.push_back(r.id);
    return ids;
}

// The markers of the diagram's rows (parallel to dia.stationSeqKeys), one map per segment (maps[s] = the map data of segmentMapDirName(diagram, s)).
// Each segment has its own station table (trEvInitMainEventTable + trStInitMainStationTable of the segment's map, direction and point bank:
// changeLoadMap 0x1ee3a8 readMode 2 / 1 re-reads GetStagePointBank, setEvent and trStInitMainStation at the segment change). The train drives from the
// last row of a segment to the seam stop (the record past the segment's rows, `v*` of the seam row's marker), stops there, and the segment change
// re-seats it at the first station of the next segment in the next segment's map: the continuous run frame (framePos) puts the seam stop of the
// previous table and the first row of the next table on one position (the segment's frame offset). False when the diagram is not covered: segments of
// different directions, a row count that differs from the chain, an ID outside the table, an empty marker or a frame that does not advance along the
// travel direction.
inline bool buildRunStationMarkersSegments(const std::vector<const MapData*>& maps, const DiagramSchedule& dia, int lineId, std::vector<RunStationMarker>& out,
                                           int* trainMaxOut = nullptr) {
    out.clear();
    const int g = dia.diagramId;
    if (g < 0 || g >= kDiagramCount) return false;
    const int segCount = kDiagramSegmentCount[g];
    if (segCount < 1 || segCount > kDiagramSegmentMax || static_cast<int>(maps.size()) < segCount) return false;
    const std::vector<ChainRow> rows = diagramChainRows(g);
    if (rows.empty() || rows.size() != dia.stationSeqKeys.size() || dia.stationSeqModes.size() != rows.size()) return false;
    const int dir = kDiagramSegments[g][0].direction;
    for (int s = 1; s < segCount; ++s)
        if (kDiagramSegments[g][s].direction != dir) return false;
    const int ordinal = diagramLineOrdinal(g);
    const OriginalTrainFormation form = originalTrainFormation(lineId, ordinal);
    if (form.carCount == 0) return false;
    const int trainMax = static_cast<int>(form.carCount);
    if (trainMaxOut != nullptr) *trainMaxOut = trainMax;
    std::vector<std::vector<StationRecord>> recs(static_cast<size_t>(segCount));
    for (int s = 0; s < segCount; ++s) {
        if (maps[static_cast<size_t>(s)] == nullptr) return false;
        const DiagramSegment& seg = kDiagramSegments[g][s];
        recs[static_cast<size_t>(s)] = buildMainStationTable(buildMainEventList(*maps[static_cast<size_t>(s)], seg.direction, seg.bank), seg.direction);
    }
    const auto place = [&](const StationRecord& rec, bool stop, float& pos, int& route, float& dist) {
        if (stop) {
            const int slot = stationStopSlot(rec, trainMax);
            pos = rec.slotPos[slot];
            route = rec.slotRoute[slot];
            dist = rec.slotDist[slot];
        } else {
            pos = rec.passPos;
            route = rec.passRoute;
            dist = rec.passDist;
        }
    };
    float offset = 0.0f;   // the frame offset of the current segment
    for (size_t r = 0; r < rows.size(); ++r) {
        const int s = rows[r].seg;
        const std::vector<StationRecord>& tab = recs[static_cast<size_t>(s)];
        if (rows[r].id < 0 || static_cast<size_t>(rows[r].id) >= tab.size()) { out.clear(); return false; }
        RunStationMarker m;
        m.key = dia.stationSeqKeys[r];
        m.id = rows[r].id;
        m.stop = dia.stationSeqModes[r] != 0;
        m.segment = s;
        place(tab[static_cast<size_t>(m.id)], m.stop, m.pos, m.route, m.dist);
        if (m.route < 0) { out.clear(); return false; }
        if (r > 0 && s != rows[r - 1].seg) {
            // the seam: the previous segment's table at the first station ID past its rows (stChainData [s-1] answers that ID with this row)
            const int vId = rows[r - 1].id + (dir == 1 ? 1 : -1);
            const std::vector<StationRecord>& prev = recs[static_cast<size_t>(s - 1)];
            if (vId < 0 || static_cast<size_t>(vId) >= prev.size()) { out.clear(); return false; }
            place(prev[static_cast<size_t>(vId)], m.stop, m.vPos, m.vRoute, m.vDist);
            if (m.vRoute < 0) { out.clear(); return false; }
            offset = (out.back().framePos - out.back().pos) + m.vPos - m.pos;   // the previous segment's offset carried to the seam stop, then to this table
        }
        m.framePos = m.pos + offset;
        if (r > 0) {
            const float d = m.framePos - out.back().framePos;
            if (dir == 1 ? d <= 0.0f : d >= 0.0f) { out.clear(); return false; }
        }
        out.push_back(m);
    }
    return true;
}

// One-segment diagrams: the markers of the diagram's rows on one map.
inline bool buildRunStationMarkers(const MapData& map, const DiagramSchedule& dia, int lineId, std::vector<RunStationMarker>& out, int* trainMaxOut = nullptr) {
    out.clear();
    const int g = dia.diagramId;
    if (g < 0 || g >= kDiagramCount || kDiagramSegmentCount[g] != 1) return false;
    return buildRunStationMarkersSegments({&map}, dia, lineId, out, trainMaxOut);
}

// The markers of a route (chip) run (gamelogic/diagram_leg.h): the run plays the rows [seqOffset, seqOffset + sliceKeys.size()) of the diagram's
// authored sequence. The original builds its station table for the whole diagram (initGameData 0x1a078c fills the chain rows of the diagram,
// trStInitMainStationTable the records of the map), so the markers are those of the whole diagram's rows restricted to the slice; the key of
// every row must agree with the slice's own (a slice that is not a run of the sequence is not covered).
inline bool buildRunStationMarkersSliceSegments(const std::vector<const MapData*>& maps, const DiagramSchedule& diaFull, int lineId, int seqOffset,
                                                const std::vector<int>& sliceKeys, std::vector<RunStationMarker>& out, int* trainMaxOut = nullptr) {
    out.clear();
    std::vector<RunStationMarker> all;
    if (!buildRunStationMarkersSegments(maps, diaFull, lineId, all, trainMaxOut)) return false;
    if (seqOffset < 0 || sliceKeys.empty() || static_cast<size_t>(seqOffset) + sliceKeys.size() > all.size()) return false;
    for (size_t i = 0; i < sliceKeys.size(); ++i)
        if (all[static_cast<size_t>(seqOffset) + i].key != sliceKeys[i]) return false;
    out.assign(all.begin() + seqOffset, all.begin() + seqOffset + static_cast<std::ptrdiff_t>(sliceKeys.size()));
    return true;
}

inline bool buildRunStationMarkersSlice(const MapData& map, const DiagramSchedule& diaFull, int lineId, int seqOffset, const std::vector<int>& sliceKeys,
                                        std::vector<RunStationMarker>& out, int* trainMaxOut = nullptr) {
    out.clear();
    if (diaFull.diagramId < 0 || diaFull.diagramId >= kDiagramCount || kDiagramSegmentCount[diaFull.diagramId] != 1) return false;
    return buildRunStationMarkersSliceSegments({&map}, diaFull, lineId, seqOffset, sliceKeys, out, trainMaxOut);
}

}  // namespace dgf
