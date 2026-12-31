// Locks the DispBright (0x17ca45) port against the disassembly.
//
// DispBright is the two-sprite brightness HUD draw (68 instructions,
// 0x17ca44-0x17cb21): UNSIGNED clamp param_2 into 0..5 (cmp r6,r1; it ge;
// mov.ge), two __aeabi_idiv chains ((clamp<<7)/5 and (clamp<<5)/5, signed
// truncate-toward-zero), a NEON widen per value (vdup.32 -> vshr.s64 #0x20
// -> vshl.I64 #0x18 == (uint64_t)(int64_t)a << 24), the two colour words
// split (low | 0x808080 / 0x104040, high | 0), and two _regsprite records
// (6 words at 0x5bc628) pushed through getTxmDatHead(gamespman, 0x119 /
// 0x117) + entryFastSprite1(0, head, &rsp) — the second a tail b.w.
//
// The exact operation sequence locked here:
//   GETTXM(gamespman, 0x119)
//   [rsp+16, rsp+20] = {a1 words}            (strd BEFORE the fetch)
//   [rsp+4] = 0x31, [rsp+0] = 0x8000, [rsp+12] = 0x5a, [rsp+8] = param_1
//   ENTRYFAST(0, head1, &rsp)
//   GETTXM(gamespman RE-READ, 0x117)
//   [rsp+16, rsp+20] = {a2 words}
//   [rsp+8] = param_1 - 2
//   [rsp+0] = 0x40008000, [rsp+12] = 0x63, [rsp+4] = 0x30
//   ENTRYFAST(0, head2, &rsp)                (tail)
//
// Brightness table (a1 = (c<<7)/5, a2 = (c<<5)/5 for c in 0..5):
//   c=0: a1=0   a2=0   | c=1: a1=25  a2=6  | c=2: a1=51  a2=12
//   c=3: a1=76  a2=19  | c=4: a1=102 a2=25 | c=5: a1=128 a2=32
//   a<<24 -> words: 25 -> 0x19000000, 51 -> 0x33000000, 76 -> 0x4c000000,
//   102 -> 0x66000000, 128 -> 0x80000000, 6 -> 0x06000000, 12 -> 0x0c000000,
//   19 -> 0x13000000, 32 -> 0x20000000 (high32 always 0 in this range).
//
// Clamp checks (the decompiler's signed `param_2 < 6` is WRONG): c = 6,
// 100, -1, INT_MAX all clamp to 5 (5u >= (u32)param_2).
#include "graphics/dispbright.h"
#include <cstdint>
#include <cstdio>

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL(%d): %s\n", __LINE__, msg); \
            failures++; \
        } \
    } while (0)

// ── The recording op log ───────────────────────────────────────────────────
enum OpKind {
    OP_NONE = 0,
    OP_GETTXM,   // p = gamespman, i1 = id
    OP_ENTRYFAST // p = head, p2 = sprite (the third arg)
};
struct Op {
    int kind;
    void* p;
    void* p2;
    int32_t i1;
};
static Op g_ops[64];
static int g_opsN = 0;

// ── Fixtures ───────────────────────────────────────────────────────────────
static void* g_spman = reinterpret_cast<void*>(0xABC0DE01);  // gamespman value
static void* g_head1 = reinterpret_cast<void*>(0x41414141);  // fetch result
static void* g_head2 = reinterpret_cast<void*>(0x42424242);
static uint32_t g_rsp[6];
static uint32_t g_snap[6];  // rsp snapshot taken at the first sprite call

static void resetAll() {
    g_opsN = 0;
    for (int i = 0; i < 6; i++) g_rsp[i] = 0xDEADu;
    g_head1 = reinterpret_cast<void*>(0x41414141);
    g_head2 = reinterpret_cast<void*>(0x42424242);
}

static void* f_getTxmDatHead(void* gamespman, int32_t id) {
    Op op;
    op.kind = OP_GETTXM;
    op.p = gamespman;
    op.p2 = nullptr;
    op.i1 = id;
    g_ops[g_opsN++] = op;
    return id == 0x119 ? g_head1 : g_head2;
}

static void f_entryFastSprite1(void* hwin, void* head, void* sprite) {
    Op op;
    op.kind = OP_ENTRYFAST;
    op.p = head;
    op.p2 = sprite;
    op.i1 = 0;
    (void)hwin;
    g_ops[g_opsN++] = op;
    // Snapshot the rsp words at the FIRST sprite call (op index 1) to lock
    // the intermediate (sprite-1) state: by the second fetch the second
    // sprite's colour words + param_1-2 are already written.
    if (g_opsN == 2) {
        for (int i = 0; i < 6; i++) g_snap[i] = g_rsp[i];
    }
}

static void bindFixtures() {
    dispbright_detail::bindGetTxmDatHead(f_getTxmDatHead);
    dispbright_detail::bindEntryFastSprite1(f_entryFastSprite1);
    dispbright_detail::p_gamespman = &g_spman;
    dispbright_detail::p_rsp = g_rsp;
}

