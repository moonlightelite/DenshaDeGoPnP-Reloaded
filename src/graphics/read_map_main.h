// src/graphics/read_map_main.h — the byte-exact port of readMapMain (0x1e7945),
// the "read the main map" entry point of the map/anim DATA cluster (sibling of
// Map_Read in map_read.h).
//
// The original is a ONE-INSTRUCTION function:
//
//   001e7944: bx lr
//
// (Thumb entry declared as 0x1e7945 = 0x1e7944 | 1; 2 bytes; 1 instruction;
// no literal pool, no callees, no globals, no memory accesses.)
//
// Source of truth: Ghidra program `dgf` — readMapMain @ 0x1e7945.
// The disassembly (GROUND TRUTH) lists exactly one instruction (`bx lr` at
// 0x1e7944, "Total instructions: 1"), and the decompiler independently agrees:
//
//   void readMapMain(void) { return; }
//
// This matches the ARM-port stub already in native_ports.h (0x1e7945
// `_Z11readMapMainv`): "no-op placeholder on the ARM port (2-byte Thumb
// bx lr; body absent); the clean-room stub keeps the original
// signature/behavior of doing nothing."
//
// ── Port ─────────────────────────────────────────────────────────────────────
// The byte-exact port of a single `bx lr` is an empty body: no operations, no
// seams to bind (there is nothing to stand in for — the original touches no
// globals and makes no calls). The lock test (tests/read_map_main_test.cpp)
// pins the ABSENCE of a body: it asserts the exact callable signature and
// that executing it produces no observable side effect, so the no-op
// classification is not silently "implemented" away later.

#pragma once

namespace dgf {

// ── readMapMain (0x1e7945) — the byte-exact port ────────────────────────────
// Original: void readMapMain(void); the whole body is `0x1e7944: bx lr`.
inline void impl_readMapMain() {
    // 0x1e7944: bx lr — return immediately. There is no other instruction.
}

}  // namespace dgf
