// src/graphics/common_map_func.h — the byte-exact port of commonMapFunc
// (0x1e777d), the per-frame game-loop dispatcher of the map/anim DATA cluster
// (sibling of Map_Read in map_read.h and readMapMain / readMapTrain).
//
// The original is a THIN dispatcher: it runs the per-frame control/event/
// sound/game-over/manner passes in a FIXED order and then tail-calls the game
// manner judge. It keeps NO local state of its own — every observable effect
// is one of the nine callee calls, in this exact sequence:
//
//   trEvCheckEventI();   // 0x1c1fb4
//   controlEventFunc();  // 0x1bb754
//   TimeCtl();           // 0x2137ec
//   controlGameSe();     // 0x1e0464
//   TaikouControl();     // 0x1bf5d4
//   PlayAnnounce();      // 0x1e46e4
//   gmOverCheck();       // 0x1e6b88
//   KankoMan();          // 0x1df120
//   judgeGameManner(0);  // 0x1c69ac  (TAIL call, first arg r0 = 0)
//
// Source of truth: Ghidra program `dgf` — commonMapFunc @ 0x1e777d. Raw
// disassembly (GROUND TRUTH), entry 0x1e777c (the 0x1e777d odd address is the
// Thumb entry), 12 instructions, 44 bytes (0x1e777c-0x1e77a7):
//
//   001e777c: push {r3,lr}
//   001e777e: bl   0x001c1fb4   trEvCheckEventI()
//   001e7782: bl   0x001bb754   controlEventFunc()
//   001e7786: bl   0x002137ec   TimeCtl()
//   001e778a: bl   0x001e0464   controlGameSe()
//   001e778e: bl   0x001bf5d4   TaikouControl()
//   001e7792: bl   0x001e46e4   PlayAnnounce()
//   001e7796: bl   0x001e6b88   gmOverCheck()
//   001e779a: bl   0x001df120   KankoMan()
//   001e779e: movs r0, #0x0
//   001e77a0: pop.w {r3,lr}
//   001e77a4: b.w  0x001c69ac   judgeGameManner(0)   [tail call]
//
// ── Decode facts (the decompiler alone would mislead) ────────────────────────
//  1. The first EIGHT calls take NO argument. None of the `bl` sites sets
//     r0/r1 before the call — the registers simply carry whatever the caller
//     left. The decompiler (which prints "Unknown calling convention") renders
//     them as `f()` with no parameters, and the disassembly confirms no
//     pre-call store. The port reproduces them as argument-less calls.
//  2. The NINTH call is a TAIL call, and it DOES take an argument:
//     `movs r0, #0x0` (0x1e779e) loads the first argument, `pop.w {r3,lr}`
//     (0x1e77a0) unwinds the frame, and `b.w 0x001c69ac` (0x1e77a4) branches
//     to judgeGameManner WITHOUT returning to commonMapFunc. The decompiler
//     prints `judgeGameManner()` and drops the argument (it could not lock the
//     calling convention), but judgeGameManner's own body reads `in_r0` and
//     branches on `in_r0 == -1` (the reset path taken from
//     initMapStationStop). From commonMapFunc the argument is exactly 0 (the
//     per-frame "not reset" path). The port's seam is `void (*)(int)` and is
//     called with 0, exactly as the original.
//  3. r3 is pushed/popped only as an ABI scratch slot — commonMapFunc never
//     uses it. The function is stateless apart from the nine calls; there are
//     no globals, no local data, no literal pool.
//  4. Order is LOAD-BEARING. The decompiler lists the calls in program order
//     and the disassembly `bl`/`b.w` sites match that order one-for-one
//     (0x1c1fb4, 0x1bb754, 0x2137ec, 0x1e0464, 0x1bf5d4, 0x1e46e4, 0x1e6b88,
//     0x1df120, then the tail to 0x1c69ac). The lock test pins the exact call
//     sequence (a unified event log compared against the expected order).
//
// ── Callee shapes (from the call sites) ──────────────────────────────────────
//   trEvCheckEventI()   @ 0x1c1fb4   void ()    — track-event check (per frame)
//   controlEventFunc()  @ 0x1bb754   void ()    — control-event dispatch
//   TimeCtl()           @ 0x2137ec   void ()    — advance game time (1 s)
//   controlGameSe()     @ 0x1e0464   void ()    — per-frame game sound control
//   TaikouControl()     @ 0x1bf5d4   void ()    — other-train visibility (taikou)
//   PlayAnnounce()      @ 0x1e46e4   void ()    — departure/arrival announce
//   gmOverCheck()       @ 0x1e6b88   void ()    — game-over / replay-end check
//   KankoMan()          @ 0x1df120   void ()    — kanko queue driver
//   judgeGameManner(int)@ 0x1c69ac   void (int) — manner judge; arg 0 here
//                                                (-1 is the reset path from
//                                                initMapStationStop)
//
// ── Porting conventions (matching map_read.h / mmenu.h) ──────────────────────
//  * Every sub-call is a SEAM — a bindable function pointer, null by default.
//    An unbound seam is skipped (the original always calls; the bindings are
//    the port's wiring, and this function stays UNBOUND in the host until
//    integration).
//  * The byte-exact lock (tests/common_map_func_test.cpp) binds recording
//    fixtures to all nine seams and asserts the exact call sequence plus the
//    exact 0 argument to judgeGameManner.
//
// ── UNBOUND in the host (not wired yet) ──────────────────────────────────────
// The stub dgf::commonMapFunc() in native_ports.h is replaced by a forwarder
// to impl_commonMapFunc() at integration; the nine seams are bound there to
// the real per-frame passes. Until then the byte-exact test is the only
// consumer; it supplies recording fixtures for every seam.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace commonmapfunc_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// Each seam is null by default; impl_commonMapFunc() null-guards every call
// site in the original's exact program order.

