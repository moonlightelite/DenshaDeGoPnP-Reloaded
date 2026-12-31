// game2d_convert_test.cpp - the channel conversion of the game2d HUD blobs (graphics/game2d_convert.h).
//
// The original uploads every game2d blob as RGBA / UNSIGNED_SHORT_4_4_4_4 (ConvTextureUse16 = 1, SetImageMain 0x38a296): alpha min(2a, 255), then the top 4 bits of each channel. The T8 blob 0x2c (the navi
// signal lamp glow, token 797e3bd15a53fd49 in the Tokaido 44 start frame's gldt) used to keep its 8-bit channels in the port.
#include <cstdint>
#include <cstdio>
#include <vector>

#include "graphics/game2d_convert.h"

using dgf::gfx::game2dConvertChannels;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

int main() {
    // two texels: a mid grey-green with a half alpha, and an opaque PS2 alpha (0x80)
    const std::vector<uint8_t> src = {0x37, 0xff, 0x00, 0x40, 0x9a, 0x0f, 0x10, 0x80};

    {   // T8 (0x13) with the 4444 rule (the default): every channel top-4 bits expanded as c4 * 17, alpha doubled first
        std::vector<uint8_t> v = src;
        game2dConvertChannels(v, 0x13, true);
        CHECK(v[0] == 3 * 17 && v[1] == 255 && v[2] == 0 && v[3] == (0x80 >> 4) * 17, "T8 as 4444: texel 0 (alpha 0x40 -> 0x80 -> 8 -> 136)");
        CHECK(v[4] == 9 * 17 && v[5] == 0 && v[6] == 17 && v[7] == 255, "T8 as 4444: texel 1 (0x80 -> 255)");
    }
    {   // T8 with the earlier 8-bit rule (DGF_GAME2D_T8_4444=0): channels kept, only the alpha doubled
        std::vector<uint8_t> v = src;
        game2dConvertChannels(v, 0x13, false);
        CHECK(v[0] == 0x37 && v[1] == 0xff && v[2] == 0 && v[3] == 0x80, "T8 8-bit: texel 0");
        CHECK(v[4] == 0x9a && v[5] == 0x0f && v[6] == 0x10 && v[7] == 255, "T8 8-bit: texel 1");
    }
    {   // T4 (0x14) is quantised either way
        std::vector<uint8_t> a = src, b = src;
        game2dConvertChannels(a, 0x14, true);
        game2dConvertChannels(b, 0x14, false);
        CHECK(a == b, "T4 is quantised with and without the T8 knob");
        CHECK(a[0] == 3 * 17 && a[3] == 136, "T4 texel 0");
    }
    {   // a 4444 value is a fixed point of the conversion's second half (the expanded nibbles survive another pass)
        std::vector<uint8_t> v = {0x33, 0xff, 0x00, 0x88};
        game2dConvertChannels(v, 0x13, true);   // alpha 0x88 doubles to 255
        CHECK(v[0] == 0x33 && v[1] == 0xff && v[2] == 0 && v[3] == 255, "nibble-expanded colours are unchanged, alpha 0x88 saturates");
    }
    std::printf("%s\n", failures ? "FAILED" : "all game2d convert checks passed");
    return failures ? 1 : 0;
}
