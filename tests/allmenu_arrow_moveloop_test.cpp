// Locks the Allmenu_Arrow_Moveloop (0x21f661) port against the disassembly.
//
// Moveloop is the all-menu arrow per-frame move loop. The original's
// disassembly (83 instructions, 0x21f660-0x21f764, literal pool
// 0x21f768 = 0x6f32f0) fixes the operation order:
//
//   mod = field_28 % 24 — magic-multiply idiom (0x2aaaaaab,
//     0x21f666..0x21f688), bit-identical to C truncating % 24 over the
//     full short domain.
//
//   if (mod != 12) {                          0x21f68a/0x21f68c
//     if ((field_28 & 7) != 0) return;        0x21f68e/0x21f692 (NO-OP)
//     top  = MMenu_Gettop(param)              0x21f694
//     off  = (sel - top)*(xMul + 0x38) + xAdd 0x21f6d0..0x21f6d8
//     yoff = (top - sel)*yMul + yAdd          0x21f6d6/0x21f6e0
//     x2   = param_2 + off                    0x21f6e6
//     *(item1 + 0x34) = field_28 & 7 (= 0)    0x21f6e4
//     *(item1 + 0x28) = x2                    0x21f6e8
//     *(item1 + 0x24) = yoff                  0x21f6ea
//     *(item2 + 0x24) = yoff                  0x21f6f8
//     *(item2 + 0x28) = x2                    0x21f6fa
//     *(item2 + 0x34) = field_28 & 7 (= 0)    0x21f6fc
//   } else {                                  0x21f68c beq
//     top  = MMenu_Gettop(param)              0x21f704
//     yoff = (top - sel)*yMul + yAdd          0x21f724/0x21f732
//     *(item1 + 0) = (float)(yoff - 30)       0x21f73a/0x21f748/0x21f75a
//     *(item2 + 0) = (float)(yoff + 30)       0x21f746/0x21f752/0x21f75e
//   }
// where item1 = *(command_attach + 0x94*entry + 0xc), item2 = row entry+1
// + 0xc, entry = menu_entrytable[type], xAdd @ 0x6f05878, xMul @ 0x6f05880,
// yAdd @ 0x6f05874, yMul @ 0x6f0587c.
//
// Phase 1 drives field_28 = 8 (branch A, step frame: mask 0) and locks
// the seam-call sequence plus all six store results (content CHECKs).
// Phase 2 drives field_28 = 11 (branch A, non-step: mask 3) — the
// NO-OP: zero operations, MMenu_Gettop not even called.
// Phase 3 drives field_28 = 12 (branch B) and locks the two float stores
// into the items' FIRST WORD (offset +0x0).
// Phase 4 drives field_28 = 36 (36 % 24 == 12 -> branch B: the mod-24
// periodicity, not an equality with 12).
// Phase 5 drives field_28 = -16 (negative: C truncating % gives -16
// != 12 -> branch A step work, exactly like phase 1 — pins that a
// negative field_28 does not fire the float branch).
// Phase 6 is the negative control: command_attach unbound -> items null
// -> no stores; OP_GETTOP still occurs.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_arrow_moveloop.h"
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
    int16_t pad6;       // +0x6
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
// *(item + 0): the first word (SprMoveEntry::curX, f00 - the same offset on both widths) as raw bits.
static int32_t itemWord0(const SprMoveEntry& e) {
    int32_t b;
    std::memcpy(&b, &e, sizeof(b));
    return b;
}

static const int TOP = 3;
static int g_gettopN = 0;
static int f_gettop(void* p) {
    (void)p;
    ++g_gettopN;
    logOp(OP_GETTOP, 0, 0);
    return TOP;
}

