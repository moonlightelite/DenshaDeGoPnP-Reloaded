// src/graphics/test_process.h - byte-exact port of testProcess (0x2118e5),
// the "test mode" per-frame proc driver. The original is an infinite loop
// function: a one-time 8-call init chain (trainViewer, the three sprite-pool
// allocators, the game-sprite queue/init, CdSyncRead, onGameSp), then a
// per-frame body that gates initGradeStg/exitGradeStg on two inkeyP key bits
// and runs the five-proc chain
// (procGradeStg, procGameSp, procSprShade, procSprAttach, procSprMove) +
// ttDelayTask(1) every frame.
//
// Source of truth: Ghidra program `dgf` - testProcess @ 0x2118e5 (Thumb; the
// disassembly lists the entry at 0x2118e4, 37 instructions, 112 bytes
// (0x2118e4..0x211954, the last `b` at 0x211950 is 4 bytes).
// Raw disassembly (GROUND TRUTH), verified instruction-by-instruction:
//
//   002118e4: push {r3,r4,r5,lr}
//   002118e6: movw r4, #0x18c8          ; r4 = 0x6d18c8 (inkeyP global)
//   002118ea: bl 0x00212274             ; trainViewer()
//   002118ee: movs r0, #0x60
//   002118f0: movt r4, #0x6d
//   002118f4: bl 0x0020d9e0             ; initSprMove(0x60)
//   002118f8: movs r0, #0x40
//   002118fa: mov r5, r4                ; r5 = inkeyP global (redundant copy)
//   002118fc: bl 0x0020dcc4             ; initSprShade(0x40)
//   00211900: movs r0, #0x20
//   00211902: mov r1, r0
//   00211904: bl 0x0020d800             ; initSprAttach(0x20, 0x20)
//   00211908: bl 0x001d19d4             ; queueGameSp()
//   0021190c: bl 0x001ad198             ; CdSyncRead()
//   00211910: bl 0x001d1898             ; initGameSp()
//   00211914: bl 0x001d1a94             ; onGameSp()
//   00211918: b 0x00211938              ; -> loop head
//   0021191a: lsls r3, r3, #0x19        ; flags N = key bit 6
//   0021191c: bmi 0x0021194c            ; bit 6 -> exitGradeStg
//   0021191e: bl 0x001c50c8             ; procGradeStg()   [the 5-proc chain]
//   00211922: bl 0x001d1be0             ; procGameSp()
//   00211926: bl 0x0020df3c             ; procSprShade()
//   0021192a: bl 0x0020d988             ; procSprAttach()
//   0021192e: bl 0x0020db60             ; procSprMove()
//   00211932: movs r0, #0x1
//   00211934: bl 0x00198e1c             ; ttDelayTask(1)
//   00211938: ldr r3, [r4,#0x0]         ; r3 = inkeyP
//   0021193a: ldr r3, [r3,#0x34]        ; r3 = inkeyP[0x34] (the key word)
//   0021193c: lsls r2, r3, #0x18        ; shift 24: N = key bit 7 (r2 clobbered)
//   0021193e: bpl 0x21191a            ; bit 7 clear -> 0x21191a
//   00211940: bl 0x001c4318             ; initGradeStg()   [bit 7 set]
//   00211944: ldr r3, [r5,#0x0]         ; r3 = inkeyP (reload)
//   00211946: ldr r3, [r3,#0x34]        ; r3 = inkeyP[0x34] (key RELOADED)
//   00211948: lsls r3, r3, #0x19        ; flags N = (reloaded key) bit 6
//   0021194a: bpl 0x0021191e            ; bit 6 clear -> skip exitGradeStg
//   0021194c: bl 0x001c5af4             ; exitGradeStg()
//   00211950: b 0x0021191e
//
// Decode notes:
//   * The lsls immediates are HEX: #0x18 = shift 24 (bit 7 -> bit 31),
//     #0x19 = shift 25 (bit 6 -> bit 31). So initGradeStg is gated on bit 7
//     (0x80) of the key word and exitGradeStg on bit 6 (0x40).
//   * The key word is RE-READ from inkeyP[0x34] only on the bit-7 path
//     (0x211944-46); the exitGradeStg test then uses the reloaded value.
//     On the bit-7-clear path the original read is used.
//   * The loop back-edge is the `b 0x211938` at 0x211918 (init entry) and
//     fall-through after ttDelayTask (0x211934 -> 0x211938): an infinite
//     do-while. Ported as impl_testProcessInit() + impl_testProcessStep()
//     (one iteration) + impl_testProcess() (init + for(;;) step), mirroring
//     the menu_task.h convention.
//   * inkeyP (0x6d18c8) is a pointer global; the key word is *(inkeyP+0x34).
//
// UNBOUND in the host: the seams below are nullptr by default. The host
// binds them to the landed native_ports.h / graphics/ targets as they land;
// the lock test binds recorders.

