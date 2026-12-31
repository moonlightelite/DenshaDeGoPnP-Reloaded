// src/graphics/train_main.h — the byte-exact port of trainMain (0x213a51),
// the top-level DGF process dispatcher (task 99): it initialises the legacy
// sound / file / window / model / light / 2D / kanji / common-texture / SE
// systems in a fixed order, stamps _SystemTime = 1 and the first proc
// request (DAT_006f040c = 3 = MenuTask/MenuEnd), then dispatches procs in
// the classic procman switch loop — wait on the setNextProc slot, and for
// each requested proc: if a proc is currently running (procman != 0) call
// ttStopTask(99, 0) + the record's cleanup function (blx), then, if the
// requested proc has a task function, ttStartTask(99, task, 0, procfunc,
// 0x41); finally swap the state words (DAT_006f0410 = old procman,
// DAT_006f040c = 0, procman = the requested id, DAT_006f0414 = the
// requested id). The loop is INFINITE (the original never returns); the
// menu_task.h convention applies: the port exposes a per-iteration step
// (trainMainStep) and the full impl (impl_trainMain) drives it forever.
//
// Source of truth: Ghidra program `dgf` — trainMain @ 0x213a51 (Thumb; the
// disassembly lists the entry at 0x213a50, 91 instructions, code to
// 0x213b63 plus a 4-byte literal pool at 0x213b64). Raw disassembly (GROUND
// TRUTH) verified instruction-by-instruction:
//
//   00213a50: push {r4,r5,r6,r7,r8,lr}
//   00213a54: sub sp, #0x8
//   00213a56: bl 0x001a91e8      │ InitBgmRpc()
//   00213a5a: movw r4, #0x408    ┐
//   00213a5e: movw r5, #0x67f4   │
//   00213a62: bl 0x0020b318      │ SeManInit()
//   00213a66: bl 0x001ac57c      │ CdInitFileSystem()
//   00213a6a: bl 0x001a91d4      │ PcmModeMono()
//   00213a6e: movs r0, #0x20
//   00213a70: movt r4, #0x6f     │ r4 = 0x6f0408 (the proc state struct)
//   00213a74: bl 0x001b1e10      │ initDelayFree(0x20)
//   00213a78: mov.w r0, #0x6500
//   00213a7c: mov r8, r4         │ r8 = 0x6f0408 (state alias for the loop)
//   00213a7e: movt r0, #0x4      │ r0 = 0x46500
//   00213a82: movt r5, #0x61     │ r5 = 0x6167f4 (the procfunc table base)
//   00213a86: bl 0x0019596c      │ WinInitSystem(0x46500)
//   00213a8a: movw r0, #0x3fff
//   00213a8e: movs r6, #0x0      │ r6 = 0
//   00213a90: mov r1, r0         │ r1 = 0x3fff
//   00213a92: movs r7, #0x41     │ r7 = 0x41 (the ttStartTask 5th arg)
//   00213a94: bl 0x001a915c      │ PcmSetVol(0x3fff, 0x3fff)
//   00213a98: movs r2, #0x1
//   00213a9a: movs r3, #0x3a
//   00213a9c: movs r1, #0xd2
//   00213a9e: mov.w r0, #0x258
//   00213aa2: bl 0x00196988      │ WinInitDispMode(0x258, 0xd2, 1, 0x3a)
//   00213aa6: vldr.32 s0, [pc,#0xbc]  │ s0 = *(0x213b64) = 0x44800000 = 1024.0f
//   00213aaa: vmov.f32 s1, s0
//   00213aae: bl 0x00196e24      │ SetWinClipXY(1024.0f, 1024.0f)
//   00213ab2: bl 0x001950f0      │ ClearModelBuffer()
//   00213ab6: movs r0, #0xc
//   00213ab8: bl 0x00224440      │ initWgpManager(0xc)
//   00213abc: bl 0x00204d6c      │ initPdbCtl()
//   00213ac0: mov.w r0, #0x3e8
//   00213ac4: bl 0x00200b2c      │ initObjectAll(0x3e8)
//   00213ac8: bl 0x001e2e9c      │ initLight()
//   00213acc: mov.w r1, #0x15e
//   00213ad0: mov.w r0, #0x1c2
//   00213ad4: bl 0x001af2cc      │ CRinit2DMan(0x1c2, 0x15e)
//   00213ad8: movs r0, #0x10
//   00213ada: bl 0x002141f0      │ initTxmTrans(0x10)
//   00213ade: mov.w r0, #0x1f4
//   00213ae2: bl 0x001abebc      │ initEntry1(0x1f4)
//   00213ae6: movs r3, #0x1
//   00213ae8: str r3, [r4,#0x10] │ _SystemTime = 1   (0x6f0418)
//   00213aea: bl 0x001abaa0      │ crInitDebugFont()
//   00213aee: mov.w r0, #0x200
//   00213af2: bl 0x001e1cd0      │ initKanji(0x200)
//   00213af6: bl 0x001aba00      │ readCommonTexture()
//   00213afa: bl 0x0020cf54      │ initSe()
//   00213afe: bl 0x001c3e70      │ bootInitialize()
//   00213b02: movs r2, #0x3
//   00213b04: mov r3, r2         │ r3 = 3
//   00213b06: str r2, [r4,#0x4]  │ DAT_006f040c = 3 (the first proc request)
//   00213b08: cbnz r3, 0x213b16  │ ALWAYS taken (r3 = 3): the first pass
//                                │  skips the delay-wait entirely
//   ── delay-wait (reached only from later iterations) ─────────────────────
//   00213b0a: movs r0, #0x1
//   00213b0c: bl 0x00198e1c      │ ttDelayTask(1)
//   00213b10: ldr r3, [r4,#0x4]  │ r3 = DAT_006f040c (RE-READ each spin)
//   00213b12: cmp r3, #0x0
//   00213b14: beq 0x213b0a       │ still 0 -> spin (INFINITE in the original)
//   ── dispatch pass ───────────────────────────────────────────────────────
//   00213b16: ldr r2, [r4,#0x0]  │ r2 = procman (0x6f0408)
//   00213b18: cbnz r2, 0x213b42  │ procman != 0 -> stop+cleanup path
//   ── procman == 0 (no proc running): task-launch path ───────────────────
//   00213b1a: add.w r2, r3, r3, lsl #0x1   │ r2 = DAT*3 (record index)
//   00213b1e: add.w r1, r5, r2, lsl #0x2   │ r1 = 0x6167f4 + DAT*12 + 4
//   00213b22: ldr r1, [r1,#0x4]  │ r1 = table[DAT].taskFunc (0x6167f8 + DAT*12)
//   00213b24: cbz r1, 0x213b36   │ null task -> straight to the stores
//   00213b26: ldr.w r3, [r5,r2,lsl #0x2]   │ r3 = table[DAT].procfunc (+0)
//   00213b2a: movs r0, #0x63     │ 99 (the task id)
//   00213b2c: str r7, [sp,#0x0]  │ 5th arg = 0x41 (stack, AAPCS)
//   00213b2e: movs r2, #0x0
//   00213b30: bl 0x00198d88      │ ttStartTask(99, task, 0, procfunc, 0x41)
//   00213b34: ldr r3, [r4,#0x4]  │ r3 = DAT RE-READ (the stores use this)
//   ── procman != 0: stop + cleanup path ──────────────────────────────────
//   00213b42: movs r0, #0x63
//   00213b44: movs r1, #0x0
//   00213b46: bl 0x00198dd0      │ ttStopTask(99, 0)
//   00213b4a: ldr.w r3, [r8,#0x0]│ r3 = procman RE-READ via r8 (0x6f0408)
//   00213b4e: add.w r3, r3, r3, lsl #0x1   │ r3 = procman*3
//   00213b52: add.w r3, r5, r3, lsl #0x2   │ r3 = 0x6167f4 + procman*12
//   00213b56: ldr r3, [r3,#0x8]  │ r3 = table[procman].cleanupFn (+8)
//   00213b58: cbz r3, 0x213b5c
//   00213b5a: blx r3             │ cleanupFn() (NO arguments)
//   00213b5c: ldr r3, [r4,#0x4]  │ r3 = DAT RE-READ (a cleanup may have
//                                │  written DAT_006f040c)
//   00213b5e: cmp r3, #0x0
//   00213b60: beq 0x213b36       │ DAT == 0 -> straight to the stores
//   00213b62: b 0x213b1a         │ else fall into the task-launch path
//   ── the stores (all paths) ─────────────────────────────────────────────
//   00213b36: ldr r2, [r4,#0x0]  │ r2 = procman RE-READ (the outgoing one)
//   00213b38: str r6, [r4,#0x4]  │ DAT_006f040c = 0
//   00213b3a: str r3, [r4,#0xc]  │ DAT_006f0414 = DAT
//   00213b3c: str r2, [r4,#0x8]  │ DAT_006f0410 = procman (outgoing)
//   00213b3e: str r3, [r4,#0x0]  │ procman = DAT (the new one)
//   00213b40: b 0x213b0a         │ -> delay-wait (INFINITE loop)
//   00213b64: .word 0x44800000   │ literal pool: 1024.0f (the SetWinClipXY)
//
// The 0x213b08 cbnz is dead code the compiler left in (r3 = 3): the first
// pass goes straight to the dispatch (no ttDelayTask before the first
// proc — the port's `first` flag locks that).
//
// ── Process-global layout (32-bit ARM, verified) ───────────────────────────
//   proc state struct @ 0x6f0408 (5 words, offsets from base):
//   0x6f0408 +0x00  procman      s32  — the running proc id (0 = idle)
//   0x6f040c +0x04  nextProc     s32  — setNextProc's target slot; wait on
//                                       0, stored 0 after each dispatch
//   0x6f0410 +0x08  prevProc     s32  — stored = the outgoing procman
//   0x6f0414 +0x0c  lastNext     s32  — stored = the dispatched nextProc
//   0x6f0418 +0x10  _SystemTime  s32  — stored 1 (between initEntry1 and
//                                       crInitDebugFont — disasm order)
//   procfunc table @ 0x6167f4: 12-byte records:
//   +0x0  procfunc   ptr — ttStartTask arg 4
//   +0x4  taskFunc   ptr — ttStartTask arg 2 (null = no task)
//   +0x8  cleanupFn  ptr — blx'd (no args) when a running proc is replaced
//
// ── Porting conventions (matching auto_run_init.h / menu_task.h) ───────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (the exact
//    call sequence with exact arguments + the exact store sequence).
//  * The 25 callees are SEAMS: the tmSeams struct (one process-wide
//    instance). Unbound seams are skipped (the original always calls; the
//    bindings are the port's wiring).
//  * The state struct + the procfunc table are SEAMS: bindable slot
//    pointers (tmProcState / tmProcTable). An unbound state/table is a
//    no-op step (the original would fault; hardening, documented per site).
//  * The infinite loop: the original NEVER returns. menu_task.h's
//    convention: trainMainStep() runs ONE outer iteration (the
//    delay-wait + one dispatch pass); impl_trainMain() runs init + the
//    unbounded step loop exactly like the original. The first iteration
//    passes first=true (the cbnz r3 skip — no delay-wait).
//
// ── UNBOUND in the host (not live setup) ───────────────────────────────────
//  The stub dgf::trainMain() in native_ports.h:7024 is replaced by a
//  forwarder to impl_trainMain at integration; the seams are bound there.
//  Until then the byte-exact test (tests/train_main_test.cpp) is the only
//  consumer; it supplies recording fixtures for every seam.
#pragma once

