// Locks the Allmenu_x_button (0x21f76d) port against the disassembly.
//
// x_button is the X-button entry copy: unless state_b == 1, it copies the
// menu_entrytable[type].w0 row-count worth of int32 words from param_2
// into the int16 buffer at field_56 (u32 @ +0x38), truncating each to
// int16. The original's disassembly (23 instructions, 0x21f76c-0x21f7aa)
// fixes:
//   1.  state_b = (int16)(wk+0x6); if (state_b == 1) return   0x21f76c
//   2.  type    = (int16)(wk+0x0)
//   3.  n       = menu_entrytable[type].w0  0x616918 (+type*8)
//   4.  if (n <= 0) return                   (SIGNED cmp, 0x21f786)
//   5.  dst16   = *(u32*)(wk+0x38)          (field_56)
//   6.  for i = 0, while n' > i:
//           dst16[i] = (int16)src[i]
//           type' = (int16)(wk+0x0)          (RE-READ, 0x21f79c)
//           n'    = menu_entrytable[type'].w0 (RE-READ, 0x21f7a0)
//
// There are NO function calls — the op log stays empty and the lock is
// value/position based: exactly which half-words of the destination
// buffer change and to what.
//
// Phase 1: everything bound, n = 3: dst16[0..2] = the low 16 bits of the
// first three source words (signed-truncated), dst16[3..] untouched.
// Phase 2: state_b == 1: the gate returns before the table read — nothing
// copied (even though the seam is bound).
// Phase 3: n = 0 (row count zero): the `cmp #0; ble` returns — nothing
// copied.
// Phase 4 (negative control): menu_entrytable UNBOUND (n = 0 fallback):
// nothing copied, even though the fixture row says 3.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_x_button.h"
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
// x_button calls nothing; the log exists for the uniform structure and
// stays at zero entries in every phase.
struct Op {
    int kind;
    int slot;
    intptr_t arg;
};

static Op g_ops[4];
static int g_opsN = 0;
static void logOp(int kind, int slot, intptr_t arg) {
    if (g_opsN < 4)
        g_ops[g_opsN] = {kind, slot, arg};
    ++g_opsN;
}

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// The _menuwk mirror (raw bytes): type@0x0, state_b@0x6, field_56@0x38.
static uint8_t g_wk[0x40];

// The int16 destination buffer (the menu's own slot, pointed at by
// field_56).
static int16_t g_dst[8];

// menu_entrytable (0x616918): 8-byte rows, w0 = the row count (signed).
static int g_tbl[16];

// param_2 — the int32 source words.
static int g_src[4] = {0x01020304, -12345, 0x11223344, 99};

static void resetDst() {
    std::memset(g_dst, 0, sizeof(g_dst));
}

// allZero(p, n): true iff every byte of p[0..n) is 0 (a memcmp against a
// short zero literal would read past the literal — out of bounds).
static bool allZero(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i)
        if (b[i]) return false;
    return true;
}

static void setWk(int type, int stateB, int16_t* dst) {
    std::memset(g_wk, 0, sizeof(g_wk));
    *reinterpret_cast<int16_t*>(g_wk + 0x0) = static_cast<int16_t>(type);
    *reinterpret_cast<int16_t*>(g_wk + 0x6) = static_cast<int16_t>(stateB);
    *reinterpret_cast<int16_t**>(g_wk + 0x38) = dst;
}

int main() {
    namespace xb = allmenu_x_button_detail;


    // ── Phase 1: every seam bound, n = 3 ──────────────────────────────────
    // dst16[i] = (int16)src[i]:
    //   (int16)0x01020304 = 0x0304 = 772
    //   (int16)(-12345)   = -12345 (fits)
    //   (int16)0x11223344 = 0x3344 = 13124
    setWk(1, 0, g_dst);
    g_tbl[1 * 2] = 3;   // row type=1: n = 3
    xb::p_menuEntrytable = reinterpret_cast<uint8_t*>(g_tbl);
    resetDst();
    g_opsN = 0;
    impl_Allmenu_x_button(g_wk, g_src);

    CHECK(g_opsN == 0, "phase1 no ops (no callees)");
    CHECK(g_dst[0] == 0x0304, "phase1 dst[0] == 0x0304");
    CHECK(g_dst[1] == -12345, "phase1 dst[1] == -12345");
    CHECK(g_dst[2] == 0x3344, "phase1 dst[2] == 0x3344");
    CHECK(g_dst[3] == 0 && g_dst[4] == 0 && g_dst[5] == 0 && g_dst[6] == 0 &&
          g_dst[7] == 0,
          "phase1 dst[3..7] untouched");

    // ── Phase 2: state_b == 1 — the gate returns before the table read ────
    setWk(1, 1, g_dst);
    resetDst();
    g_opsN = 0;
    impl_Allmenu_x_button(g_wk, g_src);

    CHECK(g_opsN == 0, "phase2 no ops (state_b gate)");
    CHECK(allZero(g_dst, sizeof(g_dst)), "phase2 nothing copied (state_b == 1)");

    // ── Phase 3: n = 0 — the signed count gate returns ────────────────────
    g_tbl[1 * 2] = 0;
    setWk(1, 0, g_dst);
    resetDst();
    g_opsN = 0;
    impl_Allmenu_x_button(g_wk, g_src);

    CHECK(g_opsN == 0, "phase3 no ops (n <= 0 gate)");
    CHECK(allZero(g_dst, sizeof(g_dst)), "phase3 nothing copied (n == 0)");

    // ── Phase 4 (negative control): menu_entrytable UNBOUND ───────────────
    // The fixture row says 3, but the unbound seam falls back to n = 0 ->
    // nothing copied.
    g_tbl[1 * 2] = 3;
    setWk(1, 0, g_dst);
    xb::p_menuEntrytable = nullptr;
    resetDst();
    g_opsN = 0;
    impl_Allmenu_x_button(g_wk, g_src);

    CHECK(g_opsN == 0, "phase4 no ops (entrytable unbound)");
    CHECK(allZero(g_dst, sizeof(g_dst)), "phase4 nothing copied (entrytable null)");

    if (failures == 0)
        std::printf("allmenu_x_button: all checks passed\n");
    return failures ? 1 : 0;
}
