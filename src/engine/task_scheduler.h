// src/engine/task_scheduler.h - the byte-exact port of the AALib task-scheduler
// HOST LAYER: the tt* task-system wrappers (ttInitTask / ttControlTask /
// ttStartTask) over the AALib DALUpdater + ALYield engine, and ps_main (the
// application entry: WinInitDispMode + ttInitTask + ttStartTask(0, motherTask)
// + ttInitPad + InitDencon + initMCard + the while(TerminateFlag==0)
// ttControlTask loop). The AALib engine (DALUpdaterAdd, the ALYield_ fn-ptr,
// the per-frame UpdateFunc trampoline) is already ported in src/graphics/
// (dal_updater.h); this layer is the ORIGINAL's thin task-system wrappers over
// it, plus the application entry that drives the whole thing.
//
// Source of truth: Ghidra program `dgf` + BinaryNinja `dgf.bndb` (dual
// decompilation, both recorded below).
//
// -- ps_main @ 0x1ed1ac (Ghidra) / _Z7ps_mainv (BN) --------------------------
// Ghidra:
//   undefined4 ps_main(void) {
//     WinInitDispMode(0x280, 0xe0, 0, 0x31);
//     ttInitTask();
//     ttStartTask(0, motherTask, 0, 0x2000, 0);
//     ttInitPad(2);
//     InitDencon();
//     initMCard();
//     while (ALSystemImp::TerminateFlag == '\0') { ttControlTask(); }
//     return 0;
//   }
// BN:
//   WinInitDispMode(0x280, 0xe0, 0, 0x31)
//   ttStartTask(0, motherTask, 0, 0x2000, 0)   // ttInitTask omitted (bare return)
//   ttInitPad(2)
//   InitDencon()
//   initMCard()
//   while (TerminateFlag == 0) { ttControlTask(); }
//   return 0
//
// -- ttInitTask @ 0x198d78 (Ghidra) / _Z10ttInitTaskv (BN) -------------------
// Ghidra: void ttInitTask(void) { return; }   // a single `bx lr`; no behaviour
// BN:     00198d78: return
//
// -- ttControlTask @ 0x198d7c (Ghidra) / _Z13ttControlTaskv (BN) -------------
// Ghidra: void ttControlTask(void) { (*ALYield_)(0); }
//          // a single indirect call through the global ALYield_ fn-ptr @ 0x733458
// BN:     00198d86: jump(ALYield_)   // mov r0,#0; blx ALYield_
//
// -- ttStartTask @ 0x198d88 (Ghidra) / _Z11ttStartTaskiPFvvEiii (BN) ---------
// Ghidra:
//   local_20[0] = &TaskList + taskNo*4            // outSlot
//   local_10    = (float)((int)prio / 2) + 64.0   // prio
//   local_18    = 0x198d3d                        // updateFunc (UpdateFunc trampoline)
//   local_c     = 0                               // opcode (start)
//   local_14    = taskFn                          // arg
//   DALUpdaterAdd((DALUpdaterCommand *)&local_20)
//   return 0
// BN (raw 24-byte command at [sp], disasm-verified 0x198d88-0x198dc4):
//   +0x00 outSlot    = &TaskList[taskNo]
//   +0x04 inSlot     = (stack garbage, unwritten - not read for opcode 0)
//   +0x08 updateFunc = 0x198d3d (the UpdateFunc trampoline)
//   +0x0c arg        = taskFn
//   +0x10 prio       = (float)((int)prio / 2) + 64.0f  // VCVT.F32.S32; /2.0f; +64.0
//   +0x14 opcode     = 0 (start)
//   then bl DALUpdaterAdd (0x198dc0); mov r0,#1
//
// -- Process-global layout (32-bit ARM, verified from the disasm) -----------
// 0x6c8760 TaskList      - array of per-task updater handles (u32 each;
//                          ttStartTask's outSlot=&TaskList[taskNo] stores the
//                          DALUpdater handle there via DALUpdaterAdd)
// 0x733458 ALYield_      - the global yield fn-ptr (ttControlTask blx's it)
// 0x72edc9 TerminateFlag - the ALSystemImp::TerminateFlag byte (ps_main loop)
// 0x198d3d UpdateFunc    - the per-frame UpdateFunc trampoline (the AALib
//                          engine owns it; re-registers the task + yields while
//                          the task runs; already in src/graphics)
//
// -- Porting conventions (matching train_main.h / menu_task.h / map_change.h) -
// * The BEHAVIOUR is preserved byte-exact: the exact call sequence with the
//   exact arguments (ttStartTask's DALUpdaterCommand layout + the prio
//   computation; ps_main's init order + the loop).
// * The AALib engine (DALUpdaterAdd, the ALYield_ fn-ptr) is already ported in
//   src/graphics/; the tt* wrappers build the command and call it.
// * The external calls (WinInitDispMode, ttInitPad, InitDencon, initMCard) and
//   the task-function pointer (motherTask) are SEAMS: the host binds them. An
//   unbound seam is skipped (the original always calls; the bindings are the
//   port's wiring).
// * The infinite ps_main while-loop follows the menu_task.h convention: a
//   per-iteration step (ps_mainStep = ttControlTask) + the full impl
//   (impl_ps_main) driving it forever. The host runs the step once per frame
//   (the re-architected SDL2 main loop); the tests drive the step N times.
#pragma once

