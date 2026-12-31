// Locks the commonMapFunc (0x1e777d) port against the disassembly.
//
// commonMapFunc is the per-frame game-loop dispatcher. Its body (12
// instructions, 0x1e777c-0x1e77a7) is exactly nine callee calls in a fixed
// order — eight argument-less `bl` calls and a final TAIL call
// (`movs r0, #0x0` + `b.w 0x1c69ac`) that passes the argument 0 to
// judgeGameManner:
//
//   0x1e777e: bl   trEvCheckEventI   (0x1c1fb4)
//   0x1e7782: bl   controlEventFunc  (0x1bb754)
//   0x1e7786: bl   TimeCtl           (0x2137ec)
//   0x1e778a: bl   controlGameSe     (0x1e0464)
//   0x1e778e: bl   TaikouControl     (0x1bf5d4)
//   0x1e7792: bl   PlayAnnounce      (0x1e46e4)
//   0x1e7796: bl   gmOverCheck       (0x1e6b88)
//   0x1e779a: bl   KankoMan          (0x1df120)
//   0x1e779e/0x1e77a4: tail judgeGameManner(0)  (0x1c69ac, r0 = 0)
//
// The port keeps no state of its own, so its observable behaviour IS the call
// sequence: the unified event log below (one entry per seam entry, in the
// exact order taken, the judge entry recording its argument) is compared
// against the expected nine-entry sequence. The phases:
//
//   1. all nine seams bound — the full ordered sequence fires, the
//      judgeGameManner entry carries the argument 0 (NOT -1, the reset
//      path from initMapStationStop — the tail call loads r0 = 0 at
//      0x1e779e).
//   2. every seam UNBOUND (negative control) — the call completes with zero
//      events and no crash (the null-guarded skips).
//   3. a single seam unbound mid-sequence (controlGameSe) — the other eight
//      fire in order, the missing one leaves no event, and the tail still
//      carries 0.
//
// Also locked: the exact callable signature void impl_commonMapFunc() and the
// judge seam's exact void(int) shape (the pointer assignments below fail to
// compile on any drift).
#include <cstdint>
#include <cstdio>

#include "graphics/common_map_func.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);               \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

// ── The unified event log -----------------------------------------------------
enum {
    EV_TR_EV = 1,   // trEvCheckEventI
    EV_CONTROL,     // controlEventFunc
    EV_TIME,        // TimeCtl
    EV_GAMESE,      // controlGameSe
    EV_TAIKOU,      // TaikouControl
    EV_ANNOUNCE,    // PlayAnnounce
    EV_GMOVER,      // gmOverCheck
    EV_KANKO,       // KankoMan
    EV_JUDGE        // judgeGameManner (arg recorded)
};
struct Event {
    int kind;
    int arg;  // only meaningful for EV_JUDGE
};
static Event g_ev[16];
static int g_evN = 0;
static void logEv(int kind, int arg = 0) {
    g_ev[g_evN] = {kind, arg};
    ++g_evN;
}

static bool eventsMatch(const Event* exp, int n) {
    if (g_evN != n) return false;
    for (int i = 0; i < n; ++i) {
        if (g_ev[i].kind != exp[i].kind || g_ev[i].arg != exp[i].arg)
            return false;
    }
    return true;
}

static void dumpLog(const char* phase) {
    std::printf("  %s log (%d):", phase, g_evN);
    for (int i = 0; i < g_evN && i < 16; ++i)
        std::printf(" %d", g_ev[i].kind);
    if (g_evN >= 16) std::printf(" …");
    std::printf("\n");
}

// ── Recording fixtures (one per seam) ------------------------------------------
static void f_trEv() { logEv(EV_TR_EV); }
static void f_control() { logEv(EV_CONTROL); }
static void f_time() { logEv(EV_TIME); }
static void f_gameSe() { logEv(EV_GAMESE); }
static void f_taikou() { logEv(EV_TAIKOU); }
static void f_announce() { logEv(EV_ANNOUNCE); }
static void f_gmOver() { logEv(EV_GMOVER); }
static void f_kanko() { logEv(EV_KANKO); }
static void f_judge(int arg) { logEv(EV_JUDGE, arg); }

