// Locks the Destroy_Intromenu (0x1f6725) port against the disassembly.
//
// Destroy_Intromenu is the Intro (movie) menu's teardown (40 instructions,
// 0x1f6724-0x1f6791 + 2-word literal pool 0x1f6794-0x1f679b; no parameter).
// It makes, in order:
//   1. Free_Shade(&intro_arr_shade, 2)
//   2. Free_Attach(intro_arr_attach,
//                  *(_T_intro_atarrow + idx*0x14 + 0xcc8))   // idx = DAT_006dce48
//   3. A loop of N = 3*cnt iterations (cnt = DAT_006dce34, start = DAT_006dce4c,
//      S = start*cnt, run only if S < E where E = S + 3*cnt): for i in 0..N-1:
//        Free_Attach(intro_nor_attach + (S+i)*0x94,
//                    *(_T_intro_at + (S+i)*0x10 + 0xc))
//
// The Free_Shade and Free_Attach fixtures record each call. The table fixtures
// are byte buffers with known count words at the disasm-derived offsets.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/destroy_intromenu.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation logs ──────────────────────────────────────────────────────────
struct ShadeCall { void* arr; int n; };
static ShadeCall g_shade;
static int g_shadeN = 0;
static void f_freeShade(void* arr, int n) {
    if (g_shadeN < 4) { g_shade.arr = arr; g_shade.n = n; }
    ++g_shadeN;
}

struct FaCall { void* attach; int n; };
static FaCall g_fa[16];
static int g_faN = 0;
static void f_freeAttach(void* attach, int n) {
    if (g_faN < 16) { g_fa[g_faN].attach = attach; g_fa[g_faN].n = n; }
    ++g_faN;
}

// ── Fixtures (bound to the seams) ───────────────────────────────────────────
static uint8_t g_arrShade[0x20];        // 0x6de908 intro_arr_shade
static uint8_t g_arrAttach[0x20];       // 0x6de874 intro_arr_attach
// _T_intro_atarrow (0x600a7b0): the arr count is at base + idx*0x14 + 0xcc8.
// For idx up to ~4 that needs base + 0xcf0; allocate 0xd00 to be safe.
static uint8_t g_atArrow[0xd00];
// intro_nor_attach (0x6d0ce7c): 0x94-byte stride; the loop touches up to
// (S+N-1)*0x94 = (S+3*cnt-1)*0x94. 16 slots covers the test scenarios.
static uint8_t g_norAttach[16 * 0x94];
// _T_intro_at (0x6d0ce78): 0x10-byte elements, count at element+0xc.
static uint8_t g_atTable[16 * 0x10];
static int g_idx   = 0;   // 0x6d0ce48 DAT_006dce48
static int g_cnt   = 0;   // 0x6d0ce34 DAT_006dce34
static int g_start = 0;   // 0x6d0ce4c DAT_006dce4c

