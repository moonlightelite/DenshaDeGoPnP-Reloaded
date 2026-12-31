// atlas_dump.cpp — dump the decoded scene atlas (ALAR -> ALTX -> ALIG ETC1 -> RGB8)
// to a PPM, using exactly the same call chain as main.cpp's loadSceneAtlas().
// Diagnostic tool for the "noise texture" investigation: proves whether the
// CPU-side decoded bytes are already garbage before any GL call happens.
#include "assets/texture_mesh.h"
#include "assets/asset_pipeline.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: atlas_dump <file.aar> <out.ppm> [childIndex]\n"); return 2; }
    const int childIdx = (argc > 3) ? std::atoi(argv[3]) : 0;
    std::ifstream atf(argv[1], std::ios::binary);
    if (!atf) { std::fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
    std::vector<uint8_t> araw((std::istreambuf_iterator<char>(atf)), std::istreambuf_iterator<char>());
    if (dgf::allzHeaderCheck(araw.data(), araw.size()) > 0) araw = dgf::allzDecompress(araw.data(), araw.size());
    auto aentries = dgf::loadAlar(araw.data(), araw.size());
    std::fprintf(stderr, "ALAR entries: %zu\n", aentries.size());
    if (aentries.empty()) return 1;
    auto atx = dgf::extractAlarEntry(araw.data(), araw.size(), aentries[0]);
    auto children = dgf::walkAltxChildren(atx.data(), atx.size());
    std::fprintf(stderr, "ALTX children: %zu\n", children.size());
    if ((int)children.size() <= childIdx) return 1;
    dgf::AligEtc1Image img;
    if (!dgf::decodeAligSceneRgb8(atx.data(), atx.size(), children[childIdx].aligOffset, img)) {
        std::fprintf(stderr, "decode failed\n"); return 1;
    }
    std::fprintf(stderr, "decoded %dx%d, rgb8 bytes=%zu (expect %zu)\n",
                 img.width, img.height, img.rgb8.size(),
                 (size_t)img.width * img.height * 3);
    // Entropy sanity: count distinct colors in a 64x64 sample block.
    std::vector<uint32_t> seen;
    for (int y = 0; y < 64 && y < img.height; ++y)
        for (int x = 0; x < 64 && x < img.width; ++x) {
            size_t o = ((size_t)y * img.width + x) * 3;
            if (o + 2 >= img.rgb8.size()) continue;
            uint32_t c = (img.rgb8[o] << 16) | (img.rgb8[o+1] << 8) | img.rgb8[o+2];
            bool f = false; for (auto v : seen) if (v == c) { f = true; break; }
            if (!f) seen.push_back(c);
        }
    std::fprintf(stderr, "distinct colors in 64x64 sample: %zu (noise => ~4096)\n", seen.size());
    std::ofstream out(argv[2], std::ios::binary);
    out << "P6\n" << img.width << " " << img.height << "\n255\n";
    out.write((const char*)img.rgb8.data(), (std::streamsize)img.rgb8.size());
    return 0;
}
