// Locks the Allmenu_Arrow_Pomove (0x21f519) port against the disassembly.
//
// Pomove is the all-menu arrow position move. The original's disassembly
// (61 instructions, 0x21f518-0x21f5d6, literal pool 0x21f5d8 = 0x6f32f0)
// fixes the operation order:
//   1. top = MMenu_Gettop(param)            0x21f528
//   2. field_28 != 0: y = *(int32*)0x6f059bc (0x21f53a),
//         local2c = y + 8                    (0x21f53e),
//         num = y * y                        (0x21f542)
//      field_28 == 0: local2c = -0x48        (0x21f5c8),
//         num = 0x1900                       (0x21f5d2)
//      div = num / param_2 via __aeabi_idiv  (0x21f54c, TRUNCATING)
//   3. *(int32*)0x6f059bc = local2c         ALWAYS (0x21f58a)
//   4. xoff = (sel - top)*(xMul + 0x38) + xAdd (0x21f578 rsb lr, r5, lr = sel - top; 0x21f586/0x21f58e)
//      yoff = (top - sel)*yMul + yAdd        (0x21f570 rsb r8, lr, r5 = top - sel; 0x21f598)
//      a    = yoff - div                     (0x21f5a0)
//      b    = a + div * 2                    (0x21f5a6)
//      xd   = param_3 + xoff                 (0x21f5aa)
//   5. *(item1 + 0x34) = 0                   (0x21f59e)
//   6. *(item1 + 0x24) = a                   (0x21f5a4)
//   7. *(item1 + 0x28) = xd                  (0x21f5ae)
//   8. *(item2 + 0x24) = b                   (0x21f5bc)
//   9. *(item2 + 0x28) = xd                  (0x21f5be)
//   10. *(item2 + 0x34) = 0                  (0x21f5c0)
// where item1 = *(command_attach + 0x94*entry + 0xc), item2 = row entry+1
// + 0xc, entry = menu_entrytable[type], xAdd @ 0x6f05878, xMul @ 0x6f05880,
// yAdd @ 0x6f05874, yMul @ 0x6f0587c, the pomove-y state @ 0x6f059bc.
//
// The op log records the function-seam calls (MMenu_Gettop). The division
// is an EABI helper replayed as C `/` (documented in the header); the
// pomoveY write-back and the item stores go through the pointer seams
// directly into the bound fixture arrays (plain `str`s in the original,
// not calls), so their exact values are locked by the content CHECKs.
//
// Phase 1 drives field_28 = 1 (nonzero path, y = 96 -> local2c = 104,
// num = 96*96 = 9216, div = 192 exact) and locks the seam sequence plus
// all store results.
// Phase 2 drives field_28 = 0 (zero path: local2c = -0x48, num = 0x1900,
// div = 6400/48 = 133 — the TRUNCATING remainder 16 is observable) and
// locks the seam sequence plus all store results.
// Phase 3 is the negative control: command_attach unbound -> items null ->
// no stores; the pomoveY write-back still occurs.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_arrow_pomove.h"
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

static int32_t g_entrytable[32];   // 0x616918
// The rows' move records (item1 / item2): SprMoveEntry-sized (0x38 bytes on the
// ARM build, 0x40 on a 64-bit host), reached through the command_attach shadow
// rows (menuAttachShadow(row * 0x94).move) — the host-correct row resolution;
// there are no raw row words, so reading the row as host pointers fails here.
// The original's +0x24 / +0x28 / +0x34 stores are SprMoveEntry tgtX / tgtY / done.
static int32_t g_pmf[4];           // 0x6f05874
static SprMoveEntry g_item1;
static SprMoveEntry g_item2;
static void bindRows() {
    menuAttachShadow(5 * 0x94).move = &g_item1;   // command_attach row 5 (entry) +0xc
    menuAttachShadow(6 * 0x94).move = &g_item2;   // command_attach row 6 (entry+1) +0xc
}
static void unbindRows() {
    for (int r = 0; r < 8; ++r) menuAttachShadow(r * 0x94).move = nullptr;
}
static int32_t g_pomoveY;          // 0x6f059bc

static const int TOP = 3;
static int g_gettopN = 0;
static int f_gettop(void* p) {
    (void)p;
    ++g_gettopN;
    logOp(OP_GETTOP, 0, 0);
    return TOP;
}

