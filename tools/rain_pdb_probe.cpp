// Dump cddata/3d/effect/rain_pdb.dat.  The FallRain family links PDB model
// index 0 (fog) and 1 (raindrop); InitTrainLight (0x001db6a8) links index 2 —
// the cab-view headlight patch cast on the track ahead.  objLinkPdb
// (0x00200fc4) indexes `pdbctl->dataTag + index*8`, i.e. the DAT directory of
// this file, so index 2 is DAT entry 2.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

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
                 : "$HOME/code/dgtyp3zzzz.tar/Data/cddata/3d/effect/"
                   "rain_pdb.dat";
    auto file = readFile(path);
    std::printf("file=%s bytes=%zu\n", path.c_str(), file.size());
    if (file.size() < 8) return 1;
    auto raw = allzDecompress(file.data(), file.size());
    std::printf("inflated=%zu magic=%.4s\n", raw.size(),
                reinterpret_cast<const char*>(raw.data()));
    DatContainer dat = parseDat(raw.data(), raw.size());
    std::printf("entries=%u\n", dat.entryCount);
    for (uint32_t i = 0; i < dat.entryCount; ++i) {
        auto rec = dat.getRawData(i);
        std::printf("[%u] off=%u size=%u raw=%zu head:", i, dat.entries[i].offset,
                    dat.entries[i].size, rec.size());
        for (size_t k = 0; k < 32 && k < rec.size(); ++k)
            std::printf(" %02x", rec[k]);
        std::printf("\n");
        if (rec.size() < 0x30) continue;
        float ball = 0;
        std::memcpy(&ball, rec.data() + 4, 4);
        uint32_t btype = 0;
        std::memcpy(&btype, rec.data(), 4);
        std::printf("     boundType=%u boundBall=%g\n", btype, ball);
        for (int slot = 0; slot < 4; ++slot) {
            uint32_t off = 0, sz = 0;
            std::memcpy(&off, rec.data() + 0x08 + slot * 8, 4);
            std::memcpy(&sz, rec.data() + 0x0c + slot * 8, 4);
            std::printf("     slot%d off=%u size=%u", slot, off, sz);
            if (sz == 0 || off > rec.size() || sz > rec.size() - off) {
                std::printf(" (empty/oob)\n");
                continue;
            }
            PdbPassGeometry g = decodePdbPassGeometry(rec.data() + off, sz, 0);
            std::printf(" quads=%d verts=%zu\n", g.quadCount(), g.xyz.size() / 3);
            for (size_t v = 0; v + 2 < g.xyz.size(); v += 3)
                std::printf("        v%zu %10.5f %10.5f %10.5f\n", v / 3,
                            g.xyz[v], g.xyz[v + 1], g.xyz[v + 2]);
            // raw dump of the pass head so an unexpected layout is visible
            std::printf("        pass head:");
            for (size_t k = 0; k < 0x60 && k < sz; ++k) {
                if (k % 16 == 0) std::printf("\n         +0x%02zx:", k);
                std::printf(" %02x", rec[off + k]);
            }
            std::printf("\n");
        }
    }
    return 0;
}
