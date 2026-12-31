// Locks the initScoresubj (0x1d6cc1) port against the disassembly.
//
// initScoresubj is the scoresubj SoA queue rebuild (88 instructions,
// 0x1d6cc0-0x1d6de4): a 23-iteration cleanup walk (k = 0..22 — the end
// 0x6d5008 == &recA[23] EXCLUDES slot 23) that, per non-null recA[k], does
// cancelSprite(&recA[k]), cancelSprMove(&moveA[k]), cancelSprite(&recB[k]),
// cancelSprMove(&moveB[k]), state[k] = 0; stamps count (0x6d506c) = 0x18
// and done24 (0x6d5070) = 0; then for k = 0..23: regsp w1 = 0x50, regsp
// w4/w5 = {0x00808080, 0} (the vstr.64 d8 bit copy), head =
// getTxmDatHead(*(0x6d4b94), 0x2f), recA[k] = entryFastSprite(0, head,
// &regsp), regsp w1 = 0x51, regsp w4/w5 = {0x20202020, 0} (the strd), head2
// = getTxmDatHead(RE-READ, 0x2f), recB[k] = entryFastSprite(0, head2,
// &regsp), moveA[k] = entrySprMoveSlowdown(RE-READ recA[k]+0x18, +0x1c,
// -0x21, -0x21, 0.2f), moveB[k] = entrySprMoveSlowdown(RE-READ recB[k]
// +0x18, +0x1c, -0x1d, -0x1d, 0.2f), state[k] = 1, fade[k] = 0,
// decay[k] = 0.
//
// The exact 156-operation happy-path sequence locked here:
//   1-12.  the cleanup: k = 0, 13, 22 (the 3 preset non-null recA slots)
//          -> 4 cancels each, in that order; NOTHING for slot 23.
//   13-156. k = 0..23: getTxmDatHead(txm, 0x2f), entryFastSprite,
//           getTxmDatHead(txm, 0x2f), entryFastSprite,
//           entrySprMoveSlowdown(spA+0x18, spA+0x1c, -0x21, -0x21, 0.2f),
//           entrySprMoveSlowdown(spB+0x18, spB+0x1c, -0x1d, -0x1d, 0.2f)
//
// Phase 1 drives the full happy path (3 non-null cleanup slots including
// slot 23 as the negative control) and locks the 156-call sequence plus
// the exact end state of all 24 SoA fields, count/done24 and the final
// _regsprite words. Phase 2 is the all-null control (144 calls, zero
// cancels). Phase 3 is the unbound-function-seams control (0 calls, the
// plain stores still happen). Phase 4 is the null-base gate (0 calls,
// nothing touched).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/init_scoresubj.h"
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
    OP_CANCEL_SPRITE = 1,  // cancelSprite(p1)
    OP_CANCEL_MOVE,        // cancelSprMove(p1)
    OP_GET_TXM,            // getTxmDatHead(p1, i1)
    OP_FAST_SPRITE,        // entryFastSprite(p1, p2, p3)
    OP_MOVE_SLOW,          // entrySprMoveSlowdown(p1, p2, i1, i2, f1)
};

struct Op {
    int kind;
    void* p1, *p2, *p3;
    int i1, i2, i3, i4;
    float f1;
};
static Op g_log[256];
static int g_nops = 0;
static void logOp(const Op& o) {
    if (g_nops < 256) g_log[g_nops++] = o;
    (void)o;
}
static void resetLog() {
    std::memset(g_log, 0, sizeof(g_log));
    g_nops = 0;
}

// ── Fixtures (all below 4GB: the SoA pointer words are 32-bit) ───────────────
static uint8_t* g_lo = nullptr;
static uint32_t* g_sa;        // +0x0000 the SoA (0x400 = 256 words)
static uint8_t* g_sprA[24];   // +0x0400 (24 * 0x40)
static uint8_t* g_sprB[24];   // +0x0a00 (24 * 0x40)
static uint8_t* g_movA[24];   // +0x1000 (24 * 0x20)
static uint8_t* g_movB[24];   // +0x1300 (24 * 0x20)
static uint8_t* g_oldA[24];   // +0x1600 (24 * 0x20) the preset recA values
static uint8_t* g_oldB[24];   // +0x1900 (24 * 0x20)
static uint32_t* g_txm;       // +0x1c00 gamespman word 0
static uint32_t* g_regsp;     // +0x1c10 _regsprite
static uint8_t* g_head;       // +0x1c30 (4 * 0x10)