static void bindAll() {
    namespace ap = allmenuarrowpomove_detail;
    ap::bindMenuGettop(f_gettop);
    ap::p_menuEntrytable = g_entrytable;
    bindRows();
    ap::p_pmenufunc0 = g_pmf;
    ap::p_pomoveY = &g_pomoveY;
}
static void unbindCa() {
    unbindRows();
}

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
    namespace ap = allmenuarrowpomove_detail;

    // Fixture geometry:
    //   type = 2, sel = 7, entry = entrytable[2] = 5, d1 = 48, d2 = 64
    //   xAdd = 0x200, xMul = 0x400, yAdd = 0x100, yMul = 0x300
    //   xoff = (sel-top)*(xMul+0x38) + xAdd = (7-3)*(0x400+0x38) + 0x200 = 4320 + 512 = 4832
    //   yoff = (top-sel)*yMul + yAdd       = (3-7)*0x300 + 0x100 = -3072 + 256 = -2816
    //   xd   = 64 + 4832 = 4896   (`rsb r8, lr, r5` = top - sel, `rsb lr, r5, lr` = sel - top: both signs were the other way round before)
    g_m.type = 2;
    g_m.sel_index = 7;
    g_entrytable[2] = 5;
    g_pmf[0] = 0x100;               // yAdd
    g_pmf[1] = 0x200;               // xAdd
    g_pmf[2] = 0x300;               // yMul
    g_pmf[3] = 0x400;               // xMul
    const int32_t XD = 4896;

    // ── Phase 1: field_28 = 1 (nonzero path) ────────────────────────────
    // y = 96 -> local2c = 104, num = 96*96 = 9216, div = 9216/48 = 192
    // a = -2816 - 192 = -3008, b = -3008 + 384 = -2624
    g_m.field_28 = 1;
    g_pomoveY = 96;
    bindAll();
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowPomove(&g_m, 48, 64);

    static const Op exp1[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp1, 1, "phase1 seq");
    CHECK(g_gettopN == 1, "phase1 MMenu_Gettop called once");
    CHECK(g_pomoveY == 104, "phase1 pomoveY advanced to 104");
    CHECK(g_item1.done == 0, "phase1 item1+0x34");
    CHECK(g_item1.tgtX == -3008, "phase1 item1+0x24");
    CHECK(g_item1.tgtY == XD, "phase1 item1+0x28");
    CHECK(g_item2.tgtX == -2624, "phase1 item2+0x24");
    CHECK(g_item2.tgtY == XD, "phase1 item2+0x28");
    CHECK(g_item2.done == 0, "phase1 item2+0x34");

    // ── Phase 2: field_28 = 0 (zero path: num = 0x1900 = 6400) ─────────
    // local2c = -0x48 = -72, num = 6400, div = 6400/48 = 133
    // (6384 = 48*133, remainder 16 -> TRUNCATING division is observable)
    // a = -2816 - 133 = -2949, b = -2949 + 266 = -2683
    g_m.field_28 = 0;
    g_pomoveY = 96;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowPomove(&g_m, 48, 64);

    static const Op exp2[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp2, 1, "phase2 seq");
    CHECK(g_pomoveY == -72, "phase2 pomoveY set to -0x48");
    CHECK(g_item1.done == 0, "phase2 item1+0x34");
    CHECK(g_item1.tgtX == -2949, "phase2 item1+0x24");
    CHECK(g_item1.tgtY == XD, "phase2 item1+0x28");
    CHECK(g_item2.tgtX == -2683, "phase2 item2+0x24");
    CHECK(g_item2.tgtY == XD, "phase2 item2+0x28");
    CHECK(g_item2.done == 0, "phase2 item2+0x34");

    // ── Phase 3: negative control — command_attach unbound ──────────────
    // Items resolve to null -> every store skipped; the pure operations
    // (Gettop, the division, the pomoveY advance) still occur.
    g_m.field_28 = 1;
    g_pomoveY = 96;
    unbindCa();
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowPomove(&g_m, 48, 64);

    static const Op exp3[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp3, 1, "phase3 seq");
    CHECK(g_pomoveY == 104, "phase3 pomoveY still advanced");
    CHECK(allZero(&g_item1, sizeof(g_item1)),
          "phase3 item1 untouched (unbound)");
    CHECK(allZero(&g_item2, sizeof(g_item2)),
          "phase3 item2 untouched (unbound)");

    if (failures == 0)
        std::printf("allmenu_arrow_pomove: all checks passed\n");
    return failures ? 1 : 0;
}
