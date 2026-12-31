// tests/gfx_pdb_onoff_tex_light_test.cpp
//
// Verifies the Pdb On/Off side-effect routines (src/graphics/
// train_l4_impl.h): PdbOnTexture (0x2049a8) / PdbOffTexture (0x2049ec) via
// db2ModelTextureFlag (DB2ModelOnTexture 0x195070 / DB2ModelOffTexture
// 0x195030), and PdbOnLight (0x204920) / PdbOffLight (0x204964) via
// db2ModelLightFlag (DB2ModelOnLight 0x1950d0 / DB2ModelOffLight 0x1950b0),
// against the Ghidra decompiles:
//   * the DAT tags 1..3 walk (tag[0] is the bound box, never walked);
//   * the size-word gate (a tag with size == 0 is skipped);
//   * PdbGetTdbModelAddress (0x1c9274) (the word at tdb+8 nonzero ->
//     tdb + 8 + (tdb+0xc)*0x10 + 0x48);
//   * the display-list walker: node stride 4 + n*4 words, the per-mesh
//     target at the node + 4 (or + n*4 + 8 when (flags & 0xf) != 0), the
//     texture bit (0x80000) set/cleared on target+1 and target+5, the light
//     bit (0x1000) cleared (ON) / set (OFF) on the node flag word, the link
//     word (2 words before the next node) 0-terminating the walk.
//
// The fixture data is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) so the 32-bit
// address words (the DAT pairs, the node link words) round-trip through
// uint32_t on a 64-bit host.

#include "../src/graphics/train_l4_impl.h"

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "low4gb_fixture.h"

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
static void eqw(uint32_t got, uint32_t want, const char* what) {
    check(got == want, "%s: got 0x%08x want 0x%08x", what, got, want);
}

// The 32-bit pointer value of p; aborts when the address does not fit 32 bits (the fixtures are
// lowAlloc() memory, tests/low4gb_fixture.h).
using lowfx::u32;

// A DAT container: 8-byte header + 4 (ptr,size) pairs.
struct Dat4 {
    uint8_t header[8];
    Db2Pair pairs[4];
};
// A TDB container: 8-byte header + 1 (ptr,size) pair (the model gate).
struct Tdb1 {
    uint8_t header[8];
    Db2Pair pairs[1];
};

