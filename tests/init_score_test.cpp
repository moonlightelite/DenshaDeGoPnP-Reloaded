// Locks the initScore (0x1d6309) port against the disassembly.
//
// initScore is the score HUD sprite builder (149 instructions, 0x1d6308-
// 0x1d64ae): 2 cancel calls (attach &0x6d4d94, move &0x6d4d98), a 10-slot
// cancelSprite walk (non-null slots only), 5 table stores (score = 1, the
// 0xb limit at +0x58, three zero words), entrySprAttachID(-1, 0x26c, 6,
// 0xb) + entrySprMoveSlowdown over the attach's +0/+4 words (0.2f), the
// _regsprite seed (w0 = 0, w1 = 0x41), then 11 sprites — 6 from txm id
// 0x2c (+0x28 = getRand(10) << 5, +0x20 = 0x20, attach j = 0x23*i, 5th
// arg 0), 1 from 0x29 (attach (6, 0xca, 0x1e)), 1 from 0x2a (+0x28 = 0xf0,
// +0x20 = 0x18, attach (7, 0xb8, 8)) and 3 from 0x2a (+0x28 = 0xc0,
// +0x20 = 0x18, attach j = 0xea - 0x10*(i-8), 5th arg 8). The attach is
// RE-READ from the table before every setSprAttach; the txm word is
// RE-READ before every getTxmDatHead; the loop-1 slot word is RE-READ
// before the +0x20 store.
//
// The exact 47-operation happy-path sequence locked here:
//   1.  cancelSprAttach(&slot[-2])      0x20d914
//   2.  cancelSprMove(&slot[-1])        0x20db1c
//   3-6. cancelSprite(slot 0..3)        0x1b15cc  (slots 4..9 null: skipped)
//   7.  entrySprAttachID(-1,0x26c,6,0xb) 0x20d89c
//   8.  entrySprMoveSlowdown(att,att+4,w0,w1,0.2f) 0x20da18
//   9-32. i = 0..5: getTxmDatHead(txm,0x2c), entryFastSprite, getRand(10),
//          setSprAttach(att, i, sp, 0x23*i, 0)
//   33-35. getTxmDatHead(txm,0x29), entryFastSprite,
//          setSprAttach(att, 6, sp6, 0xca, 0x1e)
//   36-38. getTxmDatHead(txm,0x2a), entryFastSprite,
//          setSprAttach(att, 7, sp7, 0xb8, 8)
//   39-47. i = 8..0xa: getTxmDatHead(txm,0x2a), entryFastSprite,
//          setSprAttach(att, i, sp, 0xea-0x10*(i-8), 8)
//
// Phase 1 drives the full happy path (4 non-null cleanup slots, getRand = 7)
// and locks the 47-call sequence plus the exact end state of the table, the
// _regsprite and every sprite's +0x20/+0x28 words (including the ABSENCE of
// any +0x20/+0x28 write on the slot-6 sprite). Phase 2 is the null-txm /
// all-null-slots control (43 calls, every getTxmDatHead dat arg null).
// Phase 3 is the unbound-function-seams control (0 calls, the plain stores
// still happen with null values). Phase 4 is the null-table gate (0 calls,
// nothing touched).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/init_score.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation log ────────────────────────────────────────────────────────────
enum {
    OP_CANCEL_ATTACH = 1,  // cancelSprAttach(p1)
    OP_CANCEL_MOVE,        // cancelSprMove(p1)
    OP_CANCEL_SPRITE,      // cancelSprite(p1)
    OP_ATTACH_ID,          // entrySprAttachID(i1, i2, i3, i4)
    OP_MOVE_SLOW,          // entrySprMoveSlowdown(p1, p2, i1, i2, f1)
    OP_GET_TXM,            // getTxmDatHead(p1, i1)
    OP_FAST_SPRITE,        // entryFastSprite(p1, p2, p3)
    OP_GET_RAND,           // getRand(i1)
    OP_SET_ATTACH,         // setSprAttach(p1, i1, p2, i2, i3)
};

struct Op {
    int kind;
    void* p1, *p2, *p3;
    int i1, i2, i3, i4;
    float f1;
};
static Op g_log[64];
static int g_nops = 0;
static void logOp(const Op& o) {
    if (g_nops < 64) g_log[g_nops++] = o;
    (void)o;
}
static void resetLog() {
    std::memset(g_log, 0, sizeof(g_log));
    g_nops = 0;
}

