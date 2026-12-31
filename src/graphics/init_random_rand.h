// src/graphics/init_random_rand.h — the byte-exact port of initRandomRand
// (0x1b1c8d, Thumb +1 stripped => entry 0x1b1c8c).
//
// ── GROUND TRUTH: this function is a 2-byte do-nothing stub ─────────────────
// Source of truth: Ghidra program `dgf` — initRandomRand @ 0x1b1c8d. The ENTIRE
// function body is a single instruction:
//
//   001b1c8c: bx lr
//
// i.e. it does nothing and returns. Verified by four independent sources:
//   1. Decompiler:    void initRandomRand(void) { return; }
//   2. Disassembly:   entry 0x1b1c8c, body = one `bx lr`, total instructions: 1
//   3. Byte signature: "70"  (first byte of `bx lr` = 0x4770, little-endian)
//   4. Raw hexdump:   1b1c8c: 70 47 | 1b1c8e: 00 bf (a `nop`, the start of the
//                     NEXT function — initRand @ 0x1b1c90)
//
// The project's own prior port already recorded this in
// src/gamelogic/native_ports.h:68-70:
//   "0x1b1c8d _Z14initRandomRandv — no-op placeholder on the ARM port
//    (2-byte Thumb bx lr; body absent); clean-room stub keeps the original
//    signature/behavior of doing nothing."
//
// ── Despite the name, there is NO PRNG state initialization here ────────────
// This function performs no seed-constant load, no state-array fill, and no
// arithmetic of any kind. It touches no memory, makes no sub-calls, and has no
// vtable operations. Therefore:
//   * There is no 32-bit field layout to preserve (the body references no
//     memory). The 64-bit reimplementation simply returns, exactly matching the
//     original's observable behaviour (a `bx lr`).
//   * There are no STATIC functions or process-global data to become SEAMS.
//     A seam "state array" cannot be introduced, because the original has none;
//     adding one would make the port NO LONGER byte-exact.
//
// 32-bit signature:  void initRandomRand(void);   (0 params, returns void, no
// side effects). The native_ports.h stub `initRandomRand()` is also 0-param /
// void, so the forwarder (wired at integration time) maps 1:1 onto the impl
// below with no GameState* argument (the original never reads the session).
//
// ── NOTE for the integrator (adjacent REAL PRNG functions, out of scope) ────
// If a genuine PRNG initializer was intended, the neighbours are the real
// ones (each a separate function, NOT part of this port):
//   initRand   @ 0x1b1c90  (1 param)  — seeds the RNG (port: std::srand)
//   getRand    @ 0x1b1c94  (1 param)  — rand() % bound
//   getRandom  @ 0x1b1ca8  (1 param)  — sign-weighted rand
// Their ports already live in native_ports.h. This file ports ONLY
// initRandomRand @ 0x1b1c8d, faithfully as the no-op it is.
//
// ── Porting conventions (matching object_exec.h / entry_leaf_sprites.h) ─────
//  * Original is 32-bit ARM; nothing here maps to a host 32-bit field (the body
//    is a bare return). The 64-bit port reproduces the behaviour: do nothing,
//    return.
//  * No vtable calls => no VFuncO. No statics / globals => no seams.
//  * Impl name is impl_<OriginalName>; the impl lives directly in `namespace
//    dgf` so the native_ports.h forwarder (also in `dgf`) resolves it
//    unqualified.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

// ── initRandomRand (0x1b1c8d) — the byte-exact port ─────────────────────────
// The original body is a single `bx lr` (a no-op). This reproduces that
// behaviour exactly: it performs no operation and returns. No state is
// initialised, no seam is bound, no call is made — matching the disassembly.
inline void impl_InitRandomRand() {
    // 0x1b1c8c: bx lr   (no-op stub; nothing to do)
}

}  // namespace dgf
