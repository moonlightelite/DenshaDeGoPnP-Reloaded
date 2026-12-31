// Census: do the shipped maps carry selector-2 / selector-0x15 (station-band)
// events at the authored pass-station positions?
// Usage: census_passband <lineDir>   (e.g. chuoa_d, osakaa_d, tokaido_d)
#include "../src/assets/allz.h"
using namespace dgf;
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include "../src/assets/route_loader.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    const char* dir = (argc > 1) ? argv[1] : "chuoa_d";
    const std::string data = "$HOME/code/dgtyp3zzzz.tar/Data";
    std::ifstream f(data + "/cddata/mapdata/" + dir + "/map.dat", std::ios::binary);
    if (!f) { printf("open fail\n"); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    int32_t usz = allzHeaderCheck(raw.data(), raw.size());
    if (usz <= 0) { printf("allz fail\n"); return 1; }
    auto dec = allzDecompress(raw.data(), raw.size());
    auto c = parseDat(dec.data(), dec.size());
    MapData md = parseMapData(c);

    float pos[29] = {};
    float loopLen = 0.0f;
    bool ok = buildStationChainPositions(md, pos, &loopLen);
    printf("%s: chain=%d loopLen=%.1f\n", dir, ok, loopLen);

    // Count station-band events (selector 2 and 0x15) by chain meter.
    int n2 = 0, n15 = 0;
    struct Hit { float m; int16_t sel; };
    std::vector<Hit> hits;
    for (const RailTrigEntry& r : md.eventTable.entries) {
        if (r.routeID < 0) break;
        if (r.eventGate != 0) continue;
        const float m = evtsys::chainMetersAt(md, r.routeID, r.dist);
        if (m < 0.0f) continue;
        if (r.selector == 2 || r.selector == 0x15) {
            hits.push_back({m, r.selector});
            if (r.selector == 2) n2++; else n15++;
        }
    }
    printf("selector-2 events: %d, selector-0x15: %d\n", n2, n15);
    // Print station positions (authored line stations).
    for (int k = 0; k < 29; ++k) {
        if (ok && pos[k] >= 0.0f) printf("  station %2d @ %.1f m\n", k, pos[k]);
    }
    printf("-- station-band event meters (sorted):\n");
    std::stable_sort(hits.begin(), hits.end(),
                     [](const Hit& a, const Hit& b) { return a.m < b.m; });
    for (const Hit& h : hits) {
        printf("  sel %2d @ %.1f m\n", h.sel, h.m);
    }
    return 0;
}
