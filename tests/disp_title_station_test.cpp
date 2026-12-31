// Locks the DispTitle_station (0x17cb29) port against the disassembly.
//
// DispTitle_station is the station-title two-sprite draw (44 instructions,
// 0x17cb28-0x17cbb5 + an 8-byte literal pool at 0x17cbb8): StStartType from
// 0x6d5514, the TXM id from stinf (0x42a270, stride 0x18: word at
// 0x42a270 + 0x18*StStartType — a plain 32-bit low-32 multiply), the head
// via getTxmDatHead(gamespman(0x6d4b94), id), then the sprite record at the
// static 0x5bfd00..0x5bfd17 (the pointer passed is 0x5bfd08 = base+8, so
// the record's own [-8]/[-4] words are 8 bytes BELOW the passed base)
// filled in exact store order and pushed twice through
// entryFastSprite1(0, pT, &base) — the second a tail b.w.
//
// The exact operation sequence locked here:
//   GETTXM(gamespman, stinf[0x18*StStartType/4])
//   sprite1: [base+0]=0x80808080, [base+4]=0   (strd)
//            [base-8]=param_1, [base-4]=0x8e, [base+4]=0x37 (overwrite)
//            ENTRYFAST(0, pT, base)
//   sprite2: [base-8]=param_1+3, [base+0]=0x32808080, [base+4]=0 (strd)
//            [base-4]=0x91, [base+4]=0x38 (overwrite)
//            ENTRYFAST(0, pT, base)        (tail)
//
// Literal pool (hexdump-verified): [0x17cbb8]=0x32808080, [0x17cbbc]=0.
// param_2 is never read in the original (locked: no observable effect).
#include "graphics/disp_title_station.h"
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
    OP_GETTXM,    // p = gamespman, i1 = id
    OP_ENTRYFAST  // p = head, p2 = sprite (the third arg)
};
struct Op {
    int kind;
    void* p;
    void* p2;
    int32_t i1;
};
static Op g_ops[16];
static int g_opsN = 0;

// ── Fixtures ───────────────────────────────────────────────────────────────
static int32_t g_stStartType = 3;
static void* g_spman = reinterpret_cast<void*>(0xBEEF0042);
static uint32_t g_stinf[256];
static void* g_head = reinterpret_cast<void*>(0x77777777);

// The record buffer: 4 spare words below the passed base (the original's
// adjacent static storage at 0x5bfd00/0x5bfd04) + 8 words for the base.
static uint32_t g_buf[12];
static uint32_t* g_rspBase = &g_buf[4];  // == the original 0x5bfd08
static uint32_t g_snap[12];  // buffer snapshot at the second sprite call

static void resetAll() {
    g_opsN = 0;
    for (int i = 0; i < 12; i++) g_buf[i] = 0xCAFEu;
    g_head = reinterpret_cast<void*>(0x77777777);
}

static void* f_getTxmDatHead(void* gamespman, int32_t id) {
    Op op;
    op.kind = OP_GETTXM;
    op.p = gamespman;
    op.p2 = nullptr;
    op.i1 = id;
    g_ops[g_opsN++] = op;
    return g_head;
}

static void f_entryFastSprite1(void* hwin, void* head, void* sprite) {
    Op op;
    op.kind = OP_ENTRYFAST;
    op.p = head;
    op.p2 = sprite;
    op.i1 = 0;
    (void)hwin;
    g_ops[g_opsN++] = op;
    // Snapshot the whole buffer at the FIRST sprite call (op index 1) to
    // lock the intermediate (sprite-1) state.
    if (g_opsN == 2) {
        for (int i = 0; i < 12; i++) g_snap[i] = g_buf[i];
    }
}

static void bindFixtures() {
    disp_title_station_detail::bindGetTxmDatHead(f_getTxmDatHead);
    disp_title_station_detail::bindEntryFastSprite1(f_entryFastSprite1);
    disp_title_station_detail::p_stStartType = &g_stStartType;
    disp_title_station_detail::p_gamespman = &g_spman;
    disp_title_station_detail::p_stinf = g_stinf;
    disp_title_station_detail::p_rsp = g_rspBase;
}

// index into g_stinf for StStartType t: 0x18 * t bytes / 4 = 6 * t words.
static int stinfIndex(int32_t t) {
    return (0x18 * t) / 4;
}

