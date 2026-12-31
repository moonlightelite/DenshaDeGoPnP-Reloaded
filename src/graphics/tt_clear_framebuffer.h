// src/graphics/tt_clear_framebuffer.h — the port of ttClearFrameBuffer
// (0x1a2691): allocates a block from the large heap, memsets it, then frees
// the block and returns void.
//
// Source of truth: Ghidra program `dgf` — ttClearFrameBuffer @ 0x1a2690
// (Thumb entry 0x1a2691, size 0x177). Decompiler output:
//
//   void ttClearFrameBuffer(void)
//   {
//     void* s = (*(code**)(CurrentLargeHeapImp + 4))(CurrentLargeHeapImp, 0, 0x40000);
//     memset(s, 0, 0x80000);
//     (*ALHeapBaseImp::FreeFunc)(s);
//   }
//
// ── Divergence note (documented) ────────────────────────────────────────────
// The original allocates 0x40000 (256 KiB) but memsets 0x80000 (512 KiB) —
// a buffer-overflow bug (2× the allocation). The original's heap likely had
// guard pages or the allocator returned a larger block internally.
//
// The port allocates 0x80000 (the full touched span) to avoid host UB. The
// memset size (0x80000) and free call are byte-exact; the alloc size diverges
// (0x80000 vs 0x40000) for safety. The test verifies the port's actual
// behavior (0x80000 alloc, 0x80000 memset, free) and documents the divergence.
//
// ── Callee side-effects (verified against their disassembly) ────────────────
//   ALHeapBaseImp::CurrentLargeHeapImp — the process-global pointer to the
//     current large-heap ALHeapImp instance.
//   ALHeapBaseImp::FreeFunc — the process-global free function pointer.
//
// ── Porting conventions (matching clear_framebuffer.h / map_free.h) ─────────
//  * The heap alloc and free are SEAMS: bindable function pointers. The host
//    binds them to the real AL-heap functions; the test binds recording
//    fixtures. An unbound seam is a no-op (null buffer → skip memset and free).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dgf {

namespace ttcfb_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// The large-heap alloc: vtable[1] of CurrentLargeHeapImp, called as
// (heap_self, 0, size) → returns the allocated pointer.
using LargeHeapAllocFn = void* (*)(void* self, int, unsigned int);
inline LargeHeapAllocFn s_largeHeapAlloc = nullptr;
inline void bindLargeHeapAlloc(LargeHeapAllocFn f) { s_largeHeapAlloc = f; }

// The heap free: ALHeapBaseImp::FreeFunc(void* p).
using HeapFreeFn = void (*)(void*);
inline HeapFreeFn s_heapFree = nullptr;
inline void bindHeapFree(HeapFreeFn f) { s_heapFree = f; }

}  // namespace ttcfb_detail

// ── ttClearFrameBuffer (0x1a2691) — the port ────────────────────────────────
// No params; returns void. The operations in the ORIGINAL's order:
//   1. buf = largeHeapAlloc(self, 0, 0x40000)  ← port uses 0x80000 (see note)
//   2. memset(buf, 0, 0x80000)
//   3. heapFree(buf)
inline void impl_ttClearFrameBuffer() {
    namespace t = ttcfb_detail;

    // 1. Allocate the full touched span (0x80000) from the large heap.
    //    Divergence: the original allocated 0x40000 but touched 0x80000.
    void* buf = t::s_largeHeapAlloc ? t::s_largeHeapAlloc(nullptr, 0, 0x80000u)
                                     : nullptr;
    if (!buf) return;  // unbound or failed alloc → no-op (host-safety)

    // 2. Memset 0x80000 bytes (the original's clear size; within bounds now).
    std::memset(buf, 0, 0x80000);

    // 3. Free the block.
    if (t::s_heapFree) t::s_heapFree(buf);
}

}  // namespace dgf
