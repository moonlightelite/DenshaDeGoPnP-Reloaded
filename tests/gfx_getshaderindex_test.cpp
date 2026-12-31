// gfx_getshaderindex_test.cpp - L2 shader-index encoder (0x38fffc) axis
// derivation.
//
// Pins ALDefaultShaderImpGLES::GetShaderIndex (the 576-domain variant index
// the ALVertexList Draw path 0x38df00 selects) for the axis-derivation half:
// given an ALMaterial + ALVertexList + ALVertexListQueries + light count, it
// derives the seven compact shader axes (texture / color / bit8 / bit21 / f0xd0 / lighting / uv)
// and folds them through the L1 helper (DGFDefaultShaderGLES::GetShaderIndex,
// already byte-exact-validated by gfx_shader_data_test).
//
// Every assertion below is against the decompiled 0x38fffc emitter (research/
// R-l2-4.md): the axis values are the original's derivation; the final 576-slot
// fold is the L1 helper (the algebraically-identical 7-axis helper 0x391c18).
//
// What is CONFIRMED here (axis values from the decompile):
//  a1 texture : 0 (no tex / DummyTexImp) / 1 (plain, class 1) / 4 (EC1A, class 2)
//  a2 color   : 1 (lit/pre-lit, or non-white rgb) / 0 (white, opaque) /
//               2 (state bits 17-18 set, OR +0x1d color-mode override != 0xff)
//  a3 bit8    : (state >> 8) & 1 (alpha test)
//  a4 bit21   : (state >> 21) & 1 (fog)
//  a5         : vertex-list +0xd0
//  a6 lighting: 0 (no light path) / 1 (light path active)
//  a7 uv      : 0 / 1 / 2 (uv-offset mode)
//
// The light path activates when uvPresence != 0 AND (lightCount != 0 OR the
// param table reports lights); otherwise a6=0 and the lit/pre-lit flag (bVar9)
// is the vertex list's preLighting.

#include "../src/graphics/resources.h"
#include "../src/render/dgf_default_shader.h"
#include <cstdio>
#include <cstdint>

using namespace dgf;
using namespace dgf::gfx;

static int g_fail = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            ++g_fail;                                                        \
            std::printf("FAIL: %s (line %d)\n", msg, __LINE__);              \
        }                                                                    \
    } while (0)

// Assert GetShaderIndex(mat, vs, lightCount) derives exactly the axes
// (a1..a7) and folds them through the original 0x38fffc's exact arithmetic
// (verified against the ARM assembly at 0x3900ec-0x390106):
//   a6 + (bit21 + (bit8 + (a2 + (a1 + a7) * 3) * 2) * 2) * 3 + a5) * 2
// where a3 = bit8, a4 = bit21 (each 0/1).
static void expect(const char* name, const ALMaterial& mat,
    const ALVertexList& vl, const ALVertexListQueries& q, int lightCount,
    uint32_t a1, uint32_t a2, bool a3, bool a4, uint32_t a5, bool a6,
    uint32_t a7) {
    const uint32_t got = GetShaderIndex(mat, vl, q, lightCount);
    const uint32_t want = a6 +
        ((a4 + (a3 + (a2 + (a1 + a7) * 3) * 2) * 2) * 3 + a5) * 2;
    CHECK(got == want, name);
    if (got != want) {
        std::printf("    got=%u want=%u\n", got, want);
    }
}