static void bindAll() {
    namespace am = allmenuarrowmoveloop_detail;
    am::bindMenuGettop(f_gettop);
    am::p_menuEntrytable = g_entrytable;
    bindRows();
    am::p_pmenufunc0 = g_pmf;
}
static void unbindCa() {
    namespace am = allmenuarrowmoveloop_detail;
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

static int32_t fbits(float f) {
    int32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

int main() {
    namespace am = allmenuarrowmoveloop_detail;

    // Fixture geometry:
    //   type = 2, sel = 7, entry = entrytable[2] = 5, param_2 = 64
    //   xAdd = 0x200, xMul = 0x400, yAdd = 0x100, yMul = 0x300
    //   off  = (7-3)*(0x400+0x38) + 0x200 = 4832, x2 = 64 + 4832 = 4896
    //   yoff = (3-7)*0x300 + 0x100 = -3072 + 256 = -2816
    //   flo  = (float)(-2846), fhi = (float)(-2786)
    g_m.type = 2;
    g_m.sel_index = 7;
    g_entrytable[2] = 5;
    g_pmf[0] = 0x100;               // yAdd
    g_pmf[1] = 0x200;               // xAdd
    g_pmf[2] = 0x300;               // yMul
    g_pmf[3] = 0x400;               // xMul
    const int32_t X2 = 4896;
    const int32_t YOFF = -2816;
    const int32_t FLO = fbits(static_cast<float>(-2816 - 30));  // -2846.0f
    const int32_t FHI = fbits(static_cast<float>(-2816 + 30));  // -2786.0f
    CHECK(FLO == static_cast<int32_t>(0xC531E000u), "float bits of -2846.0f");
    CHECK(FHI == static_cast<int32_t>(0xC52E2000u), "float bits of -2786.0f");

    // ── Phase 1: field_28 = 8 (branch A, step frame, mask 0) ─────────
    g_m.field_28 = 8;
    bindAll();
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowMoveloop(&g_m, 64);

    static const Op exp1[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp1, 1, "phase1 seq");
    CHECK(g_gettopN == 1, "phase1 MMenu_Gettop called once");
    CHECK(g_item1.done == 0, "phase1 item1+0x34");
    CHECK(g_item1.tgtY == X2, "phase1 item1+0x28");
    CHECK(g_item1.tgtX == YOFF, "phase1 item1+0x24");
    CHECK(g_item2.tgtX == YOFF, "phase1 item2+0x24");
    CHECK(g_item2.tgtY == X2, "phase1 item2+0x28");
    CHECK(g_item2.done == 0, "phase1 item2+0x34");

    // ── Phase 2: field_28 = 11 (branch A, non-step: NO-OP) ───────────
    g_m.field_28 = 11;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowMoveloop(&g_m, 64);

    checkSeq(exp1, 0, "phase2 seq (no-op)");
    CHECK(g_gettopN == 0, "phase2 MMenu_Gettop NOT called");
    CHECK(allZero(&g_item1, sizeof(g_item1)),
          "phase2 item1 untouched");
    CHECK(allZero(&g_item2, sizeof(g_item2)),
          "phase2 item2 untouched");

    // ── Phase 3: field_28 = 12 (branch B: float stores at +0x0) ──────
    g_m.field_28 = 12;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowMoveloop(&g_m, 64);

    static const Op exp3[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp3, 1, "phase3 seq");
    CHECK(g_gettopN == 1, "phase3 MMenu_Gettop called once");
    CHECK(itemWord0(g_item1) == FLO, "phase3 item1+0x0 = (float)(yoff-30)");
    CHECK(itemWord0(g_item2) == FHI, "phase3 item2+0x0 = (float)(yoff+30)");
    CHECK(g_item1.tgtX == 0 && g_item1.tgtY == 0 &&
          g_item1.done == 0,
          "phase3 item1 other words untouched");
    CHECK(g_item2.tgtX == 0 && g_item2.tgtY == 0 &&
          g_item2.done == 0,
          "phase3 item2 other words untouched");

    // ── Phase 4: field_28 = 36 (36 % 24 == 12 -> branch B) ───────────
    g_m.field_28 = 36;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowMoveloop(&g_m, 64);

    checkSeq(exp3, 1, "phase4 seq (36 -> branch B)");
    CHECK(itemWord0(g_item1) == FLO, "phase4 item1+0x0 = (float)(yoff-30)");
    CHECK(itemWord0(g_item2) == FHI, "phase4 item2+0x0 = (float)(yoff+30)");

    // ── Phase 5: field_28 = -16 (negative -> branch A step work) ─────
    // C truncating % : -16 % 24 == -16 != 12, and the ARM magic idiom is
    // bit-identical over the full short domain -> branch A, mask (-16)&7 = 0.
    g_m.field_28 = -16;
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowMoveloop(&g_m, 64);

    checkSeq(exp1, 1, "phase5 seq (negative -> branch A)");
    CHECK(g_gettopN == 1, "phase5 MMenu_Gettop called once");
    CHECK(g_item1.tgtX == YOFF, "phase5 item1+0x24");
    CHECK(g_item2.tgtY == X2, "phase5 item2+0x28");

    // ── Phase 6: negative control — command_attach unbound ───────────
    // Items resolve to null -> every store skipped; OP_GETTOP still occurs.
    g_m.field_28 = 8;
    unbindCa();
    resetItems();
    g_opsN = 0;
    g_gettopN = 0;
    impl_AllmenuArrowMoveloop(&g_m, 64);

    static const Op exp6[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp6, 1, "phase6 seq (unbound)");
    CHECK(allZero(&g_item1, sizeof(g_item1)),
          "phase6 item1 untouched (unbound)");
    CHECK(allZero(&g_item2, sizeof(g_item2)),
          "phase6 item2 untouched (unbound)");

    if (failures == 0)
        std::printf("allmenu_arrow_moveloop: all checks passed\n");
    return failures ? 1 : 0;
}
