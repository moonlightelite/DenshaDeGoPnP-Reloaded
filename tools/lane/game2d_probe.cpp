// game2d_probe.cpp - the HUD textures of cddata/2d/game2d_mem.dat / game2d_vram.dat as the port decodes them, against the original's uploaded RGBA4444 payload tokens (gldt "tok").
// The original (ConvTextureUse16 = 1) uploads every game2d blob as RGBA / UNSIGNED_SHORT_4_4_4_4 (gldt: ifmt 6408, type 32819); the port's game2dRegisterTextures (graphics/game2d_pkg.h) keeps the
// 8-bit channels of a T8 blob (imageMemoryFormat 0x13) and only quantises T4 (0x14) blobs.
// g++ -std=c++17 -O1 -I<repo>/src -o game2d_probe game2d_probe.cpp ; ./game2d_probe <Data dir> <file stem: game2d_mem | game2d_vram> [<outdir for the 4444 payload of the blobs named by tokens on the command line> <tok>...]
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

// GL_UNSIGNED_SHORT_4_4_4_4: r in bits 15..12, g 11..8, b 7..4, a 3..0 (little-endian u16). Alpha doubled (cap 255) then every channel keeps its top 4 bits.
static std::vector<uint8_t> pack4444(const std::vector<uint8_t>& rgba, int w, int h) {
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 2);
    for (int i = 0; i < w * h; ++i) {
        auto ch = [&](int k) {
            uint32_t v = rgba[4 * i + k];
            if (k == 3) v = std::min(255u, 2u * v);
            return static_cast<uint16_t>(v >> 4);
        };
        const uint16_t px = static_cast<uint16_t>((ch(0) << 12) | (ch(1) << 8) | (ch(2) << 4) | ch(3));
        std::memcpy(&out[2 * static_cast<size_t>(i)], &px, 2);
    }
    return out;
}

// the port's current upload (game2dRegisterTextures): alpha doubled; T4 channels (v >> 4) * 17; T8 channels kept; returned as the 8-bit RGBA the port uploads
static std::vector<uint8_t> portRgba8(std::vector<uint8_t> rgba, bool is4444) {
    for (size_t px = 0; px + 3 < rgba.size(); px += 4)
        for (size_t c = 0; c < 4; ++c) {
            uint32_t v = rgba[px + c];
            if (c == 3) v = std::min(255u, v * 2u);
            if (is4444) v = (v >> 4) * 17u;
            rgba[px + c] = static_cast<uint8_t>(v);
        }
    return rgba;
}

int main(int argc, char** argv) {
    if (argc < 3) { std::printf("usage: game2d_probe <Data> <stem> [outdir tok...]\n"); return 1; }
    std::ifstream f(std::string(argv[1]) + "/cddata/2d/" + argv[2] + ".dat", std::ios::binary);
    if (!f) { std::printf("no file\n"); return 1; }
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto us = dgf::allzHeaderCheck(raw.data(), raw.size());
    const std::vector<uint8_t> dec = us > 0 ? dgf::allzDecompress(raw.data(), raw.size()) : raw;
    const dgf::DatContainer c = dgf::parseDat(dec.data(), dec.size());
    std::printf("entries %u\n", c.entryCount);
    std::vector<std::string> want;
    for (int i = 4; i < argc; ++i) want.push_back(argv[i]);
    for (uint32_t i = 0; i < c.entryCount; ++i) {
        const auto blob = c.getEntryData(i);
        try {
            auto [w, h, rgba] = dgf::decodeTxmToRgba(blob.data(), blob.size(), true);
            const auto hdr = dgf::parseTxmHeader(blob.data(), blob.size());
            const auto p = pack4444(rgba, w, h);
            char tok[32];
            std::snprintf(tok, sizeof tok, "%016llx", (unsigned long long)fast64(p.data(), p.size()));
            const bool hit = std::find(want.begin(), want.end(), std::string(tok)) != want.end();
            if (hit || argc <= 4)
                std::printf("blob 0x%x: %dx%d clutFmt %d imgFmt 0x%x tok %s%s\n", i, w, h, (int)hdr.clutMemoryFormat, (int)hdr.imageMemoryFormat, tok, hit ? "  <== wanted" : "");
            if (hit && argc > 3) {
                char fn[256]; std::snprintf(fn, sizeof fn, "%s/%s.bin", argv[3], tok);
                if (FILE* fo = std::fopen(fn, "wb")) { std::fwrite(p.data(), 1, p.size(), fo); std::fclose(fo); }
                // the port's own upload next to it (8-bit RGBA, as game2dRegisterTextures converts it)
                const auto q = portRgba8(rgba, hdr.imageMemoryFormat == 0x14);
                std::snprintf(fn, sizeof fn, "%s/%s.port_rgba8.bin", argv[3], tok);
                if (FILE* fo = std::fopen(fn, "wb")) { std::fwrite(q.data(), 1, q.size(), fo); std::fclose(fo); }
            }
        } catch (const std::exception& e) {
            if (argc <= 4) std::printf("blob 0x%x: decode failed %s\n", i, e.what());
        }
    }
    return 0;
}
