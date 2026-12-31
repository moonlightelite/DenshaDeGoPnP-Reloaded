// ec1a_probe.cpp — decode an ALIG EC1A image's secondary (mask) stream at
// several candidate layouts and write each candidate's mask as PNG-ish PPM
// so the correct s1 offset can be identified visually.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>

#include "../src/assets/alar.h"
#include "../src/assets/allz.h"
#include "../src/assets/texture_mesh.h"


using namespace dgf;

static void writePpm(const char* path, const std::vector<uint8_t>& gray,
                     int w, int h) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (size_t i = 0; i < gray.size(); ++i) {
        uint8_t v = gray[i];
        std::fwrite(&v, 1, 1, f); std::fwrite(&v, 1, 1, f); std::fwrite(&v, 1, 1, f);
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: ec1a_probe <Texture.aar> <outprefix> <entryIdx>\n"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) { std::fprintf(stderr, "open failed\n"); return 1; }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    auto entries = loadAlar(raw.data(), raw.size());
    int ei = std::atoi(argv[3]);
    if (ei < 0 || (size_t)ei >= entries.size()) return 1;
    const auto& e = entries[ei];
    std::vector<uint8_t> atx;
    if (e.isCompressed) {
        if (e.offset + e.compressedSize > raw.size()) { std::fprintf(stderr, "entry out of file\n"); return 1; }
        atx = allzDecompress(raw.data() + e.offset, e.compressedSize);
    } else {
        if (e.offset + e.compressedSize > raw.size()) { std::fprintf(stderr, "entry out of file\n"); return 1; }
        atx.assign(raw.data() + e.offset, raw.data() + e.offset + e.compressedSize);
    }
    std::printf("extracted %zu\n", atx.size()); std::fflush(stdout);
    std::printf("entries=%zu\n", entries.size()); std::fflush(stdout);
    auto children = walkAltxChildren(atx.data(), atx.size());
    std::printf("children=%zu atxsize=%zu entry off=%u csz=%u rawsz=%zu\n", children.size(), atx.size(), e.offset, e.compressedSize, raw.size()); std::fflush(stdout);
    if (children.empty()) { std::fprintf(stderr, "no children\n"); return 1; }
    size_t off = children[0].aligOffset;
    std::printf("aligOffset=%zu\n", off); std::fflush(stdout);
    if (off >= atx.size()) { std::fprintf(stderr, "alig off oob\n"); return 1; }
    AligHeader ah = parseAligHeader(atx.data() + off, atx.size() - off);
    std::printf("header parsed\n"); std::fflush(stdout);
    int w = ah.width, h = ah.height;
    size_t so = off + ah.firstMipDataOffset;
    std::printf("fourcc=%08x w=%d h=%d mips=%d streamOff=%zu\n",
                ah.pixelFourcc, w, h, ah.mipCount, so);
    std::fflush(stdout);
    size_t rgbSize = etc1StreamSize(w, h);
    size_t alphaSize = (size_t)w * h / 2;
    std::printf("rgbSize=%zu alphaSize=%zu avail=%zu\n",
                rgbSize, alphaSize, atx.size() - so);
    std::vector<uint8_t> rgb((size_t)w * h * 3);
    std::vector<uint8_t> gray((size_t)w * h);
    auto toGray = [&]() {
        for (size_t p = 0; p < gray.size(); ++p) gray[p] = rgb[p * 3];
    };
    // Candidate A: s1 at so + rgbSize (the current layout).
    std::printf("cand A: avail=%zu need=%zu\n", atx.size() - so, rgbSize + alphaSize);
    std::fflush(stdout);
    if (atx.size() - so >= rgbSize + alphaSize) {
        if (decodeEtc1Rgb8(atx.data() + so + rgbSize, alphaSize, w, h,
                           rgb.data())) {
            toGray();
            writePpm(std::string(argv[2]).append("_A.ppm").c_str(), gray, w, h);
            std::printf("A written\n"); std::fflush(stdout);
        }
    }
    // Candidate B: s1 at so + rgbSize + all s0 mips.
    {
        size_t s0all = rgbSize;
        int mw = w, mh = h;
        for (int m = 1; m < ah.mipCount; ++m) {
            mw = (mw + 1) / 2; mh = (mh + 1) / 2;
            s0all += etc1StreamSize(mw, mh);
        }
        if (atx.size() - so >= s0all + alphaSize) {
            if (decodeEtc1Rgb8(atx.data() + so + s0all, alphaSize, w, h,
                               gray.data()))
                writePpm(std::string(argv[2]).append("_B.ppm").c_str(), gray, w, h);
        }
    }
    // Candidate C: s1 FIRST (so), s0 after.
    if (atx.size() - so >= alphaSize + rgbSize) {
        if (decodeEtc1Rgb8(atx.data() + so, alphaSize, w, h, rgb.data())) {
            toGray();
            writePpm(std::string(argv[2]).append("_C.ppm").c_str(), gray, w, h);
        }
    }
    // Candidate D: s1 = a 4-bpp nibble plane at so + rgbSize (the old path).
    if (atx.size() - so >= rgbSize + alphaSize) {
        const uint8_t* src = atx.data() + so + rgbSize;
        for (size_t p = 0; p < (size_t)w * h; ++p)
            gray[p] = (p & 1) ? (src[p / 2] & 0x0f) * 17 : (src[p / 2] >> 4) * 17;
        writePpm(std::string(argv[2]).append("_D.ppm").c_str(), gray, w, h);
    }
    std::printf("wrote candidates A/B/C/D\n");
    return 0;
}
