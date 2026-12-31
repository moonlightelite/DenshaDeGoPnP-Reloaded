// src/graphics/screen_effects.h — the L7 screen-effect draw entry points,
// ported byte-exact from the Ghidra program `dgf`:
//
//   ScreenEffectDrawDispBufferFeather  @ 0x20a254
//   ScreenEffectDrawDispBufferFeather2 @ 0x20a25c
//   ScreenEffectDrawFocusDepth         @ 0x20a264
//
// These are the "feather" (soft-edge) and "focus depth" screen-effect draws
// of the L7 effects stage (the dispatcher drawEffectAll, 0x1e6394, runs the
// dead ScreenEffect pair + the DispTrainLight tail call per frame). In the
// ARM original the bodies are ABSENT — each symbol is a bare 2-byte Thumb
// stub. Verified byte-for-byte in Ghidra: the region is a table of
// alternating `bx lr` / `nop` stub words (each 4-byte slot = a 2-byte
// `bx lr` + 2-byte `nop` pad), and each of the three entries disassembles
// to exactly ONE instruction (`bx lr` = 0x4770), zero bl targets (no
// callees), zero memory accesses (no globals), no VFP ops:
//
//   20a250  00 20 70 47 70 47 00 bf  70 47 00 bf 70 47 00 bf
//   20a260  70 47 00 bf 70 47 00 bf  70 47 00 bf 2d e9 f0 47
//
//   0020a254: bx lr     <- ScreenEffectDrawDispBufferFeather  (1 insn)
//   0020a25c: bx lr     <- ScreenEffectDrawDispBufferFeather2 (1 insn)
//   0020a264: bx lr     <- ScreenEffectDrawFocusDepth         (1 insn)
//
// The three entries have NO live callers in the ARM port (xrefs:
// symbol-table only) — the dispatcher's live calls go to the adjacent
// non-"Draw" siblings in the same stub table (ScreenEffectDispBufferFeather
// @ 0x20a258, ScreenEffectDispBufferFeather2 @ 0x20a260,
// ScreenEffectFocusDepth @ 0x20a268 — each likewise a 2-byte `bx lr`, each
// called once by drawEffectAll with a single argument r0 =
// *(bgEnvUnit + 0x20 / + 0x24), result discarded). The screen effects are
// unimplemented in this ARM port; the stub is the whole function — the same
// "bx lr, body absent" shape the clean-room stub inventory documents for
// its neighbors.
//
// The byte-exact behavior of `bx lr` is "return, touching nothing" (r0 is
// unmodified — the decompiler reads that as `return param_1`, a no-op
// artifact, not a store). The ports therefore accept the original's
// (H_WIN*, int) parameter pair and ignore it, and EMIT NOTHING: no
// WinAddDB2 command, no TXM packet, no state write. This matches the
// documented no-op precedent in tdb_render.h (txmAddTransPacket /
// winAddTexFlushF) and the clean-room stubs in native_ports.h.
//
// UNBOUND in the host (the screen effects are dead in the ARM port): the
// ports exist for the lock test; the host has no live call site yet. There
// are NO seams to bind — the original has no callees and touches no
// globals, so nothing exists that a host binding could supply.

#pragma once
#include <cstdint>

namespace dgf {
namespace gfx {

// ScreenEffectDrawDispBufferFeather (0x20a254) — the byte-exact port.
// Original: (H_WIN*, int), body = a single `bx lr` (0x20a254): return with
// no side effects; the args are accepted and ignored.
inline void screenEffectDrawDispBufferFeather(uint32_t /*win*/, int /*param*/) {
    // 0x20a254: bx lr — return, touching nothing.
}

// ScreenEffectDrawDispBufferFeather2 (0x20a25c) — the byte-exact port.
// Original: (H_WIN*, int), body = a single `bx lr` (0x20a25c): return with
// no side effects; the args are accepted and ignored.
inline void screenEffectDrawDispBufferFeather2(uint32_t /*win*/, int /*param*/) {
    // 0x20a25c: bx lr — return, touching nothing.
}

// ScreenEffectDrawFocusDepth (0x20a264) — the byte-exact port.
// Original: (H_WIN*, int), body = a single `bx lr` (0x20a264): return with
// no side effects; the args are accepted and ignored.
inline void screenEffectDrawFocusDepth(uint32_t /*win*/, int /*param*/) {
    // 0x20a264: bx lr — return, touching nothing.
}

}  // namespace gfx
}  // namespace dgf
