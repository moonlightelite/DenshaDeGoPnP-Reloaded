#pragma once
// ── Destroy_Exammenu (0x1f4811) — Exam menu attach teardown loop ────────────
//
// Byte-exact port of the Exam menu's destroy (Thumb-2, 18 instructions,
// 0x1f4810-0x1f4849; the stub at native_ports.h:3503). Sibling of
// Destroy_Taikenmenu (0x1fe1d9) and Destroy_Intromenu (0x1f6725).
//
// Source of truth: Ghidra program `dgf` — Destroy_Exammenu @ 0x1f4811 (Thumb
// label; the disassembly lists the entry at 0x1f4810). Raw disassembly
// (GROUND TRUTH) verified instruction-by-instruction:
//
//   001f4810: push {r3,r4,r5,r6,r7,lr}
//   001f4812: movw r4, #0x9434  ┐
//   001f4816: movt r4, #0x60    │ r4 = 0x6009434 (attrain table base)
//   001f481a: movw r6, #0xcd80  ┐
//   001f4822: movt r6, #0x6d    │ r6 = 0x6d0cd80 (exam_attach block base)
//   001f481e: add.w r5, r4, #0x3c   r5 = 0x6009470 (sptrain table base)
//   001f4826: mov r7, r5            r7 = 0x6009470 (loop end marker)
//   001f4828: movw r0, #0xcd80  ┐  ┐ loop top
//   001f4832: movt r0, #0x6d    │  │ r0 = 0x6d0cd80 (Free_Attach arg0, FIXED)
//   001f482c: ldr r1, [r4,#0x10] │  │ r1 = *(r4+0x10) (Free_Attach arg1, count)
//   001f482e: str.w r4, [r6,#0x94]│  │ _TP_exam_at = r4 (0x6d0ce14)
//   001f4836: adds r4, #0x14      │  │ r4 += 0x14
//   001f4838: str.w r5, [r6,#0x98]│  │ _TP_exam_sp = r5 (0x6d0ce18)
//   001f483c: bl 0x0021f87c       │  │ Free_Attach(0x6d0cd80, count)
//   001f4840: cmp r4, r7          │  │
//   001f4842: add.w r5, r5, #0xa8 │  │ r5 += 0xa8
//   001f4846: bne 0x001f4828      ┘  ┘ loop while r4 != 0x6009470
//   001f4848: pop {r3,r4,r5,r6,r7,pc}
//
// The loop runs exactly 3 times: r4 walks 0x6009434 -> 0x6009448 -> 0x600945c
// -> 0x6009470 (end), step 0x14; r5 walks 0x6009470 -> 0x6009518 -> 0x60095c0
// -> 0x6009668, step 0xa8.
//
// Decompiler output (a do-while):
//   puVar3 = _T_exam_sptrain; puVar1 = &_T_exam_attrain;
//   do { puVar2 = puVar1+0x14; _TP_exam_at = puVar1; _TP_exam_sp = puVar3;
//        Free_Attach(&exam_attach, *(int*)(puVar1+0x10));
//        puVar3 += 0xa8; puVar1 = puVar2; } while (puVar2 != _T_exam_sptrain);
// (The decompiler's pointer names are its own; the addresses above are ground
// truth. It renders &exam_attach as the fixed first arg, matching the disasm's
// constant r0 = 0x6d0cd80.)
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6009434  _T_exam_attrain — the attrain table (3 elements x 0x14 bytes);
//                                the element count (Free_Attach arg1) at +0x10.
//   0x6009470  _T_exam_sptrain — the sptrain table (3 elements x 0xa8 bytes).
//   0x6d0cd80  exam_attach     — the exam command-attach block (>= 0x9c
//                                bytes); Free_Attach's fixed first arg:
//   0x6d0ce14     _TP_exam_at   — pointer to the current attrain element
//                                 (block + 0x94)
//   0x6d0ce18     _TP_exam_sp   — pointer to the current sptrain element
//                                 (block + 0x98)
//
// ── Behaviour (decompile-verified, disasm-grounded) ─────────────────────────
//   For i in 0..2:
//     _TP_exam_at = &attrain[i]      (0x6009434 + i*0x14)
//     _TP_exam_sp = &sptrain[i]      (0x6009470 + i*0xa8)
//     Free_Attach(&exam_attach, attrain[i].count)
//   The Free_Attach first arg is the FIXED block base 0x6d0cd80 (the same
//   object freed 3 times with per-element counts). Final state: _TP_exam_at =
//   &attrain[2], _TP_exam_sp = &sptrain[2].
//
// ── Callee (verified) ───────────────────────────────────────────────────────
//   Free_Attach @ 0x21f87d (0x21f87c): as in destroy_taikenmenu.h. SEAM here.
//
// ── Porting conventions (matching free_car_event_tbl.h / map_free.h) ─────────
//  * The 32-bit addresses are the audit trail; the BEHAVIOUR is preserved
//    byte-exactly (the 3 Free_Attach calls + the 6 global stores, in order).
//  * Free_Attach is a SEAM; the 5 process-globals (attrain table, sptrain
//    table, exam_attach block, _TP_exam_at, _TP_exam_sp) are SEAMs (bindable
//    slot pointers). An unbound seam is skipped (the original always calls;
//    the bindings are the port's wiring). The loop requires the two table
//    bases (the r4/r5 walks) to be bound; each store/call is guarded on its
//    own seam.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::Destroy_Exammenu() in native_ports.h:3503 is replaced by a
//  forwarder to impl_Destroy_Exammenu at integration; the seams are bound
//  there (the real native_ports.h Free_Attach, and the module mirrors for the
//  5 globals). Until then the byte-exact test (tests/destroy_exammenu_test.cpp)
//  is the only consumer; it supplies a recording fixture for Free_Attach and
//  fixture buffers for the tables + block.
#include <cstdint>

