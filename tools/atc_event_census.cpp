// atc_event_census - where do the ATC speed signs (selectors 0x4f..0x55, grade = selector - 0x4e, kAtcSpeedTable) sit on a line map?
//
// controlAtc (0x1baa4c) enforces atcSpeed[atcSign] (overspeed = speed - limit >= 1.0 km/h latches GameCondition bit 8, the setNochBrake B8 hold),
// while the attract / autodrive AI used to read only the common limits (comLim / comAtc / comLimNext). This prints the sorted
// (rail metres, ATC limit) steps of a map so a run can be read against them (runDist = rail metres - the run's start rail * 1.25).
//
//   atc_event_census MAPDIR     (MAPDIR contains map.dat, e.g. .../cddata/mapdata/yamanoteb_d)
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/map_data.h"
#include "gamelogic/physics.h"
using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: atc_event_census MAPDIR\n"); return 1; }
    std::ifstream mf(std::string(argv[1]) + "/map.dat", std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(mf)), {});
    if (allzHeaderCheck(raw.data(), raw.size()) <= 0) { std::printf("map.dat unreadable\n"); return 1; }
    auto dec = allzDecompress(raw.data(), raw.size());
    MapData m = parseMapData(parseDat(dec.data(), dec.size()));
    struct Z { float m; int idx; };
    std::vector<Z> zones;
    for (const RailTrigEntry& r : m.eventTable.entries) {
        if (r.routeID < 0) break;
        if (r.eventGate != 0 || r.selector < 0x4f || r.selector > 0x55) continue;
        const float rm = railPositionAt(m, r.routeID, r.dist);
        if (rm < 0.0f) continue;
        zones.push_back({rm, r.selector - 0x4e});
    }
    std::sort(zones.begin(), zones.end(), [](const Z& a, const Z& b) { return a.m < b.m; });
    std::printf("%zu ATC signs\n", zones.size());
    float prev = -1.0f;
    for (const Z& z : zones) {
        const float lim = kAtcSpeedTable[z.idx];
        std::printf("rail m %8.1f  ATC %3.0f km/h%s\n", z.m, lim, (prev >= 0.0f && lim < prev) ? "  (step down)" : "");
        prev = lim;
    }
    return 0;
}