// One full scenario: run impl_DispBright and verify the op sequence + the
// exact final rsp words for a given clamp value c (0..5) and param_1.
static void runScenario(int32_t param_2, int32_t param_1,
                        uint32_t expA1Lo, uint32_t expA2Lo) {
    resetAll();
    impl_DispBright(param_1, param_2);

    // The op sequence.
    CHECK(g_opsN == 4, "op count == 4");
    if (g_opsN != 4) return;
    CHECK(g_ops[0].kind == OP_GETTXM && g_ops[0].p == g_spman &&
              g_ops[0].i1 == 0x119,
          "op0 getTxm(gamespman, 0x119)");
    CHECK(g_ops[1].kind == OP_ENTRYFAST && g_ops[1].p == g_head1 &&
              g_ops[1].p2 == reinterpret_cast<void*>(g_rsp),
          "op1 entryFast(0, head1, &rsp)");
    CHECK(g_ops[2].kind == OP_GETTXM && g_ops[2].p == g_spman &&
              g_ops[2].i1 == 0x117,
          "op2 getTxm(gamespman, 0x117)");
    CHECK(g_ops[3].kind == OP_ENTRYFAST && g_ops[3].p == g_head2 &&
              g_ops[3].p2 == reinterpret_cast<void*>(g_rsp),
          "op3 entryFast(0, head2, &rsp)");

    // The intermediate state (after sprite 1, captured at the second fetch).
    CHECK(g_snap[0] == 0x8000u, "intermediate rsp[0] = 0x8000");
    CHECK(g_snap[1] == 0x31u, "intermediate rsp[1] = 0x31");
    CHECK(g_snap[2] == static_cast<uint32_t>(param_1),
          "intermediate rsp[2] = param_1");
    CHECK(g_snap[3] == 0x5au, "intermediate rsp[3] = 0x5a");
    CHECK(g_snap[4] == expA1Lo | 0x808080u, "intermediate rsp[4] = a1|0x808080");
    CHECK(g_snap[5] == 0u, "intermediate rsp[5] = a1hi | 0 == 0");

    // The final state (after sprite 2).
    CHECK(g_rsp[0] == 0x40008000u, "final rsp[0] = 0x40008000");
    CHECK(g_rsp[1] == 0x30u, "final rsp[1] = 0x30");
    CHECK(g_rsp[2] == static_cast<uint32_t>(param_1 - 2),
          "final rsp[2] = param_1 - 2");
    CHECK(g_rsp[3] == 0x63u, "final rsp[3] = 0x63");
    CHECK(g_rsp[4] == expA2Lo | 0x104040u, "final rsp[4] = a2|0x104040");
    CHECK(g_rsp[5] == 0u, "final rsp[5] = a2hi | 0 == 0");
}

int main() {
    bindFixtures();

    // The full brightness table, param_1 = 777 (rsp[2] = 777 / 775).
    runScenario(0, 777, 0x00000000u, 0x00000000u);  // c=0: a1=0, a2=0
    runScenario(1, 777, 0x19000000u, 0x06000000u);  // c=1: a1=25, a2=6
    runScenario(2, 777, 0x33000000u, 0x0c000000u);  // c=2: a1=51, a2=12
    runScenario(3, 777, 0x4c000000u, 0x13000000u);  // c=3: a1=76, a2=19
    runScenario(4, 777, 0x66000000u, 0x19000000u);  // c=4: a1=102, a2=25
    runScenario(5, 777, 0x80000000u, 0x20000000u);  // c=5: a1=128, a2=32

    // The UNSIGNED clamp: 6 and 100 wrap past 5.
    runScenario(6, 100, 0x80000000u, 0x20000000u);   // c=5
    runScenario(100, 100, 0x80000000u, 0x20000000u); // c=5

    // Negative param_2: the hardware clamps to 5 (the decompiler's signed
    // `param_2 < 6` would have fed -1 into the division — a decode trap
    // locked against here).
    runScenario(-1, 100, 0x80000000u, 0x20000000u);          // c=5
    runScenario(INT32_MAX, 100, 0x80000000u, 0x20000000u);   // c=5

    // param_1 = -5 (0xfffffffb): rsp[2] wraps as a 32-bit store.
    {
        resetAll();
        impl_DispBright(-5, 0);
        CHECK(g_opsN == 4, "negative param_1: op count == 4");
        CHECK(g_rsp[2] == static_cast<uint32_t>(-5 - 2),
              "final rsp[2] = -7 as u32");
        CHECK(g_snap[2] == static_cast<uint32_t>(-5),
              "intermediate rsp[2] = -5 as u32");
    }

    // Unbound seams: no calls recorded, but the rsp stores still happen
    // (they are independent of the seams) and no crash.
    {
        dispbright_detail::s_getTxmDatHead = nullptr;
        dispbright_detail::s_entryFastSprite1 = nullptr;
        resetAll();
        impl_DispBright(5, 3);
        CHECK(g_opsN == 0, "unbound: no callee ops");
        CHECK(g_rsp[0] == 0x40008000u, "unbound: stores still happen");
        CHECK(g_rsp[4] == (0x13000000u | 0x104040u), "unbound: a2 = 19 for c=3");
        dispbright_detail::bindGetTxmDatHead(f_getTxmDatHead);
        dispbright_detail::bindEntryFastSprite1(f_entryFastSprite1);
    }

    // Null p_rsp: no crash, no stores, calls still recorded with a null
    // sprite pointer (the port passes nullptr for an unbound rsp slot).
    {
        dispbright_detail::p_rsp = nullptr;
        resetAll();
        impl_DispBright(5, 3);
        CHECK(g_opsN == 4, "null rsp: calls still happen");
        CHECK(g_ops[1].p2 == nullptr, "null rsp: sprite arg is null");
        CHECK(g_ops[3].p2 == nullptr, "null rsp: sprite arg is null");
        dispbright_detail::p_rsp = g_rsp;
    }

    if (failures == 0) std::printf("all dispbright tests passed\n");
    return failures;
}
