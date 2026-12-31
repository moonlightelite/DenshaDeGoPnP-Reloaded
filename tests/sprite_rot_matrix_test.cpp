// sprite_rot_matrix_test.cpp - the rotated 2D sprite's uMVPMatrix and local quad (src/render/sprite_rot_matrix.h) against the original's recorded draws.
//
// Data: tests/sprite_rot_matrix_data.h, cut by tools/lane/mk_sprite_rot_data.py from the original's GL captures (Yamanote 01 start frame ring 3296, Osaka 32 ring 1856, Tokaido 44
// rings 3290 .. 3293, and the 2D snapshots of the menu / sequence captures): the speedometer needle (8 x 53 RGBA4444), the ATC marker and the rotated menu sprites, program 1, 1280 x 720. Every matrix (16 floats, upload order) must come out bit for
// bit from sprotm::matrix(2/1280, 2/720, the SpBase scale 720 * 0x3b1c09c1, the 600-unit canvas offset, angle << 4, position). The local quad is the recorded needle draw's vertices.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/render/sprite_rot_matrix.h"
#include "sprite_rot_matrix_data.h"

static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
    const float width = 1280.0f, height = 720.0f;
    const float ow = 2.0f / width, oh = 2.0f / height;
    const float scale = height * 0.00238095247f;                 // GLRenderer nativeScale (DALSpriteExecCommand 0x19d244, bits 0x3b1c09c1)
    const float offsetX = (width - 600.0f * scale) * 0.5f;       // GLRenderer nativeOffsetX (the 600-unit canvas, centred)
    CHECK(bb(0.00238095247f) == 0x3b1c09c1u, "the SpBase scale constant");
    const int n = static_cast<int>(sizeof(kSpriteRotRows) / sizeof(kSpriteRotRows[0]));
    CHECK(n >= 100, "the recorded rotated matrices: %d", n);
    int ok = 0;
    for (int i = 0; i < n; ++i) {
        const SpriteRotRow& r = kSpriteRotRows[i];
        float m[16];
        dgf::sprotm::matrix(ow, oh, scale, offsetX, r.rotUnits, r.posX, r.posY, m);
        bool same = true;
        for (int k = 0; k < 16; ++k) {
            const bool eq = bb(m[k]) == r.bits[k] || (((bb(m[k]) | r.bits[k]) & 0x7fffffffu) == 0);   // +0 == -0
            if (!eq) { same = false; std::printf("  row %d (rot %d): m[%d] port %08x original %08x\n", i, r.rotUnits, k, bb(m[k]), r.bits[k]); }
        }
        CHECK(same, "row %d (rot %d, pos %.1f %.1f): the uMVPMatrix differs from the recorded one", i, r.rotUnits, r.posX, r.posY);
        ok += same ? 1 : 0;
    }
    // the needle's recorded local vertices, in the recorded order TL TR BR | BR BL TL: (-3,-48) (5,-48) (5,5) (5,5) (-3,5) (-3,-48), uv (-0.0625, -0.009433962) .. (0.9375, 0.9905661)
    // (8 x 53 texture, source rectangle (0,0,8,53), UVOffset -0.5)
    float q[30];
    dgf::sprotm::localQuad(8.0f, 53.0f, 3.0f, 48.0f, (0.0f - 0.5f) / 8.0f, (8.0f - 0.5f) / 8.0f, (0.0f - 0.5f) / 53.0f, (53.0f - 0.5f) / 53.0f, q);
    const float wantXY[6][2] = {{-3, -48}, {5, -48}, {5, 5}, {5, 5}, {-3, 5}, {-3, -48}};
    const float wantUV[6][2] = {{-0.0625f, -0.009433962f}, {0.9375f, -0.009433962f}, {0.9375f, 0.9905661f}, {0.9375f, 0.9905661f}, {-0.0625f, 0.9905661f}, {-0.0625f, -0.009433962f}};
    for (int v = 0; v < 6; ++v) {
        CHECK(q[v * 5] == wantXY[v][0] && q[v * 5 + 1] == wantXY[v][1] && q[v * 5 + 2] == 0.0f, "needle vertex %d position (%g, %g)", v, q[v * 5], q[v * 5 + 1]);
        CHECK(std::fabs(q[v * 5 + 3] - wantUV[v][0]) < 1e-7f && std::fabs(q[v * 5 + 4] - wantUV[v][1]) < 1e-7f, "needle vertex %d uv (%g, %g)", v, q[v * 5 + 3], q[v * 5 + 4]);
    }
    // the rotation is exactly the unrotated sprite's matrix at angle 0 (ow, -oh on the diagonal): the translation-only recorded matrices (m0 = 0x3b2f8af9, m5 = 0xbb9c09c1)
    {
        float m[16];
        dgf::sprotm::matrix(ow, oh, scale, offsetX, 0, 9.0f, 317.0f, m);
        CHECK(bb(m[0]) == 0x3b2f8af9u && bb(m[5]) == 0xbb9c09c1u && m[1] == 0.0f && m[4] == 0.0f, "angle 0 reduces to the recorded translation-only matrices (m0 %08x m5 %08x)", bb(m[0]), bb(m[5]));
        CHECK(bb(m[12]) == 0xbf478af8u && bb(m[13]) == 0xbf027028u, "angle 0 translation of the (9, 317) pivot (%08x %08x)", bb(m[12]), bb(m[13]));
    }
    std::printf("[%s] sprite rot matrix: %d/%d recorded uMVPMatrix rows bit-exact, local quad of the needle\n", g_fail ? "FAIL" : "PASS", ok, n);
    return g_fail ? 1 : 0;
}
