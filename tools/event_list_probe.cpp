// event_list_probe.cpp - dump the RAIL_TRIG event table of a line map (map.dat entry 6) and the station table the original builds from it, for the
// comparison with the original's runtime station table (tools/lane/orig_route_multi.sh stations.json; src/assets/station_table.h).
// Usage:
//   event_list_probe <map.dat> [selector...]                           every entry (or only the given selectors), in table order
//   event_list_probe <map.dat> --table <stageDir> <bank> <trainMax>     the station records (trEvInitMainEventTable + trStInitMainStationTable)
// Build (RPi5 lane tree): g++ -std=c++17 -O1 -I src tools/event_list_probe.cpp -o event_list_probe
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/run_stations.h"
#include "assets/station_table.h"
#include "assets/train_model.h"
#include "gamelogic/diagram_leg.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc >= 4 && std::string(argv[1]) == "--cars") {   // event_list_probe --cars <lineId> <ordinal>: the car count of the diagram's train form
        const OriginalTrainFormation f = originalTrainFormation(std::atoi(argv[2]), std::atoi(argv[3]));
        std::printf("line %s ordinal %s: form %d cars %zu\n", argv[2], argv[3], f.formationId, f.carCount);
        return 0;
    }
    if (argc >= 2 && std::string(argv[1]) == "--segments") {
        // event_list_probe --segments: the segments of every multi-segment diagram: direction, start / end station ID, boundary, point bank, the game-data
        // record's stage rows and the stage archive list ([0] model, [1..] scene atlases) the segment's map read hands to the archive engine.
        for (int d = 0; d < kDiagramCount; ++d) {
            if (kDiagramSegmentCount[d] < 2) continue;
            for (int s = 0; s < kDiagramSegmentCount[d]; ++s) {
                const DiagramSegment& g = kDiagramSegments[d][s];
                const GameDataRec* rec = diagramSegmentRec(d, s);
                const int mode = stageTimeModeForDiagram(d);
                const int row = rec ? stageRowFor(*rec, mode) : -1;
                std::printf("dia %2d seg %d dir %d start %2d end %2d boundary %2d bank %d | stage row %2d (%s) map %-10s |", d, s, g.direction, g.start, g.end, g.boundary,
                            g.bank, row, mode == 1 ? "night" : "day", segmentMapDirName(d, s).c_str());
                const char* const* list = stageArchiveList(row);
                for (int i = 0; list && list[i] && i < 12; ++i) std::printf(" %s", archiveBaseName(list[i]));
                std::printf("\n");
            }
        }
        return 0;
    }
    if (argc >= 4 && std::string(argv[1]) == "--packs") {
        // event_list_probe --packs <Data dir> <map dir name>: the area pack windows (rail index spans) and the _MapHead partition of a map, and the rail
        // span of every route that holds a station marker (is the pack space the route's own railStartIdx space or the path-walk space?).
        const std::string base = std::string(argv[2]) + "/cddata/mapdata/" + argv[3];
        const auto raw = readFile(base + "/map.dat");
        const int us = allzHeaderCheck(raw.data(), raw.size());
        std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
        MapData md = parseMapData(parseDat(dec.data(), dec.size()));
        std::printf("mapHeads %zu:", md.mapHeads.size());
        for (size_t i = 0; i < md.mapHeads.size(); ++i) std::printf(" [%d,%d]", md.mapHeads[i].lowerBound, md.mapHeads[i].upperBound);
        std::printf("\n");
        for (int n = 0; n < 99; ++n) {
            char name[32];
            std::snprintf(name, sizeof name, "/areapac%02d.dat", n);
            const auto pr = readFile(base + name);
            if (pr.empty()) continue;
            const int pus = allzHeaderCheck(pr.data(), pr.size());
            std::vector<uint8_t> pd = pus > 0 ? allzDecompress(pr.data(), pr.size()) : pr;
            const AreaPackData ap = parseAreaPack(parseDat(pd.data(), pd.size()));
            std::printf("areapac%02d: rails %d..%d (%u)\n", n, ap.railStart, ap.railStart + static_cast<int>(ap.railTable.count), ap.railTable.count);
        }
        for (int i = 4; i < argc; ++i) {
            const int r = std::atoi(argv[i]);
            if (r < 0 || static_cast<size_t>(r) >= md.routeTable.count) continue;
            const RouteTableEntry& e = md.routeTable.entries[static_cast<size_t>(r)];
            std::printf("route %d: rail %d..%d points %d len %.2f m, rail tags %d..%d, next %d/%d\n", r, e.railStartIdx, e.railEndIdx, e.pointCount,
                        (e.pointCount - 1) * 1.25, e.railTagStartIdx, e.railTagEndIdx, e.forwardLinkAlt0, e.forwardLinkAlt1);
        }
        return 0;
    }
    if (argc >= 3 && std::string(argv[1]) == "--coverage") {
        // event_list_probe --coverage <Data dir>: the run markers of every Chuo / Osaka / Tokaido diagram (assets/run_stations.h): coverage, car count,
        // monotone walk positions along the rows (ascending for stage direction 1, descending for 0), the first leg.
        const std::string data = argv[2];
        const int onlyLine = argc >= 4 ? std::atoi(argv[3]) : -1;   // 0 = Yamanote (comparison with the original), default Chuo / Osaka / Tokaido
        for (const DiagramSchedule& dia : lineSchedules(-1)) {
            const int line = diagramLineId(dia.diagramId);
            if (onlyLine >= 0 ? line != onlyLine : (line < 1 || line > 3)) continue;
            const int segCount = kDiagramSegmentCount[dia.diagramId];
            std::string mapDir;   // the segments' map directories, joined with '+' (argv[4]: force one map directory for all)
            std::vector<MapData> mds(static_cast<size_t>(segCount));
            bool missing = false;
            for (int s = 0; s < segCount; ++s) {
                const std::string dir = argc >= 5 ? std::string(argv[4]) : segmentMapDirName(dia.diagramId, s);
                mapDir += (s ? "+" : "") + dir;
                const auto raw = readFile(data + "/cddata/mapdata/" + dir + "/map.dat");
                if (raw.empty()) { missing = true; break; }
                const int us = allzHeaderCheck(raw.data(), raw.size());
                std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
                mds[static_cast<size_t>(s)] = parseMapData(parseDat(dec.data(), dec.size()));
            }
            if (missing) { std::printf("dia %2d %-10s map %s missing\n", dia.diagramId, dia.title, mapDir.c_str()); continue; }
            std::vector<const MapData*> maps;
            for (const MapData& m : mds) maps.push_back(&m);
            std::vector<RunStationMarker> mk;
            int trainMax = 0;
            const bool ok = buildRunStationMarkersSegments(maps, dia, line, mk, &trainMax);
            const DiagramSegment& seg = kDiagramSegments[dia.diagramId][0];
            if (!ok) {
                std::printf("dia %2d %-10s map %-9s NOT covered: segments %d rows %zu chain %zu\n", dia.diagramId, dia.title, mapDir.c_str(), segCount,
                            dia.stationSeqKeys.size(), diagramChainStationIds(dia.diagramId).size());
                continue;
            }
            int bad = 0;
            for (size_t i = 1; i < mk.size(); ++i) {
                const float d = mk[i].framePos - mk[i - 1].framePos;
                if (seg.direction == 1 ? d <= 0.0f : d >= 0.0f) ++bad;
            }
            float leg1 = 0.0f;
            size_t firstStop = 0;
            while (firstStop < mk.size() && !mk[firstStop].stop) ++firstStop;
            size_t nextStop = firstStop + 1;
            while (nextStop < mk.size() && !mk[nextStop].stop) ++nextStop;
            if (nextStop < mk.size()) leg1 = std::fabs(mk[nextStop].framePos - mk[firstStop].framePos);
            std::printf("dia %2d %-10s map %-17s covered: dir %d rows %zu cars %d start key %d id %d r%d d%.3f (walk %.2f m) leg1 %.3f nonmonotone steps %d\n", dia.diagramId,
                        dia.title, mapDir.c_str(), seg.direction, mk.size(), trainMax, mk[firstStop].key, mk[firstStop].id, mk[firstStop].route,
                        mk[firstStop].dist, mk[firstStop].pos, leg1, bad);
            if (std::getenv("CHIPS") != nullptr) {
                // CHIPS=1: the route (chip) slices of the diagram (diagram_leg.h) with the slice's first stop marker (route / dist) and its first leg
                // (the comparison with the original's chip starts: tools/lane/orig_route_multi.sh CHIP=n, registers runRoute / stopRoute)
                for (int chip = 0; chip < 6; ++chip) {
                    DiagramSchedule leg;
                    int so = 0, sto = 0;
                    if (!diagramLeg(dia, chip, &leg, &so, &sto)) continue;
                    size_t a = static_cast<size_t>(so), b = a + leg.stationSeqKeys.size();
                    if (b > mk.size()) continue;
                    size_t f = a;
                    while (f < b && !mk[f].stop) ++f;
                    size_t n2 = f + 1;
                    while (n2 < b && !mk[n2].stop) ++n2;
                    std::printf("    chip %d rows %zu..%zu first stop row %zu key %d id %d seg %d r%d d%.3f", chip, a, b - 1, f, f < b ? mk[f].key : -1, f < b ? mk[f].id : -1,
                                f < b ? mk[f].segment : -1, f < b ? mk[f].route : -1, f < b ? mk[f].dist : 0.0f);
                    if (n2 < b) std::printf("; next stop row %zu r%d d%.3f leg1 %.3f m", n2, mk[n2].route, mk[n2].dist, std::fabs(mk[n2].framePos - mk[f].framePos));
                    std::printf("\n");
                }
            }
            if (segCount > 1 && std::getenv("SEAMS") != nullptr) {
                for (size_t i = 0; i < mk.size(); ++i)
                    std::printf("    row %2zu seg %d key %2d id %2d %s framePos %9.2f pos %9.2f r%d d%.3f%s\n", i, mk[i].segment, mk[i].key, mk[i].id, mk[i].stop ? "stop" : "pass",
                                mk[i].framePos, mk[i].pos, mk[i].route, mk[i].dist, mk[i].vRoute >= 0 ? "   <- seam" : "");
                for (size_t i = 0; i < mk.size(); ++i)
                    if (mk[i].vRoute >= 0)
                        std::printf("    seam row %zu: the previous table's stop r%d d%.3f at %.2f m (frame %.2f)\n", i, mk[i].vRoute, mk[i].vDist, mk[i].vPos, mk[i].framePos);
            }
        }
        return 0;
    }
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <map.dat> [selector... | --table dir bank trainMax | --cars line ordinal | --coverage DataDir]\n", argv[0]);
        return 2;
    }
    const auto raw = readFile(argv[1]);
    auto us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    MapData md = parseMapData(parseDat(dec.data(), dec.size()));
    std::printf("baseStartRoute %d routes %zu entries %zu\n", md.routeTable.baseStartRoute, md.routeTable.count, md.eventTable.entries.size());
    if (argc >= 5 && std::string(argv[2]) == "--dirstat") {
        // How many gate-0 events on the walk from the base start route (bank) the direction filter of trEvInitMainEventTable drops.
        const int dir = std::atoi(argv[3]), bank = std::atoi(argv[4]);
        const std::vector<StationEvent> kept = buildMainEventList(md, dir, bank);
        std::vector<char> seen(md.routeTable.count, 0);
        int route = md.routeTable.baseStartRoute, onWalk = 0, dropped = 0;
        std::set<int> droppedSel;
        while (route >= 0 && static_cast<size_t>(route) < md.routeTable.count && !seen[static_cast<size_t>(route)]) {
            seen[static_cast<size_t>(route)] = 1;
            for (const RailTrigEntry& r : md.eventTable.entries) {
                if (r.routeID < 0) break;
                if (r.routeID != route || r.eventGate != 0) continue;
                ++onWalk;
                if (!(r.lineDirection == (dir == 1 ? 1 : 0) || r.selector == 0)) { ++dropped; droppedSel.insert(r.selector); }
            }
            const RouteTableEntry& re = md.routeTable.entries[static_cast<size_t>(route)];
            int sel = 0;
            if (bank != 0) sel = ((md.pointPack[static_cast<size_t>(route)].forwardBranchMask >> ((bank - 1) & 0xff)) ^ 1u) & 1u;
            route = sel ? re.forwardLinkAlt1 : re.forwardLinkAlt0;
        }
        std::printf("walk events (gate 0): %d, dropped by the direction filter: %d, kept %zu; dropped selectors:", onWalk, dropped, kept.size());
        for (int s : droppedSel) std::printf(" 0x%x", s);
        std::printf("\n");
        return 0;
    }
    if (argc >= 6 && std::string(argv[2]) == "--near") {
        // event_list_probe <map.dat> --near <bank> <from m> <to m>: every gate-0 event on the walk from the base start route (the point bank's hop rule)
        // whose route-graph position (RilGetRoutePosDistForword: the hops' lengths and edges up to the route plus the event's dist) is in [from, to].
        const int bank = std::atoi(argv[3]);
        const float lo = static_cast<float>(std::atof(argv[4])), hi = static_cast<float>(std::atof(argv[5]));
        std::vector<char> seen(md.routeTable.count, 0);
        int route = md.routeTable.baseStartRoute;
        float acc = 0.0f;
        while (route >= 0 && static_cast<size_t>(route) < md.routeTable.count && !seen[static_cast<size_t>(route)]) {
            seen[static_cast<size_t>(route)] = 1;
            const RouteTableEntry& re = md.routeTable.entries[static_cast<size_t>(route)];
            for (const RailTrigEntry& r : md.eventTable.entries) {
                if (r.routeID < 0) break;
                if (r.routeID != route || r.eventGate != 0) continue;
                const float p = acc + r.dist;
                if (p >= lo && p <= hi)
                    std::printf("pos %9.2f route %5d dist %8.3f sel 0x%02x dir %d aux %d\n", p, route, r.dist, r.selector, r.lineDirection, r.auxTriggerId);
            }
            int sel = 0;
            if (bank != 0) sel = ((md.pointPack[static_cast<size_t>(route)].forwardBranchMask >> ((bank - 1) & 0xff)) ^ 1u) & 1u;
            acc += static_cast<float>(re.pointCount - 1) * 1.25f + (sel ? re.cantDivB : re.cantDivA);
            route = sel ? re.forwardLinkAlt1 : re.forwardLinkAlt0;
        }
        return 0;
    }
    if (argc >= 6 && std::string(argv[2]) == "--table") {
        const int dir = std::atoi(argv[3]), bank = std::atoi(argv[4]), trainMax = std::atoi(argv[5]);
        const std::vector<StationEvent> ev = buildMainEventList(md, dir, bank);
        std::printf("event list %zu\n", ev.size());
        const std::vector<StationRecord> recs = buildMainStationTable(ev, dir);
        std::printf("stations %zu\n", recs.size());
        for (size_t k = 0; k < recs.size(); ++k) {
            const StationRecord& r = recs[k];
            const int s = stationStopSlot(r, trainMax);
            std::printf("rec %2zu lim pos %9.2f route (%5d,%8.3f) | pass pos %9.2f route (%5d,%8.3f) | stop slot %2d pos %9.2f route (%5d,%8.3f) rail %9.2f\n", k, r.limPos,
                        r.limRoute, r.limDist, r.passPos, r.passRoute, r.passDist, s, r.slotPos[s], r.slotRoute[s], r.slotDist[s],
                        railPositionAt(md, r.slotRoute[s], r.slotDist[s]));
            if (argc >= 7) {   // all slots: route/dist per train length (slot k = type 3 + k)
                std::printf("      slots:");
                for (int q = 0; q < 16; ++q) std::printf(" %d/%.3f", r.slotRoute[q], r.slotDist[q]);
                std::printf("\n");
            }
        }
        return 0;
    }
    std::set<int> only;
    for (int i = 2; i < argc; ++i) only.insert(static_cast<int>(std::strtol(argv[i], nullptr, 0)));
    std::vector<int> count(0x200, 0);
    int n = 0;
    for (const RailTrigEntry& r : md.eventTable.entries) {
        if (r.routeID < 0) break;
        if (r.selector >= 0 && r.selector < 0x200) ++count[static_cast<size_t>(r.selector)];
        if (!only.empty() && !only.count(r.selector)) { ++n; continue; }
        std::printf("ev %4d gate %d sel 0x%02x dir %d route %5d dist %9.3f aux %d\n", n, r.eventGate, r.selector, r.lineDirection, r.routeID, r.dist,
                    r.auxTriggerId);
        ++n;
    }
    std::printf("selector counts:");
    for (int s = 0; s < 0x200; ++s)
        if (count[static_cast<size_t>(s)]) std::printf(" 0x%x:%d", s, count[static_cast<size_t>(s)]);
    std::printf("\n");
    return 0;
}
