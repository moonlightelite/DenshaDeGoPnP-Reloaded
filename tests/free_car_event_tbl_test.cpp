// Locks the freeCarEventTbl (0x1e5959) port against the disassembly.
//
// freeCarEventTbl is the car-event-table teardown: exactly 12 operations in a
// fixed order (23 instructions, 0x1e5958-0x1e599c; no parameter):
//   1. XfreeN(&carStartArr)    0x6d7388  via 0x1ad340
//   2. XfreeN(&carWinkArr)     0x6d738c  via 0x1ad340
//   3. XfreeN(&carStopArr)     0x6d7390  via 0x1ad340
//   4. XfreeN(&carStopSigArr)  0x6d7394  via 0x1ad340
//   5. carStartCnt   = 0       0x6d7378  (str.w [r2],#4, r2 = block base)
//   6. carWinkCnt    = 0       0x6d737c  (str [r4,#4])
//   7. carStopCnt    = 0       0x6d7380  (str.w [r2],#4)
//   8. carStopSigCnt = 0       0x6d7384  (str [r2,#0])
//   9. carStartArr   = 0       0x6d7388  (str [r4,#0x10])
//  10. carWinkArr    = 0       0x6d738c  (str [r4,#0x14])
//  11. carStopArr    = 0       0x6d7390  (str [r4,#0x18])
//  12. carStopSigArr = 0       0x6d7394  (str [r4,#0x1c])
//
// The 4 XfreeN calls are UNCONDITIONAL: the original's null check is inside
// XfreeN's own cbz (0x1ad346), not in freeCarEventTbl — phase 2 re-enters with
// every slot already nulled and must still see all 4 calls.
//
// The XfreeN fixture below records each call but does NOT free or null (the
// real XfreeN @ 0x1ad340 does: q = *p; if (q) { free(q); *p = 0; }). Leaving
// the slots untouched is deliberate: it makes the impl's 8 stores the only
// writes of the run, so the all-zero end state is proof of all 8 stores, not
// of XfreeN's side effect.
//
// Phase 1 drives impl_freeCarEventTbl with every slot live: the full
// 4-call XfreeN log (order + slot arguments) and the exact end state of all
// eight globals. Phase 2 re-enters with everything already nulled: the same
// 4-call log (the calls are unconditional) and the end state unchanged. The
// negative controls prove the checker discriminates: a swapped XfreeN order
// and a missing 4th free are both rejected.
#include <cstdint>
#include <cstdio>

#include "graphics/free_car_event_tbl.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation log (the XfreeN calls) ─────────────────────────────────────────
// Slot indices for the four array-pointer globals the original frees:
enum {
    SLOT_START_ARR = 0,   // 0x6d7388
    SLOT_WINK_ARR,        // 0x6d738c
    SLOT_STOP_ARR,        // 0x6d7390
    SLOT_STOPSIG_ARR,     // 0x6d7394
    SLOT_UNKNOWN = -1,    // a slot the original never frees
};

static int g_freeLog[16];
static int g_freeLogN = 0;

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// Eight global slots, mirroring the 32-bit layout:
//   0x6d7378 carStartCnt / 0x6d737c carWinkCnt / 0x6d7380 carStopCnt
//   0x6d7384 carStopSigCnt / 0x6d7388 carStartArr / 0x6d738c carWinkArr
//   0x6d7390 carStopArr / 0x6d7394 carStopSigArr
static uint32_t g_carStartCnt   = 0;   // 0x6d7378 (Ghidra: carEventTbl)
static uint32_t g_carWinkCnt    = 0;   // 0x6d737c
static uint32_t g_carStopCnt    = 0;   // 0x6d7380
static uint32_t g_carStopSigCnt = 0;   // 0x6d7384
static void*    g_carStartArr   = nullptr;  // 0x6d7388
static void*    g_carWinkArr    = nullptr;  // 0x6d738c
static void*    g_carStopArr    = nullptr;  // 0x6d7390
static void*    g_carStopSigArr = nullptr;  // 0x6d7394

// The four array allocations (sentinels; the recording XfreeN never frees).
static uint8_t g_bufStart[8], g_bufWink[8], g_bufStop[8], g_bufStopSig[8];

// XfreeN @ 0x1ad340 — RECORD ONLY. The real one does q = *p; if (q) {
// free(q); *p = 0; }. This fixture records WHICH slot pointer was passed (the
// call argument) and leaves the slot untouched, so the impl's own 8 stores are
// the only writes in the run (see the file header).
static void f_xfreeN(void** p) {
    int slot = SLOT_UNKNOWN;
    if (p == &g_carStartArr)
        slot = SLOT_START_ARR;
    else if (p == &g_carWinkArr)
        slot = SLOT_WINK_ARR;
    else if (p == &g_carStopArr)
        slot = SLOT_STOP_ARR;
    else if (p == &g_carStopSigArr)
        slot = SLOT_STOPSIG_ARR;
    if (g_freeLogN < 16)
        g_freeLog[g_freeLogN] = slot;
    ++g_freeLogN;
}

// Sequence check: true only if got[0..gotN) equals want[0..wantN) exactly —
// same length AND same slot at every position (order-sensitive).
static bool logMatches(const int* got, int gotN, const int* want, int wantN) {
    if (gotN != wantN)
        return false;
    for (int i = 0; i < gotN; ++i)
        if (got[i] != want[i])
            return false;
    return true;
}

