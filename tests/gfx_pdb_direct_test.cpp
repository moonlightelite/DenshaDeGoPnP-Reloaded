// tests/gfx_pdb_direct_test.cpp
//
// Byte-exact routing test for the rendPdbDirectWithAttr (0x2056e4) dispatcher
// (src/graphics/train_seams.h): the unconditional WinSetDBBaseAlphaF (0x195c64)
// first call, the resolveWinGroup unbound early-return, and the 15-way routing
// on loadVariant (pdbCtl+0x2c) x flags bits {27,26,22,17,16} x (color3==128)
// to the 4 ported PdbRend variants (pdbRend0/pdbRend/pdbRendA/pdbRend0A —
// verified via the Db2Command sub-window/variant) and the 8 unported variant
// seams (verified via recorders). The 3rd variant arg is datPtr (the DAT
// pass-table), NOT pdbCtl (only the control object for loadVariant/texDir).
//
// Source of truth: Ghidra program `dgf`, rendPdbDirectWithAttr @ 0x2056e4
// (132 instructions) — the branch conditions decoded from the disassembly
// (lsls #4/#5/#e/#f/#9 -> bits 27/26/17/16/22; the 128.0f literal at 0x205858).
//
// The DAT / texture-table / _pdbctl 32-bit pointers are allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) to round-trip through uint32_t on a 64-bit host.

#include "../src/graphics/train_seams.h"

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "low4gb_fixture.h"

using namespace dgf::gfx;

static int g_fails = 0;
static void check(bool cond, const char* fmt, ...) {
    if (cond) return;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "FAIL: ");
    std::vfprintf(stderr, fmt, ap);
    std::fprintf(stderr, "\n");
    ++g_fails;
}
using lowfx::u32;  // aborts when an address does not fit 32 bits (tests/low4gb_fixture.h)

// A DAT container: 8-byte header + (ptr,size) pairs.
struct DatContainer {
    uint8_t header[8];
    Db2Pair pairs[8];
};

// ── The 8 unported-variant recorders (bound to the seam slots) ────────────
enum VariantId {
    V_NONE = -1, V_0FLARE, V_0SPEC, V_FLARE, V_ETEX, V_ETEXA, V_ETEXSPEC,
    V_ETEXST, V_ETEXFLARE
};
static int g_variant = V_NONE;
static uint32_t g_recDat = 0;
static const void* g_recTex = nullptr;
static float g_recUv0 = 0.0f, g_recUv1 = 0.0f;
static int g_recCull = -1;

static void rec0Flare(const WinGroup&, const ALMatrix&, const void* d, int c) { g_variant = V_0FLARE; g_recDat = u32(d); g_recCull = c; }
static void rec0Spec(const WinGroup&, const ALMatrix&, const void* d, int c) { g_variant = V_0SPEC; g_recDat = u32(d); g_recCull = c; }
static void recFlare(const WinGroup&, const ALMatrix&, const void* d, const void* t, int c) { g_variant = V_FLARE; g_recDat = u32(d); g_recTex = t; g_recCull = c; }
static void recETex(const WinGroup&, const ALMatrix&, const void* d, const void* t, int c) { g_variant = V_ETEX; g_recDat = u32(d); g_recTex = t; g_recCull = c; }
static void recETexA(const WinGroup&, const ALMatrix&, const void* d, const void* t, int c) { g_variant = V_ETEXA; g_recDat = u32(d); g_recTex = t; g_recCull = c; }
static void recETexSpec(const WinGroup&, const ALMatrix&, const void* d, const void* t, int c) { g_variant = V_ETEXSPEC; g_recDat = u32(d); g_recTex = t; g_recCull = c; }
static void recETexFlare(const WinGroup&, const ALMatrix&, const void* d, const void* t, int c) { g_variant = V_ETEXFLARE; g_recDat = u32(d); g_recTex = t; g_recCull = c; }
static void recETexST(const WinGroup&, const ALMatrix&, const void* d, const void* t, float u0, float u1, int c) { g_variant = V_ETEXST; g_recDat = u32(d); g_recTex = t; g_recUv0 = u0; g_recUv1 = u1; g_recCull = c; }

static float g_baseAlpha = -1.0f;
static void recAlpha(float a) { g_baseAlpha = a; }

// The WinGroup fixture + the resolveWinGroup seam (g_resolveBound toggles the
// unbound null-return for the early-return test).
static uint32_t g_winArray[16];
static WinGroup g_wg{g_winArray};
static bool g_resolveBound = false;
static const WinGroup* recResolve(uint32_t) { return g_resolveBound ? &g_wg : nullptr; }

