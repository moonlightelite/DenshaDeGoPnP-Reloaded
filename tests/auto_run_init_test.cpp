// Locks the AutoRun_Init (0x1a3fa9) port against the disassembly.
//
// AutoRun_Init is the conductor-mode setup driver (103 instructions,
// 0x1a3fa8-0x1a40c6): 6 calls in a fixed order, 22 global stores in address
// order, a mode gate (getGameMode() == 2), and a data-dependent pre-scan of
// the group-0 event list that preloads the nearest speed-limit tag (km_speed
// = (short)tag - 0x34, *5, tags 0x35..0x4d; the 0x4e electrified tag only
// restamps kaizyo_flg = 2) and the nearest slope tag (saka_flg = (short)tag
// - 0x18, tags 0x18..0x1a), stepping ±36 bytes per record in the _RunDir
// direction and ending at the first checkEventListUse() == 0 (kaizyo_flg = 2,
// return).
//
// The exact operation sequence locked here:
//   1.  getGameStatus()           0x1c3d50   (return discarded)
//   2.  getGameData()             0x1a0e14
//   3.  kaizyo_flg = 2            0x6cd638   (UNCONDITIONAL)
//   4.  ret_splayflg = 1          0x6cd63c   (UNCONDITIONAL)
//   5.  getGameMode()             0x1c3e3c   (RETURN if != 2)
//   6.  saka_flg = mode           0x567394
//   7.  event_kyori = 0           0x6cd628
//   8.  cap = cap_table[idx]      0x4232d0   (idx = gameData->+4)
//   9.  event_kyori2 = 0          0x6cd654
//   10. san_kyori_ho = 0          0x6cd640
//   11. max_speed = cap           0x6cd658
//   12. himax_speed = cap         0x6cd65c
//   13. km_speed = cap            0x6cd62c
//   14. stop_train_no = 0         0x6cd644
//   15. san_kyori_flg = 0         0x6cd634
//   16. den_flg = 0               0x6cd630
//   17. restart_flg = 0           0x6cd648
//   18. samatc_flg = 0            0x6cd64c
//   19. zeroret = 0               0x6cd650
//   20. getEventGrpPointAddr(0)   0x1c1644
//   21. samp_event = ev           0x6cd624
//   22. samp_event2 = ev          0x6cd660
//   23. getSpeedP()               0x1b9d1c
//   24. restart_flg = 1           0x6cd648   (the re-set)
//   25. km = float*               0x6cd664   (stored BY POINTER)
//   26. dir = *_RunDir            0x6f0458   (step = (dir<=0)?-36:+36)
//   27. over_flg = 0              0x6cd668
// 28. scan loop: RE-READ samp_event each iteration; speed-limit check
//       (tag <= 0x4d) / 0x4e restamp / slope check (tag <= 0x1a, only while
//       flag <= 0xf); probe = ev + off (BEFORE the advance); off = off -
//       step, step = +36 when _RunDir > 0 else -36; checkEventListUse(0,
//       probe); first 0 -> kaizyo_flg = 2, return. Both found (flag ==
//       0x11) -> return.
//
// Phase 1 drives the full happy path (mode 2, _RunDir = -1, rec0 tag 0x40
// speed-limit, rec1 tag 0x19 slope) and locks the 6-call sequence plus the
// exact end state of all 21 globals. Phase 2 is the mode-gate negative
// control (mode != 2 -> 3 calls, no stores beyond kaizyo/ret_splay). Phase 3
// locks the 0x4e restamp + end-of-scan path (km_speed / saka untouched by
// the scan). Phase 4 is the unbound-seam negative control (getSpeedP and
// checkEventListUse seams nulled: no OP_SPEEDP token, scan stops at the
// first advance, km stored as null).
#include <cstdint>
#include <cstdio>

#include "graphics/auto_run_init.h"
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
    OP_GS = 1,      // getGameStatus()
    OP_GD,          // getGameData()
    OP_MODE,        // getGameMode(): arg = the returned mode
    OP_EVGRP,       // getEventGrpPointAddr(arg)
    OP_SPEEDP,      // getSpeedP()
    OP_CHECKUSE,    // checkEventListUse(0, probe): arg = the probe pointer
};