#include <cstdint>

namespace dgf {

// ── The state + table (the 0x6f0408 struct, the 0x6167f4 records) ──────────
namespace gfx {

struct TrainMainProcState {
    int32_t procman = 0;      // 0x6f0408 +0x00
    int32_t nextProc = 0;     // 0x6f040c +0x04 (setNextProc target)
    int32_t prevProc = 0;     // 0x6f0410 +0x08
    int32_t lastNext = 0;     // 0x6f0414 +0x0c
    int32_t systemTime = 0;   // 0x6f0418 +0x10
};

struct TrainMainProcRec {
    void* procfunc = nullptr;    // +0x0 (ttStartTask arg 4)
    void* taskFunc = nullptr;    // +0x4 (ttStartTask arg 2; null = none)
    void* cleanupFn = nullptr;   // +0x8 (blx'd, no args)
};

}  // namespace gfx

namespace train_main_detail {

// ── Function seams (original addresses, exact call shapes) ─────────────────
using VoidFn = void (*)();
using IntFn = void (*)(int);
using IntIntFn = void (*)(int, int);
using Int2IntFn = void (*)(int, int, int, int);
using Float2Fn = void (*)(float, float);
using TtDelayTaskFn = void (*)(int);                            // 0x198e1c
using TtStartTaskFn = void (*)(int, const void*, int, const void*,
                                int);                           // 0x198d88
using TtStopTaskFn = void (*)(int, int);                        // 0x198dd0

struct TrainMainSeams {
    VoidFn        initBgmRpc        = nullptr;  // 0x1a91e8
    VoidFn        seManInit         = nullptr;  // 0x20b318
    VoidFn        cdInitFileSystem  = nullptr;  // 0x1ac57c
    VoidFn        pcmModeMono       = nullptr;  // 0x1a91d4
    IntFn         initDelayFree     = nullptr;  // 0x1b1e10
    IntFn         winInitSystem     = nullptr;  // 0x19596c
    IntIntFn      pcmSetVol         = nullptr;  // 0x1a915c
    Int2IntFn     winInitDispMode   = nullptr;  // 0x196988
    Float2Fn      setWinClipXY      = nullptr;  // 0x196e24
    VoidFn        clearModelBuffer  = nullptr;  // 0x1950f0
    IntFn         initWgpManager    = nullptr;  // 0x224440
    VoidFn        initPdbCtl        = nullptr;  // 0x204d6c
    IntFn         initObjectAll     = nullptr;  // 0x200b2c
    VoidFn        initLight         = nullptr;  // 0x1e2e9c
    IntIntFn      crInit2DMan       = nullptr;  // 0x1af2cc
    IntFn         initTxmTrans      = nullptr;  // 0x2141f0
    IntFn         initEntry1        = nullptr;  // 0x1abebc
    VoidFn        crInitDebugFont   = nullptr;  // 0x1abaa0
    IntFn         initKanji         = nullptr;  // 0x1e1cd0
    VoidFn        readCommonTexture = nullptr;  // 0x1aba00
    VoidFn        initSe            = nullptr;  // 0x20cf54
    VoidFn        bootInitialize    = nullptr;  // 0x1c3e70
    TtDelayTaskFn ttDelayTask       = nullptr;  // 0x198e1c
    TtStartTaskFn ttStartTask       = nullptr;  // 0x198d88
    TtStopTaskFn  ttStopTask        = nullptr;  // 0x198dd0
};
// The seam table (one process-wide instance; the host installs it).
inline TrainMainSeams tmSeams{};

// ── Global-data seams (bindable slot pointers) ─────────────────────────────
inline gfx::TrainMainProcState* tmProcState = nullptr;      // 0x6f0408
inline const gfx::TrainMainProcRec* tmProcTable = nullptr;  // 0x6167f4
// Number of records in the bound table (hardening bound; the original
// indexes unbound — the test binds a table sized to its fixture).
inline int tmProcTableCount = 0;

}  // namespace train_main_detail

// ── trainMain (0x213a51) — the byte-exact port ─────────────────────────────

// The 22 init calls + the two stamp stores, in the ORIGINAL's address
// order (the decompiler reorders the _SystemTime store; the disassembly is
// ground truth: it lands BETWEEN initEntry1 and crInitDebugFont).
inline void trainMainInit() {
    namespace tm = train_main_detail;
    using namespace tm;
    auto& S = tmSeams;
    auto* st = tmProcState;  // hardening: unbound -> the stamp stores skip
    // 00213a56
    if (S.initBgmRpc) S.initBgmRpc();
    // 00213a62
    if (S.seManInit) S.seManInit();
    // 00213a66
    if (S.cdInitFileSystem) S.cdInitFileSystem();
    // 00213a6a
    if (S.pcmModeMono) S.pcmModeMono();
    // 00213a6e/00213a74
    if (S.initDelayFree) S.initDelayFree(0x20);
    // 00213a78/00213a7e/00213a86
    if (S.winInitSystem) S.winInitSystem(0x46500);
    // 00213a8a/00213a90/00213a94
    if (S.pcmSetVol) S.pcmSetVol(0x3fff, 0x3fff);
    // 00213a98..00213aa2
    if (S.winInitDispMode) S.winInitDispMode(0x258, 0xd2, 1, 0x3a);
    // 00213aa6..00213aae — s0 = s1 = the 0x213b64 pool float 0x44800000
    if (S.setWinClipXY) S.setWinClipXY(1024.0f, 1024.0f);
    // 00213ab2
    if (S.clearModelBuffer) S.clearModelBuffer();
    // 00213ab6/00213ab8
    if (S.initWgpManager) S.initWgpManager(0xc);
    // 00213abc
    if (S.initPdbCtl) S.initPdbCtl();
    // 00213ac0/00213ac4
    if (S.initObjectAll) S.initObjectAll(0x3e8);
    // 00213ac8
    if (S.initLight) S.initLight();
    // 00213acc/00213ad0/00213ad4
    if (S.crInit2DMan) S.crInit2DMan(0x1c2, 0x15e);
    // 00213ad8/00213ada
    if (S.initTxmTrans) S.initTxmTrans(0x10);
    // 00213ade/00213ae2
    if (S.initEntry1) S.initEntry1(0x1f4);
    // 00213ae6/00213ae8 — _SystemTime = 1 (BETWEEN initEntry1 and
    // crInitDebugFont — the disasm order, NOT the decompiler's)
    if (st) st->systemTime = 1;
    // 00213aea
    if (S.crInitDebugFont) S.crInitDebugFont();
    // 00213aee/00213af2
    if (S.initKanji) S.initKanji(0x200);
    // 00213af6
    if (S.readCommonTexture) S.readCommonTexture();
    // 00213afa
    if (S.initSe) S.initSe();
    // 00213afe
    if (S.bootInitialize) S.bootInitialize();
    // 00213b02/00213b06 — the first proc request (3 = MenuTask/MenuEnd)
    if (st) st->nextProc = 3;
}

// The proc record for an id: the original indexes the table freely; the
// hardening bound returns a null record for an unbound/out-of-range id
// (the original would read whatever is there).
inline const gfx::TrainMainProcRec& trainMainRec(int id) {
    static const gfx::TrainMainProcRec kNullRec{};
    const auto* t = train_main_detail::tmProcTable;
    if (!t || id < 0 || id >= train_main_detail::tmProcTableCount)
        return kNullRec;
    return t[id];
}

// ONE outer iteration of the procman loop (the menu_task.h convention for
// the original's infinite loop). first=true is the entry pass (the
// 0x213b08 cbnz r3 skip: NO delay-wait before the first dispatch).
inline void trainMainStep(bool first) {
    namespace tm = train_main_detail;
    using namespace tm;
    auto& S = tmSeams;
    auto* st = tmProcState;
    if (!st) return;  // hardening: unbound state (the original faults)

    // 00213b0a..00213b14 — the delay-wait: do { ttDelayTask(1); } while
    // (DAT_006f040c == 0). Skipped on the first pass (00213b08).
    // Hardening: an unbound ttDelayTask with nothing scheduled ends the
    // step (the original spins forever).
    if (!first) {
        for (;;) {
            if (st->nextProc != 0) break;  // 00213b10/0x213b12/0x213b14
            if (S.ttDelayTask) {
                S.ttDelayTask(1);  // 00213b0a/00213b0c
            } else {
                return;
            }
        }
    }

    // 00213b16: ldr r2,[r4,#0] — procman (the running proc id)
    const int32_t procman = st->procman;
    int32_t dat = st->nextProc;
    bool skipTaskBlock = false;

    if (procman != 0) {
        // 00213b42..00213b46: ttStopTask(99, 0)
        if (S.ttStopTask) S.ttStopTask(99, 0);
        // 00213b4a: ldr r3,[r8,#0] — procman RE-READ (the cleanup may
        // not touch it, but the original re-reads anyway)
        const int32_t p = st->procman;
        // 00213b4e..00213b56: cleanup = table[procman].cleanupFn
        const void* cleanup = trainMainRec(p).cleanupFn;
        if (cleanup) {
            // 00213b5a: blx r3 — NO arguments
            reinterpret_cast<void (*)()>(const_cast<void*>(cleanup))();
        }
        // 00213b5c: ldr r3,[r4,#4] — DAT RE-READ (a cleanup may have
        // written DAT_006f040c)
        dat = st->nextProc;
        // 00213b5e/00213b60: DAT == 0 -> straight to the stores
        skipTaskBlock = (dat == 0);
    }

    if (!skipTaskBlock) {
        // LAB_00213b1a..00213b22: task = table[DAT].taskFunc
        const void* task = trainMainRec(dat).taskFunc;
        if (task) {
            // 00213b26: r3 = table[DAT].procfunc (the +0 word)
            const void* pf = trainMainRec(dat).procfunc;
            // 00213b2a..00213b30: ttStartTask(99, task, 0, procfunc, 0x41)
            if (S.ttStartTask) S.ttStartTask(99, task, 0, pf, 0x41);
            // 00213b34: ldr r3,[r4,#4] — DAT RE-READ (the stores use it)
            dat = st->nextProc;
        }
    }

    // 00213b36..00213b3e — the stores, address order:
    // 00213b36: ldr r2,[r4,#0] — procman RE-READ (the outgoing one)
    const int32_t outgoing = st->procman;
    st->nextProc = 0;          // 00213b38: str r6,[r4,#4]
    st->lastNext = dat;        // 00213b3a: str r3,[r4,#c]
    st->prevProc = outgoing;   // 00213b3c: str r2,[r4,#8]
    st->procman = dat;         // 00213b3e: str r3,[r4,#0]
    // 00213b40/00213bee: b delay-wait — the original loops FOREVER.
}

// The full original: init + the infinite step loop (never returns, exactly
// like the original's do { ... } while(true)).
inline void impl_trainMain() {
    trainMainInit();
    bool first = true;
    for (;;) {
        trainMainStep(first);
        first = false;
    }
}

}  // namespace dgf
