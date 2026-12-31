// tdb_variants_b_test.cpp — Tests for the byte-exact textured TdbRendModel*
// B-family variants (src/graphics/tdb_variants_b.h): the ports of the
// original's four functions:
//   TdbRendModelSis     (0x197140)  5 args, win-based,  WinAddDB2_Sis
//   TdbRendModelNorOffT (0x1971f4)  6 args, texWin-based, WinAddDB2_NorOff
//   TdbRendModelSisTT   (0x1972ac)  6 args, texWin-based, WinAddDB2_Sis
//   TdbRendModelTexOfs  (0x197308)  6 args, win-based,  WinAddDB2 (base)
//
// All four delegate to the already-ported, disassembly-verified tdbRendModelT
// core (tdb_render.h). These tests lock, per function, the two observable
// decisions the core parameterizes:
//   (1) the TdbTransTexAll (0x196e68) window selection — which token (the emit
//       `win` vs the separate `texWin`) is passed to the texture walk. Locked
//       via the TxmTransPacket.seam .win (the ported tdbTransTexAll records the
//       win it is called with).
//   (2) the WinAddDB2* emit — the Db2Command {win, matrix, data, pass, variant}
//       on the shared queue. Locked via the Db2Command fields.
//
// Also locked: the size==0 cull gate (no emit AND no texture walk — the cull
// precedes TdbTransTexAll in the disassembly) and the TdbRendModelTexOfs dead
// 6th argument (`ofs`, sp+0x1c, never read).
//
// The DAT (ptr,size) pairs carry 32-bit pointers that the emitter dereferences,
// so the test data is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) to round-trip
// through uint32_t on a 64-bit host. (Same fixture approach as
// gfx_tdb_render_test.cpp.)

#include "../src/graphics/tdb_variants_b.h"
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

