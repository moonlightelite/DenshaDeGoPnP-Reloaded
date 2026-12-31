// Locks the initEndScore (0x1b8441) port against the disassembly.
//
// initEndScore is a 101-call sprite-screen builder (400 instructions,
// 0x1b8440-0x1b8970, 9 callee seams). Its observable operations are:
//   (a) the exact 101-call sequence with exact per-call arguments
//       (8 tear calls, 17 sprite cancels, 4 attachID + 4 moveSlowdown
//       cluster calls, and 17 x (getEndManageTxm, getTxmDatHead,
//       entryFastSprite, setSprAttach) sprite-creation groups);
//   (b) the exact final endscore-block state (state words, 17 sprite
//       slots, 4 attach-id slots, 4 move-id slots, untouched sentinels);
//   (c) the exact per-sprite layout words and the 0x606060-gray pass
//       (the +0x30/+0x38/+0x40/+0x48 words keep their top byte, the
//       +0x34/+0x3c/+0x44/+0x4c no-op round-trips are untouched).
// The phases:
//   1. full happy path (diagramGroup 7, routeIdx 3): every call logged
//      and checked against the expected sequence + args; every block
//      word and every sprite word checked for its exact value.
//   2. null endscore block (negative control: hardening return, zero
//      calls).
//   3. null attach table (negative control: hardening return, zero
//      calls).
//
// The block slots store 32-bit pointer words (the original packed
// layout), so the fixtures must live below 4GB (PIE statics land above
// 4GB on x86-64): everything is allocated in one MAP_32BIT region.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "graphics/end_score_init.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── The call log (101 records max) ──────────────────────────────────────────
enum {
    T_CANCEL_MOVE = 0,
    T_CANCEL_ATTACH,
    T_CANCEL_SPRITE,
    T_ATTACH_ID,
    T_MOVE_SLOW,
    T_GET_TXM,
    T_DAT_HEAD,
    T_FAST_SPRITE,
    T_SET_ATTACH,
};

struct Rec {
    int tag;
    uint32_t a0, a1, a2, a3, a4;
    float f;
    uint32_t ret;
};
static Rec g_rec[128];
static int g_nrec = 0;

static inline uint32_t lo32(uintptr_t p) {
    return static_cast<uint32_t>(p);
}

static void rec(int tag, uint32_t a0 = 0, uint32_t a1 = 0, uint32_t a2 = 0,
                uint32_t a3 = 0, uint32_t a4 = 0, float f = 0.0f,
                uint32_t ret = 0) {
    if (g_nrec < 128) {
        Rec &r = g_rec[g_nrec++];
        r.tag = tag;
        r.a0 = a0;
        r.a1 = a1;
        r.a2 = a2;
        r.a3 = a3;
        r.a4 = a4;
        r.f = f;
        r.ret = ret;
    }
}

// ── The MAP_32BIT fixture region ────────────────────────────────────────────
//   +0x0000  endscore block (0x100)
//   +0x0100  attach table (4 x int32)
//   +0x0120  P objects (4 x int32[2])
//   +0x0200  sprites (17 x 0x50)
//   +0x1100  txm fixture word
//   +0x1104  head fixture word
//   +0x1108  sched target (16 bytes; sched = here)
static uint8_t* g_mem = nullptr;
static uint8_t* g_block;    // +0x0000
static int32_t* g_table;    // +0x0100
static int32_t* g_P[4];     // +0x0120 + i*8
static uint8_t* g_spr[17];  // +0x0200 + i*0x50
static void* g_txm;         // +0x1100
static void* g_head;        // +0x1104
static void* g_sched;       // +0x1108
static uint32_t g_moveIds[4];

// ── Seam fixtures (record + return the fixture value) ───────────────────────
static int g_attachIdx = 0;
static int g_moveIdx = 0;
static int g_sprIdx = 0;