// ── Fixtures (all below 4GB: the table pointer words are 32-bit) ─────────────
static uint8_t* g_lo = nullptr;
static uint32_t* g_tbl;      // +0x0000 score table (0x80)
static uint32_t* g_txm;      // +0x0080 gamespman+4 word
static uint32_t* g_regsp;    // +0x0090 _regsprite
static uint8_t* g_attach;    // +0x00b0
static uint8_t* g_move;      // +0x00f0
static uint8_t* g_spr[11];   // +0x0130 (11 * 0x40)
static uint8_t* g_cancel[10];  // +0x03b0 (10 * 0x20)
static uint8_t* g_head;      // +0x04f0 (4 * 0x10)

static int g_randVal = 7;
static int g_sprIdx = 0;

// ── Fake seams ───────────────────────────────────────────────────────────────
static void fCancelAttach(void** p) { logOp({OP_CANCEL_ATTACH, p}); }
static void fCancelMove(void** p) { logOp({OP_CANCEL_MOVE, p}); }
static void fCancelSprite(void** p) { logOp({OP_CANCEL_SPRITE, p}); }
static void* fAttachId(int a, int b, int c, int d) {
    logOp({OP_ATTACH_ID, nullptr, nullptr, nullptr, a, b, c, d});
    return reinterpret_cast<void*>(g_attach);
}
static void* fMoveSlow(void* p1, void* p2, int a, int b, float f) {
    logOp({OP_MOVE_SLOW, p1, p2, nullptr, a, b, 0, 0, f});
    return reinterpret_cast<void*>(g_move);
}
static void* fGetTxm(void* dat, int id) {
    logOp({OP_GET_TXM, dat, nullptr, nullptr, id});
    return reinterpret_cast<void*>(g_head + (id % 4) * 0x10);
}
static void* fFastSprite(void* hwin, void* head, void* regsp) {
    logOp({OP_FAST_SPRITE, hwin, head, regsp});
    return reinterpret_cast<void*>(g_spr[g_sprIdx++]);
}
static int fGetRand(int n) {
    logOp({OP_GET_RAND, nullptr, nullptr, nullptr, n});
    return g_randVal;
}
static void fSetAttach(void* attach, int i, void* sp, int a, int b) {
    logOp({OP_SET_ATTACH, attach, sp, nullptr, i, a, b});
}

static void bindAll() {
    namespace is = init_score_detail;
    is::bindCancelSprAttach(fCancelAttach);
    is::bindCancelSprMove(fCancelMove);
    is::bindCancelSprite(fCancelSprite);
    is::bindEntrySprAttachId(fAttachId);
    is::bindEntrySprMoveSlowdown(fMoveSlow);
    is::bindGetTxmDatHead(fGetTxm);
    is::bindEntryFastSprite(fFastSprite);
    is::bindGetRand(fGetRand);
    is::bindSetSprAttach(fSetAttach);
    is::p_scoreTable = g_tbl;
    is::p_scoreTxm = g_txm;
    is::p_scoreRegSprite = g_regsp;
}

static void unbindAllFns() {
    namespace is = init_score_detail;
    is::bindCancelSprAttach(nullptr);
    is::bindCancelSprMove(nullptr);
    is::bindCancelSprite(nullptr);
    is::bindEntrySprAttachId(nullptr);
    is::bindEntrySprMoveSlowdown(nullptr);
    is::bindGetTxmDatHead(nullptr);
    is::bindEntryFastSprite(nullptr);
    is::bindGetRand(nullptr);
    is::bindSetSprAttach(nullptr);
}

static void layout(uint8_t* lo) {
    g_lo = lo;
    g_tbl = reinterpret_cast<uint32_t*>(lo);
    g_txm = reinterpret_cast<uint32_t*>(lo + 0x80);
    g_regsp = reinterpret_cast<uint32_t*>(lo + 0x90);
    g_attach = lo + 0xb0;
    g_move = lo + 0xf0;
    for (int i = 0; i < 11; ++i) g_spr[i] = lo + 0x130 + i * 0x40;
    for (int i = 0; i < 10; ++i) g_cancel[i] = lo + 0x3b0 + i * 0x20;
    g_head = lo + 0x4f0;
}

