// gfx_tdb_variants_a_test.cpp — Lock test for the TdbRendModel* leaf variants
// (part A, src/graphics/tdb_variants_a.h): TdbRendModel (0x196f58),
// TdbRendModel0_Specular (0x196ff0), TdbRendModelSis0_Specular (0x197040),
// TdbRendModelSis0 (0x197098), TdbRendModelSisST (0x1970d8).
//
// Locks, against the ARM disassembly:
//   the shared cull gate (passTable[pass].size == 0 -> no emit, no texture
//     walk) and header size ((raw[1]*6 + 0x11) & 0xff0, +0x80 iff raw[0] even),
//   TdbRendModel's dual DatGetTag + the TdbTransTexAll BEFORE the WinAddDB2
//     (BASE) emit — with the EMIT window as the texture window, including the
//     per-TXM frame decision (stamp mismatch -> transmit regardless of the
//     format bits; stamp match + fresh cache slot -> skip; stamp match + stale
//     cache slot -> format-bit recheck decides),
//   the Specular sinks' float constants (0.1f/10.0f and 0.1f/20.0f/100.0f —
//     the vldr literal-pool values; s0 is passed but unused by the sinks),
//   TdbRendModelSis0 -> the WinAddDB2_Sis twin (DB2_SIS),
//   TdbRendModelSisST -> the WinAddDB2_SisOfsSTZ emit (DB2_SIS_OFS_STZ) with
//     the float args 5/6 passing through as uv0/uv1.
//
// As in gfx_tdb_render_test.cpp, the DAT (ptr,size) pairs carry 32-bit
// pointers, so the test data is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc).

#include "../src/graphics/tdb_variants_a.h"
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
    p[0] = static_cast<uint8_t>(v & 0xff);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xff);
}

static bool matrixEq(const ALMatrix& a, const ALMatrix& b) {
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
            if (a.m[r][c] != b.m[r][c]) return false;
    return true;
}

// Layout inside the region:
//   [0x00000, 0x10000) raw display-list blocks: 4 models x 4 passes x 0x1000
//   0x10000/0x10100/0x10200/0x10300 pass tables (DatContainer each)
//   0x10400 the texture pass table (DatContainer)
//   0x10500..0x105c0 four 0x40 TXM records
static uint8_t* rawBlock(uint8_t* region, int model, int pass) {
    return region + 0x1000 * (model * 4 + pass);
}
static DatContainer* passTableAt(uint8_t* region, int model) {
    return reinterpret_cast<DatContainer*>(region + 0x10000 + 0x100 * model);
}