static int g_gtxCalls = 0;
static int g_fsCalls = 0;
static int g_msCalls = 0;

// ── Fake seams ───────────────────────────────────────────────────────────────
static void fCancelSprite(void** p) { logOp({OP_CANCEL_SPRITE, p}); }
static void fCancelMove(void** p) { logOp({OP_CANCEL_MOVE, p}); }
static void* fGetTxm(void* dat, int id) {
    logOp({OP_GET_TXM, dat, nullptr, nullptr, id});
    return reinterpret_cast<void*>(g_head + (g_gtxCalls++ % 4) * 0x10);
}
static void* fFastSprite(void* hwin, void* head, void* regsp) {
    logOp({OP_FAST_SPRITE, hwin, head, regsp});
    int k = g_fsCalls++;
    return reinterpret_cast<void*>((k % 2) == 0 ? g_sprA[k / 2]
                                                : g_sprB[k / 2]);
}
static void* fMoveSlow(void* p1, void* p2, int a, int b, float f) {
    logOp({OP_MOVE_SLOW, p1, p2, nullptr, a, b, 0, 0, f});
    int k = g_msCalls++;
    return reinterpret_cast<void*>((k % 2) == 0 ? g_movA[k / 2]
                                                : g_movB[k / 2]);
}

static void bindAll() {
    namespace ss = init_scoresubj_detail;
    ss::bindCancelSprite(fCancelSprite);
    ss::bindCancelSprMove(fCancelMove);
    ss::bindGetTxmDatHead(fGetTxm);
    ss::bindEntryFastSprite(fFastSprite);
    ss::bindEntrySprMoveSlowdown(fMoveSlow);
    ss::p_scoresubj = g_sa;
    ss::p_subjTxm = g_txm;
    ss::p_subjRegSprite = g_regsp;
}

static void unbindAllFns() {
    namespace ss = init_scoresubj_detail;
    ss::bindCancelSprite(nullptr);
    ss::bindCancelSprMove(nullptr);
    ss::bindGetTxmDatHead(nullptr);
    ss::bindEntryFastSprite(nullptr);
    ss::bindEntrySprMoveSlowdown(nullptr);
}

static void layout(uint8_t* lo) {
    g_lo = lo;
    g_sa = reinterpret_cast<uint32_t*>(lo);
    for (int k = 0; k < 24; ++k) {
        g_sprA[k] = lo + 0x400 + k * 0x40;
        g_sprB[k] = lo + 0xa00 + k * 0x40;
        g_movA[k] = lo + 0x1000 + k * 0x20;
        g_movB[k] = lo + 0x1300 + k * 0x20;
        g_oldA[k] = lo + 0x1600 + k * 0x20;
        g_oldB[k] = lo + 0x1900 + k * 0x20;
    }
    g_txm = reinterpret_cast<uint32_t*>(lo + 0x1c00);
    g_regsp = reinterpret_cast<uint32_t*>(lo + 0x1c10);
    g_head = lo + 0x1c30;
}

