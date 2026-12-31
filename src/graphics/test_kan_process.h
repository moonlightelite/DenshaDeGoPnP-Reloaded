// src/graphics/test_kan_process.h - byte-exact port of testKanProcess
// (0x2131f9), the development-purpose train-texture (kanji/conversion) test
// entry. The entire function is a tail-call wrapper around conv_traintex
// (0x212cdd) - a 300-line dev tool that opens the window (WinOpen(10)) and
// loops forever patching texture data (while(true) { ... } read from the
// CD/text tables). So testKanProcess NEVER RETURNS in the original: the
// `bl` overwrites LR (conv_traintex's `bx lr` would jump into testKanProcess
// code at 0x2131fe - the `nop` - and then fall into the __setbgcamerapos
// clone at 0x213200, i.e. garbage execution; the loop never lets that
// happen).
//
// Source of truth: Ghidra program `dgf` - testKanProcess @ 0x2131f9 (Thumb;
// the disassembly lists the entry at 0x2131f8, 3 instructions, body to
// 0x2131fe, 8 bytes including the 2-byte pad `nop` at the 4-byte boundary
// before the __setbgcamerapos clone at 0x213200):
//
//   002131f8: push {r3,lr}        ; save caller's LR (never popped)
//   002131fa: bl 0x00212cdc       ; conv_traintex()  - the infinite dev loop
//   002131fe: nop                 ; dead pad (only reached if conv_traintex
//                                 ; ever returned - it does not)
//
// Decode notes:
//   * The `push {r3,lr}` is pointless insurance (conv_traintex never
//     returns); it is reproduced here as a comment, not a side effect.
//   * conv_traintex (0x212cdd) is NOT ported (it is a huge dev-only loop,
//     out of scope); it is a SEAM. The seam's default is null (no-op),
//     matching the native_ports.h stub comment "no-op in release" - in the
//     shipped build this entry is unreachable, and when unbound the port
//     does nothing.
//   * If the seam DOES return (it must not in the original), the port
//     simply returns; the original's fall-through into the 0x213200 clone
//     is undefined execution and is not modelled.
//
// UNBOUND in the host: s_convTraintex is nullptr by default.

#pragma once
#include <cstdint>

namespace dgf {

namespace test_kan_process_detail {

// conv_traintex (0x212cdd) - the dev train-texture converter; infinite
// loop in the original (WinOpen(10); while(true){...}).
using ConvTraintexFn = void (*)();
inline ConvTraintexFn s_convTraintex = nullptr;  // 0x212cdd
inline void bindConvTraintex(ConvTraintexFn f) { s_convTraintex = f; }

}  // namespace test_kan_process_detail

// The original (0x2131f8): push {r3,lr}; bl conv_traintex; nop. The only
// observable effect is the conv_traintex call; in the original it never
// returns.
inline void impl_testKanProcess() {
    using namespace test_kan_process_detail;
    if (s_convTraintex) s_convTraintex();  // 0x2131fa bl conv_traintex
    // (the original never reaches past the bl; a returning seam ends here)
}

}  // namespace dgf
