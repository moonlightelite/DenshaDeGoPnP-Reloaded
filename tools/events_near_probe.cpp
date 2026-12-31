// events_near_probe.cpp - the original's _EventList (trEvInitMainEventTable 0x1c1adc, assets/station_table.h) around one position.
//   events_near_probe <map.dat> <stageDir> <pointBank> <pos> <before> <after>
// Prints every event whose route-graph position lies in [pos - before, pos + after] (selector, position relative to `pos`, route, dist).
// Used by the HUD start-state audit: which speed-limit / ATC / signal events lie behind and ahead of a run's start marker.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/station_table.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr, "usage: %s <map.dat> <stageDir> <pointBank> <pos> <before> <after>\n", argv[0]);
        return 2;
    }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const int us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    const MapData md = parseMapData(parseDat(dec.data(), dec.size()));
    const int dir = std::atoi(argv[2]), bank = std::atoi(argv[3]);
    const float pos = static_cast<float>(std::atof(argv[4])), before = static_cast<float>(std::atof(argv[5])), after = static_cast<float>(std::atof(argv[6]));
    const std::vector<StationEvent> ev = buildMainEventList(md, dir, bank);
    std::printf("event list %zu, window [%.2f, %.2f]\n", ev.size(), pos - before, pos + after);
    for (size_t i = 0; i < ev.size(); ++i) {
        if (ev[i].pos < pos - before || ev[i].pos > pos + after) continue;
        std::printf("ev %4zu sel 0x%02x pos %10.3f rel %+9.3f route %5d dist %8.3f aux %d\n", i, ev[i].type, ev[i].pos, ev[i].pos - pos, ev[i].route, ev[i].dist, ev[i].aux);
    }
    return 0;
}
