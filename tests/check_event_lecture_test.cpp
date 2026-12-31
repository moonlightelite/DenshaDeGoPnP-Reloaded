// Locks the CheckEventLecture (0x1c77c9) port against the disassembly.
//
// CheckEventLecture is the route-position lecture trigger (87 instructions,
// 0x1c77c8-0x1c78c6): 4 gate calls in a fixed order (getEventGrpPointAddr(0),
// getGameData, getGameMode, checkLecturePcmPlay) behind the
// GameCondition < 0 / mode == 1 / pcm != 0 gates, then a lookahead scan of
// the group-0 event list (36-byte records, float at +0x18, tag at +8) in
// the _RunDir direction while |signed diff| <= 400.0f (the SIGN follows the
// index branch: i > 0 -> rec - pos, else pos - rec; the break is bgt =
// strict ordered, so a NaN diff does NOT break).
//
// The exact operation sequence locked per path:
//   gates:      EVGRP(0), GD, MODE, PCM
//   tag 0x30:   f1 = 0x6d4310; if f1 == 0 { f1 = mode; if MODE() == 1
//               ENTRY(0x33); RE-READ i/pos } ADVANCE
//   tag < 0x30 / tag > 0x41 / tz == 1: ADVANCE (no re-read, no calls)
//   tags 0x31..0x41 (tz != 1): SPEED; if speed < 5.0 OR NaN -> RE-READ +
//               ADVANCE; else f2 = 0x6d4314; if f2 != 0 -> RE-READ +
//               ADVANCE; else { f2 = mode; tz 0: if MODE() == 1 ENTRY(0x1e);
//               tz 3: if MODE() == 1 ENTRY(0x1d); tz 2: latch only }
//               RE-READ + ADVANCE
//   ADVANCE = base += i * 36; loop re-reads rec/pos every iteration.
//
// Phases: 1 happy path (0x33 + 0x1e fires, 9 calls, end state locked).
// 2 mode-gate, 3 cond-gate, 4 pcm-gate negative controls. 5 f1-latch preset
// (no fire). 6/6b speed-gate fail (4.9f and NaN). 7 policy 2 (latch, no
// fire). 8 policy 3 (0x1d). 9 unbound-entryLecture negative control. 10
// diff > 400 immediate break (no tag logic). 11 NaN diff (does NOT break —
// locks the bgt trap). 12 null-base negative control.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

#include "graphics/check_event_lecture.h"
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
    OP_EVGRP = 1,  // getEventGrpPointAddr(arg)
    OP_GD,         // getGameData()
    OP_MODE,       // getGameMode(): arg = returned mode
    OP_PCM,        // checkLecturePcmPlay(): arg = 0/1
    OP_SPEED,      // getSpeed(): arg = float bits
    OP_ENTRY,      // entryLecture(arg): arg = lecture id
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
static intptr_t fbits(float f) {
    int32_t b;
    std::memcpy(&b, &f, 4);
    return (intptr_t)(uint32_t)b;
}

// ── Fixtures (bound to the seams) ────────────────────────────────────────────
// The DGF_GameData fixture: only +4 (time_zone_policy) is read.
static int32_t g_gd[2];  // g_gd[1] = time_zone_policy

// 36-byte event records: tag at +8 (s16), float at +0x18.
struct Rec {
    uint8_t pad[8];
    int16_t tag;
    uint8_t pad2[14];
    float dist;
    uint8_t rest[8];
};
static_assert(sizeof(Rec) == 36, "record stride must be 36");
static Rec g_recs[4];

// Global mirrors.
static int32_t g_cond = -1;
static int32_t g_dir  = 1;
static float   g_pos  = 0.0f;
static int32_t g_l30  = 0;    // 0x6d4310
static int32_t g_lspd = 0;    // 0x6d4314

// Controllable callee results.
static int   g_mode = 1;
static bool  g_pcm  = true;
static float g_speed = 10.0f;

