// Locks the MapFree (0x1ed761) port against the disassembly.
//
// MapFree is the map-teardown driver: 13 calls in a fixed order plus exactly
// one store (RouteTableAll = 0). The original's disassembly (30 instructions,
// 0x1ed760-0x1ed7c4) fixes:
//   1. freeTaikouList()            0x1bf0f4
//   2. trEvDeleteEventTable()      0x1c1f28
//   3. trStDeleteMainStationTable() 0x20ed50
//   4. freeChangeData()            0x1ee514
//   5. Map_Free(0)                 0x1edc7c (r0 = 0)
//   6. RouteTableAll = 0           0x6d8af0  (str.w [r6],#4 — the only store)
//   7. XfreeN(&_MapWork)           0x6f04f8  via 0x1ad340
//   8. XfreeN(&_MapWork + 4)       0x6f04fc  via 0x1ad340
//   9. freeGameData()              0x1a0b38
//  10. BgDeleteWork()              0x1a5138
//  11. WinClose(HwinFar)           0x6f05a0 BY VALUE, unconditional, never
//                                  written
//  12. WgpCancel(&WgpAddr)         0x6d8af4  via 0x224580
//  13. WgpCancel(&WgpHmAddr)       0x6d8af8  via 0x224580
//  14. DenDisableSend()            0x1b5f54  (tail call, last operation)
//
// The XfreeN / WgpCancel side-effects are locked to their verified
// disassembly:
//   XfreeN @ 0x1ad340: q = *p; if (q) { free(q); *p = 0; }   (cbz: a null
//     entry neither frees nor stores — the end state is 0 either way)
//   WgpCancel @ 0x224580: m = *slot; if (m) { helper(**slot);
//     *m = 0; *slot = 0; }   (the helper 0x196c40 gets the manager's FIRST
//     WORD; then that word and the slot are nulled; a null entry does nothing)
//
// Phase 1 drives impl_MapFree with every slot non-null: the full 13-token
// sequence (with the freed / cancelled values) and the exact end state of all
// six globals. Phase 2 drives it again with everything already nulled: the
// 9-token sequence (the XfreeN / WgpCancel callees skip their work on null
// entries — 13 - 2 xfreeN - 2 wgpCancel = 9) and HwinFar still passed by
// value (MapFree never nulls it).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/map_free.h"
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
    OP_TAIKOU = 1,       // freeTaikouList()
    OP_TREVE,            // trEvDeleteEventTable()
    OP_TRST,             // trStDeleteMainStationTable()
    OP_CHG,              // freeChangeData()
    OP_MAPFREE,          // Map_Free(arg)
    OP_XFREEN,           // XfreeN(slot): arg = the value that was freed
    OP_GAME,             // freeGameData()
    OP_BGDEL,            // BgDeleteWork()
    OP_WINCLOSE,         // WinClose(arg): arg = the value passed by value
    OP_WGPCANCEL,        // WgpCancel(slot): arg = the manager word cancelled
    OP_DEN,              // DenDisableSend()
};

struct Op {
    int kind;
    int slot;      // 0/1 for the XfreeN / WgpCancel slot pair
    intptr_t arg;
};

static Op g_ops[64];
static int g_opsN = 0;
static void logOp(int kind, int slot, intptr_t arg) {
    if (g_opsN < 64)
        g_ops[g_opsN] = {kind, slot, arg};
    ++g_opsN;
}

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// Six global slots, mirroring the 32-bit layout:
//   0x6d8af0 RouteTableAll / 0x6f04f8 _MapWork[0] / 0x6f04fc _MapWork[1]
//   0x6d8af4 WgpAddr / 0x6d8af8 WgpHmAddr / 0x6f05a0 HwinFar
static uint32_t g_rt = 0x12345678;      // RouteTableAll
static void*    g_mw[2]  = {nullptr, nullptr};  // _MapWork[0/1]
static void*    g_wgp[2] = {nullptr, nullptr};  // WgpAddr / WgpHmAddr
static void*    g_hw     = nullptr;        // HwinFar

// The two _MapWork allocations (sentinels; never really freed).
static uint8_t g_bufA[8], g_bufB[8];

// The two wingroup managers: first word = the vtable word WgpCancel's helper
// (0x196c40) receives.
static uint32_t g_mgrA[2], g_mgrB[2];

// Recording function seams.
static void f_taikou()  { logOp(OP_TAIKOU, 0, 0); }
static void f_treve()   { logOp(OP_TREVE, 0, 0); }
static void f_trst()    { logOp(OP_TRST, 0, 0); }
static void f_chg()     { logOp(OP_CHG, 0, 0); }
static void f_mapfree(int v) { logOp(OP_MAPFREE, 0, v); }
static void f_game()    { logOp(OP_GAME, 0, 0); }
static void f_bgdel()   { logOp(OP_BGDEL, 0, 0); }
static void f_winclose(void* h) { logOp(OP_WINCLOSE, 0, (intptr_t)h); }
static void f_den()     { logOp(OP_DEN, 0, 0); }

// XfreeN @ 0x1ad340: q = *p; if (q) { free(q); *p = 0; }
static void f_xfreeN(void** p) {
    const int slot = (p == &g_mw[0]) ? 0 : 1;
    void* q = *p;
    if (q) {
        logOp(OP_XFREEN, slot, (intptr_t)q);  // the free (q is a fixture)
        *p = nullptr;
    }
}

