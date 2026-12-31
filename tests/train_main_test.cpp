// Locks the trainMain (0x213a51) port against the disassembly.
//
// trainMain (91 instructions, 0x213a50-0x213b63 + a 4-byte float pool at
// 0x213b64) is the top-level proc dispatcher: 22 init calls in a fixed
// order (the _SystemTime = 1 store interleaves BETWEEN initEntry1 and
// crInitDebugFont — the disasm order), the first proc request (DAT_006f040c
// = 3), then the infinite procman loop:
//   do { ttDelayTask(1); } while (DAT == 0);          (skipped first pass)
//   if (procman != 0) { ttStopTask(99,0); table[p].cleanup(); dat = DAT; }
//   if (dat != 0) { t = table[dat].task; if (t)
//       ttStartTask(99, t, 0, table[dat].procfunc, 0x41); dat = DAT; }
//   DAT = 0; DAT_006f0414 = dat; DAT_006f0410 = procman; procman = dat;
//
// The exact operation sequence locked here (per phase below):
//   Phase 1: the 22-call init order + every argument + the _SystemTime
//            interleave + the nextProc = 3 stamp.
//   Phase 2: first pass (first=true): NO ttDelayTask, one
//            ttStartTask(99, task3, 0, pf3, 0x41), the 4-word store swap.
//   Phase 3: wait (2 ticks, the fixture schedules proc 4 on the 2nd tick),
//            stop+cleanup of proc 3, start of proc 4.
//   Phase 4: stop+cleanup of proc 2 with proc 5 scheduled (id generality).
//   Phase 5: a cleanup that cancels its successor (nextProc = 0 inside
//            cleanup): stop+cleanup, NO start, procman -> 0.
//   Phase 6: null task record: no start, the stores still run.
//   Phase 7: unbound-seam negative controls (ttDelayTask / ttStartTask /
//            the state slot itself) + the out-of-range id hardening.
#include <cstdint>
#include <cstdio>

#include "graphics/train_main.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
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
    OP_INITBGM = 1,   // InitBgmRpc()
    OP_SEMAN,         // SeManInit()
    OP_CDINIT,        // CdInitFileSystem()
    OP_PCMMONO,       // PcmModeMono()
    OP_DELAYFREE,     // initDelayFree(a)
    OP_WININIT,       // WinInitSystem(a)
    OP_PCMVOL,        // PcmSetVol(a,b)
    OP_WINDISP,       // WinInitDispMode(a,b,c,d)
    OP_CLIP,          // SetWinClipXY(f,f) — the bits are in a/b
    OP_CLEARMB,       // ClearModelBuffer()
    OP_WGP,           // initWgpManager(a)
    OP_PDBC,          // initPdbCtl()
    OP_OBJALL,        // initObjectAll(a)
    OP_LIGHT,         // initLight()
    OP_2D,            // CRinit2DMan(a,b)
    OP_TXM,           // initTxmTrans(a)
    OP_ENTRY1,        // initEntry1(a)
    OP_DBGFONT,       // crInitDebugFont()
    OP_KANJI,         // initKanji(a)
    OP_COMTEX,        // readCommonTexture()
    OP_INITSE,        // initSe()
    OP_BOOT,          // bootInitialize()
    OP_DELAY,         // ttDelayTask(a)
    OP_START,         // ttStartTask(a,p1,b,p2,e)
    OP_STOP,          // ttStopTask(a,b)
    OP_CLEANUP,       // table[procman].cleanupFn() — a = the procman id
};

struct Op {
    int kind = 0;
    int a = 0, b = 0, c = 0, d = 0, e = 0;
    const void* p = nullptr;
    const void* q = nullptr;
    int sysTimeAtCall = -12345;  // the state word observed at call time
};

static Op g_ops[128];
static int g_opsN = 0;
static void resetOps() { g_opsN = 0; }
static void logOp(const Op& o) {
    if (g_opsN < 128) g_ops[g_opsN] = o;
    ++g_opsN;
}

// ── Fixtures ─────────────────────────────────────────────────────────────────
static gfx::TrainMainProcState g_state;
static gfx::TrainMainProcRec g_table[8];

static void resetWorld() {
    g_state = {};
    for (auto& r : g_table) r = {};
    // Records 1..4, 5, 6 get task + cleanup + procfunc sentinels.
    for (int id = 1; id <= 6; ++id) {
        g_table[id].taskFunc = reinterpret_cast<void*>(0x1000 + id);
        g_table[id].procfunc = reinterpret_cast<void*>(0x2000 + id);
        g_table[id].cleanupFn = nullptr;
    }
    g_table[7].taskFunc = nullptr;  // the null-task record
}