static void fxCancelMove(void* p) {
    rec(T_CANCEL_MOVE, lo32(reinterpret_cast<uintptr_t>(p)));
}
static void fxCancelAttach(void* p) {
    rec(T_CANCEL_ATTACH, lo32(reinterpret_cast<uintptr_t>(p)));
}
static void fxCancelSprite(void* p) {
    rec(T_CANCEL_SPRITE, lo32(reinterpret_cast<uintptr_t>(p)));
}
static int32_t* fxAttachID(int32_t a, int32_t b, int32_t c, int32_t d) {
    int32_t* P = g_P[g_attachIdx];
    rec(T_ATTACH_ID, static_cast<uint32_t>(a), static_cast<uint32_t>(b),
        static_cast<uint32_t>(c), static_cast<uint32_t>(d), 0, 0,
        lo32(reinterpret_cast<uintptr_t>(P)));
    (void)g_attachIdx++;
    return P;
}
static uint32_t fxMoveSlow(int32_t* P, int32_t* P1, int32_t p0, int32_t p1,
                           float f) {
    uint32_t m = g_moveIds[g_moveIdx];
    rec(T_MOVE_SLOW, lo32(reinterpret_cast<uintptr_t>(P)),
        lo32(reinterpret_cast<uintptr_t>(P1)), static_cast<uint32_t>(p0),
        static_cast<uint32_t>(p1), 0, f, m);
    (void)g_moveIdx++;
    return m;
}
static void* fxGetTxm() {
    rec(T_GET_TXM, lo32(reinterpret_cast<uintptr_t>(g_txm)));
    return g_txm;
}
static void* fxDatHead(void* txm, int32_t idx) {
    rec(T_DAT_HEAD, lo32(reinterpret_cast<uintptr_t>(txm)),
        static_cast<uint32_t>(idx));
    return g_head;
}
static void* fxFastSprite(int32_t hwin, void* head, void* reg) {
    uint8_t* s = g_spr[g_sprIdx];
    rec(T_FAST_SPRITE, static_cast<uint32_t>(hwin),
        lo32(reinterpret_cast<uintptr_t>(head)),
        lo32(reinterpret_cast<uintptr_t>(reg)));
    (void)g_sprIdx++;
    return s;
}
static void fxSetAttach(void* base, int32_t idx, void* spr, int32_t off,
                        int32_t val) {
    rec(T_SET_ATTACH, lo32(reinterpret_cast<uintptr_t>(base)),
        static_cast<uint32_t>(idx), lo32(reinterpret_cast<uintptr_t>(spr)),
        static_cast<uint32_t>(off), static_cast<uint32_t>(val));
}

static void bindAll() {
    namespace es = end_score_init_detail;
    es::bindCancelSprMove(fxCancelMove);
    es::bindCancelSprAttach(fxCancelAttach);
    es::bindCancelSprite(fxCancelSprite);
    es::bindEntrySprAttachID(fxAttachID);
    es::bindEntrySprMoveSlowdown(fxMoveSlow);
    es::bindGetEndManageTxm(fxGetTxm);
    es::bindGetTxmDatHead(fxDatHead);
    es::bindEntryFastSprite(fxFastSprite);
    es::bindSetSprAttach(fxSetAttach);
}

static uint32_t* blockW() {
    return reinterpret_cast<uint32_t*>(g_block);
}

// Check one sprite's exact word state. expect2x = the expected layout words
// (sentinel where the original never writes); gray = whether the 0x606060
// pass ran on this sprite.
static void checkSprite(uint8_t* s, uint32_t e20, uint32_t e24, uint32_t e28,
                        uint32_t e2c, int gray, const char* name) {
    auto w = [&](int off) {
        return *reinterpret_cast<uint32_t*>(s + off);
    };
    char m[64];
    std::snprintf(m, sizeof(m), "%s +0x20", name);
    CHECK(w(0x20) == e20, m);
    std::snprintf(m, sizeof(m), "%s +0x24", name);
    CHECK(w(0x24) == e24, m);
    std::snprintf(m, sizeof(m), "%s +0x28", name);
    CHECK(w(0x28) == e28, m);
    std::snprintf(m, sizeof(m), "%s +0x2c", name);
    CHECK(w(0x2c) == e2c, m);
    const int grayOffs[] = {0x30, 0x38, 0x40, 0x48};
    const int noopOffs[] = {0x34, 0x3c, 0x44, 0x4c};
    for (int k = 0; k < 4; ++k) {
        std::snprintf(m, sizeof(m), "%s gray %d", name, grayOffs[k]);
        // The gray pass is (word & 0xff000000) | r10 with r10 = 0x60606060 —
        // the full 32-bit OR includes the TOP byte (0xAB | 0x60 = 0xEB).
        // Verified at 001b8574: orr.w r0, r2, r10.
        CHECK(w(grayOffs[k]) ==
                  (gray ? 0xEB606060u
                        : (0xABCD0000u | static_cast<uint32_t>(grayOffs[k]))),
              m);
        std::snprintf(m, sizeof(m), "%s noop %d", name, noopOffs[k]);
        CHECK(w(noopOffs[k]) == (0xABCD0000u | static_cast<uint32_t>(noopOffs[k])),
              m);
    }
}