int main() {
    const size_t REGION = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host
    std::memset(region, 0, REGION);

    // ── The layout (32-bit offsets within the region) ──────────────────────
    auto* dat = reinterpret_cast<Dat4*>(region + 0x000);
    auto* tdb1 = reinterpret_cast<Tdb1*>(region + 0x100);
    uint32_t* model1 = reinterpret_cast<uint32_t*>(region + 0x150);  // tdb1 + 0x50
    auto* tdb2 = reinterpret_cast<Tdb1*>(region + 0x400);
    uint32_t* model2 = reinterpret_cast<uint32_t*>(region + 0x450);
    auto* tdb3 = reinterpret_cast<Tdb1*>(region + 0x800);
    uint32_t* model3 = reinterpret_cast<uint32_t*>(region + 0x850);
    auto* tdb4 = reinterpret_cast<Tdb1*>(region + 0xC00);
    uint32_t* model4 = reinterpret_cast<uint32_t*>(region + 0xC50);
    auto* datB = reinterpret_cast<Dat4*>(region + 0x040);

    auto datHdr = [&](Dat4* d) {
        d->header[0] = 'd'; d->header[1] = 'A'; d->header[2] = 'T';
        d->header[3] = 0;
        std::memcpy(d->header + 4, "\x04\x00\x00\x00", 4);  // count = 4
    };
    auto tdbHdr = [&](Tdb1* t) {
        t->header[0] = 'd'; t->header[1] = 'A'; t->header[2] = 'T';
        t->header[3] = 0;
        std::memcpy(t->header + 4, "\x01\x00\x00\x00", 4);  // count = 1
    };
    datHdr(dat);
    // The (tdb, model-at-tdb+0x50) pair for each TDB (size 0 -> the +0x50
    // offset; the gate word nonzero -> the indirection is taken).
    tdbHdr(tdb1); tdb1->pairs[0] = {u32(model1), 0};
    tdbHdr(tdb2); tdb2->pairs[0] = {u32(model2), 0};
    tdbHdr(tdb3); tdb3->pairs[0] = {u32(model3), 0};
    tdbHdr(tdb4); tdb4->pairs[0] = {u32(model4), 0};
    // The main DAT: tags 1..3 -> the three TDBs (tag[0] = the bound box, 0).
    dat->pairs[0] = {0, 0};
    dat->pairs[1] = {u32(tdb1), 16};
    dat->pairs[2] = {u32(tdb2), 16};
    dat->pairs[3] = {u32(tdb3), 16};
    // The second DAT: tag 1 -> the k = 0 TDB (tag 2..3 dead).
    datB->pairs[0] = {0, 0};
    datB->pairs[1] = {u32(tdb4), 16};
    datB->pairs[2] = {0, 0};
    datB->pairs[3] = {0, 0};

    // ── The node fixtures ───────────────────────────────────────────────────
    // Two nodes per model:
    //   node 1 @ word 8: n = 1, flags = f1; the link (word 14) -> word 16;
    //   node 2 @ word 16: n = 0, flags = f2; the link (word 18) = 0 (stop).
    // The texture target of node 1 (k = f1 & 0xf = 5) is the node + 5*4 + 8
    // = word 36 (mutate 37, 41); of node 2 (k = 0) word 20 (mutate 21, 25).
    auto buildModel = [&](uint32_t* m, uint32_t f1, uint32_t f2) {
        std::memset(m, 0, 64 * sizeof(uint32_t));
        m[8] = 1;    // n1
        m[9] = f1;   // flags1 (k = f1 & 0xf)
        m[14] = u32(m + 16);  // the node-2 link
        m[16] = 0;   // n2
        m[17] = f2;  // flags2
        m[18] = 0;   // the stop link
    };
    buildModel(model1, 0x5, 0);
    buildModel(model2, 0x5, 0);
    buildModel(model3, 0x5, 0);
    buildModel(model4, 0x0, 0);  // the k = 0 path (target = node + 4)

    const uint32_t TEXP = 0x80000u;  // the texture bit
    const uint32_t LITE = 0x1000u;   // the light bit

    // Bind the ported implementations into the train_seams.h slots (the
    // test calls the seams, exactly as the L4 layer does).
    BindPdbOnTexture(&pdbOnTextureReal);
    BindPdbOffTexture(&pdbOffTextureReal);
    BindPdbOnLight(&pdbOnLightReal);
    BindPdbOffLight(&pdbOffLightReal);

    // ── PdbOnTexture: the texture bit is SET on the per-mesh words ─────────
    pdbOnTexture(u32(dat));
    for (uint32_t* m : {model1, model2, model3}) {
        eqw(m[37], TEXP, "tex on node1 target+1");
        eqw(m[41], TEXP, "tex on node1 target+5");
        eqw(m[21], TEXP, "tex on node2 target+1");
        eqw(m[25], TEXP, "tex on node2 target+5");
        eqw(m[13], 0, "tex on: the k=0 target untouched");
        eqw(m[17], 0, "tex on: the k=0 target untouched (2)");
        eqw(m[36], 0, "tex on: the target word itself untouched");
    }
    // The TDB region is not walked (the model is past the +0x50 gate).
    eqw(tdb1->pairs[0].ptr, u32(model1), "indirection: the TDB pair intact");
    eqw(tdb1->pairs[0].size, 0, "indirection: the TDB size intact");

    // ── PdbOffTexture: the texture bit is CLEARED ───────────────────────────
    pdbOffTexture(u32(dat));
    for (uint32_t* m : {model1, model2, model3}) {
        eqw(m[37], 0, "tex off node1 target+1");
        eqw(m[41], 0, "tex off node1 target+5");
        eqw(m[21], 0, "tex off node2 target+1");
        eqw(m[25], 0, "tex off node2 target+5");
    }

    // ── PdbOnLight: the light bit is CLEARED on the node flag word ─────────
    for (uint32_t* m : {model1, model2, model3}) {
        m[9] = LITE | 0x5;   // bit 12 set + k = 5
        m[17] = LITE;        // bit 12 set
    }
    pdbOnLight(u32(dat));
    for (uint32_t* m : {model1, model2, model3}) {
        eqw(m[9], 0x5, "light on: bit 12 cleared, k kept");
        eqw(m[17], 0x0, "light on: bit 12 cleared (node2)");
    }

    // ── PdbOffLight: the light bit is SET on the node flag word ────────────
    for (uint32_t* m : {model1, model2, model3}) {
        m[9] = 0x5;
        m[17] = 0x0;
    }
    pdbOffLight(u32(dat));
    for (uint32_t* m : {model1, model2, model3}) {
        eqw(m[9], LITE | 0x5, "light off: bit 12 set, k kept");
        eqw(m[17], LITE, "light off: bit 12 set (node2)");
    }

    // ── The k = 0 target path (model4 via datB) ────────────────────────────
    pdbOnTexture(u32(datB));
    eqw(model4[13], TEXP, "k=0: node1 target+1");
    eqw(model4[17], TEXP, "k=0: node1 target+5");
    eqw(model4[21], TEXP, "k=0: node2 target+1");
    eqw(model4[25], TEXP, "k=0: node2 target+5");
    eqw(model4[37], 0, "k=0: the k=5 target untouched");
    eqw(model4[41], 0, "k=0: the k=5 target untouched (2)");

    // ── The size-word gate: a dead tag (size == 0) is skipped ──────────────
    auto* datC = reinterpret_cast<Dat4*>(region + 0x080);
    datHdr(datC);
    datC->pairs[0] = {0, 0};
    datC->pairs[1] = {u32(tdb1), 16};
    datC->pairs[2] = {u32(tdb2), 16};
    datC->pairs[3] = {0, 0};  // tag 3 dead -> model3 skipped
    std::memset(model1, 0, 64 * sizeof(uint32_t));
    std::memset(model2, 0, 64 * sizeof(uint32_t));
    std::memset(model3, 0, 64 * sizeof(uint32_t));
    model1[8] = 1; model1[9] = 0x5; model1[14] = u32(model1 + 16);
    model2[8] = 1; model2[9] = 0x5; model2[14] = u32(model2 + 16);
    model3[8] = 1; model3[9] = 0x5; model3[14] = u32(model3 + 16);
    pdbOnTexture(u32(datC));
    eqw(model1[37], TEXP, "gate: live tag walked");
    eqw(model2[37], TEXP, "gate: live tag walked (2)");
    eqw(model3[37], 0, "gate: dead tag (size 0) skipped");

    lowfx::lowFree(region, REGION);

    if (g_fails == 0)
        std::printf("ALL OK (pdb_onoff_tex_light: %d checks)\n", g_checks);
    return g_fails == 0 ? 0 : 1;
}
