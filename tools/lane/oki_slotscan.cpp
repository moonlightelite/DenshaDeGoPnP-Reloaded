// oki_slotscan.cpp - where does a map place the oki records whose RAW model slot (OKI_TAG modelIndex & 0x7fff, the OkiModelTable slot the stage lists of
// src/assets/stage_oki_lists.h are keyed by) is in a given set? (coverage census 2026-11-12: the map-animation models - the blinking crossing lamps /
// gates of the Tokaido (9559, 9560) and Chuo (443 .. 457) stage rows - and the scroll / human lists.)
//
// Build: g++ -std=c++17 -O1 -Wno-narrowing -I src -o oki_slotscan tools/lane/oki_slotscan.cpp
// usage: oki_slotscan MAPDIR SLOT[,SLOT...] [AREA_MAX [MODEL.aar OKILINE]]   (MAPDIR = Data/cddata/mapdata/tokaido_d etc.; OKILINE = the OkiLine enum value: 0 Chuo, 1 YamanoteA, 2 YamanoteB, 3 OsakaA, 4 OsakaB, 5 Tokaido)
// With the archive the entry names of the variants k = 0, 1, 2 (token + 8 * k: the map-animation / signal-lamp variants of trRilRendOki EMIT_B) are printed for every distinct (area, model).
// Per areapac: every record with a listed raw slot: record index, slot, remapped catalog id, position, rotation, flags word, the pack's rail start.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/alar.h"
#include "assets/ams_oki.h"
using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: oki_slotscan MAPDIR SLOT[,SLOT...] [AREA_MAX]\n"); return 1; }
    const std::string dir = argv[1];
    std::set<int> want;
    {
        std::stringstream ss(argv[2]);
        std::string t;
        while (std::getline(ss, t, ',')) if (!t.empty()) want.insert(std::atoi(t.c_str()));
    }
    const int areaMax = argc > 3 ? std::atoi(argv[3]) : 60;
    std::vector<ArchiveEntry> entries;
    std::vector<uint8_t> aarRaw;
    int line = -1;
    if (argc > 5) { aarRaw = readFile(argv[4]); entries = loadAlar(aarRaw.data(), aarRaw.size()); line = std::atoi(argv[5]); }
    std::set<std::pair<int, int>> seenVar;
    int total = 0;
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
            const int s2 = e.modelCatalogIndex();
            if (!want.count(s2)) continue;
            const int modelId = (s2 != 0x7fff && static_cast<size_t>(s2) < remap.size()) ? remap[s2] : -9;
            std::printf("area %2d rec %5zu slot %5d mid %5d at (%.2f, %.2f, %.2f) rot %.4f  (pack rail start %d)\n", area, i, s2, modelId, e.x, e.y, e.z, e.rotY, ap.railStart);
            if (line >= 0 && modelId >= 0 && seenVar.insert({area, modelId}).second) {
                std::printf("    variants of area %d model %d:", area, modelId);
                for (int k = 0; k < 3; ++k) {
                    const ArchiveEntry* ae = amsOkiEntry(entries, static_cast<OkiLine>(line), area, modelId, k);
                    std::printf(" k%d=%s", k, ae ? ae->name.c_str() : "(none)");
                }
                std::printf("\n");
            }
            ++n;
        }
        total += n;
    }
    std::printf("total %d records\n", total);
    return 0;
}