// ── Phases ───────────────────────────────────────────────────────────────────
static void phase1_happyPath() {
    namespace ss = init_scoresubj_detail;
    std::memset(g_lo, 0, 0x2000);
    // State/count sentinels (the main loop must overwrite state/count, not
    // the others).
    for (int k = 0; k < 24; ++k) g_sa[k] = 0x55;
    g_sa[168] = 0x55;  // count
    g_sa[169] = 0x55;  // done24
    // 3 non-null recA slots (the cleanup triggers) + slot 23 (the negative
    // control: the 23-iteration walk must NOT touch it).
    g_sa[120 + 0] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[0]));
    g_sa[120 + 13] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[1]));
    g_sa[120 + 22] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[2]));
    g_sa[120 + 23] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[3]));
    *g_txm = 0x50505050;
    for (int i = 0; i < 8; ++i) g_regsp[i] = 0x55555555;
    g_gtxCalls = g_fsCalls = g_msCalls = 0;
    resetLog();
    bindAll();

    impl_initScoresubj();

    CHECK(g_nops == 156, "happy path: 156 ops (12 cleanup + 144 main)");
    // 1-12: the cleanup walk, k = 0, 13, 22 (slot 23 excluded).
    int ci = 0;
    int ck[] = {0, 13, 22};
    for (int c = 0; c < 3; ++c) {
        int k = ck[c];
        CHECK(g_log[ci + 0].kind == OP_CANCEL_SPRITE &&
                  g_log[ci + 0].p1 == reinterpret_cast<void*>(g_sa + 120 + k),
              "cleanup cancelSprite(&recA[k])");
        CHECK(g_log[ci + 1].kind == OP_CANCEL_MOVE &&
                  g_log[ci + 1].p1 == reinterpret_cast<void*>(g_sa + 72 + k),
              "cleanup cancelSprMove(&moveA[k])");
        CHECK(g_log[ci + 2].kind == OP_CANCEL_SPRITE &&
                  g_log[ci + 2].p1 == reinterpret_cast<void*>(g_sa + 144 + k),
              "cleanup cancelSprite(&recB[k])");
        CHECK(g_log[ci + 3].kind == OP_CANCEL_MOVE &&
                  g_log[ci + 3].p1 == reinterpret_cast<void*>(g_sa + 96 + k),
              "cleanup cancelSprMove(&moveB[k])");
        ci += 4;
    }
    // 13-156: the init loop, k = 0..23.
    for (int k = 0; k < 24; ++k) {
        int idx = 12 + 6 * k;
        CHECK(g_log[idx + 0].kind == OP_GET_TXM &&
                  g_log[idx + 0].p1 == reinterpret_cast<void*>(0x50505050u) &&
                  g_log[idx + 0].i1 == 0x2f,
              "init getTxmDatHead(*(0x6d4b94), 0x2f)");
        CHECK(g_log[idx + 1].kind == OP_FAST_SPRITE &&
                  g_log[idx + 1].p1 == nullptr &&
                  g_log[idx + 1].p2 ==
                      reinterpret_cast<void*>(g_head + (2 * k % 4) * 0x10) &&
                  g_log[idx + 1].p3 == reinterpret_cast<void*>(g_regsp),
              "init entryFastSprite(spA)");
        CHECK(g_log[idx + 2].kind == OP_GET_TXM &&
                  g_log[idx + 2].p1 == reinterpret_cast<void*>(0x50505050u) &&
                  g_log[idx + 2].i1 == 0x2f,
              "init getTxmDatHead RE-READ");
        CHECK(g_log[idx + 3].kind == OP_FAST_SPRITE &&
                  g_log[idx + 3].p2 ==
                      reinterpret_cast<void*>(g_head + ((2 * k + 1) % 4) * 0x10) &&
                  g_log[idx + 3].p3 == reinterpret_cast<void*>(g_regsp),
              "init entryFastSprite(spB)");
        CHECK(g_log[idx + 4].kind == OP_MOVE_SLOW &&
                  g_log[idx + 4].p1 ==
                      reinterpret_cast<void*>(g_sprA[k] + 0x18) &&
                  g_log[idx + 4].p2 ==
                      reinterpret_cast<void*>(g_sprA[k] + 0x1c) &&
                  g_log[idx + 4].i1 == -0x21 && g_log[idx + 4].i2 == -0x21 &&
                  g_log[idx + 4].f1 == 0.2f,
              "init entrySprMoveSlowdown(spA, -0x21, -0x21, 0.2f)");
        CHECK(g_log[idx + 5].kind == OP_MOVE_SLOW &&
                  g_log[idx + 5].p1 ==
                      reinterpret_cast<void*>(g_sprB[k] + 0x18) &&
                  g_log[idx + 5].p2 ==
                      reinterpret_cast<void*>(g_sprB[k] + 0x1c) &&
                  g_log[idx + 5].i1 == -0x1d && g_log[idx + 5].i2 == -0x1d &&
                  g_log[idx + 5].f1 == 0.2f,
              "init entrySprMoveSlowdown(spB, -0x1d, -0x1d, 0.2f)");
    }
    // The SoA end state: all 24 fields + count/done24.
    CHECK(g_sa[168] == 0x18, "count = 0x18");
    CHECK(g_sa[169] == 0, "done24 = 0");
    for (int k = 0; k < 24; ++k) {
        CHECK(g_sa[k] == 1, "state[k] = 1");
        CHECK(g_sa[24 + k] == 0, "fade[k] = 0");
        CHECK(g_sa[48 + k] == 0, "decay[k] = 0");
        CHECK(g_sa[72 + k] == static_cast<uint32_t>(
                                  reinterpret_cast<uintptr_t>(g_movA[k])),
              "moveA[k]");
        CHECK(g_sa[96 + k] == static_cast<uint32_t>(
                                  reinterpret_cast<uintptr_t>(g_movB[k])),
              "moveB[k]");
        CHECK(g_sa[120 + k] == static_cast<uint32_t>(
                                   reinterpret_cast<uintptr_t>(g_sprA[k])),
              "recA[k]");
        CHECK(g_sa[144 + k] == static_cast<uint32_t>(
                                   reinterpret_cast<uintptr_t>(g_sprB[k])),
              "recB[k]");
    }
    // The final _regsprite words (the last iteration's writes).
    CHECK(g_regsp[1] == 0x51, "regsp w1 = 0x51 (final)");
    CHECK(g_regsp[4] == 0x20202020 && g_regsp[5] == 0,
          "regsp w4/w5 = {0x20202020, 0} (final)");
}

