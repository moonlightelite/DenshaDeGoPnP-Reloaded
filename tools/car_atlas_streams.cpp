// car_atlas_streams.cpp - dump the raw ETC1 colour stream and the EC1A alpha ETC1 stream of a train TexD archive
// (ALAR -> ALTX -> child 0 -> ALIG EC1A), the exact bytes the original hands to glCompressedTexImage2D, so they can be
// compared with the GLDT texture dumps (tools/gldraw_trace.c, tex/<token>.bin).
//   car_atlas_streams <TexD.aar> <outPrefix>   writes <outPrefix>_colour.bin / _alpha.bin, prints WxH and offsets
#include "assets/texture_mesh.h"
#include "assets/asset_pipeline.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (dgf::allzHeaderCheck(raw.data(), raw.size()) > 0) raw = dgf::allzDecompress(raw.data(), raw.size());
    auto entries = dgf::loadAlar(raw.data(), raw.size());
    if (entries.empty()) return 1;
    auto atx = dgf::extractAlarEntry(raw.data(), raw.size(), entries[0]);
    auto ch = dgf::walkAltxChildren(atx.data(), atx.size());
    if (ch.empty()) return 1;
    dgf::AligEtc1Image img;
    if (!dgf::parseAligEc1aImage(atx.data(), atx.size(), ch[0].aligOffset, img)) { std::printf("not EC1A\n"); return 1; }
    const size_t n = dgf::etc1StreamSize(img.width, img.height);
    std::printf("%s children=%zu %dx%d mips=%d stream@%zu colour=%zu\n", argv[1], ch.size(), img.width, img.height,
                img.mipCount, img.streamOffset, n);
    std::string p = argv[2];
    std::ofstream(p + "_colour.bin", std::ios::binary).write((const char*)atx.data() + img.streamOffset, n);
    std::ofstream(p + "_alpha.bin", std::ios::binary).write((const char*)atx.data() + img.streamOffset + n, n);
    return 0;
}
