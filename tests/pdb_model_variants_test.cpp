// pdb_model_variants_test.cpp — Lock test for the byte-exact Pdb MODEL-INDEXING
// variants (src/graphics/pdb_model_variants.h): the port of the original's
// PdbRendModel0Flare (0x2029e8) / PdbRendModelFlare (0x202b6c) /
// PdbRendModel0Flicker (0x202da0) / PdbRendModel0Win (0x202ed4) /
// PdbRendModelWin (0x202f4c) / PdbRendModel0FlareWin (0x203054) /
// PdbRendSTOffset (0x204a30) / PdbRendModelSTOffset (0x204c60).
//
// The renderer is a CPU-side walk of the DAT model/pass tables. The DAT
// (ptr,size) pairs carry 32-bit pointers that the emitter dereferences, so the
// test data is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) to round-trip through
// uint32_t on a 64-bit host (same convention as gfx_tdb_render_test).
//
// What the test locks against the ARM disassembly:
//   * The LIVE emitters (pdbRendModel0Win / pdbRendSTOffset /
//     pdbRendModelSTOffset) emit the exact DB2 commands (win, pass, variant,
//     header offset, uv0/uv1) into the shared db2CommandList sink, and the
//     "Win"-axis variants drive the WinAddVuCode seam with the exact (win, code).
//   * The Flicker variant's LIVE VFP prelude drives WinSetDBBaseColorF with the
//     exact modulated float (FlareAlpha folded at 127/128, scaled by
//     _BaseColor._12_4_ * 0.0078125).
//   * The DEAD-body (Flare-gated) variants emit NOTHING (WinGetCommonPacket is
//     `return 0` in this ARM port, so the packet-gated emission is unreachable)
//     — verified by an empty db2CommandList after the call.

#include "../src/graphics/pdb_model_variants.h"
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
    va_end(ap);
    ++g_fails;
}

// A DAT container: 8-byte header ("dAT\0"+count) + (ptr,size) pairs in the
// original's 8-byte layout (uint32_t ptr + uint32_t size).
struct DatContainer {
    uint8_t header[8];
    Db2Pair pairs[8];
};
#if defined(__x86_64__) || defined(__aarch64__)
static_assert(sizeof(DatContainer::header) == 8, "DAT header is 8 bytes");
#endif

// The 32-bit pointer value of p; aborts when the address does not fit 32 bits (the fixtures are
// lowAlloc() memory, tests/low4gb_fixture.h).
using lowfx::u32;

static void putU16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

static void initDat(DatContainer* t) {
    std::memset(t, 0, sizeof(*t));
    t->header[0] = 'd'; t->header[1] = 'A'; t->header[2] = 'T'; t->header[3] = 0;
}

