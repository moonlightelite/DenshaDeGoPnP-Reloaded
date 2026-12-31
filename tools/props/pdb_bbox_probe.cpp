// pdb_bbox_probe.cpp (props area) - print the bounding box of PDB catalog models (areapac, y up) for a
// list of model ids, to compare against the .ams (ALMS) mesh extents of the same model id.
//   pdb_bbox_probe Data/cddata/mapdata/yamanoteb_d/areapac01.dat 554 569 111 22
// Build: g++ -std=c++17 -O1 -I src tools/props/pdb_bbox_probe.cpp -o pdb_bbox_probe
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <algorithm>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/map_data.h"
#include "assets/texture_mesh.h"

using namespace dgf;

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: pdb_bbox_probe <areapac.dat> <model ids...>\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto catalog = decodePdbModelCatalog(raw.data(), raw.size(), 0, 2048, -1);
    std::printf("catalog models: %zu\n", catalog.size());
    for (int a = 2; a < argc; ++a) {
        const size_t m = (size_t)std::atoi(argv[a]);
        if (m >= catalog.size()) { std::printf("model %zu: out of catalog\n", m); continue; }
        const auto& c = catalog[m];
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (size_t k = 0; k + 2 < c.xyz.size(); k += 3)
            for (int j = 0; j < 3; ++j) { lo[j] = std::min(lo[j], c.xyz[k + j]); hi[j] = std::max(hi[j], c.xyz[k + j]); }
        std::printf("model %zu: verts=%zu quads=%zu catalogIndex=%d bbox x[%.2f,%.2f] y[%.2f,%.2f] z[%.2f,%.2f] height=%.2f\n",
                    m, c.xyz.size() / 3, c.quads.size() / 4, c.catalogIndex, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], c.height);
    }
    return 0;
}