// The original's exact XfreeN order (operations 1-4 above).
static const int kXfreeOrder[4] = {
    SLOT_START_ARR, SLOT_WINK_ARR, SLOT_STOP_ARR, SLOT_STOPSIG_ARR};

// ── End-state check: all eight globals zeroed (operations 5-12 above) ───────
static bool endStateAllZero() {
    return g_carStartCnt == 0 && g_carWinkCnt == 0 && g_carStopCnt == 0 &&
           g_carStopSigCnt == 0 && g_carStartArr == nullptr &&
           g_carWinkArr == nullptr && g_carStopArr == nullptr &&
           g_carStopSigArr == nullptr;
}

int main() {
    namespace fce = free_car_event_tbl_detail;

    // Bind every seam: the function seam to the recording fixture, the data
    // seams to the fixture slots (mirroring the 32-bit layout above).
    fce::bindXfreeN(f_xfreeN);
    fce::p_carStartCnt   = &g_carStartCnt;
    fce::p_carWinkCnt    = &g_carWinkCnt;
    fce::p_carStopCnt    = &g_carStopCnt;
    fce::p_carStopSigCnt = &g_carStopSigCnt;
    fce::p_carStartArr   = &g_carStartArr;
    fce::p_carWinkArr    = &g_carWinkArr;
    fce::p_carStopArr    = &g_carStopArr;
    fce::p_carStopSigArr = &g_carStopSigArr;

    // ── Phase 1: every slot live ──────────────────────────────────────────
    g_carStartCnt   = 0x00000011;
    g_carWinkCnt    = 0x00000022;
    g_carStopCnt    = 0x00000033;
    g_carStopSigCnt = 0x00000044;
    g_carStartArr   = &g_bufStart[0];
    g_carWinkArr    = &g_bufWink[0];
    g_carStopArr    = &g_bufStop[0];
    g_carStopSigArr = &g_bufStopSig[0];

    g_freeLogN = 0;
    impl_freeCarEventTbl();

    CHECK(g_freeLogN == 4, "phase1: exactly 4 XfreeN calls");
    CHECK(logMatches(g_freeLog, g_freeLogN, kXfreeOrder, 4),
          "phase1: XfreeN order is carStart, carWink, carStop, carStopSig");
    CHECK(g_freeLog[0] == SLOT_START_ARR && g_freeLog[1] == SLOT_WINK_ARR &&
          g_freeLog[2] == SLOT_STOP_ARR && g_freeLog[3] == SLOT_STOPSIG_ARR,
          "phase1: each XfreeN call passed the right slot address");
    CHECK(endStateAllZero(), "phase1: all 8 globals zeroed (the 8 stores)");
    CHECK(g_carStartCnt == 0, "phase1: carStartCnt (0x6d7378) == 0");
    CHECK(g_carWinkCnt == 0, "phase1: carWinkCnt (0x6d737c) == 0");
    CHECK(g_carStopCnt == 0, "phase1: carStopCnt (0x6d7380) == 0");
    CHECK(g_carStopSigCnt == 0, "phase1: carStopSigCnt (0x6d7384) == 0");
    CHECK(g_carStartArr == nullptr, "phase1: carStartArr (0x6d7388) nulled");
    CHECK(g_carWinkArr == nullptr, "phase1: carWinkArr (0x6d738c) nulled");
    CHECK(g_carStopArr == nullptr, "phase1: carStopArr (0x6d7390) nulled");
    CHECK(g_carStopSigArr == nullptr, "phase1: carStopSigArr (0x6d7394) nulled");

    // ── Phase 2: re-entry with everything already nulled ──────────────────
    // The original's XfreeN calls are unconditional (the cbz skip is INSIDE
    // XfreeN), so all 4 calls happen again; the 8 stores fire again (to 0).
    g_freeLogN = 0;
    impl_freeCarEventTbl();

    CHECK(g_freeLogN == 4, "phase2: re-entry still makes 4 XfreeN calls");
    CHECK(logMatches(g_freeLog, g_freeLogN, kXfreeOrder, 4),
          "phase2: XfreeN order unchanged on re-entry");
    CHECK(endStateAllZero(), "phase2: end state stays all zero");

    // ── Negative controls: a corrupted expectation must be REJECTED ───────
    // (a) a swapped XfreeN order fails the order-sensitive check:
    {
        const int swapped[4] = {SLOT_WINK_ARR, SLOT_START_ARR, SLOT_STOP_ARR,
                                SLOT_STOPSIG_ARR};
        CHECK(!logMatches(g_freeLog, g_freeLogN, swapped, 4),
              "negative: swapped XfreeN order is rejected");
    }
    // (b) a missing 4th free (wrong length) fails the check:
    {
        const int missingFree[3] = {SLOT_START_ARR, SLOT_WINK_ARR,
                                    SLOT_STOP_ARR};
        CHECK(!logMatches(g_freeLog, g_freeLogN, missingFree, 3),
              "negative: a missing 4th free is rejected");
    }
    // (c) an unknown slot (a global the original never frees) fails the check:
    {
        const int wrongSlot[4] = {SLOT_START_ARR, SLOT_WINK_ARR, SLOT_UNKNOWN,
                                  SLOT_STOPSIG_ARR};
        CHECK(!logMatches(g_freeLog, g_freeLogN, wrongSlot, 4),
              "negative: an XfreeN on a non-freed slot is rejected");
    }

    if (failures == 0)
        std::printf("free_car_event_tbl: all checks passed\n");
    return failures ? 1 : 0;
}
