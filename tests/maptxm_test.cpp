// Locks the __maptxm (0x204d01) and __unmaptxm (0x204ccd) ports against the
// disassembly (src/graphics/maptxm.h carries the instruction-by-instruction
// audit trail).
//
// Both callbacks share a prologue verified in the raw disassembly:
//   piVar = *(0x6e258c + idx*0x30)      ldr r4,[r2/r3,#0x8] (pool 0x6e2584)
//   tag   = DatGetTag(piVar)            bl 0x1b1d90
//   count = piVar[1] = *(piVar+4)       ldr r7/r4,[r4,#0x4]
//   if (count == 0) skip the loop       cbz
// __maptxm additionally:
//   Htex  = *(0x6e3d84)                 ldr.w r6,[0x6e3d84]  (read once)
//   per i: t = *(tag + i*8);            ldr r4,[r8,r3,lsl#3]
//     TxmAddTransPacket(Htex, t, (i16)t[+6], (i16)t[+e], 0);  bl 0x1974c8
//     t[+0x9] = 0x80;                   strb r10,[r4,#0x9]   (AFTER the call)
//   WinAddTexFlushF(Htex)               b 0x19637c           (UNCONDITIONAL,
//                                                           tail call)
// __unmaptxm per i: t = *(tag + i*8); t[+0x9] = 0x80;  — and NOTHING else
// (no Htex read, no TxmAddTransPacket, no WinAddTexFlushF).
//
// How each part of the contract is observed (the state-byte store is a plain
// memory write in the port, so it is locked by its RESULT and by the value the
// TxmAddTransPacket fixture sees at call time, not by an operation seam):
//  * table lookup addressing: DatGetTag is called with the record at
//    table + idx*0x30 (every fixture slot is a distinct record, so a wrong
//    stride / wrong base fails the argument check);
//  * per-iteration TxmAddTransPacket args: Htex BY VALUE, the exact texture
//    ptr, sign-extended int16 texID0/texID1, and the constant 5th arg 0;
//  * the state-byte store to +0x09 (== 0x80): the byte is 0x80 after the run
//    for exactly the looped textures (untouched otherwise);
//  * the store's ORDER (after the packet call, per the disassembly): the
//    TxmAddTransPacket fixture snapshots t->state at call time — it must
//    still be the PRE-state (never 0x80), proving the store runs after the
//    call;
//  * WinAddTexFlushF exactly once with Htex, INCLUDING the count == 0 case
//    (the original tail-calls it unconditionally);
//  * when count == 0: no per-iteration work at all (no TxmAddTransPacket, no
//    state stores) — but DatGetTag (and, for __maptxm, the flush) still run,
//    exactly as the disassembly shows;
//  * __unmaptxm performs NO seam calls at all for any count (only stores).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/maptxm.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Layout locks: the 64-bit mirrors must land on the 32-bit offsets ─────
namespace mf = maptxm_detail;
static_assert(sizeof(mf::DatRec) == 8, "DatRec must be two words");
static_assert(offsetof(mf::DatRec, count) == 4, "count at +0x04");
static_assert(sizeof(mf::TxmHead) == 0x10, "TxmHead must be 0x10");
static_assert(offsetof(mf::TxmHead, texID0) == 6, "texID0 at +0x06");
static_assert(offsetof(mf::TxmHead, state) == 9, "state at +0x09");
static_assert(offsetof(mf::TxmHead, texID1) == 14, "texID1 at +0x0e");

// A loaded texture-DAT: [w0][count] then the texture directory (8-byte
// entries — a TxmHead* each — at +8, exactly where DatGetTag = p+2 words
// lands). One contiguous block per table slot, mirroring the 32-bit layout.
// The dir storage is 4 fixed 8-byte slots (32 bytes) regardless of the host
// pointer size: impl___maptxm/unmaptxm read each entry at tag + i*8, so the
// slots must be 8 bytes wide on both 32-bit (4-byte ptr) and 64-bit (8-byte
// ptr) hosts. reset() memcpy's each pointer into offset k*8.
struct FixtureDat {
    uint32_t w0;         // +0x00
    uint32_t count;      // +0x04
    uint8_t dirRaw[32];  // +0x08, 4 entries × 8 bytes
};
static_assert(offsetof(FixtureDat, dirRaw) == 8, "directory follows the record");
static_assert(sizeof(FixtureDat) == 40, "4 × 8-byte dir slots");

