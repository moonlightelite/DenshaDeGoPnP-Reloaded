// src/graphics/tr_init_rot_matrix.h — the byte-exact port of trInitRotMatrix
// (0x2091e9), the render/view-init cluster's rotation-matrix initializer.
//
// Source of truth: Ghidra program `dgf` — trInitRotMatrix @ 0x2091e9 (Thumb;
// the disassembly lists the entry at 0x2091e8, 1 instruction, 2 bytes):
//
//   002091e8: bx lr
//
// The body is ABSENT in the ARM original — the symbol is a bare 2-byte stub,
// the same "bx lr, body absent" shape the clean-room stub inventory documents
// for its neighbors (_openprocess @ 0x1efbe1, ScreenEffectDispBufferFeather
// @ 0x20a259, ...). Verified against the disassembly: zero bl targets (no
// callees), zero memory accesses (no globals), no VFP ops. The task hint's
// sin/cos concern is moot: the function never touches the sine table
// (sin_table.h) or any rotation state — there is no matrix to initialize in
// the ARM port, so the stub is the whole function.
//
// The byte-exact behavior of `bx lr` is "return, touching nothing." The port
// is therefore an empty body — exactly what the clean-room stub in
// native_ports.h:174 already does (the forwarder keeps the original
// signature/behavior of doing nothing). The lock test
// (tests/tr_init_rot_matrix_test.cpp) locks the call shape and the
// no-side-effect contract.
//
// UNBOUND in the host (not a live renderer yet): the stub forwarder in
// native_ports.h:174 is replaced by a call to impl_trInitRotMatrix at
// integration. There are NO seams to bind — the original has no callees and
// touches no globals, so nothing exists that a host binding could supply.

#pragma once

namespace dgf {

// trInitRotMatrix (0x2091e9) — the byte-exact port.
// Original: void trInitRotMatrix(). Body = a single `bx lr` (0x2091e8):
// return with no side effects.
inline void impl_trInitRotMatrix() {
    // 0x2091e8: bx lr — return, touching nothing.
}

}  // namespace dgf