// WgpCancel @ 0x224580: m = *slot; if (m) { helper(**slot); *m = 0; *slot = 0; }
static void f_wgpCancel(void** slot) {
    const int idx = (slot == &g_wgp[0]) ? 0 : 1;
    uint32_t* m = reinterpret_cast<uint32_t*>(*slot);
    if (m) {
        const uint32_t vt = m[0];
        logOp(OP_WGPCANCEL, idx, (intptr_t)vt);  // helper(**slot), 0x196c40
        m[0] = 0;                                // null the manager's word
        *slot = nullptr;                         // null the slot
    }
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

int main() {
    namespace mf = mapfree_detail;

    // Bind every seam: function seams to the recording fixtures, data seams to
    // the fixture slots (mirroring the 32-bit layout above).
    mf::bindFreeTaikouList(f_taikou);
    mf::bindTrEvDeleteEventTable(f_treve);
    mf::bindTrStDeleteMainStationTable(f_trst);
    mf::bindFreeChangeData(f_chg);
    mf::bindMapFree(f_mapfree);
    mf::bindFreeGameData(f_game);
    mf::bindBgDeleteWork(f_bgdel);
    mf::bindXfreeN(f_xfreeN);
    mf::bindWinClose(f_winclose);
    mf::bindWgpCancel(f_wgpCancel);
    mf::bindDenDisableSend(f_den);
    mf::p_routeTableAll = &g_rt;
    mf::p_mapWork0 = &g_mw[0];
    mf::p_mapWork1 = &g_mw[1];
    mf::p_wgpAddr = &g_wgp[0];
    mf::p_wgpHmAddr = &g_wgp[1];
    mf::p_hwinFar = &g_hw;

    // ── Phase 1: every slot live ──────────────────────────────────────────
    g_mw[0] = &g_bufA[0];
    g_mw[1] = &g_bufB[0];
    g_wgp[0] = &g_mgrA[0];
    g_wgp[1] = &g_mgrB[0];
    g_mgrA[0] = 0x11110000;   // manager-0 vtable word (sentinel)
    g_mgrB[0] = 0x22220000;   // manager-1 vtable word (sentinel)
    g_hw = &g_bufA[4];        // HwinFar: some live window handle

    g_opsN = 0;
    impl_MapFree();

    static const Op exp1[] = {
        {OP_TAIKOU,    0, 0},
        {OP_TREVE,     0, 0},
        {OP_TRST,      0, 0},
        {OP_CHG,       0, 0},
        {OP_MAPFREE,   0, 0},                          // Map_Free(0)
        {OP_XFREEN,    0, (intptr_t)&g_bufA[0]},       // XfreeN(&_MapWork)
        {OP_XFREEN,    1, (intptr_t)&g_bufB[0]},       // XfreeN(&_MapWork+4)
        {OP_GAME,      0, 0},
        {OP_BGDEL,     0, 0},
        {OP_WINCLOSE,  0, (intptr_t)&g_bufA[4]},       // WinClose(HwinFar)
        {OP_WGPCANCEL, 0, 0x11110000},                 // WgpCancel(&WgpAddr)
        {OP_WGPCANCEL, 1, 0x22220000},                 // WgpCancel(&WgpHmAddr)
        {OP_DEN,       0, 0},                          // tail call
    };
    checkSeq(exp1, 13, "phase1 seq");

    // Exact end state of all six globals.
    CHECK(g_rt == 0, "phase1 RouteTableAll == 0");
    CHECK(g_mw[0] == nullptr, "phase1 _MapWork[0] nulled");
    CHECK(g_mw[1] == nullptr, "phase1 _MapWork[1] nulled");
    CHECK(g_wgp[0] == nullptr, "phase1 WgpAddr nulled");
    CHECK(g_wgp[1] == nullptr, "phase1 WgpHmAddr nulled");
    CHECK(g_mgrA[0] == 0, "phase1 manager-0 first word nulled");
    CHECK(g_mgrB[0] == 0, "phase1 manager-1 first word nulled");
    CHECK(g_hw == &g_bufA[4], "phase1 HwinFar untouched (read-only)");

    // ── Phase 2: re-entry with everything already nulled ──────────────────
    // XfreeN / WgpCancel take their cbz skip (no free, no cancel, no store);
    // WinClose still receives HwinFar by value — MapFree never nulls it; the
    // RouteTableAll store fires again (to 0).
    g_opsN = 0;
    impl_MapFree();

    static const Op exp2[] = {
        {OP_TAIKOU,   0, 0},
        {OP_TREVE,    0, 0},
        {OP_TRST,     0, 0},
        {OP_CHG,      0, 0},
        {OP_MAPFREE,  0, 0},
        // (no XfreeN ops — both slots already null)
        {OP_GAME,     0, 0},
        {OP_BGDEL,    0, 0},
        {OP_WINCLOSE, 0, (intptr_t)&g_bufA[4]},
        // (no WgpCancel ops — both slots already null)
        {OP_DEN,      0, 0},
    };
    checkSeq(exp2, 9, "phase2 seq");

    CHECK(g_rt == 0, "phase2 RouteTableAll still 0");
    CHECK(g_mw[0] == nullptr && g_mw[1] == nullptr, "phase2 _MapWork still null");
    CHECK(g_wgp[0] == nullptr && g_wgp[1] == nullptr, "phase2 WgpAddrs still null");
    CHECK(g_mgrA[0] == 0 && g_mgrB[0] == 0, "phase2 manager words still null");
    CHECK(g_hw == &g_bufA[4], "phase2 HwinFar still untouched");

    if (failures == 0)
        std::printf("map_free: all checks passed\n");
    return failures ? 1 : 0;
}
