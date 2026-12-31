#pragma once
// ── Destroy_Taikenmenu (0x1fe1d9) — Taiken (trial) menu attach teardown ─────
//
// Byte-exact port of the Taiken menu's destroy (Thumb-2, 5 instructions,
// 0x1fe1d8-0x1fe1eb; the stub at native_ports.h:1026). Sibling of
// Destroy_Exammenu (0x1f4811) and Destroy_Intromenu (0x1f6725) in the
// menu-destroy family (the proc_*_menu.h ports are the corresponding procs).
//
// Source of truth: Ghidra program `dgf` — Destroy_Taikenmenu @ 0x1fe1d9
// (Thumb label; the disassembly lists the entry at 0x1fe1d8). Raw disassembly
// (GROUND TRUTH) verified instruction-by-instruction:
//
//   001fe1d8: movw r3, #0x1558  ┐
//   001fe1dc: movt r3, #0x6e    │ r3 = 0x6e01558 (taiken_attach block base)
//   001fe1e0: add.w r0, r3, #0x14   r0 = 0x6e01558 + 0x14 = 0x6e0156c (attach)
//   001fe1e4: ldr.w r1, [r3,#0xa4]  r1 = *(0x6e01558 + 0xa4) (sprite count)
//   001fe1e8: b.w 0x0021f87c         tail-call Free_Attach(r0, r1)
//
// Decompiler output (2 statements):
//   Free_Attach((_commandattach *)taiken_attach, taiken_attach._144_4_);
//
// NOTE (decompiler misrender): the decompiler treats `taiken_attach` as a
// POINTER variable and renders the count as a field at +0x144. The
// disassembly is ground truth: 0x6e01558 is the BLOCK base (the struct is
// embedded there, not pointed to). arg0 = block + 0x14 (a direct address, NO
// load) and the count = *(block + 0xa4). Both offsets are relative to the
// block base 0x6e01558. The port follows the disassembly.
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6e01558  taiken_attach — the Taiken menu's command-attach block (>= 0xa8
//                              bytes). Free_Attach is called on block+0x14
//                              (the sprite-slot region: the landed Free_Attach
//                              reads attach+0x8 / +0xc / +0x10+4i) with the
//                              count at block+0xa4.
//
// ── Callee (verified) ───────────────────────────────────────────────────────
//   Free_Attach @ 0x21f87d (0x21f87c): Free_Attach(void* attach, int n) — the
//   sprite-slot release (native_ports.h:3416). It walks n sprite slots
//   pre-incremented from attach+0xc (4-byte handles, +4 each), cancelSprite on
//   each non-null, then cancelSprAttach(attach+0x8) and cancelSprMove(attach
//   +0xc). SEAM here (the host binds the landed Free_Attach; the byte-exact
//   test binds a recording fixture).
//
// ── Porting conventions (matching free_car_event_tbl.h / map_free.h) ─────────
//  * The 32-bit addresses above are the audit trail. What is preserved
//    byte-exactly is the BEHAVIOUR: the one Free_Attach call and its two
//    arguments, computed from the block base (block+0x14, *(block+0xa4)).
//  * Free_Attach is a SEAM: a bindable function pointer. The 0x6e01558 block
//    is a SEAM: a bindable slot pointer (the host binds the real mirror, the
//    test binds a fixture buffer). An unbound seam is skipped (the original
//    always calls; the bindings are the port's wiring).
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::Destroy_Taikenmenu() in native_ports.h:1026 is replaced by a
//  forwarder to impl_Destroy_Taikenmenu at integration; the seams are bound
//  there (the real native_ports.h Free_Attach, and the session/module mirror
//  for the 0x6e01558 block). Until then the byte-exact test
//  (tests/destroy_taikenmenu_test.cpp) is the only consumer; it supplies a
//  recording fixture for Free_Attach and a fixture buffer for the block.
#include <cstdint>

namespace dgf {

namespace destroy_taikenmenu_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using FreeAttachFn = void (*)(void* attach, int n);   // 0x21f87d Free_Attach
inline FreeAttachFn s_freeAttach = nullptr;
inline void bindFreeAttach(FreeAttachFn f) { s_freeAttach = f; }

// ── Global-data seam (bindable slot pointer; 32-bit address in comment) ─────
// 0x6e01558 taiken_attach — the block base. arg0 = base+0x14, count =
// *(base+0xa4).
inline void* p_taikenAttach = nullptr;

}  // namespace destroy_taikenmenu_detail

// ── Destroy_Taikenmenu (0x1fe1d9) — the byte-exact port ─────────────────────
// No parameter: the original reads only the process-global block, so the impl
// takes none (the native_ports.h forwarder calls impl_Destroy_Taikenmenu()
// as-is). The single operation, in the original's address order:
//   Free_Attach(block+0x14, *(block+0xa4))
inline void impl_Destroy_Taikenmenu() {
    namespace d = destroy_taikenmenu_detail;
    if (d::p_taikenAttach == nullptr)
        return;
    char* base = static_cast<char*>(d::p_taikenAttach);
    // 001fe1e0: add.w r0,r3,#0x14 ; 001fe1e4: ldr.w r1,[r3,#0xa4] ;
    // 001fe1e8: b.w Free_Attach
    if (d::s_freeAttach)
        d::s_freeAttach(base + 0x14, *reinterpret_cast<const int*>(base + 0xa4));
}

}  // namespace dgf
