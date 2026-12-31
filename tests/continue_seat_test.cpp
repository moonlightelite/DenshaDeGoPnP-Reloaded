// continue_seat_test.cpp - which diagrams / routes the Continue (endMapFunc 0x1e7adc case 2) can seat from the original's station table.
//
// The Continue seats the run at the row stationStat+0x24 (the leg's start row, judged flag down) or stationStat+8 + 1 (judged flag up): changeStation(0, row) ->
// changeLoadMap 0x1ee3a8 -> trStInitMainStation 0x210780 puts _RunRoutePos on that row's station record (trStGetStationStopRoutePos / the pass marker). The port seats
// from the same records (assets/run_stations.h RunStationMarker, the table of trEvInitMainEventTable + trStInitMainStationTable): this test lists, for every shipped
// driver diagram and every route (chip) of it, whether the table covers the run (every row has a marker, the frame advances along the travel direction) - the
// diagrams without markers are the ones a Continue would restart from the first station. Needs the game data (DGF_DATA_DIR); without it the test reports a skip and passes.
//   DGF_CONT_COVER=1 prints the table.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/run_stations.h"
#include "gamelogic/diagram_leg.h"
#include "gamelogic/schedule.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

static std::string findDataDir() {
    if (const char* env = std::getenv("DGF_DATA_DIR")) return env;
    const char* cands[] = {"Data", "../dgtyp3zzzz.tar/Data", "$HOME/code/dgtyp3zzzz.tar/Data"};
    for (const char* c : cands) {
        std::ifstream probe(std::string(c) + "/cddata/mapdata/chuoa_d/map.dat", std::ios::binary);
        if (probe) return c;
    }
    return "";
}

static std::map<std::string, std::shared_ptr<MapData>> g_maps;
static const MapData* loadMap(const std::string& dataDir, const std::string& name) {
    const auto hit = g_maps.find(name);
    if (hit != g_maps.end()) return hit->second.get();
    std::ifstream f(dataDir + "/cddata/mapdata/" + name + "/map.dat", std::ios::binary);
    if (!f) return nullptr;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const int us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    auto md = std::make_shared<MapData>(parseMapData(parseDat(dec.data(), dec.size())));
    g_maps[name] = md;
    return md.get();
}

int main() {
    const std::string dir = findDataDir();
    if (dir.empty()) {
        std::printf("[SKIP] no game data (DGF_DATA_DIR)\n");
        return 0;
    }
    const bool print = std::getenv("DGF_CONT_COVER") != nullptr;
    int covered = 0, notCovered = 0, chipCovered = 0, chipNot = 0;
    for (int line = 0; line <= 3; ++line) {
        for (const DiagramSchedule& d : lineSchedules(-1)) {
            if (!diagramIsLineMenuRow(d, line) || d.diagramId == 0 || d.diagramId >= kDiagramCount) continue;
            const int g = d.diagramId;
            std::vector<const MapData*> maps;
            bool mapsOk = true;
            for (int s = 0; s < kDiagramSegmentCount[g]; ++s) {
                const MapData* m = loadMap(dir, segmentMapDirName(g, s));
                maps.push_back(m);
                mapsOk = mapsOk && m != nullptr;
            }
            std::vector<RunStationMarker> all;
            const bool ok = mapsOk && buildRunStationMarkersSegments(maps, d, line, all);
            int stops = 0, stopMarked = 0;
            for (size_t r = 0; r < all.size(); ++r)
                if (all[r].stop) { ++stops; if (all[r].route >= 0) ++stopMarked; }
            if (print)
                std::printf("[cover] dia=%d line=%d segs=%d dir=%d rows=%zu seqRows=%zu maps=%s markers=%s stops=%d marked=%d\n", g, line, kDiagramSegmentCount[g],
                            kDiagramSegments[g][0].direction, all.size(), d.stationSeqKeys.size(), mapsOk ? "ok" : "MISSING", ok ? "OK" : "FAIL", stops, stopMarked);
            if (ok) ++covered; else ++notCovered;
            // Yamanote 06 (night, stage direction 0 = a REVERSE run): the original's leg 2 starts on the table's row 1 (the natural drive of tools/lane/orig_nat_census.sh,
            // timeline.csv at the first live row of segment 1: _RunRoutePos = route 780 / 132.229, DistStop 1138.612 to the next stop's marker). The port seats a reverse run's
            // legs on this table too (main.cpp startDiagramRun runStopRoute, GameLoop::reseatAtServedStop): leg 2 used to start 79.3 m short of it (the stop error of leg 1).
            if (ok && g == 6 && all.size() >= 3) {
                CHECK(kDiagramSegments[g][0].direction == 0, "Yamanote 06 is a reverse run (stage direction 0)");
                CHECK(all[1].stop && all[1].route == 780 && std::fabs(all[1].dist - 132.229f) < 0.001f, "Yamanote 06 row 1 = route 780 / 132.229 (the original's leg 2 start)");
                size_t nxt = 2;
                while (nxt < all.size() && !all[nxt].stop) ++nxt;
                const float leg2 = nxt < all.size() ? std::fabs(all[nxt].framePos - all[1].framePos) : 0.0f;   // the frame descends along a reverse run
                if (std::fabs(leg2 - 1138.612f) >= 0.05f) std::printf("[info] Yamanote 06 leg 2 frame metres %.4f\n", static_cast<double>(leg2));
                CHECK(nxt < all.size() && std::fabs(leg2 - 1138.612f) < 0.05f, "Yamanote 06 leg 2 = 1138.612 m (the original's DistStop at its start)");
            }
            if (ok && stops != stopMarked) { std::printf("[FAIL] diagram %d: a stop row without a marker\n", g); ++g_failures; }
            // every route (chip) of the diagram
            for (int route = 0; route <= 4; ++route) {
                DiagramSchedule leg;
                int seqOff = 0, stopOff = 0;
                if (!diagramLeg(d, route, &leg, &seqOff, &stopOff)) continue;
                std::vector<RunStationMarker> sl;
                const bool sok = mapsOk && buildRunStationMarkersSliceSegments(maps, d, line, seqOff, leg.stationSeqKeys, sl);
                if (print)
                    std::printf("[cover]   dia=%d route %d: seq rows %d..%d stops %d..%d markers=%s\n", g, route, seqOff, seqOff + static_cast<int>(leg.stationSeqKeys.size()) - 1,
                                stopOff, stopOff + static_cast<int>(leg.stops.size()) - 1, sok ? "OK" : "FAIL");
                if (sok) ++chipCovered; else ++chipNot;
            }
        }
    }
    std::printf("[cover] diagrams with markers %d, without %d; routes with markers %d, without %d\n", covered, notCovered, chipCovered, chipNot);
    CHECK(covered > 0, "some diagram is covered by the station table");
    CHECK(notCovered == 0, "every shipped driver diagram (56: Yamanote, Chuo, Osaka, Tokaido) has a marker for every row (2026-11-11 lane run: 56 with, 0 without)");
    CHECK(chipNot == 0, "every route (chip) of every diagram has its markers (104 routes)");
    return g_failures == 0 ? 0 : 1;
}
