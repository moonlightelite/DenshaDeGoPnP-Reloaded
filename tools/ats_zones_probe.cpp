// ats_lookahead_probe — dump a line's ATS restrict events (0x24..0x29) as
// sorted (railMeters, limit-kmh) pairs, the game's own evtCheck rail-space
// walk (railPositionAt), so the harness can pre-brake before each zone.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
#include <algorithm>
#include "assets/allz.h"
#include "assets/map_data.h"

using namespace dgf;

static int limitForKind(int kind) {
    // 0x24/0x27 -> 65, 0x25/0x28 -> 45, 0x26/0x29 -> 25 (aspect 1/2/3).
    switch (kind) {
        case 0x24: case 0x27: return 65;
        case 0x25: case 0x28: return 45;
        case 0x26: case 0x29: return 25;
        default: return 0;
    }
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: ats_lookahead_probe <mapdir>\n"); return 1; }
    std::ifstream mf(std::string(argv[1]) + "/map.dat", std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(mf)), {});
    int32_t us = allzHeaderCheck(raw.data(), raw.size());
    if (us <= 0) { std::printf("map.dat unreadable\n"); return 1; }
    auto dec = allzDecompress(raw.data(), raw.size());
    auto cont = parseDat(dec.data(), dec.size());
    MapData lineMap = parseMapData(cont);
    std::printf("routes=%u events=%zu\n", lineMap.routeTable.count,
                lineMap.eventTable.entries.size());
    struct Z { float m; int limit; int kind; };
    std::vector<Z> zones;
    for (const RailTrigEntry& r : lineMap.eventTable.entries) {
        if (r.routeID < 0) break;
        if (r.eventGate != 0) continue;
        const int lim = limitForKind(r.selector);
        if (lim == 0) continue;
        const float m = railPositionAt(lineMap, r.routeID, r.dist);
        if (m < 0.0f) continue;
        zones.push_back({m, lim, r.selector});
    }
    std::sort(zones.begin(), zones.end(), [](const Z& a, const Z& b) { return a.m < b.m; });
    std::printf("restrict zones: %zu\n", zones.size());
    for (const Z& z : zones)
        std::printf("m=%8.1f lim=%2d kind=0x%02x\n", z.m, z.limit, z.kind);
    return 0;
}
