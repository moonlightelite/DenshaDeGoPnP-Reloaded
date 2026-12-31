// src/graphics/train_viewer.h — the byte-exact port of trainViewer
// (0x212275), the train-mode debug viewer entry.
//
// Source of truth: Ghidra program `dgf` — trainViewer @ 0x212275 (Thumb; the
// disassembly lists the entry at 0x212274, 1 instruction, 2 bytes of body):
//
//   00212274: bx lr
//
// The ENTIRE function body is the return thunk. There is no state to touch,
// no callee, no literal pool — the body was removed from the shipped binary
// (the decompiler/analysis notes it is reached via testProcess()'s debug
// procID 1, where the call is a harmless no-op). The decompile is simply
// `void trainViewer(void) {}`.
//
// Porting note: "byte-exact" for a 1-instruction thunk is the empty body.
// The port is a no-op function with the original's (void) signature so the
// native_ports.h forwarder (the existing `trainViewer()` stub,
// native_ports.h:210) drops in unchanged at integration. UNBOUND: no seams,
// no host wiring, no CMake changes; the lock test (tests/
// train_viewer_test.cpp) is the only consumer.
#pragma once

#include <cstdint>

namespace dgf {

// ── trainViewer (0x212275) — the byte-exact port ───────────────────────────
inline void impl_trainViewer() {
    // 00212274: bx lr — the whole body. Nothing to do, nothing to store.
}

}  // namespace dgf