#include <cstdint>
#include <vector>
#include "graphics/dal_updater.h"  // gfx::DALUpdaterCommand, gfx::DALUpdaterAdd

namespace dgf {
namespace engine {

// -- The task-system globals (bindable slot pointers) -----------------------
inline uint32_t *s_taskList = nullptr;   // 0x6c8760
inline int s_taskListCount = 0;
inline void (*s_alYield)(int) = nullptr; // 0x733458
inline uint8_t *s_terminateFlag = nullptr; // 0x72edc9
inline void (*s_taskUpdateFunc)() = nullptr; // 0x198d3d

// -- The task-function token registry (the 64-bit-safe stand-in for the
//     original's 32-bit function pointers) -------------------------------
// The original is 32-bit: a function pointer fits in the DALUpdaterCommand's
// uint32_t updateFunc + arg fields, which the executor dereferences directly
// (reinterpret_cast<void*>(static_cast<uintptr_t>(c.updateFunc))). On a 64-bit
// host that cast truncates a full function pointer to 32 bits, so the pointer
// CANNOT be stored directly in the uint32_t fields (the dal_updater.h has no
// resolver - the fields are direct, truncated pointers). Both paths need an
// explicit registry: the trampoline (s_taskUpdateFunc, the updateFunc field)
// and the task function (taskFn, the arg field) are stored here (indexed by a
// uint32_t token), and the token goes in the command's fields. The host's
// s_updaterSetup seam (the DALUpdaterExecCommand's case-0 setup) resolves each
// token via resolveTaskFn: it re-sets the update func to the real trampoline
// (overriding the executor's widened-token value) and looks up the taskFn.
inline std::vector<void *>& taskFnRegistry() {
    static std::vector<void *> r;
    return r;
}
// Register a function; returns its token (an index into the registry).
inline uint32_t registerTaskFn(void (*fn)()) {
    auto &r = taskFnRegistry();
    r.push_back(reinterpret_cast<void *>(fn));
    return (uint32_t)(r.size() - 1);
}
// Resolve a token to the function (the executor's lookup). nullptr if invalid.
inline void (*resolveTaskFn(uint32_t token))() {
    auto &r = taskFnRegistry();
    if (token < r.size()) return reinterpret_cast<void (*)()>(r[token]);
    return nullptr;
}

// -- Function seams (the original's external calls) -------------------------
inline void (*s_winInitDispMode)(int, int, int, int) = nullptr; // 0x196988
inline void (*s_ttInitPad)(int) = nullptr; // 0x198f84
inline void (*s_initDencon)() = nullptr;   // 0x19f554
inline void (*s_initMCard)() = nullptr;    // 0x203b3c
inline void (*s_motherTask)() = nullptr;   // the motherTask entry (task 0)

// Bind the whole seam table at once (the host wiring).
struct SeamTable {
    uint32_t *taskList;
    int taskListCount;
    void (*alYield)(int);
    uint8_t *terminateFlag;
    void (*taskUpdateFunc)();
    void (*winInitDispMode)(int, int, int, int);
    void (*ttInitPad)(int);
    void (*initDencon)();
    void (*initMCard)();
    void (*motherTask)();
};

inline void bindSeams(const SeamTable &t) {
    s_taskList = t.taskList;
    s_taskListCount = t.taskListCount;
    s_alYield = t.alYield;
    s_terminateFlag = t.terminateFlag;
    s_taskUpdateFunc = t.taskUpdateFunc;
    s_winInitDispMode = t.winInitDispMode;
    s_ttInitPad = t.ttInitPad;
    s_initDencon = t.initDencon;
    s_initMCard = t.initMCard;
    s_motherTask = t.motherTask;
}
// bindMyUpdater() - bind the ALUpdater's case-0 setup seam (dal_updater.h's
// s_updaterSetup) to the task-system's resolver. When the executor (the
// DALUpdaterExecCommand's case 0) creates a new updater + calls
// s_updaterSetup(imp, c.arg), this binding:
//   1. Re-sets the update function to the real trampoline (s_taskUpdateFunc),
//      overriding the executor's widened-token value (the uint32_t field cannot
//      hold a 64-bit pointer on this host).
//   2. Resolves the taskFn token (c.arg) via resolveTaskFn + calls it (the
//      task's one-time init).
// The host calls this ONCE at boot (before the task loop). This is the wire
// that makes the token registry actually used by the execution path.
inline void bindMyUpdater() {
    gfx::s_updaterSetup = [](gfx::al::ALUpdaterImp *imp, uint32_t arg) {
        if (imp && s_taskUpdateFunc)
            imp->setUpdateFunc(reinterpret_cast<void *>(s_taskUpdateFunc));
        void (*taskFn)() = resolveTaskFn(arg);
        if (taskFn) taskFn();
    };
}

// ttInitTask (0x198d78) - a bare `return` (no behaviour to port).
inline void ttInitTask() { (void)0; }

// ttControlTask (0x198d7c) - a single indirect call through ALYield_(0).
inline void ttControlTask() {
    if (s_alYield) s_alYield(0);
}

// alYield(int) - the AALib yield (the ALYield_ fn-ptr @ 0x733458). The video
// code (movie.h) + the ttControlTask call it to advance the AALib state (the
// VideoPlayer, the per-frame updater dispatch, etc.). The host binds s_alYield
// to the real AALib yield function. A free-function wrapper over the seam so
// callers (e.g. the video module) can call alYield() without touching the seam.
inline void alYield(int flag = 0) {
    if (s_alYield) s_alYield(flag);
}

// ttStartTask (0x198d88) - build the DALUpdaterCommand (24 bytes) + DALUpdaterAdd.
inline int ttStartTask(int taskNo, void (*taskFn)(), int /*arg*/, int /*stackSize*/, int prio) {
    uintptr_t outSlot = 0;
    if (s_taskList && taskNo >= 0 && taskNo < s_taskListCount) {
        outSlot = reinterpret_cast<uintptr_t>(&s_taskList[taskNo]);
    }
    gfx::DALUpdaterCommand cmd{};
    cmd.outSlot = outSlot;
    cmd.inSlot = 0;
    // Both function pointers are stored as TOKENS (indices into the
    // taskFnRegistry) - the uint32_t fields cannot hold a 64-bit pointer. The
    // host's s_updaterSetup seam resolves them (re-sets the trampoline from
    // s_taskUpdateFunc + looks up taskFn via resolveTaskFn).
    cmd.updateFunc = s_taskUpdateFunc ? registerTaskFn(s_taskUpdateFunc) : 0;
    cmd.arg = taskFn ? registerTaskFn(taskFn) : 0;
    cmd.prio = (float)((int)prio / 2) + 64.0f; // (int)prio/2 (C integer div) then +64.0f
    cmd.opcode = 0; // start
    gfx::DALUpdaterAdd(cmd); // 0x198dc0
    return 0; // 0x198dc4
}

// ps_main (0x1ed1ac) - the application entry. The init pass (one call each,
// original order). The host runs this ONCE at boot.
inline void ps_mainInit() {
    if (s_winInitDispMode) s_winInitDispMode(0x280, 0xe0, 0, 0x31);
    ttInitTask();
    if (s_motherTask) ttStartTask(0, s_motherTask, 0, 0x2000, 0);
    if (s_ttInitPad) s_ttInitPad(2);
    if (s_initDencon) s_initDencon();
    if (s_initMCard) s_initMCard();
}

// ONE pass of the ps_main loop (the while(TerminateFlag==0) body): a single
// ttControlTask (one per-frame AALib dispatch).
inline void ps_mainStep() { ttControlTask(); }

// Full ps_main (never returns in the original; breaks on TerminateFlag here).
inline int impl_ps_main() {
    ps_mainInit();
    for (;;) {
        if (s_terminateFlag && *s_terminateFlag != 0) break;
        ps_mainStep();
    }
    return 0;
}

} // namespace engine
} // namespace dgf