// ── Fixtures ──────────────────────────────────────────────────────────────
static constexpr int NSLOTS = 8;   // table slots (0x30 stride each)
static constexpr int MAXTEX = 4;   // textures per slot

static mf::TxmHead g_tex[NSLOTS][MAXTEX];
static FixtureDat g_dat[NSLOTS];
static uint8_t g_table[NSLOTS * 0x30];  // the 0x6e258c pool mirror

static void* g_hTexValue = reinterpret_cast<void*>(0x6f00aa);  // Htex mirror
static void* g_hTexSlot  = g_hTexValue;                        // 0x6e3d84

// ── Recording seams ───────────────────────────────────────────────────────
static int g_dgtN = 0;
static void* g_dgtArg = nullptr;
static void* f_datGetTag(void* rec) {
    g_dgtN++;
    g_dgtArg = rec;
    return static_cast<uint8_t*>(rec) + 8;  // real DatGetTag: return p + 2 words
}

// The port stores the state byte directly (no seam), so only the two CALL
// seams are logged. stateAtCall snapshots t->state as the caller observes it
// at the TxmAddTransPacket call — locking the store's AFTER-the-call order.
enum OpKind { OP_TXM = 0, OP_FLUSH };
struct Op {
    int kind;
    void* a;          // Htex (both kinds)
    void* t;          // texture ptr (OP_TXM)
    int b;            // texID0 (OP_TXM)
    int c;            // texID1 (OP_TXM)
    int d;            // 5th arg (OP_TXM)
    int stateAtCall;  // t->state at call time (OP_TXM)
};
static Op g_ops[64];
static int g_opsN = 0;
static void logOp(Op op) {
    if (g_opsN < 64) g_ops[g_opsN] = op;
    g_opsN++;
}

static void f_txmAddTransPacket(void* htex, mf::TxmHead* t, int texID0,
                                int texID1, int fifth) {
    logOp(Op{OP_TXM, htex, t, texID0, texID1, fifth, (int)t->state});
}
static void f_winAddTexFlushF(void* htex) {
    logOp(Op{OP_FLUSH, htex, nullptr, 0, 0, 0, 0});
}

static void reset() {
    std::memset(g_table, 0, sizeof(g_table));
    std::memset(g_dat, 0, sizeof(g_dat));
    std::memset(g_tex, 0, sizeof(g_tex));
    g_dgtN = 0;
    g_dgtArg = nullptr;
    g_opsN = 0;
    for (int s = 0; s < NSLOTS; s++) {
        // wire slot s: the 0x30-stride pointer slot -> the fixture record
        *reinterpret_cast<void**>(g_table + s * 0x30) = &g_dat[s];
        for (int k = 0; k < MAXTEX; k++) {
            mf::TxmHead* p = &g_tex[s][k];
            std::memcpy(g_dat[s].dirRaw + k * 8, &p, sizeof(p));
        }
    }
}

// ── Helpers ───────────────────────────────────────────────────────────────
static int countOps(int kind) {
    int n = 0;
    for (int i = 0; i < g_opsN; i++)
        if (g_ops[i].kind == kind) n++;
    return n;
}

// Bind every seam (once); the slots are reset per case.
static void bindAll() {
    mf::bindTxmTable(g_table);
    mf::bindHTex(&g_hTexSlot);
    mf::bindDatGetTag(f_datGetTag);
    mf::bindTxmAddTransPacket(f_txmAddTransPacket);
    mf::bindWinAddTexFlushF(f_winAddTexFlushF);
}

