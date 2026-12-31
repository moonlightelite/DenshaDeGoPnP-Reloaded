// wire_alpha_test.cpp - the overhead wire pass's strip alpha and alpha-test constants (src/render/wire_alpha.h, trRilRendWall2 0x206b0c).
//
// What it locks (the numbers come from the decompile of trRilRendWall2 in Ghidra and Binary Ninja and from the original's GL trace of the Osaki /
// Tokaido starts, see the header):
//   - the strip alpha law: dropped below z = -80, 128 below _WallDispLimit / 2, (limit - z) * 1.8285714 clamped to 128 up to the limit, dropped at the limit;
//   - the alpha reference is the constant 128/255 whatever the strip alpha (traced program-7 draws: uColor.a 0.177 .. 0.642, all uAlphaRef 0.50196);
//   - a texel of a faded strip survives when mask * alpha > 128/255: mask 1 at alpha 0.6 survives under the traced constant and was discarded by the old
//     per-strip division (the fade applied twice: 0.6 * 1.0 <= 0.50196 / 0.6);
//   - the CPU cut keeps a strip of alpha 0.51 and drops alpha 128/255 and below.
#include "../src/render/wire_alpha.h"

#include <cmath>
#include <cstdio>

using namespace dgf::wirealpha;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_fail;
    }
}
static bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

int main() {
    const float kLimit = 101.25f;   // 135 * _RendPow 0.75 (the original's _WallDispLimit at the Osaki start)
    float a8 = -1.0f;
    check(kRef > 0.50195f && kRef < 0.50197f, "kRef is 128/255 = 0.50196 (the traced uAlphaRef)");
    check(!stripAlpha8(-80.5f, kLimit, &a8), "z < -80 drops the strip");
    check(stripAlpha8(-79.0f, kLimit, &a8) && near(a8, 128.0f), "z = -79 (behind the eye, inside the window) keeps alpha 128");
    check(stripAlpha8(10.0f, kLimit, &a8) && near(a8, 128.0f), "z = 10 < limit / 2: alpha 128");
    check(stripAlpha8(50.0f, kLimit, &a8) && near(a8, 128.0f), "z = 50 < limit / 2 = 50.625: alpha 128");
    check(stripAlpha8(51.8f, kLimit, &a8) && near(a8, (kLimit - 51.8f) * 1.8285714f), "z = 51.8: the ramp");
    // the traced strips of the Tokaido 44 start: alpha 0.705 at the near end w = 51.8, 0.508 at w = 65.6 (uColor.a = a8 / 128)
    check(near(a8 / 128.0f, 0.705f, 2e-3f), "the ramp reproduces the traced alpha 0.705 at z 51.8");
    check(stripAlpha8(65.6f, kLimit, &a8) && near(a8 / 128.0f, 0.5082f, 2e-3f), "the ramp reproduces the traced alpha 0.508 at z 65.6");
    check(!stripAlpha8(101.25f, kLimit, &a8), "z = limit drops the strip");
    check(!stripAlpha8(120.0f, kLimit, &a8), "z beyond the limit drops the strip");

    // the fragment test with the traced constant and with the old division
    const float a = 0.6f, mask = 1.0f;
    check(!discards(mask, a, uAlphaRefFor(a, false)), "alpha 0.6, mask 1, traced uAlphaRef: the texel survives");
    check(discards(mask, a, uAlphaRefFor(a, true)), "the legacy per-strip division discarded the same texel (the double fade)");
    check(near(uAlphaRefFor(0.3f, false), kRef) && near(uAlphaRefFor(1.0f, false), kRef), "the uAlphaRef does not depend on the strip alpha");
    check(!discards(0.9f, 0.6f, kRef) && discards(0.9f, 0.6f, uAlphaRefFor(0.6f, true)), "a soft texel: mask 0.9 * 0.6 = 0.54 survives the traced reference and was cut by the division");
    check(discards(0.8f, 0.6f, kRef), "mask 0.8 * 0.6 = 0.48 <= 0.50196 is discarded (soft edge cut)");

    // the CPU cut
    check(!stripInvisible(0.51f), "alpha 0.51 is kept (mask 1 gives 0.51 > 0.50196)");
    check(stripInvisible(128.0f / 255.0f), "alpha 128/255 is dropped (nothing can pass)");
    check(stripInvisible(0.3f), "alpha 0.3 is dropped");

    if (g_fail) {
        std::fprintf(stderr, "wire_alpha_test: %d failure(s)\n", g_fail);
        return 1;
    }
    std::printf("wire_alpha_test: OK\n");
    return 0;
}
