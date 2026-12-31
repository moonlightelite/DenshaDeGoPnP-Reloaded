// Locks the Allmenu_Arrow_Stmove (0x21ec19) port against the disassembly.
//
// Stmove is the arrow "start move" driver: two candidate branches (A: the
// first menu row's cursor, B: the second), each gated by `field28 ==
// rand_cursor[N] % 100`, writing one command_attach move record per match
// (row t for A, row t+1 for B). The original's disassembly (103
// instructions, 0x21ec18-0x21ed70) fixes:
//   A gate (0x21ec2e-0x21ec48):
//     gA = rand_cursor[0]  (0x6f59f0)
//     f28 = (int16)(wk+0x1c)
//     if (f28 == gA % 100) -> A else skip to the B gate
//   A body:
//     retA = MMenu_Gettop(wk)      0x219c45   (re-reads field28, 0x21eca4)
//     gA'  = rand_cursor[0]  (RE-READ, 0x21ec7a)
//     type = (int16)(wk+0x0)
//     sel  = (int16)(wk+0xa)
//     t    = menu_entrytable[type].w0   0x616918
//     pm3/pm1/pm2 = pmenufunc[3]/[1]/[2]   0x6f5874..
//     dstA = *(command_attach + t*0x94 + 0xc)  0x6f32f0 (literal pool)
//     pm0  = pmenufunc[0]
//     dstA[0x34] = 0
//     dstA[0x28] = (gA' > 99) ? v28 - 0x14 : v28 + 0x14
//     dstA[0x24] = v24 = pm2*(retA-sel) + pm0
//     (v28 = (pm3+0x38)*(sel-retA) + pm1)
//     -> fall through to the B gate
//   B gate (0x21ec4a-0x21ecd6): gB = rand_cursor[1] (0x6f59f4);
//     if (f28 == gB % 100) -> B else return
//   B body:
//     retB = MMenu_Gettop(wk)
//     gB'  = rand_cursor[1] (RE-READ, 0x21ece2)
//     type/sel/pm3/t/pm0/pm1/pm2 as above
//     dstB = *(command_attach + t*0x94 + 0xa0)
//     dstB[0x24] = v24        (first)
//     dstB[0x28] = (gB' > 99) ? v28 - 0x14 : v28 + 0x14
//     dstB[0x34] = 0
//
// The `% 100` gates are C++ truncated-remainder (the original's magic
// 0x51EB851F computes exactly C `int % 100`, NOT floor — see the port's
// doc block). The MMenu_Gettop fixture replays the callee's verified
// disasm semantics, so the locked values carry the interpolation
// arithmetic end-to-end.
//
// Phase 1: A matches only (gA=102, f28=2, gB=123): 1 GETTOP, A1 path
// (gA > 99 -> -0x14), only rec[t] written.
// Phase 2: B matches only (f28=23): 1 GETTOP, B1 path, only rec[t+1].
// Phase 3: both match (gA=2 -> A2 +0x14, gB=102 -> B1 -0x14): 2 GETTOPs,
// both records written.
// Phase 4 (negative control): MMenu_Gettop UNBOUND with both gates armed:
// 0 GETTOPs, ret = 0, both records written from the ret = 0 values.
// Phase 5: no gate matches (f28=7): 0 GETTOPs, nothing written.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_arrow_stmove.h"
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
    OP_GETTOP = 1,       // MMenu_Gettop(wk)
};

struct Op {
    int kind;
    int slot;
    intptr_t arg;
};

static Op g_ops[16];
static int g_opsN = 0;
static void logOp(int kind, int slot, intptr_t arg) {
    if (g_opsN < 16)
        g_ops[g_opsN] = {kind, slot, arg};
    ++g_opsN;
}

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// The _menuwk mirror (raw bytes): type@0x0, field_8@0x8, sel@0xa, field_12@
// 0xc, field28@0x1c.
static uint8_t g_wk[0x40];

// pmenufunc block (0x6f5874..0x6f5880): [0]=100 [1]=200 [2]=3 [3]=10.
static int g_pm[4] = {100, 200, 3, 10};

// rand_cursor pair (0x6f59f0/0x6f59f4).
static int g_rand[2];

// menu_entrytable (0x616918): row `type=1` holds t = 2 -> dstA = rec[2],
// dstB = rec[3].
static int g_tbl[16];

