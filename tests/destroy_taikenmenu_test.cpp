// Locks the Destroy_Taikenmenu (0x1fe1d9) port against the disassembly.
//
// Destroy_Taikenmenu is the Taiken menu's attach teardown: exactly ONE
// Free_Attach call (5 instructions, 0x1fe1d8-0x1fe1eb; no parameter):
//   Free_Attach(block+0x14, *(block+0xa4))
// where block = the 0x6e01558 taiken_attach block base.
//
// The Free_Attach fixture records (attach, n) and does nothing else. The
// fixture block is a byte buffer with a known count word at +0xa4; the
// recorded arguments are checked against the exact offsets (base+0x14 for the
// attach, the stored count for n). Negative controls prove the checker
// discriminates the attach offset and the count.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/destroy_taikenmenu.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation log (the Free_Attach call) ────────────────────────────────────
struct FaCall { void* attach; int n; };
static FaCall g_fa[4];
static int g_faN = 0;
static void f_freeAttach(void* attach, int n) {
    if (g_faN < 4) { g_fa[g_faN].attach = attach; g_fa[g_faN].n = n; }
    ++g_faN;
}

// ── Fixture (bound to the 0x6e01558 block seam) ─────────────────────────────
static uint8_t g_taikenBlock[0xb0];   // mirrors the 0x6e01558 block (>= 0xa8)

int main() {
    namespace d = destroy_taikenmenu_detail;

    d::bindFreeAttach(f_freeAttach);
    d::p_taikenAttach = g_taikenBlock;

    // Phase 1: count = 3 -> Free_Attach(base+0x14, 3)
    std::memset(g_taikenBlock, 0, sizeof(g_taikenBlock));
    *reinterpret_cast<uint32_t*>(g_taikenBlock + 0xa4) = 3;
    g_faN = 0;
    impl_Destroy_Taikenmenu();
    CHECK(g_faN == 1, "phase1: exactly 1 Free_Attach call");
    CHECK(g_fa[0].attach == g_taikenBlock + 0x14,
          "phase1: attach = base+0x14 (0x6e0156c)");
    CHECK(g_fa[0].n == 3, "phase1: count = *(base+0xa4)");

    // Phase 2: count = 0 -> still calls once, n = 0
    *reinterpret_cast<uint32_t*>(g_taikenBlock + 0xa4) = 0;
    g_faN = 0;
    impl_Destroy_Taikenmenu();
    CHECK(g_faN == 1, "phase2: count 0 still calls once");
    CHECK(g_fa[0].attach == g_taikenBlock + 0x14, "phase2: attach offset held");
    CHECK(g_fa[0].n == 0, "phase2: n = 0");

    // Phase 3: count = 0x7fffffff -> passes through the 32-bit read
    *reinterpret_cast<uint32_t*>(g_taikenBlock + 0xa4) = 0x7fffffff;
    g_faN = 0;
    impl_Destroy_Taikenmenu();
    CHECK(g_fa[0].n == 0x7fffffff, "phase3: large count passes 32-bit");

    // Phase 4: unbound block -> no call (the port's wiring)
    d::p_taikenAttach = nullptr;
    g_faN = 0;
    impl_Destroy_Taikenmenu();
    CHECK(g_faN == 0, "phase4: unbound block -> no Free_Attach");

    // Negative control: the attach offset is base+0x14, NOT base or base+0x10.
    {
        d::p_taikenAttach = g_taikenBlock;
        *reinterpret_cast<uint32_t*>(g_taikenBlock + 0xa4) = 5;
        g_faN = 0;
        impl_Destroy_Taikenmenu();
        CHECK(g_fa[0].attach != g_taikenBlock,
              "negative: attach is NOT the raw base (it is base+0x14)");
        CHECK(g_fa[0].attach != g_taikenBlock + 0x10,
              "negative: attach is NOT base+0x10 (it is base+0x14)");
        CHECK(g_fa[0].n == 5, "negative: count read held at +0xa4");
    }

    if (failures == 0)
        std::printf("destroy_taikenmenu: all checks passed\n");
    return failures ? 1 : 0;
}