int main() {
    const size_t REGION = 0x40000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host

    // ── Fixtures ──────────────────────────────────────────────────────────
    // Model raw data: rawBase(model, pass) = 4 models x 4 passes x 0x1000.
    std::memset(region, 0xAB, 0x20000);
    auto rawBase = [&](int model, int pass) -> uint8_t* {
        return region + (model * 4 + pass) * 0x1000;
    };
    // Model 0 header bytes (drive the header-size): pass1 even/b1=1, pass2
    // odd/b1=2, pass3 even/b1=5.
    rawBase(0, 1)[0] = 0x02; rawBase(0, 1)[1] = 0x01;  // -> 0x90
    rawBase(0, 2)[0] = 0x03; rawBase(0, 2)[1] = 0x02;  // -> 0x10
    rawBase(0, 3)[0] = 0x00; rawBase(0, 3)[1] = 0x05;  // -> 0xa0
    // Model 1 (distinct): pass1 even/b1=4, pass2 odd/b1=6, pass3 even/b1=8.
    rawBase(1, 1)[0] = 0x04; rawBase(1, 1)[1] = 0x04;  // -> (24+17)&0xff0+0x80 = 0xa0
    rawBase(1, 2)[0] = 0x05; rawBase(1, 2)[1] = 0x06;  // -> (36+17)&0xff0 = 0x30
    rawBase(1, 3)[0] = 0x06; rawBase(1, 3)[1] = 0x08;  // -> (48+17)&0xff0+0x80 = 0xc0

    auto buildPassTable = [&](DatContainer* t, int model, uint32_t size) {
        initDat(t);
        t->pairs[0] = {0, 0};
        for (int pass = 1; pass <= 3; ++pass)
            t->pairs[pass] = {u32(rawBase(model, pass)), size};
    };
    DatContainer* passTable0 = reinterpret_cast<DatContainer*>(region + 0x20000);
    DatContainer* passTable1 = reinterpret_cast<DatContainer*>(region + 0x20100);
    DatContainer* passTable2 = reinterpret_cast<DatContainer*>(region + 0x20200);
    buildPassTable(passTable0, 0, 0x40);
    buildPassTable(passTable1, 1, 0x40);
    buildPassTable(passTable2, 2, 0);  // size 0 -> cull (no emit)

    DatContainer* modelTable = reinterpret_cast<DatContainer*>(region + 0x20300);
    initDat(modelTable);
    modelTable->pairs[0] = {u32(passTable0), 0x100};
    modelTable->pairs[1] = {u32(passTable1), 0x100};
    modelTable->pairs[2] = {u32(passTable2), 0x100};

    // A window group with known sub-window tokens (indices up to 0xc = 12).
    static uint32_t winArray[16];
    for (int i = 0; i < 16; ++i) winArray[i] = 0x1000 + i;
    WinGroup wg{winArray};

    // A known matrix (distinct values to verify the by-value copy).
    ALMatrix m{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) m.m[r][c] = 100.0f * r + c + 0.5f;

    // A direct window token (the "Win"-axis variants take H_WIN* directly).
    const uint32_t directWin = 0x0ABCDEF0u;

    // ── STOffset fixtures (PdbRendSTOffset / PdbRendModelSTOffset) ────────
    // Three TDB heads (one per dat sub-entry), each with 1 texture entry.
    //   tdbA: count=1, texIdx=0 (txm0), uv (0x1122,0x3344), b0 even -> model@0x90
    //   tdbB: count=1, texIdx=1 (txm1), uv (0x5566,0x7788), b0 even -> model@0x90
    //   tdbC: count=1, texIdx=0 (txm0), uv (0x99aa,0xbbcc), b0 even -> model@0x90
    //   (tdbC re-references txm0 -> per-frame TXM dedup skips its packet.)
    auto writeTdb = [&](uint8_t* tdb, uint16_t texIdx, uint16_t uvOx,
                        uint16_t uvOy) {
        std::memset(tdb, 0, 0x100);
        tdb[0] = 0x02;  // b0 even -> +0x80 in the model offset
        tdb[1] = 0x01;  // count = 1 texture entry
        putU16(tdb + 2, texIdx);
        putU16(tdb + 4, uvOx);
        putU16(tdb + 6, uvOy);
    };
    uint8_t* tdbA = region + 0x30000;
    uint8_t* tdbB = region + 0x31000;
    uint8_t* tdbC = region + 0x32000;
    writeTdb(tdbA, 0, 0x1122, 0x3344);
    writeTdb(tdbB, 1, 0x5566, 0x7788);
    writeTdb(tdbC, 0, 0x99aa, 0xbbcc);

    // The `dat` DAT: sub-entries pairs[1..3] -> tdbA/B/C (all non-empty).
    DatContainer* dat = reinterpret_cast<DatContainer*>(region + 0x33000);
    initDat(dat);
    dat->pairs[1] = {u32(tdbA), 0x100};
    dat->pairs[2] = {u32(tdbB), 0x100};
    dat->pairs[3] = {u32(tdbC), 0x100};

    // The `texDir` DAT: pairs[0..2] -> txm0/txm1/txm2 (the (ptr,size) pairs;
    // the size field is the per-frame cache slot, starts 0).
    DatContainer* texDir = reinterpret_cast<DatContainer*>(region + 0x33100);
    initDat(texDir);
    uint8_t* txm0 = region + 0x34000;
    uint8_t* txm1 = region + 0x34100;
    uint8_t* txm2 = region + 0x34200;
    for (int i = 0; i < 3; ++i) {
        uint8_t* txm = region + 0x34000 + i * 0x100;
        std::memset(txm, 0xAB, 0x100);
        txm[9] = 0;  // stamp 0
    }
    txm0[0] = 0x4c; txm0[1] = 0xff;  // format0 valid (bit 6)
    txm1[0] = 0x4c; txm1[1] = 0xff;
    txm2[0] = 0x4c; txm2[1] = 0xff;
    texDir->pairs[0] = {u32(txm0), 0};
    texDir->pairs[1] = {u32(txm1), 0};
    texDir->pairs[2] = {u32(txm2), 0};

    // The `datHead` model table: pairs[0] -> dat (so pdbRendModelSTOffset with
    // modelIdx=0 resolves modelPtr = dat).
    DatContainer* datHead = reinterpret_cast<DatContainer*>(region + 0x35000);
    initDat(datHead);
    datHead->pairs[0] = {u32(dat), 0x100};

    // The per-frame counters the TXM stamp/dedup walk reads.
    BindSystemTime(1);  // stamp parity = 1
    BindSysCount(7);    // cache-slot stamp

    auto resetStamps = [&]() {
        txm0[9] = 0; txm1[9] = 0; txm2[9] = 0;
        texDir->pairs[0].size = 0; texDir->pairs[1].size = 0;
        texDir->pairs[2].size = 0;
    };

    // ── Case 1: pdbRendModel0Win (flag = 0) — LIVE base emitter. ──────────
    // WinAddVuCode(win, 3); TdbRendModel0 (DB2_BASE) passes 1/2/3, model 0.
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModel0Win(directWin, m, 0, modelTable, 0);
    check(vuCodeCallCount() == 1, "1: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 3, "1: vuCode {directWin, 3}");
    check(db2CommandCount() == 3, "1: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expHdr[4] = {0, 0x90, 0x10, 0xa0};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.win == directWin, "1: win (got 0x%x)", c.win);
            check(c.variant == DB2_BASE, "1: variant (got %u)", c.variant);
            check(c.pass == static_cast<uint32_t>(pass), "1: pass (got %u)", c.pass);
            check(c.data == rawBase(0, pass) + expHdr[pass],
                  "1: data ptr (header 0x%x)", expHdr[pass]);
        }
    }

    // ── Case 2: pdbRendModel0Win (flag != 0) — LIVE sis emitter. ──────────
    // WinAddVuCode(win, 0); TdbRendModelSis0 (DB2_SIS) passes 1/2/3, model 1.
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModel0Win(directWin, m, 1, modelTable, 1);
    check(vuCodeCallCount() == 1, "2: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 0, "2: vuCode {directWin, 0}");
    check(db2CommandCount() == 3, "2: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expHdr[4] = {0, 0xa0, 0x30, 0xc0};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.variant == DB2_SIS, "2: variant (got %u)", c.variant);
            check(c.data == rawBase(1, pass) + expHdr[pass],
                  "2: data ptr (header 0x%x)", expHdr[pass]);
        }
    }

    // ── Case 3: pdbRendModel0Win cull (model 2, all passes size 0). ───────
    // The WinAddVuCode still fires (LIVE); the per-pass cull (size==0) in the
    // tdbRendModel0 leaf suppresses all emits.
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModel0Win(directWin, m, 2, modelTable, 0);
    check(vuCodeCallCount() == 1, "3: vuCode still fires (got %zu)", vuCodeCallCount());
    check(db2CommandCount() == 0, "3: 0 commands (cull, got %zu)", db2CommandCount());

    // ── Case 4: pdbRendModel0FlareWin (flag = 0) — LIVE vuCode, DEAD body. ─
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModel0FlareWin(directWin, m, 0, modelTable, 0);
    check(vuCodeCallCount() == 1, "4: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 3, "4: vuCode {directWin, 3}");
    check(db2CommandCount() == 0, "4: 0 commands (dead body, got %zu)", db2CommandCount());

    // ── Case 5: pdbRendModel0FlareWin (flag != 0) — LIVE vuCode, DEAD body. ─
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModel0FlareWin(directWin, m, 0, modelTable, 1);
    check(vuCodeCallCount() == 1, "5: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 0, "5: vuCode {directWin, 0}");
    check(db2CommandCount() == 0, "5: 0 commands (dead body, got %zu)", db2CommandCount());

    // ── Cases 6/7: pdbRendModel0Flare — DEAD body (no observable emit). ───
    // The only live parts are the model-index + window reads (no side effect);
    // the packet-gated emission is unreachable, so nothing is emitted.
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModel0Flare(wg, m, 0, modelTable, 0);  // cull==0 -> window 9
    check(db2CommandCount() == 0, "6: 0 commands (dead body, got %zu)", db2CommandCount());
    check(vuCodeCallCount() == 0, "6: no vuCode (got %zu)", vuCodeCallCount());
    clearDb2Commands();
    pdbRendModel0Flare(wg, m, 0, modelTable, 1);  // cull!=0 -> window 10
    check(db2CommandCount() == 0, "7: 0 commands (dead body, got %zu)", db2CommandCount());

    // ── Cases 8/9: pdbRendModelFlare — DEAD body (no observable emit). ────
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModelFlare(wg, m, 0, modelTable, texDir, 0);  // cull==0
    check(db2CommandCount() == 0, "8: 0 commands (dead body, got %zu)", db2CommandCount());
    clearDb2Commands();
    pdbRendModelFlare(wg, m, 0, modelTable, texDir, 1);  // cull!=0
    check(db2CommandCount() == 0, "9: 0 commands (dead body, got %zu)", db2CommandCount());

    // ── Case 10: pdbRendModel0Flicker — LIVE VFP prelude, DEAD body. ──────
    // FlareAlpha=128 (0x80 > 0x7f -> folded = 0x100 - 0x80 = 128),
    // _BaseColor=1.0 -> r = (1.0 * 0.0078125) * 128 = 1.0.
    clearDBBaseColorCalls();
    clearDb2Commands();
    BindFlareAlpha(128);
    BindBaseColor12_4(1.0f);
    pdbRendModel0Flicker(wg, m, 0, modelTable, 0);
    check(dbBaseColorCallCount() == 1, "10: 1 baseColor call (got %zu)",
          dbBaseColorCallCount());
    if (dbBaseColorCallCount() == 1) {
        const DBBaseColorCall& c = dbBaseColorCallList()[0];
        const float expR = (1.0f * 0.0078125f) * 128.0f;  // = 1.0
        check(c.r == expR && c.g == expR && c.b == expR,
              "10: rgb = 1.0 (got %f)", c.r);
        check(c.a == 128.0f, "10: a = 128.0 (got %f)", c.a);
    }
    check(db2CommandCount() == 0, "10: 0 commands (dead body, got %zu)", db2CommandCount());

    // ── Case 11: pdbRendModel0Flicker fold at 127/128 boundary. ───────────
    // FlareAlpha=200 (> 0x7f -> folded = 0x100 - 200 = 56), _BaseColor=2.0
    // -> r = (2.0 * 0.0078125) * 56 = 0.875.
    clearDBBaseColorCalls();
    BindFlareAlpha(200);
    BindBaseColor12_4(2.0f);
    pdbRendModel0Flicker(wg, m, 0, modelTable, 1);  // cull!=0
    check(dbBaseColorCallCount() == 1, "11: 1 baseColor call (got %zu)",
          dbBaseColorCallCount());
    if (dbBaseColorCallCount() == 1) {
        const DBBaseColorCall& c = dbBaseColorCallList()[0];
        const float expR = (2.0f * 0.0078125f) * 56.0f;  // = 0.875
        check(c.r == expR && c.g == expR && c.b == expR,
              "11: rgb = 0.875 (got %f)", c.r);
        check(c.a == 128.0f, "11: a = 128.0 (got %f)", c.a);
    }
    // And the no-fold path: FlareAlpha=100 (<= 0x7f, no fold) -> r =
    // (2.0 * 0.0078125) * 100 = 0.15625.
    clearDBBaseColorCalls();
    BindFlareAlpha(100);
    pdbRendModel0Flicker(wg, m, 0, modelTable, 0);
    if (dbBaseColorCallCount() == 1) {
        const DBBaseColorCall& c = dbBaseColorCallList()[0];
        const float expR = (2.0f * 0.0078125f) * 100.0f;  // = 0.15625
        check(c.r == expR, "11: no-fold rgb = 0.15625 (got %f)", c.r);
    }

    // ── Case 12: pdbRendSTOffset (cull = 0) — LIVE OfsSTZ emitter. ────────
    // Window 0xb, variant DB2_OFS_STZ, uv0/uv1 passthrough; per sub-entry the
    // TdbTransTexAll walk transmits txm0 (sub0) + txm1 (sub1), sub2 re-refs
    // txm0 -> deduped. 3 DB2 commands, 2 txm packets.
    resetStamps();
    clearDb2Commands();
    clearTxmTrans();
    pdbRendSTOffset(wg, m, dat, texDir, 0.25f, -0.5f, 0);
    check(db2CommandCount() == 3, "12: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint8_t* expModel[3] = {tdbA + 0x90, tdbB + 0x90, tdbC + 0x90};
        for (int e = 0; e < 3; ++e) {
            const Db2Command& c = db2CommandList()[e];
            check(c.win == winArray[0xb], "12: win 0xb (got 0x%x)", c.win);
            check(c.variant == DB2_OFS_STZ, "12: variant (got %u)", c.variant);
            check(c.data == expModel[e], "12: model ptr (got %p)", c.data);
            check(c.uv0 == 0.25f && c.uv1 == -0.5f, "12: uv (got %f,%f)",
                  c.uv0, c.uv1);
        }
    }
    check(txmTransCount() == 2, "12: 2 txm packets (dedup, got %zu)", txmTransCount());
    if (txmTransCount() == 2) {
        const auto& L = txmTransList();
        check(L[0].txm == txm0 && L[0].uvOx == 0x1122 && L[0].uvOy == 0x3344,
              "12: pkt0 {txm0, 0x1122, 0x3344}");
        check(L[1].txm == txm1 && L[1].uvOx == 0x5566 && L[1].uvOy == 0x7788,
              "12: pkt1 {txm1, 0x5566, 0x7788}");
        for (size_t i = 0; i < 2; ++i)
            check(L[i].win == winArray[0], "12: pkt%d texWin = win[0]", (int)i);
    }
    check(txm0[9] == 0x90 && txm1[9] == 0x90, "12: stamps written (got 0x%02x,0x%02x)",
          txm0[9], txm1[9]);
    check(texDir->pairs[0].size == 7 && texDir->pairs[1].size == 7,
          "12: cache slots = 7 (got %u,%u)", texDir->pairs[0].size,
          texDir->pairs[1].size);

    // ── Case 13: pdbRendSTOffset (cull != 0) — LIVE SisOfsSTZ emitter. ────
    // Window 0xc, variant DB2_SIS_OFS_STZ.
    resetStamps();
    clearDb2Commands();
    clearTxmTrans();
    pdbRendSTOffset(wg, m, dat, texDir, 0.25f, -0.5f, 1);
    check(db2CommandCount() == 3, "13: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int e = 0; e < 3; ++e) {
            const Db2Command& c = db2CommandList()[e];
            check(c.win == winArray[0xc], "13: win 0xc (got 0x%x)", c.win);
            check(c.variant == DB2_SIS_OFS_STZ, "13: variant (got %u)", c.variant);
        }
    }
    check(txmTransCount() == 2, "13: 2 txm packets (dedup, got %zu)", txmTransCount());

    // ── Case 14: pdbRendSTOffset sub-entry cull (all sizes 0 -> no emit). ─
    {
        DatContainer* emptyDat = reinterpret_cast<DatContainer*>(region + 0x33200);
        initDat(emptyDat);  // pairs[1..3] all size 0
        resetStamps();
        clearDb2Commands();
        clearTxmTrans();
        pdbRendSTOffset(wg, m, emptyDat, texDir, 0.0f, 0.0f, 0);
        check(db2CommandCount() == 0, "14: 0 commands (all culled, got %zu)",
              db2CommandCount());
        check(txmTransCount() == 0, "14: 0 txm packets (got %zu)", txmTransCount());
    }

    // ── Case 15: pdbRendModelSTOffset (cull = 0) — model-index wrapper. ───
    // Resolves modelPtr = datHead[0].ptr = dat, then delegates to
    // pdbRendSTOffset -> identical emission to Case 12.
    resetStamps();
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModelSTOffset(wg, m, 0, datHead, texDir, 0.25f, -0.5f, 0);
    check(db2CommandCount() == 3, "15: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint8_t* expModel[3] = {tdbA + 0x90, tdbB + 0x90, tdbC + 0x90};
        for (int e = 0; e < 3; ++e) {
            const Db2Command& c = db2CommandList()[e];
            check(c.win == winArray[0xb], "15: win 0xb (got 0x%x)", c.win);
            check(c.variant == DB2_OFS_STZ, "15: variant (got %u)", c.variant);
            check(c.data == expModel[e], "15: model ptr (got %p)", c.data);
            check(c.uv0 == 0.25f && c.uv1 == -0.5f, "15: uv");
        }
    }
    check(txmTransCount() == 2, "15: 2 txm packets (got %zu)", txmTransCount());

    // ── Case 16: pdbRendModelSTOffset (cull != 0) — SisOfsSTZ. ────────────
    resetStamps();
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModelSTOffset(wg, m, 0, datHead, texDir, 0.25f, -0.5f, 1);
    check(db2CommandCount() == 3, "16: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int e = 0; e < 3; ++e) {
            const Db2Command& c = db2CommandList()[e];
            check(c.win == winArray[0xc], "16: win 0xc (got 0x%x)", c.win);
            check(c.variant == DB2_SIS_OFS_STZ, "16: variant (got %u)", c.variant);
        }
    }
    check(txmTransCount() == 2, "16: 2 txm packets (got %zu)", txmTransCount());

    // ── Cases 17/18: pdbRendModelWin (texHead == null) — the 6-arg
    //   model-indexing Win variant (the far-model pass; MapAnim_AfaeModel
    //   0x1ef161 renders with it). flag == 0: WinAddVuCode(win, 3) +
    //   TdbRendModel0 (DB2_BASE); flag != 0: WinAddVuCode(win, 0) +
    //   TdbRendModelSis0 (DB2_SIS), passes 1/2/3, modelTable-indexed.
    //   Model 0 headers: pass1 0x02/0x01 -> 0x90, pass2 0x03/0x02 -> 0x10,
    //   pass3 0x00/0x05 -> 0xa0 (as Case 1).
    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModelWin(directWin, m, 0, modelTable, nullptr, 0);
    check(vuCodeCallCount() == 1, "17: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 3, "17: vuCode {directWin, 3}");
    check(db2CommandCount() == 3, "17: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expHdr[4] = {0, 0x90, 0x10, 0xa0};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.win == directWin, "17: win (got 0x%x)", c.win);
            check(c.variant == DB2_BASE, "17: variant (got %u)", c.variant);
            check(c.pass == static_cast<uint32_t>(pass), "17: pass (got %u)", c.pass);
            check(c.data == rawBase(0, pass) + expHdr[pass],
                  "17: data ptr (header 0x%x)", expHdr[pass]);
        }
    }

    clearDb2Commands();
    clearVuCodeCalls();
    pdbRendModelWin(directWin, m, 1, modelTable, nullptr, 1);
    check(vuCodeCallCount() == 1, "18: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 0, "18: vuCode {directWin, 0}");
    check(db2CommandCount() == 3, "18: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expHdr[4] = {0, 0xa0, 0x30, 0xc0};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.variant == DB2_SIS, "18: variant (got %u)", c.variant);
            check(c.data == rawBase(1, pass) + expHdr[pass],
                  "18: data ptr (header 0x%x)", expHdr[pass]);
        }
    }

    // ── Cases 19/20: pdbRendModelWin (texHead != null) — the textured
    //   branch. datHead[0] -> `dat` (sub-entries -> tdbA/B/C), so the
    //   model pass tables resolve to the TDB heads; flag != 0:
    //   WinAddVuCode(win, 0) + TdbRendModelSis (0x197140, DB2_SIS);
    //   flag == 0: WinAddVuCode(win, 3) + TdbRendModel (0x196f58,
    //   DB2_BASE). Each pass walks TdbTransTexAll (txm0 via tdbA, txm1 via
    //   tdbB, tdbC re-refs txm0 -> deduped) then emits at tdb + 0x90
    //   (0x02 even -> +0x80, count 1 -> (6+0x11)&0xff0 = 0x10).
    resetStamps();
    clearDb2Commands();
    clearVuCodeCalls();
    clearTxmTrans();
    pdbRendModelWin(directWin, m, 0, datHead, texDir, 1);
    check(vuCodeCallCount() == 1, "19: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 0, "19: vuCode {directWin, 0}");
    check(db2CommandCount() == 3, "19: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint8_t* expModel[3] = {tdbA + 0x90, tdbB + 0x90, tdbC + 0x90};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = db2CommandList()[pass - 1];
            check(c.win == directWin, "19: win (got 0x%x)", c.win);
            check(c.variant == DB2_SIS, "19: variant (got %u)", c.variant);
            check(c.pass == static_cast<uint32_t>(pass), "19: pass (got %u)", c.pass);
            check(c.data == expModel[pass - 1], "19: data ptr (got %p)", c.data);
        }
    }
    check(txmTransCount() == 2, "19: 2 txm packets (dedup, got %zu)", txmTransCount());

    resetStamps();
    clearDb2Commands();
    clearVuCodeCalls();
    clearTxmTrans();
    pdbRendModelWin(directWin, m, 0, datHead, texDir, 0);
    check(vuCodeCallCount() == 1, "20: 1 vuCode call (got %zu)", vuCodeCallCount());
    if (vuCodeCallCount() == 1)
        check(vuCodeCallList()[0].win == directWin &&
              vuCodeCallList()[0].code == 3, "20: vuCode {directWin, 3}");
    check(db2CommandCount() == 3, "20: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint8_t* expModel[3] = {tdbA + 0x90, tdbB + 0x90, tdbC + 0x90};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = db2CommandList()[pass - 1];
            check(c.variant == DB2_BASE, "20: variant (got %u)", c.variant);
            check(c.data == expModel[pass - 1], "20: data ptr (got %p)", c.data);
        }
    }
    check(txmTransCount() == 2, "20: 2 txm packets (dedup, got %zu)", txmTransCount());

    lowfx::lowFree(region, REGION);

    if (g_fails) {
        std::printf("pdb_model_variants_test: %d FAILURES\n", g_fails);
        return 1;
    }
    std::printf("pdb_model_variants_test: all pass\n");
    return 0;
}
