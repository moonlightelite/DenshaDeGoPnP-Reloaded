// gfx_tdb_render_test.cpp — Tests for the byte-exact authored-model (TDB/PDB)
// renderer (src/graphics/tdb_render.h): the port of the original's
// TdbRendModel0 (0x196fb0) + PdbRendModel0 (0x202490) / PdbRendModel0_R
// (0x203314).
//
// The renderer is a pure CPU-side walk of the DAT model/pass tables: it
// DatGetTag-resolves the model table, indexes the model, resolves the pass
// table, and for each pass with size != 0 computes the header size from the
// raw bytes and emits a Db2Command (the WinAddDB2 seam) with the pointer PAST
// the header. The window-system consumer (WinAddDB2, 0x195e20) is separate.
// Here we lock the emitter's decisions (header size, model index, pass/window
// selection, variant) against the ARM disassembly:
//   header = ((raw[1]*6 + 0x11) & 0xff0) + (raw[0] EVEN ? 0x80 : 0)
//   (the +0x80 is gated on `lsls r1,r1,#0x1f` + `it pl/add.pl` = bit 0 CLEAR.)
//
// The DAT (ptr,size) pairs carry 32-bit pointers that the emitter dereferences,
// so the test data is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) to round-trip
// through uint32_t on a 64-bit host.

#include "../src/graphics/tdb_render.h"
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
static_assert(sizeof(DatContainer::header) == 8, "DAT header is 8 bytes");

// The 32-bit pointer value of p; aborts when the address does not fit 32 bits (the fixtures are
// lowAlloc() memory, tests/low4gb_fixture.h).
using lowfx::u32;