// trEvCheckEventI() @ 0x1c1fb4 — first `bl` (0x1e777e), no argument.
using TrEvCheckEventIFn = void (*)();
inline TrEvCheckEventIFn s_trEvCheckEventI = nullptr;  // 0x1c1fb4
inline void bindTrEvCheckEventI(TrEvCheckEventIFn f) { s_trEvCheckEventI = f; }

// controlEventFunc() @ 0x1bb754 — second `bl` (0x1e7782), no argument.
using ControlEventFuncFn = void (*)();
inline ControlEventFuncFn s_controlEventFunc = nullptr;  // 0x1bb754
inline void bindControlEventFunc(ControlEventFuncFn f) {
    s_controlEventFunc = f;
}

// TimeCtl() @ 0x2137ec — third `bl` (0x1e7786), no argument.
using TimeCtlFn = void (*)();
inline TimeCtlFn s_TimeCtl = nullptr;  // 0x2137ec
inline void bindTimeCtl(TimeCtlFn f) { s_TimeCtl = f; }

// controlGameSe() @ 0x1e0464 — fourth `bl` (0x1e778a), no argument.
using ControlGameSeFn = void (*)();
inline ControlGameSeFn s_controlGameSe = nullptr;  // 0x1e0464
inline void bindControlGameSe(ControlGameSeFn f) { s_controlGameSe = f; }

// TaikouControl() @ 0x1bf5d4 — fifth `bl` (0x1e778e), no argument.
using TaikouControlFn = void (*)();
inline TaikouControlFn s_TaikouControl = nullptr;  // 0x1bf5d4
inline void bindTaikouControl(TaikouControlFn f) { s_TaikouControl = f; }

// PlayAnnounce() @ 0x1e46e4 — sixth `bl` (0x1e7792), no argument.
using PlayAnnounceFn = void (*)();
inline PlayAnnounceFn s_PlayAnnounce = nullptr;  // 0x1e46e4
inline void bindPlayAnnounce(PlayAnnounceFn f) { s_PlayAnnounce = f; }

// gmOverCheck() @ 0x1e6b88 — seventh `bl` (0x1e7796), no argument.
using GmOverCheckFn = void (*)();
inline GmOverCheckFn s_gmOverCheck = nullptr;  // 0x1e6b88
inline void bindGmOverCheck(GmOverCheckFn f) { s_gmOverCheck = f; }

// KankoMan() @ 0x1df120 — eighth `bl` (0x1e779a), no argument.
using KankoManFn = void (*)();
inline KankoManFn s_KankoMan = nullptr;  // 0x1df120
inline void bindKankoMan(KankoManFn f) { s_KankoMan = f; }

// judgeGameManner(int) @ 0x1c69ac — the TAIL call (0x1e77a4). The first
// argument is r0, set to 0 at 0x1e779e; -1 is the reset path (not taken
// here). The seam is `void (*)(int)` to reproduce the argument exactly.
using JudgeGameMannerFn = void (*)(int arg);
inline JudgeGameMannerFn s_judgeGameManner = nullptr;  // 0x1c69ac
inline void bindJudgeGameManner(JudgeGameMannerFn f) {
    s_judgeGameManner = f;
}

}  // namespace commonmapfunc_detail

// ── commonMapFunc (0x1e777d) — the byte-exact port ──────────────────────────
// Original: void commonMapFunc(void). The body is the nine ordered calls; the
// last is a tail call passing r0 = 0. There are no local stores.
inline void impl_commonMapFunc() {
    namespace cmf = commonmapfunc_detail;

    // 0x1e777e: bl trEvCheckEventI
    if (cmf::s_trEvCheckEventI) cmf::s_trEvCheckEventI();
    // 0x1e7782: bl controlEventFunc
    if (cmf::s_controlEventFunc) cmf::s_controlEventFunc();
    // 0x1e7786: bl TimeCtl
    if (cmf::s_TimeCtl) cmf::s_TimeCtl();
    // 0x1e778a: bl controlGameSe
    if (cmf::s_controlGameSe) cmf::s_controlGameSe();
    // 0x1e778e: bl TaikouControl
    if (cmf::s_TaikouControl) cmf::s_TaikouControl();
    // 0x1e7792: bl PlayAnnounce
    if (cmf::s_PlayAnnounce) cmf::s_PlayAnnounce();
    // 0x1e7796: bl gmOverCheck
    if (cmf::s_gmOverCheck) cmf::s_gmOverCheck();
    // 0x1e779a: bl KankoMan
    if (cmf::s_KankoMan) cmf::s_KankoMan();
    // 0x1e779e: movs r0, #0x0; 0x1e77a0: pop; 0x1e77a4: b.w judgeGameManner
    // — the tail call, argument exactly 0.
    if (cmf::s_judgeGameManner) cmf::s_judgeGameManner(0);
}

}  // namespace dgf
