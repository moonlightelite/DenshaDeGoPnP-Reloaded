// map_probe.cpp — dump the route-chain + maphead structure of a line's
// map.dat (diagnostic for the B-pack station chain). Builds against the
// impl headers; no GL.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>

#include "../src/assets/allz.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: map_probe <map.dat>\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::fprintf(stderr, "open failed\n"); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    int32_t us = allzHeaderCheck(raw.data(), (int)raw.size());
    if (us <= 0) { std::fprintf(stderr, "not allz\n"); return 1; }
    auto dec = allzDecompress(raw.data(), (int)raw.size());
    auto cont = parseDat(dec.data(), dec.size());
    MapData m = parseMapData(cont);
    std::printf("routes=%u events=%zu mapheads=%zu\n",
                m.routeTable.count, m.eventTable.entries.size(),
                m.mapHeads.size());

    // Forward chain from route 2 (the A-builder origin).
    for (int origin : {0, 1, 2, 3}) {
        std::vector<int> chain;
        std::vector<bool> seen(m.routeTable.count, false);
        int cur = origin;
        while (cur >= 0 && (size_t)cur < m.routeTable.count && !seen[cur]) {
            seen[cur] = true;
            chain.push_back(cur);
            const RouteTableEntry& e = m.routeTable.entries[cur];
            cur = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
        }
        double cum = 0;
        for (size_t i = 0; i < chain.size(); i++)
            cum += (m.routeTable.entries[chain[i]].pointCount - 1) * 1.25;
        std::printf("chain origin=%d len=%zu meters=%.1f end_route=%d\n",
                    origin, chain.size(), cum, cur);
        if (origin == 2) {
            std::printf("  TAIL:");
            for (size_t i = chain.size() >= 6 ? chain.size() - 6 : 0; i < chain.size(); i++) {
                const RouteTableEntry& e = m.routeTable.entries[chain[i]];
                std::printf(" r%d(f%d,%d)", chain[i], e.forwardLinkAlt0, e.forwardLinkAlt1);
            }
            std::printf("\n");
            for (size_t i = 0; i < chain.size() && i < 12; i++) {
                const RouteTableEntry& e = m.routeTable.entries[chain[i]];
                std::printf("  [%zu] route=%d rail=%d..%d pts=%d fwd0=%d fwd1=%d\n",
                            i, chain[i], e.railStartIdx, e.railEndIdx,
                            e.pointCount, e.forwardLinkAlt0, e.forwardLinkAlt1);
            }
            if (chain.size() > 12)
                std::printf("  ... %zu more\n", chain.size() - 12);
        }
    }
    // Full-loop walk with backward-link repair: at a dead end, find the
    // route whose backward link points at the dead route and continue.
    if (argc >= 3 && std::string(argv[2]) == "loop") {
        int origin = (argc >= 4) ? std::atoi(argv[3]) : 2;
        std::vector<int> chain;
        std::vector<bool> seen(m.routeTable.count, false);
        int cur = origin;
        int repairs = 0;
        while (cur >= 0 && (size_t)cur < m.routeTable.count && !seen[cur]) {
            seen[cur] = true;
            chain.push_back(cur);
            const RouteTableEntry& e = m.routeTable.entries[cur];
            int nxt = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
            if (nxt < 0) {
                // backward-link repair: successor S has S.backward == cur
                int found = -1;
                for (uint32_t r = 0; r < m.routeTable.count; ++r) {
                    const RouteTableEntry& b = m.routeTable.entries[r];
                    if (b.backwardLinkAlt0 == cur || b.backwardLinkAlt1 == cur) {
                        found = (int)r; break;
                    }
                }
                if (found >= 0 && !seen[found]) { nxt = found; ++repairs; }
            }
            cur = nxt;
        }
        double cum = 0;
        for (size_t i = 0; i < chain.size(); i++)
            cum += (m.routeTable.entries[chain[i]].pointCount - 1) * 1.25;
        std::printf("LOOP walk origin=%d len=%zu meters=%.1f repairs=%d end=%d\n",
                    origin, chain.size(), cum, repairs, cur);
        return 0;
    }
    // Alt0 walk WITH tag dump: argv[2]="alt0tags", argv[3]=start.
    if (argc >= 4 && std::string(argv[2]) == "alt0tags") {
        int cur = std::atoi(argv[3]);
        std::vector<bool> seen(m.routeTable.count, false);
        int hops = 0, zeroTags = 0;
        double meters = 0;
        while (cur >= 0 && (size_t)cur < m.routeTable.count && !seen[cur]) {
            seen[cur] = true;
            const RouteTableEntry& e = m.routeTable.entries[cur];
            if (e.railTagStartIdx == 0 && e.railTagEndIdx == 0) ++zeroTags;
            if (hops < 40)
                std::printf("  hop%3d r%4d tags=[%d,%d] pts=%d len=%.0fm\n",
                            hops, cur, e.railTagStartIdx, e.railTagEndIdx,
                            e.pointCount, (e.pointCount - 1) * 1.25);
            meters += (e.pointCount - 1) * 1.25;
            ++hops;
            cur = e.forwardLinkAlt0;
        }
        std::printf("ALT0TAGS from %d: hops=%d zeroTags=%d meters=%.1f end=%d\n",
                    std::atoi(argv[3]), hops, zeroTags, meters, cur);
        return 0;
    }
    // Alt0-only walk (the native _CurrentPoint=0 semantics): strictly
    // forwardLinkAlt0, fail on -1. argv[2]="alt0", argv[3]=start id.
    if (argc >= 4 && std::string(argv[2]) == "alt0") {
        int cur = std::atoi(argv[3]);
        std::vector<bool> seen(m.routeTable.count, false);
        int hops = 0;
        double meters = 0;
        while (cur >= 0 && (size_t)cur < m.routeTable.count && !seen[cur]) {
            seen[cur] = true;
            const RouteTableEntry& e = m.routeTable.entries[cur];
            meters += (e.pointCount - 1) * 1.25;
            ++hops;
            cur = e.forwardLinkAlt0;   // UNCONDITIONAL Alt0 (native semantics)
        }
        std::printf("ALT0 walk from %d: hops=%d meters=%.1f end=%d\n",
                    std::atoi(argv[3]), hops, meters, cur);
        return 0;
    }
    // Route record dump: argv[2]="route", argv[3]=id.
    if (argc >= 4 && std::string(argv[2]) == "route") {
        int id = std::atoi(argv[3]);
        if (id >= 0 && (size_t)id < m.routeTable.count) {
            const RouteTableEntry& e = m.routeTable.entries[id];
            std::printf("route %d: rails=%d..%d pts=%d tag=[%d,%d]"
                        " fwd=(%d,%d) bwd=(%d,%d) len=%.1fm\n",
                        id, e.railStartIdx, e.railEndIdx, e.pointCount,
                        e.railTagStartIdx, e.railTagEndIdx,
                        e.forwardLinkAlt0, e.forwardLinkAlt1,
                        e.backwardLinkAlt0, e.backwardLinkAlt1,
                        (e.pointCount - 1) * 1.25);
        } else {
            std::printf("route %d out of range (%u)\n", id, m.routeTable.count);
        }
        return 0;
    }
    // Dump a specific route chain: argv[2] = route id (walk fwd from it).
    if (argc >= 3 && std::string(argv[2]) != "rail" && std::string(argv[2]) != "arc" && std::string(argv[2]) != "loop") {
        int start = std::atoi(argv[2]);
        std::vector<int> chain;
        std::vector<bool> seen(m.routeTable.count, false);
        int cur = start;
        while (cur >= 0 && (size_t)cur < m.routeTable.count && !seen[cur]) {
            seen[cur] = true;
            chain.push_back(cur);
            const RouteTableEntry& e = m.routeTable.entries[cur];
            cur = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
        }
        double cum = 0;
        for (size_t i = 0; i < chain.size(); i++)
            cum += (m.routeTable.entries[chain[i]].pointCount - 1) * 1.25;
        std::printf("chain from route %d: len=%zu meters=%.1f end=%d\n",
                    start, chain.size(), cum, cur);
        const RouteTableEntry& e0 = m.routeTable.entries[start];
        std::printf("  start route rails=%d..%d pts=%d\n",
                    e0.railStartIdx, e0.railEndIdx, e0.pointCount);
        return 0;
    }
    // 3D arc of a chain: argv[2]="arc", argv[3]=origin route.
    if (argc >= 4 && std::string(argv[2]) == "arc") {
        int origin = std::atoi(argv[3]);
        std::vector<int> chain;
        std::vector<bool> seen(m.routeTable.count, false);
        int cur = origin;
        while (cur >= 0 && (size_t)cur < m.routeTable.count && !seen[cur]) {
            seen[cur] = true;
            chain.push_back(cur);
            const RouteTableEntry& e = m.routeTable.entries[cur];
            cur = (e.forwardLinkAlt0 >= 0) ? e.forwardLinkAlt0 : e.forwardLinkAlt1;
        }
        double arc3d = 0;
        double arcRail = 0;
        for (size_t i = 0; i < chain.size(); i++) {
            const RouteTableEntry& e = m.routeTable.entries[chain[i]];
            double dx = e.endX - e.startX, dy = e.endY - e.startY, dz = e.endZ - e.startZ;
            arc3d += std::sqrt(dx*dx + dy*dy + dz*dz);
            arcRail += (e.railEndIdx - e.railStartIdx);
        }
        std::printf("ARC origin=%d routes=%zu rail_span=%.0f arc3d=%.1f m (rails x 1.25 = %.1f)\n",
                    origin, chain.size(), arcRail, arc3d, arcRail * 1.25);
        return 0;
    }
    // Find routes containing specific rails (argv[2]="rail", argv[3]=rail).
    if (argc >= 4 && std::string(argv[2]) == "rail") {
        int rail = std::atoi(argv[3]);
        int hits = 0;
        for (uint32_t r = 0; r < m.routeTable.count && hits < 12; ++r) {
            const RouteTableEntry& e = m.routeTable.entries[r];
            if (rail >= e.railStartIdx && rail <= e.railEndIdx) {
                std::printf("rail %d in route %u rails=%d..%d pts=%d bwd=(%d,%d) fwd=(%d,%d)\n",
                            rail, r, e.railStartIdx, e.railEndIdx, e.pointCount,
                            e.backwardLinkAlt0, e.backwardLinkAlt1,
                            e.forwardLinkAlt0, e.forwardLinkAlt1);
                ++hits;
            }
        }
        if (!hits) std::printf("rail %d: NO route contains it\n", rail);
        return 0;
    }
    // Mapheads: the zone boundaries + the unknown word.
    for (size_t k = 0; k < m.mapHeads.size() && k < 45; k++)
        std::printf("head[%zu] lower=%d upper=%d u0c=%d\n", k,
                    m.mapHeads[k].lowerBound, m.mapHeads[k].upperBound,
                    m.mapHeads[k].unknown0C);
    return 0;
}
// extended: chain tail + death route