// The 101-call tag sequence (the port's exact call order).
static const int kExpect[101] = {
    // loop 1: 4 x (cancelMove, cancelAttach)
    T_CANCEL_MOVE, T_CANCEL_ATTACH, T_CANCEL_MOVE, T_CANCEL_ATTACH,
    T_CANCEL_MOVE, T_CANCEL_ATTACH, T_CANCEL_MOVE, T_CANCEL_ATTACH,
    // loop 2: 17 x cancelSprite
    T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE,
    T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE,
    T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE,
    T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE, T_CANCEL_SPRITE,
    T_CANCEL_SPRITE,
    // loop 3: 4 x (attachID, moveSlow)
    T_ATTACH_ID, T_MOVE_SLOW, T_ATTACH_ID, T_MOVE_SLOW, T_ATTACH_ID,
    T_MOVE_SLOW, T_ATTACH_ID, T_MOVE_SLOW,
    // S0
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH,
    // S1, S2, S3
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD,
    T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE,
    T_SET_ATTACH,
    // loop 4 (2)
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD,
    T_FAST_SPRITE, T_SET_ATTACH,
    // S4
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH,
    // loop 5 (3)
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD,
    T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE,
    T_SET_ATTACH,
    // S5
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH,
    // loop 6 (6)
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD,
    T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE,
    T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH,
    T_GET_TXM, T_DAT_HEAD, T_FAST_SPRITE, T_SET_ATTACH, T_GET_TXM, T_DAT_HEAD,
    T_FAST_SPRITE, T_SET_ATTACH,
};

// The 17 getTxmDatHead idx args, in call order (the sprite creation order).
static const uint32_t kHeadIdx[17] = {1,     0x4e, 0x4e, 0x16, 0xc,  0xc,
                                      1,     2,    2,    2,
                                      1,     2,    2,    2,    2,    2,    2};

// The 17 setSprAttach argument tuples, in call order.
// (attach-slot lo32, idx, sprite lo32, off, val)
struct AttachExp {
    uint32_t base;
    int32_t idx;
    uint32_t spr;
    int32_t off;
    int32_t val;
};

