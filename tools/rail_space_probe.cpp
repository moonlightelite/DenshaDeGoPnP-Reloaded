// rail_space_probe.cpp - route-graph metres (the original's RilGetRoutePosDistForword frame, assets/station_table.h) against the rail-index metres
// (RouteTableEntry.railStartIdx * 1.25: the space the port's scenery and chain index live in) along the base-start walk of a line map.
//   rail_space_probe <map.dat> <pointBank> [route...]
// Prints, for the listed routes (default: every 20th hop) and the end of the walk: the route's start in walk metres, railStartIdx * 1.25, their difference, and
// the part of the difference that the hop edges (cantDivA / cantDivB against the 1.25 m a rail step would be) account for. Route-audit item 6 (Yamanote placement
// residual): the drift of the two spaces along the line is the decimetre the fits need (+0.22 m at 6989 m).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/station_table.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s <map.dat> <pointBank> [route...]\n", argv[0]); return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const int us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    const MapData md = parseMapData(parseDat(dec.data(), dec.size()));
    const int bank = std::atoi(argv[2]);
    std::set<int> want;
    double winLo = 1.0, winHi = 0.0;   // w=LO:HI lists every route whose walk interval touches [LO, HI] metres
    for (int i = 3; i < argc; ++i) {
        if (std::sscanf(argv[i], "w=%lf:%lf", &winLo, &winHi) == 2) continue;
        want.insert(std::atoi(argv[i]));
    }
    std::vector<char> seen(md.routeTable.count, 0);
    int r = md.routeTable.baseStartRoute, hop = 0;
    double walk = 0.0, edgeDev = 0.0;
    double d0 = 0.0;
    bool first = true;
    while (r >= 0 && static_cast<size_t>(r) < md.routeTable.count && !seen[static_cast<size_t>(r)]) {
        seen[static_cast<size_t>(r)] = 1;
        const RouteTableEntry& e = md.routeTable.entries[static_cast<size_t>(r)];
        const double rail = static_cast<double>(e.railStartIdx) * 1.25;
        if (first) { d0 = rail - walk; first = false; }
        const double routeEnd = walk + (e.pointCount - 1) * 1.25;
        const bool inWindow = winLo <= winHi && routeEnd >= winLo && walk <= winHi;
        if (want.count(r) || inWindow || (want.empty() && winLo > winHi && hop % 20 == 0))
            std::printf("hop %4d r%-5d walk %10.3f  rail*1.25 %10.3f  diff %9.3f (vs the first route %+8.3f)  edge deviation so far %+8.3f\n", hop, r, walk, rail, rail - walk, (rail - walk) - d0, edgeDev);
        int sel = 0;
        if (bank != 0) sel = ((md.pointPack[static_cast<size_t>(r)].forwardBranchMask >> ((bank - 1) & 0xff)) ^ 1u) & 1u;
        const int next = sel ? e.forwardLinkAlt1 : e.forwardLinkAlt0;
        const double len = (e.pointCount - 1) * 1.25;
        const double edge = sel ? e.cantDivB : e.cantDivA;
        walk += len + edge;
        edgeDev += edge - 1.25;
        r = next;
        ++hop;
    }
    std::printf("walk: %d hops, %.3f m, edge deviation %+0.3f\n", hop, walk, edgeDev);
    return 0;
}
