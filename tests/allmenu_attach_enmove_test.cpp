// Locks the Allmenu_Attach_Enmove (0x21e9fd) port against the disassembly.
//
// Enmove is the attach "end move" writer: 1 call (MMenu_Gettop) + a walk
// over the command_attach rows (stride 0x94) from the gettop row up to
// print_rimit rows, stamping each row's live move record (word +0xc of the
// row) with [0x28] = acc, [0x24] = 0x2ee (or 0xfffffda8 in the special
// row), [0x34] = 0, acc += pm3 + 0x38. The original's disassembly (48
// instructions, 0x21e9fc-0x21eae6) fixes:
//   1.  ret    = MMenu_Gettop(wk)     0x219c45
//   2.  cnt    = print_rimit          0x6f5870
//   3.  end    = cnt + ret (u32); if !(ret < end) return   (0x21ea14)
//   4.  base   = command_attach       0x6f32f0 (literal pool)
//   5.  pm3    = pmenufunc[3]         0x6f5880
//   6.  acc    = pmenufunc[1]         0x6f5878
//   7.  target = (int16)(wk+0xa)
//   8.  step   = pm3 + 0x38
//   loop (counter = ret, row = base + 0x94*counter):
//     top: if counter == target: state_b = (int16)(wk+0x6)
//          special = state_b == 1
//     if special: dst = *(base + 0x94*target + 0xc)  (NOT row + 0xc)
//     else:       dst = *(row + 0xc)
//     counter++; row += 0x94
//     dst[0x28] = acc
//     acc += step
//     dst[0x24] = special ? 0xfffffda8 : 0x2ee
//     dst[0x34] = 0
//     if special: if (counter < (int)end) continue  (signed, 0x21ea84)
//     else:       if (counter < end) continue       (unsigned, 0x21ea88)
//
// The MMenu_Gettop fixture replays the callee's verified disasm semantics
// (see the port's doc block), so the locked values below carry the
// interpolation arithmetic end-to-end.
//
// Phase 1: state_b = 1, target = 1, ret = 1, cnt = 3 (end = 4): 1 GETTOP,
// 3 iterations; iteration 1 is SPECIAL (counter == target): dst = rec[1]
// (the target row, NOT the counter row), [0x24] = 0xfffffda8; iterations
// 2-3 normal (rows 2, 3), [0x24] = 0x2ee.
// Phase 2: state_b = 0: all three rows normal (rows 1, 2, 3), [0x24] =
// 0x2ee everywhere — rec[0] untouched.
// Phase 3 (negative control): print_rimit NULL (cnt = 0, end = ret): the
// GETTOP still fires but the loop never runs (1 < 1 is false).
// Phase 4 (negative control): MMenu_Gettop UNBOUND (ret = 0, end = 3):
// 0 GETTOPs, 3 iterations over rows 0, 1, 2 — the special iteration is the
// second one (counter = 1 == target), writing the TARGET row rec[1] even
// though the counter row is also 1 here; rec[3] untouched.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_attach_enmove.h"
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
// The _menuwk mirror (raw bytes): state_b@0x6, field_8@0x8, sel_index@0xa,
// field_12@0xc.
static uint8_t g_wk[0x40];

// pmenufunc block (0x6f5874..0x6f5880): [0]=100 [1]=200 [2]=3 [3]=10.
static int g_pm[4] = {100, 200, 3, 10};

// print_rimit (0x6f5870).
static int g_printRimit = 3;

// command_attach (0x6f32f0): 4 rows of 0x94 bytes; word +0xc of row i points
// at move record i.
// The move records are SprMoveEntry-sized (0x38 bytes on the ARM build, 0x40 on a
// 64-bit host) and reached through the command_attach shadow rows
// (menuAttachShadow(row * 0x94).move) — the host-correct row resolution; there
// are no raw row words, so reading the row as host pointers fails here.
static SprMoveEntry g_rec[4];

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
// allZero(p, n): true iff every byte of p[0..n) is 0 (a memcmp against a
// short zero literal would read past the literal — out of bounds).
static bool allZero(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i)
        if (b[i]) return false;
    return true;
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
    namespace ae = allmenu_attach_enmove_detail;
    ae::bindMenuGettop(f_gettop);
    ae::p_printRimit = &g_printRimit;
    ae::p_pmenufunc = g_pm;
}

static void armAttach() {
    for (int i = 0; i < 4; ++i) menuAttachShadow(i * 0x94).move = &g_rec[i];
}
static void disarmAttach() {
    for (int i = 0; i < 8; ++i) menuAttachShadow(i * 0x94).move = nullptr;
}