namespace cmf = commonmapfunc_detail;

static void bindAll() {
    cmf::bindTrEvCheckEventI(f_trEv);
    cmf::bindControlEventFunc(f_control);
    cmf::bindTimeCtl(f_time);
    cmf::bindControlGameSe(f_gameSe);
    cmf::bindTaikouControl(f_taikou);
    cmf::bindPlayAnnounce(f_announce);
    cmf::bindGmOverCheck(f_gmOver);
    cmf::bindKankoMan(f_kanko);
    cmf::bindJudgeGameManner(f_judge);
}

static void unbindAll() {
    cmf::s_trEvCheckEventI = nullptr;
    cmf::s_controlEventFunc = nullptr;
    cmf::s_TimeCtl = nullptr;
    cmf::s_controlGameSe = nullptr;
    cmf::s_TaikouControl = nullptr;
    cmf::s_PlayAnnounce = nullptr;
    cmf::s_gmOverCheck = nullptr;
    cmf::s_KankoMan = nullptr;
    cmf::s_judgeGameManner = nullptr;
}

static void reset() {
    g_evN = 0;
}

int main() {
    // Compile-time signature locks (drift = compile error):
    void (*fp0)() = impl_commonMapFunc;
    (void)fp0;
    commonmapfunc_detail::JudgeGameMannerFn jp = commonmapfunc_detail::s_judgeGameManner;
    (void)jp;

    const Event full[] = {
        {EV_TR_EV, 0},    {EV_CONTROL, 0}, {EV_TIME, 0},
        {EV_GAMESE, 0},   {EV_TAIKOU, 0},  {EV_ANNOUNCE, 0},
        {EV_GMOVER, 0},   {EV_KANKO, 0},   {EV_JUDGE, 0},  // tail, r0 = 0
    };

    // ── Phase 1: all nine bound — the full ordered sequence ──────────────
    reset();
    bindAll();
    impl_commonMapFunc();
    CHECK(eventsMatch(full, 9), "phase1 full ordered sequence");
    if (!eventsMatch(full, 9)) dumpLog("phase1");
    // The judge argument is exactly 0 (the decompiler dropped it; the
    // disasm's `movs r0, #0x0` at 0x1e779e fixes it).
    CHECK(g_ev[8].arg == 0, "phase1 judgeGameManner arg == 0");
    if (g_evN >= 9 && g_ev[8].arg != 0)
        std::printf("  judge arg: got %d want 0\n", g_ev[8].arg);

    // ── Phase 2: every seam UNBOUND (negative control) ───────────────────
    reset();
    unbindAll();
    impl_commonMapFunc();  // must complete with no crash
    CHECK(g_evN == 0, "phase2 all unbound -> zero events");
    if (g_evN != 0) dumpLog("phase2");

    // ── Phase 3: controlGameSe unbound mid-sequence ──────────────────────
    reset();
    bindAll();
    cmf::s_controlGameSe = nullptr;  // skip the fourth call
    impl_commonMapFunc();
    const Event minusSe[] = {
        {EV_TR_EV, 0}, {EV_CONTROL, 0}, {EV_TIME, 0},
        {EV_TAIKOU, 0}, {EV_ANNOUNCE, 0}, {EV_GMOVER, 0},
        {EV_KANKO, 0}, {EV_JUDGE, 0},
    };
    CHECK(eventsMatch(minusSe, 8), "phase3 eight events in order, Se skipped");
    if (!eventsMatch(minusSe, 8)) dumpLog("phase3");
    if (g_evN >= 8) CHECK(g_ev[7].arg == 0, "phase3 judgeGameManner arg == 0");

    std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILURES\n", failures);
    return failures;
}
