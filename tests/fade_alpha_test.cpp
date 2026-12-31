// fade_alpha_test - the exact fade alpha (src/render/fade_alpha.h).
//
// The fade alpha reaches the shader unchanged; the legacy convention (uFadeOut = 1 - alpha, shader alpha = 1 - uFadeOut) is only exact where 1 - alpha is: its round trip loses up to 21 ulp at
// alpha 0.0085 and changes a third of random alphas. The values below are fade alphas of the original's direct draws at the Osaki start camera (sqa p2_252, tools/lane/wld_fade_cmp.py).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "render/fade_alpha.h"

using namespace dgf::render;

static int g_fail = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++g_fail;                                                         \
        }                                                                     \
    } while (0)

static uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

int main() {
    // bit patterns of original uColor.a values (0.008507292, 0.14584270, 0.15995982, 0.20184584, 0.22376563, 0.3039625, 0.38632605): the port's former path was 1 - (1 - a)
    const float orig[] = {0.00850729179f, 0.145842701f, 0.159959823f, 0.20184584f, 0.223765627f, 0.303962499f, 0.386326045f};
    int legacyDiffers = 0;
    for (float a : orig) {
        CHECK(bits(fadeAlphaOut(a, false)) == bits(a));          // the new path: the alpha itself
        if (bits(fadeAlphaOut(a, true)) != bits(a)) ++legacyDiffers;
    }
    CHECK(legacyDiffers >= 5);                                   // the legacy round trip changes most of them (the matched frame: 7 of 32 alphas were not bit-exact)
    CHECK(bits(fadeAlphaOut(0.00850729179f, true)) == bits(0.00850731134f));   // 21 ulp off, as measured
    CHECK(fadeAlphaOut(1.0f, true) == 1.0f && fadeAlphaOut(0.0f, true) == 0.0f);  // opaque and invisible are exact either way
    CHECK(fadeAlphaOut(0.5f, false) == 0.5f);

    // random sweep: the new path is the identity, the legacy one is not (about a third of all alphas change: below 0.5, 1 - a is a multiple of 2^-24)
    uint32_t s = 12345u;
    int diff = 0, n = 20000;
    for (int i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        const float a = static_cast<float>(static_cast<double>(s) / 4294967296.0);   // full float precision (24-bit multiples of 2^-24 would be exact either way)
        CHECK(bits(fadeAlphaOut(a, false)) == bits(a));
        if (bits(fadeAlphaOut(a, true)) != bits(a)) ++diff;
    }
    CHECK(diff > n / 10);

    if (g_fail) {
        std::fprintf(stderr, "fade_alpha_test: %d failure(s)\n", g_fail);
        return 1;
    }
    std::printf("fade_alpha_test: ALL PASS (legacy round trip changes %d of %d random alphas)\n", diff, n);
    return 0;
}