static void* f_evgrp(int g) { logOp(OP_EVGRP, 0, g); return g_recs; }
static void* f_gd() { logOp(OP_GD, 0, 0); return g_gd; }
static int   f_mode() { logOp(OP_MODE, 0, g_mode); return g_mode; }
static bool  f_pcm() { logOp(OP_PCM, 0, g_pcm ? 1 : 0); return g_pcm; }
static float f_speed() { logOp(OP_SPEED, 0, fbits(g_speed)); return g_speed; }
static void  f_entry(int id) { logOp(OP_ENTRY, 0, id); }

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
    namespace csl = check_event_lecture_detail;

    csl::bindGetEventGrpPointAddr(f_evgrp);
    csl::bindGetGameData(f_gd);
    csl::bindGetGameMode(f_mode);
    csl::bindCheckLecturePcmPlay(f_pcm);
    csl::bindGetSpeed(f_speed);
    csl::bindEntryLecture(f_entry);
    csl::p_gameCondition = &g_cond;
    csl::p_runDir        = &g_dir;
    csl::p_runPos        = &g_pos;
    csl::p_lectFlg30     = &g_l30;
    csl::p_lectFlgSpd    = &g_lspd;

    g_gd[0] = 0xdeadbeef;
    g_gd[1] = 0;  // tz 0

    // ── Phase 1: happy path (0x33 + 0x1e fires) ────────────────────────────
    // rec0 tag 0x30 float 100 (diff 100 <= 400): f1 = 1, MODE, ENTRY(0x33),
    // reload, advance. rec1 tag 0x00: advance. rec2 tag 0x41 float 50 (diff
    // 50 < 400), tz 0, speed 10 >= 5, f2 = 0: f2 = 1, MODE, ENTRY(0x1e),
    // reload, advance. rec3 tag 0x38 float 1000 (diff 1000 > 400): return.
    g_recs[0].tag = 0x30; g_recs[0].dist = 100.0f;
    g_recs[1].tag = 0x00; g_recs[1].dist = 50.0f;
    g_recs[2].tag = 0x41; g_recs[2].dist = 50.0f;
    g_recs[3].tag = 0x38; g_recs[3].dist = 1000.0f;
    g_cond = -1; g_mode = 1; g_pcm = true; g_dir = 1; g_pos = 0.0f;
    g_l30 = 0; g_lspd = 0; g_speed = 10.0f; g_gd[1] = 0;

    g_opsN = 0;
    impl_CheckEventLecture();

    static const Op exp1[] = {
        {OP_EVGRP, 0, 0},
        {OP_GD,    0, 0},
        {OP_MODE,  0, 1},
        {OP_PCM,   0, 1},
        {OP_MODE,  0, 1},        // the 0x33 re-check
        {OP_ENTRY, 0, 0x33},
        {OP_SPEED, 0, fbits(10.0f)},
        {OP_MODE,  0, 1},        // the 0x1e re-check
        {OP_ENTRY, 0, 0x1e},
    };
    checkSeq(exp1, 9, "phase1 seq");
    CHECK(g_l30 == 1, "phase1 f1 == mode (1)");
    CHECK(g_lspd == 1, "phase1 f2 == mode (1)");
    CHECK(g_dir == 1, "phase1 _RunDir untouched");
    CHECK(g_pos == 0.0f, "phase1 _RunPos untouched");

    // ── Phase 2: mode-gate negative control ─────────────────────────────────
    g_mode = 0;
    g_l30 = 0x77; g_lspd = 0x88;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp2[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 0},
    };
    checkSeq(exp2, 3, "phase2 seq");
    CHECK(g_l30 == 0x77, "phase2 f1 untouched (mode gate)");
    CHECK(g_lspd == 0x88, "phase2 f2 untouched (mode gate)");

    // ── Phase 3: cond-gate negative control ─────────────────────────────────
    g_cond = 1;
    g_mode = 1;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp3[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0},
    };
    checkSeq(exp3, 2, "phase3 seq");

    // ── Phase 4: pcm-gate negative control ──────────────────────────────────
    g_pcm = false;
    g_cond = -1;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp4[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 0},
    };
    checkSeq(exp4, 4, "phase4 seq");

    // ── Phase 5: f1-latch preset (0x30 already fired) ───────────────────────
    // rec0 tag 0x30 float 100, f1 preset 5: no re-check, no fire; advance
    // (no re-read). rec1 tag 0x00 float 50: advance. rec2 float 1000: return.
    g_pcm = true;
    g_l30 = 5;
    g_recs[1].dist = 50.0f;
    g_recs[2].dist = 1000.0f;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp5[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 1},
    };
    checkSeq(exp5, 4, "phase5 seq");
    CHECK(g_l30 == 5, "phase5 f1 untouched (latch preset)");

    // ── Phase 6: speed-gate fail (4.9f) ─────────────────────────────────────
    // rec0 tag 0x31 float 100, tz 0, speed 4.9 < 5: SPEED, reload, advance.
    // rec1 float 1000: return.
    g_l30 = 0;
    g_recs[0].tag = 0x31; g_recs[0].dist = 100.0f;
    g_recs[1].tag = 0x00; g_recs[1].dist = 1000.0f;
    g_speed = 4.9f;
    g_lspd = 0x99;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp6[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 1},
        {OP_SPEED, 0, fbits(4.9f)},
    };
    checkSeq(exp6, 5, "phase6 seq");
    CHECK(g_lspd == 0x99, "phase6 f2 untouched (speed gate fail)");

    // ── Phase 6b: speed-gate fail (NaN — VFP unordered, same path) ─────────
    g_speed = std::numeric_limits<float>::quiet_NaN();
    g_opsN = 0;
    impl_CheckEventLecture();
    // The speed arg is the NaN bits themselves (unordered compare path).
    {
        static const Op exp6b[] = {
            {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1},
            {OP_PCM, 0, 1},
            {OP_SPEED, 0, fbits(g_speed)},
        };
        checkSeq(exp6b, 5, "phase6b seq (NaN bits)");
    }
    CHECK(g_lspd == 0x99, "phase6b f2 untouched (NaN speed)");

    // ── Phase 7: policy 2 (latch set, nothing fired) ────────────────────────
    g_gd[1] = 2;
    g_speed = 10.0f;
    g_lspd = 0;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp7[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 1},
        {OP_SPEED, 0, fbits(10.0f)},
    };
    checkSeq(exp7, 5, "phase7 seq");
    CHECK(g_lspd == 1, "phase7 f2 == mode (policy 2 latch)");

    // ── Phase 8: policy 3 (fires 0x1d) ──────────────────────────────────────
    g_gd[1] = 3;
    g_lspd = 0;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp8[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 1},
        {OP_SPEED, 0, fbits(10.0f)},
        {OP_MODE,  0, 1},
        {OP_ENTRY, 0, 0x1d},
    };
    checkSeq(exp8, 7, "phase8 seq");
    CHECK(g_lspd == 1, "phase8 f2 == mode (policy 3)");

    // ── Phase 9: unbound-entryLecture negative control ──────────────────────
    // 0x30 fires the latch + re-check, but the unbound entryLecture seam is
    // skipped (no OP_ENTRY token); the scan ends at rec1 (float 1000).
    g_gd[1] = 0;
    csl::s_entryLecture = nullptr;
    g_l30 = 0;
    g_recs[0].tag = 0x30; g_recs[0].dist = 100.0f;
    g_recs[1].tag = 0x00; g_recs[1].dist = 1000.0f;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp9[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 1},
        {OP_MODE,  0, 1},
    };
    checkSeq(exp9, 5, "phase9 seq");
    CHECK(g_l30 == 1, "phase9 f1 set despite unbound entryLecture");
    csl::s_entryLecture = f_entry;

    // ── Phase 10: diff > 400 immediate break (no tag logic) ─────────────────
    static const Op exp4b[] = {
        {OP_EVGRP, 0, 0}, {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 1},
    };
    g_recs[0].tag = 0x30; g_recs[0].dist = 500.0f;
    g_l30 = 0x55;
    g_opsN = 0;
    impl_CheckEventLecture();
    checkSeq(exp4b, 4, "phase10 seq");
    CHECK(g_l30 == 0x55, "phase10 f1 untouched (broke before tag logic)");

    // ── Phase 11: NaN diff (bgt is strict ordered — does NOT break) ────────
    // rec0 dist NaN, dir 1: diff = NaN; the break is bgt (unordered does not
    // fire) -> the tag logic runs (tag 0x00 -> advance). rec1 float 1000 ->
    // return. Locks the VFP flag-sync trap.
    g_recs[0].tag = 0x00;
    g_recs[0].dist = std::numeric_limits<float>::quiet_NaN();
    g_recs[1].dist = 1000.0f;
    g_opsN = 0;
    impl_CheckEventLecture();
    checkSeq(exp4b, 4, "phase11 seq");

    // ── Phase 12: null-base negative control ────────────────────────────────
    // Unbound getEventGrpPointAddr -> base null -> the hardening skips the
    // scan (the original would fault); the gates still run.
    csl::s_getEventGrpPointAddr = nullptr;
    g_opsN = 0;
    impl_CheckEventLecture();
    static const Op exp12[] = {
        {OP_GD, 0, 0}, {OP_MODE, 0, 1}, {OP_PCM, 0, 1},
    };
    checkSeq(exp12, 3, "phase12 seq");
    csl::s_getEventGrpPointAddr = f_evgrp;

    if (failures == 0)
        std::printf("check_event_lecture: all checks passed\n");
    return failures ? 1 : 0;
}
