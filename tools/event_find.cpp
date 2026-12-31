// event_find.cpp - list the _EventTable records of a shipped map.dat that match a selector (and optionally an aux id).
//   event_find <Data dir> <map dir name e.g. yamanoteb_d> <selector hex> [aux hex]
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <string>
#include <fstream>
#include <iterator>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    const std::string path = std::string(argv[1]) + "/cddata/mapdata/" + argv[2] + "/map.dat";
    std::ifstream f(path, std::ios::binary);
    if (!f) { std::printf("missing %s\n", path.c_str()); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto dec = allzDecompress(raw.data(), raw.size());
    auto c = parseDat(dec.data(), dec.size());
    MapData map = parseMapData(c);
    const int sel = static_cast<int>(std::strtol(argv[3], nullptr, 16));
    const bool haveAux = argc > 4;
    const int aux = haveAux ? static_cast<int>(std::strtol(argv[4], nullptr, 16)) : 0;
    int idx = 0;
    for (const auto& e : map.eventTable.entries) {
        if (e.routeID < 0) break;
        if (e.selector == sel && (!haveAux || e.auxTriggerId == aux))
            std::printf("rec %d sel %#x route %d dist %.3f gate %d dir %d aux %#x\n", idx, e.selector, e.routeID, e.dist,
                        e.eventGate, e.lineDirection, e.auxTriggerId);
        ++idx;
    }
    return 0;
}