// ── Phases ───────────────────────────────────────────────────────────────────
static void phase1_happyPath() {
    namespace is = init_score_detail;
    std::memset(g_lo, 0, 0x530);
    // Preset: 4 non-null cleanup slots, the attach words, the txm word,
    // the _regsprite sentinel, and the slot-6 sprite pattern (which must
    // stay untouched).
    for (int i = 0; i < 4; ++i)
        g_tbl[11 + i] = static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(g_cancel[i]));
    *reinterpret_cast<uint32_t*>(g_attach) = 0x11111111;
    *reinterpret_cast<uint32_t*>(g_attach + 4) = 0x22222222;
    *g_txm = 0x40404040;
    for (int i = 0; i < 8; ++i) g_regsp[i] = 0x55555555;
    for (int i = 0; i < 12; ++i)
        *reinterpret_cast<uint32_t*>(g_spr[6] + i * 4) = 0xdeadbeef;
    g_randVal = 7;
    g_sprIdx = 0;
    resetLog();
    bindAll();

    impl_initScore();

    CHECK(g_nops == 47, "happy path: 47 ops");
    // 1-2: the two cancel calls (slot addresses).
    CHECK(g_log[0].kind == OP_CANCEL_ATTACH &&
              g_log[0].p1 == reinterpret_cast<void*>(g_tbl + 9),
          "op1 cancelSprAttach(&0x6d4d94)");
    CHECK(g_log[1].kind == OP_CANCEL_MOVE &&
              g_log[1].p1 == reinterpret_cast<void*>(g_tbl + 10),
          "op2 cancelSprMove(&0x6d4d98)");
    // 3-6: cancelSprite on the 4 non-null slots only.
    for (int i = 0; i < 4; ++i)
        CHECK(g_log[2 + i].kind == OP_CANCEL_SPRITE &&
                  g_log[2 + i].p1 == reinterpret_cast<void*>(g_tbl + 11 + i),
              "cancelSprite walk");
    // 7-8: the attach claim + the slowdown move.
    CHECK(g_log[6].kind == OP_ATTACH_ID && g_log[6].i1 == -1 &&
              g_log[6].i2 == 0x26c && g_log[6].i3 == 6 && g_log[6].i4 == 0xb,
          "entrySprAttachID(-1, 0x26c, 6, 0xb)");
    CHECK(g_log[7].kind == OP_MOVE_SLOW &&
              g_log[7].p1 == reinterpret_cast<void*>(g_attach) &&
              g_log[7].p2 == reinterpret_cast<void*>(g_attach + 4) &&
              g_log[7].i1 == 0x11111111 && g_log[7].i2 == 0x22222222 &&
              g_log[7].f1 == 0.2f,
          "entrySprMoveSlowdown(attach, attach+4, w0, w1, 0.2f)");
    // 9-32: loop 1, i = 0..5.
    for (int i = 0; i < 6; ++i) {
        int idx = 8 + 4 * i;
        CHECK(g_log[idx].kind == OP_GET_TXM &&
                  g_log[idx].p1 == reinterpret_cast<void*>(0x40404040u) &&
                  g_log[idx].i1 == 0x2c,
              "loop1 getTxmDatHead(*(0x6d4b98), 0x2c)");
        CHECK(g_log[idx + 1].kind == OP_FAST_SPRITE &&
                  g_log[idx + 1].p1 == nullptr &&
                  g_log[idx + 1].p2 == reinterpret_cast<void*>(g_head + 0x2c % 4 * 0x10) &&
                  g_log[idx + 1].p3 == reinterpret_cast<void*>(g_regsp),
              "loop1 entryFastSprite(0, head, &regsp)");
        CHECK(g_log[idx + 2].kind == OP_GET_RAND && g_log[idx + 2].i1 == 10,
              "loop1 getRand(10)");
        CHECK(g_log[idx + 3].kind == OP_SET_ATTACH &&
                  g_log[idx + 3].p1 == reinterpret_cast<void*>(g_attach) &&
                  g_log[idx + 3].i1 == i &&
                  g_log[idx + 3].p2 == reinterpret_cast<void*>(g_spr[i]) &&
                  g_log[idx + 3].i2 == 0x23 * i && g_log[idx + 3].i3 == 0,
              "loop1 setSprAttach(attach, i, sp, 0x23*i, 0)");
    }
    // 33-35: slot 6 (txm id 0x29).
    CHECK(g_log[32].kind == OP_GET_TXM && g_log[32].i1 == 0x29 &&
              g_log[33].kind == OP_FAST_SPRITE &&
              g_log[33].p2 == reinterpret_cast<void*>(g_head + 0x29 % 4 * 0x10) &&
              g_log[34].kind == OP_SET_ATTACH &&
              g_log[34].p1 == reinterpret_cast<void*>(g_attach) &&
              g_log[34].i1 == 6 &&
              g_log[34].p2 == reinterpret_cast<void*>(g_spr[6]) &&
              g_log[34].i2 == 0xca && g_log[34].i3 == 0x1e,
          "slot6 getTxm/fast/setSprAttach(6, 0xca, 0x1e)");
    // 36-38: slot 7 (txm id 0x2a).
    CHECK(g_log[35].kind == OP_GET_TXM && g_log[35].i1 == 0x2a &&
              g_log[36].kind == OP_FAST_SPRITE &&
              g_log[36].p2 == reinterpret_cast<void*>(g_head + 0x2a % 4 * 0x10) &&
              g_log[37].kind == OP_SET_ATTACH &&
              g_log[37].p1 == reinterpret_cast<void*>(g_attach) &&
              g_log[37].i1 == 7 &&
              g_log[37].p2 == reinterpret_cast<void*>(g_spr[7]) &&
              g_log[37].i2 == 0xb8 && g_log[37].i3 == 8,
          "slot7 getTxm/fast/setSprAttach(7, 0xb8, 8)");
    // 39-47: loop 2, i = 8..0xa.
    for (int i = 8; i <= 0xa; ++i) {
        int idx = 38 + 3 * (i - 8);
        CHECK(g_log[idx].kind == OP_GET_TXM && g_log[idx].i1 == 0x2a &&
                  g_log[idx + 1].kind == OP_FAST_SPRITE &&
                  g_log[idx + 1].p2 ==
                      reinterpret_cast<void*>(g_head + 0x2a % 4 * 0x10) &&
                  g_log[idx + 2].kind == OP_SET_ATTACH &&
                  g_log[idx + 2].p1 == reinterpret_cast<void*>(g_attach) &&
                  g_log[idx + 2].i1 == i &&
                  g_log[idx + 2].p2 ==
                      reinterpret_cast<void*>(g_spr[i]) &&
                  g_log[idx + 2].i2 == 0xea - 0x10 * (i - 8) &&
                  g_log[idx + 2].i3 == 8,
              "loop2 getTxm/fast/setSprAttach(i, j, 8)");
    }
    // The table end state (all 32-bit word round-trips).
    CHECK(g_tbl[0] == 1, "score = 1");
    CHECK(g_tbl[1] == 0, "+0x04 = 0");
    CHECK(g_tbl[2] == 0, "+0x08 = 0");
    CHECK(g_tbl[6] == 0, "+0x18 = 0");
    CHECK(g_tbl[22] == 0xb, "limit (+0x58) = 0xb");
    CHECK(g_tbl[9] == static_cast<uint32_t>(
                          reinterpret_cast<uintptr_t>(g_attach)),
          "attach slot = attach");
    CHECK(g_tbl[10] == static_cast<uint32_t>(
                           reinterpret_cast<uintptr_t>(g_move)),
          "move slot = move");
    for (int i = 0; i < 6; ++i)
        CHECK(g_tbl[11 + i] == static_cast<uint32_t>(
                                   reinterpret_cast<uintptr_t>(g_spr[i])),
              "slots 0..5 = the six 0x2c sprites");
    CHECK(g_tbl[17] == static_cast<uint32_t>(
                           reinterpret_cast<uintptr_t>(g_spr[6])),
          "slot 6 = the 0x29 sprite");
    CHECK(g_tbl[18] == static_cast<uint32_t>(
                           reinterpret_cast<uintptr_t>(g_spr[7])),
          "slot 7 = the first 0x2a sprite");
    for (int i = 8; i <= 0xa; ++i)
        CHECK(g_tbl[11 + i] == static_cast<uint32_t>(
                                   reinterpret_cast<uintptr_t>(g_spr[i])),
              "slots 8..0xa = the 0x2a sprites");
    // The _regsprite seed.
    CHECK(g_regsp[0] == 0 && g_regsp[1] == 0x41, "regsp w0 = 0, w1 = 0x41");
    // Sprite field writes.
    for (int i = 0; i < 6; ++i) {
        CHECK(*reinterpret_cast<uint32_t*>(g_spr[i] + 0x28) == 0xe0,
              "loop1 sp +0x28 = getRand(10) << 5 = 0xe0");
        CHECK(*reinterpret_cast<uint32_t*>(g_spr[i] + 0x20) == 0x20,
              "loop1 sp +0x20 = 0x20");
    }
    // Slot 6: NO +0x20/+0x28 writes (the pattern stays).
    CHECK(*reinterpret_cast<uint32_t*>(g_spr[6] + 0x28) == 0xdeadbeef &&
              *reinterpret_cast<uint32_t*>(g_spr[6] + 0x20) == 0xdeadbeef,
          "slot6 sp +0x20/+0x28 untouched");
    CHECK(*reinterpret_cast<uint32_t*>(g_spr[7] + 0x28) == 0xf0 &&
              *reinterpret_cast<uint32_t*>(g_spr[7] + 0x20) == 0x18,
          "slot7 sp +0x28 = 0xf0, +0x20 = 0x18");
    for (int i = 8; i <= 0xa; ++i) {
        CHECK(*reinterpret_cast<uint32_t*>(g_spr[i] + 0x28) == 0xc0 &&
                  *reinterpret_cast<uint32_t*>(g_spr[i] + 0x20) == 0x18,
              "loop2 sp +0x28 = 0xc0, +0x20 = 0x18");
    }
}