int main() {
    namespace ae = allmenu_attach_enmove_detail;

    // wk: sel = 1 (target), state_b = 1, field_8 = 8, field_12 = 1
    // -> MMenu_Gettop = 1.
    std::memset(g_wk, 0, sizeof(g_wk));
    *reinterpret_cast<int16_t*>(g_wk + 0x6) = 1;
    *reinterpret_cast<uint16_t*>(g_wk + 0x8) = 8;
    *reinterpret_cast<int16_t*>(g_wk + 0xa) = 1;
    *reinterpret_cast<int16_t*>(g_wk + 0xc) = 1;

    bindAll();
    armAttach();

    // acc starts at pmenufunc[1] = 200; step = pm3 + 0x38 = 10 + 56 = 66.

    // ── Phase 1: special on the first iteration (counter == target) ──────
    // ret = 1, cnt = 3 -> end = 4. Iterations (counter, dst, [0x24]):
    //   1: special (target row 1) rec[1] = 200, 0xfffffda8
    //   2: normal row 2             rec[2] = 266, 0x2ee
    //   3: normal row 3             rec[3] = 332, 0x2ee
    g_printRimit = 3;
    *reinterpret_cast<int16_t*>(g_wk + 0x6) = 1;
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Attach_Enmove(g_wk);

    static const Op exp1[] = {
        {OP_GETTOP, 0, (intptr_t)g_wk},
    };
    checkSeq(exp1, 1, "phase1 seq");

    CHECK(recWord(1, 0x28) == 200, "phase1 rec[1].28 == 200");
    CHECK(recWord(1, 0x24) == 0xfffffda8, "phase1 rec[1].24 == 0xfffffda8");
    CHECK(recWord(1, 0x34) == 0, "phase1 rec[1].34 == 0");
    CHECK(recWord(2, 0x28) == 266, "phase1 rec[2].28 == 266");
    CHECK(recWord(2, 0x24) == 0x2ee, "phase1 rec[2].24 == 0x2ee");
    CHECK(recWord(2, 0x34) == 0, "phase1 rec[2].34 == 0");
    CHECK(recWord(3, 0x28) == 332, "phase1 rec[3].28 == 332");
    CHECK(recWord(3, 0x24) == 0x2ee, "phase1 rec[3].24 == 0x2ee");
    CHECK(allZero(&g_rec[0], sizeof(g_rec[0])), "phase1 rec[0] untouched");

    // ── Phase 2: state_b != 1 -> no special iteration ─────────────────────
    // Same walk, but every row normal: rows 1, 2, 3 all get 0x2ee.
    *reinterpret_cast<int16_t*>(g_wk + 0x6) = 0;
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Attach_Enmove(g_wk);

    checkSeq(exp1, 1, "phase2 seq");

    CHECK(recWord(1, 0x28) == 200, "phase2 rec[1].28 == 200");
    CHECK(recWord(1, 0x24) == 0x2ee, "phase2 rec[1].24 == 0x2ee");
    CHECK(recWord(2, 0x28) == 266, "phase2 rec[2].28 == 266");
    CHECK(recWord(2, 0x24) == 0x2ee, "phase2 rec[2].24 == 0x2ee");
    CHECK(recWord(3, 0x28) == 332, "phase2 rec[3].28 == 332");
    CHECK(recWord(3, 0x24) == 0x2ee, "phase2 rec[3].24 == 0x2ee");
    CHECK(allZero(&g_rec[0], sizeof(g_rec[0])), "phase2 rec[0] untouched");

    // ── Phase 3 (negative control): print_rimit NULL ──────────────────────
    // cnt = 0, end = ret = 1: !(1 < 1) -> early return, loop never runs.
    ae::p_printRimit = nullptr;
    *reinterpret_cast<int16_t*>(g_wk + 0x6) = 1;
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Attach_Enmove(g_wk);

    checkSeq(exp1, 1, "phase3 seq");
    CHECK(allZero(g_rec, sizeof(g_rec)), "phase3 nothing written (rimit null)");

    // ── Phase 4 (negative control): MMenu_Gettop UNBOUND ──────────────────
    // ret = 0, cnt = 3 -> end = 3. Iterations (counter, dst, [0x24]):
    //   0: normal row 0             rec[0] = 200, 0x2ee
    //   1: special (target row 1)   rec[1] = 266, 0xfffffda8
    //   2: normal row 2             rec[2] = 332, 0x2ee
    // counter then reaches end = 3 -> exit; rec[3] untouched.
    ae::p_printRimit = &g_printRimit;
    ae::bindMenuGettop(nullptr);
    *reinterpret_cast<int16_t*>(g_wk + 0x6) = 1;
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Attach_Enmove(g_wk);

    CHECK(g_opsN == 0, "phase4 no ops (gettop unbound)");
    CHECK(recWord(0, 0x28) == 200, "phase4 rec[0].28 == 200");
    CHECK(recWord(0, 0x24) == 0x2ee, "phase4 rec[0].24 == 0x2ee");
    CHECK(recWord(1, 0x28) == 266, "phase4 rec[1].28 == 266");
    CHECK(recWord(1, 0x24) == 0xfffffda8, "phase4 rec[1].24 == 0xfffffda8");
    CHECK(recWord(2, 0x28) == 332, "phase4 rec[2].28 == 332");
    CHECK(recWord(2, 0x24) == 0x2ee, "phase4 rec[2].24 == 0x2ee");
    CHECK(allZero(&g_rec[3], sizeof(g_rec[3])), "phase4 rec[3] untouched");

    if (failures == 0)
        std::printf("allmenu_attach_enmove: all checks passed\n");
    return failures ? 1 : 0;
}