// The ttDelayTask fixture: the delay tick; `g_delayAction` may schedule.
static int g_delayTicks = 0;
static void (*g_delayAction)(int) = nullptr;  // called with the tick #
static void fx_delayTask(int a) {
    ++g_delayTicks;
    Op o;
    o.kind = OP_DELAY;
    o.a = a;
    o.sysTimeAtCall = g_state.systemTime;
    logOp(o);
    if (g_delayAction) g_delayAction(g_delayTicks);
}
static void fx_cleanup3() {
    Op o;
    o.kind = OP_CLEANUP;
    o.a = 3;
    logOp(o);
}
static void fx_cleanup2() {
    Op o;
    o.kind = OP_CLEANUP;
    o.a = 2;
    logOp(o);
}
// cleanup1: cancels its successor (writes DAT_006f040c = 0, as a proc
// cleanup can in the original).
static void fx_cleanup1() {
    Op o;
    o.kind = OP_CLEANUP;
    o.a = 1;
    logOp(o);
    g_state.nextProc = 0;
}

static void bindAll() {
    using namespace train_main_detail;
    tmSeams = {};
    tmSeams.initBgmRpc = [](void) {
        Op o;
        o.kind = OP_INITBGM;
        o.sysTimeAtCall = g_state.systemTime;
        logOp(o);
    };
    tmSeams.seManInit = [](void) {
        Op o;
        o.kind = OP_SEMAN;
        logOp(o);
    };
    tmSeams.cdInitFileSystem = [](void) {
        Op o;
        o.kind = OP_CDINIT;
        logOp(o);
    };
    tmSeams.pcmModeMono = [](void) {
        Op o;
        o.kind = OP_PCMMONO;
        logOp(o);
    };
    tmSeams.initDelayFree = [](int a) {
        Op o;
        o.kind = OP_DELAYFREE;
        o.a = a;
        logOp(o);
    };
    tmSeams.winInitSystem = [](int a) {
        Op o;
        o.kind = OP_WININIT;
        o.a = a;
        logOp(o);
    };
    tmSeams.pcmSetVol = [](int a, int b) {
        Op o;
        o.kind = OP_PCMVOL;
        o.a = a;
        o.b = b;
        logOp(o);
    };
    tmSeams.winInitDispMode = [](int a, int b, int c, int d) {
        Op o;
        o.kind = OP_WINDISP;
        o.a = a;
        o.b = b;
        o.c = c;
        o.d = d;
        logOp(o);
    };
    tmSeams.setWinClipXY = [](float x, float y) {
        Op o;
        o.kind = OP_CLIP;
        std::memcpy(&o.a, &x, 4);
        std::memcpy(&o.b, &y, 4);
        logOp(o);
    };
    tmSeams.clearModelBuffer = [](void) {
        Op o;
        o.kind = OP_CLEARMB;
        logOp(o);
    };
    tmSeams.initWgpManager = [](int a) {
        Op o;
        o.kind = OP_WGP;
        o.a = a;
        logOp(o);
    };
    tmSeams.initPdbCtl = [](void) {
        Op o;
        o.kind = OP_PDBC;
        logOp(o);
    };
    tmSeams.initObjectAll = [](int a) {
        Op o;
        o.kind = OP_OBJALL;
        o.a = a;
        logOp(o);
    };
    tmSeams.initLight = [](void) {
        Op o;
        o.kind = OP_LIGHT;
        logOp(o);
    };
    tmSeams.crInit2DMan = [](int a, int b) {
        Op o;
        o.kind = OP_2D;
        o.a = a;
        o.b = b;
        logOp(o);
    };
    tmSeams.initTxmTrans = [](int a) {
        Op o;
        o.kind = OP_TXM;
        o.a = a;
        logOp(o);
    };
    tmSeams.initEntry1 = [](int a) {
        Op o;
        o.kind = OP_ENTRY1;
        o.a = a;
        o.sysTimeAtCall = g_state.systemTime;
        logOp(o);
    };
    tmSeams.crInitDebugFont = [](void) {
        Op o;
        o.kind = OP_DBGFONT;
        o.sysTimeAtCall = g_state.systemTime;
        logOp(o);
    };
    tmSeams.initKanji = [](int a) {
        Op o;
        o.kind = OP_KANJI;
        o.a = a;
        logOp(o);
    };
    tmSeams.readCommonTexture = [](void) {
        Op o;
        o.kind = OP_COMTEX;
        logOp(o);
    };
    tmSeams.initSe = [](void) {
        Op o;
        o.kind = OP_INITSE;
        logOp(o);
    };
    tmSeams.bootInitialize = [](void) {
        Op o;
        o.kind = OP_BOOT;
        logOp(o);
    };
    tmSeams.ttDelayTask = fx_delayTask;
    tmSeams.ttStartTask = [](int a, const void* t, int b, const void* pf, int e) {
        Op o;
        o.kind = OP_START;
        o.a = a;
        o.p = t;
        o.b = b;
        o.q = pf;
        o.e = e;
        logOp(o);
    };
    tmSeams.ttStopTask = [](int a, int b) {
        Op o;
        o.kind = OP_STOP;
        o.a = a;
        o.b = b;
        logOp(o);
    };
    tmProcState = &g_state;
    tmProcTable = g_table;
    tmProcTableCount = 8;
    g_table[1].cleanupFn = reinterpret_cast<void*>(
        reinterpret_cast<uintptr_t>(&fx_cleanup1));
    g_table[2].cleanupFn = reinterpret_cast<void*>(
        reinterpret_cast<uintptr_t>(&fx_cleanup2));
    g_table[3].cleanupFn = reinterpret_cast<void*>(
        reinterpret_cast<uintptr_t>(&fx_cleanup3));
    g_delayTicks = 0;
    g_delayAction = nullptr;
    resetOps();
}