namespace dgf {

namespace destroy_exammenu_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using FreeAttachFn = void (*)(void* attach, int n);   // 0x21f87d Free_Attach
inline FreeAttachFn s_freeAttach = nullptr;
inline void bindFreeAttach(FreeAttachFn f) { s_freeAttach = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline void*  p_examAttrain = nullptr;   // 0x6009434 (3 x 0x14)
inline void*  p_examSptrain = nullptr;   // 0x6009470 (3 x 0xa8)
inline void*  p_examAttach  = nullptr;   // 0x6d0cd80 (&exam_attach, arg0)
inline void** p_examAt      = nullptr;   // 0x6d0ce14 (_TP_exam_at)
inline void** p_examSp      = nullptr;   // 0x6d0ce18 (_TP_exam_sp)

}  // namespace destroy_exammenu_detail

// ── Destroy_Exammenu (0x1f4811) — the byte-exact port ───────────────────────
// No parameter: the original reads/writes only process-globals, so the impl
// takes none (the native_ports.h forwarder calls impl_Destroy_Exammenu()
// as-is). The 3-iteration loop, in the original's address order:
//   do {
//     count = *(r4 + 0x10)            // 001f482c ldr r1,[r4,#0x10]
//     _TP_exam_at = r4                // 001f482e str.w r4,[r6,#0x94]
//     r4 += 0x14                      // 001f4836 adds r4,#0x14
//     _TP_exam_sp = r5                // 001f4838 str.w r5,[r6,#0x98]
//     Free_Attach(&exam_attach, count)  // 001f483c bl, r0 = 0x6d0cd80
//     r5 += 0xa8                      // 001f4842 add.w r5,#0xa8
//   } while (r4 != end)               // 001f4840/46, end = base + 0x3c
inline void impl_Destroy_Exammenu() {
    namespace d = destroy_exammenu_detail;
    if (d::p_examAttrain == nullptr || d::p_examSptrain == nullptr)
        return;
    char* r4 = static_cast<char*>(d::p_examAttrain);
    char* r5 = static_cast<char*>(d::p_examSptrain);
    const char* end = static_cast<const char*>(d::p_examAttrain) + 0x3c;
    do {
        const int count = *reinterpret_cast<const int*>(r4 + 0x10);  // 001f482c
        if (d::p_examAt) *d::p_examAt = r4;                          // 001f482e
        r4 += 0x14;                                                  // 001f4836
        if (d::p_examSp) *d::p_examSp = r5;                          // 001f4838
        if (d::s_freeAttach)                                         // 001f483c
            d::s_freeAttach(d::p_examAttach, count);
        r5 += 0xa8;                                                  // 001f4842
    } while (r4 != end);                                             // 001f4840/46
}

}  // namespace dgf
