// flare_probe.cpp - the sun flare ghost textures (cddata/3d/effect/sun_flare_txm.dat) as the port converts them, against the original's uploaded 4444 payload tokens.
// g++ -std=c++17 -O1 -I<repo>/src -o flare_probe flare_probe.cpp ; ./flare_probe <Data dir>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/texture_mesh.h"

static uint64_t fast64(const void* data, size_t n) {
    const unsigned char* p = (const unsigned char*)data;
    uint64_t h = 0x9E3779B97F4A7C15ULL ^ (uint64_t)n;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w; std::memcpy(&w, p + i, 8);
        h = (h ^ w) * 0xFF51AFD7ED558CCDULL;
        h ^= h >> 32;
    }
    uint64_t t = 0;
    for (size_t k = 0; i + k < n; ++k) t |= (uint64_t)p[i + k] << (8 * k);
    h = (h ^ t) * 0xC4CEB9FE1A85EC53ULL;
    h ^= h >> 29;
    return h;
}

static std::vector<uint8_t> pack4444(const std::vector<uint8_t>& rgba, int w, int h, int aMode, int rgbMode) {
    // GL_UNSIGNED_SHORT_4_4_4_4: r in bits 15..12, g 11..8, b 7..4, a 3..0; little-endian u16. aMode: 0 = alpha used as is, 1 = doubled (min 255), 2 = alpha 255; rgbMode 0 = top 4 bits, 1 = doubled
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 2);
    for (int i = 0; i < w * h; ++i) {
        auto ch = [&](int k) {
            uint32_t v = rgba[4 * i + k];
            if (k == 3) v = aMode == 0 ? v : (aMode == 1 ? std::min(255u, 2u * v) : 255u);
            else if (rgbMode == 1) v = std::min(255u, 2u * v);
            return static_cast<uint16_t>(v >> 4);
        };
        const uint16_t px = static_cast<uint16_t>((ch(0) << 12) | (ch(1) << 8) | (ch(2) << 4) | ch(3));
        std::memcpy(&out[2 * static_cast<size_t>(i)], &px, 2);
    }
    return out;
}

int main(int argc, char** argv) {
    std::ifstream f(std::string(argv[1]) + "/cddata/3d/effect/sun_flare_txm.dat", std::ios::binary);
    if (!f) { std::printf("no file\n"); return 1; }
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto us = dgf::allzHeaderCheck(raw.data(), raw.size());
    const std::vector<uint8_t> dec = us > 0 ? dgf::allzDecompress(raw.data(), raw.size()) : raw;
    const dgf::DatContainer c = dgf::parseDat(dec.data(), dec.size());
    std::printf("entries %u\n", c.entryCount);
    for (uint32_t i = 0; i < c.entryCount; ++i) {
        const auto blob = c.getEntryData(i);
        try {
            auto [w, h, rgba] = dgf::decodeTxmToRgba(blob.data(), blob.size(), true);
            const auto hdr = dgf::parseTxmHeader(blob.data(), blob.size());
            int amin = 255, amax = 0;
            std::vector<int> hist(256, 0);
            for (size_t p = 3; p < rgba.size(); p += 4) { amin = std::min<int>(amin, rgba[p]); amax = std::max<int>(amax, rgba[p]); hist[rgba[p]]++; }
            std::printf("blob %u: %dx%d clutFmt %d imgFmt 0x%x  decoded alpha %d..%d;", i, w, h, (int)hdr.clutMemoryFormat, (int)hdr.imageMemoryFormat, amin, amax);
            // the port's conversion: alpha doubled (cap 255), then top 4 bits (registerTextures)
            for (int am = 0; am < 3; ++am)
                for (int rm = 0; rm < 2; ++rm) {
                    const auto p = pack4444(rgba, w, h, am, rm);
                    std::printf(" [a%d r%d %016llx]", am, rm, (unsigned long long)fast64(p.data(), p.size()));
                }
            std::printf("\n");
            if (argc > 2 && (i == 2 || i == 3 || i == 4)) {   // dump the (a1 r0) packing = the original's upload, named by its token
                const auto p = pack4444(rgba, w, h, 1, 0);
                char fn[256]; std::snprintf(fn, sizeof fn, "%s/%016llx.bin", argv[2], (unsigned long long)fast64(p.data(), p.size()));
                if (FILE* fo = std::fopen(fn, "wb")) { std::fwrite(p.data(), 1, p.size(), fo); std::fclose(fo); }
            }
            // alpha histogram top values
            std::vector<std::pair<int, int>> hv;
            for (int a = 0; a < 256; ++a) if (hist[a]) hv.push_back({hist[a], a});
            std::sort(hv.rbegin(), hv.rend());
            std::printf("   alpha values (count:value):");
            for (size_t k = 0; k < hv.size() && k < 6; ++k) std::printf(" %d:%d", hv[k].first, hv[k].second);
            std::printf("\n");
        } catch (const std::exception& e) {
            std::printf("blob %u: decode failed %s\n", i, e.what());
        }
    }
    return 0;
}
