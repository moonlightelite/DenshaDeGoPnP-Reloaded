// Locks the Allmenu_Arrow_Inmove (0x21ea91) port against the disassembly.
//
// Inmove is the all-menu arrow in-motion shuffle. The original's disassembly
// (56 instructions, 0x21ea90-0x21eb3a, literal pool 0x21eb40 = 0x6f32f0)
// fixes, for each loop iteration i = 0, 1:
//   1. r1 = rand()          0x17c340  (0x21eaba, top of the iteration)
//   2. *(item_i + 0x28) = xoff       (0x21eb10) where
//      xoff = (sel - top)*(xMul + 0x38) + xAdd - 0x14
//             + ((r1 % 2) * 0x28)     (0x21eaee/0x21eb00/0x21eb02)
//   3. *(item_i + 0x24) = yoff       (0x21eb12) where
//      yoff = (top - sel)*yMul + yAdd (0x21eb08)
//   4. *(item_i + 0x34) = 0          (0x21eb14)
//   5. r2 = rand()          0x17c340  (0x21eb16, AFTER the item stores)
//   6. rand_cursor[i] = (r1 % 2) * 100 + (r2 % 8) + 6
//      (0x21eb1a-0x21eb2e, the % idioms are C's truncating % exactly)
// where top = MMenu_Gettop(param) (0x21eaaa, ONCE, before the loop),
// item_i = *(command_attach + 0x94*(entry+i) + 0xc), entry =
// menu_entrytable[type], xAdd @ 0x6f05878, xMul @ 0x6f05880,
// yAdd @ 0x6f05874, yMul @ 0x6f0587c, rand_cursor @ 0x6f059f0.
//
// The op log records the function-seam calls (MMenu_Gettop, rand). The item
// stores and the rand_cursor stores go through the pointer seams directly
// into the bound fixture arrays (plain `str`s in the original, not calls),
// so their exact offsets and values are locked by the content CHECKs.
//
// Phase 1 drives the full two iterations with a deterministic rand fixture
// (sequence 0x12345678, 5, 299, 7) and locks all 5 seam-call operations.
// Phase 2 is the negative control: rand seam + rand_cursor unbound -> no
// OP_RAND operations, no jitter (both x offsets equal), cursor untouched.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_arrow_inmove.h"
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
    OP_RAND,         // rand() — a = call index (1..n), b = value returned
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
// The rows' move records (item_i): SprMoveEntry-sized (0x38 bytes on the ARM
// build, 0x40 on a 64-bit host), reached through the command_attach shadow
// rows (menuAttachShadow(row * 0x94).move) — the host-correct row resolution;
// the raw row words stay zero, so reading the row as host pointers fails here.
// The original's +0x24 / +0x28 / +0x34 stores are SprMoveEntry tgtX / tgtY / done.
static int32_t g_pmf[4];           // 0x6f05874
static SprMoveEntry g_item1;
static SprMoveEntry g_item2;
static int32_t g_rc[2];            // 0x6f059f0

static const int TOP = 3;
static int g_gettopN = 0;
static int f_gettop(void* p) {
    (void)p;
    ++g_gettopN;
    logOp(OP_GETTOP, 0, 0);
    return TOP;
}

// Deterministic rand: values in call order (iteration 1: 0x12345678, 5 —
// 0x12345678 is EVEN -> no jitter; iteration 2: 299, 7 — 299 is ODD -> +0x28).
static const int32_t RANDV[4] = {0x12345678, 5, 299, 7};
static int g_randN = 0;
static int f_rand() {
    int32_t v = RANDV[g_randN < 4 ? g_randN : 3];
    ++g_randN;
    logOp(OP_RAND, g_randN, v);
    return (int)v;
}

static void bindAll() {
    namespace ai = allmenuarrowinmove_detail;
    ai::bindMenuGettop(f_gettop);
    ai::bindRand(f_rand);
    ai::p_menuEntrytable = g_entrytable;
    ai::p_pmenufunc0 = g_pmf;
    ai::p_randCursor = g_rc;
}
static void unbindRand() {
    namespace ai = allmenuarrowinmove_detail;
    ai::s_rand = nullptr;
    ai::p_randCursor = nullptr;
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
    g_item1.done = g_item2.done = 0x7777;   // sentinel: the +0x34 clear must be a real store
}

