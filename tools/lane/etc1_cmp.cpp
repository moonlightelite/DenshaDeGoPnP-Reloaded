// etc1_cmp.cpp - the port's ETC1 decoders (decodeEtc1Block, decodeEtc1Pixels) against llvmpipe's decode of the same random blocks (etc1_dump.bin of gltie3).
// g++ -std=c++17 -O1 -I<repo>/src -o etc1_cmp etc1_cmp.cpp
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>

#include "assets/texture_mesh.h"

int main(int argc, char** argv) {
    FILE* f = std::fopen(argc > 1 ? argv[1] : "etc1_dump.bin", "rb");
    if (!f) return 2;
    long bad = 0, tot = 0, badpix = 0;
    for (int t = 0; t < 8; ++t) {
        static uint8_t blocks[1024 * 8];
        static uint8_t px[128 * 128 * 4];
        if (std::fread(blocks, 1, sizeof blocks, f) != sizeof blocks) return 3;
        if (std::fread(px, 1, sizeof px, f) != sizeof px) return 3;
        // the table path over the whole image: blocks are row-major 32 x 32; output texel (x, y), row y = 0 first
        std::vector<uint8_t> rgb(128 * 128 * 3);
        dgf::decodeEtc1Pixels<3, false>(blocks, 128, 128, rgb.data());
        for (int by = 0; by < 32; ++by)
            for (int bx = 0; bx < 32; ++bx) {
                uint8_t out[4][4][3];
                dgf::decodeEtc1Block(blocks + 8 * (by * 32 + bx), out);
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 4; ++x) {
                        // the readback row 0 is the bottom of the window = texel row 0 (v = 0 at y = 0)
                        const int tx = bx * 4 + x, ty = by * 4 + y;
                        const uint8_t* g = px + 4 * (ty * 128 + tx);
                        const uint8_t* p3 = rgb.data() + 3 * (ty * 128 + tx);
                        ++tot;
                        const bool b1 = std::memcmp(g, out[y][x], 3) != 0;
                        const bool b2 = std::memcmp(g, p3, 3) != 0;
                        if (b1 || b2) { if (bad < 8) std::printf("tex %d block (%d,%d) px (%d,%d): llvmpipe %d,%d,%d  block %d,%d,%d  table %d,%d,%d\n", t, bx, by, x, y, g[0], g[1], g[2], out[y][x][0], out[y][x][1], out[y][x][2], p3[0], p3[1], p3[2]); ++bad; }
                        (void)badpix;
                    }
            }
    }
    std::printf("texels %ld, mismatching %ld\n", tot, bad);
    return bad ? 1 : 0;
}
