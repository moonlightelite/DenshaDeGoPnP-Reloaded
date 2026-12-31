// tests/gfx_winset_dbcolor_test.cpp
//
// Verifies the L5 window-state ports (src/graphics/train_l4_impl.h):
//   * WinSetDBBaseColorRGBF (0x196e38) -> winSetDBBaseColorRGBFReal: the
//     three plain stores into _BaseColor (host: s_dbBaseColor);
//   * WinSetSpecularS (0x196e5c) -> winSetSpecularSReal: the plain store
//     into specular_s (host: s_dbSpecularS);
//   * the L5 ConvTextureUse16 byte (original global 0x735954) ->
//     g_convTextureUse16Byte + setConvTextureUse16;
//   * the seam dispatch through the train_seams.h slots: unbound -> the
//     documented no-op / 0 fallbacks; bound (bindL4Seams) -> the real
//     implementations; the gameStatusWord354 slot's dispatch (the host
//     binds the real GameState::gameStatus354 field in main.cpp - here a
//     fixture lambda locks the dispatch).

#include "../src/graphics/train_l4_impl.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdarg>

using namespace dgf::gfx;

static int g_checks = 0;
static int g_fails = 0;
static void check(bool cond, const char* fmt, ...) {
    ++g_checks;
    if (cond) return;
    ++g_fails;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "FAIL: ");
    std::vfprintf(stderr, fmt, ap);
    std::fprintf(stderr, "\n");
    va_end(ap);
}
static void eqf(float got, float want, const char* what) {
    check(got == want, "%s: got %f want %f", what, got, want);
}

int main() {
    // ── Unbound: the documented no-op fallbacks ─────────────────────────────
    {
        check(s_dbBaseColor[0] == 0.0f && s_dbBaseColor[1] == 0.0f &&
              s_dbBaseColor[2] == 0.0f, "init: _BaseColor is zero");
        check(s_dbSpecularS == 0.0f, "init: specular_s is zero");

        winSetDBBaseColorRGBF(1.5f, 2.5f, 3.5f);
        check(s_dbBaseColor[0] == 0.0f && s_dbBaseColor[1] == 0.0f &&
              s_dbBaseColor[2] == 0.0f, "unbound RGBF: documented no-op");
        winSetSpecularS(0.75f);
        check(s_dbSpecularS == 0.0f, "unbound SpecularS: documented no-op");
        check(!convTextureUse16(), "unbound ConvTextureUse16: fallback false");
        check(gameStatusWord354() == 0, "unbound gameStatusWord354: fallback 0");
    }

    // ── Bind the L4 seams (the host init path) ─────────────────────────────
    bindL4Seams();

    // ── WinSetDBBaseColorRGBF: the three plain stores ──────────────────────
    {
        winSetDBBaseColorRGBF(1.5f, 2.5f, 3.5f);
        eqf(dbBaseColor()[0], 1.5f, "RGBF r store");
        eqf(dbBaseColor()[1], 2.5f, "RGBF g store");
        eqf(dbBaseColor()[2], 3.5f, "RGBF b store");
        // Re-set (the state is writable, not latched).
        winSetDBBaseColorRGBF(2.0f, 0.0f, 1.0f);
        eqf(dbBaseColor()[0], 2.0f, "RGBF r re-set");
        eqf(dbBaseColor()[1], 0.0f, "RGBF g re-set");
        eqf(dbBaseColor()[2], 1.0f, "RGBF b re-set");
    }

    // ── WinSetSpecularS: the plain store ───────────────────────────────────
    {
        winSetSpecularS(0.75f);
        eqf(dbSpecularS(), 0.75f, "SpecularS store");
        winSetSpecularS(1.25f);
        eqf(dbSpecularS(), 1.25f, "SpecularS re-set");
    }

    // ── The ConvTextureUse16 byte (the __rendobj ×0.25 gate input) ─────────
    {
        check(g_convTextureUse16Byte == 0, "init: the byte is the image 0");
        check(!convTextureUse16(), "byte 0 -> convTextureUse16 false");
        setConvTextureUse16(1);  // the MenuEnd (0x1ef629) value
        check(g_convTextureUse16Byte == 1, "set: the byte is 1");
        check(convTextureUse16(), "byte 1 -> convTextureUse16 true");
        setConvTextureUse16(3);  // any nonzero value is "use 16"
        check(convTextureUse16(), "byte 3 -> convTextureUse16 true");
        setConvTextureUse16(0);
        check(!convTextureUse16(), "byte 0 -> convTextureUse16 false (2)");
    }

    // ── The gameStatusWord354 dispatch (the real field is bound in
    //     main.cpp; a fixture lambda locks the dispatch) ────────────────────
    {
        check(gameStatusWord354() == 0, "gameStatusWord354 still unbound -> 0");
        s_gameStatusWord354 = []() { return 3; };
        check(gameStatusWord354() == 3, "bound gameStatusWord354 dispatches");
        s_gameStatusWord354 = nullptr;
        check(gameStatusWord354() == 0, "unbound again -> 0");
    }

    if (g_fails == 0)
        std::printf("ALL OK (winset_dbcolor: %d checks)\n", g_checks);
    return g_fails == 0 ? 0 : 1;
}
