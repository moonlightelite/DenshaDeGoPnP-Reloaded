// txm_t8_swizzle_test.cpp - the PS2 8-bit CLUT order of T8 textures: CreateALTexture(TXM_HEAD*, bool, bool) 0x197a2c (Ghidra and Binary Ninja agree) copies the
// palette of a T8 texture (imageMemoryFormat 0x13) with the second and third group of 8 entries of every 32 swapped (destination = i + 8 * ((v >> 1) + 2 * (v & 1)
// + 4 * block)): the texel index t looks up the source entry (t & 0xe7) | ((t & 8) << 1) | ((t & 0x10) >> 1). decodeTxmToRgba(unswizzleT8 = true) is that.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "assets/texture_mesh.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

int main() {
    // a 8x1 T8 texture, a 16 x 16 = 256 entry RGBA8888 CLUT whose entry k is (k, 255 - k, 0, 0x80)
    std::vector<uint8_t> blob(16 + 1024 + 8, 0);
    blob[0] = 0x13;                     // imageMemoryFormat T8
    blob[1] = 0;
    const uint16_t w = 8, h = 1, cw = 16, ch = 16;
    std::memcpy(&blob[2], &w, 2);
    std::memcpy(&blob[4], &h, 2);
    blob[8] = 0;                        // clutMemoryFormat RGBA8888
    std::memcpy(&blob[10], &cw, 2);
    std::memcpy(&blob[12], &ch, 2);
    for (int k = 0; k < 256; ++k) {
        blob[16 + 4 * k + 0] = static_cast<uint8_t>(k);
        blob[16 + 4 * k + 1] = static_cast<uint8_t>(255 - k);
        blob[16 + 4 * k + 2] = 0;
        blob[16 + 4 * k + 3] = 0x80;
    }
    const uint8_t idx[8] = {0x00, 0x07, 0x08, 0x0f, 0x10, 0x17, 0x18, 0xff};
    std::memcpy(&blob[16 + 1024], idx, 8);

    auto plain = decodeTxmToRgba(blob.data(), blob.size());
    auto swz = decodeTxmToRgba(blob.data(), blob.size(), true);
    const auto& rp = std::get<2>(plain);
    const auto& rs = std::get<2>(swz);
    CHECK(std::get<0>(plain) == 8 && std::get<1>(plain) == 1, "8x1");
    const int expect[8] = {0x00, 0x07, 0x10, 0x17, 0x08, 0x0f, 0x18, 0xff};   // the groups 1 and 2 of 8 swap, the groups 0 and 3 stay
    for (int i = 0; i < 8; ++i) {
        CHECK(rp[i * 4] == idx[i], "without the swap the entry is the index");
        CHECK(rs[i * 4] == expect[i], "with the swap: groups 1 and 2 of every 32 entries trade places");
        CHECK(rs[i * 4 + 1] == 255 - expect[i], "the entry's other channels move with it");
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
