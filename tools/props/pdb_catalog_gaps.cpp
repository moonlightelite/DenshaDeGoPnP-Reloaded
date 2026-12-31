// pdb_catalog_gaps.cpp (props area) - for each areapac given, print the raw catalog entry count and the catalog
// indices that decodePdbModelCatalog drops (no decodable geometry). The vector it returns is compacted, while the
// loader indexes it by the placement's raw model index (main.cpp: catalog[mi]), so every model after a gap is
// shifted and the placements past the end are skipped. The oki token tables are indexed by the raw index.
//   pdb_catalog_gaps Data/cddata/mapdata/osakaa_d/areapac01.dat ...
// Build: g++ -std=c++17 -O1 -I src tools/props/pdb_catalog_gaps.cpp -o pdb_catalog_gaps
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/texture_mesh.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: pdb_catalog_gaps <areapac.dat> ...\n");
        return 1;
    }
    for (int a = 1; a < argc; ++a) {
        std::ifstream f(argv[a], std::ios::binary);
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        std::vector<uint8_t> outerRaw = allzDecompress(raw.data(), raw.size());
        DatContainer outer = parseDat(outerRaw.data(), outerRaw.size());
        if (outer.entryCount < 2) {
            std::printf("%s: no catalog\n", argv[a]);
            continue;
        }
        std::vector<uint8_t> catRaw = outer.getEntryData(1);
        DatContainer cat = parseDat(catRaw.data(), catRaw.size());
        auto dec = decodePdbModelCatalog(raw.data(), raw.size(), 0, 2048, -1);
        std::set<int> have;
        for (const auto& m : dec) have.insert(m.catalogIndex);
        std::vector<uint32_t> gaps;
        for (uint32_t m = 0; m < cat.entryCount; ++m)
            if (!have.count(static_cast<int>(m))) gaps.push_back(m);
        std::printf("%s entries=%u decodable=%zu gaps=%zu", argv[a], cat.entryCount, dec.size(), gaps.size());
        for (size_t k = 0; k < gaps.size() && k < 16; ++k) std::printf(" %u", gaps[k]);
        std::printf("\n");
        // decodePdbModelCatalogRaw: one slot per raw entry; every decodable model must sit at its own index with
        // the same geometry as the compacted decode.
        auto rawCat = decodePdbModelCatalogRaw(raw.data(), raw.size(), 0, 2048, -1);
        size_t nonEmpty = 0, misIndexed = 0, geomDiff = 0;
        for (size_t i = 0; i < rawCat.size(); ++i) {
            if (rawCat[i].catalogIndex != static_cast<int>(i)) ++misIndexed;
            if (!rawCat[i].xyz.empty()) ++nonEmpty;
        }
        for (const auto& d : dec) {
            if (d.catalogIndex < 0 || static_cast<size_t>(d.catalogIndex) >= rawCat.size() ||
                rawCat[static_cast<size_t>(d.catalogIndex)].xyz != d.xyz)
                ++geomDiff;
        }
        std::printf("  raw: size=%zu (entries %u) nonEmpty=%zu misIndexed=%zu geomDiff=%zu\n", rawCat.size(),
                    cat.entryCount, nonEmpty, misIndexed, geomDiff);
    }
    return 0;
}
