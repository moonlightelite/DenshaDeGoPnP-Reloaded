// Locks the freeSprAttach (0x20d869) port against the disassembly.
//
// freeSprAttach is the sprite-attach pool teardown (19 instructions,
// 0x20d868-0x20d895, no parameter). It zeroes every attach-group's `count`
// field (+0x08 of each 0x10-byte group) while walking the pool, then XfreeN's
// the pool slot and resets the group count to 0. The XfreeN call is
// UNCONDITIONAL (the null check lives inside XfreeN's own cbz); only the zero
// loop is gated (the signed `ble`: it runs only when count > 0 AND the pool
// slot is bound).
//
// The XfreeN fixture below RECORDS each call (which slot was passed) but does
// NOT free or null (the real XfreeN @ 0x1ad340 does: q = *p; if (q) {
// free(q); *p = 0; }). The impl does not itself store to the pool slot (that
// is XfreeN's job), so the observable impl writes are exactly the per-group
// `count` zeroing + the sprattachmax = 0 store.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/free_spr_attach.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── XfreeN operation log ─────────────────────────────────────────────────────
static void** g_freeSlot[4];
static int g_freeN = 0;

// XfreeN @ 0x1ad340 — RECORD ONLY (the real one frees + nulls the slot).
static void f_xfreeN(void** p) {
    if (g_freeN < 4)
        g_freeSlot[g_freeN] = p;
    ++g_freeN;
}

// ── Fixtures (bound to the seams; mirror the 32-bit globals) ────────────────
static int32_t g_sprattachmax = 0;    // 0x6ec118 (Ghidra _ZL12sprattachmax)
static void*   g_sprattach    = nullptr;  // 0x6ec11c (Ghidra _ZL9sprattach)
static uint8_t g_pool[4 * 0x10];         // 4 attach-groups, 0x10 bytes each

int main() {
    namespace d = free_spr_attach_detail;
    d::bindXfreeN(f_xfreeN);
    d::p_sprattachmax = &g_sprattachmax;
    d::p_sprattach    = &g_sprattach;

    // ── Phase 1: 4 groups live, each group's `count` field (+8) non-zero ──
    std::memset(g_pool, 0, sizeof(g_pool));
    g_pool[8] = 0xAA; g_pool[0x18] = 0xBB;
    g_pool[0x28] = 0xCC; g_pool[0x38] = 0xDD;
    g_sprattachmax = 4;
    g_sprattach = g_pool;
    g_freeN = 0;
    impl_freeSprAttach();

    CHECK(g_pool[8] == 0, "phase1: group0 count (+8) zeroed");
    CHECK(g_pool[0x18] == 0, "phase1: group1 count (+8) zeroed");
    CHECK(g_pool[0x28] == 0, "phase1: group2 count (+8) zeroed");
    CHECK(g_pool[0x38] == 0, "phase1: group3 count (+8) zeroed");
    CHECK(g_freeN == 1, "phase1: exactly 1 XfreeN call");
    CHECK(g_freeSlot[0] == &g_sprattach, "phase1: XfreeN passed the pool slot");
    CHECK(g_sprattachmax == 0, "phase1: sprattachmax == 0");

    // ── Phase 2: re-entry (count is 0 now) ──────────────────────────────────
    // The XfreeN call is unconditional, so it fires again on re-entry.
    g_freeN = 0;
    impl_freeSprAttach();
    CHECK(g_freeN == 1, "phase2: re-entry still makes 1 XfreeN call");
    CHECK(g_freeSlot[0] == &g_sprattach, "phase2: XfreeN passed the pool slot");
    CHECK(g_sprattachmax == 0, "phase2: sprattachmax stays 0");

    // ── Phase 3 (negative): a NEGATIVE count skips the zero loop (signed) ──
    // The original's `ble` is a SIGNED compare: count = -1 does not run the
    // loop, so the pool is left untouched (but XfreeN still fires).
    std::memset(g_pool, 0, sizeof(g_pool));
    g_pool[8] = 0xEE;  // would be zeroed only if the loop ran
    g_sprattachmax = -1;
    g_sprattach = g_pool;
    g_freeN = 0;
    impl_freeSprAttach();
    CHECK(g_pool[8] == 0xEE, "phase3: negative count skips the zero loop (signed)");
    CHECK(g_freeN == 1, "phase3: XfreeN still called (unconditional)");
    CHECK(g_sprattachmax == 0, "phase3: sprattachmax == 0");

    // ── Phase 4 (negative): an unbound pool slot skips the loop AND XfreeN ──
    // The original always has the pool slot bound; an unbound seam is a
    // defensive skip (the loop reads *p_sprattach, the XfreeN passes it).
    d::p_sprattach = nullptr;
    g_sprattachmax = 4;
    g_freeN = 0;
    impl_freeSprAttach();
    CHECK(g_freeN == 0, "phase4: unbound pool slot skips XfreeN");
    CHECK(g_sprattachmax == 0, "phase4: sprattachmax still reset to 0");
    d::p_sprattach = &g_sprattach;  // rebind

    if (failures == 0)
        std::printf("free_spr_attach: all checks passed\n");
    return failures ? 1 : 0;
}
