// Locks the Allmenu_Arrow_Enmove (0x21eb45) port against the disassembly.
//
// Enmove is the all-menu arrow exit motion. The original's disassembly (66
// instructions, 0x21eb44-0x21ec10, literal pool 0x21ec14 = 0x6f32f0) fixes:
//   1. top = MMenu_Gettop(param)          0x219c44
//   2. *(item1 + 8) = 0x3e99999a          UNCONDITIONAL (before the branch)
//   3-8. (state != 1): item1: +0x28 = off, +0x24 = 0x2ee, +0x34 = 0
//            (state != 1): item2: +0x24 = 0x2ee, +0x28 = off, +0x34 = 0
//            (state == 1): item1: +0x28 = off, +0x24 = 0xfffffda8, +0x34 = 0
//            (state == 1): item2: +0x24 = 0xfffffda8, +0x28 = off, +0x34 = 0
//   where off = (sel_index - top) * (xMul + 0x38) + xAdd,
//   item1 = *(command_attach + 0x94*entry + 0xc), item2 = row entry+1 +0xc,
//
// The op log records the function-seam calls (MMenu_Gettop). The seven
// stores go through the pointer seams directly into the bound item arrays
// (the original executes them as plain `str`s, not calls), so their exact
// offsets and values are locked by the content CHECKs below.
//
// Phase 1 drives it with state_b = 0 (branch A): the 0x2ee (734) variant.
// Phase 2 drives it with state_b = 1 (branch B): the 0xfffffda8 (int -600) variant.
// Phase 3 is the negative control: every seam unbound -> zero operations,
// items untouched.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_arrow_enmove.h"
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
    OP_GETTOP = 1,   // MMenu_Gettop(param)
};

struct Op {
    int kind;
    int a;
    int32_t b;
};

static Op g_ops[64];
static int g_opsN = 0;
static void logOp(int kind, int a, int32_t b) {
    if (g_opsN < 64)
        g_ops[g_opsN] = {kind, a, b};
    ++g_opsN;
}

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// _menuwk mirror: fields at the exact original offsets.
struct MenuWk {
    int16_t type;       // +0x0
    int16_t pad2;       // +0x2
    int16_t pad4;       // +0x4
    int16_t state_b;    // +0x6
    int16_t pad8;       // +0x8
    int16_t sel_index;  // +0xa
    int16_t pad[8];     // +0xc .. +0x1b
    int16_t field_28;   // +0x1c
};
static MenuWk g_m;

// Process-global mirrors (32-bit layout in the header comments).
static int32_t g_entrytable[32];   // 0x616918
// The rows' move records (item1 / item2): SprMoveEntry-sized (0x38 bytes on the
// ARM build, 0x40 on a 64-bit host), reached through the command_attach shadow
// rows (menuAttachShadow(row * 0x94).move) — the host-correct row resolution;
// there are no raw row words, so reading the row as host pointers fails here.
// The original's +0x24 / +0x28 / +0x34 stores are SprMoveEntry tgtX / tgtY / done.
static int32_t g_pmf[4];           // 0x6f05874 ([0]=yAdd, [1]=xAdd,
                                   //            [2]=yMul, [3]=xMul)
static SprMoveEntry g_item1;       // first command item
static SprMoveEntry g_item2;       // second command item
static void bindRows() {
    menuAttachShadow(5 * 0x94).move = &g_item1;   // command_attach row 5 (entry) +0xc
    menuAttachShadow(6 * 0x94).move = &g_item2;   // command_attach row 6 (entry+1) +0xc
}
static void unbindRows() {
    for (int r = 0; r < 8; ++r) menuAttachShadow(r * 0x94).move = nullptr;
}
// *(item + 8) as the raw 32-bit pattern (SprMoveEntry::factor, f08).
static uint32_t factorBits(const SprMoveEntry& e) {
    uint32_t b;
    std::memcpy(&b, reinterpret_cast<const uint8_t*>(&e) + offsetof(SprMoveEntry, factor), sizeof(b));
    return b;
}

static const int TOP = 3;          // MMenu_Gettop fixture return
static int g_gettopN = 0;

static int f_gettop(void* p) {
    (void)p;
    ++g_gettopN;
    logOp(OP_GETTOP, 0, 0);
    return TOP;
}

static void bindAll() {
    namespace am = allmenuarrowenmove_detail;
    am::bindMenuGettop(f_gettop);
    am::p_menuEntrytable = g_entrytable;
    bindRows();
    am::p_pmenufunc0 = g_pmf;
}
static void unbindAll() {
    namespace am = allmenuarrowenmove_detail;
    am::s_menuGettop = nullptr;
    am::p_menuEntrytable = nullptr;
    unbindRows();
    am::p_pmenufunc0 = nullptr;
}

