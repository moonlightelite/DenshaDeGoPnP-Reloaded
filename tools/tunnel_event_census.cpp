// tunnel_event_census - how many tunnel events (selectors 0xb4..0xb7) do the shipped line maps carry?
//
// The original sets the tunnel flag (setTunnelFlg 0x6d2450, which switches TunnelRegist's resistance on and takes the rolling-resistance weather
// factor to 1) in setFrontSectionSE 0x1bbe60 (selectors 0xb4 / 0xb5, a lookahead over the event list) and clears it in controlRoofEvent 0x1bba94
// (0xb7). The port ports only the clear; this census says on which lines the missing set matters.
//
//   tunnel_event_census MAPDIR [MAPDIR ...]      (MAPDIR contains map.dat)
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/map_data.h"
using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: tunnel_event_census MAPDIR [MAPDIR ...]\n"); return 1; }
    for (int a = 1; a < argc; ++a) {
        std::ifstream mf(std::string(argv[a]) + "/map.dat", std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(mf)), {});
        if (allzHeaderCheck(raw.data(), raw.size()) <= 0) { std::printf("%s: map.dat unreadable\n", argv[a]); continue; }
        auto dec = allzDecompress(raw.data(), raw.size());
        MapData m = parseMapData(parseDat(dec.data(), dec.size()));
        std::map<int, int> bySel;      // selector -> events (gate 0 only: the main EventList include rows)
        std::map<int, int> bySelAll;   // every row
        int total = 0;
        for (const RailTrigEntry& r : m.eventTable.entries) {
            if (r.routeID < 0) break;
            ++total;
            if (r.selector >= 0xb4 && r.selector <= 0xb7) {
                ++bySelAll[r.selector];
                if (r.eventGate == 0) ++bySel[r.selector];
            }
        }
        std::printf("%s: %d events;", argv[a], total);
        for (int s = 0xb4; s <= 0xb7; ++s)
            std::printf("  0x%02x: %d (gate0 %d)", s, bySelAll[s], bySel[s]);
        std::printf("\n");
    }
    return 0;
}