#pragma once
#include <cstdint>

namespace dgf {

namespace test_process_detail {

// -- Sub-call seams (original signatures; the host binds the landed
//    native_ports.h / graphics/ targets, the test binds recorders) --------
using VoidFn      = void (*)();
using Int1Fn      = void (*)(int);
using Int2Fn      = void (*)(int, int);
using DelayFn     = void (*)(int);

inline VoidFn s_trainViewer    = nullptr;  // 0x212275
inline Int1Fn s_initSprMove    = nullptr;  // 0x20d9e1
inline Int1Fn s_initSprShade   = nullptr;  // 0x20dcc5
inline Int2Fn s_initSprAttach  = nullptr;  // 0x20d801
inline VoidFn s_queueGameSp    = nullptr;  // 0x1d19d5
inline VoidFn s_cdSyncRead     = nullptr;  // 0x1ad199
inline VoidFn s_initGameSp     = nullptr;  // 0x1d1899
inline VoidFn s_onGameSp       = nullptr;  // 0x1d1a95
inline VoidFn s_initGradeStg   = nullptr;  // 0x1c4319
inline VoidFn s_exitGradeStg   = nullptr;  // 0x1c5af5
inline VoidFn s_procGradeStg   = nullptr;  // 0x1c50c9
inline VoidFn s_procGameSp     = nullptr;  // 0x1d1be1
inline VoidFn s_procSprShade   = nullptr;  // 0x20df3d
inline VoidFn s_procSprAttach  = nullptr;  // 0x20d989
inline VoidFn s_procSprMove    = nullptr;  // 0x20db61
inline DelayFn s_ttDelayTask   = nullptr;  // 0x198e1d

inline void bindTrainViewer(VoidFn f)    { s_trainViewer   = f; }
inline void bindInitSprMove(Int1Fn f)    { s_initSprMove   = f; }
inline void bindInitSprShade(Int1Fn f)   { s_initSprShade  = f; }
inline void bindInitSprAttach(Int2Fn f)  { s_initSprAttach = f; }
inline void bindQueueGameSp(VoidFn f)    { s_queueGameSp   = f; }
inline void bindCdSyncRead(VoidFn f)     { s_cdSyncRead    = f; }
inline void bindInitGameSp(VoidFn f)     { s_initGameSp    = f; }
inline void bindOnGameSp(VoidFn f)       { s_onGameSp      = f; }
inline void bindInitGradeStg(VoidFn f)   { s_initGradeStg  = f; }
inline void bindExitGradeStg(VoidFn f)   { s_exitGradeStg  = f; }
inline void bindProcGradeStg(VoidFn f)   { s_procGradeStg  = f; }
inline void bindProcGameSp(VoidFn f)     { s_procGameSp    = f; }
inline void bindProcSprShade(VoidFn f)   { s_procSprShade  = f; }
inline void bindProcSprAttach(VoidFn f)  { s_procSprAttach = f; }
inline void bindProcSprMove(VoidFn f)    { s_procSprMove   = f; }
inline void bindTtDelayTask(DelayFn f)   { s_ttDelayTask   = f; }

// -- Global-data seams ------------------------------------------------------
// inkeyP (0x6d18c8): pointer to the pad-state pointer word. nullptr =
// unbound (the key reads fall back to 0 - unbound has no observable
// contract; once bound the sequence is byte-exact).
inline void** p_inkeyP = nullptr;  // 0x6d18c8

// The key word: inkeyP[0x34] (0x211938-3a / 0x211944-46).
inline int32_t readKey() {
    void* inkey = p_inkeyP ? *p_inkeyP : nullptr;
    // Hardening (not in the original, which faults on a null inkeyP):
    if (!inkey) return 0;
    return *reinterpret_cast<int32_t*>(
        reinterpret_cast<uint8_t*>(inkey) + 0x34);
}

// Signed bit tests from the disassembly (the lsls + N-flag pattern). The
// lsls immediates are hex: #0x18 = 24 (bit 7 -> sign), #0x19 = 25 (bit 6).
inline bool keyBit7(int32_t key) {
    return static_cast<int32_t>(static_cast<uint32_t>(key) << 0x18) < 0;
}
inline bool keyBit6(int32_t key) {
    return static_cast<int32_t>(static_cast<uint32_t>(key) << 0x19) < 0;
}

}  // namespace test_process_detail

// The one-time init chain (0x2118ea..0x211914): the 8 calls in exact order.
inline void impl_testProcessInit() {
    using namespace test_process_detail;
    if (s_trainViewer) s_trainViewer();       // 0x2118ea bl trainViewer
    if (s_initSprMove) s_initSprMove(0x60);   // 0x2118f4 bl initSprMove(0x60)
    if (s_initSprShade) s_initSprShade(0x40); // 0x2118fc bl initSprShade(0x40)
    if (s_initSprAttach) s_initSprAttach(0x20, 0x20);  // 0x211904
    if (s_queueGameSp) s_queueGameSp();       // 0x211908 bl queueGameSp
    if (s_cdSyncRead) s_cdSyncRead();         // 0x21190c bl CdSyncRead
    if (s_initGameSp) s_initGameSp();         // 0x211910 bl initGameSp
    if (s_onGameSp) s_onGameSp();             // 0x211914 bl onGameSp
}

// One loop iteration (0x211938..0x211950): the key-gated grade-stage
// transitions + the 5-proc chain + ttDelayTask(1).
inline void impl_testProcessStep() {
    using namespace test_process_detail;
    int32_t key = readKey();                  // 0x211938-3a
    if (keyBit7(key)) {                       // 0x21193c-3e (bpl)
        if (s_initGradeStg) s_initGradeStg(); // 0x211940 bl initGradeStg
        key = readKey();                      // 0x211944-46 (reloaded)
    }
    if (keyBit6(key)) {                       // 0x211948-4a / 0x21191a-1c
        if (s_exitGradeStg) s_exitGradeStg(); // 0x21194c bl exitGradeStg
    }
    if (s_procGradeStg) s_procGradeStg();     // 0x21191e
    if (s_procGameSp) s_procGameSp();         // 0x211922
    if (s_procSprShade) s_procSprShade();     // 0x211926
    if (s_procSprAttach) s_procSprAttach();   // 0x21192a
    if (s_procSprMove) s_procSprMove();       // 0x21192e
    if (s_ttDelayTask) s_ttDelayTask(1);      // 0x211932-34
}

// The original as a whole: init, then the infinite frame loop. (The
// production host does NOT call this - it is unbound and non-returning;
// the host drives impl_testProcessStep() per frame instead.)
inline void impl_testProcess() {
    impl_testProcessInit();
    for (;;) impl_testProcessStep();
}

}  // namespace dgf
