// Locks the Cursor2_Move (0x220531) port against the disassembly.
//
// Cursor2_Move is a pure-memory reposition pass (55 instructions,
// 0x220530-0x2205ce, no callees): for entries k = 0 .. while k < n, where
// n = menu_entrytable[type].w0 (signed; n <= 0 returns), entryType =
// arr1[k] (arr1 = *(wk+0x34)) — entryType <= 14 is SKIPPED; otherwise the
// row target is (xyz_selection2 + 0xa0) + (arr2[k] as a signed 16-bit
// halfword) * 14 (the smlabb sign-extends the low halfword), the value is
// row k, word +8 -> cmd object, +0xc -> record, +0x44), and the value is
// nudged: val > target -> val - 7 (minus 133 when target < val - 0x2a);
// val < target -> val + 7 (plus 133 when target > val + 0x2a); val ==
// target -> untouched. The down/up paths reload n from menu_entrytable;
// the skip/no-change paths use the cached n (the table is static, so both
// hold the same value — the reloads are reproduced in the port anyway).
//
// Because the original makes NO calls, its observable operations are the
// per-entry stores (and the absence of a store on skip/no-change). The lock
// is therefore the exact final state of every entry slot — each processed
// slot's exact new value, each untouched slot's exact old value — which
// pins the branch selection and the arithmetic (skip, no-change, small
// up, large up, small down, large down) exactly. The phases:
//   1. full happy path (all six branch outcomes + two skips; type 2, n 7,
//      base 1000, offsets 0..5).
//   2. n <= 0 gate (negative control: zero writes).
//   3. unbound command_attach seam (negative control: zero writes, no
//      crash — the hardening return).
//   4. loop-bound lock (n = 2: entries 0-1 processed, entries 2-6
//      untouched despite valid rows).
//   5. the smlabb 16-bit sign-extension (offset 259 -> base + 3626;
//      offset 0x8000 -> base - 458752; an 8-bit-only reading of the
//      offset would leave both values untouched).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/cursor2_move.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// menu_entrytable: 8-byte rows, w0 = the entry count.
struct Row8 {
    int32_t count;
    int32_t aux;
};
static Row8 g_entrytable[8];  // row[type]

// command_attach: row k's attach group (the original's word at row +8) is the
// HOST-WIDTH pointer in the command_attach shadow (menuAttachShadow(k * 0x94).attach);
// there are no raw row words. The group (gfx::SprAttachGroup) holds the sub-entry
// array (the original's group +0xc); each ARM sub entry is 0x10 bytes
// {sprite, dx, dy, flag}, so the original's `sub array + 0x44` is sub[4].dx
// (the host SprAttachSub is wider, so the raw offset is not used).
static gfx::SprAttachGroup g_grp[8];
static gfx::SprAttachSub g_subs[8][5];

static int32_t* slot(int k) {
    return &g_subs[k][4].dx;
}

// xyz_selection2: the row target base is the int32 at +0xa0.
static uint8_t g_xyz[0xa4];

// The _menuwk fixture: type @ +0x00, arr1 ptr @ +0x34, arr2 ptr @ +0x38.
// The port reads the _menuwk pointer fields as 32-bit zero-extended
// words (the original packed layout), so arr1/arr2 must live below 4GB
// (PIE statics land above 4GB on x86-64): they point into a MAP_32BIT
// region allocated in main.
static uint8_t g_menu[0x40];
static int16_t* g_arr1 = nullptr;
static uint16_t* g_arr2 = nullptr;

static void bindAll() {
    namespace c2 = cursor2_move_detail;
    c2::p_menuEntrytable = reinterpret_cast<uint8_t*>(g_entrytable);
    c2::p_xyzSelection2  = reinterpret_cast<int32_t*>(g_xyz);
}

static void resetRows(int n, int base) {
    std::memset(g_grp, 0, sizeof(g_grp));
    std::memset(g_subs, 0, sizeof(g_subs));
    for (int k = 0; k < 8; ++k) {
        // row k's attach group -> its sub-entry array (5 subs: sub[4] is read).
        g_grp[k].count = 5;
        g_grp[k].sub_ptr = g_subs[k];
        menuAttachShadow(k * 0x94).attach = &g_grp[k];
    }
    *reinterpret_cast<int32_t*>(g_xyz + 0xa0) = base;
    (void)n;
}

