#pragma once
// ── Destroy_Intromenu (0x1f6725) — Intro (movie) menu shade/attach teardown ─
//
// Byte-exact port of the Intro menu's destroy (Thumb-2, 40 instructions,
// 0x1f6724-0x1f6791 + a 2-word literal pool at 0x1f6794-0x1f679b; the stub at
// native_ports.h:5606). Sibling of Destroy_Taikenmenu (0x1fe1d9) and
// Destroy_Exammenu (0x1f4811).
//
// Source of truth: Ghidra program `dgf` — Destroy_Intromenu @ 0x1f6725 (Thumb
// label; the disassembly lists the entry at 0x1f6724). Raw disassembly
// (GROUND TRUTH) verified instruction-by-instruction:
//
//   001f6724: push {r3,r4,r5,r6,r7,lr}
//   001f6726: movw r4, #0xce30  ┐
//   001f672a: movt r4, #0x6d    │ r4 = 0x6d0ce30 (intro state-block base)
//   001f672e: ldr r0, [0x001f6794]  r0 = 0x6de908 (literal: &intro_arr_shade)
//   001f6730: movs r1, #0x2          r1 = 2
//   001f6732: bl 0x0021f8b4           Free_Shade(0x6de908, 2)
//   001f6736: ldr r2, [r4,#0x18]     r2 = *(0x6d0ce48) (DAT_006dce48, idx)
//   001f6738: movw r3, #0xa7b0  ┐
//   001f673c: movt r3, #0x60    │ r3 = 0x600a7b0 (_T_intro_atarrow base)
//   001f6740: ldr r0, [0x001f6798]  r0 = 0x6de874 (literal: intro_arr_attach)
//   001f6742: add.w r2, r2, r2, lsl #2   r2 = r2*5
//   001f6746: add.w r3, r3, r2, lsl #2   r3 = 0x600a7b0 + r2*4 = atarrow+idx*0x14
//   001f674a: ldr.w r1, [r3,#0xcc8]      r1 = *(r3 + 0xcc8) (arr-attach count)
//   001f674e: bl 0x0021f87c              Free_Attach(0x6de874, count)
//   001f6752: ldr r3, [r4,#0x4]     r3 = *(0x6d0ce34) (DAT_006dce34, = cnt)
//   001f6754: ldr r5, [r4,#0x1c]    r5 = *(0x6d0ce4c) (DAT_006dce4c, = start)
//   001f6756: add.w r2, r3, r3, lsl #1   r2 = cnt*3
//   001f675a: mul r5, r5, r3             S = start*cnt
//   001f675e: adds r3, r5, r2            E = S + cnt*3
//   001f6760: cmp r5, r3                 (S vs E)
//   001f6762: bge 0x001f6790             skip loop if S >= E
//   001f6764: add.w r3, r4, #0x4c        r3 = 0x6d0ce7c (nor-attach array base)
//   001f6768: movs r7, #0x94
//   001f676a: mla r7, r7, r5, r3         r7 = 0x94*S + 0x6d0ce7c (nor attach)
//   001f676e: lsls r6, r5, #4            r6 = S*0x10 (at-table byte offset)
//   001f6770: ldr r3, [r4,#0x48]   ┐  ┐ loop top
//   001f6772: mov r0, r7             │  │ r0 = r7 (nor attach)
//   001f6774: adds r5, #0x1          │  │ r5 += 1
//   001f6776: adds r7, #0x94         │  │ r7 += 0x94
//   001f6778: add r3, r6             │  │ r3 = *(0x6d0ce78) + r6 (at-table elem)
//   001f677a: adds r6, #0x10         │  │ r6 += 0x10
//   001f677c: ldr r1, [r3,#0xc]      │  │ r1 = *(r3 + 0xc) (count)
//   001f677e: bl 0x0021f87c          │  │ Free_Attach(r7, count)
//   001f6782: ldr r2, [r4,#0x1c]     │  │
//   001f6784: ldr r3, [r4,#0x4]      │  │
//   001f6786: adds r2, #0x3          │  │ r2 = start+3
//   001f6788: mul r3, r3, r2         │  │ r3 = cnt*(start+3) = E
//   001f678c: cmp r3, r5             │  │ (E vs r5)
//   001f678e: bgt 0x001f6770         ┘  ┘ loop while E > r5
//   001f6790: pop {r3,r4,r5,r6,r7,pc}
//
// Literal pool (0x1f6794-0x1f679b, verified from the raw bytes):
//   0x1f6794: 0x006de908  (Free_Shade arg0 = &intro_arr_shade)
//   0x1f6798: 0x006de874  (arr Free_Attach arg0 = intro_arr_attach)
//
// NOTE (decompiler misrender): the decompiler renders the arr-attach count as
// `*(_T_intro_atarrow + DAT_006dce48*0x14 + 0x10)`, but the disassembly
// (ground truth) is `ldr.w r1, [r3,#0xcc8]` — the element offset is 0xcc8,
// NOT 0x10. The port follows the disassembly. (The 0x14 element stride is
// real: the two add.w's compute idx*5 then +idx*5*4 = idx*20 = idx*0x14.)
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d0ce30  (base) — the intro state block (the disasm uses r4 = this as a
//                       base to reach the fields below; they are independent
//                       globals that happen to be contiguous):
//   0x6d0ce34  DAT_006dce34 — cnt (the nor-attach group size / 3 = loop count)
//   0x6d0ce48  DAT_006dce48 — the at-arrow index (indexes _T_intro_atarrow)
//   0x6d0ce4c  DAT_006dce4c — start (the nor-attach start-index factor)
//   0x6d0ce78  _T_intro_at  — the at-table base (a pointer; the table has
//                             0x10-byte elements, the count at element+0xc)
//   0x6d0ce7c  intro_nor_attach — the nor-attach array base (0x94-byte stride)
//   0x600a7b0  _T_intro_atarrow — the at-arrow table (0x14-byte stride; the
//                                 arr-attach count at element + 0xcc8)
//   0x6de874   intro_arr_attach — the arr command-attach (arr Free_Attach arg0)
//   0x6de908   intro_arr_shade  — the shade array (Free_Shade arg0)
//
// ── Behaviour (decompile-verified, disasm-grounded) ─────────────────────────
//   1. Free_Shade(&intro_arr_shade, 2)
//   2. Free_Attach(intro_arr_attach,
//                  *(_T_intro_atarrow + idx*0x14 + 0xcc8))   // idx = DAT_006dce48
//   3. Let S = start*cnt, E = S + 3*cnt (start = DAT_006dce4c, cnt = DAT_006dce34).
//      If S < E, loop N = E - S = 3*cnt times; for i in 0..N-1 (idx_i = S+i):
//        attach = intro_nor_attach + idx_i*0x94
//        count  = *(_T_intro_at + idx_i*0x10 + 0xc)
//        Free_Attach(attach, count)
//
// ── Callees (verified) ──────────────────────────────────────────────────────
//   Free_Shade @ 0x21f8b4 (0x21f8b5): Free_Shade(void* shadeArr, int n) — the
//   shade release. SEAM here (the host binds the landed Free_Shade; the
//   byte-exact test binds a recording fixture).
//   Free_Attach @ 0x21f87d (0x21f87c): as in destroy_taikenmenu.h. SEAM here.
//
// ── Porting conventions (matching free_car_event_tbl.h / map_free.h) ─────────
//  * The 32-bit addresses are the audit trail; the BEHAVIOUR is preserved
//    byte-exactly (the Free_Shade call, the arr Free_Attach call, and the
//    N-iteration nor Free_Attach loop, in order, with exact arguments).
//  * Free_Shade and Free_Attach are SEAMs; the 8 process-globals are SEAMs
//    (bindable slot pointers). Each operation is guarded on the function seam
//    and on every data seam it DEREFERENCES or uses as a pointer-arithmetic
//    base (to keep the port safe when unbound; the original always calls, the
//    bindings are the port's wiring). The pointer-arithmetic bases
//    (p_T_introAtArrow, p_introNorAttach, p_introAtBase) must be bound or the
//    arithmetic on a null base would be UB.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::Destroy_Intromenu() in native_ports.h:5606 is replaced by a
//  forwarder to impl_Destroy_Intromenu at integration; the seams are bound
//  there (the real native_ports.h Free_Shade/Free_Attach, and the module
//  mirrors for the 8 globals). Until then the byte-exact test
//  (tests/destroy_intromenu_test.cpp) is the only consumer; it supplies
//  recording fixtures for both callees and fixture buffers for the tables.
#include <cstdint>

namespace dgf {

namespace destroy_intromenu_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using FreeShadeFn  = void (*)(void* shadeArr, int n);  // 0x21f8b5 Free_Shade
using FreeAttachFn = void (*)(void* attach, int n);    // 0x21f87d Free_Attach
inline FreeShadeFn  s_freeShade  = nullptr;
inline FreeAttachFn s_freeAttach = nullptr;
inline void bindFreeShade(FreeShadeFn f)  { s_freeShade = f; }
inline void bindFreeAttach(FreeAttachFn f) { s_freeAttach = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline void* p_introArrShade   = nullptr;   // 0x6de908 (Free_Shade arg0)
inline void* p_introArrAttach  = nullptr;   // 0x6de874 (arr Free_Attach arg0)
inline void* p_T_introAtArrow  = nullptr;   // 0x600a7b0 (at-arrow table base)
inline int*  p_introAtArrowIdx = nullptr;   // 0x6d0ce48 (DAT_006dce48, idx)
inline int*  p_introCnt        = nullptr;   // 0x6d0ce34 (DAT_006dce34, cnt)
inline int*  p_introStart      = nullptr;   // 0x6d0ce4c (DAT_006dce4c, start)
inline void* p_introNorAttach  = nullptr;   // 0x6d0ce7c (nor-attach array base)
inline void* p_introAtBase     = nullptr;   // 0x6d0ce78 (_T_intro_at table base)

}  // namespace destroy_intromenu_detail

// ── Destroy_Intromenu (0x1f6725) — the byte-exact port ──────────────────────
// No parameter: the original reads only process-globals, so the impl takes
// none (the native_ports.h forwarder calls impl_Destroy_Intromenu() as-is).
// The three operations, in the original's address order:
inline void impl_Destroy_Intromenu() {
    namespace d = destroy_intromenu_detail;

    // 001f672e/30/32: ldr r0,[0x1f6794]=0x6de908; movs r1,#2; bl Free_Shade
    if (d::s_freeShade)
        d::s_freeShade(d::p_introArrShade, 2);

    // 001f6736: r2 = DAT_006dce48 ; 001f6742: r2 = r2*5 ; 001f6746: r3 =
    // 0x600a7b0 + r2*4 = atarrow + idx*0x14 ; 001f674a: r1 = *(r3+0xcc8) ;
    // 001f674e: bl Free_Attach(0x6de874, r1)
    if (d::s_freeAttach && d::p_T_introAtArrow != nullptr &&
        d::p_introAtArrowIdx != nullptr) {
        const int idx = *d::p_introAtArrowIdx;
        char* at = static_cast<char*>(d::p_T_introAtArrow) + idx * 0x14;
        d::s_freeAttach(d::p_introArrAttach,
                        *reinterpret_cast<const int*>(at + 0xcc8));
    }

    // 001f6752: cnt = DAT_006dce34 ; 001f6754: start = DAT_006dce4c ;
    // 001f675a: S = start*cnt ; 001f675e: E = S + cnt*3 ; 001f6760/62: if S<E
    if (d::s_freeAttach && d::p_introCnt != nullptr &&
        d::p_introStart != nullptr && d::p_introNorAttach != nullptr &&
        d::p_introAtBase != nullptr) {
        const int cnt = *d::p_introCnt;
        const int start = *d::p_introStart;
        const int S = start * cnt;
        const int E = S + cnt * 3;
        if (S < E) {
            char* nor = static_cast<char*>(d::p_introNorAttach) + S * 0x94;
            char* at = static_cast<char*>(d::p_introAtBase) + S * 0x10;
            for (int i = 0; i < cnt * 3; ++i) {
                // 001f677c: r1 = *(r3+0xc) ; 001f677e: bl Free_Attach(r7, r1)
                d::s_freeAttach(nor, *reinterpret_cast<const int*>(at + 0xc));
                nor += 0x94;   // 001f6776
                at += 0x10;    // 001f677a
            }
        }
    }
}

}  // namespace dgf
