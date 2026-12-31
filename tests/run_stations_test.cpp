// run_stations_test.cpp - the original's station table of the Chuo / Osaka / Tokaido maps (assets/station_table.h, assets/run_stations.h).
//
// The expected values are the runtime records of the ORIGINAL (tools/lane/orig_route_multi.sh stations.json: _StationList records read from the
// process memory right after setMapData, RPi5 lane 2026-10-27); station_table.h reproduced all records of seven runs (Chuo diagrams 13 / 17 / 20,
// Tokaido 44 / 48, Osaka 31 / 32) and of the Yamanote diagrams 1 / 2 / 7 with zero differences (tools/event_list_probe.cpp --table).
// Needs the game data (DGF_DATA_DIR); without it the test reports a skip and passes.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/run_stations.h"
#include "assets/station_table.h"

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

static bool loadMap(const std::string& dir, const char* name, MapData& out) {
    std::ifstream f(dir + "/cddata/mapdata/" + name + "/map.dat", std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const int us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    out = parseMapData(parseDat(dec.data(), dec.size()));
    return true;
}

static bool near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

int main() {
    // The chain rows of initGameData 0x1a078c (diagram_segments.h): single segments, both directions, and the two-segment Osaka diagram 33.
    {
        std::vector<int> ids = diagramChainStationIds(13);
        CHECK(ids.size() == 32 && ids.front() == 0 && ids.back() == 31, "Chuo diagram 13: station IDs 0..31 ascending");
        ids = diagramChainStationIds(17);
        CHECK(ids.size() == 32 && ids.front() == 31 && ids.back() == 0, "Chuo diagram 17: station IDs 31..0 descending");
        ids = diagramChainStationIds(20);
        CHECK(ids.size() == 20 && ids.front() == 10 && ids.back() == 29, "Chuo diagram 20: station IDs 10..29");
        ids = diagramChainStationIds(31);
        CHECK(ids.size() == 4 && ids.front() == 7 && ids.back() == 10, "Osaka diagram 31: station IDs 7..10 (original chain: 7 8 9 10)");
        ids = diagramChainStationIds(32);
        CHECK(ids.size() == 6 && ids.front() == 0 && ids.back() == 5, "Osaka diagram 32: station IDs 0..5");
        ids = diagramChainStationIds(33);
        CHECK(ids.size() == 13 && ids[0] == 7 && ids[2] == 9 && ids[3] == 0 && ids.back() == 9, "Osaka diagram 33: segment 1 stops at its boundary row, segment 2 restarts at ID 0");
    }
    const std::string dir = findDataDir();
    if (dir.empty()) {
        std::printf("[SKIP] no game data (DGF_DATA_DIR): the station table checks need the line maps\n");
        return g_failures == 0 ? 0 : 1;
    }
    // Chuo, diagram 13 (stage direction 1, bank 2): the runtime records of the original.
    {
        MapData m;
        CHECK(loadMap(dir, "chuoa_d", m), "Chuo map loads");
        const std::vector<StationEvent> ev = buildMainEventList(m, 1, 2);
        CHECK(ev.size() == 968, "Chuo diagram 13: the event list holds 968 events");
        const std::vector<StationRecord> rec = buildMainStationTable(ev, 1);
        CHECK(rec.size() == 32, "Chuo diagram 13: 32 station records (the original's _StationMax)");
        if (rec.size() == 32) {
            CHECK(rec[0].limRoute == 2199 && near(rec[0].limDist, 278.296f, 0.001f) && near(rec[0].limPos, 1171.53f, 0.01f),
                  "record 0 stop limit = route 2199 / 278.296 at 1171.53 m (the original's start _RunRoutePos)");
            CHECK(rec[0].passRoute == 2199 && near(rec[0].passDist, 159.847f, 0.001f), "record 0 pass marker = route 2199 / 159.847");
            CHECK(rec[1].limRoute == 2233 && near(rec[1].limDist, 146.019f, 0.001f) && near(rec[1].limPos, 2353.48f, 0.01f),
                  "record 1 = route 2233 / 146.019 (the original's next stop; leg 1181.944 m)");
            CHECK(near(rec[1].limPos - rec[0].limPos, 1181.944f, 0.01f), "leg 1 = 1181.944 m (the original's distStop at the start)");
            CHECK(rec[2].limRoute == 89 && rec[2].passRoute == 73 && near(rec[2].passDist, 72.877f, 0.001f), "record 2: stop limit route 89, pass marker route 73 / 72.877");
            CHECK(rec[31].limRoute == 1199 && near(rec[31].limPos, 46205.23f, 0.02f), "record 31 = route 1199 at 46205.23 m");
            // the train-length slots of record 2 (original: slots 0..9 route 89 / 80.07, slots 10.. / 80.14)
            CHECK(near(rec[2].slotDist[0], 80.07f, 0.01f) && near(rec[2].slotDist[10], 80.144f, 0.01f), "record 2 slots follow the train length (80.07 m short trains, 80.144 m long ones)");
        }
        // Diagram 17 (direction 0, bank 4): the backward walk. The original starts at route 2304 / 68.735 and stops at route 1173 / 12.041.
        const std::vector<StationRecord> rec17 = buildMainStationTable(buildMainEventList(m, 0, 4), 0);
        CHECK(rec17.size() == 32, "Chuo diagram 17: 32 station records");
        if (rec17.size() == 32) {
            CHECK(rec17[31].limRoute == 2304 && near(rec17[31].limDist, 68.735f, 0.001f), "diagram 17 record 31 = route 2304 / 68.735 (the original's start)");
            CHECK(near(rec17[30].slotDist[7], 12.041f, 0.001f) && rec17[30].slotRoute[7] == 1173, "diagram 17 record 30 slot 7 = route 1173 / 12.041 (the original's stop)");
            CHECK(near(rec17[31].limPos - (rec17[30].slotPos[7]), 2111.327f, 0.02f), "diagram 17 leg 1 = 2111.327 m (the original's distStop at the start)");
        }
    }
    // Tokaido, diagram 44 (direction 1, bank 0) and 48 (direction 0, bank 11).
    {
        MapData m;
        CHECK(loadMap(dir, "tokaido_d", m), "Tokaido map loads");
        const std::vector<StationRecord> rec = buildMainStationTable(buildMainEventList(m, 1, 0), 1);
        CHECK(rec.size() == 28, "Tokaido diagram 44: 28 station records");
        if (rec.size() == 28) {
            CHECK(rec[0].slotRoute[7] == 938 && near(rec[0].slotDist[7], 178.123f, 0.001f), "diagram 44 record 0 slot 7 = route 938 / 178.123 (the original's start)");
            CHECK(rec[1].slotRoute[7] == 928 && near(rec[1].slotDist[7], 10.579f, 0.001f), "diagram 44 record 1 slot 7 = route 928 / 10.579 (the original's stop)");
        }
        const std::vector<StationRecord> rec48 = buildMainStationTable(buildMainEventList(m, 0, 11), 0);
        CHECK(rec48.size() == 28, "Tokaido diagram 48: 28 station records");
        if (rec48.size() == 28) {
            CHECK(rec48[27].slotRoute[0] == 2713 && near(rec48[27].slotDist[0], 13.104f, 0.001f), "diagram 48 record 27 slot 0 = route 2713 / 13.104 (the original's start)");
            CHECK(rec48[26].slotRoute[0] == 838 && near(rec48[26].slotDist[0], 30.719f, 0.001f), "diagram 48 record 26 slot 0 = route 838 / 30.719 (the original's stop)");
        }
    }
    // Osaka B map, diagram 31 (direction 1, bank 0): 11 records; record 7 is the start (ID 7), record 8 the next stop.
    {
        MapData m;
        CHECK(loadMap(dir, "osakab_d", m), "Osaka B map loads");
        const std::vector<StationRecord> rec = buildMainStationTable(buildMainEventList(m, 1, 0), 1);
        CHECK(rec.size() == 11, "Osaka diagram 31: 11 station records");
        if (rec.size() == 11) {
            CHECK(rec[7].limRoute == 745 && near(rec[7].limDist, 1.404f, 0.001f), "record 7 = route 745 / 1.404 (the original's start)");
            CHECK(rec[8].limRoute == 519 && near(rec[8].limDist, 207.676f, 0.001f), "record 8 = route 519 / 207.676 (the original's stop)");
            CHECK(near(rec[8].limPos - rec[7].limPos, 1600.021f, 0.02f), "leg 1 = 1600.021 m (the original's distStop at the start)");
        }
    }
    // Osaka B map, diagram 36 (direction 0, bank 1, 8 cars: the Osaka list row 6). The whole diagram starts at record 10 (route 269 / 68.763). Its route (chip) 1
    // plays the rows 3..10 (Kyobashi -> Tennoji): the original's registers at that run's start (RPi5 lane frame-gate timeline of tools/lane/orig_submenu_capture.sh,
    // 2026-10-27): _RunRoutePos (0x6f0434 / 0x6f0438) = route 243 / 15.08028, DistStop (0x6ec1c4) = 1064.131 m, stationStat index (0x6ec144) = 3.
    {
        MapData m;
        CHECK(loadMap(dir, "osakab_d", m), "Osaka B map loads (diagram 36)");
        DiagramSchedule full;
        full.diagramId = 36;
        for (int k = 0; k < 11; ++k) {
            full.stationSeqKeys.push_back(k);
            full.stationSeqModes.push_back(1);
        }
        std::vector<RunStationMarker> whole;
        int trainMax = 0;
        CHECK(buildRunStationMarkers(m, full, 2, whole, &trainMax) && whole.size() == 11 && trainMax == 8, "Osaka diagram 36: 11 markers, 8 cars");
        if (whole.size() == 11) {
            CHECK(whole[0].id == 10 && whole[0].route == 269 && near(whole[0].dist, 68.763f, 0.001f), "diagram 36 whole run starts at station ID 10 = route 269 / 68.763");
            CHECK(whole[3].id == 7 && whole[3].route == 243 && near(whole[3].dist, 15.080f, 0.001f), "diagram 36 key 3 = station ID 7 = route 243 / 15.080 (the original's chip start)");
            CHECK(near(whole[3].pos - whole[4].pos, 1064.131f, 0.02f), "diagram 36 key 3 -> 4 = 1064.131 m against the route links (the original's DistStop at the chip start)");
        }
        std::vector<int> sliceKeys;
        for (int k = 3; k <= 10; ++k) sliceKeys.push_back(k);
        std::vector<RunStationMarker> slice;
        CHECK(buildRunStationMarkersSlice(m, full, 2, 3, sliceKeys, slice, &trainMax) && slice.size() == 8, "diagram 36 route 1: the slice takes the markers of rows 3..10");
        if (slice.size() == 8) {
            CHECK(slice.front().key == 3 && slice.front().route == 243 && near(slice.front().dist, 15.080f, 0.001f), "the slice starts at key 3 = route 243 / 15.080");
            CHECK(slice.back().key == 10 && slice.back().id == 0, "the slice ends at key 10 = station ID 0");
        }
        std::vector<RunStationMarker> bad;
        CHECK(!buildRunStationMarkersSlice(m, full, 2, 2, sliceKeys, bad) && bad.empty(), "a slice whose keys do not follow its offset is refused");
        CHECK(!buildRunStationMarkersSlice(m, full, 2, 5, sliceKeys, bad), "a slice running past the diagram is refused");
    }
    // Segmented diagrams (initGameData 0x1a078c + changeLoadMap 0x1ee3a8): the segment's own point bank (GetStagePointBank 0x1a0fbc) of segment 0 is the
    // diagram's stage bank, every segment has a map, and the second segment starts on the previous table's seam stop.
    {
        bool banksAgree = true, mapsNamed = true;
        for (int d = 0; d < kDiagramCount; ++d) {
            if (kDiagramSegments[d][0].bank != kDiagramPointBank[d]) banksAgree = false;
            for (int s = 0; s < kDiagramSegmentCount[d]; ++s) {
                if (diagramChainRows(d).empty()) continue;
                if (kDiagramSegmentCount[d] > 1 && segmentMapDirName(d, s).empty()) mapsNamed = false;
            }
        }
        CHECK(banksAgree, "segment 0's point bank is the diagram's kDiagramPointBank for all 78 diagrams");
        CHECK(mapsNamed, "every segment of the segmented diagrams names a map directory");
        CHECK(segmentMapDirName(33, 0) == "osakab_d" && segmentMapDirName(33, 1) == "osakaa_d", "Osaka diagram 33: segment 0 on the Osaka B map, segment 1 on the A map");
        CHECK(segmentMapDirName(1, 0) == "yamanoteb_d" && segmentMapDirName(1, 1) == "yamanotea_d", "Yamanote diagram 1: segment 0 on the B map, segment 1 on the A map");
        CHECK(segmentMapDirName(9, 0) == "yamanotea_d" && segmentMapDirName(9, 1) == "yamanoteb_d", "Yamanote diagram 9: segment 0 on the A map, segment 1 on the B map");
        MapData ob, oa, yb, ya;
        CHECK(loadMap(dir, "osakab_d", ob) && loadMap(dir, "osakaa_d", oa), "Osaka maps load (segmented diagrams)");
        CHECK(loadMap(dir, "yamanoteb_d", yb) && loadMap(dir, "yamanotea_d", ya), "Yamanote maps load (segmented diagrams)");
        const DiagramSchedule* d33 = nullptr;
        const DiagramSchedule* d9 = nullptr;
        for (const DiagramSchedule& s : lineSchedules(-1)) {
            if (s.diagramId == 33) d33 = &s;
            if (s.diagramId == 9) d9 = &s;
        }
        CHECK(d33 != nullptr && d9 != nullptr, "the schedules of diagrams 33 and 9 exist");
        std::vector<RunStationMarker> mk;
        int trainMax = 0;
        if (d33 != nullptr && buildRunStationMarkersSegments({&ob, &oa}, *d33, 2, mk, &trainMax) && mk.size() == 13) {
            CHECK(mk[0].segment == 0 && mk[0].id == 7 && mk[0].route == 745 && near(mk[0].dist, 1.404f, 0.001f), "diagram 33 row 0 = station ID 7 = route 745 / 1.404 on the B map");
            CHECK(mk[3].segment == 1 && mk[3].id == 0 && mk[3].route == 696 && near(mk[3].dist, 16.052f, 0.001f), "diagram 33 row 3 (the seam) = ID 0 of the A map = route 696 / 16.052");
            CHECK(mk[3].vRoute == 570 && near(mk[3].vDist, 16.216f, 0.001f), "the seam stop in the B map's table (ID 10) = route 570 / 16.216");
            CHECK(near(mk[3].framePos, mk[3].vPos, 0.001f) && near(mk[3].vPos, 11969.97f, 0.02f), "the continuous frame puts the A table's first row on the B table's seam stop (11969.97 m)");
            CHECK(near(mk[4].framePos - mk[3].framePos, mk[4].pos - mk[3].pos, 0.001f), "inside the second segment the legs are the A table's own");
            bool rising = true;
            for (size_t i = 1; i < mk.size(); ++i) rising = rising && mk[i].framePos > mk[i - 1].framePos;
            CHECK(rising, "diagram 33: the frame rises along all 13 rows");
        } else {
            CHECK(false, "diagram 33 markers over the two Osaka maps");
        }
        if (d9 != nullptr && buildRunStationMarkersSegments({&ya, &yb}, *d9, 0, mk, &trainMax) && mk.size() == 30) {
            CHECK(mk[0].id == 11 && mk[0].route == 819 && near(mk[0].dist, 20.077f, 0.001f), "Yamanote diagram 9 row 0 = ID 11 = route 819 / 20.077 on the A map (the original's start of diagram 6)");
            CHECK(mk[11].segment == 1 && mk[11].id == 18 && mk[11].route == 2256 && mk[11].vRoute == 887, "diagram 9 row 11 (the seam) = ID 18 of the B map; the A table's seam stop is route 887");
            bool falling = true;
            for (size_t i = 1; i < mk.size(); ++i) falling = falling && mk[i].framePos < mk[i - 1].framePos;
            CHECK(falling, "diagram 9 (stage direction 0): the frame falls along all 30 rows");
        } else {
            CHECK(false, "diagram 9 markers over the Yamanote A and B maps");
        }
    }
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
