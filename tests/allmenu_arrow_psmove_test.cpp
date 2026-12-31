// Locks the Allmenu_Arrow_Psmove (0x21f5dd) port against the disassembly.
//
// Psmove is a straight-line writer: 1 call (MMenu_Gettop) + 9 reads + 6
// stores. The original's disassembly (41 instructions, 0x21f5dc-0x21f656)
// fixes:
//   1.  ret  = MMenu_Gettop(wk)            0x219c45
//   2.  type = (int16)(wk+0x0)
//   3.  pm2  = pmenufunc[2]                0x6f587c
//   4.  sel  = (int16)(wk+0xa)
//   5.  t    = menu_entrytable[type].w0    0x616918 (+type*8)
//   6.  pm3  = pmenufunc[3]                0x6f5880
//   7.  pm1  = pmenufunc[1]                0x6f5878
//   8.  pm0  = pmenufunc[0]                0x6f5874
//   9.  dstA = *(command_attach + t*0x94 + 0xc)   0x6f32f0 (literal pool)
//  10.  dstA[0x34] = 0; dstA[0x28] = target + (pm3+0x38)*(sel-ret) + pm1;
//       dstA[0x24] = pm2*(ret-sel) + pm0
//  11.  t2   = menu_entrytable[type].w0  (RE-READ, 0x21f642)
//  12.  dstB = *(command_attach + t2*0x94 + 0xa0)
//  13.  dstB[0x24] = dstA[0x24]; dstB[0x28] = dstA[0x28]; dstB[0x34] = 0
//
// The MMenu_Gettop fixture replays the callee's verified disasm semantics
// (the decompiler's `(short)m / 2` misrenders negative m — see the port's
// doc block), so the locked values below carry the full interpolation
// arithmetic end-to-end.
//
// Phase 1 drives the port with every seam bound: the 1-GETTOP sequence and
// the exact end state of the two touched move records (rows t and t+1),
// with all other records untouched. Phase 2 unbinds MMenu_Gettop: no GETTOP
// op, ret falls back to 0, and the locked values re-derive from ret = 0.
// Phase 3 nulls the command_attach seam: the GETTOP still fires but NO
// record is touched (no dst resolution -> no stores).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/allmenu_arrow_psmove.h"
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
// The _menuwk mirror (raw bytes): type@0x0, field_8@0x8 (u16), sel_index@
// 0xa, field_12@0xc (int16).
static uint8_t g_wk[0x40];

// pmenufunc block (0x6f5874..0x6f5880): [0]=100 [1]=200 [2]=3 [3]=10.
static int g_pm[4] = {100, 200, 3, 10};

// menu_entrytable (0x616918): 8-byte rows, w0 = the row count. Row `type=2`
// holds t = 1.
static int g_tbl[16];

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

// Wire the fixtures into the seams (called per phase as needed).
static void bindAll() {
    namespace am = allmenu_arrow_psmove_detail;
    am::bindMenuGettop(f_gettop);
    am::p_pmenufunc = g_pm;
    am::p_menuEntrytable = reinterpret_cast<uint8_t*>(g_tbl);
}

static void armAttach() {
    for (int i = 0; i < 4; ++i) menuAttachShadow(i * 0x94).move = &g_rec[i];
}
static void disarmAttach() {
    for (int i = 0; i < 8; ++i) menuAttachShadow(i * 0x94).move = nullptr;
}

int main() {
    namespace am = allmenu_arrow_psmove_detail;

    // wk: type = 2, field_8 = 8, sel = 5, field_12 = 4 -> MMenu_Gettop = 4.
    std::memset(g_wk, 0, sizeof(g_wk));
    *reinterpret_cast<int16_t*>(g_wk + 0x0) = 2;
    *reinterpret_cast<uint16_t*>(g_wk + 0x8) = 8;
    *reinterpret_cast<int16_t*>(g_wk + 0xa) = 5;
    *reinterpret_cast<int16_t*>(g_wk + 0xc) = 4;
    g_tbl[2 * 2] = 1;   // row type=2: t = 1

    bindAll();
    armAttach();

    // ── Phase 1: every seam bound ──────────────────────────────────────────
    // ret = 4; v28 = (10+0x38)*(5-4) + 200 = 266; v24 = 3*(4-5) + 100 = 97.
    // dstA = rec[1] (t = 1), dstB = rec[2] (t2*0x94 + 0xa0 = row 2).
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Psmove(g_wk, 0x1000);

    static const Op exp1[] = {
        {OP_GETTOP, 0, (intptr_t)g_wk},
    };
    checkSeq(exp1, 1, "phase1 seq");

    CHECK(recWord(1, 0x34) == 0, "phase1 rec[1].34 == 0");
    CHECK(recWord(1, 0x28) == 0x1000 + 266, "phase1 rec[1].28 == 0x1000+266");
    CHECK(recWord(1, 0x24) == 97, "phase1 rec[1].24 == 97");
    CHECK(recWord(2, 0x24) == 97, "phase1 rec[2].24 == 97");
    CHECK(recWord(2, 0x28) == 0x1000 + 266, "phase1 rec[2].28 == 0x1000+266");
    CHECK(recWord(2, 0x34) == 0, "phase1 rec[2].34 == 0");
    // untouched rows: every byte of rec[0] and rec[3] still 0
    CHECK(allZero(&g_rec[0], sizeof(g_rec[0])), "phase1 rec[0] untouched");
    CHECK(allZero(&g_rec[3], sizeof(g_rec[3])), "phase1 rec[3] untouched");

    // ── Phase 2 (negative control): MMenu_Gettop UNBOUND ───────────────────
    // ret falls back to 0: v28 = 66*5 + 200 = 530; v24 = 3*(-5) + 100 = 85.
    // No GETTOP op is logged.
    am::bindMenuGettop(nullptr);
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Psmove(g_wk, 0x1000);

    CHECK(g_opsN == 0, "phase2 no ops (gettop unbound)");
    CHECK(recWord(1, 0x28) == 0x1000 + 530, "phase2 rec[1].28 == 0x1000+530");
    CHECK(recWord(1, 0x24) == 85, "phase2 rec[1].24 == 85");
    CHECK(recWord(2, 0x24) == 85, "phase2 rec[2].24 == 85");
    CHECK(recWord(2, 0x28) == 0x1000 + 530, "phase2 rec[2].28 == 0x1000+530");

    // ── Phase 3 (negative control): command_attach NULL ────────────────────
    // The GETTOP still fires (it needs only the seam), but no dst resolves ->
    // no store happens at all; the records stay pristine.
    am::bindMenuGettop(f_gettop);
    disarmAttach();
    resetRecords();
    g_opsN = 0;
    impl_Allmenu_Arrow_Psmove(g_wk, 0x1000);

    static const Op exp3[] = {
        {OP_GETTOP, 0, (intptr_t)g_wk},
    };
    checkSeq(exp3, 1, "phase3 seq");
    CHECK(allZero(g_rec, sizeof(g_rec)), "phase3 no record touched (attach null)");

    if (failures == 0)
        std::printf("allmenu_arrow_psmove: all checks passed\n");
    return failures ? 1 : 0;
}
