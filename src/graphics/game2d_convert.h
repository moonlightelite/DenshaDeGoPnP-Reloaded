// game2d_convert.h - the channel conversion of the game2d HUD blobs (graphics/game2d_pkg.h game2dRegisterTextures), kept pure so a test can pin it.
//
// The original uploads EVERY game2d blob as RGBA / UNSIGNED_SHORT_4_4_4_4 (ALTextureImp::ConvTextureUse16 = 1, SetImageMain 0x38a296: the palette alpha min(2a, 255), then each channel keeps its top 4
// bits). gldt of the Tokaido 44 start frame (census/orig/t44_c1/gl/ls1 frame 2913): all 109 sprite draws sample ifmt 6408 / type 32819, and the token of every uploaded payload equals the hash of that
// packing of the decoded blob (tools/lane/game2d_probe.cpp: 45 of 45 distinct HUD textures found, among them the T8 blobs 0x2c = the navi signal lamp glow, tok 797e3bd15a53fd49, and 0x117, tok
// 37cf8b2c572d0abb). The port quantised only T4 (0x14) blobs and kept the 8-bit channels of a T8 (0x13) blob, so the glow around the navi strip's signal lamp (additive (SRC_ALPHA, ONE), scaled up with
// LINEAR) differed by up to 31 levels in a ring around the lamp. DGF_GAME2D_T8_4444=0 restores the earlier 8-bit T8 upload.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace dgf {
namespace gfx {

inline bool game2dT8As4444() {
    static const bool on = [] { const char* e = std::getenv("DGF_GAME2D_T8_4444"); return !(e && e[0] == '0'); }();
    return on;
}

// rgba: the decoded blob (R, G, B, PS2 alpha 0x80 = opaque) as 8-bit RGBA; `imageMemoryFormat` 0x14 = PSM_T4, 0x13 = PSM_T8. Alpha doubled (cap 255); with `quantise` every channel (alpha after the
// doubling) is reduced to its top 4 bits and expanded again as c4 * 17 (what GL_UNSIGNED_SHORT_4_4_4_4 samples as).
inline void game2dConvertChannels(std::vector<uint8_t>& rgba, uint32_t imageMemoryFormat, bool t8As4444) {
    const bool quantise = imageMemoryFormat == 0x14 || (t8As4444 && imageMemoryFormat == 0x13);
    for (size_t px = 0; px + 3 < rgba.size(); px += 4) {
        for (size_t c = 0; c < 4; ++c) {
            uint32_t v = rgba[px + c];
            if (c == 3) v = std::min(255u, v * 2u);
            if (quantise) v = (v >> 4) * 17u;
            rgba[px + c] = static_cast<uint8_t>(v);
        }
    }
}

}  // namespace gfx
}  // namespace dgf