// Sequence check: compare g_ops[0..n) against the expected array.
static void checkSeq(const Op* exp, int n, const char* phase) {
    if (g_opsN != n) {
        std::printf("FAIL %s: op count %d != %d\n", phase, g_opsN, n);
        ++failures;
        return;
    }
    for (int i = 0; i < n; ++i) {
        if (g_ops[i].kind != exp[i].kind || g_ops[i].a != exp[i].a ||
            g_ops[i].b != exp[i].b) {
            std::printf("FAIL %s op %d: got (%d,%d,%d) want (%d,%d,%d)\n",
                        phase, i, g_ops[i].kind, g_ops[i].a, g_ops[i].b,
                        exp[i].kind, exp[i].a, exp[i].b);
            ++failures;
            return;
        }
    }
}

static void resetItems() {
    std::memset(&g_item1, 0, sizeof(g_item1));
    std::memset(&g_item2, 0, sizeof(g_item2));
}

// allZero(p, n): true iff every byte of p[0..n) is 0 (memcmp against a null
// second operand is UB — compare against a real zero-filled buffer).
static bool allZero(const void* p, size_t n) {
    const unsigned char* b = static_cast<const unsigned char*>(p);
    for (size_t i = 0; i < n; ++i)
        if (b[i]) return false;
    return true;
}

int main() {
    namespace am = allmenuarrowenmove_detail;

    // Fixture geometry (all values small, well within int32 range):
    //   type = 2, sel = 7, entry = entrytable[2] = 5
    //   xAdd = 0x200 (pmf[1]), xMul = 0x400 (pmf[3])
    //   off  = (7-3)*(0x400+0x38) + 0x200 = 4*1080 + 512 = 4832
    g_m.type = 2;
    g_m.sel_index = 7;
    g_entrytable[2] = 5;
    g_pmf[0] = 0x100;               // yAdd (unused by Enmove)
    g_pmf[1] = 0x200;               // xAdd
    g_pmf[2] = 0x300;               // yMul (unused by Enmove)
    g_pmf[3] = 0x400;               // xMul
    bindAll();
    const int32_t OFF = 4832;
    const int32_t F24 = static_cast<int32_t>(0xfffffda8u);  // the int -600 (0xfffffda8)

    // ── Phase 1: state_b = 0 (branch A) ─────────────────────────────────
    g_m.state_b = 0;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowEnmove(&g_m);
    static const Op exp1[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp1, 1, "phase1 seq");
    CHECK(g_gettopN == 1, "phase1 MMenu_Gettop called once");
    CHECK(factorBits(g_item1) == 0x3e99999au, "phase1 item1+8");
    CHECK(g_item1.tgtY == OFF, "phase1 item1+0x28");
    CHECK(g_item1.tgtX == 0x2ee, "phase1 item1+0x24");
    CHECK(g_item1.done == 0, "phase1 item1+0x34");
    CHECK(g_item2.tgtX == 0x2ee, "phase1 item2+0x24");
    CHECK(g_item2.tgtY == OFF, "phase1 item2+0x28");
    CHECK(g_item2.done == 0, "phase1 item2+0x34");

    // ── Phase 2: state_b = 1 (branch B) ─────────────────────────────────
    g_m.state_b = 1;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowEnmove(&g_m);

    static const Op exp2[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp2, 1, "phase2 seq");
    CHECK(g_gettopN == 1, "phase2 MMenu_Gettop called once");
    CHECK(factorBits(g_item1) == 0x3e99999au, "phase2 item1+8");
    CHECK(g_item1.tgtX == F24, "phase2 item1+0x24 (int -600)");
    CHECK(g_item2.tgtX == F24, "phase2 item2+0x24 (int -600)");
    CHECK(g_item1.tgtY == OFF && g_item2.tgtY == OFF,
          "phase2 both items +0x28");
    CHECK(g_item1.done == 0 && g_item2.done == 0,
          "phase2 both items +0x34");

    // ── Phase 3: negative control — every seam unbound ──────────────────
    // Unbound MMenu_Gettop -> top = 0 (no call), unbound entrytable/command
    // attach -> no items, unbound pmenufunc0 -> xAdd = xMul = 0. The original
    // would dereference real globals; the port skips every operation.
    unbindAll();
    g_m.state_b = 0;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowEnmove(&g_m);

    CHECK(g_opsN == 0, "phase3 no operations with all seams unbound");
    CHECK(g_gettopN == 0, "phase3 MMenu_Gettop not called (unbound)");
    CHECK(allZero(&g_item1, sizeof(g_item1)),
          "phase3 item1 untouched");
    CHECK(allZero(&g_item2, sizeof(g_item2)),
          "phase3 item2 untouched");

    if (failures == 0)
        std::printf("allmenu_arrow_enmove: all checks passed\n");
    return failures ? 1 : 0;
}