int main() {
    // 1. All defaults: no tex, white opaque, no fog/alpha, no light, zero uv
    //    offset, field_0x2f low nibble 0 (not 4) -> uvMode 2.
    {
        ALMaterial mat;
        ALVertexList vl; ALVertexListQueries q;
        expect("1 defaults", mat, vl, q, 0, 0, 0, false, false, 0, false, 2);
    }

    // 2. Plain texture (format class 1) -> a1 = 1.
    {
        ALMaterial mat;
        ALTexture tex;  // ctor: class 1
        mat.SetTexture(0, &tex);
        ALVertexList vl; ALVertexListQueries q;
        expect("2 plain texture", mat, vl, q, 0, 1, 0, false, false, 0, false, 2);
    }

    // 3. EC1A texture (format class 2) -> a1 = 4.
    {
        ALMaterial mat;
        ALTexture tex;
        tex.SetImage(16, 16, ImageFourCC::kEC1A, false);  // class 2
        mat.SetTexture(0, &tex);
        ALVertexList vl; ALVertexListQueries q;
        expect("3 EC1A texture", mat, vl, q, 0, 4, 0, false, false, 0, false, 2);
    }

    // 4. Non-white rgb color -> a2 = 1 (opaque path).
    {
        ALMaterial mat;
        mat.SetColor(ALVector4{0.5f, 0.5f, 0.5f, 1.0f});
        ALVertexList vl; ALVertexListQueries q;
        expect("4 non-white color", mat, vl, q, 0, 0, 1, false, false, 0, false, 2);
    }

    // 5. Light path active (uvPresence != 0, global lightCount != 0) -> a6 = 1,
    //    lit flag true -> a2 = 1.
    {
        ALMaterial mat;
        ALVertexList vl; ALVertexListQueries q;
        q.uvPresence = 1;
        g_alLightCount = 1;  // read by the default lightCount argument
        expect("5 light path", mat, vl, q, 1, 0, 1, false, false, 0, true, 2);
        g_alLightCount = 0;
    }

    // 6. Fog (state bit 21) -> a4 = 1.
    {
        ALMaterial mat;
        mat.SetFogEnable(true);
        ALVertexList vl; ALVertexListQueries q;
        expect("6 fog", mat, vl, q, 0, 0, 0, false, true, 0, false, 2);
    }

    // 7. State bits 17-18 set (0x30000) -> a2 = 2 (color-mode force).
    {
        ALMaterial mat;
        mat.SetStateWord(0xe000u | 0x30000u);
        ALVertexList vl; ALVertexListQueries q;
        expect("7 state bits 17-18", mat, vl, q, 0, 0, 2, false, false, 0, false,
            2);
    }

    // 8. Alpha test (state bit 8) -> a3 = 1.
    {
        ALMaterial mat;
        mat.SetAlphaTestEnable(true);
        ALVertexList vl; ALVertexListQueries q;
        expect("8 alpha test", mat, vl, q, 0, 0, 0, true, false, 0, false, 2);
    }

    // 9. uvMode = 0: zero uv offset, field_0x2f low nibble == 4.
    {
        ALMaterial mat;
        ALVertexList vl; ALVertexListQueries q;
        vl.setUvType(4);
        expect("9 uvMode 0", mat, vl, q, 0, 0, 0, false, false, 0, false, 0);
    }

    // 10. uvMode = 1: uvOffFlag bit 2 set + param table uvOff non-zero.
    {
        ALMaterial mat;
        ALMaterialParam param;
        param.uvOff[0] = 0.5f;
        param.uvOff[1] = 0.5f;
        mat.SetParamTable(&param);
        mat.SetUvOffFlag(4);  // bit 2 set
        ALVertexList vl; ALVertexListQueries q;  // field_0xe4 = 0
        expect("10 uvMode 1 (uvOff)", mat, vl, q, 0, 0, 0, false, false, 0,
            false, 1);
    }

    // 11. uvMode = 1: field_0xe4 != 0 (the else branch).
    {
        ALMaterial mat;
        ALVertexList vl; ALVertexListQueries q;
        vl.setField_0xe4(1);
        expect("11 uvMode 1 (e4)", mat, vl, q, 0, 0, 0, false, false, 0, false, 1);
    }

    // 12. a5 = vertex-list +0xd0 = 5.
    {
        ALMaterial mat;
        ALVertexList vl; ALVertexListQueries q;
        vl.setField_0xd0(5);
        expect("12 a5 f0xd0", mat, vl, q, 0, 0, 0, false, false, 5, false, 2);
    }

    // 13. +0x1d color-mode override != 0xff (state bits 17-18 clear) -> a2 = 2.
    {
        ALMaterial mat;
        mat.SetColorModeOverride(3);
        ALVertexList vl; ALVertexListQueries q;
        expect("13 color-mode override", mat, vl, q, 0, 0, 2, false, false, 0,
            false, 2);
    }

    // 14. Combined: plain texture + alpha test + fog.
    {
        ALMaterial mat;
        ALTexture tex;
        mat.SetTexture(0, &tex);
        mat.SetAlphaTestEnable(true);
        mat.SetFogEnable(true);
        ALVertexList vl; ALVertexListQueries q;
        expect("14 combined", mat, vl, q, 0, 1, 0, true, true, 0, false, 2);
    }

    // 15. Param-table light path (global L==0): tableCount!=0 AND
    //     firstEntry!=null -> light active (a6=1, lit flag -> a2=1).
    {
        static const int dummyLight = 1;
        const void* first[1] = {&dummyLight};
        ALMaterial mat;
        ALMaterialParam param;
        param.lightCount = 1;
        param.entriesPtr = first;
        param.stride = (int)sizeof(first[0]);  // non-null first entry
        mat.SetParamTable(&param);
        ALVertexList vl; ALVertexListQueries q;
        q.uvPresence = 1;
        expect("15 table light active", mat, vl, q, 0, 0, 1, false, false, 0,
            true, 2);
    }

    // 16. Param-table (L==0): tableCount!=0 but firstEntry==null -> NO light.
    //     Pins the inner AND of the original's (T==0 || F==null) no-light
    //     condition; a stray OR would wrongly activate the light path here.
    {
        ALMaterial mat;
        ALMaterialParam param;
        param.lightCount = 1;
        param.entriesPtr = nullptr;  // no first entry
        mat.SetParamTable(&param);
        ALVertexList vl; ALVertexListQueries q;
        q.uvPresence = 1;
        expect("16 table no first entry", mat, vl, q, 0, 0, 0, false, false, 0,
            false, 2);
    }

    // 17. Param-table (L==0): tableCount==0 but firstEntry!=null -> NO light
    //     (the other half of the inner AND).
    {
        static const int dummyLight2 = 1;
        const void* first[1] = {&dummyLight2};
        ALMaterial mat;
        ALMaterialParam param;
        param.lightCount = 0;
        param.entriesPtr = first;
        param.stride = (int)sizeof(first[0]);
        mat.SetParamTable(&param);
        ALVertexList vl; ALVertexListQueries q;
        q.uvPresence = 1;
        expect("17 table count 0", mat, vl, q, 0, 0, 0, false, false, 0, false,
            2);
    }

    // 18. Param-table (L==0): tableCount==0 and firstEntry==null -> NO light.
    {
        ALMaterial mat;
        ALMaterialParam param;
        param.lightCount = 0;
        param.entriesPtr = nullptr;
        mat.SetParamTable(&param);
        ALVertexList vl; ALVertexListQueries q;
        q.uvPresence = 1;
        expect("18 table empty", mat, vl, q, 0, 0, 0, false, false, 0, false, 2);
    }

    if (g_fail == 0) {
        std::printf("gfx_getshaderindex_test: all checks passed\n");
        return 0;
    }
    std::printf("gfx_getshaderindex_test: %d check(s) FAILED\n", g_fail);
    return 1;
}