int main() {
    namespace es = end_score_init_detail;

    void* lo = mmap(nullptr, 0x1400, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
    g_mem = static_cast<uint8_t*>(lo);
    std::memset(g_mem, 0, 0x1400);

    g_block = g_mem + 0x0000;
    g_table = reinterpret_cast<int32_t*>(g_mem + 0x0100);
    for (int i = 0; i < 4; ++i) g_P[i] = reinterpret_cast<int32_t*>(g_mem + 0x0120 + i * 8);
    for (int i = 0; i < 17; ++i) g_spr[i] = g_mem + 0x0200 + i * 0x50;
    g_txm = g_mem + 0x1100;
    g_head = g_mem + 0x1104;
    g_sched = g_mem + 0x1108;

    // ── Seed the fixtures (sentinels make every untouched word visible) ────
    uint32_t* bw = blockW();
    for (int k = 0; k < 0x100 / 4; ++k)
        bw[k] = 0xEEEE0000u | static_cast<uint32_t>(k);
    for (int i = 0; i < 4; ++i) {
        g_table[i] = 0x111 + i * 0x111;  // 0x111, 0x222, 0x333, 0x444
        g_P[i][0] = 0x1000 + i;
        g_P[i][1] = 0x2000 + i;
        g_moveIds[i] = 0x5000 + i * 100;
    }
    for (int i = 0; i < 17; ++i) {
        uint32_t* sw = reinterpret_cast<uint32_t*>(g_spr[i]);
        for (int k = 0; k < 0x50 / 4; ++k)
            sw[k] = 0xABCD0000u | static_cast<uint32_t>(k * 4);
    }
    *reinterpret_cast<uint32_t*>(g_txm) = 0x70000001u;
    *reinterpret_cast<uint32_t*>(g_head) = 0x70000002u;

    bindAll();
    es::p_endScoreBlock = g_block;
    es::p_attachTable = g_table;
    // p_regsprite stays at its default (the original literal 0x589d60).

    // ── Phase 1: full happy path (diagramGroup 7, routeIdx 3) ─────────────
    g_nrec = 0;
    impl_initEndScore(7, 3, g_sched);

    CHECK(g_nrec == 101, "call count == 101");
    for (int k = 0; k < 101; ++k) {
        char m[32];
        std::snprintf(m, sizeof(m), "tag %d", k);
        CHECK(g_rec[k].tag == kExpect[k], m);
    }

    // loop 1: the tear calls (records 0-7).
    for (int k = 0; k < 4; ++k) {
        char m[48];
        std::snprintf(m, sizeof(m), "cancelMove %d", k);
        CHECK(g_rec[2 * k].a0 ==
                  lo32(reinterpret_cast<uintptr_t>(g_block) + 0x80 + 4 * k), m);
        std::snprintf(m, sizeof(m), "cancelAttach %d", k);
        CHECK(g_rec[2 * k + 1].a0 ==
                  lo32(reinterpret_cast<uintptr_t>(g_block) + 0x70 + 4 * k), m);
    }
    // loop 2: the 17 sprite cancels (records 8-24).
    for (int k = 0; k < 17; ++k) {
        char m[48];
        std::snprintf(m, sizeof(m), "cancelSprite %d", k);
        CHECK(g_rec[8 + k].a0 ==
                  lo32(reinterpret_cast<uintptr_t>(g_block) + 0x2c + 4 * k), m);
    }
    // loop 3: the 4 clusters (records 25-32).
    for (int i = 0; i < 4; ++i) {
        char m[64];
        const int ra = 25 + 2 * i;
        const int rm = 26 + 2 * i;
        std::snprintf(m, sizeof(m), "attachID %d arg0", i);
        CHECK(g_rec[ra].a0 == 0xFFFFFFFFu, m);
        std::snprintf(m, sizeof(m), "attachID %d arg1", i);
        CHECK(g_rec[ra].a1 == 0x280u, m);
        std::snprintf(m, sizeof(m), "attachID %d arg2", i);
        CHECK(g_rec[ra].a2 == 0x186u, m);
        std::snprintf(m, sizeof(m), "attachID %d arg3", i);
        CHECK(g_rec[ra].a3 == static_cast<uint32_t>(0x111 + i * 0x111), m);
        std::snprintf(m, sizeof(m), "attachID %d ret", i);
        CHECK(g_rec[ra].ret == lo32(reinterpret_cast<uintptr_t>(g_P[i])), m);
        std::snprintf(m, sizeof(m), "moveSlow %d P", i);
        CHECK(g_rec[rm].a0 == lo32(reinterpret_cast<uintptr_t>(g_P[i])), m);
        std::snprintf(m, sizeof(m), "moveSlow %d P+1", i);
        CHECK(g_rec[rm].a1 ==
                  lo32(reinterpret_cast<uintptr_t>(g_P[i] + 1)), m);
        std::snprintf(m, sizeof(m), "moveSlow %d P[0]", i);
        CHECK(g_rec[rm].a2 == static_cast<uint32_t>(0x1000 + i), m);
        std::snprintf(m, sizeof(m), "moveSlow %d P[1]", i);
        CHECK(g_rec[rm].a3 == static_cast<uint32_t>(0x2000 + i), m);
        std::snprintf(m, sizeof(m), "moveSlow %d f", i);
        CHECK(g_rec[rm].f == 0.2f, m);
        std::snprintf(m, sizeof(m), "moveSlow %d ret", i);
        CHECK(g_rec[rm].ret == g_moveIds[i], m);
    }
    // The 17 sprite-creation groups (records 33..100, 4 each): getTxm,
    // datHead(idx), fastSprite(0, head, 0x589d60), setAttach(tuple).
    for (int k = 0; k < 17; ++k) {
        char m[64];
        const int rg = 33 + 4 * k;
        const int rh = 34 + 4 * k;
        const int rf = 35 + 4 * k;
        (void)0;
        std::snprintf(m, sizeof(m), "getTxm %d", k);
        CHECK(g_rec[rg].a0 == lo32(reinterpret_cast<uintptr_t>(g_txm)), m);
        std::snprintf(m, sizeof(m), "datHead %d txm", k);
        CHECK(g_rec[rh].a0 == lo32(reinterpret_cast<uintptr_t>(g_txm)), m);
        std::snprintf(m, sizeof(m), "datHead %d idx", k);
        CHECK(g_rec[rh].a1 == kHeadIdx[k], m);
        std::snprintf(m, sizeof(m), "fastSprite %d hwin", k);
        CHECK(g_rec[rf].a0 == 0u, m);
        std::snprintf(m, sizeof(m), "fastSprite %d head", k);
        CHECK(g_rec[rf].a1 == lo32(reinterpret_cast<uintptr_t>(g_head)), m);
        std::snprintf(m, sizeof(m), "fastSprite %d reg", k);
        CHECK(g_rec[rf].a2 == 0x589d60u, m);
    }
    // The 17 setSprAttach tuples (records 36 + 4k).
    // The 17 setSprAttach tuples (records 36 + 4k). The attach arg is the
    // P pointer STORED in the +0x70/+0x74/+0x78/+0x7c slot (the original
    // ldrs the slot word, e.g. 001b8504: ldr.w r0, [r9,#0x70]).
    const AttachExp exp[17] = {
        {lo32(reinterpret_cast<uintptr_t>(g_P[0])), 0,
         lo32(reinterpret_cast<uintptr_t>(g_spr[0])), 0, 2},
        {lo32(reinterpret_cast<uintptr_t>(g_P[1])), 2,
         lo32(reinterpret_cast<uintptr_t>(g_spr[1])), 0x1c, -2},
        {lo32(reinterpret_cast<uintptr_t>(g_P[1])), 3,
         lo32(reinterpret_cast<uintptr_t>(g_spr[2])), 0x8a, -2},
        {lo32(reinterpret_cast<uintptr_t>(g_P[1])), 4,
         lo32(reinterpret_cast<uintptr_t>(g_spr[3])), 0x7a, 2},
        {lo32(reinterpret_cast<uintptr_t>(g_P[1])), 0,
         lo32(reinterpret_cast<uintptr_t>(g_spr[4])), 0, 2},
        {lo32(reinterpret_cast<uintptr_t>(g_P[1])), 1,
         lo32(reinterpret_cast<uintptr_t>(g_spr[5])), 9, 2},
        {lo32(reinterpret_cast<uintptr_t>(g_P[2])), 3,
         lo32(reinterpret_cast<uintptr_t>(g_spr[6])), 0x2f, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[2])), 0,
         lo32(reinterpret_cast<uintptr_t>(g_spr[7])), 0x1c, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[2])), 1,
         lo32(reinterpret_cast<uintptr_t>(g_spr[8])), 0xe, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[2])), 2,
         lo32(reinterpret_cast<uintptr_t>(g_spr[9])), 0, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[3])), 6,
         lo32(reinterpret_cast<uintptr_t>(g_spr[10])), 0x59, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[3])), 0,
         lo32(reinterpret_cast<uintptr_t>(g_spr[11])), 0x46, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[3])), 1,
         lo32(reinterpret_cast<uintptr_t>(g_spr[12])), 0x38, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[3])), 2,
         lo32(reinterpret_cast<uintptr_t>(g_spr[13])), 0x2a, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[3])), 3,
         lo32(reinterpret_cast<uintptr_t>(g_spr[14])), 0x1c, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[3])), 4,
         lo32(reinterpret_cast<uintptr_t>(g_spr[15])), 0xe, 0},
        {lo32(reinterpret_cast<uintptr_t>(g_P[3])), 5,
         lo32(reinterpret_cast<uintptr_t>(g_spr[16])), 0, 0},
    };
    for (int k = 0; k < 17; ++k) {
        char m[64];
        const int rs = 36 + 4 * k;
        std::snprintf(m, sizeof(m), "setAttach %d base", k);
        CHECK(g_rec[rs].a0 == exp[k].base, m);
        std::snprintf(m, sizeof(m), "setAttach %d idx", k);
        CHECK(g_rec[rs].a1 == static_cast<uint32_t>(exp[k].idx), m);
        std::snprintf(m, sizeof(m), "setAttach %d spr", k);
        CHECK(g_rec[rs].a2 == exp[k].spr, m);
        std::snprintf(m, sizeof(m), "setAttach %d off", k);
        CHECK(g_rec[rs].a3 == static_cast<uint32_t>(exp[k].off), m);
        std::snprintf(m, sizeof(m), "setAttach %d val", k);
        CHECK(g_rec[rs].a4 == static_cast<uint32_t>(exp[k].val), m);
    }

    // ── The endscore-block final state ─────────────────────────────────────
    CHECK(bw[0x00 / 4] == 1u, "block +0x00 == 1 (endscore)");
    CHECK(bw[0x04 / 4] == 0u, "block +0x04 == 0");
    CHECK(bw[0x08 / 4] == 7u, "block +0x08 == diagramGroup");
    CHECK(bw[0x0c / 4] == 3u, "block +0x0c == routeIdx");
    CHECK(bw[0x24 / 4] == lo32(reinterpret_cast<uintptr_t>(g_sched)),
          "block +0x24 == sched");
    // The untouched sentinels (the words the original never writes).
    for (int k = 4; k < 0x2c / 4; ++k)
        if (k * 4 != 0x24) {
            char m[32];
            std::snprintf(m, sizeof(m), "block untouched %d", k);
            CHECK(bw[k] == (0xEEEE0000u | static_cast<uint32_t>(k)), m);
        }
    // The 17 sprite slots.
    const int slotWord[17] = {0x2c, 0x30, 0x34, 0x38, 0x3c, 0x40, 0x44, 0x48,
                              0x4c, 0x50, 0x54, 0x58, 0x5c, 0x60, 0x64, 0x68,
                              0x6c};
    const int slotSpr[17] = {0, 4, 5, 1, 2, 3, 7, 8, 9, 6, 11, 12, 13, 14, 15,
                             16, 10};
    for (int k = 0; k < 17; ++k) {
        char m[48];
        std::snprintf(m, sizeof(m), "block sprite slot %d", k);
        CHECK(bw[slotWord[k] / 4] ==
                  lo32(reinterpret_cast<uintptr_t>(g_spr[slotSpr[k]])), m);
    }
    CHECK(bw[0x70 / 4] == lo32(reinterpret_cast<uintptr_t>(g_P[0])),
          "block +0x70 == P[0]");
    CHECK(bw[0x74 / 4] == lo32(reinterpret_cast<uintptr_t>(g_P[1])),
          "block +0x74 == P[1]");
    CHECK(bw[0x78 / 4] == lo32(reinterpret_cast<uintptr_t>(g_P[2])),
          "block +0x78 == P[2]");
    CHECK(bw[0x7c / 4] == lo32(reinterpret_cast<uintptr_t>(g_P[3])),
          "block +0x7c == P[3]");
    CHECK(bw[0x80 / 4] == g_moveIds[0], "block +0x80 == move 0");
    CHECK(bw[0x84 / 4] == g_moveIds[1], "block +0x84 == move 1");
    CHECK(bw[0x88 / 4] == g_moveIds[2], "block +0x88 == move 2");
    CHECK(bw[0x8c / 4] == g_moveIds[3], "block +0x8c == move 3");
    CHECK(bw[0x90 / 4] == (0xEEEE0000u | (0x90 / 4)), "block +0x90 untouched");
    CHECK(bw[0x100 / 4 - 1] == (0xEEEE0000u | (0x100 / 4 - 1)),
          "block last word untouched");

    // ── The 17 sprite final states ─────────────────────────────────────────
    // (e20, e24, e28, e2c, gray) per sprite, in creation order.
    // S0: +0x20/+0x24 = 0x10 (r6 = the loop-3 table cursor, 4x +4, NOT
    // reloaded before the S0 stores — 001b8512/001b8518: str r6).
    checkSprite(g_spr[0], 0x10, 0x10, 0x70, 0, 0, "S0");
    checkSprite(g_spr[1], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 1,
                "S1");
    checkSprite(g_spr[2], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 1,
                "S2");
    checkSprite(g_spr[3], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 1,
                "S3");
    checkSprite(g_spr[4], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 0,
                "L4a");
    checkSprite(g_spr[5], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 0,
                "L4b");
    checkSprite(g_spr[6], 0x40, 0x14, 0, 0, 0, "S4");
    checkSprite(g_spr[7], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 1,
                "L5a");
    checkSprite(g_spr[8], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 1,
                "L5b");
    checkSprite(g_spr[9], 0xABCD0020, 0xABCD0024, 0xABCD0028, 0xABCD002C, 1,
                "L5c");
    checkSprite(g_spr[10], 0x28, 0x14, 0x48, 0, 0, "S5");
    for (int i = 11; i < 17; ++i)
        checkSprite(g_spr[i], 0x10, 0x14, 0, 0, 1, "L6");

    // ── Phase 2: null endscore block (hardening return, zero calls) ────────
    es::p_endScoreBlock = nullptr;
    g_nrec = 0;
    impl_initEndScore(7, 3, g_sched);
    CHECK(g_nrec == 0, "null block: zero calls");

    // ── Phase 3: null attach table (hardening return, zero calls) ──────────
    es::p_endScoreBlock = g_block;
    es::p_attachTable = nullptr;
    g_nrec = 0;
    impl_initEndScore(7, 3, g_sched);
    CHECK(g_nrec == 0, "null table: zero calls");

    if (failures == 0) std::printf("end_score_init_test: ALL PASS\n");
    return failures;
}