int main() {
    namespace c2 = cursor2_move_detail;

    // arr1/arr2 must sit below 4GB (the _menuwk pointer fields are read as
    // 32-bit zero-extended words by the port).
    void* lo = mmap(nullptr, 0x20, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_arr1 = reinterpret_cast<int16_t*>(lo);
    g_arr2 = reinterpret_cast<uint16_t*>(static_cast<char*>(lo) + 0x10);

    // The happy-path fixture (type 2, n 7, base 1000):
    //   k  type  off  target  val     ->  final   outcome
    //   0  0x05   0    -     0x5A0000 ->  0x5A0000 SKIP (type <= 14)
    //   1  0x10   1   1014   1014     ->  1014    NO CHANGE (val == target)
    //   2  0x11   2   1028   1036     ->  1029    small down (gap 8)
    //   3  0x0e   0    -     0x5B0000 ->  0x5B0000 SKIP (type 14 == 14)
    //   4  0x12   3   1042    990     ->  1130    large up (gap 52)
    //   5  0x13   4   1056   1150     ->  1010    large down (gap 94)
    //   6  0x14   5   1070   1064     ->  1071    small up (gap 6)
    const int16_t types[] = {0x05, 0x10, 0x11, 0x0e, 0x12, 0x13, 0x14};
    const uint16_t offs[] = {0, 1, 2, 0, 3, 4, 5};

    // ── Phase 1: full happy path ────────────────────────────────────────────
    bindAll();
    g_entrytable[2] = {7, 0};
    resetRows(7, 1000);
    *slot(0) = 0x5A0000;
    *slot(1) = 1014;
    *slot(2) = 1036;
    *slot(3) = 0x5B0000;
    *slot(4) = 990;
    *slot(5) = 1150;
    *slot(6) = 1064;
    std::memcpy(g_arr1, types, sizeof(types));
    std::memcpy(g_arr2, offs, sizeof(offs));
    *reinterpret_cast<int16_t*>(g_menu + 0x00) = 2;
    *reinterpret_cast<uint32_t*>(g_menu + 0x34) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_arr1));
    *reinterpret_cast<uint32_t*>(g_menu + 0x38) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_arr2));

    impl_Cursor2_Move(g_menu);

    static const int32_t want1[] = {0x5A0000, 1014, 1029, 0x5B0000, 1130,
                                    1010, 1071};
    for (int k = 0; k < 7; ++k)
        CHECK(*slot(k) == want1[k],
              "phase1 slot final value");  // per-k message below on failure
    if (*slot(0) != 0x5A0000) std::printf("  k0: got %d want 0x5A0000 (skip)\n", *slot(0));
    if (*slot(1) != 1014) std::printf("  k1: got %d want 1014 (no change)\n", *slot(1));
    if (*slot(2) != 1029) std::printf("  k2: got %d want 1029 (small down)\n", *slot(2));
    if (*slot(3) != 0x5B0000) std::printf("  k3: got %d want 0x5B0000 (skip)\n", *slot(3));
    if (*slot(4) != 1130) std::printf("  k4: got %d want 1130 (large up)\n", *slot(4));
    if (*slot(5) != 1010) std::printf("  k5: got %d want 1010 (large down)\n", *slot(5));
    if (*slot(6) != 1071) std::printf("  k6: got %d want 1071 (small up)\n", *slot(6));

    // ── Phase 2: n <= 0 gate (negative control) ─────────────────────────────
    // The row count for type 2 is 0: the gate (cmp #0; ble) returns before
    // any row is read. Every slot keeps its fresh sentinel.
    for (int k = 0; k < 8; ++k) *slot(k) = 0x60 + k;
    g_entrytable[2] = {0, 0};
    impl_Cursor2_Move(g_menu);
    for (int k = 0; k < 8; ++k)
        CHECK(*slot(k) == 0x60 + k, "phase2 slot untouched (n = 0 gate)");

    // Also lock the negative-count case (ble is signed).
    for (int k = 0; k < 8; ++k) *slot(k) = 0x70 + k;
    g_entrytable[2] = {-1, 0};
    impl_Cursor2_Move(g_menu);
    for (int k = 0; k < 8; ++k)
        CHECK(*slot(k) == 0x70 + k, "phase2b slot untouched (n = -1 gate)");

    // ── Phase 3: unbound command_attach seam (negative control) ─────────────
    // The hardening return: a null row base returns before any dereference
    // (the original would fault); every slot keeps its sentinel.
    g_entrytable[2] = {7, 0};
    for (int k = 0; k < 8; ++k) *slot(k) = 0x80 + k;
    for (int k = 0; k < 8; ++k) menuAttachShadow(k * 0x94).attach = nullptr;
    impl_Cursor2_Move(g_menu);
    for (int k = 0; k < 8; ++k)
        CHECK(*slot(k) == 0x80 + k, "phase3 slot untouched (unbound row)");
    for (int k = 0; k < 8; ++k) menuAttachShadow(k * 0x94).attach = &g_grp[k];

    // A group with fewer than 5 sub entries has no sub[4] on the host (the
    // original's sub array is always attach1max entries long): skipped, no
    // out-of-bounds access.
    for (int k = 0; k < 8; ++k) *slot(k) = 0x88 + k;
    for (int k = 0; k < 8; ++k) g_grp[k].count = 4;
    impl_Cursor2_Move(g_menu);
    for (int k = 0; k < 8; ++k)
        CHECK(*slot(k) == 0x88 + k, "phase3b slot untouched (group has < 5 subs)");
    for (int k = 0; k < 8; ++k) g_grp[k].count = 5;

    // ── Phase 4: loop-bound lock (n = 2) ────────────────────────────────────
    // n = 2: entry 0 (skip) and entry 1 (val 1014 == target 1014: no
    // change) are processed, then k = 2 >= n returns. Entries 2-6 keep
    // their sentinels despite valid rows and processed-looking types.
    g_entrytable[2] = {2, 0};
    for (int k = 0; k < 8; ++k) *slot(k) = 0x9000 + k;
    *slot(1) = 1014;
    impl_Cursor2_Move(g_menu);
    CHECK(*slot(0) == 0x9000, "phase4 k0 untouched (skip)");
    CHECK(*slot(1) == 1014, "phase4 k1 no change (val == target)");
    for (int k = 2; k < 7; ++k)
        CHECK(*slot(k) == 0x9000 + k, "phase4 slot untouched (k >= n)");

    // ── Phase 5: the smlabb 16-bit sign-extension ──────────────────────────
    // n = 2, both type 0x10, base 1000:
    //   k0: off = 259 (0x0103) -> (int16)259 = 259 -> target = 1000 + 3626
    //        = 4626. val = 1042 < target -> UP: nv = 1042 + 7 = 1049;
    //        target (4626) > val + 0x2a (1084) -> nv += 133 -> 1182.
    //        (An 8-bit-only offset would give target = 1042 -> untouched.)
    //   k1: off = 0x8000 -> (int16) = -32768 -> target = 1000 - 458752 =
    //        -457752. val = 1042 > target -> DOWN: nv = 1042 - 7 = 1035;
    //        target < val - 0x2a (1000) -> nv -= 133 -> 902.
    //        (An unsigned 16-bit read would give target = 459752 -> up to
    //        1182 instead of down to 902.)
    g_entrytable[2] = {2, 0};
    resetRows(2, 1000);
    for (int k = 0; k < 8; ++k) *slot(k) = 0xA000 + k;
    *slot(0) = 1042;
    *slot(1) = 1042;
    g_arr1[0] = 0x10;
    g_arr1[1] = 0x10;
    g_arr2[0] = 259;
    g_arr2[1] = 0x8000;
    impl_Cursor2_Move(g_menu);
    CHECK(*slot(0) == 1182, "phase5 k0 large up (smlabb 16-bit: 259*14)");
    CHECK(*slot(1) == 902, "phase5 k1 large down (smlabb sign: 0x8000)");

    if (failures == 0)
        std::printf("cursor2_move: all checks passed\n");
    return failures ? 1 : 0;
}
