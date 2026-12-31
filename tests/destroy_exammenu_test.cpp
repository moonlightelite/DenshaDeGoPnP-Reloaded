// Locks the Destroy_Exammenu (0x1f4811) port against the disassembly.
//
// Destroy_Exammenu is the Exam menu's attach teardown: a fixed 3-iteration
// loop (18 instructions, 0x1f4810-0x1f4849; no parameter). Each iteration i:
//   _TP_exam_at = &attrain[i]      (0x6009434 + i*0x14)
//   _TP_exam_sp = &sptrain[i]      (0x6009470 + i*0xa8)
//   Free_Attach(&exam_attach, attrain[i].count)   // count at attrain[i]+0x10
// Free_Attach's first arg is the FIXED &exam_attach (0x6d0cd80) in all 3 calls.
// Final state: _TP_exam_at = &attrain[2], _TP_exam_sp = &sptrain[2].
//
// The Free_Attach fixture records (attach, n) per call. The attrain/sptrain
// fixtures are byte buffers with known count words at each element's +0x10.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/destroy_exammenu.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation log (the 3 Free_Attach calls) ─────────────────────────────────
struct FaCall { void* attach; int n; };
static FaCall g_fa[8];
static int g_faN = 0;
static void f_freeAttach(void* attach, int n) {
    if (g_faN < 8) { g_fa[g_faN].attach = attach; g_fa[g_faN].n = n; }
    ++g_faN;
}

// ── Fixtures (bound to the seams) ───────────────────────────────────────────
// attrain table: 3 elements x 0x14, count at element+0x10.
static uint8_t g_attrain[3 * 0x14];
// sptrain table: 3 elements x 0xa8.
static uint8_t g_sptrain[3 * 0xa8];
// exam_attach block (>= 0x9c bytes). _TP_exam_at/_TP_exam_sp are separate
// fixture slots (the original keeps them at block+0x94/+0x98).
static uint8_t g_examAttach[0xa0];
static void* g_examAt = nullptr;   // _TP_exam_at (0x6d0ce14)
static void* g_examSp = nullptr;   // _TP_exam_sp (0x6d0ce18)

int main() {
    namespace d = destroy_exammenu_detail;

    d::bindFreeAttach(f_freeAttach);
    d::p_examAttrain = g_attrain;
    d::p_examSptrain = g_sptrain;
    d::p_examAttach  = g_examAttach;
    d::p_examAt      = &g_examAt;
    d::p_examSp      = &g_examSp;

    // Set per-element counts: attrain[i].count = i+1 (1, 2, 3).
    std::memset(g_attrain, 0, sizeof(g_attrain));
    *reinterpret_cast<uint32_t*>(g_attrain + 0 * 0x14 + 0x10) = 1;
    *reinterpret_cast<uint32_t*>(g_attrain + 1 * 0x14 + 0x10) = 2;
    *reinterpret_cast<uint32_t*>(g_attrain + 2 * 0x14 + 0x10) = 3;

    g_faN = 0;
    g_examAt = nullptr;
    g_examSp = nullptr;
    impl_Destroy_Exammenu();

    // 3 Free_Attach calls, all with the fixed &exam_attach, counts 1,2,3.
    CHECK(g_faN == 3, "exactly 3 Free_Attach calls");
    CHECK(g_fa[0].attach == g_examAttach && g_fa[1].attach == g_examAttach &&
          g_fa[2].attach == g_examAttach,
          "all 3 calls pass the fixed &exam_attach (0x6d0cd80)");
    CHECK(g_fa[0].n == 1, "call0 count = attrain[0].count");
    CHECK(g_fa[1].n == 2, "call1 count = attrain[1].count");
    CHECK(g_fa[2].n == 3, "call2 count = attrain[2].count");

    // Final _TP_exam_at/_TP_exam_sp point at the LAST element (i=2).
    CHECK(g_examAt == g_attrain + 2 * 0x14, "_TP_exam_at = &attrain[2]");
    CHECK(g_examSp == g_sptrain + 2 * 0xa8, "_TP_exam_sp = &sptrain[2]");

    // Phase 2: zero counts -> still 3 calls, all n = 0.
    std::memset(g_attrain, 0, sizeof(g_attrain));
    g_faN = 0;
    impl_Destroy_Exammenu();
    CHECK(g_faN == 3, "phase2: zero counts still 3 calls");
    CHECK(g_fa[0].n == 0 && g_fa[1].n == 0 && g_fa[2].n == 0,
          "phase2: all counts 0");
    CHECK(g_examAt == g_attrain + 2 * 0x14, "phase2: _TP_exam_at held");
    CHECK(g_examSp == g_sptrain + 2 * 0xa8, "phase2: _TP_exam_sp held");

    // Phase 3: unbound attrain table -> no loop, no calls.
    d::p_examAttrain = nullptr;
    g_faN = 0;
    impl_Destroy_Exammenu();
    CHECK(g_faN == 0, "phase3: unbound attrain -> no Free_Attach");

    // Negative control: a swapped count order must be REJECTED.
    {
        *reinterpret_cast<uint32_t*>(g_attrain + 0 * 0x14 + 0x10) = 1;
        *reinterpret_cast<uint32_t*>(g_attrain + 1 * 0x14 + 0x10) = 2;
        *reinterpret_cast<uint32_t*>(g_attrain + 2 * 0x14 + 0x10) = 3;
        d::p_examAttrain = g_attrain;
        g_faN = 0;
        impl_Destroy_Exammenu();
        const int wantSwapped[3] = {3, 2, 1};
        const bool swapped = (g_fa[0].n == wantSwapped[0] &&
                              g_fa[1].n == wantSwapped[1] &&
                              g_fa[2].n == wantSwapped[2]);
        CHECK(!swapped, "negative: swapped count order is rejected");
    }
    // Negative control: the count is read at element+0x10, not +0x00.
    {
        std::memset(g_attrain, 0, sizeof(g_attrain));
        *reinterpret_cast<uint32_t*>(g_attrain + 0 * 0x14 + 0x00) = 9;  // +0x00
        *reinterpret_cast<uint32_t*>(g_attrain + 0 * 0x14 + 0x10) = 7;  // +0x10
        g_faN = 0;
        impl_Destroy_Exammenu();
        CHECK(g_fa[0].n == 7, "negative: count read at element+0x10, not +0x00");
    }

    if (failures == 0)
        std::printf("destroy_exammenu: all checks passed\n");
    return failures ? 1 : 0;
}