int main() {
    bindFixtures();

    // ── Scenario 1: the happy path (StStartType = 3, param_1 = 500) ───────
    resetAll();
    g_stStartType = 3;
    g_stinf[0] = 0x11;
    g_stinf[stinfIndex(3)] = 0x55;  // the looked-up TXM id
    g_stinf[stinfIndex(10)] = 0x99;
    impl_DispTitle_station(500, 0xDEAD);

    CHECK(g_opsN == 3, "op count == 3 (getTxm + 2 sprites)");
    if (g_opsN == 3) {
        CHECK(g_ops[0].kind == OP_GETTXM && g_ops[0].p == g_spman &&
                  g_ops[0].i1 == 0x55,
              "op0 getTxm(gamespman, 0x55) — stinf[0x18*3]");
        CHECK(g_ops[1].kind == OP_ENTRYFAST && g_ops[1].p == g_head &&
                  g_ops[1].p2 == reinterpret_cast<void*>(g_rspBase),
              "op1 entryFast(0, head, base)");
        CHECK(g_ops[2].kind == OP_ENTRYFAST && g_ops[2].p == g_head &&
                  g_ops[2].p2 == reinterpret_cast<void*>(g_rspBase),
              "op2 entryFast(0, head, base) — tail");
    }

    // The intermediate state (after sprite 1, captured at the 2nd call):
    // words relative to the base (g_buf[4]):
    CHECK(g_snap[2] == 500u, "intermediate base[-8] = param_1");
    CHECK(g_snap[3] == 0x8eu, "intermediate base[-4] = 0x8e");
    CHECK(g_snap[4] == 0x80808080u, "intermediate base[+0] = 0x80808080");
    CHECK(g_snap[5] == 0x37u, "intermediate base[+4] = 0x37");
    CHECK(g_snap[6] == 0xCAFEu, "intermediate base[+8] untouched");
    CHECK(g_snap[7] == 0xCAFEu, "intermediate base[+12] untouched");

    // The final state (after sprite 2):
    CHECK(g_buf[2] == 503u, "final base[-8] = param_1 + 3");
    CHECK(g_buf[3] == 0x91u, "final base[-4] = 0x91");
    CHECK(g_buf[4] == 0x32808080u, "final base[+0] = 0x32808080 (lit4)");
    CHECK(g_buf[5] == 0x38u, "final base[+4] = 0x38");
    CHECK(g_buf[6] == 0xCAFEu, "final base[+8] untouched");
    CHECK(g_buf[7] == 0xCAFEu, "final base[+12] untouched");

    // ── Scenario 2: other StStartType values (the 0x18-stride lookup) ─────
    resetAll();
    g_stStartType = 0;
    g_stinf[0] = 0x77;
    impl_DispTitle_station(10, 0);
    CHECK(g_opsN == 3, "stType=0: op count");
    CHECK(g_ops[0].kind == OP_GETTXM && g_ops[0].i1 == 0x77,
          "stType=0: id = stinf[0]");

    resetAll();
    g_stStartType = 10;
    impl_DispTitle_station(10, 0);
    CHECK(g_ops[0].kind == OP_GETTXM && g_ops[0].i1 == 0x99,
          "stType=10: id = stinf[0x18*10/4] = stinf[60]");

    // ── Scenario 3: param_1 negative (0xfffffffb): 32-bit store wrap ──────
    resetAll();
    g_stStartType = 3;
    impl_DispTitle_station(-5, 0xBEEF);  // param_2 is never read
    CHECK(g_opsN == 3, "negative param_1: op count");
    CHECK(g_buf[2] == static_cast<uint32_t>(-5 + 3),
          "final base[-8] = -2 as u32");
    CHECK(g_snap[2] == static_cast<uint32_t>(-5),
          "intermediate base[-8] = -5 as u32");

    // ── Scenario 4: unbound seams — no calls, no crash ────────────────────
    disp_title_station_detail::s_getTxmDatHead = nullptr;
    disp_title_station_detail::s_entryFastSprite1 = nullptr;
    resetAll();
    impl_DispTitle_station(7, 9);
    CHECK(g_opsN == 0, "unbound: no callee ops");
    CHECK(g_buf[4] == 0x32808080u, "unbound: stores still happen");
    CHECK(g_buf[2] == 10u, "unbound: base[-8] = 7 + 3");

    // Null p_rsp: no crash, no stores, sprite arg null on both calls.
    disp_title_station_detail::bindGetTxmDatHead(f_getTxmDatHead);
    disp_title_station_detail::bindEntryFastSprite1(f_entryFastSprite1);
    disp_title_station_detail::p_rsp = nullptr;
    resetAll();
    impl_DispTitle_station(7, 9);
    CHECK(g_opsN == 3, "null rsp: calls still happen");
    CHECK(g_ops[1].p2 == nullptr, "null rsp: sprite arg null (call 1)");
    CHECK(g_ops[2].p2 == nullptr, "null rsp: sprite arg null (call 2)");

    if (failures == 0) std::printf("all disp_title_station tests passed\n");
    return failures;
}