static int countKind(int kind) {
    int n = 0;
    for (int i = 0; i < g_opsN; ++i)
        if (g_ops[i].kind == kind) ++n;
    return n;
}
static int firstIndex(int kind) {
    for (int i = 0; i < g_opsN; ++i)
        if (g_ops[i].kind == kind) return i;
    return -1;
}

int main() {
    // ── Phase 1: the init (22 calls, exact order + arguments) ──────────────
    {
        resetWorld();
        bindAll();
        trainMainInit();

        CHECK(g_opsN == 22, "init logs exactly 22 ops");
        const int expect[] = {
            OP_INITBGM,   OP_SEMAN,     OP_CDINIT,    OP_PCMMONO,
            OP_DELAYFREE, OP_WININIT,   OP_PCMVOL,    OP_WINDISP,
            OP_CLIP,      OP_CLEARMB,   OP_WGP,       OP_PDBC,
            OP_OBJALL,    OP_LIGHT,     OP_2D,        OP_TXM,
            OP_ENTRY1,    OP_DBGFONT,   OP_KANJI,     OP_COMTEX,
            OP_INITSE,    OP_BOOT,
        };
        for (int i = 0; i < 22; ++i)
            CHECK(g_ops[i].kind == expect[i], "init call order");
        // The arguments (0x213a6e..0x213afe):
        CHECK(g_ops[4].a == 0x20, "initDelayFree(0x20)");
        CHECK(g_ops[5].a == 0x46500, "WinInitSystem(0x46500)");
        CHECK(g_ops[6].a == 0x3fff && g_ops[6].b == 0x3fff,
              "PcmSetVol(0x3fff,0x3fff)");
        CHECK(g_ops[7].a == 0x258 && g_ops[7].b == 0xd2 &&
                g_ops[7].c == 1 && g_ops[7].d == 0x3a,
              "WinInitDispMode(0x258,0xd2,1,0x3a)");
        // The pool float 0x44800000 = 1024.0f in BOTH s-registers.
        CHECK(g_ops[8].a == 0x44800000 && g_ops[8].b == 0x44800000,
              "SetWinClipXY(1024.0f,1024.0f)");
        CHECK(g_ops[10].a == 0xc, "initWgpManager(0xc)");
        CHECK(g_ops[12].a == 0x3e8, "initObjectAll(0x3e8)");
        CHECK(g_ops[14].a == 0x1c2 && g_ops[14].b == 0x15e,
              "CRinit2DMan(0x1c2,0x15e)");
        CHECK(g_ops[15].a == 0x10, "initTxmTrans(0x10)");
        CHECK(g_ops[16].a == 0x1f4, "initEntry1(0x1f4)");
        CHECK(g_ops[18].a == 0x200, "initKanji(0x200)");
        // The _SystemTime interleave (0x213ae6-ae8): 0 at initEntry1, 1 at
        // crInitDebugFont (the store is BETWEEN them).
        CHECK(g_ops[16].sysTimeAtCall == 0, "systemTime still 0 at initEntry1");
        CHECK(g_ops[17].sysTimeAtCall == 1,
              "systemTime 1 at crInitDebugFont (disasm interleave)");
        // The stamp stores (0x213ae8/0x213b06).
        CHECK(g_state.systemTime == 1, "_SystemTime = 1");
        CHECK(g_state.nextProc == 3, "DAT_006f040c = 3");
        CHECK(g_state.procman == 0 && g_state.prevProc == 0 &&
                g_state.lastNext == 0,
              "init touches only the two stamp words");
    }

    // ── Phase 2: first pass (first=true: NO delay-wait) ─────────────────────
    {
        resetWorld();
        bindAll();
        g_state.nextProc = 3;  // the init stamp
        trainMainStep(true);
        CHECK(g_opsN == 1, "first pass: exactly one op");
        CHECK(g_ops[0].kind == OP_START, "first pass: the start");
        CHECK(g_ops[0].a == 99, "ttStartTask id = 99 (0x63)");
        CHECK(g_ops[0].p == g_table[3].taskFunc, "ttStartTask task = rec3+4");
        CHECK(g_ops[0].b == 0, "ttStartTask arg3 = 0");
        CHECK(g_ops[0].q == g_table[3].procfunc, "ttStartTask arg4 = rec3+0");
        CHECK(g_ops[0].e == 0x41, "ttStartTask arg5 = 0x41 (the stack word)");
        CHECK(countKind(OP_DELAY) == 0, "first pass: no ttDelayTask");
        CHECK(g_state.nextProc == 0, "DAT_006f040c = 0 after the pass");
        CHECK(g_state.lastNext == 3, "DAT_006f0414 = 3");
        CHECK(g_state.prevProc == 0, "DAT_006f0410 = the outgoing procman 0");
        CHECK(g_state.procman == 3, "procman = 3");
    }

    // ── Phase 3: wait 2 ticks, stop+cleanup 3, start 4 ──────────────────────
    {
        resetWorld();
        bindAll();
        g_state.procman = 3;
        g_state.nextProc = 0;
        g_delayAction = [](int tick) {
            if (tick == 2) g_state.nextProc = 4;  // setNextProc from a task
        };
        trainMainStep(false);
        CHECK(g_opsN == 5, "phase3: 5 ops");
        CHECK(g_ops[0].kind == OP_DELAY && g_ops[0].a == 1, "tick 1");
        CHECK(g_ops[1].kind == OP_DELAY && g_ops[1].a == 1, "tick 2");
        CHECK(g_ops[2].kind == OP_STOP && g_ops[2].a == 99 &&
                g_ops[2].b == 0,
              "ttStopTask(99, 0)");
        CHECK(g_ops[3].kind == OP_CLEANUP && g_ops[3].a == 3,
              "cleanup(3) via blx");
        CHECK(g_ops[4].kind == OP_START, "the start of proc 4");
        CHECK(g_ops[4].p == g_table[4].taskFunc, "task4");
        CHECK(g_ops[4].q == g_table[4].procfunc, "procfunc4");
        CHECK(g_state.nextProc == 0, "DAT = 0");
        CHECK(g_state.lastNext == 4, "DAT_006f0414 = 4");
        CHECK(g_state.prevProc == 3, "DAT_006f0410 = 3");
        CHECK(g_state.procman == 4, "procman = 4");
    }

    // ── Phase 4: id generality (stop 2, start 5) ────────────────────────────
    {
        resetWorld();
        bindAll();
        g_state.procman = 2;
        g_delayAction = [](int tick) {
            if (tick == 1) g_state.nextProc = 5;
        };
        trainMainStep(false);
        CHECK(g_opsN == 4, "phase4: 4 ops");
        CHECK(g_ops[0].kind == OP_DELAY, "tick 1");
        CHECK(g_ops[1].kind == OP_STOP, "stop");
        CHECK(g_ops[2].kind == OP_CLEANUP && g_ops[2].a == 2, "cleanup(2)");
        CHECK(g_ops[3].kind == OP_START &&
                g_ops[3].p == g_table[5].taskFunc &&
                g_ops[3].q == g_table[5].procfunc,
              "start of proc 5");
        CHECK(g_state.prevProc == 2 && g_state.procman == 5 &&
                g_state.lastNext == 5,
              "the store swap for proc 5");
    }

    // ── Phase 5: a cleanup cancels its successor ────────────────────────────
    {
        resetWorld();
        bindAll();
        g_state.procman = 1;
        g_delayAction = [](int tick) {
            if (tick == 1) g_state.nextProc = 6;
        };
        trainMainStep(false);
        // cleanup1 (fx_cleanup1) writes nextProc = 0 -> the 0x213b5c RE-READ
        // sees 0 -> NO start (the 0x213b60 beq path).
        CHECK(g_opsN == 3, "phase5: 3 ops (no start)");
        CHECK(g_ops[0].kind == OP_DELAY, "tick 1");
        CHECK(g_ops[1].kind == OP_STOP, "stop");
        CHECK(g_ops[2].kind == OP_CLEANUP && g_ops[2].a == 1, "cleanup(1)");
        CHECK(countKind(OP_START) == 0, "no start after the cancelled DAT");
        CHECK(g_state.nextProc == 0, "DAT = 0");
        CHECK(g_state.lastNext == 0, "DAT_006f0414 = 0 (the re-read)");
        CHECK(g_state.prevProc == 1, "DAT_006f0410 = 1");
        CHECK(g_state.procman == 0, "procman = 0");
    }

    // ── Phase 6: null task record (0x213b24 cbz path) ───────────────────────
    {
        resetWorld();
        bindAll();
        g_state.nextProc = 7;  // record 7 has taskFunc = null
        trainMainStep(true);
        CHECK(g_opsN == 0, "null task: no calls at all");
        CHECK(g_state.nextProc == 0, "DAT = 0 (the stores still run)");
        CHECK(g_state.lastNext == 7, "DAT_006f0414 = 7");
        CHECK(g_state.prevProc == 0, "DAT_006f0410 = 0");
        CHECK(g_state.procman == 7, "procman = 7");
    }

    // ── Phase 7: unbound-seam negative controls ─────────────────────────────
    {
        resetWorld();
        bindAll();
        // (a) unbound ttDelayTask + nothing scheduled: the step ends at the
        // wait (the original would spin forever); NO stores, NO calls.
        train_main_detail::tmSeams.ttDelayTask = nullptr;
        g_state.procman = 0;
        g_state.nextProc = 0;
        g_state.lastNext = 0xdead;
        resetOps();
        trainMainStep(false);
        CHECK(g_opsN == 0, "unbound delay: no ops");
        CHECK(g_state.lastNext == 0xdead, "unbound delay: no stores");
        CHECK(g_state.procman == 0, "unbound delay: procman untouched");

        // (b) unbound ttStartTask: the stores still run (the original's
        // bl is skipped only by the unbound-seam convention).
        train_main_detail::tmSeams.ttDelayTask = fx_delayTask;
        train_main_detail::tmSeams.ttStartTask = nullptr;
        g_state = {};
        g_state.nextProc = 3;
        resetOps();
        trainMainStep(true);
        CHECK(g_opsN == 0, "unbound start: no ops");
        CHECK(g_state.nextProc == 0, "unbound start: DAT = 0");
        CHECK(g_state.lastNext == 3, "unbound start: DAT_006f0414 = 3");
        CHECK(g_state.procman == 3, "unbound start: procman = 3");

        // (c) the out-of-range id hardening (the original indexes the table
        // freely; the port returns a null record for id >= count): no start,
        // the stores still run.
        train_main_detail::tmSeams.ttStartTask = [](int, const void*, int, const void*, int) {
            Op o;
            o.kind = OP_START;
            logOp(o);
        };
        g_state = {};
        g_state.nextProc = 999;
        resetOps();
        trainMainStep(true);
        CHECK(g_opsN == 0, "out-of-range id: no start (null record)");
        CHECK(g_state.lastNext == 999 && g_state.procman == 999,
              "out-of-range id: the stores still run");

        // (d) the unbound state slot: the init calls still fire, the stamp
        // stores skip, the step is a no-op (no fault).
        bindAll();
        train_main_detail::tmProcState = nullptr;
        resetOps();
        trainMainInit();
        CHECK(g_opsN == 22, "unbound state: the 22 init calls still fire");
        trainMainStep(true);
        CHECK(g_opsN == 22, "unbound state: the step is a no-op");
    }

    if (failures == 0) std::printf("train_main_test: all checks passed\n");
    return failures;
}
