// route_forward_probe.cpp - the forward route-graph distance between two route positions of a line map (RilGetRoutePosDistForword 0x209104,
// station_table.h rilRoutePosDistForward), for the register-level check of the route walk against the original: the original's _RunRoutePos
// (route, dist) at a leg start and at a standstill N metres later are two registers, the port's forward distance between them must be the
// original's runDist (route-audit item 6, Yamanote placement residual).
//   route_forward_probe <map.dat> <pointBank> <aRoute> <aDist> <bRoute> <bDist> [<expected metres>]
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
    if (argc < 7) { std::fprintf(stderr, "usage: %s <map.dat> <pointBank> <aRoute> <aDist> <bRoute> <bDist> [expected]\n", argv[0]); return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const int us = allzHeaderCheck(raw.data(), raw.size());
    std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
    const MapData md = parseMapData(parseDat(dec.data(), dec.size()));
    const int bank = std::atoi(argv[2]);
    const int ar = std::atoi(argv[3]);
    const float ad = static_cast<float>(std::atof(argv[4]));
    const int br = std::atoi(argv[5]);
    const float bd = static_cast<float>(std::atof(argv[6]));
    std::printf("routes=%zu\n", md.routeTable.count);
    if (ar < 0 || br < 0 || static_cast<size_t>(ar) >= md.routeTable.count || static_cast<size_t>(br) >= md.routeTable.count) {
        std::printf("route out of range\n");
        return 1;
    }
    const float d = rilRoutePosDistForward(md, bank, ar, ad, br, bd);
    std::printf("forward distance (%d, %.4f) -> (%d, %.4f): %.4f m\n", ar, ad, br, bd, d);
    if (argc > 7) {
        const float want = static_cast<float>(std::atof(argv[7]));
        std::printf("expected %.4f m: difference %+.4f m\n", want, d - want);
    }
    return 0;
}
