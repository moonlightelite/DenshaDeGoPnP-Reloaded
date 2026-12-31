// Direct locks for the five ported PdbRend special variants (tdb_render.h)
// and their live side effects — beyond the dispatcher routing coverage in
// gfx_pdb_direct_test.cpp.
//   1. The trLightColor 3x4 matrix layout: word [4*i + j] = colour j's
//      component i (the sceVu0LightColorMatrix 0x199720 transposed scatter,
//      decompile-verified). Non-symmetric bind + ttTrGetLightColor column
//      reads + the ttTrSetLightColor round trip.
//   2. The specular live prefix: ttTrGetLightColor -> ttTrSetLightColor
//      (orig, zerocol x3) zeroes colours 1..3 and PRESERVES colour 0.
//   3. WinAddPacketDBCommonInfo increments exactly once per specular call.
//   4. The dead-body variants (0Flare/Flare/ETexFlare) are pure window
//      selections: no light mutation, no DBCommonInfo.
#include <cstdio>
#include <cstring>

#include "graphics/train_seams.h"  // bindPdbRendVariants + the light mirror
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

int main() {
    // The window-token fixture: the variants index winArray up to [0xe].
    static uint32_t tokens[16];
    for (int i = 0; i < 16; i++) tokens[i] = 0x1000u + static_cast<unsigned>(i);
    const gfx::WinGroup wg{tokens};

    // ── 1. non-symmetric matrix bind + get (the 3x4 layout lock) ────────────
    {
        // colour j = {10*j + 0, 10*j + 1, 10*j + 2, ignored} — non-symmetric.
        const float c[4][3] = {{10, 11, 12}, {20, 21, 22}, {30, 31, 32}, {40, 41, 42}};
        gfx::trLightColorBind(c);
        // word [4*i + j] = c[j][i]: word 0 = 10, word 1 = 20, word 2 = 30,
        // word 3 = 40, word 4 = 11, word 5 = 21, ...
        CHECK(gfx::trLightColorMirror[0] == 10.0f && gfx::trLightColorMirror[1] == 20.0f &&
              gfx::trLightColorMirror[2] == 30.0f && gfx::trLightColorMirror[3] == 40.0f,
              "bind: colour 0 down column 0");
        CHECK(gfx::trLightColorMirror[4] == 11.0f && gfx::trLightColorMirror[5] == 21.0f,
              "bind: colour 1 down column 1");
        CHECK(gfx::trLightColorMirror[8] == 12.0f && gfx::trLightColorMirror[9] == 22.0f,
              "bind: colour 2 down column 2");
        float o0[4], o1[4], o2[4], o3[4];
        gfx::ttTrGetLightColor(o0, o1, o2, o3);
        CHECK(o0[0] == 10.0f && o0[1] == 11.0f && o0[2] == 12.0f && o0[3] == 1.0f,
              "get: colour 0 rgb + alpha 1");
        CHECK(o1[0] == 20.0f && o1[1] == 21.0f && o1[2] == 22.0f && o1[3] == 1.0f,
              "get: colour 1 rgb + alpha 1");
        CHECK(o3[0] == 40.0f && o3[1] == 41.0f && o3[2] == 42.0f && o3[3] == 1.0f,
              "get: colour 3 rgb + alpha 1");
    }

    // ── 2. set round trip (set then get through distinct colours) ────────────
    {
        const float a[4] = {1, 2, 3, 9}, b[4] = {4, 5, 6, 9};
        const float c[4] = {7, 8, 9, 9}, d[4] = {10, 11, 12, 9};
        gfx::ttTrSetLightColor(a, b, c, d);
        float o0[4], o1[4], o2[4], o3[4];
        gfx::ttTrGetLightColor(o0, o1, o2, o3);
        CHECK(o0[0] == 1 && o0[1] == 2 && o0[2] == 3, "round trip colour 0 = a.rgb");
        CHECK(o1[0] == 4 && o1[1] == 5 && o1[2] == 6, "round trip colour 1 = b.rgb");
        CHECK(o2[0] == 7 && o2[1] == 8 && o2[2] == 9, "round trip colour 2 = c.rgb");
        CHECK(o3[0] == 10 && o3[1] == 11 && o3[2] == 12, "round trip colour 3 = d.rgb");
        // the alphas (a[3]..) are dropped by sceVu0LightColorMatrix
        CHECK(o0[3] == 1.0f, "alpha forced to 1 (c[3] dropped)");
    }

    // ── 3. the specular live prefix: light save/zero + DBCommonInfo ──────────
    {
        const float c[4][3] = {{10, 11, 12}, {20, 21, 22}, {30, 31, 32}, {40, 41, 42}};
        gfx::trLightColorBind(c);
        const int before = gfx::winAddPacketDBCommonInfoCount();
        gfx::pdbRend0Specular(wg, gfx::ALMatrix{}, nullptr, 0);
        float o0[4], o1[4], o2[4], o3[4];
        gfx::ttTrGetLightColor(o0, o1, o2, o3);
        CHECK(o0[0] == 10.0f && o0[1] == 11.0f && o0[2] == 12.0f,
              "specular preserves colour 0");
        CHECK(o1[0] == 0.0f && o1[1] == 0.0f && o1[2] == 0.0f && o1[3] == 1.0f,
              "specular zeroes colour 1");
        CHECK(o2[0] == 0.0f && o2[2] == 0.0f && o3[1] == 0.0f,
              "specular zeroes colours 2..3");
        CHECK(gfx::winAddPacketDBCommonInfoCount() == before + 1,
              "specular DBCommonInfo exactly once");
    }

    // ── 4. ETexSpecular: the same live prefix ────────────────────────────────
    {
        const float c[4][3] = {{10, 11, 12}, {20, 21, 22}, {30, 31, 32}, {40, 41, 42}};
        gfx::trLightColorBind(c);
        const int before = gfx::winAddPacketDBCommonInfoCount();
        gfx::pdbRendETexSpecular(wg, gfx::ALMatrix{}, nullptr, nullptr, 1);
        float o0[4], o1[4], o2[4], o3[4];
        gfx::ttTrGetLightColor(o0, o1, o2, o3);
        CHECK(o0[0] == 10.0f && o1[0] == 0.0f, "etex specular same mutation");
        CHECK(gfx::winAddPacketDBCommonInfoCount() == before + 1,
              "etex specular DBCommonInfo once");
    }

    // ── 5. the dead-body variants: no light mutation, no DBCommonInfo ────────
    {
        const float c[4][3] = {{10, 11, 12}, {20, 21, 22}, {30, 31, 32}, {40, 41, 42}};
        gfx::trLightColorBind(c);
        const int before = gfx::winAddPacketDBCommonInfoCount();
        gfx::pdbRend0Flare(wg, gfx::ALMatrix{}, nullptr, 0);
        gfx::pdbRendFlare(wg, gfx::ALMatrix{}, nullptr, nullptr, 1);
        gfx::pdbRendETexFlare(wg, gfx::ALMatrix{}, nullptr, nullptr, 0);
        float o0[4], o1[4], o2[4], o3[4];
        gfx::ttTrGetLightColor(o0, o1, o2, o3);
        CHECK(o1[0] == 20.0f, "flare variants do not touch the light matrix");
        CHECK(gfx::winAddPacketDBCommonInfoCount() == before,
              "flare variants do not call DBCommonInfo");
    }

    // ── 6. the dispatcher slot bindings (bindPdbRendVariants) ────────────────
    {
        gfx::bindPdbRendVariants();
        CHECK(gfx::s_pdbRend0Flare != nullptr, "slot: 0Flare bound");
        CHECK(gfx::s_pdbRend0Specular != nullptr, "slot: 0Specular bound");
        CHECK(gfx::s_pdbRendFlare != nullptr, "slot: Flare bound");
        CHECK(gfx::s_pdbRendETex != nullptr, "slot: ETex bound (direct lock)");
        CHECK(gfx::s_pdbRendETexSpecular != nullptr, "slot: ETexSpecular bound");
        CHECK(gfx::s_pdbRendETexFlare != nullptr, "slot: ETexFlare bound");
        CHECK(gfx::s_pdbRendETexA != nullptr, "slot: ETexA bound (locked)");
        CHECK(gfx::s_pdbRendETexSTOffset != nullptr,
              "slot: ETexSTOffset bound (locked)");
    }

    std::printf(failures ? "gfx_pdb_variants_test: %d FAIL\n"
                         : "gfx_pdb_variants_test: all PASS\n",
                failures);
    return failures ? 1 : 0;
}