static void phase2_nullTxmNullSlots() {
    namespace is = init_score_detail;
    std::memset(g_lo, 0, 0x530);
    *g_txm = 0x40404040;
    g_sprIdx = 0;
    resetLog();
    bindAll();
    is::p_scoreTxm = nullptr;  // the txm word seam unbound -> reads 0

    impl_initScore();

    CHECK(g_nops == 43, "null-txm: 43 ops (no cancelSprite)");
    CHECK(g_log[0].kind == OP_CANCEL_ATTACH &&
              g_log[1].kind == OP_CANCEL_MOVE,
          "the two cancel calls still first");
    CHECK(g_log[2].kind == OP_ATTACH_ID && g_log[3].kind == OP_MOVE_SLOW,
          "no cancelSprite op (all slots null)");
    int nGetTxm = 0;
    for (int i = 0; i < g_nops; ++i)
        if (g_log[i].kind == OP_GET_TXM) {
            ++nGetTxm;
            CHECK(g_log[i].p1 == nullptr, "getTxmDatHead dat arg null");
        }
    CHECK(nGetTxm == 11, "11 getTxmDatHead calls");
    // The plain stores still happen.
    CHECK(g_tbl[0] == 1 && g_tbl[22] == 0xb && g_tbl[9] != 0,
          "table stores with the bound seams");
}

