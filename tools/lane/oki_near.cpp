// oki_near.cpp - which area packs of a line list an oki record near a world position? (along-route census 2026-11-11: a building the original draws and the port does not)
//
// Build: g++ -std=c++17 -O1 -Wno-narrowing -I src -o oki_near tools/lane/oki_near.cpp
// usage: oki_near DATA_DIR MAPDIR X Z RADIUS [AREA_MAX]     (MAPDIR = cddata/mapdata/yamanoteb_d etc.; the model archive is read for the entry names: YamanoteBModel.aar)
// For every areapacNN.dat of the map: the oki records (position, rotation, model catalog index, entry name, triangle count) within RADIUS metres of (X, Z) in the horizontal plane.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/alar.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/ams_oki.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 6) { std::fprintf(stderr, "usage: oki_near DATA_DIR MAPDIR X Z RADIUS [AREA_MAX]\n"); return 1; }
    const std::string data = argv[1], dir = argv[2];
    const float X = static_cast<float>(std::atof(argv[3])), Z = static_cast<float>(std::atof(argv[4])), R = static_cast<float>(std::atof(argv[5]));
    const int areaMax = argc > 6 ? std::atoi(argv[6]) : 40;
    auto aarRaw = readFile(data + "/YamanoteBModel.aar");
    auto entries = loadAlar(aarRaw.data(), aarRaw.size());
    for (int area = 0; area <= areaMax; ++area) {
        char pn[64];
        std::snprintf(pn, sizeof pn, "/areapac%02d.dat", area);
        auto praw = readFile(dir + pn);
        if (praw.empty()) continue;
        auto pdec = allzDecompress(praw.data(), praw.size());
        AreaPackData ap = parseAreaPack(parseDat(pdec.data(), pdec.size()));
        const auto& remap = ap.okiModelTable.entries;
        int n = 0;
        for (size_t i = 0; i < ap.okiTable.entries.size(); ++i) {
            const auto& e = ap.okiTable.entries[i];
            if (std::hypot(e.x - X, e.z - Z) > R) continue;
            const uint16_t s2 = e.modelCatalogIndex();
            int modelId = -9;
            if (s2 != 0x7fffu && s2 < remap.size()) modelId = remap[s2];
            const ArchiveEntry* ae = modelId >= 0 ? amsOkiEntry(entries, OkiLine::YamanoteB, area, modelId) : nullptr;
            int ntri = -1;
            if (ae) {
                auto blk = extractAlarEntry(aarRaw.data(), aarRaw.size(), *ae);
                ntri = decodeAmsOkiBlock(blk.data(), blk.size()).triangles;
            }
            std::printf("area %2d rec %5zu mi=%5u mid=%4d %-28s ntri=%3d at (%.2f, %.2f, %.2f) rot %.4f\n", area, i, (unsigned)s2, modelId, ae ? ae->name.c_str() : "(no entry)", ntri, e.x, e.y, e.z, e.rotY);
            ++n;
        }
        if (n) std::printf("area %d: %d records within %.0f m (pack rail start %d, %zu oki records in all)\n", area, n, R, ap.railStart, ap.okiTable.entries.size());
    }
    return 0;
}
