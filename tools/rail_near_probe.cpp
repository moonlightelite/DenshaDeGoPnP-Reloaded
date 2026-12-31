// rail_near_probe.cpp - find the RailTable records nearest a world (x,z) point in the
// areapac files of one map directory, print their y and distance. The wheel-contact probe:
// the rendered car anchor ([tkcar] O=) vs the rail line y the track renderer draws.
//   rail_near_probe <mapdir-file...> <x> <z> [radius]
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: %s <areapac.dat...> <x> <z> [radius]\n", argv[0]); return 2; }
    const float px = std::strtof(argv[argc - 2], nullptr);
    const float pz = std::strtof(argv[argc - 1], nullptr);
    const float radius = 30.0f;
    for (int a = 1; a < argc - 2; ++a) {
        const char* path = argv[a];
        std::ifstream f(path, std::ios::binary);
        if (!f) continue;
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const int us = allzHeaderCheck(raw.data(), raw.size());
        std::vector<uint8_t> dec = us > 0 ? allzDecompress(raw.data(), raw.size()) : raw;
        DatContainer c;
        try { c = parseDat(dec.data(), dec.size()); } catch (...) { std::printf("%s: parseDat failed\n", path); continue; }
        if (c.entryCount <= 0) continue;
        auto entry0 = c.getEntryData(0);
        if (entry0.size() < 12) continue;
        uint32_t nestedMagic = 0;
        std::memcpy(&nestedMagic, entry0.data() + 4, sizeof(nestedMagic));
        if (nestedMagic != kDatMagic) { std::printf("%s: no nested dat (magic %08x)\n", path, nestedMagic); continue; }
        DatContainer scenery;
        try { scenery = parseDat(entry0.data() + 4, entry0.size() - 4); } catch (...) { std::printf("%s: nested parse failed\n", path); continue; }
        if (scenery.entryCount < 2) continue;
        auto railData = scenery.getEntryData(1);
        RailTable rt;
        try { rt = parseRailTable(railData.data(), railData.size()); } catch (...) { std::printf("%s: rail parse failed\n", path); continue; }
        if (scenery.entryCount > 2) {
            auto subData = scenery.getEntryData(2);
            try {
                SubRailTable st = parseSubRailTable(subData.data(), subData.size());
                int sb = -1; float sbD = radius;
                for (size_t i = 0; i < st.entries.size(); ++i) {
                    const float dx = st.entries[i].x - px, dz = st.entries[i].z - pz;
                    const float d = std::sqrt(dx * dx + dz * dz);
                    if (d < sbD) { sb = (int)i; sbD = d; }
                }
                if (sb >= 0)
                    std::printf("%s: SUB nearest idx=%d d=%.2f y=%.3f (x=%.2f z=%.2f)\n",
                                path, sb, sbD, st.entries[sb].y, st.entries[sb].x, st.entries[sb].z);
            } catch (...) {}
        }
        int best = -1; float bestD = radius;
        int second = -1; float secondD = radius;
        for (size_t i = 0; i < rt.entries.size(); ++i) {
            const float dx = rt.entries[i].x - px, dz = rt.entries[i].z - pz;
            const float d = std::sqrt(dx * dx + dz * dz);
            if (d < bestD) { second = best; secondD = bestD; best = (int)i; bestD = d; }
            else if (d < secondD) { second = (int)i; secondD = d; }
        }
        {
            float xlo = 1e9f, xhi = -1e9f, zlo = 1e9f, zhi = -1e9f, ylo = 1e9f, yhi = -1e9f;
            for (const auto& e : rt.entries) {
                xlo = std::min(xlo, e.x); xhi = std::max(xhi, e.x);
                zlo = std::min(zlo, e.z); zhi = std::max(zhi, e.z);
                ylo = std::min(ylo, e.y); yhi = std::max(yhi, e.y);
            }
            std::printf("%s: rails n=%zu x[%.0f..%.0f] z[%.0f..%.0f] y[%.2f..%.2f]\n",
                        path, rt.entries.size(), xlo, xhi, zlo, zhi, ylo, yhi);
        }
        if (best < 0) { std::printf("%s: no rail record within %.1f m\n", path, radius); continue; }
        std::printf("%s: nearest idx=%d d=%.2f y=%.3f (x=%.2f z=%.2f type=%d) second idx=%d d=%.2f y=%.3f\n",
                    path, best, bestD, rt.entries[best].y, rt.entries[best].x, rt.entries[best].z,
                    rt.entries[best].railTypeAndFlags & 0x3ff,
                    second, secondD, second >= 0 ? rt.entries[second].y : 0.0f);
    }
    return 0;
}
