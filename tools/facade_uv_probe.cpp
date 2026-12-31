// Dump per-model quad count + decoded corner-UV (s16) min/max for the
// yamanotea areapac00 PDB catalog, to find the facade-scale model whose
// clean-room quadUv matches the original's count=108 vertex-list UV set
// (u in [0,4096], v in [41,4055]).
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <climits>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/texture_mesh.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int main(int argc, char** argv) {
    const std::string path =
        argc > 1 ? argv[1]
                 : "$HOME/code/dgtyp3zzzz.tar/Data/cddata/mapdata/"
                   "yamanotea_d/areapac00.dat";
    auto file = readFile(path);
    std::printf("file=%s bytes=%zu\n", path.c_str(), file.size());
    if (file.size() < 8) return 1;
    auto models = decodePdbModelCatalog(file.data(), file.size(), 0, 0);
    std::printf("models=%zu\n", models.size());
    for (size_t m = 0; m < models.size(); ++m) {
        auto& mo = models[m];
        int q = mo.quadCount();
        if (q == 0) continue;
        int mn = INT_MAX, mx = INT_MIN, mnu = INT_MAX, mxu = INT_MIN;
        for (int i = 0; i + 1 < (int)mo.quadUv.size(); i += 2) {
            int u = mo.quadUv[i], v = mo.quadUv[i + 1];
            if (u < mn) mn = u; if (u > mx) mx = u;
            if (v < mnu) mnu = v; if (v > mxu) mxu = v;
        }
        std::printf("m%3zu quads=%3d uvU[%d..%d] uvV[%d..%d]\n",
                    m, q, mn, mx, mnu, mxu);
    }
    return 0;
}
