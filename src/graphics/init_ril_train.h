// src/graphics/init_ril_train.h — the byte-exact port of initRilTrain
// (0x1b56b9, Thumb +1 stripped => entry 0x1b56b8).
//
// ── GROUND TRUTH: this function is a 2-byte do-nothing stub ─────────────────
// Source of truth: Ghidra program `dgf` — initRilTrain @ 0x1b56b9. The ENTIRE
// function body is a single instruction:
//
//   001b56b8: bx lr
//
// i.e. it does nothing and returns. Verified against:
//   1. Decompiler:    void initRilTrain(void) { return; }
//   2. Disassembly:   entry 0x1b56b8, body = one `bx lr`,
//                     total instructions: 1
//   3. Raw hexdump:   1b56b8: 70 47 | 1b56ba: 00 bf (a `nop`), then
//                     1b56bc: 2d e9 f8 43 … (a `push.w {…}` — the start of
//                     the NEXT function).
//
// The project's own prior port already recorded this in
// src/gamelogic/native_ports.h:72-74:
//   "0x1b56b9 _Z12initRilTrainv — no-op placeholder on the ARM port
//    (2-byte Thumb bx lr; body absent); clean-room stub keeps the original
//    signature/behavior of doing nothing."
//
// ── Despite the name, there is NO _riltrain state initialization here ───────
// This function performs no field load, no state-array fill, and no arithmetic
// of any kind. It touches no memory, makes no sub-calls, and has no vtable
// operations. Therefore:
//   * There is no 32-bit field layout to preserve (the body references no
//     memory). The 64-bit reimplementation simply returns, exactly matching
//     the original's observable behaviour (a `bx lr`).
//   * There are no STATIC functions or process-global data to become SEAMS.
//     A seam "state array" cannot be introduced, because the original has
//     none; adding one would make the port NO LONGER byte-exact.
//
// The real _riltrain setup lives in the siblings (already ported or to be
// ported, each a separate function, NOT part of this port):
//   entryRilTrain  @ 0x1b5774  (12 params — the slot creator; ported in
//   procRilTrain   @ 0x1b588c  (per-frame dispatcher; ported in src/graphics/
//   riltrain.h). initRilTrain itself is the placeholder the linker keeps
//   for the symbol; its callers get a bare return in the original binary.
//
// 32-bit signature:  void initRilTrain(void);   (0 params, returns void, no
// side effects). The native_ports.h stub `initRilTrain()` is also 0-param /
// void, so the forwarder (wired at integration time) maps 1:1 onto the impl
// below with no GameState* argument (the original never reads the session).
//
// ── Porting conventions (matching init_random_rand.h / object_exec.h) ───────
//  * Original is 32-bit ARM; nothing here maps to a host 32-bit field (the
//    body is a bare return). The 64-bit port reproduces the behaviour: do
//    nothing, return.
//  * No vtable calls => no VFuncO. No statics / globals => no seams.
//  * Impl name is impl_<OriginalName>; the impl lives directly in `namespace
//    dgf` so the native_ports.h forwarder (also in `dgf`) resolves it
//    unqualified.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

// ── initRilTrain (0x1b56b9) — the byte-exact port ───────────────────────────
// The original body is a single `bx lr` (a no-op). This reproduces that
// behaviour exactly: it performs no operation and returns. No state is
// initialised, no seam is bound, no call is made — matching the disassembly.
inline void impl_initRilTrain() {
    // 0x1b56b8: bx lr   (no-op stub; nothing to do)
}

}  // namespace dgf
