// pdb_uvmatch.cpp — find PDB catalog quads whose RAW corner UVs equal the
// captured GPU-space uvs (or 16× them). Matching exact corner value SETS,
// not just deltas, so a hit identifies the very quad the original drew.
#include "assets/texture_mesh.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#include <string>
#include <set>
#include <algorithm>

using namespace dgf;

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : "Data/cddata/mapdata/yamanotea_d";
    // captured GPU uv corner sets (s16 @+15, shader /4096):
    // WALL quad 1 (v7920-7923): u{1499,1515} v{2,699}
    struct Pat { const char* name; std::vector<std::pair<int,int>> corners; };
    Pat pats[] = {
        {"WALL", {{1499,699},{1515,699},{1515,2},{1499,2}}},
        {"GND",  {{4058,3659},{4058,3643},{4052,3643},{4052,3659}}},
    };
    int hits = 0;
    for (int p = 0; p < 29; ++p) {
        char path[512];
        snprintf(path, sizeof path, "%s/areapac%02d.dat", dir, p);
        std::ifstream f(path, std::ios::binary);
        if (!f) continue;
        std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), {});
        std::vector<PdbCatalogModel> cat;
        try { cat = decodePdbModelCatalog(raw.data(), raw.size(), 0, 2048); }
        catch (...) { continue; }
        for (size_t mi = 0; mi < cat.size(); ++mi) {
            const auto& m = cat[mi];
            for (size_t q = 0; q + 7 < m.quadUv.size(); q += 8) {
                int us[4] = {(uint16_t)m.quadUv[q+0], (uint16_t)m.quadUv[q+2], (uint16_t)m.quadUv[q+4], (uint16_t)m.quadUv[q+6]};
                int vs[4] = {(uint16_t)m.quadUv[q+1], (uint16_t)m.quadUv[q+3], (uint16_t)m.quadUv[q+5], (uint16_t)m.quadUv[q+7]};
                std::set<int> U(us, us+4), V(vs, vs+4);
                for (auto& pt : pats) {
                    std::set<int> pu, pv;
                    for (auto& c : pt.corners) { pu.insert(c.first); pv.insert(c.second); }
                    for (int scale : {1, 16}) {   // Q12, Q16
                        std::set<int> pus, pvs;
                        for (int x : pu) pus.insert(x * scale);
                        for (int y : pv) pvs.insert(y * scale);
                        if (U == pus && V == pvs) {
                            printf("HIT %s scale=%d(%s) pack=%02d model=%zu quad=%zu rawuv:",
                                   pt.name, scale, scale==1?"Q12":"Q16", p, mi, q/8);
                            for (int k = 0; k < 8; ++k) printf(" %d", m.quadUv[q+k]);
                            // show local xyz corner too for cross-check
                            if (q/8*4 < (int)m.quads.size()) {
                                uint32_t a = m.quads[(q/8)*4];
                                printf("  vtx0=(%.2f,%.2f,%.2f)", m.xyz[a*3], m.xyz[a*3+1], m.xyz[a*3+2]);
                            }
                            printf("\n");
                            ++hits;
                        }
                    }
                }
            }
        }
        if (p % 5 == 4) { printf("...packs %02d done, hits=%d\n", p, hits); fflush(stdout); }
    }
    printf("DONE hits=%d\n", hits);
    return 0;
}
