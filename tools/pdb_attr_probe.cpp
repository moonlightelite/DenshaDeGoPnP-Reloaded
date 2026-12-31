// pdb_attr_probe.cpp — dump the raw 16-byte rows between a PDB model's quad
// streams to reverse the attribute-tile (u16 UV/normal) layout.
// Usage: pdb_attr_probe <areapacNN.dat> <modelIdx> [tilesToShow]
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/texture_mesh.h"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <areapacNN.dat> <modelIdx> [tiles]\n", argv[0]);
        return 1;
    }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    auto outerRaw = dgf::allzDecompress(raw.data(), raw.size());
    dgf::DatContainer outer = dgf::parseDat(outerRaw.data(), outerRaw.size());
    std::printf("outer entries %u\n", outer.entryCount);
    auto catalogRaw = outer.getEntryData(1);
    dgf::DatContainer catalog = dgf::parseDat(catalogRaw.data(), catalogRaw.size());
    std::printf("catalog entries %u\n", catalog.entryCount);
    const int want = std::atoi(argv[2]);
    const int maxq = argc > 3 ? std::atoi(argv[3]) : 4;
    if (want >= static_cast<int>(catalog.entryCount)) return 2;
    std::vector<uint8_t> rec = catalog.getRawData(static_cast<uint32_t>(want));
    std::printf("model %d record bytes %zu\n", want, rec.size());
    for (int slot = 1; slot <= 3; ++slot) {
        uint32_t off = 0, sz = 0;
        std::memcpy(&off, rec.data() + 0x08 + slot * 8, 4);
        std::memcpy(&sz, rec.data() + 0x0c + slot * 8, 4);
        if (sz == 0 || off > rec.size() || sz > rec.size() - off) continue;
        std::printf("slot %d pass off=0x%x sz=0x%x\n", slot, off, sz);
        const uint8_t* P = rec.data() + off;
        constexpr uint32_t kQuadFlag = 0x00008000u;
        int shown = 0;
        // Also count the quads so the tile<->quad mapping is visible.
        int quads = 0;
        for (size_t i = 0x40; i + 16 <= sz; i += 16) {
            uint32_t w = 0;
            std::memcpy(&w, P + i + 12, 4);
            if (w != kQuadFlag) continue;
            ++quads;
            const size_t qend = i + 64;
            // walk to the next quad-open row; the rows in-between are tiles
            for (size_t j = i + 64; j + 16 <= sz && shown < maxq; j += 16) {
                uint32_t w2 = 0;
                std::memcpy(&w2, P + j + 12, 4);
                if (w2 == kQuadFlag) break;
                unsigned short u[8];
                for (int k = 0; k < 8; ++k) std::memcpy(&u[k], P + j + 2 * k, 2);
                std::printf("  after quad %d @0x%04zx: %u %u %u %u | %u %u %u %u\n",
                            quads, off + j, u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7]);
                ++shown;
            }
            i = qend - 16;   // the loop's ++ lands after the quad's row 3
        }
        std::printf("  total quads in pass: %d\n", quads);
    }
    return 0;
}