int main() {
    namespace ai = allmenuarrowinmove_detail;

    // Fixture geometry:
    //   type = 2, sel = 7, entry = entrytable[2] = 5
    //   xAdd = 0x200, xMul = 0x400, yAdd = 0x100, yMul = 0x300
    //   xoff base = (7-3)*(0x400+0x38) + 0x200 - 0x14
    //              = 4*1080 + 512 - 20 = 4812
    //   yoff      = (3-7)*0x300 + 0x100 = -3072 + 256 = -2816
    g_m.type = 2;
    g_m.sel_index = 7;
    g_entrytable[2] = 5;
    menuAttachShadow(5 * 0x94).move = &g_item1;   // command_attach row 5 (entry) +0xc
    menuAttachShadow(6 * 0x94).move = &g_item2;   // command_attach row 6 (entry+1) +0xc
    g_pmf[0] = 0x100;               // yAdd
    g_pmf[1] = 0x200;               // xAdd
    g_pmf[2] = 0x300;               // yMul
    g_pmf[3] = 0x400;               // xMul
    bindAll();
    const int32_t XOFF0 = 4812;     // even r1 -> +0
    const int32_t XOFF1 = 4812 + 0x28;  // odd  r1 -> +40
    const int32_t YOFF = -2816;

    // ── Phase 1: full two iterations ─────────────────────────────────────
    resetItems();
    g_rc[0] = -1;
    g_rc[1] = -1;
    g_opsN = 0;
    g_gettopN = 0;
    g_randN = 0;
    impl_AllmenuArrowInmove(&g_m);

    static const Op exp1[] = {
        {OP_GETTOP, 0, 0},
        {OP_RAND, 1, 0x12345678},
        {OP_RAND, 2, 5},
        {OP_RAND, 3, 299},
        {OP_RAND, 4, 7},
    };
    checkSeq(exp1, 5, "phase1 seq");
    CHECK(g_gettopN == 1, "phase1 MMenu_Gettop called exactly once");
    CHECK(g_item1.tgtY == XOFF0, "phase1 item1+0x28");
    CHECK(g_item1.tgtX == YOFF, "phase1 item1+0x24");
    CHECK(g_item1.done == 0, "phase1 item1+0x34");
    CHECK(g_item2.tgtY == XOFF1, "phase1 item2+0x28 (jittered)");
    CHECK(g_item2.tgtX == YOFF, "phase1 item2+0x24");
    CHECK(g_item2.done == 0, "phase1 item2+0x34");
    CHECK(g_rc[0] == 11 && g_rc[1] == 113, "phase1 rand_cursor values");
    // The raw ARM offsets must not have been used: on a 64-bit host they are curIX / curIY / mode.
    CHECK(g_item1.curIX == 0 && g_item1.curIY == 0 && g_item1.mode == 0 &&
          g_item2.curIX == 0 && g_item2.curIY == 0 && g_item2.mode == 0,
          "phase1 the other entry words are untouched (named fields, not raw ARM offsets)");

    // ── Phase 2: negative control — rand seam + cursor unbound ──────────
    // Unbound rand -> 0 (even -> no jitter, no OP_RAND); unbound cursor ->
    // the RC store is skipped. Items are still written (xoff without jitter).
    unbindRand();
    resetItems();
    g_rc[0] = -1;
    g_rc[1] = -1;
    g_opsN = 0;
    g_gettopN = 0;
    g_randN = 0;
    impl_AllmenuArrowInmove(&g_m);

    static const Op exp2[] = {
        {OP_GETTOP, 0, 0},
    };
    checkSeq(exp2, 1, "phase2 seq");
    CHECK(g_item1.tgtY == XOFF0 && g_item2.tgtY == XOFF0,
          "phase2 both x offsets unjittered");
    CHECK(g_rc[0] == -1 && g_rc[1] == -1,
          "phase2 rand_cursor untouched (unbound)");

    if (failures == 0)
        std::printf("allmenu_arrow_inmove: all checks passed\n");
    return failures ? 1 : 0;
}
