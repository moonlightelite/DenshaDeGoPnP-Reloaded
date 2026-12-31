// route_span_census - the routes whose rail-tag span is SHORTER than their point extent, per area pack of a map directory.
//
// trRilRoutePosToVector 0x208128 (Ghidra and Binary Ninja): with iVar4 = pointCount - 1 and span = RouteTable +0x38 - +0x34 (the active window's rail tags of the route):
//     iVar4 <= span                                  -> trRilPosToVector2(RailTable + tagStart * 16, dist, iVar4, out)
//     else tagStart != 0 and tagStart != RailTableMax -> trRilPosToVector2(base, dist, span, out)            (the window ends inside the route: the table is short at the END)
//     else (tagStart == 0 or tagStart == RailTableMax) -> the walk fallback: missing = pointCount + (tagStart - tagEnd) - 1; `if (missing * 1.25 <= dist)` the position is sampled from
//                                                         the table with dist' = dist - missing * 1.25 (the table is short at the START: its first point is the route's point `missing`),
//                                                         else the call returns -1 (no sample)
// AreaRouteBinding::samplePosition (src/assets/map_data.h) ports the first two arms and answers false for `tagStart == RailTableMax`; for `tagStart == 0` it samples the table from
// its first point with the unshifted dist. This tool counts, per pack, the routes in each arm so that the cases the walk fallback decides can be located.
//
//   route_span_census MAPDIR            (MAPDIR contains map.dat and areapacNN.dat)
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <algorithm>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: route_span_census MAPDIR [-v]\n"); return 1; }
    const std::string dir = argv[1];
    const bool verbose = argc >= 3 && std::string(argv[2]) == "-v";
    std::vector<std::string> packs;
    for (auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("areapac", 0) == 0 && e.path().extension() == ".dat") packs.push_back(e.path().string());
    }
    std::sort(packs.begin(), packs.end());
    for (const std::string& p : packs) {
        auto r2 = readFile(p);
        if (allzHeaderCheck(r2.data(), r2.size()) <= 0) continue;
        auto d2 = allzDecompress(r2.data(), r2.size());
        AreaPackData ap = parseAreaPack(parseDat(d2.data(), d2.size()));
        const int32_t railMax = static_cast<int32_t>(ap.railTable.entries.size());
        int normal = 0, shortEnd = 0, shortStart0 = 0, shortStartMax = 0, noTags = 0;
        for (size_t r = 0; r < ap.routeTable.entries.size(); ++r) {
            const RouteTableEntry& e = ap.routeTable.entries[r];
            if (e.railTagStartIdx < 0 || e.railTagEndIdx < 0) { ++noTags; continue; }
            const int32_t ext = e.pointCount - 1, span = e.railTagEndIdx - e.railTagStartIdx;
            if (ext <= span) { ++normal; continue; }
            if (e.railTagStartIdx != 0 && e.railTagStartIdx != railMax) { ++shortEnd; continue; }
            if (e.railTagStartIdx == 0) ++shortStart0; else ++shortStartMax;
            if (verbose)
                std::printf("  %s route %zu: pointCount %d tags %d..%d (span %d) missing %d  links bwd %d/%d fwd %d/%d\n", std::filesystem::path(p).filename().string().c_str(), r, e.pointCount,
                            e.railTagStartIdx, e.railTagEndIdx, span, e.pointCount - span - 1, e.backwardLinkAlt0, e.backwardLinkAlt1, e.forwardLinkAlt0, e.forwardLinkAlt1);
        }
        std::printf("%s: routes %zu rails %d: no tags %d, normal %d, short at the end %d, WALK FALLBACK: tagStart 0: %d, tagStart RailTableMax: %d\n", std::filesystem::path(p).filename().string().c_str(),
                    ap.routeTable.entries.size(), railMax, noTags, normal, shortEnd, shortStart0, shortStartMax);
    }
    return 0;
}
