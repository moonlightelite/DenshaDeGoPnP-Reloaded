// List every Effect.aar entry: id, stored, decompressed size, ALMS texture id / vertex info, ALIG dims.
#include "assets/allz.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
int main(int argc, char** argv) {
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    for (int i = 0; i < (0x5e0 - 0x10) / 16; i++) {
        uint32_t e[4];
        memcpy(e, &d[0x10 + 16 * i], 16);
        if (((e[0] >> 24) != 0x44 && (e[0] >> 24) != 0x42) || (e[0] & 0x00ff0000u) != 0x00530000u || e[1] + e[2] > d.size()) continue;
        std::vector<uint8_t> out;
        if (dgf::allzHeaderCheck(&d[e[1]], e[2]) > 0) out = dgf::allzDecompress(&d[e[1]], e[2]);
        else out.assign(d.begin() + e[1], d.begin() + e[1] + e[2]);
        if (out.size() < 0x40) { printf("%08x small %zu\n", e[0], out.size()); continue; }
        if ((e[0] >> 24) == 0x44) {
            uint32_t tex = 0, base = 0;
            float b[4];
            memcpy(&tex, &out[0x38], 4);
            memcpy(b, &out[0x0c], 16);
            printf("%08x ALMS %6zu bytes tex %08x bounds %g %g %g %g\n", e[0], out.size(), tex, b[0], b[1], b[2], b[3]);
        } else {
            uint32_t w, h;
            memcpy(&w, &out[0x10], 4);
            memcpy(&h, &out[0x14], 4);
            printf("%08x ALIG %6zu bytes %ux%u\n", e[0], out.size(), w, h);
        }
    }
    return 0;
}
