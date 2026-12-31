// Locks the freeScoresubj (0x1d6fa1) port against the disassembly.
//
// freeScoresubj is the scoresubj SoA queue teardown (22 instructions,
// 0x1d6fa0-0x1d6fe2): a single 23-iteration walk (k = 0..22 — the end
// 0x6d5008 == &recA[23] EXCLUDES slot 23) that, for every slot whose recA
// word is non-null, does cancelSprite(&recA[k]), cancelSprMove(&moveA[k]),
// cancelSprite(&recB[k]), cancelSprMove(&moveB[k]), state[k] = 0. Nothing
// else: no count/done24 stamps, no rebuild, no _regsprite.
//
// The exact 12-operation happy-path sequence locked here (3 preset
// non-null recA slots at k = 0, 7, 22, plus a non-null recA[23] negative
// control the walk must not reach):
//   1-4.   k = 0:  cancelSprite(&recA), cancelSprMove(&moveA),
//                 cancelSprite(&recB), cancelSprMove(&moveB)
//   5-8.   k = 7:  same four
//   9-12.  k = 22: same four
// and the end state: state[0] = state[7] = state[22] = 0, every other
// state word (21 of them, including state[23]) untouched, count/done24
// untouched.
//
// Phase 1 drives the happy path. Phase 2 is the unbound-seams control
// (0 calls, but the state[k] = 0 plain stores still happen for the
// non-null slots). Phase 3 is the all-null control (0 calls, zero stores).
// Phase 4 is the null-base gate (0 calls, nothing touched).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/free_scoresubj.h"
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
};

struct Op {
    int kind;
    void* p1, *p2, *p3;
};
static Op g_log[32];
static int g_nops = 0;
static void logOp(const Op& o) {
    if (g_nops < 32) g_log[g_nops++] = o;
    (void)o;
}
static void resetLog() {
    std::memset(g_log, 0, sizeof(g_log));
    g_nops = 0;
}

// ── Fixtures (below 4GB: the SoA pointer words are 32-bit) ──────────────────
static uint8_t* g_lo = nullptr;
static uint32_t* g_sa;      // +0x0000 the SoA (0x400 = 256 words)
static uint8_t* g_oldA[8];  // +0x0400 (8 * 0x20) the preset recA values
static uint8_t* g_oldB[8];  // +0x0500 (8 * 0x20)

// ── Fake seams ───────────────────────────────────────────────────────────────
static void fCancelSprite(void** p) { logOp({OP_CANCEL_SPRITE, p}); }
static void fCancelMove(void** p) { logOp({OP_CANCEL_MOVE, p}); }

static void bindAll() {
    namespace fs = free_scoresubj_detail;
    fs::bindCancelSprite(fCancelSprite);
    fs::bindCancelSprMove(fCancelMove);
    fs::p_scoresubj = g_sa;
}

static void layout(uint8_t* lo) {
    g_lo = lo;
    g_sa = reinterpret_cast<uint32_t*>(lo);
    for (int k = 0; k < 8; ++k) {
        g_oldA[k] = lo + 0x400 + k * 0x20;
        g_oldB[k] = lo + 0x500 + k * 0x20;
    }
}