int main() {
    const size_t REGION = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host

    // passTable: 3 non-empty passes; the raw headers carry texture count
    // (p[1]) = 0 so the textured variants' tdbTransTexAll walks 0 entries and
    // never touches texHead. p[0] = 2 (even) -> header +0x80.
    auto rawBase = [&](int pass) -> uint8_t* { return region + pass * 0x100; };
    for (int pass = 1; pass <= 3; ++pass) {
        std::memset(rawBase(pass), 0, 0x100);
        rawBase(pass)[0] = 0x02;
        rawBase(pass)[1] = 0x00;
    }
    DatContainer* passTable = reinterpret_cast<DatContainer*>(region + 0x3000);
    std::memset(passTable, 0, sizeof(*passTable));
    passTable->header[0] = 'd'; passTable->header[1] = 'A';
    passTable->header[2] = 'T'; passTable->header[3] = 0;
    for (int pass = 1; pass <= 3; ++pass)
        passTable->pairs[pass] = {u32(rawBase(pass)), 0x40};
    // texHead: a minimal valid DAT container (datGetTag'd but not walked).
    DatContainer* texHead = reinterpret_cast<DatContainer*>(region + 0x3100);
    std::memset(texHead, 0, sizeof(*texHead));
    texHead->header[0] = 'd'; texHead->header[1] = 'A';
    texHead->header[2] = 'T'; texHead->header[3] = 0;
    // _pdbctl control object: +0x8 = texDir, +0x2c = loadVariant.
    uint8_t* pdbCtl = region + 0x3200;
    std::memset(pdbCtl, 0, 0x40);
    *reinterpret_cast<uint32_t*>(pdbCtl + 0x8) = u32(texHead);
    // The WinGroup sub-window tokens (distinct: [1]/[3]/[7] dual base,
    // [2]/[4]/[8] dual Sis, [5] A base, [6] A Sis).
    for (int i = 0; i < 16; ++i) g_winArray[i] = 0x100 + i;

    BindWinSetDBBaseAlphaF(recAlpha);
    BindResolveWinGroup(recResolve);
    BindPdbRend0Flare(rec0Flare);
    BindPdbRend0Specular(rec0Spec);
    BindPdbRendFlare(recFlare);
    BindPdbRendETex(recETex);
    BindPdbRendETexA(recETexA);
    BindPdbRendETexSpecular(recETexSpec);
    BindPdbRendETexFlare(recETexFlare);
    BindPdbRendETexSTOffset(recETexST);
    BindSystemTime(0x1234);
    BindSysCount(0x5678);

    const uint32_t hWinGroup = 0xabc;
    const uint32_t datPtrVal = u32(passTable);
    // The production chain passes the REGISTRY TOKEN (objLinkPdb stores
    // it into objctl+0xd4; the seam resolves it back to the block).
    const uint32_t pdbCtlVal = pdbHostTagRegister(pdbCtl);
    const uint32_t texDirVal = u32(texHead);
    ALMatrix world{};

    const uint32_t B27 = 1u << 27, B26 = 1u << 26, B22 = 1u << 22;
    const uint32_t B17 = 1u << 17, B16 = 1u << 16;

    auto reset = [&]() {
        clearDb2Commands();
        g_variant = V_NONE; g_recDat = 0; g_recTex = nullptr;
        g_recUv0 = 0.0f; g_recUv1 = 0.0f; g_recCull = -1; g_baseAlpha = -1.0f;
    };
    auto disp = [&](uint32_t loadVar, uint32_t flags, float color3, int cull) {
        reset();
        *reinterpret_cast<uint32_t*>(pdbCtl + 0x2c) = loadVar;
        rendPdbDirectWithAttr(hWinGroup, pdbCtlVal, datPtrVal, world,
                              color3, 0.25f, 0.75f, flags, cull);
    };

    // ── Unbound: resolveWinGroup returns null -> no-op after WinSetDBBaseAlphaF.
    g_resolveBound = false;
    disp(0, B27, 128.0f, 1);
    check(g_baseAlpha == 128.0f, "unbound: WinSetDBBaseAlphaF called first (got %f)", g_baseAlpha);
    check(g_variant == V_NONE, "unbound: no seam variant called (got %d)", g_variant);
    check(db2CommandCount() == 0, "unbound: no Db2Command (got %zu)", db2CommandCount());

    g_resolveBound = true;

    // ── loadVariant == 0 ──
    disp(0, B27, 128.0f, 1);
    check(g_variant == V_0FLARE, "lv0 bit27 -> PdbRend0Flare (got %d)", g_variant);
    check(g_recDat == datPtrVal, "lv0 bit27: dat arg is datPtr (got 0x%x want 0x%x)", g_recDat, datPtrVal);
    check(g_recCull == 1, "lv0 bit27: cull passed (got %d)", g_recCull);
    check(g_baseAlpha == 128.0f, "lv0 bit27: WinSetDBBaseAlphaF first (got %f)", g_baseAlpha);

    disp(0, B26, 128.0f, 0);
    check(g_variant == V_NONE && db2CommandCount() == 3, "lv0 bit26 c0 -> pdbRend0A base (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) check(db2CommandList()[0].win == g_winArray[5], "lv0 bit26 c0: win[5] (got 0x%x)", db2CommandList()[0].win);

    disp(0, B26, 128.0f, 1);
    check(db2CommandCount() == 3, "lv0 bit26 c1 -> pdbRend0A Sis (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        check(db2CommandList()[0].win == g_winArray[6], "lv0 bit26 c1: win[6] (got 0x%x)", db2CommandList()[0].win);
        check(db2CommandList()[0].variant == DB2_SIS, "lv0 bit26 c1: variant SIS (got %u)", db2CommandList()[0].variant);
    }

    disp(0, 0, 128.0f, 0);
    check(db2CommandCount() == 3, "lv0 none a128 c0 -> pdbRend0 base (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) check(db2CommandList()[0].win == g_winArray[1], "lv0 none a128 c0: win[1] (got 0x%x)", db2CommandList()[0].win);

    disp(0, 0, 200.0f, 0);
    check(db2CommandCount() == 3, "lv0 none a200 c0 -> pdbRend0A base (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) check(db2CommandList()[0].win == g_winArray[5], "lv0 none a200 c0: win[5] (got 0x%x)", db2CommandList()[0].win);

    // ── loadVariant != 0, bit22 clear ──
    disp(1, B27, 200.0f, 0);
    check(g_variant == V_FLARE, "lv1 !22 bit27 -> PdbRendFlare (got %d)", g_variant);
    check(g_recTex == reinterpret_cast<const void*>(static_cast<uintptr_t>(texDirVal)), "lv1 !22 bit27: tex arg is texDir (got %p want 0x%x)", g_recTex, texDirVal);

    disp(1, B26, 200.0f, 0);
    check(db2CommandCount() == 3, "lv1 !22 bit26 c0 -> pdbRendA base (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) check(db2CommandList()[0].win == g_winArray[5], "lv1 !22 bit26 c0: win[5] (got 0x%x)", db2CommandList()[0].win);

    disp(1, B17, 200.0f, 0);
    check(g_variant == V_0SPEC, "lv1 !22 bit17 -> PdbRend0Specular (got %d)", g_variant);

    disp(1, 0, 128.0f, 0);
    check(db2CommandCount() == 3, "lv1 !22 none a128 c0 -> pdbRend base (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) check(db2CommandList()[0].win == g_winArray[1], "lv1 !22 none a128 c0: win[1] (got 0x%x)", db2CommandList()[0].win);

    disp(1, 0, 200.0f, 0);
    check(db2CommandCount() == 3, "lv1 !22 none a200 c0 -> pdbRendA base (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) check(db2CommandList()[0].win == g_winArray[5], "lv1 !22 none a200 c0: win[5] (got 0x%x)", db2CommandList()[0].win);

    // ── loadVariant != 0, bit22 set ──
    disp(1, B22 | B27, 200.0f, 0);
    check(g_variant == V_ETEXFLARE, "lv1 22 bit27 -> PdbRendETexFlare (got %d)", g_variant);

    disp(1, B22 | B26, 200.0f, 0);
    check(g_variant == V_ETEXA, "lv1 22 bit26 -> PdbRendETexA (got %d)", g_variant);

    disp(1, B22 | B17, 200.0f, 0);
    check(g_variant == V_ETEXSPEC, "lv1 22 bit17 -> PdbRendETexSpecular (got %d)", g_variant);

    disp(1, B22 | B16, 200.0f, 0);
    check(g_variant == V_ETEXST, "lv1 22 bit16 -> PdbRendETexSTOffset (got %d)", g_variant);
    check(g_recUv0 == 0.25f && g_recUv1 == 0.75f, "lv1 22 bit16: uv0/uv1 passed (got %f/%f)", g_recUv0, g_recUv1);

    disp(1, B22, 128.0f, 0);
    check(g_variant == V_ETEX, "lv1 22 none a128 -> PdbRendETex (got %d)", g_variant);

    disp(1, B22, 200.0f, 0);
    check(g_variant == V_ETEXA, "lv1 22 none a200 -> PdbRendETexA (got %d)", g_variant);

    lowfx::lowFree(region, REGION);
    if (g_fails) {
        std::fprintf(stderr, "gfx_pdb_direct_test: %d FAILURES\n", g_fails);
        return 1;
    }
    std::printf("gfx_pdb_direct_test: all checks passed\n");
    return 0;
}