// command_attach (0x6f32f0): 4 rows of 0x94 bytes; word +0xc of row i points
// at move record i.
// The move records are SprMoveEntry-sized (0x38 bytes on the ARM build, 0x40 on a
// 64-bit host) and reached through the command_attach shadow rows
// (menuAttachShadow(row * 0x94).move) — the host-correct row resolution; there
// are no raw row words, so reading the row as host pointers fails here.
static SprMoveEntry g_rec[4];
// allZero(p, n): true iff every byte of p[0..n) is 0 (a memcmp against a
// short zero literal would read past the literal — out of bounds).
static bool allZero(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i)
        if (b[i]) return false;
    return true;
}

// The original's raw ARM offsets read through the named SprMoveEntry fields:
// +0x24 = f24 tgtX, +0x28 = f28 tgtY, +0x34 = f34 done (on a 64-bit host the
// raw offsets would be curIX / curIY / mode).
static int recWord(int row, int off) {
    switch (off) {
        case 0x24: return g_rec[row].tgtX;
        case 0x28: return g_rec[row].tgtY;
        case 0x34: return g_rec[row].done;
    }
    return -1;
}
static void resetRecords() {
    std::memset(g_rec, 0, sizeof(g_rec));
}

static void setField28(int v) {
    *reinterpret_cast<int16_t*>(g_wk + 0x1c) = static_cast<int16_t>(v);
}

// MMenu_Gettop (0x219c44) — the exact disasm semantics (see the port's doc
// block for the derivation).
static int f_gettop(void* wk) {
    logOp(OP_GETTOP, 0, (intptr_t)wk);
    const uint8_t* w = static_cast<const uint8_t*>(wk);
    const int a = *reinterpret_cast<const int16_t*>(w + 0x8);
    const int b = *reinterpret_cast<const int16_t*>(w + 0xc);
    const uint16_t c = *reinterpret_cast<const uint16_t*>(w + 0xa);
    const int m = (a <= b) ? a : b;               // signed min
    const int r6 = m - (m < 0 ? 1 : 0);
    const int half = r6 >> 1;                     // arithmetic asr #1
    const int r5 = ((static_cast<uint16_t>(m) & 1u) != 0) ? 0 : 1;
    const int t = static_cast<int16_t>(c - half + r5);
    const int clamped = (t < 0) ? 0 : t;
    if (m + clamped >= a)
        return static_cast<int16_t>(
            static_cast<uint16_t>(a) - static_cast<uint16_t>(m));
    return clamped;
}

// Sequence check: compare g_ops[0..n) against the expected array.
static void checkSeq(const Op* exp, int n, const char* phase) {
    if (g_opsN != n) {
        std::printf("FAIL %s: op count %d != %d\n", phase, g_opsN, n);
        ++failures;
        return;
    }
    for (int i = 0; i < n; ++i) {
        if (g_ops[i].kind != exp[i].kind || g_ops[i].slot != exp[i].slot ||
            g_ops[i].arg != exp[i].arg) {
            std::printf("FAIL %s op %d: got (%d,%d,%p) want (%d,%d,%p)\n",
                        phase, i, g_ops[i].kind, g_ops[i].slot,
                        (void*)g_ops[i].arg, exp[i].kind, exp[i].slot,
                        (void*)exp[i].arg);
            ++failures;
            return;
        }
    }
}

// Wire the fixtures into the seams.
static void bindAll() {
    namespace as = allmenu_arrow_stmove_detail;
    as::bindMenuGettop(f_gettop);
    as::p_randCursor = g_rand;
    as::p_pmenufunc = g_pm;
    as::p_menuEntrytable = reinterpret_cast<uint8_t*>(g_tbl);
}

static void armAttach() {
    for (int i = 0; i < 4; ++i) menuAttachShadow(i * 0x94).move = &g_rec[i];
}
static void disarmAttach() {
    for (int i = 0; i < 8; ++i) menuAttachShadow(i * 0x94).move = nullptr;
}