// ── Phases ───────────────────────────────────────────────────────────────────
static void phase1_happyPath() {
    std::memset(g_lo, 0, 0x600);
    // State/count sentinels (only state[0/7/22] may change).
    for (int k = 0; k < 24; ++k) g_sa[k] = 0x55;
    g_sa[168] = 0x55;  // count
    g_sa[169] = 0x55;  // done24
    // 3 non-null recA slots + slot 23 (the negative control: the 23-
    // iteration walk must NOT reach it).
    g_sa[120 + 0] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[0]));
    g_sa[120 + 7] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[1]));
    g_sa[120 + 22] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[2]));
    g_sa[120 + 23] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[3]));
    resetLog();
    bindAll();

    impl_freeScoresubj();

    CHECK(g_nops == 12, "happy path: 12 ops (3 slots x 4 cancels)");
    int ci = 0;
    int ck[] = {0, 7, 22};
    for (int c = 0; c < 3; ++c) {
        int k = ck[c];
        CHECK(g_log[ci + 0].kind == OP_CANCEL_SPRITE &&
                  g_log[ci + 0].p1 == reinterpret_cast<void*>(g_sa + 120 + k),
              "cancelSprite(&recA[k])");
        CHECK(g_log[ci + 1].kind == OP_CANCEL_MOVE &&
                  g_log[ci + 1].p1 == reinterpret_cast<void*>(g_sa + 72 + k),
              "cancelSprMove(&moveA[k])");
        CHECK(g_log[ci + 2].kind == OP_CANCEL_SPRITE &&
                  g_log[ci + 2].p1 == reinterpret_cast<void*>(g_sa + 144 + k),
              "cancelSprite(&recB[k])");
        CHECK(g_log[ci + 3].kind == OP_CANCEL_MOVE &&
                  g_log[ci + 3].p1 == reinterpret_cast<void*>(g_sa + 96 + k),
              "cancelSprMove(&moveB[k])");
        ci += 4;
    }
    // The state end state: 0 at the 3 slots, 0x55 everywhere else
    // (including state[23] — the walk excluded slot 23).
    CHECK(g_sa[0] == 0 && g_sa[7] == 0 && g_sa[22] == 0,
          "state[0/7/22] = 0");
    int untouched = 1;
    for (int k = 0; k < 24; ++k)
        if (k != 0 && k != 7 && k != 22) untouched = untouched && g_sa[k] == 0x55;
    CHECK(untouched, "the other 21 state words untouched (incl. state[23])");
    // count/done24 are NOT touched by freeScoresubj (unlike
    // initScoresubj).
    CHECK(g_sa[168] == 0x55 && g_sa[169] == 0x55,
          "count/done24 untouched");
}

static void phase2_unboundSeams() {
    namespace fs = free_scoresubj_detail;
    std::memset(g_lo, 0, 0x600);
    for (int k = 0; k < 24; ++k) g_sa[k] = 0x55;
    g_sa[120 + 0] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[0]));
    g_sa[120 + 22] = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(g_oldA[1]));
    resetLog();
    bindAll();
    fs::bindCancelSprite(nullptr);
    fs::bindCancelSprMove(nullptr);

    impl_freeScoresubj();

    CHECK(g_nops == 0, "unbound seams: 0 ops");
    CHECK(g_sa[0] == 0 && g_sa[22] == 0,
          "the state[k] = 0 plain stores still happen");
    int untouched = 1;
    for (int k = 0; k < 24; ++k)
        if (k != 0 && k != 22) untouched = untouched && g_sa[k] == 0x55;
    CHECK(untouched, "the other state words untouched");
}

static void phase3_allNull() {
    std::memset(g_lo, 0, 0x600);
    for (int k = 0; k < 24; ++k) g_sa[k] = 0x55;  // recA all zero
    resetLog();
    bindAll();

    impl_freeScoresubj();

    CHECK(g_nops == 0, "all-null: 0 ops");
    int all55 = 1;
    for (int k = 0; k < 24; ++k) all55 = all55 && g_sa[k] == 0x55;
    CHECK(all55, "every state word untouched (zero stores)");
}

static void phase4_nullBase() {
    namespace fs = free_scoresubj_detail;
    std::memset(g_lo, 0, 0x600);
    for (int i = 0; i < 0x600 / 4; ++i)
        g_sa[i] = 0x77777777;  // the whole region as sentinels
    resetLog();
    bindAll();
    fs::p_scoresubj = nullptr;  // the gate

    impl_freeScoresubj();

    CHECK(g_nops == 0, "null base: 0 ops");
    CHECK(g_sa[0] == 0x77777777 && g_sa[168] == 0x77777777,
          "the SoA untouched");
}

int main() {
    void* lo = mmap(nullptr, 0x2000, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    layout(reinterpret_cast<uint8_t*>(lo));

    phase4_nullBase();
    phase1_happyPath();
    phase2_unboundSeams();
    phase3_allNull();

    if (failures == 0) std::printf("PASS (all phases)\n");
    return failures;
}
