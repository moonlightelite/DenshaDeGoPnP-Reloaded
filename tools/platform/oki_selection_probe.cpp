// oki_selection_probe.cpp - the oki placement set the clean room draws for one frame, computed offline (no GL).
//
// Build: g++ -std=c++17 -O1 -w -I src -o oki_selection_probe tools/platform/oki_selection_probe.cpp
// usage: oki_selection_probe DATA_DIR AREA CURSOR DIAGRAM TIMEMODE VIEWTYPE
//   DATA_DIR  the game Data dir (contains cddata/mapdata/yamanoteb_d)
//   AREA      areapac index (1 = areapac01.dat, the Osaki cab)
//   CURSOR    the pack-local RailTable index the engine windows by (the "[okiwin] cursor=N" value of a live run)
//   DIAGRAM   global diagram index (1 = YAMANOTE 01)
//   TIMEMODE  bgMapTimeMode: 0 day, 1 night
//   VIEWTYPE  window stride class (1 = cab)
// Output (stdout):
//   CAT n                   PDB catalog size (the engine's modelCatalogSize)
//   W n                     windowed placements before the stage pass (overlapping spans listed twice, as the engine does)
//   D slot x y z            placements the stage delete list removes
//   K slot x y z dsc flags  placements kept = the drawn set before the renderer's own culls
// Same call chain as main.cpp buildAreaObjectsFor: resolveOkiPlacementsWindowed -> applyStageOkiFlags.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/texture_mesh.h"
#include "graphics/oki_stage_flags.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr, "usage: oki_selection_probe DATA_DIR AREA CURSOR DIAGRAM TIMEMODE VIEWTYPE\n");
        return 1;
    }
    const std::string dir = std::string(argv[1]) + "/cddata/mapdata/yamanoteb_d";
    const int area = std::atoi(argv[2]);
    const int cursor = std::atoi(argv[3]);
    const int diagram = std::atoi(argv[4]);
    const int timeMode = std::atoi(argv[5]);
    const int viewType = std::atoi(argv[6]);
    char pn[64];
    std::snprintf(pn, sizeof pn, "/areapac%02d.dat", area);
    const std::vector<uint8_t> raw = readFile(dir + pn);
    if (raw.empty()) {
        std::fprintf(stderr, "cannot read %s%s\n", dir.c_str(), pn);
        return 1;
    }
    const std::vector<uint8_t> dec = allzDecompress(raw.data(), raw.size());
    const AreaPackData ap = parseAreaPack(parseDat(dec.data(), dec.size()));
    // main.cpp: packNN = 50 + nn for the yamanoteb bands (it keys the cell table; the model count does not depend on it)
    const auto catalog = decodePdbModelCatalog(raw.data(), raw.size(), 0, 2048, 50 + area);
    const int catSize = static_cast<int>(catalog.size());
    std::printf("CAT %d\n", catSize);

    std::vector<OkiPlacement> places =
        resolveOkiPlacementsWindowed(ap, catSize, cursor, viewType, 375.0f, area);
    std::printf("W %zu\n", places.size());

    const int row = okiStageRow(diagram, timeMode);
    if (row >= 0) {
        const StageOkiLists& L = kStageOkiLists[row];
        for (const auto& p : places)
            if (p.rawModelIndex >= 0 && okiStageListHas(L.del, p.rawModelIndex))
                std::printf("D %d %.4f %.4f %.4f\n", p.rawModelIndex, p.x, p.y, p.z);
    }
    applyStageOkiFlags(places, row, okiEarlyLately(diagram));
    for (const auto& p : places)
        std::printf("K %d %.4f %.4f %.4f %u %x\n", p.rawModelIndex, p.x, p.y, p.z,
                    static_cast<unsigned>(p.distanceScaleClass), static_cast<unsigned>(p.flags));
    return 0;
}
