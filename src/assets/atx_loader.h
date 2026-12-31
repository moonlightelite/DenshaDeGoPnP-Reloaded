// atx_loader.h — load a .atx art texture into a LectPage (clean-room).
//
// The original ships menu/title/warning art as .atx files: an ALLZ
// (optional) compressed ALTX container holding a single mode-1 BGRA ALIG
// texture. Examples: Data/Warning.atx (4096x2016), Data/TitleMenu.atx
// (1024x464), Data/OptionMenu.atx (512x424). The ALIG image is a
// top-down BGRA byte plane; we expand it to 0xAARRGGBB so it plugs
// straight into the existing LectPage -> glTexSubImage2D path.
//
// ALIG mode-1 header layout (32 bytes, little-endian):
//   +0x00  "ALIG" magic
//   +0x04  mode (== 1)
//   +0x08  fourcc ("BGRA" == 0x41524742)
//   +0x10  width
//   +0x14  height
//   +0x1c  firstMipDataOffset (image bytes follow the header)
//
// This is NEW code written against the on-disk format observed in the
// real game data, not decompiled C.

#pragma once
#include "../gamelogic/core_types.h"
#include "allz.h"
#include "lect_loader.h"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace dgf {

// Load the first BGRA ALIG texture found in a .atx file into `out`.
// Handles the optional ALLZ wrapper. Returns true on success (out is a
// filled LectPage), false if the file is missing / not an ALTX / has no
// valid BGRA ALIG.
inline bool loadAtxToLectPage(const std::string& path, LectPage& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    const uint8_t* d = raw.data();
    size_t n = raw.size();

    // Optional ALLZ wrapper.
    std::vector<uint8_t> body;
    if (n >= 4 && std::memcmp(d, "ALLZ", 4) == 0) {
        try { body = allzDecompress(d, n); }
        catch (...) { return false; }
        d = body.data();
        n = body.size();
    }

    // Scan for a valid BGRA ALIG header. These menu/title textures hold
    // exactly one, so the first valid hit is the texture we want.
    constexpr uint32_t kAligMagic = 0x47494C41;  // "ALIG" LE
    constexpr uint32_t kBgra = 0x41524742;       // "BGRA" LE
    for (size_t off = 0; off + 64 <= n; ++off) {
        uint32_t magic;
        std::memcpy(&magic, d + off, 4);
        if (magic != kAligMagic) continue;
        uint32_t fourcc, w32, h32, firstMip;
        std::memcpy(&fourcc, d + off + 8, 4);
        std::memcpy(&w32, d + off + 0x10, 4);
        std::memcpy(&h32, d + off + 0x14, 4);
        std::memcpy(&firstMip, d + off + 0x1c, 4);
        if (fourcc != kBgra) continue;
        if (w32 == 0 || h32 == 0 || w32 > 8192 || h32 > 8192) continue;
        const size_t imgBytes = (size_t)w32 * h32 * 4;
        const size_t imgStart = off + firstMip;
        if (imgStart + imgBytes > n) continue;

        const uint8_t* img = d + imgStart;
        out.type = 0x1313;
        out.width = (int)w32;
        out.height = (int)h32;
        out.rows = (int)h32;
        out.bgraFallback = true;
        out.rgba.resize(imgBytes / 4);
        out.setId = nextLectSetId();
        // BGRA bytes -> 0xAARRGGBB (A<<24 | R<<16 | G<<8 | B)
        for (size_t p = 0; p < imgBytes / 4; ++p) {
            const uint8_t b = img[p*4+0];
            const uint8_t g = img[p*4+1];
            const uint8_t r = img[p*4+2];
            const uint8_t a = img[p*4+3];
            out.rgba[p] = ((uint32_t)a << 24) |
                          ((uint32_t)r << 16) |
                          ((uint32_t)g << 8)  |
                          (uint32_t)b;
        }
        return true;
    }
    return false;
}

}  // namespace dgf