static void phase2_allNull() {
    namespace ss = init_scoresubj_detail;
    std::memset(g_lo, 0, 0x2000);
    *g_txm = 0x50505050;
    g_gtxCalls = g_fsCalls = g_msCalls = 0;
    resetLog();
    bindAll();

    impl_initScoresubj();

    CHECK(g_nops == 144, "all-null: 144 ops (zero cancels)");
    CHECK(g_log[0].kind == OP_GET_TXM, "no cleanup ops (op0 is the main loop)");
    int nCancel = 0;
    for (int i = 0; i < g_nops; ++i)
        if (g_log[i].kind == OP_CANCEL_SPRITE ||
            g_log[i].kind == OP_CANCEL_MOVE)
            ++nCancel;
    CHECK(nCancel == 0, "no cancel calls at all");
    CHECK(g_sa[168] == 0x18 && g_sa[169] == 0, "count/done24 still stamped");
    int allState1 = 1;
    for (int k = 0; k < 24; ++k) allState1 = allState1 && g_sa[k] == 1;
    CHECK(allState1, "all state[k] = 1");
}

static void phase3_unboundSeams() {
    namespace ss = init_scoresubj_detail;
    std::memset(g_lo, 0, 0x2000);
    *g_txm = 0x50505050;
    for (int i = 0; i < 8; ++i) g_regsp[i] = 0x55555555;
    resetLog();
    bindAll();
    unbindAllFns();

    impl_initScoresubj();

    CHECK(g_nops == 0, "unbound seams: 0 ops");
    CHECK(g_sa[168] == 0x18 && g_sa[169] == 0,
          "count/done24 plain stores still happen");
    int ok = 1;
    for (int k = 0; k < 24; ++k)
        ok = ok && g_sa[k] == 1 && g_sa[24 + k] == 0 && g_sa[48 + k] == 0 &&
             g_sa[72 + k] == 0 && g_sa[96 + k] == 0 &&
             g_sa[120 + k] == 0 && g_sa[144 + k] == 0;
    CHECK(ok, "state/fade/decay = 1/0/0, the pointer words stored null");
    CHECK(g_regsp[1] == 0x51 && g_regsp[4] == 0x20202020 && g_regsp[5] == 0,
          "the _regsprite writes still happen");
}

static void phase4_nullBase() {
    namespace ss = init_scoresubj_detail;
    std::memset(g_lo, 0, 0x2000);
    for (int i = 0; i < 0x2000 / 4; ++i)
        g_sa[i] = 0x77777777;  // the whole region as sentinels
    resetLog();
    bindAll();
    ss::p_scoresubj = nullptr;  // the gate

    impl_initScoresubj();

    CHECK(g_nops == 0, "null base: 0 ops");
    CHECK(g_sa[0] == 0x77777777 && g_sa[168] == 0x77777777,
          "the SoA untouched");
}

int main() {
    void* lo = mmap(nullptr, 0x4000, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    layout(reinterpret_cast<uint8_t*>(lo));

    phase4_nullBase();
    phase1_happyPath();
    phase2_allNull();
    phase3_unboundSeams();

    if (failures == 0) std::printf("PASS (all phases)\n");
    return failures;
}