int main() {
    namespace d = destroy_intromenu_detail;

    d::bindFreeShade(f_freeShade);
    d::bindFreeAttach(f_freeAttach);
    d::p_introArrShade   = g_arrShade;
    d::p_introArrAttach  = g_arrAttach;
    d::p_T_introAtArrow  = g_atArrow;
    d::p_introAtArrowIdx = &g_idx;
    d::p_introCnt        = &g_cnt;
    d::p_introStart      = &g_start;
    d::p_introNorAttach  = g_norAttach;
    d::p_introAtBase     = g_atTable;

    // ── Phase 1: idx=1, cnt=2, start=1 ────────────────────────────────────
    //   S = 1*2 = 2, E = 2 + 3*2 = 8, N = 6.
    //   arr count at g_atArrow + 1*0x14 + 0xcc8 = +0xcd4.
    //   loop counts at g_atTable + (2+i)*0x10 + 0xc for i in 0..5.
    g_idx = 1;
    g_cnt = 2;
    g_start = 1;
    std::memset(g_atArrow, 0, sizeof(g_atArrow));
    std::memset(g_atTable, 0, sizeof(g_atTable));
    *reinterpret_cast<uint32_t*>(g_atArrow + 1 * 0x14 + 0xcc8) = 0xaa;
    for (int i = 0; i < 6; ++i)
        *reinterpret_cast<uint32_t*>(g_atTable + (2 + i) * 0x10 + 0xc) = 100 + (2 + i);

    g_shadeN = 0;
    g_faN = 0;
    impl_Destroy_Intromenu();

    // 1. Free_Shade(&intro_arr_shade, 2)
    CHECK(g_shadeN == 1, "phase1: exactly 1 Free_Shade call");
    CHECK(g_shade.arr == g_arrShade, "phase1: Free_Shade arg0 = &intro_arr_shade");
    CHECK(g_shade.n == 2, "phase1: Free_Shade arg1 = 2");

    // 2+3. Free_Attach: 1 (arr) + 6 (loop) = 7 calls.
    CHECK(g_faN == 7, "phase1: exactly 7 Free_Attach calls (1 arr + 6 loop)");
    CHECK(g_fa[0].attach == g_arrAttach,
          "phase1: arr Free_Attach arg0 = intro_arr_attach");
    CHECK(g_fa[0].n == 0xaa,
          "phase1: arr count = *(_T_intro_atarrow+idx*0x14+0xcc8)");
    for (int i = 0; i < 6; ++i) {
        const int k = 1 + i;   // g_fa index (arr is g_fa[0])
        CHECK(g_fa[k].attach == g_norAttach + (2 + i) * 0x94,
              "phase1: loop arg0 = nor + (S+i)*0x94");
        CHECK(g_fa[k].n == 100 + (2 + i),
              "phase1: loop count = at[(S+i)*0x10+0xc]");
    }

    // ── Phase 2: cnt=0, idx=0, start=0 -> no loop, only the arr call ───────
    //   S = 0, E = 0, N = 0 (S < E is false).
    //   arr count at g_atArrow + 0*0x14 + 0xcc8 = +0xcc8.
    g_idx = 0;
    g_cnt = 0;
    g_start = 0;
    *reinterpret_cast<uint32_t*>(g_atArrow + 0 * 0x14 + 0xcc8) = 0x55;
    g_shadeN = 0;
    g_faN = 0;
    impl_Destroy_Intromenu();
    CHECK(g_shadeN == 1, "phase2: still 1 Free_Shade");
    CHECK(g_faN == 1, "phase2: cnt=0 -> only the arr Free_Attach");
    CHECK(g_fa[0].attach == g_arrAttach, "phase2: arr call");
    CHECK(g_fa[0].n == 0x55, "phase2: arr count = *(arrow+0xcc8)");

    // ── Phase 3: start=0, cnt=1, idx=0 -> S=0, E=3, N=3 ───────────────────
    //   arr count at g_atArrow + 0xcc8 = 0x77.
    //   loop counts at g_atTable + i*0x10 + 0xc for i in 0..2.
    g_idx = 0;
    g_cnt = 1;
    g_start = 0;
    *reinterpret_cast<uint32_t*>(g_atArrow + 0 * 0x14 + 0xcc8) = 0x77;
    for (int i = 0; i < 3; ++i)
        *reinterpret_cast<uint32_t*>(g_atTable + i * 0x10 + 0xc) = 200 + i;
    g_shadeN = 0;
    g_faN = 0;
    impl_Destroy_Intromenu();
    CHECK(g_faN == 4, "phase3: 1 arr + 3 loop = 4 Free_Attach");
    CHECK(g_fa[0].n == 0x77, "phase3: arr count");
    for (int i = 0; i < 3; ++i) {
        const int k = 1 + i;
        CHECK(g_fa[k].attach == g_norAttach + i * 0x94,
              "phase3: loop arg0 = nor + i*0x94");
        CHECK(g_fa[k].n == 200 + i, "phase3: loop count = at[i*0x10+0xc]");
    }

    // ── Phase 4: unbound tables -> only the Free_Shade fires ───────────────
    // The Free_Shade seam is still bound (its data arg is just passed through),
    // but the arr Free_Attach (needs _T_intro_atarrow + idx) and the loop
    // (needs the nor/at bases) are skipped.
    d::p_introNorAttach = nullptr;
    d::p_T_introAtArrow = nullptr;
    g_idx = 1;
    g_cnt = 2;
    g_start = 1;
    g_shadeN = 0;
    g_faN = 0;
    impl_Destroy_Intromenu();
    CHECK(g_shadeN == 1, "phase4: Free_Shade still fires (its seam is bound)");
    CHECK(g_faN == 0, "phase4: unbound tables -> no Free_Attach");

    // Negative control: the arr count offset is +0xcc8, NOT +0x10.
    {
        d::p_T_introAtArrow = g_atArrow;
        d::p_introNorAttach = g_norAttach;
        g_idx = 0;
        g_cnt = 0;
        g_start = 0;
        std::memset(g_atArrow, 0, sizeof(g_atArrow));
        *reinterpret_cast<uint32_t*>(g_atArrow + 0x10)  = 0x11;  // wrong offset
        *reinterpret_cast<uint32_t*>(g_atArrow + 0xcc8) = 0x22;  // right offset
        g_faN = 0;
        impl_Destroy_Intromenu();
        CHECK(g_fa[0].n == 0x22,
              "negative: arr count read at +0xcc8, not +0x10");
    }

    if (failures == 0)
        std::printf("destroy_intromenu: all checks passed\n");
    return failures ? 1 : 0;
}
