// pi_atlas_decode.cpp — decode a raw ETC1 atlas byte-dump (from the Pi trace
// shim) to PPM. Usage: pi_atlas_decode <atlas.bin> <w> <h> <out.ppm>
#include "assets/texture_mesh.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
int main(int argc, char** argv) {
    if (argc < 5) { std::fprintf(stderr, "usage: %s in.bin w h out.ppm\n", argv[0]); return 2; }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) { std::perror("open"); return 2; }
    const int w = std::atoi(argv[2]), h = std::atoi(argv[3]);
    std::vector<uint8_t> data((size_t)w * h / 2 + 16);
    size_t n = std::fread(data.data(), 1, data.size(), f);
    std::fclose(f);
    std::vector<uint8_t> rgb((size_t)w * h * 3, 0);
    if (!dgf::decodeEtc1Rgb8(data.data(), n, w, h, rgb.data())) {
        std::fprintf(stderr, "decode failed (read %zu of %zu)\n", n, (size_t)w * h / 2);
        return 1;
    }
    FILE* o = std::fopen(argv[4], "wb");
    std::fprintf(o, "P6\n%d %d\n255\n", w, h);
    std::fwrite(rgb.data(), 1, rgb.size(), o);
    std::fclose(o);
    std::printf("wrote %s (%dx%d)\n", argv[4], w, h);
    return 0;
}