struct Op {
    int kind;
    int slot;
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
// The DGF_GameData fixture: only +4 (the diagram class) is read.
static int32_t g_gd[2];       // g_gd[1] = idx
static int32_t g_cap[4] = {60, 100, 70, 100};  // _T_auto_maxspeed

// The group-0 event records: 36 bytes each, tag at +8.
struct Rec {
    uint8_t pad[8];
    uint16_t tag;
    uint8_t rest[26];
};
static Rec g_recs[4];

// The 0x6cd624 state-struct mirrors + saka_flg + _RunDir.
static void*     g_se  = nullptr;
static uint32_t  g_ek  = 0xAAAA;
static int32_t   g_kms = -1;
static uint32_t  g_den = 0xBBBB;
static uint32_t  g_skf = 0xCCCC;
static uint32_t  g_kai = 0xDDDD;
static uint32_t  g_rsp = 0xEEEE;
static uint32_t  g_shk = 0xFFFF;
static uint32_t  g_stn = 0x1111;
static uint32_t  g_rst = 0x2222;
static uint32_t  g_sam = 0x3333;
static uint32_t  g_zer = 0x4444;
static uint32_t  g_ek2 = 0x5555;
static int32_t   g_max = -1;
static int32_t   g_him = -1;
static void*     g_se2 = nullptr;
static void*     g_km  = nullptr;
static uint32_t  g_ovr = 0x6666;
static int32_t   g_saka = -1;
static int32_t   g_rdir = 1;
static float     g_speedVal = 37.5f;  // the getSpeedP() target

// Controllable callee results.
static int  g_mode = 2;
static bool g_inUse = true;

// Recording function seams.
static int* f_gstatus() { logOp(OP_GS, 0, 0); return nullptr; }
static void* f_gdata() { logOp(OP_GD, 0, 0); return g_gd; }
static int f_mode() { logOp(OP_MODE, 0, g_mode); return g_mode; }
static void* f_evgrp(int g) { logOp(OP_EVGRP, 0, g); return g_recs; }
static float* f_speedp() { logOp(OP_SPEEDP, 0, 0); return &g_speedVal; }
static bool f_checkuse(int, const void* p) {
    logOp(OP_CHECKUSE, 0, (intptr_t)p);
    return g_inUse;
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
    namespace ar = autorun_init_detail;

    // Bind every seam: function seams to the recording fixtures, data seams
    // to the fixture mirrors (mirroring the 32-bit layout above).
    ar::bindGetGameStatus(f_gstatus);
    ar::bindGetGameData(f_gdata);
    ar::bindGetGameMode(f_mode);
    ar::bindGetEventGrpPointAddr(f_evgrp);
    ar::bindGetSpeedP(f_speedp);
    ar::bindCheckEventListUse(f_checkuse);
    ar::p_sampEvent = &g_se;
    ar::p_eventKyori = &g_ek;
    ar::p_kmSpeed = &g_kms;
    ar::p_denFlg = &g_den;
    ar::p_sanKyoriFlg = &g_skf;
    ar::p_kaizyoFlg = &g_kai;
    ar::p_retSplayFlg = &g_rsp;
    ar::p_sanKyoriHo = &g_shk;
    ar::p_stopTrainNo = &g_stn;
    ar::p_restartFlg = &g_rst;
    ar::p_samatcFlg = &g_sam;
    ar::p_zeroret = &g_zer;
    ar::p_eventKyori2 = &g_ek2;
    ar::p_maxSpeed = &g_max;
    ar::p_himaxSpeed = &g_him;
    ar::p_sampEvent2 = &g_se2;
    ar::p_km = &g_km;
    ar::p_overFlg = &g_ovr;
    ar::p_sakaFlg = &g_saka;
    ar::p_autoMaxSpeed = g_cap;
    ar::p_runDir = &g_rdir;

    g_gd[0] = 0xdeadbeef;
    g_gd[1] = 1;  // diagram class 1 -> cap 100

    // ── Phase 1: happy path (mode 2, forward scan) ─────────────────────────
    // rec0 tag 0x40 (speed limit: km_speed = (64-52)*5 = 60); rec1 tag 0x19
    // (slope: saka_flg = 1) -> flag 0x11 -> return. _RunDir = -1 -> step
    // -36 -> off increases: probe of the single checkEventListUse call is
    // ev + 0 (computed before the advance).
    g_recs[0].tag = 0x40;
    g_recs[1].tag = 0x19;
    g_mode = 2;
    g_inUse = true;
    g_rdir = -1;

    g_opsN = 0;
    impl_AutoRun_Init();

    static const Op exp1[] = {
        {OP_GS,      0, 0},
        {OP_GD,      0, 0},
        {OP_MODE,    0, 2},
        {OP_EVGRP,   0, 0},
        {OP_SPEEDP,  0, 0},
        {OP_CHECKUSE, 0, (intptr_t)g_recs},  // ev + 0 (before the advance)
    };
    checkSeq(exp1, 6, "phase1 seq");

    // Exact end state of all 21 globals.
    CHECK(g_kai == 2, "phase1 kaizyo_flg == 2");
    CHECK(g_rsp == 1, "phase1 ret_splayflg == 1");
    CHECK(g_saka == 1, "phase1 saka_flg == 1 (slope tag 0x19)");
    CHECK(g_ek == 0, "phase1 event_kyori == 0");
    CHECK(g_kms == 60, "phase1 km_speed == 60 ((0x40-0x34)*5)");
    CHECK(g_den == 0, "phase1 den_flg == 0");
    CHECK(g_skf == 0, "phase1 san_kyori_flg == 0");
    CHECK(g_shk == 0, "phase1 san_kyori_ho == 0");
    CHECK(g_stn == 0, "phase1 stop_train_no == 0");
    CHECK(g_rst == 1, "phase1 restart_flg == 1 (re-set after 0)");
    CHECK(g_sam == 0, "phase1 samatc_flg == 0");
    CHECK(g_zer == 0, "phase1 zeroret == 0");
    CHECK(g_ek2 == 0, "phase1 event_kyori2 == 0");
    CHECK(g_max == 100, "phase1 max_speed == cap 100");
    CHECK(g_him == 100, "phase1 himax_speed == cap 100");
    CHECK(g_se == g_recs, "phase1 samp_event == ev");
    CHECK(g_se2 == g_recs, "phase1 samp_event2 == ev");
    CHECK(g_km == &g_speedVal, "phase1 km == the getSpeedP() float*");
    CHECK(g_ovr == 0, "phase1 over_flg == 0");

    // ── Phase 2: mode-gate negative control ─────────────────────────────────
    // getGameMode() != 2 -> return after the two unconditional stores. No
    // scan, no other store: saka / event_kyori / km keep their phase-1
    // values (sentinel-checked).
    g_saka = 0x77;
    g_mode = 0;
    g_opsN = 0;
    impl_AutoRun_Init();

    static const Op exp2[] = {
        {OP_GS,   0, 0},
        {OP_GD,   0, 0},
        {OP_MODE, 0, 0},
    };
    checkSeq(exp2, 3, "phase2 seq");
    CHECK(g_kai == 2, "phase2 kaizyo_flg == 2 (unconditional)");
    CHECK(g_rsp == 1, "phase2 ret_splayflg == 1 (unconditional)");
    CHECK(g_saka == 0x77, "phase2 saka_flg untouched (mode gate)");
    CHECK(g_ek == 0, "phase2 event_kyori untouched (phase-1 value)");
    CHECK(g_kms == 60, "phase2 km_speed untouched");
    CHECK(g_rst == 1, "phase2 restart_flg untouched");
    CHECK(g_km == &g_speedVal, "phase2 km untouched");
    CHECK(g_se == g_recs, "phase2 samp_event untouched");

    // ── Phase 3: 0x4e restamp + end-of-scan (checkuse false) ────────────────
    // rec0 tag 0x4e: kaizyo_flg = 2, flag |= 1 (km_speed NOT updated); the
    // slope check sees 0x4e > 0x1a (nothing); advance; checkEventListUse ==
    // 0 -> kaizyo_flg = 2, return. km_speed stays at the cap (100) and
    // saka stays at the mode store (2).
    g_recs[0].tag = 0x4e;
    g_recs[1].tag = 0x19;
    g_mode = 2;
    g_inUse = false;
    g_rdir = -1;
    g_opsN = 0;
    impl_AutoRun_Init();

    static const Op exp3[] = {
        {OP_GS,      0, 0},
        {OP_GD,      0, 0},
        {OP_MODE,    0, 2},
        {OP_EVGRP,   0, 0},
        {OP_SPEEDP,  0, 0},
        {OP_CHECKUSE, 0, (intptr_t)g_recs},  // ev + 0 (before the advance)
    };
    checkSeq(exp3, 6, "phase3 seq");
    CHECK(g_kms == 100, "phase3 km_speed == cap (0x4e does not touch it)");
    CHECK(g_saka == 2, "phase3 saka_flg == mode (2), scan found no slope");
    CHECK(g_kai == 2, "phase3 kaizyo_flg == 2 (0x4e restamp + end-of-scan)");
    CHECK(g_rst == 1, "phase3 restart_flg re-set to 1");

    // ── Phase 4: unbound-seam negative control ──────────────────────────────
    // getSpeedP and checkEventListUse seams nulled: no OP_SPEEDP token, km
    // untouched, the scan's first advance hits the unbound checkEventListUse
    // (treated as "not in use") -> kaizyo_flg = 2, return.
    g_recs[0].tag = 0x40;
    g_recs[1].tag = 0x19;
    g_mode = 2;
    ar::s_getSpeedP = nullptr;
    ar::s_checkEventListUse = nullptr;
    g_km = (void*)0x1234;  // sentinel: overwritten by the null store
    g_opsN = 0;
    impl_AutoRun_Init();

    static const Op exp4[] = {
        {OP_GS,    0, 0},
        {OP_GD,    0, 0},
        {OP_MODE,  0, 2},
        {OP_EVGRP, 0, 0},
        // no OP_SPEEDP (seam null), no OP_CHECKUSE (seam null -> not in use)
    };
    checkSeq(exp4, 4, "phase4 seq");
    CHECK(g_km == nullptr, "phase4 km == nullptr (unbound getSpeedP stored)");
    CHECK(g_kms == 60, "phase4 km_speed == 60 (scan did run the speed check)");
    CHECK(g_kai == 2, "phase4 kaizyo_flg == 2 (unbound checkuse -> end)");

    // Restore the seams (byte-exact ports are stateless consumers).
    ar::s_getSpeedP = f_speedp;
    ar::s_checkEventListUse = f_checkuse;

    if (failures == 0)
        std::printf("auto_run_init: all checks passed\n");
    return failures ? 1 : 0;
}
