// src/engine/mother_task.h - the byte-exact port of motherTask (task 0), the
// permanent cabinet frame/input task. Per tick it is the AALib FRAME BOUNDARY:
// _DrawFrameCount=0, _PacketMakeEnd=1, WinSwapDB, _PacketMakeEnd=0, ttReadPad,
// ReadControl, setGameKey, DenTouchJustState, _SysCount++, DALModelDrawStart,
// ttDelayTask(1). At init it spawns trainMain as task 100 (0x213a51, 64KB stack
// requested; the DALUpdater wrapper does not consume stackSize) and zeros
// _SysCount. All edge/repeat/menu/gameplay translation happens inside this
// boundary, so the per-frame task bodies (GameTask et al.) run against a frame
// whose pad/keys/model-draw are already set up.
//
// Source of truth: Ghidra program `dgf` + BinaryNinja `dgf.bndb` (dual
// decompilation, both recorded below - they agree exactly).
//
// -- motherTask @ 0x1ffa18 (Ghidra) / _Z10motherTaskv (BN) -------------------
// Ghidra:
//   void motherTask(void) {
//     ttStartTask(100, (_func_void *)0x213a51, 0, 0x10000, 0x40);
//     _SysCount = 0;
//     do {
//       _DrawFrameCount = 0;
//       _PacketMakeEnd  = 1;
//       WinSwapDB();
//       _PacketMakeEnd  = 0;
//       ttReadPad();
//       ReadControl();
//       setGameKey();
//       DenTouchJustState();
//       _SysCount = _SysCount + 1;
//       DALModelDrawStart();
//       ttDelayTask(1);
//     } while (true);
//   }
// BN (001ffa36-001ffa80, identical):
//   ttStartTask(0x64, trainMain, 0, 0x10000, 0x40)   // 0x64 = 100
//   _SysCount = 0
//   while (true) {
//     _DrawFrameCount = 0
//     _PacketMakeEnd  = 1
//     WinSwapDB()
//     _PacketMakeEnd  = 0
//     ttReadPad()
//     ReadControl()
//     setGameKey()
//     DenTouchJustState()
//     _SysCount += 1
//     DALModelDrawStart()
//     ttDelayTask(1)
//   }
//
// -- Process globals (32-bit ARM, verified) ---------------------------------
// 0x6c8708 _DrawFrameCount - int
// 0x6c870c _PacketMakeEnd  - int
// 0x6f05a8 _SysCount       - int
// 0x213a51 trainMain       - the task-100 function entry
//
// -- Porting conventions (matching train_main.h / menu_task.h) ---------------
// * The per-tick body + the init are preserved byte-exact (the exact call
//   sequence with the exact arguments + the exact global store sequence).
// * The leaf calls (WinSwapDB, ttReadPad, ReadControl, setGameKey,
//   DenTouchJustState, DALModelDrawStart, ttDelayTask) and the task function
//   (trainMain) are SEAMS: the host binds them. An unbound seam is skipped
//   (the original always calls; the bindings are the port's wiring).
// * The infinite do-while follows the menu_task.h convention: a per-tick step
//   (motherTaskStep) + the full impl (impl_motherTask) driving it forever. The
//   host runs the step once per frame (the re-architected SDL2 main loop); the
//   tests drive the step N times.
#pragma once

#include <cstdint>

#include "task_scheduler.h"  // engine::ttStartTask (the task-100 spawn)

namespace dgf {
namespace engine {

// -- The motherTask global data (bindable slot pointers) --------------------
inline int *s_drawFrameCount = nullptr; // 0x6c8708 _DrawFrameCount
inline int *s_packetMakeEnd = nullptr;  // 0x6c870c _PacketMakeEnd
inline int *s_sysCount = nullptr;       // 0x6f05a8 _SysCount

// -- The motherTask function seams ------------------------------------------
inline void (*s_winSwapDB)() = nullptr;
inline void (*s_ttReadPad)() = nullptr;
inline void (*s_readControl)() = nullptr;
inline void (*s_setGameKey)() = nullptr;
inline void (*s_denTouchJustState)() = nullptr;
inline void (*s_dalModelDrawStart)() = nullptr;
inline void (*s_ttDelayTask)(int) = nullptr;
inline void (*s_trainMain)() = nullptr; // 0x213a51 the trainMain entry

struct MotherSeams {
    int *drawFrameCount;
    int *packetMakeEnd;
    int *sysCount;
    void (*winSwapDB)();
    void (*ttReadPad)();
    void (*readControl)();
    void (*setGameKey)();
    void (*denTouchJustState)();
    void (*dalModelDrawStart)();
    void (*ttDelayTask)(int);
    void (*trainMain)();
};

inline void bindMotherSeams(const MotherSeams &t) {
    s_drawFrameCount = t.drawFrameCount;
    s_packetMakeEnd = t.packetMakeEnd;
    s_sysCount = t.sysCount;
    s_winSwapDB = t.winSwapDB;
    s_ttReadPad = t.ttReadPad;
    s_readControl = t.readControl;
    s_setGameKey = t.setGameKey;
    s_denTouchJustState = t.denTouchJustState;
    s_dalModelDrawStart = t.dalModelDrawStart;
    s_ttDelayTask = t.ttDelayTask;
    s_trainMain = t.trainMain;
}

// motherTask init (the do-while's pre-loop): spawn trainMain as task 100 +
// zero _SysCount. The DALUpdater wrapper does not consume the 0x10000 stack
// request (the AALib engine sizes the task stack itself).
inline void motherTaskInit() {
    if (s_trainMain) ttStartTask(100, s_trainMain, 0, 0x10000, 0x40);
    if (s_sysCount) *s_sysCount = 0;
}

// ONE tick of the motherTask loop (the cabinet frame boundary).
inline void motherTaskStep() {
    if (s_drawFrameCount) *s_drawFrameCount = 0;
    if (s_packetMakeEnd) *s_packetMakeEnd = 1;
    if (s_winSwapDB) s_winSwapDB();
    if (s_packetMakeEnd) *s_packetMakeEnd = 0;
    if (s_ttReadPad) s_ttReadPad();
    if (s_readControl) s_readControl();
    if (s_setGameKey) s_setGameKey();
    if (s_denTouchJustState) s_denTouchJustState();
    if (s_sysCount) *s_sysCount = *s_sysCount + 1;
    if (s_dalModelDrawStart) s_dalModelDrawStart();
    if (s_ttDelayTask) s_ttDelayTask(1);
}

// Full motherTask (never returns in the original; the host runs the step once
// per frame - impl_motherTask is the byte-exact forever-driver for the tests).
inline void impl_motherTask() {
    motherTaskInit();
    for (;;) motherTaskStep();
}

} // namespace engine
} // namespace dgf
