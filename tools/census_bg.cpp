// Census: full selector histogram per shipped map pack — does the map data
// carry bg-change events (0xbf..0xc1) for in-run dawn/dusk transitions, and
// how do the station-band selectors compare?
// Usage: census_bg [lineDir ...]   (default: all six shipped packs)
#include "../src/assets/allz.h"
using namespace dgf;
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include "../src/assets/route_loader.h"
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    const std::string data = "$HOME/code/dgtyp3zzzz.tar/Data";
    const char* def[] = {"yamanotea_d", "yamanoteb_d", "tokaido_d",
                         "osaka_d", "chuoa_d", "chuob_d"};
    std::vector<const char*> dirs;
    for (int i = 1; i < argc; ++i) dirs.push_back(argv[i]);
    if (dirs.empty()) for (const char* d : def) dirs.push_back(d);
    for (const char* dir : dirs) {
        std::ifstream f(data + "/cddata/mapdata/" + dir + "/map.dat",
                        std::ios::binary);
        if (!f) { printf("%s: open fail\n", dir); continue; }
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                 std::istreambuf_iterator<char>());
        int32_t usz = allzHeaderCheck(raw.data(), raw.size());
        if (usz <= 0) { printf("%s: allz fail\n", dir); continue; }
        auto dec = allzDecompress(raw.data(), raw.size());
        auto c = parseDat(dec.data(), dec.size());
        MapData md = parseMapData(c);
        std::map<int, int> selHist, gatedHist;
        int events = 0, gated = 0;
        for (const RailTrigEntry& r : md.eventTable.entries) {
            if (r.routeID < 0) break;
            if (r.eventGate != 0) { ++gatedHist[r.selector]; ++gated; continue; }
            ++selHist[r.selector];
            ++events;
        }
        printf("  (bypass rows: %d)\n", gated);
        printf("%s: event rows %d\n", dir, events);
        for (const auto& kv : selHist) {
            const bool stationBand = (kv.first == 2 || kv.first == 0x15);
            const bool bg = (kv.first >= 0xbf && kv.first <= 0xc1);
            const bool roof = (kv.first >= 0xb4);
            if (stationBand || bg || roof)
                printf("  sel 0x%02x (%d)%s%s: %d\n", kv.first, kv.first,
                       bg ? " BG-CHANGE" : "",
                       roof ? " ROOF" : "", kv.second);
        for (const auto& kv : gatedHist) {
            if (kv.first >= 0xbf && kv.first <= 0xc1)
                printf("  BYPASS sel 0x%02x BG-CHANGE: %d\n", kv.first,
                       kv.second);
        }
        }
    }
    return 0;
}