int main() {
    const size_t REGION = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host
    std::memset(region, 0, REGION);

    // The sub-window tokens (H_WIN* stand-ins).
    uint32_t winArray[16];
    for (int i = 0; i < 16; ++i) winArray[i] = 0x7000u + static_cast<uint32_t>(i) * 0x10u;

    // Two distinct transforms (catch a bad copy in the Db2 records).
    ALMatrix mA{}, mB{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            mA.m[r][c] = 0.5f + (100 * r + c);
            mB.m[r][c] = 1.25f + (100 * r + c);
        }
    }

    // Raw blocks: fill with 0xAB, then the header bytes.
    for (int m = 0; m < 4; ++m)
        for (int p = 0; p < 4; ++p)
            std::memset(rawBlock(region, m, p), 0xAB, 0x1000);

    // Model 0 (passTable0): passes 1..3, headers 0x90 / 0x10 / 0xa0.
    {
        const uint8_t b0[3] = {0x02, 0x03, 0x00};  // even, odd, even
        const uint8_t b1[3] = {0x01, 0x02, 0x05};
        DatContainer* pt = passTableAt(region, 0);
        for (int pass = 1; pass <= 3; ++pass) {
            pt->pairs[pass] = {u32(rawBlock(region, 0, pass)), 0x40};
            uint8_t* raw = rawBlock(region, 0, pass);
            raw[0] = b0[pass - 1];
            raw[1] = b1[pass - 1];
        }
    }
    // Model 1 (passTable1): passes 1..3, headers 0xb0 / 0x40 / 0x280.
    {
        const uint8_t b0[3] = {0x04, 0x05, 0xfe};  // even, odd, even
        const uint8_t b1[3] = {0x07, 0x0a, 0x55};
        DatContainer* pt = passTableAt(region, 1);
        for (int pass = 1; pass <= 3; ++pass) {
            pt->pairs[pass] = {u32(rawBlock(region, 1, pass)), 0x40};
            uint8_t* raw = rawBlock(region, 1, pass);
            raw[0] = b0[pass - 1];
            raw[1] = b1[pass - 1];
        }
    }
    // Model 2 (passTable2): the texture model for TdbRendModel.
    //   p1: raw[0]=0x00 (even), raw[1]=2 -> header (12+0x11)&0xff0 + 0x80 = 0x90
    //       entries: (texIdx 0, uv 0x1122/0x3344), (texIdx 1, uv 0x5566/0x7788)
    //   p2: raw[0]=0x01 (odd), raw[1]=3 -> header 0x20 (no +0x80)
    //       entries: (texIdx 0, uv 0x7777/0x8888), (texIdx 2, uv 0xccdd/0xeeff),
    //                (texIdx 3, uv 0x99aa/0xbbcc)
    //   p3: size 0 (the cull case)
    {
        DatContainer* pt = passTableAt(region, 2);
        pt->pairs[1] = {u32(rawBlock(region, 2, 1)), 0x40};
        pt->pairs[2] = {u32(rawBlock(region, 2, 2)), 0x40};
        uint8_t* p1 = rawBlock(region, 2, 1);
        p1[0] = 0x00;
        p1[1] = 0x02;
        putU16(p1 + 2, 0);    // texIdx 0
        putU16(p1 + 4, 0x1122);
        putU16(p1 + 6, 0x3344);
        putU16(p1 + 8, 1);    // texIdx 1
        putU16(p1 + 10, 0x5566);
        putU16(p1 + 12, 0x7788);
        uint8_t* p2 = rawBlock(region, 2, 2);
        p2[0] = 0x01;
        p2[1] = 0x03;
        putU16(p2 + 2, 0);    // texIdx 0
        putU16(p2 + 4, 0x7777);
        putU16(p2 + 6, 0x8888);
        putU16(p2 + 8, 2);    // texIdx 2
        putU16(p2 + 10, 0xccdd);
        putU16(p2 + 12, 0xeeff);
        putU16(p2 + 14, 3);   // texIdx 3
        putU16(p2 + 16, 0x99aa);
        putU16(p2 + 18, 0xbbcc);
    }
    // Model 3 (passTable3): all passes size 0 (the cull model).

    // TXM records (0x40 each): [0]=format0, [1]=format1, [9]=state_level_count.
    uint8_t* txm0 = region + 0x10500;  // 0x4c: format0 valid (bit 6 set)
    uint8_t* txm1 = region + 0x10540;  // 0x0c: format0 invalid (bit 6 clear)
    uint8_t* txm2 = region + 0x10580;  // 0x4c: format valid
    uint8_t* txm3 = region + 0x105c0;  // 0xff/0xff: the !=0xff guard kills f0/f1
    txm0[0] = 0x4c; txm0[1] = 0xff;
    txm1[0] = 0x0c; txm1[1] = 0xff;
    txm2[0] = 0x4c; txm2[1] = 0xff;
    txm3[0] = 0xff; txm3[1] = 0xff;
    txm2[9] = 0x90;  // pre-stamped to systemTime&3 = 1 (cache slot stays stale)
    txm3[9] = 0x90;  // ditto

    // The texture pass table: size fields are the per-frame cache slots.
    DatContainer* texTable = reinterpret_cast<DatContainer*>(region + 0x10400);
    texTable->pairs[0] = {u32(txm0), 0};
    texTable->pairs[1] = {u32(txm1), 0};
    texTable->pairs[2] = {u32(txm2), 0};
    texTable->pairs[3] = {u32(txm3), 0};

    // systemTime = 1 (stamp 1), sysCount = 7 (the cache-slot token).
    BindSystemTime(1);
    BindSysCount(7);

    // ── TdbRendModel (0x196f58) ────────────────────────────────────────────
    clearDb2Commands();
    clearTxmTrans();

    tdbRendModel(winArray[3], mA, 1, passTableAt(region, 2), texTable);
    check(db2CommandCount() == 1, "1a: 1 command (got %zu)", db2CommandCount());
    if (db2CommandCount() == 1) {
        const Db2Command& c = db2CommandList()[0];
        check(c.win == winArray[3], "1a: win = the emit window");
        check(c.pass == 1, "1a: pass = 1");
        check(c.variant == DB2_BASE, "1a: variant = WinAddDB2 (BASE)");
        check(c.data == rawBlock(region, 2, 1) + 0x90,
              "1b: data = raw + 0x90 ((2*6+0x11)&0xff0 + 0x80), got +%04x",
              c.data - rawBlock(region, 2, 1));
        check(matrixEq(c.matrix, mA), "1a: matrix copied");
    }
    // pass 1 walk: txm0 + txm1 stamps are 0 != 1 -> BOTH transmit, the
    // format bits do not gate a stamp mismatch (txm1's 0x0c still goes).
    check(txmTransCount() == 2, "1c: 2 texture packets (got %zu)", txmTransCount());
    if (txmTransCount() == 2) {
        const TxmTransPacket& p0 = txmTransList()[0];
        check(p0.win == winArray[3], "1c: pkt win = the emit window");
        check(p0.txm == txm0, "1c: pkt0 txm = txm0");
        check(p0.uvOx == 0x1122 && p0.uvOy == 0x3344, "1c: pkt0 uv = 0x1122/0x3344");
        check(p0.flag == 0, "1c: pkt0 flag = 0");
        const TxmTransPacket& p1 = txmTransList()[1];
        check(p1.txm == txm1, "1c: pkt1 txm = txm1 (stamp-mismatch, format ignored)");
        check(p1.uvOx == 0x5566 && p1.uvOy == 0x7788, "1c: pkt1 uv = 0x5566/0x7788");
    }
    check(txm0[9] == 0x90, "1d: txm0 stamped (1<<4)|0x80, got %02x", txm0[9]);
    check(txm1[9] == 0x90, "1d: txm1 stamped, got %02x", txm1[9]);
    check(texTable->pairs[0].size == 7 && texTable->pairs[1].size == 7,
          "1d: cache slots set to sysCount");

    tdbRendModel(winArray[3], mA, 2, passTableAt(region, 2), texTable);
    check(db2CommandCount() == 2, "1e: 2 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 2) {
        const Db2Command& c = db2CommandList()[1];
        check(c.pass == 2, "1e: pass = 2");
        check(c.variant == DB2_BASE, "1e: variant = BASE");
        check(c.data == rawBlock(region, 2, 2) + 0x20,
              "1e: data = raw + 0x20 (odd raw[0] -> no +0x80), got +%04x",
              c.data - rawBlock(region, 2, 2));
    }
    // pass 2 walk: entry 0 (txm0): stamp 1 == 1 + fresh slot 7 -> skip.
    // entry 1 (txm2): stamp 1 == 1 + STALE slot 0 + format valid -> transmit.
    // entry 2 (txm3): stamp 1 == 1 + stale slot 0 + format 0xff-guarded -> skip.
    check(txmTransCount() == 3, "1f: 3 packets total (dedup + recheck), got %zu",
          txmTransCount());
    if (txmTransCount() == 3) {
        const TxmTransPacket& p2 = txmTransList()[2];
        check(p2.txm == txm2, "1f: pkt2 txm = txm2 (stale slot, format valid)");
        check(p2.uvOx == 0xccdd && p2.uvOy == 0xeeff, "1f: pkt2 uv = 0xccdd/0xeeff");
    }
    check(texTable->pairs[2].size == 7, "1f: txm2 cache slot refreshed to sysCount");
    check(texTable->pairs[3].size == 0, "1f: txm3 (format invalid) slot untouched");

    tdbRendModel(winArray[5], mA, 3, passTableAt(region, 2), texTable);
    check(db2CommandCount() == 2, "1g: cull (pass size 0) emits nothing");
    check(txmTransCount() == 3, "1h: cull skips the texture walk");

    tdbRendModel(winArray[5], mA, 1, passTableAt(region, 3), texTable);
    check(db2CommandCount() == 2, "1i: cull model emits nothing");
    check(txmTransCount() == 3, "1i: cull model walks nothing");

    // ── TdbRendModel0_Specular (0x196ff0) ──────────────────────────────────
    clearDb2SpecCommands();
    for (int pass = 1; pass <= 3; ++pass)
        tdbRendModel0_Specular(winArray[7], mB, pass, passTableAt(region, 0));
    check(db2SpecCommandCount() == 3, "2a: 3 spec commands (got %zu)",
          db2SpecCommandCount());
    {
        const uint32_t hdrs[3] = {0x90, 0x10, 0xa0};
        for (int i = 0; i < 3 && db2SpecCommandCount() == 3; ++i) {
            const Db2SpecCommand& c = db2SpecCommandList()[i];
            check(c.win == winArray[7], "2a: win (pass %d)", i + 1);
            check(c.pass == static_cast<uint32_t>(i + 1), "2a: pass %d", i + 1);
            check(c.variant == DB2_SPECULAR, "2a: variant = WinAddDB2_Specular");
            check(c.data == rawBlock(region, 0, i + 1) + hdrs[i],
                  "2b: data = raw + %03x (pass %d), got +%04x", hdrs[i], i + 1,
                  c.data - rawBlock(region, 0, i + 1));
            check(c.f0 == 0.1f && c.f1 == 10.0f && c.f2 == 0.0f,
                  "2c: floats = 0.1f/10.0f/- (the vldr pool constants)");
            check(matrixEq(c.matrix, mB), "2a: matrix copied (pass %d)", i + 1);
        }
    }
    tdbRendModel0_Specular(winArray[7], mB, 1, passTableAt(region, 3));
    check(db2SpecCommandCount() == 3, "2d: cull emits nothing");

    // ── TdbRendModelSis0_Specular (0x197040) ───────────────────────────────
    clearDb2SpecCommands();
    for (int pass = 1; pass <= 3; ++pass)
        tdbRendModelSis0_Specular(winArray[9], mB, pass, passTableAt(region, 1));
    check(db2SpecCommandCount() == 3, "3a: 3 sis-spec commands (got %zu)",
          db2SpecCommandCount());
    {
        const uint32_t hdrs[3] = {0xb0, 0x40, 0x280};
        for (int i = 0; i < 3 && db2SpecCommandCount() == 3; ++i) {
            const Db2SpecCommand& c = db2SpecCommandList()[i];
            check(c.win == winArray[9], "3a: win (pass %d)", i + 1);
            check(c.pass == static_cast<uint32_t>(i + 1), "3a: pass %d", i + 1);
            check(c.variant == DB2_SIS_SPECULAR,
                  "3a: variant = WinAddDB2_SisSpecular");
            check(c.data == rawBlock(region, 1, i + 1) + hdrs[i],
                  "3b: data = raw + %03x (pass %d), got +%04x", hdrs[i], i + 1,
                  c.data - rawBlock(region, 1, i + 1));
            check(c.f0 == 0.1f && c.f1 == 20.0f && c.f2 == 100.0f,
                  "3c: floats = 0.1f/20.0f/100.0f (the vldr pool constants)");
            check(matrixEq(c.matrix, mB), "3a: matrix copied (pass %d)", i + 1);
        }
    }
    tdbRendModelSis0_Specular(winArray[9], mB, 1, passTableAt(region, 3));
    check(db2SpecCommandCount() == 3, "3d: cull emits nothing");

    // ── TdbRendModelSis0 (0x197098) ────────────────────────────────────────
    clearDb2Commands();
    for (int pass = 1; pass <= 3; ++pass)
        tdbRendModelSis0(winArray[11], mB, pass, passTableAt(region, 0));
    check(db2CommandCount() == 3, "4a: 3 sis commands (got %zu)", db2CommandCount());
    {
        const uint32_t hdrs[3] = {0x90, 0x10, 0xa0};
        for (int i = 0; i < 3 && db2CommandCount() == 3; ++i) {
            const Db2Command& c = db2CommandList()[i];
            check(c.win == winArray[11], "4a: win (pass %d)", i + 1);
            check(c.pass == static_cast<uint32_t>(i + 1), "4a: pass %d", i + 1);
            check(c.variant == DB2_SIS, "4a: variant = WinAddDB2_Sis");
            check(c.data == rawBlock(region, 0, i + 1) + hdrs[i],
                  "4b: data = raw + %03x (pass %d), got +%04x", hdrs[i], i + 1,
                  c.data - rawBlock(region, 0, i + 1));
            check(matrixEq(c.matrix, mB), "4a: matrix copied (pass %d)", i + 1);
        }
    }
    tdbRendModelSis0(winArray[11], mB, 1, passTableAt(region, 3));
    check(db2CommandCount() == 3, "4c: cull emits nothing");

    // ── TdbRendModelSisST (0x1970d8) ───────────────────────────────────────
    clearDb2Commands();
    for (int pass = 1; pass <= 3; ++pass)
        tdbRendModelSisST(winArray[13], mB, pass, passTableAt(region, 1), 1.5f, -2.25f);
    check(db2CommandCount() == 3, "5a: 3 sis-st commands (got %zu)", db2CommandCount());
    {
        const uint32_t hdrs[3] = {0xb0, 0x40, 0x280};
        for (int i = 0; i < 3 && db2CommandCount() == 3; ++i) {
            const Db2Command& c = db2CommandList()[i];
            check(c.win == winArray[13], "5a: win (pass %d)", i + 1);
            check(c.pass == static_cast<uint32_t>(i + 1), "5a: pass %d", i + 1);
            check(c.variant == DB2_SIS_OFS_STZ,
                  "5a: variant = WinAddDB2_SisOfsSTZ");
            check(c.data == rawBlock(region, 1, i + 1) + hdrs[i],
                  "5b: data = raw + %03x (pass %d), got +%04x", hdrs[i], i + 1,
                  c.data - rawBlock(region, 1, i + 1));
            check(c.uv0 == 1.5f && c.uv1 == -2.25f,
                  "5c: uv0/uv1 pass through (the float args 5/6)");
            check(matrixEq(c.matrix, mB), "5a: matrix copied (pass %d)", i + 1);
        }
    }
    tdbRendModelSisST(winArray[13], mB, 1, passTableAt(region, 3), 0.25f, 0.5f);
    check(db2CommandCount() == 3, "5d: cull emits nothing");

    lowfx::lowFree(region, REGION);

    if (g_fails) {
        std::printf("tdb_variants_a_test: %d FAILURES\n", g_fails);
        return 1;
    }
    std::printf("tdb_variants_a_test: all pass\n");
    return 0;
}