static void phase3_unboundSeams() {
    namespace is = init_score_detail;
    std::memset(g_lo, 0, 0x530);
    *g_txm = 0x40404040;
    for (int i = 0; i < 8; ++i) g_regsp[i] = 0x55555555;
    resetLog();
    bindAll();
    unbindAllFns();

    impl_initScore();

    CHECK(g_nops == 0, "unbound seams: 0 ops");
    CHECK(g_tbl[0] == 1, "score = 1 (plain store)");
    CHECK(g_tbl[22] == 0xb, "limit = 0xb (plain store)");
    CHECK(g_tbl[1] == 0 && g_tbl[2] == 0 && g_tbl[6] == 0,
          "the zero words (plain stores)");
    CHECK(g_tbl[9] == 0 && g_tbl[10] == 0,
          "attach/move slots stored null (unbound returns)");
    int anySlot = 0;
    for (int i = 0; i < 10; ++i) anySlot |= g_tbl[11 + i];
    CHECK(anySlot == 0, "all 10 slots stored null");
    CHECK(g_regsp[0] == 0 && g_regsp[1] == 0x41,
          "the _regsprite seed still happens");
}

static void phase4_nullTable() {
    namespace is = init_score_detail;
    std::memset(g_lo, 0, 0x530);
    for (int i = 0; i < 0x530 / 4; ++i)
        g_tbl[i] = 0x55555555;  // the whole region as sentinels
    for (int i = 0; i < 8; ++i) g_regsp[i] = 0x77777777;
    resetLog();
    bindAll();
    is::p_scoreTable = nullptr;  // the gate

    impl_initScore();

    CHECK(g_nops == 0, "null table: 0 ops");
    CHECK(g_tbl[0] == 0x55555555 && g_tbl[22] == 0x55555555,
          "the table untouched");
    CHECK(g_regsp[0] == 0x77777777 && g_regsp[1] == 0x77777777,
          "the _regsprite untouched");
}

int main() {
    void* lo = mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    layout(reinterpret_cast<uint8_t*>(lo));

    phase4_nullTable();
    phase1_happyPath();
    phase2_nullTxmNullSlots();
    phase3_unboundSeams();

    if (failures == 0) std::printf("PASS (all phases)\n");
    return failures;
}