int main() {
    const size_t REGION = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host

    // Layout within the region:
    //   [0x00000, 0x10000): rawData (4 models x 4 passes x 0x1000 bytes)
    //   [0x10000, 0x10300): pass tables (3 x 0x100)
    //   [0x10300, 0x10400): model table (1 x 0x100)
    auto rawBase = [&](int model, int pass) -> uint8_t* {
        return region + (model * 4 + pass) * 0x1000;
    };
    std::memset(region, 0xAB, 0x10000);  // the rawData region
    // Set the raw header bytes (raw[0], raw[1]) that drive the header-size.
    // model 0:
    rawBase(0, 1)[0] = 0x02; rawBase(0, 1)[1] = 0x01;  // even -> +0x80, b1=1
    rawBase(0, 2)[0] = 0x03; rawBase(0, 2)[1] = 0x02;  // odd  -> no +0x80, b1=2
    rawBase(0, 3)[0] = 0x00; rawBase(0, 3)[1] = 0x05;  // even -> +0x80, b1=5
    // model 1:
    rawBase(1, 1)[0] = 0x04; rawBase(1, 1)[1] = 0x07;  // even -> +0x80, b1=7
    rawBase(1, 2)[0] = 0x05; rawBase(1, 2)[1] = 0x03;  // odd  -> no +0x80, b1=3
    rawBase(1, 3)[0] = 0x06; rawBase(1, 3)[1] = 0x09;  // even -> +0x80, b1=9
    // model 2: dead (all passes size 0 -> no emit).

    auto buildPassTable = [&](DatContainer* t, int model, uint32_t size) {
        std::memset(t, 0, sizeof(*t));
        t->header[0] = 'd'; t->header[1] = 'A'; t->header[2] = 'T'; t->header[3] = 0;
        t->pairs[0] = {0, 0};  // pass 0 not rendered
        for (int pass = 1; pass <= 3; ++pass) {
            t->pairs[pass] = {u32(rawBase(model, pass)), size};
        }
    };
    DatContainer* passTable0 = reinterpret_cast<DatContainer*>(region + 0x10000);
    DatContainer* passTable1 = reinterpret_cast<DatContainer*>(region + 0x10100);
    DatContainer* passTable2 = reinterpret_cast<DatContainer*>(region + 0x10200);
    buildPassTable(passTable0, 0, 0x40);
    buildPassTable(passTable1, 1, 0x40);
    buildPassTable(passTable2, 2, 0);  // size 0 -> no emit

    DatContainer* modelTable = reinterpret_cast<DatContainer*>(region + 0x10300);
    std::memset(modelTable, 0, sizeof(*modelTable));
    modelTable->header[0] = 'd'; modelTable->header[1] = 'A';
    modelTable->header[2] = 'T'; modelTable->header[3] = 0;
    modelTable->pairs[0] = {u32(passTable0), 0x100};
    modelTable->pairs[1] = {u32(passTable1), 0x100};
    modelTable->pairs[2] = {u32(passTable2), 0x100};

    // A window group with known sub-window tokens.
    static uint32_t winArray[16];
    for (int i = 0; i < 16; ++i) winArray[i] = 0x100 + i;
    WinGroup wg{winArray};

    // A known matrix (distinct values to verify the by-value copy).
    ALMatrix m{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) m.m[r][c] = 100.0f * r + c + 0.5f;

    // ── Textured-family fixtures (Cases 9+) ─────────────────────────────────
    // Model 3 (passTable3): all 3 passes non-empty, count=1 texture entry
    // each (texIdx 0,0,1) — drives the pdbRend* dispatch cases.
    //   p1: b0=2 even, b1=1 -> (6+17)&0xff0 + 0x80 = 0x90
    //   p2: b0=3 odd,  b1=1 -> (6+17)&0xff0      = 0x10
    //   p3: b0=0 even, b1=1 -> (6+17)&0xff0 + 0x80 = 0x90
    auto writeU16LE = [&](uint8_t* p, uint16_t v) {
        p[0] = static_cast<uint8_t>(v);
        p[1] = static_cast<uint8_t>(v >> 8);
    };
    // TDB texture entry i (base = raw + 6i): +2/+3 texIdx, +4/+5 uvOx,
    // +6/+7 uvOy (ushort LE; +0/+1 unused).
    auto texEntry = [&](uint8_t* raw, int i, uint16_t texIdx,
                        uint16_t uvOx, uint16_t uvOy) {
        writeU16LE(raw + 6 * i + 2, texIdx);
        writeU16LE(raw + 6 * i + 4, uvOx);
        writeU16LE(raw + 6 * i + 6, uvOy);
    };
    rawBase(3, 1)[0] = 0x02; rawBase(3, 1)[1] = 0x01;
    texEntry(rawBase(3, 1), 0, 0, 0x1122, 0x3344);
    rawBase(3, 2)[0] = 0x03; rawBase(3, 2)[1] = 0x01;
    texEntry(rawBase(3, 2), 0, 0, 0x5566, 0x7788);
    rawBase(3, 3)[0] = 0x00; rawBase(3, 3)[1] = 0x01;
    texEntry(rawBase(3, 3), 0, 1, 0x99aa, 0xbbcc);
    DatContainer* passTable3 = reinterpret_cast<DatContainer*>(region + 0x10600);
    buildPassTable(passTable3, 3, 0x40);

    // Model 4 (passTable4): pass 1 = the textured leaf (count=2, entries ->
    // txm0/txm1), pass 2 non-empty (count 0 -> no entries), pass 3 size 0
    // (the cull case).
    //   p1: b0=0 even, b1=2 -> (12+17)&0xff0 + 0x80 = 0x90
    //   p2: b0=1 odd,  b1=2 -> (12+17)&0xff0      = 0x10
    rawBase(4, 1)[0] = 0x00; rawBase(4, 1)[1] = 0x02;
    texEntry(rawBase(4, 1), 0, 0, 0x1122, 0x3344);
    texEntry(rawBase(4, 1), 1, 1, 0x5566, 0x7788);
    rawBase(4, 2)[0] = 0x01; rawBase(4, 2)[1] = 0x02;
    DatContainer* passTable4 = reinterpret_cast<DatContainer*>(region + 0x10700);
    std::memset(passTable4, 0, sizeof(*passTable4));
    passTable4->header[0] = 'd'; passTable4->header[1] = 'A';
    passTable4->header[2] = 'T'; passTable4->header[3] = 0;
    passTable4->pairs[1] = {u32(rawBase(4, 1)), 0x40};
    passTable4->pairs[2] = {u32(rawBase(4, 2)), 0x40};
    passTable4->pairs[3] = {0, 0};  // size 0 -> cull
    modelTable->pairs[3] = {u32(passTable3), 0x100};
    modelTable->pairs[4] = {u32(passTable4), 0x100};

    // The texture pass table: 4 (ptr,size) pairs -> TXM records. The `size`
    // field is the per-frame cache slot the original overwrites (starts 0).
    DatContainer* texTable = reinterpret_cast<DatContainer*>(region + 0x10780);
    std::memset(texTable, 0, sizeof(*texTable));
    texTable->header[0] = 'd'; texTable->header[1] = 'A';
    texTable->header[2] = 'T'; texTable->header[3] = 0;
    auto txmBase = [&](int i) -> uint8_t* { return region + 0x10800 + i * 0x40; };
    for (int i = 0; i < 4; ++i) {
        std::memset(txmBase(i), 0xAB, 0x40);
        texTable->pairs[i] = {u32(txmBase(i)), 0};
    }
    uint8_t* txm0 = txmBase(0);  // format0 = 0x4c (bit 6 -> valid)
    uint8_t* txm1 = txmBase(1);  // format0 = 0x0c (bit 6 clear -> invalid)
    txm0[0] = 0x4c; txm0[1] = 0xff; txm0[9] = 0;  // stamp 0
    txm1[0] = 0x0c; txm1[1] = 0xff; txm1[9] = 0;  // stamp 0

    // ── Case 1: pdbRendModel0 (base, flag=0), model 0. ──
    clearDb2Commands();
    pdbRendModel0(wg, m, 0, modelTable, 0);
    check(db2CommandCount() == 3, "base model 0: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        // Expected headers:
        //   pass 1: b0=2 even, b1=1 -> (6+17)&0xff0 + 0x80 = 0x10 + 0x80 = 0x90
        //   pass 2: b0=3 odd,  b1=2 -> (12+17)&0xff0      = 0x10
        //   pass 3: b0=0 even, b1=5 -> (30+17)&0xff0 + 0x80 = 0x20 + 0x80 = 0xa0
        const uint32_t expHdr[4] = {0, 0x90, 0x10, 0xa0};
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.pass == (uint32_t)pass, "base: pass index (got %u)", c.pass);
            check(c.win == expWin[pass], "base: win token (got 0x%x want 0x%x)", c.win, expWin[pass]);
            check(c.data == rawBase(0, pass) + expHdr[pass], "base: data ptr (header 0x%x)", expHdr[pass]);
            check(c.variant == DB2_BASE, "base: variant (got %u)", c.variant);
            bool matOk = true;
            for (int r = 0; r < 3; ++r)
                for (int cc = 0; cc < 4; ++cc)
                    if (c.matrix.m[r][cc] != m.m[r][cc]) matOk = false;
            check(matOk, "base: matrix by-value copy");
        }
    }

    // ── Case 2: model 2 (dead) — all passes size 0 -> no emit. ──
    clearDb2Commands();
    pdbRendModel0(wg, m, 2, modelTable, 0);
    check(db2CommandCount() == 0, "dead model: 0 commands (got %zu)", db2CommandCount());

    // ── Case 3: pdbRendModel0_R, model 1. ──
    clearDb2Commands();
    pdbRendModel0_R(wg, m, 1, modelTable);
    check(db2CommandCount() == 3, "_R model 1: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        // Expected headers for model 1:
        //   pass 1: b0=4 even, b1=7 -> (42+17)&0xff0 + 0x80 = 0x30 + 0x80 = 0xb0
        //   pass 2: b0=5 odd,  b1=3 -> (18+17)&0xff0      = 0x20
        //   pass 3: b0=6 even, b1=9 -> (54+17)&0xff0 + 0x80 = 0x40 + 0x80 = 0xc0
        const uint32_t expHdr[4] = {0, 0xb0, 0x20, 0xc0};
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.data == rawBase(1, pass) + expHdr[pass], "_R: data ptr (header 0x%x)", expHdr[pass]);
            check(c.variant == DB2_R, "_R: variant (got %u)", c.variant);
            check(c.win == expWin[pass], "_R: win token (got 0x%x want 0x%x)", c.win, expWin[pass]);
        }
    }

    // ── Case 4: pdbRendModel0 (Sis, flag=1), model 0. ──
    clearDb2Commands();
    pdbRendModel0(wg, m, 0, modelTable, 1);
    check(db2CommandCount() == 3, "Sis model 0: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        // The Sis variant uses sub-windows [2],[4],[8] (not [1],[3],[7]).
        const uint32_t expWin[4] = {0, winArray[2], winArray[4], winArray[8]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.variant == DB2_SIS, "Sis: variant (got %u)", c.variant);
            check(c.win == expWin[pass], "Sis: win token ([2]/[4]/[8], got 0x%x want 0x%x)", c.win, expWin[pass]);
        }
    }

    // ── Case 5: pdbRendModel0A (single-window), model 0, base + Sis. ──
    // The A variant sends all three passes to the SAME sub-window ([5] base,
    // [6] Sis), calling the TdbRendModel0 / TdbRendModelSis0 cores.
    clearDb2Commands();
    pdbRendModel0A(wg, m, 0, modelTable, 0);
    check(db2CommandCount() == 3, "A base: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.win == winArray[5], "A base: all passes -> win[5] (got 0x%x)", c.win);
            check(c.variant == DB2_BASE, "A base: variant (got %u)", c.variant);
            check(c.pass == (uint32_t)pass, "A base: pass index (got %u)", c.pass);
        }
    }
    clearDb2Commands();
    pdbRendModel0A(wg, m, 0, modelTable, 1);
    check(db2CommandCount() == 3, "A Sis: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.win == winArray[6], "A Sis: all passes -> win[6] (got 0x%x)", c.win);
            check(c.variant == DB2_SIS, "A Sis: variant (got %u)", c.variant);
        }
    }

    // ── Case 6: pdbRend0 (DIRECT no-texture outer, 0x202768), base flag=0. ──
    // modelTag is the DAT pass-table header passed DIRECTLY (no model-table
    // indexing). 3-record fixture: model 0 has 3 non-empty passes -> 3 commands
    // with bit-exact win/data/pass/variant fields.
    clearDb2Commands();
    pdbRend0(wg, m, passTable0, 0);
    check(db2CommandCount() == 3, "P0 base: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        // Same headers as Case 1 (model 0): 0x90, 0x10, 0xa0.
        const uint32_t expHdr[4] = {0, 0x90, 0x10, 0xa0};
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.pass == (uint32_t)pass, "P0 base: pass index (got %u)", c.pass);
            check(c.win == expWin[pass], "P0 base: win token (got 0x%x want 0x%x)", c.win, expWin[pass]);
            check(c.data == rawBase(0, pass) + expHdr[pass], "P0 base: data ptr (header 0x%x)", expHdr[pass]);
            check(c.variant == DB2_BASE, "P0 base: variant (got %u)", c.variant);
        }
    }

    // ── Case 7: pdbRend0 (Sis, flag=1), model 0. ──
    // The Sis flag selects DB2_SIS + sub-windows [2],[4],[8].
    clearDb2Commands();
    pdbRend0(wg, m, passTable0, 1);
    check(db2CommandCount() == 3, "P0 Sis: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expWin[4] = {0, winArray[2], winArray[4], winArray[8]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.variant == DB2_SIS, "P0 Sis: variant (got %u)", c.variant);
            check(c.win == expWin[pass], "P0 Sis: win token ([2]/[4]/[8], got 0x%x want 0x%x)", c.win, expWin[pass]);
        }
    }

    // ── Case 7b: pdbRend0A (DIRECT single-window no-texture, 0x2028a8). ──
    // All three passes go to the SAME sub-window ([5] base, [6] Sis). modelTag
    // is the DAT pass-table header passed directly (no model-table indexing).
    clearDb2Commands();
    pdbRend0A(wg, m, passTable0, 0);
    check(db2CommandCount() == 3, "P0A base: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        // Same headers as Case 1 (model 0): 0x90, 0x10, 0xa0.
        const uint32_t expHdr[4] = {0, 0x90, 0x10, 0xa0};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.pass == (uint32_t)pass, "P0A base: pass index (got %u)", c.pass);
            check(c.win == winArray[5], "P0A base: all passes -> win[5] (got 0x%x)", c.win);
            check(c.data == rawBase(0, pass) + expHdr[pass], "P0A base: data ptr (header 0x%x)", expHdr[pass]);
            check(c.variant == DB2_BASE, "P0A base: variant (got %u)", c.variant);
        }
    }
    clearDb2Commands();
    pdbRend0A(wg, m, passTable0, 1);
    check(db2CommandCount() == 3, "P0A Sis: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.pass == (uint32_t)pass, "P0A Sis: pass index (got %u)", c.pass);
            check(c.win == winArray[6], "P0A Sis: all passes -> win[6] (got 0x%x)", c.win);
            check(c.variant == DB2_SIS, "P0A Sis: variant (got %u)", c.variant);
        }
    }
    // Cull gate: a dead pass-table (all size 0) emits nothing.
    clearDb2Commands();
    pdbRend0A(wg, m, passTable2, 0);
    check(db2CommandCount() == 0, "P0A dead: 0 commands (got %zu)", db2CommandCount());

    // ── Case 8: pdbRend0 (culled / dead model) — all passes size 0 -> no emit. ──
    clearDb2Commands();
    pdbRend0(wg, m, passTable2, 0);
    check(db2CommandCount() == 0, "P0 dead: 0 commands (got %zu)", db2CommandCount());

    // ── Case 9: txmGetCount / txmSetCount — the stamp-byte arithmetic. ──
    // state_level_count = (v & 0x0f) | 0x80 | ((systemTime & 3) << 4); the
    // count is bits 4..5 of the byte, the low nibble (mip level) is preserved.
    {
        // The stamp byte is TXM byte +0x09, so use a 16-byte record and
        // drive it through txmGetCount/txmSetCount (which index [9]).
        uint8_t rec[16];
        std::memset(rec, 0, sizeof(rec));
        rec[9] = 0x03;  // mip level 3, fresh stamp 0
        check(txmGetCount(rec) == 0, "TxmGetCount fresh: 0 (got %u)", txmGetCount(rec));
        txmSetCount(rec, 1);
        check(rec[9] == 0x93, "TxmSetCount(1): 0x93 (got 0x%02x)", rec[9]);
        check(txmGetCount(rec) == 1, "TxmGetCount after set(1): 1 (got %u)", txmGetCount(rec));
        txmSetCount(rec, 3);
        check(rec[9] == 0xB3, "TxmSetCount(3): 0xB3 (got 0x%02x)", rec[9]);
        check(txmGetCount(rec) == 3, "TxmGetCount after set(3): 3 (got %u)", txmGetCount(rec));
    }

    // ── Case 10: TdbTransTexAll — the per-entry transmit decision. ──
    // model 4 pass 1: count=2, entries -> {txm0, uvOx 0x1122, uvOy 0x3344},
    // {txm1, uvOx 0x5566, uvOy 0x7788}.
    // 10a: stamp mismatch (stamp 0 vs systemTime&3 = 1) -> both transmit.
    txm0[9] = 0; txm1[9] = 0;
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearTxmTrans();
    tdbTransTexAll(winArray[0], rawBase(4, 1), texTable->pairs, 1, 7);
    check(txmTransCount() == 2, "10a: 2 packets (got %zu)", txmTransCount());
    if (txmTransCount() == 2) {
        const auto& L = txmTransList();
        check(L[0].win == winArray[0], "10a: pkt0 win (got 0x%x)", L[0].win);
        check(L[0].txm == txm0, "10a: pkt0 txm");
        check(L[0].uvOx == 0x1122 && L[0].uvOy == 0x3344,
              "10a: pkt0 uv (got %x,%x)", L[0].uvOx, L[0].uvOy);
        check(L[0].flag == 0, "10a: pkt0 flag 0 (got %d)", L[0].flag);
        check(L[1].txm == txm1, "10a: pkt1 txm");
        check(L[1].uvOx == 0x5566 && L[1].uvOy == 0x7788,
              "10a: pkt1 uv (got %x,%x)", L[1].uvOx, L[1].uvOy);
        check(texTable->pairs[0].size == 7 && texTable->pairs[1].size == 7,
              "10a: cache slots = _SysCount (got %u,%u)",
              texTable->pairs[0].size, texTable->pairs[1].size);
        check(txm0[9] == 0x90 && txm1[9] == 0x90,
              "10a: stamps written (got 0x%02x,0x%02x)", txm0[9], txm1[9]);
    }
    // 10b: stamp MATCH + cache miss: valid format transmits, invalid skips.
    txm0[9] = 0x90; txm0[0] = 0x4c;            // stamp 1, valid
    txm1[9] = 0x90; txm1[0] = 0x0c; txm1[1] = 0xff;  // stamp 1, invalid
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearTxmTrans();
    tdbTransTexAll(winArray[0], rawBase(4, 1), texTable->pairs, 1, 7);
    check(txmTransCount() == 1, "10b: 1 packet (valid only, got %zu)", txmTransCount());
    if (txmTransCount() == 1) {
        check(txmTransList()[0].txm == txm0, "10b: the valid entry transmits");
        check(texTable->pairs[0].size == 7, "10b: valid slot stamped (got %u)",
              texTable->pairs[0].size);
        check(texTable->pairs[1].size == 0, "10b: invalid slot untouched (got %u)",
              texTable->pairs[1].size);
    }
    // 10c: stamp match + cache HIT -> skip even with a valid format.
    txm0[0] = 0x4c; txm1[0] = 0x4c;  // both valid now
    texTable->pairs[0].size = 7; texTable->pairs[1].size = 7;  // == sysCount
    clearTxmTrans();
    tdbTransTexAll(winArray[0], rawBase(4, 1), texTable->pairs, 1, 7);
    check(txmTransCount() == 0, "10c: 0 packets (cache hit, got %zu)", txmTransCount());
    // 10d: format1-valid path — format0 = 0xff (none), format1 bit 6 set.
    txm0[0] = 0xff; txm0[1] = 0x40;
    texTable->pairs[0].size = 0;  // miss
    clearTxmTrans();
    tdbTransTexAll(winArray[0], rawBase(4, 1), texTable->pairs, 1, 7);
    check(txmTransCount() == 1, "10d: format1 valid -> 1 packet (got %zu)", txmTransCount());
    if (txmTransCount() == 1) {
        check(txmTransList()[0].txm == txm0, "10d: the format1-valid entry");
    }
    // 10e: count = 0 -> no walk, no packets.
    uint8_t* scratchTdb = region + 0x10A00;
    std::memset(scratchTdb, 0, 0x40);
    clearTxmTrans();
    tdbTransTexAll(winArray[0], scratchTdb, texTable->pairs, 1, 7);
    check(txmTransCount() == 0, "10e: count 0 -> 0 packets (got %zu)", txmTransCount());

    // ── Case 11: TdbRendModelT — the full textured leaf (model 4 pass 1). ──
    // stamp mismatch -> both entries transmit; one Db2Command with the
    // exact header offset (0x90: b0=0 even, b1=2).
    txm0[9] = 0; txm1[9] = 0;
    txm0[0] = 0x4c; txm0[1] = 0xff;
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearDb2Commands();
    clearTxmTrans();
    tdbRendModelT(winArray[1], winArray[0], m, 1, passTable4, texTable, 1, 5, DB2_BASE);
    check(db2CommandCount() == 1, "11: 1 command (got %zu)", db2CommandCount());
    if (db2CommandCount() == 1) {
        const Db2Command& c = db2CommandList()[0];
        check(c.win == winArray[1], "11: win (got 0x%x)", c.win);
        check(c.data == rawBase(4, 1) + 0x90, "11: data ptr (header 0x90)");
        check(c.pass == 1, "11: pass (got %u)", c.pass);
        check(c.variant == DB2_BASE, "11: variant (got %u)", c.variant);
        bool matOk = true;
        for (int r = 0; r < 3; ++r)
            for (int cc = 0; cc < 4; ++cc)
                if (c.matrix.m[r][cc] != m.m[r][cc]) matOk = false;
        check(matOk, "11: matrix by-value copy");
    }
    check(txmTransCount() == 2, "11: 2 texture packets (got %zu)", txmTransCount());
    if (txmTransCount() == 2) {
        const auto& L = txmTransList();
        check(L[0].win == winArray[0] && L[0].txm == txm0 &&
              L[0].uvOx == 0x1122 && L[0].uvOy == 0x3344,
              "11: pkt0 {win[0], txm0, 0x1122, 0x3344}");
        check(L[1].win == winArray[0] && L[1].txm == txm1 &&
              L[1].uvOx == 0x5566 && L[1].uvOy == 0x7788,
              "11: pkt1 {win[0], txm1, 0x5566, 0x7788}");
    }
    check(texTable->pairs[0].size == 5 && texTable->pairs[1].size == 5,
          "11: cache slots = 5 (got %u,%u)",
          texTable->pairs[0].size, texTable->pairs[1].size);
    check(txm0[9] == 0x90 && txm1[9] == 0x90,
          "11: stamps written (got 0x%02x,0x%02x)", txm0[9], txm1[9]);

    // ── Case 12: TdbRendModelT cull — pass size 0 -> no emit, NO texture
    //    walk either (the cull precedes TdbTransTexAll). ──
    clearDb2Commands();
    clearTxmTrans();
    tdbRendModelT(winArray[1], winArray[0], m, 3, passTable4, texTable, 1, 5, DB2_BASE);
    check(db2CommandCount() == 0, "12: 0 commands (got %zu)", db2CommandCount());
    check(txmTransCount() == 0, "12: 0 texture packets (got %zu)", txmTransCount());

    // ── Case 13: PdbRendModel (0x202568) — the 4-way dispatch (model 3). ──
    // 13a: texHead = null, sisFlag = 0 -> TdbRendModel0 [1]/[3]/[7] DB2_BASE.
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModel(wg, m, 3, modelTable, nullptr, 0, 1, 5);
    check(db2CommandCount() == 3, "13a: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expHdr[4] = {0, 0x90, 0x10, 0x90};
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = L[pass - 1];
            check(c.variant == DB2_BASE, "13a: variant (got %u)", c.variant);
            check(c.win == expWin[pass], "13a: win (got 0x%x)", c.win);
            check(c.data == rawBase(3, pass) + expHdr[pass],
                  "13a: data ptr (header 0x%x)", expHdr[pass]);
        }
        check(txmTransCount() == 0, "13a: no texture (got %zu)", txmTransCount());
    }
    // 13b: texHead = null, sisFlag = 1 -> TdbRendModelSis0 [2]/[4]/[8].
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModel(wg, m, 3, modelTable, nullptr, 1, 1, 5);
    check(db2CommandCount() == 3, "13b: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expWin[4] = {0, winArray[2], winArray[4], winArray[8]};
        for (int pass = 1; pass <= 3; ++pass) {
            check(db2CommandList()[pass - 1].variant == DB2_SIS, "13b: variant");
            check(L[pass - 1].win == expWin[pass], "13b: win (got 0x%x)", L[pass - 1].win);
        }
        check(txmTransCount() == 0, "13b: no texture (got %zu)", txmTransCount());
    }
    // 13c: texHead != null, sisFlag = 0 -> TdbRendModelT [1]/[3]/[7] + the
    // per-pass texture walk. Entries: p1 -> txm0, p2 -> txm0, p3 -> txm1.
    // Byte-exact consequence: p1 transmits txm0 (stamp mismatch) and stamps
    // BOTH the TXM (stamp := systemTime&3) and the cache slot (:= sysCount);
    // p2's re-reference of txm0 then sees stamp match + cache hit -> SKIPPED
    // (per-frame TXM dedup); p3 transmits txm1. Exactly 2 packets, and the
    // transmitted uv pair is the FIRST referrer's (p1's 0x1122, not p2's
    // 0x5566).
    txm0[9] = 0; txm1[9] = 0;
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModel(wg, m, 3, modelTable, texTable, 0, 1, 5);
    check(db2CommandCount() == 3, "13c: 3 commands (got %zu)", db2CommandCount());
    check(txmTransCount() == 2, "13c: 2 texture packets (per-frame TXM dedup, got %zu)", txmTransCount());
    if (txmTransCount() == 2) {
        const auto& L = txmTransList();
        check(L[0].txm == txm0 && L[0].uvOx == 0x1122 && L[0].uvOy == 0x3344,
              "13c: p1 -> txm0 (0x1122)");
        check(L[1].txm == txm1 && L[1].uvOx == 0x99aa && L[1].uvOy == 0xbbcc,
              "13c: p3 -> txm1 (0x99aa); p2's txm0 re-ref deduped");
        for (size_t i = 0; i < 2; ++i)
            check(L[i].win == winArray[0], "13c: pkt%d texWin = win[0]", (int)i);
    }
    check(texTable->pairs[0].size == 5 && texTable->pairs[1].size == 5,
          "13c: cache slots stamped (got %u,%u)",
          texTable->pairs[0].size, texTable->pairs[1].size);
    // 13d: texHead != null, sisFlag = 1 -> TdbRendModelSisT [2]/[4]/[8].
    txm0[9] = 0; txm1[9] = 0;
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModel(wg, m, 3, modelTable, texTable, 1, 1, 5);
    check(db2CommandCount() == 3, "13d: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const auto& L = db2CommandList();
        const uint32_t expWin[4] = {0, winArray[2], winArray[4], winArray[8]};
        for (int pass = 1; pass <= 3; ++pass) {
            check(L[pass - 1].variant == DB2_SIS, "13d: variant (got %u)",
                  L[pass - 1].variant);
            check(L[pass - 1].win == expWin[pass], "13d: win (got 0x%x)", L[pass - 1].win);
        }
        check(txmTransCount() == 2, "13d: 2 texture packets (dedup, got %zu)", txmTransCount());
    }

    // ── Case 14: PdbRendModelA (0x202668) — single window [5] base / [6] Sis. ──
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModelA(wg, m, 3, modelTable, nullptr, 0, 1, 5);
    check(db2CommandCount() == 3, "14a: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass) {
            check(db2CommandList()[pass - 1].win == winArray[5],
                  "14a: win[5] (got 0x%x)", db2CommandList()[pass - 1].win);
            check(db2CommandList()[pass - 1].variant == DB2_BASE, "14a: variant");
        }
    }
    clearDb2Commands();
    pdbRendModelA(wg, m, 3, modelTable, nullptr, 1, 1, 5);
    check(db2CommandCount() == 3, "14b: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass) {
            check(db2CommandList()[pass - 1].win == winArray[6],
                  "14b: win[6] (got 0x%x)", db2CommandList()[pass - 1].win);
            check(db2CommandList()[pass - 1].variant == DB2_SIS, "14b: variant");
        }
    }
    txm0[9] = 0; txm1[9] = 0;
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearDb2Commands();
    clearTxmTrans();
    pdbRendModelA(wg, m, 3, modelTable, texTable, 0, 1, 5);
    check(db2CommandCount() == 3, "14c: 3 commands (got %zu)", db2CommandCount());
    check(txmTransCount() == 2, "14c: 2 texture packets (dedup, got %zu)", txmTransCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == winArray[5],
                  "14c: win[5] (got 0x%x)", db2CommandList()[pass - 1].win);
    }

    // ── Case 15: PdbRend (0x2027c8) — DIRECT model tag, no table indexing. ──
    clearDb2Commands();
    clearTxmTrans();
    pdbRend(wg, m, passTable3, nullptr, 0, 1, 5);
    check(db2CommandCount() == 3, "15a: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == expWin[pass],
                  "15a: win (got 0x%x)", db2CommandList()[pass - 1].win);
        check(txmTransCount() == 0, "15a: no texture (got %zu)", txmTransCount());
    }
    clearDb2Commands();
    pdbRend(wg, m, passTable3, nullptr, 1, 1, 5);
    check(db2CommandCount() == 3, "15b: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint32_t expWin[4] = {0, winArray[2], winArray[4], winArray[8]};
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == expWin[pass],
                  "15b: win (got 0x%x)", db2CommandList()[pass - 1].win);
    }
    txm0[9] = 0; txm1[9] = 0;
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearDb2Commands();
    clearTxmTrans();
    pdbRend(wg, m, passTable3, texTable, 0, 1, 5);
    check(db2CommandCount() == 3, "15c: 3 commands (got %zu)", db2CommandCount());
    check(txmTransCount() == 2, "15c: 2 texture packets (dedup, got %zu)", txmTransCount());

    // ── Case 16: PdbRendA (0x202908) — DIRECT single window [5]/[6]. ──
    clearDb2Commands();
    clearTxmTrans();
    pdbRendA(wg, m, passTable3, nullptr, 0, 1, 5);
    check(db2CommandCount() == 3, "16a: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == winArray[5],
                  "16a: win[5] (got 0x%x)", db2CommandList()[pass - 1].win);
    }
    clearDb2Commands();
    pdbRendA(wg, m, passTable3, nullptr, 1, 1, 5);
    check(db2CommandCount() == 3, "16b: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == winArray[6],
                  "16b: win[6] (got 0x%x)", db2CommandList()[pass - 1].win);
    }
    txm0[9] = 0; txm1[9] = 0;
    texTable->pairs[0].size = 0; texTable->pairs[1].size = 0;
    clearDb2Commands();
    clearTxmTrans();
    pdbRendA(wg, m, passTable3, texTable, 0, 1, 5);
    check(db2CommandCount() == 3, "16c: 3 commands (got %zu)", db2CommandCount());
    check(txmTransCount() == 2, "16c: 2 texture packets (dedup, got %zu)", txmTransCount());

    lowfx::lowFree(region, REGION);

    if (g_fails) {
        std::printf("gfx_tdb_render_test: %d FAILURES\n", g_fails);
        return 1;
    }
    std::printf("gfx_tdb_render_test: all pass\n");
    return 0;
}