int main() {
    bindAll();

    // ── __maptxm, count = 0 (idx 1): DatGetTag once, loop skipped, the
    //    UNCONDITIONAL flush still runs, no state stores ─────────────────
    {
        reset();
        g_dat[1].w0 = 0xdeadbeef;
        g_dat[1].count = 0;
        g_tex[1][0].state = 0x12;  // must stay untouched
        impl___maptxm(reinterpret_cast<void*>(0x1111), 1);
        CHECK(g_dgtN == 1, "m c0: DatGetTag once");
        CHECK(g_dgtArg == &g_dat[1], "m c0: table slot idx*0x30 (idx 1)");
        CHECK(g_opsN == 1, "m c0: exactly one seam call");
        CHECK(countOps(OP_TXM) == 0, "m c0: no TxmAddTransPacket");
        CHECK(g_ops[0].kind == OP_FLUSH, "m c0: the only call is the flush");
        CHECK(g_ops[0].a == g_hTexValue, "m c0: flush arg = Htex");
        CHECK(g_tex[1][0].state == 0x12, "m c0: state untouched");
    }

    // ── __maptxm, count = 1 (idx 2) ─────────────────────────────────────
    {
        reset();
        g_dat[2].count = 1;
        g_tex[2][0].texID0 = 0x0123;  // positive
        g_tex[2][0].texID1 = -2;      // 0xFFFE: sign-extension case
        g_tex[2][0].state = 0x12;     // pre-state != 0x80
        impl___maptxm(reinterpret_cast<void*>(0x2222), 2);
        CHECK(g_dgtN == 1, "m c1: DatGetTag once");
        CHECK(g_dgtArg == &g_dat[2], "m c1: table slot idx*0x30 (idx 2)");
        CHECK(g_opsN == 2, "m c1: two seam calls (TXM then FLUSH)");
        CHECK(g_ops[0].kind == OP_TXM, "m c1: first call = TxmAddTransPacket");
        CHECK(g_ops[0].a == g_hTexValue, "m c1: txm arg0 = Htex by value");
        CHECK(g_ops[0].t == &g_tex[2][0], "m c1: txm arg1 = texture ptr");
        CHECK(g_ops[0].b == 0x0123, "m c1: texID0 positive passed as-is");
        CHECK(g_ops[0].c == -2, "m c1: texID1 sign-extended (0xFFFE -> -2)");
        CHECK(g_ops[0].d == 0, "m c1: 5th arg = 0");
        CHECK(g_ops[0].stateAtCall == 0x12, "m c1: state store AFTER the call");
        CHECK(g_tex[2][0].state == 0x80, "m c1: state byte +0x09 = 0x80");
        CHECK(g_ops[1].kind == OP_FLUSH, "m c1: second call = flush");
        CHECK(g_ops[1].a == g_hTexValue, "m c1: flush arg = Htex");
    }

    // ── __maptxm, count = 3 (idx 5): per-iteration args + order + single
    //    flush after the loop ────────────────────────────────────────────
    {
        reset();
        g_dat[5].count = 3;
        // (texID0, texID1) per texture: mixed sign-extension cases
        int16_t t0[3] = {-1, -128, 0x7FFF};
        int16_t t1[3] = {0, -1, 0x00AB};
        for (int k = 0; k < 3; k++) {
            g_tex[5][k].texID0 = t0[k];
            g_tex[5][k].texID1 = t1[k];
            g_tex[5][k].state = 0x40 + k;  // distinct pre-states
        }
        impl___maptxm(nullptr, 5);
        CHECK(g_dgtN == 1, "m c3: DatGetTag once");
        CHECK(g_dgtArg == &g_dat[5], "m c3: table slot idx*0x30 (idx 5)");
        // 3 TXM calls + 1 FLUSH = 4 seam calls, TXMs first in order
        CHECK(g_opsN == 4, "m c3: 3 TXM + 1 FLUSH seam calls");
        for (int k = 0; k < 3; k++) {
            const Op& a = g_ops[k];
            CHECK(a.kind == OP_TXM, "m c3: calls 0..2 = TxmAddTransPacket");
            CHECK(a.a == g_hTexValue, "m c3: txm arg0 = Htex");
            CHECK(a.t == &g_tex[5][k], "m c3: txm arg1 = texture ptr k");
            CHECK(a.b == (int)t0[k], "m c3: texID0 per-iteration (signed)");
            CHECK(a.c == (int)t1[k], "m c3: texID1 per-iteration (signed)");
            CHECK(a.d == 0, "m c3: 5th arg 0 per-iteration");
            CHECK(a.stateAtCall == 0x40 + k, "m c3: state store AFTER call k");
            CHECK(g_tex[5][k].state == 0x80, "m c3: state k = 0x80");
        }
        CHECK(g_ops[3].kind == OP_FLUSH, "m c3: flush last, exactly once");
        CHECK(g_ops[3].a == g_hTexValue, "m c3: flush arg = Htex");
        CHECK(countOps(OP_FLUSH) == 1, "m c3: flush count == 1");
    }

    // ── __unmaptxm, count = 0 (idx 1): DatGetTag once, nothing else ──────
    {
        reset();
        g_dat[1].count = 0;
        g_tex[1][0].state = 0x55;  // must stay untouched
        impl___unmaptxm(reinterpret_cast<void*>(0x3333), 1);
        CHECK(g_dgtN == 1, "u c0: DatGetTag once");
        CHECK(g_dgtArg == &g_dat[1], "u c0: table slot idx*0x30 (idx 1)");
        CHECK(g_opsN == 0, "u c0: no seam calls at all");
        CHECK(g_tex[1][0].state == 0x55, "u c0: state untouched");
    }

    // ── __unmaptxm, count = 1 (idx 2): only the state store ──────────────
    {
        reset();
        g_dat[2].count = 1;
        g_tex[2][0].texID0 = 0x0123;  // unmaptxm never READS the texIDs
        g_tex[2][0].texID1 = -2;
        g_tex[2][0].state = 0x12;
        impl___unmaptxm(reinterpret_cast<void*>(0x4444), 2);
        CHECK(g_dgtN == 1, "u c1: DatGetTag once");
        CHECK(g_dgtArg == &g_dat[2], "u c1: table slot idx*0x30 (idx 2)");
        CHECK(g_opsN == 0, "u c1: no seam calls (no txm, no flush)");
        CHECK(g_tex[2][0].state == 0x80, "u c1: state byte +0x09 = 0x80");
        CHECK(g_tex[2][1].state == 0, "u c1: only tex 0 touched");
    }

    // ── __unmaptxm, count = 3 (idx 5): three state stores, no calls ──────
    {
        reset();
        g_dat[5].count = 3;
        for (int k = 0; k < 3; k++) {
            g_tex[5][k].texID0 = (int16_t)(0x100 + k);
            g_tex[5][k].texID1 = (int16_t)(0x200 + k);
            g_tex[5][k].state = 0x34;
        }
        g_tex[5][3].state = 0x99;  // 4th tex (count is 3) must be untouched
        impl___unmaptxm(nullptr, 5);
        CHECK(g_dgtN == 1, "u c3: DatGetTag once");
        CHECK(g_dgtArg == &g_dat[5], "u c3: table slot idx*0x30 (idx 5)");
        CHECK(g_opsN == 0, "u c3: no seam calls at all");
        for (int k = 0; k < 3; k++)
            CHECK(g_tex[5][k].state == 0x80, "u c3: state k = 0x80");
        CHECK(g_tex[5][3].state == 0x99, "u c3: tex beyond count untouched");
    }

    std::printf(failures ? "maptxm_test: %d FAIL\n" : "maptxm_test: all PASS\n",
                failures);
    return failures ? 1 : 0;
}