int main() {
    const size_t REGION = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host

    // ── Fixtures ────────────────────────────────────────────────────────────
    // Window tokens (distinct so win vs texWin selection is observable).
    static uint32_t winArray[16];
    for (int i = 0; i < 16; ++i) winArray[i] = 0x100 + i;
    // (The four B-family variants take resolved window tokens (uint32_t win /
    // texWin) directly, not a H_WINGROUP, so no WinGroup fixture is needed.)

    // A known matrix (distinct values to verify the by-value copy).
    ALMatrix m{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) m.m[r][c] = 100.0f * r + c + 0.5f;

    // One raw TDB block: b0=0x02 (even -> +0x80), b1=1 (one texture entry).
    // header = (1*6 + 0x11) & 0xff0 + 0x80 = 0x10 + 0x80 = 0x90.
    uint8_t* raw = region + 0x00000;
    std::memset(raw, 0xAB, 0x1000);
    raw[0] = 0x02;  // even -> +0x80
    raw[1] = 0x01;  // count = 1 texture entry
    // Texture entry 0: +2/+3 texIdx, +4/+5 uvOx, +6/+7 uvOy (ushort LE).
    auto writeU16LE = [&](uint8_t* p, uint16_t v) {
        p[0] = static_cast<uint8_t>(v);
        p[1] = static_cast<uint8_t>(v >> 8);
    };
    writeU16LE(raw + 2, 0x0000);  // texIdx = 0 -> txm0
    writeU16LE(raw + 4, 0x1122);  // uvOx
    writeU16LE(raw + 6, 0x3344);  // uvOy

    // The model DAT pass table (the `modelPtr` argument): pass 1 live (size
    // 0x40, ptr -> raw), pass 2 the cull case (size 0).
    DatContainer* passTable = reinterpret_cast<DatContainer*>(region + 0x10000);
    std::memset(passTable, 0, sizeof(*passTable));
    passTable->header[0] = 'd'; passTable->header[1] = 'A';
    passTable->header[2] = 'T'; passTable->header[3] = 0;
    passTable->pairs[0] = {0, 0};
    passTable->pairs[1] = {u32(raw), 0x40};  // live
    passTable->pairs[2] = {0, 0};            // cull (size 0)

    // The texture DAT pass table (the `texHead` argument): entry 0 -> txm0.
    uint8_t* txm0 = region + 0x10800;
    std::memset(txm0, 0xAB, 0x40);
    txm0[0] = 0x4c;  // format0 valid (bit 6)
    txm0[1] = 0xff;
    txm0[9] = 0;     // stamp 0
    DatContainer* texTable = reinterpret_cast<DatContainer*>(region + 0x10100);
    std::memset(texTable, 0, sizeof(*texTable));
    texTable->header[0] = 'd'; texTable->header[1] = 'A';
    texTable->header[2] = 'T'; texTable->header[3] = 0;
    texTable->pairs[0] = {u32(txm0), 0};  // size = the per-frame cache slot
    texTable->pairs[1] = {0, 0};

    // Force a transmit each case: reset the stamp to 0 and the cache slot to
    // 0, and call with systemTime = 1 so (systemTime & 3 = 1) != stamp (0).
    auto resetTex = [&]() {
        txm0[9] = 0;
        texTable->pairs[0].size = 0;
    };
    const int kSysTime = 1;
    const int kSysCount = 5;

    auto matrixOk = [](const Db2Command& c, const ALMatrix& ref) {
        for (int r = 0; r < 3; ++r)
            for (int cc = 0; cc < 4; ++cc)
                if (c.matrix.m[r][cc] != ref.m[r][cc]) return false;
        return true;
    };

    // ── Case 1: TdbRendModelSis (0x197140) — win-based, WinAddDB2_Sis. ──────
    // TdbTransTexAll receives `win` (the emit window); emit is DB2_SIS on win.
    {
        resetTex();
        clearDb2Commands();
        clearTxmTrans();
        tdbRendModelSis(winArray[1], m, 1, passTable, texTable, kSysTime,
                        kSysCount);
        check(db2CommandCount() == 1, "Sis: 1 command (got %zu)",
              db2CommandCount());
        if (db2CommandCount() == 1) {
            const Db2Command& c = db2CommandList()[0];
            check(c.win == winArray[1], "Sis: emit win[1] (got 0x%x)", c.win);
            check(c.variant == DB2_SIS, "Sis: variant DB2_SIS (got %u)",
                  c.variant);
            check(c.data == raw + 0x90, "Sis: data ptr (header 0x90)");
            check(c.pass == 1, "Sis: pass (got %u)", c.pass);
            check(matrixOk(c, m), "Sis: matrix by-value copy");
        }
        check(txmTransCount() == 1, "Sis: 1 texture packet (got %zu)",
              txmTransCount());
        if (txmTransCount() == 1) {
            const TxmTransPacket& p = txmTransList()[0];
            check(p.win == winArray[1], "Sis: TdbTransTexAll win[1] (got 0x%x)",
                  p.win);
            check(p.txm == txm0, "Sis: pkt txm0");
            check(p.uvOx == 0x1122 && p.uvOy == 0x3344,
                  "Sis: pkt uv (got %x,%x)", p.uvOx, p.uvOy);
        }
        check(texTable->pairs[0].size == kSysCount,
              "Sis: cache slot stamped (got %u)", texTable->pairs[0].size);
    }

    // ── Case 2: TdbRendModelNorOffT (0x1971f4) — texWin-based, ──────────────
    // WinAddDB2_NorOff. TdbTransTexAll receives the separate `texWin`; emit is
    // DB2_NOR_OFF on `win`.
    {
        resetTex();
        clearDb2Commands();
        clearTxmTrans();
        tdbRendModelNorOffT(winArray[2], winArray[0], m, 1, passTable,
                            texTable, kSysTime, kSysCount);
        check(db2CommandCount() == 1, "NorOffT: 1 command (got %zu)",
              db2CommandCount());
        if (db2CommandCount() == 1) {
            const Db2Command& c = db2CommandList()[0];
            check(c.win == winArray[2], "NorOffT: emit win[2] (got 0x%x)",
                  c.win);
            check(c.variant == DB2_NOR_OFF, "NorOffT: variant DB2_NOR_OFF "
                  "(got %u)", c.variant);
            check(c.data == raw + 0x90, "NorOffT: data ptr (header 0x90)");
            check(c.pass == 1, "NorOffT: pass (got %u)", c.pass);
            check(matrixOk(c, m), "NorOffT: matrix by-value copy");
        }
        check(txmTransCount() == 1, "NorOffT: 1 texture packet (got %zu)",
              txmTransCount());
        if (txmTransCount() == 1) {
            // texWin-based: the texture walk targets win[0], NOT the emit
            // window win[2].
            const TxmTransPacket& p = txmTransList()[0];
            check(p.win == winArray[0],
                  "NorOffT: TdbTransTexAll texWin[0] (got 0x%x)", p.win);
            check(p.txm == txm0, "NorOffT: pkt txm0");
        }
    }

    // ── Case 3: TdbRendModelSisTT (0x1972ac) — texWin-based, ────────────────
    // WinAddDB2_Sis (byte-identical to TdbRendModelSisT 0x197250). TdbTransTex
    // All receives the separate `texWin`; emit is DB2_SIS on `win`.
    {
        resetTex();
        clearDb2Commands();
        clearTxmTrans();
        tdbRendModelSisTT(winArray[2], winArray[3], m, 1, passTable, texTable,
                          kSysTime, kSysCount);
        check(db2CommandCount() == 1, "SisTT: 1 command (got %zu)",
              db2CommandCount());
        if (db2CommandCount() == 1) {
            const Db2Command& c = db2CommandList()[0];
            check(c.win == winArray[2], "SisTT: emit win[2] (got 0x%x)", c.win);
            check(c.variant == DB2_SIS, "SisTT: variant DB2_SIS (got %u)",
                  c.variant);
            check(c.data == raw + 0x90, "SisTT: data ptr (header 0x90)");
            check(c.pass == 1, "SisTT: pass (got %u)", c.pass);
        }
        check(txmTransCount() == 1, "SisTT: 1 texture packet (got %zu)",
              txmTransCount());
        if (txmTransCount() == 1) {
            // texWin-based: the texture walk targets win[3], NOT the emit
            // window win[2].
            const TxmTransPacket& p = txmTransList()[0];
            check(p.win == winArray[3],
                  "SisTT: TdbTransTexAll texWin[3] (got 0x%x)", p.win);
            check(p.txm == txm0, "SisTT: pkt txm0");
        }
    }

    // ── Case 4: TdbRendModelTexOfs (0x197308) — win-based, WinAddDB2 base. ──
    // TdbTransTexAll receives `win`; emit is DB2_BASE on win. The 6th argument
    // (`ofs`) is dead — passing distinct values must not change the output.
    {
        resetTex();
        clearDb2Commands();
        clearTxmTrans();
        tdbRendModelTexOfs(winArray[4], m, 1, passTable, texTable, 0x1234,
                           kSysTime, kSysCount);
        check(db2CommandCount() == 1, "TexOfs: 1 command (got %zu)",
              db2CommandCount());
        if (db2CommandCount() == 1) {
            const Db2Command& c = db2CommandList()[0];
            check(c.win == winArray[4], "TexOfs: emit win[4] (got 0x%x)",
                  c.win);
            check(c.variant == DB2_BASE, "TexOfs: variant DB2_BASE (got %u)",
                  c.variant);
            check(c.data == raw + 0x90, "TexOfs: data ptr (header 0x90)");
            check(c.pass == 1, "TexOfs: pass (got %u)", c.pass);
        }
        check(txmTransCount() == 1, "TexOfs: 1 texture packet (got %zu)",
              txmTransCount());
        if (txmTransCount() == 1) {
            const TxmTransPacket& p = txmTransList()[0];
            check(p.win == winArray[4],
                  "TexOfs: TdbTransTexAll win[4] (got 0x%x)", p.win);
            check(p.txm == txm0, "TexOfs: pkt txm0");
        }
        // Prove `ofs` is dead: re-run with a different ofs value; the emitted
        // command and texture packet are byte-identical.
        resetTex();
        clearDb2Commands();
        clearTxmTrans();
        tdbRendModelTexOfs(winArray[4], m, 1, passTable, texTable, 0xdead,
                           kSysTime, kSysCount);
        check(db2CommandCount() == 1, "TexOfs(ofs=0xdead): 1 command");
        if (db2CommandCount() == 1) {
            const Db2Command& c = db2CommandList()[0];
            check(c.win == winArray[4] && c.variant == DB2_BASE &&
                  c.data == raw + 0x90,
                  "TexOfs: ofs value does not alter the emit");
        }
        check(txmTransCount() == 1 &&
              txmTransList()[0].win == winArray[4],
              "TexOfs: ofs value does not alter the texture walk");
    }

    // ── Case 5: cull gate — a size==0 pass emits nothing and skips the ──────
    // texture walk (the cull precedes TdbTransTexAll in the disassembly).
    for (int fn = 0; fn < 4; ++fn) {
        resetTex();
        clearDb2Commands();
        clearTxmTrans();
        switch (fn) {
            case 0:
                tdbRendModelSis(winArray[1], m, 2, passTable, texTable,
                                kSysTime, kSysCount);
                break;
            case 1:
                tdbRendModelNorOffT(winArray[2], winArray[0], m, 2, passTable,
                                    texTable, kSysTime, kSysCount);
                break;
            case 2:
                tdbRendModelSisTT(winArray[2], winArray[3], m, 2, passTable,
                                  texTable, kSysTime, kSysCount);
                break;
            case 3:
                tdbRendModelTexOfs(winArray[4], m, 2, passTable, texTable, 0,
                                   kSysTime, kSysCount);
                break;
        }
        check(db2CommandCount() == 0, "cull[%d]: 0 commands (got %zu)", fn,
              db2CommandCount());
        check(txmTransCount() == 0, "cull[%d]: 0 texture packets (got %zu)",
              fn, txmTransCount());
    }

    lowfx::lowFree(region, REGION);

    if (g_fails == 0) {
        std::printf("tdb_variants_b_test: all checks passed\n");
        return 0;
    }
    std::printf("tdb_variants_b_test: %d FAILURES\n", g_fails);
    return 1;
}