int main() {
    namespace as = allmenu_arrow_stmove_detail;

    // wk: type = 1, field_8 = 8, sel = 3, field_12 = 4 -> MMenu_Gettop = 2.
    std::memset(g_wk, 0, sizeof(g_wk));
    *reinterpret_cast<int16_t*>(g_wk + 0x0) = 1;
    *reinterpret_cast<uint16_t*>(g_wk + 0x8) = 8;
    *reinterpret_cast<int16_t*>(g_wk + 0xa) = 3;
    *reinterpret_cast<int16_t*>(g_wk + 0xc) = 4;
    g_tbl[1 * 2] = 2;   // row type=1: t = 2

    bindAll();
    armAttach();

    // ret = 2; v28 = (10+0x38)*(3-2) + 200 = 266; v24 = 3*(2-3) + 100 = 97.
    // A: dstA = rec[2]; B: dstB = rec[3].

    // ── Phase 1: A matches only (A1: gA > 99) ──────────────────────────────
    g_rand[0] = 102;   // 102 % 100 = 2
    g_rand[1] = 123;   // 123 % 100 = 23
    setField28(2);
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Stmove(g_wk);

    static const Op exp1[] = {
        {OP_GETTOP, 0, (intptr_t)g_wk},
    };
    checkSeq(exp1, 1, "phase1 seq");

    CHECK(recWord(2, 0x34) == 0, "phase1 rec[2].34 == 0");
    CHECK(recWord(2, 0x28) == 266 - 0x14, "phase1 rec[2].28 == 266-0x14");
    CHECK(recWord(2, 0x24) == 97, "phase1 rec[2].24 == 97");
    CHECK(allZero(&g_rec[3], sizeof(g_rec[3])), "phase1 rec[3] untouched (B gate missed)");

    // ── Phase 2: B matches only (B1: gB > 99) ──────────────────────────────
    setField28(23);   // gA%100 = 2 != 23; gB%100 = 23 == 23
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Stmove(g_wk);

    checkSeq(exp1, 1, "phase2 seq");

    CHECK(allZero(&g_rec[2], sizeof(g_rec[2])), "phase2 rec[2] untouched (A gate missed)");
    CHECK(recWord(3, 0x24) == 97, "phase2 rec[3].24 == 97");
    CHECK(recWord(3, 0x28) == 266 - 0x14, "phase2 rec[3].28 == 266-0x14");
    CHECK(recWord(3, 0x34) == 0, "phase2 rec[3].34 == 0");

    // ── Phase 3: both match (A2: gA <= 99; B1: gB > 99) ───────────────────
    g_rand[0] = 2;
    g_rand[1] = 102;   // both % 100 == 2
    setField28(2);
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Stmove(g_wk);

    static const Op exp3[] = {
        {OP_GETTOP, 0, (intptr_t)g_wk},
        {OP_GETTOP, 0, (intptr_t)g_wk},
    };
    checkSeq(exp3, 2, "phase3 seq");

    CHECK(recWord(2, 0x28) == 266 + 0x14, "phase3 rec[2].28 == 266+0x14");
    CHECK(recWord(2, 0x24) == 97, "phase3 rec[2].24 == 97");
    CHECK(recWord(2, 0x34) == 0, "phase3 rec[2].34 == 0");
    CHECK(recWord(3, 0x24) == 97, "phase3 rec[3].24 == 97");
    CHECK(recWord(3, 0x28) == 266 - 0x14, "phase3 rec[3].28 == 266-0x14");
    CHECK(recWord(3, 0x34) == 0, "phase3 rec[3].34 == 0");

    // ── Phase 4 (negative control): MMenu_Gettop UNBOUND, both gates armed ─
    // 0 GETTOPs, ret = 0: v28 = 66*3 + 200 = 398; v24 = 3*(-3) + 100 = 91.
    as::bindMenuGettop(nullptr);
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Stmove(g_wk);

    CHECK(g_opsN == 0, "phase4 no ops (gettop unbound)");
    CHECK(recWord(2, 0x28) == 398 + 0x14, "phase4 rec[2].28 == 398+0x14");
    CHECK(recWord(2, 0x24) == 91, "phase4 rec[2].24 == 91");
    CHECK(recWord(3, 0x24) == 91, "phase4 rec[3].24 == 91");
    CHECK(recWord(3, 0x28) == 398 - 0x14, "phase4 rec[3].28 == 398-0x14");

    // ── Phase 5: no gate matches ───────────────────────────────────────────
    as::bindMenuGettop(f_gettop);
    setField28(7);
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Stmove(g_wk);

    CHECK(g_opsN == 0, "phase5 no ops (no gate match)");
    CHECK(allZero(g_rec, sizeof(g_rec)), "phase5 nothing written");

    if (failures == 0)
        std::printf("allmenu_arrow_stmove: all checks passed\n");
    return failures ? 1 : 0;
}
