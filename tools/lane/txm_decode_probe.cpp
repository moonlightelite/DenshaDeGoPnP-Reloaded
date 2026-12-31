// txm_decode_probe.cpp - decode a (ALLZ) TXM with the port's decoder and write the RGBA8 payload (tools/lane/texcmp.py compares it with an uploaded payload of the original)
//   g++ -std=c++17 -O1 -w -Isrc -o txm_decode_probe tools/lane/txm_decode_probe.cpp && ./txm_decode_probe menu_bg3.txm out.rgba [unswizzleT8=0|1]
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#include "assets/texture_mesh.h"
int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s in.txm out.rgba [unswizzleT8]\n", argv[0]); return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto [w, h, rgba] = dgf::decodeTxmToRgba(raw.data(), raw.size(), argc > 3 && argv[3][0] == '1');
    std::FILE* o = std::fopen(argv[2], "wb");
    std::fwrite(rgba.data(), 1, rgba.size(), o);
    std::fclose(o);
    std::printf("%s: %dx%d\n", argv[1], w, h);
    return 0;
}
