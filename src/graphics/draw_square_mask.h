// src/graphics/draw_square_mask.h — the byte-exact port of drawSquareMask
// (0x20e515, Thumb; disasm entry 0x20e514), the 0x1000-span square-mask box
// emitter. It splits the 0x1000-wide span into param_1 equal parts and emits
// one masked box per part: each iteration copies the 0x4c-byte rpsrc template
// into the stack _regpoly, stores -param_2 at word 15 (+0x3c) and the
// pre-increment (param_3 & 0xfff) at word 18 (+0x48), then issues
// entryBox1(nullptr, poly).
//
// Source of truth: Ghidra program `dgf` — drawSquareMask @ 0x20e514
// (29 Thumb instructions, body to 0x20e55e; size 80). Verified against the
// raw disassembly; the decompiler reorders two independent stores, so the
// disassembly order below is the ground truth:
//
//   0020e514: push {r4,r5,r6,r7,r8,lr}
//   0020e518: subs r6, r0, #0x0        r6 = param_1
//   0020e51a: sub  sp, #0x50           frame; poly block = sp+4 (0x4c bytes)
//   0020e51c: ble  0x20e55e            param_1 <= 0 -> return
//   0020e51e: mov  r8, r1              r8 = param_2
//   0020e520: mov.w r0, #0x1000
//   0020e524: mov  r1, r6
//   0020e526: mov  r4, r2              r4 = param_3
//   0020e528: rsb.w r8, r8, #0x0       r8 = -param_2 (computed ONCE, pre-loop)
//   0020e52c: movs r5, #0x0            r5 = i = 0
//   0020e52e: blx  0x17c1c8            r7 = __aeabi_idiv(0x1000, param_1)
//   0020e532: mov  r7, r0              r7 = step
//   loop (0020e534):
//   0020e534: movw r1, #0xcfc          r1 = 0x43cfc0 (the rpsrc template)
//   0020e538: movs r2, #0x4c           size = 0x4c
//   0020e53a: movt r1, #0x43
//   0020e53e: add  r0, sp, #0x4        dst = sp+4 (the poly block)
//   0020e540: blx  0x17bdb8            memcpy(sp+4, rpsrc, 0x4c)
//   0020e544: adds r5, #0x1            i++
//   0020e546: ubfx r3, r4, #0x0, #0xc  r3 = param_3 & 0xfff (PRE-increment)
//   0020e54a: movs r0, #0x0            arg0 = 0 (H_WIN*)
//   0020e54c: add  r1, sp, #0x4        arg1 = sp+4 (the poly block)
//   0020e54e: str.w r8, [sp,#0x40]     poly+0x3c = -param_2
//   0020e552: add  r4, r7              param_3 += step
//   0020e554: str  r3, [sp,#0x4c]      poly+0x48 = param_3_old & 0xfff
//   0020e556: bl   0x1ac054            entryBox1(0, poly)
//   0020e55a: cmp  r5, r6
//   0020e55c: bne  0x20e534            while i != param_1
//   0020e55e: add  sp, #0x50
//   0020e560: pop.w {r4,r5,r6,r7,r8,pc}
//
// The 0x4c-byte _regpoly (19 LE words, the record entryBox1 consumes; the
// same record shape as proc_model_menu.h's RegPoly):
//   w[0..14]  template words (from rpsrc; only w[14] is overwritten below)
//   w[15] +0x3c int  -param_2         (str.w r8, [sp,#0x40]; sp+4+0x3c)
//   w[16] +0x40 template word
//   w[17] +0x44 template word
//   w[18] +0x48 uint param_3 & 0xfff  (str r3, [sp,#0x4c];  sp+4+0x48)
//
// Porting conventions (matching object_exec.h / entry_menu_sprites.h):
//  * The original is a 32-bit ARM binary; what is preserved byte-exactly is
//    the BEHAVIOUR (control flow + the exact sequence of operations and their
//    arguments). The 32-bit offsets live in comments; the host/test build
//    the record with the 64-bit RegPoly struct and the port writes struct
//    MEMBERS (never raw 32-bit offsets).
//  * STATIC functions and process-global data are SEAMS (dsm_detail): the
//    rpsrc template pointer and the entryBox1 function pointer. The host
//    binds the real mirrors; the byte-exact test binds recording fixtures.
//    An unbound entryBox1 is skipped (the original always calls; the binding
//    is the port's wiring) — the field stores run unconditionally, exactly
//    as in the original.
//  * The impl does NOT read the session: the original reads only its three
//    parameters plus the two seams, so the signature matches the original
//    parameter list verbatim (no GameState*).

#pragma once

#include <cstdint>
#include <cstring>

namespace dgf {

namespace dsm_detail {

// The 0x4c-byte _regpoly record (19 words) entryBox1 consumes. A stack block
// in the original (sp+4); the host/test build it with this 64-bit struct.
struct RegPoly {
    uint32_t w[19];
};
static_assert(sizeof(RegPoly) == 0x4c, "_regpoly must be 0x4c bytes");

// rpsrc — the 0x4c-byte template at 0x43cfc0 (Ghidra names it the static
// local `rpsrc` of __drawsq(_regpoly*,int,int); the 19 LE words, verified by
// hexdump):
//   w[0]=0x00232ce1 w[1]=0x00232ce5 w[2]=0x002330b1 w[3]=0x00228f81
//   w[4]=0x00228f85 w[5]=0x00228f89 w[6]=0x00228f8d w[7]=0x00232d19
//   w[8]=0x00232d1d w[9]=0x00232d21 w[10]=0x00232d25 w[11]=0x0022de71
//   w[12]=0x0022de81 w[13]=0x002330b5 w[14]=0x00232d61 w[15]=0x00232d65
//   w[16]=0x00232d69 w[17]=0x00233135 w[18]=0x0023313d
// (32-bit data pointers in the original's memory layout; opaque to this
// port — the template is memcpy'd whole into the record.) The host binds the
// real mirror; the test binds a fixture.
inline const uint32_t* rpsrc = nullptr;

// The verified rpsrc template (the 19 LE words at 0x43cfc0; 32-bit data
// pointers in the original's memory layout, opaque to this port — the
// template is memcpy'd whole into the record). Materialized as a static
// array so the host can bind it in production (the original's binary
// contains this exact block; the words are documented above).
inline const uint32_t k_rpsrc_template[19] = {
    0x00232ce1, 0x00232ce5, 0x002330b1, 0x00228f81,
    0x00228f85, 0x00228f89, 0x00228f8d, 0x00232d19,
    0x00232d1d, 0x00232d21, 0x00232d25, 0x0022de71,
    0x0022de81, 0x002330b5, 0x00232d61, 0x00232d65,
    0x00232d69, 0x00233135, 0x0023313d,
};
inline void bindRpsrcFromTemplate() { rpsrc = k_rpsrc_template; }

// entryBox1(H_WIN*, _regpoly*) @ 0x1ac054 — queues the record into the
// entry1 box pool via entryBox (returns void). The original always calls it
// with a NULL H_WIN here.
using EntryBox1Fn = void (*)(void* hWin, void* regpoly);
inline EntryBox1Fn s_entryBox1 = nullptr;
inline void bindEntryBox1(EntryBox1Fn f) { s_entryBox1 = f; }

}  // namespace dsm_detail

// ============================================================================
// drawSquareMask(int, int, int) @ 0x20e515 (disasm 0x20e514) — the port.
// param_1 = number of box parts (<=0 -> return immediately); param_2 = the
// offset written (negated) to record word 15; param_3 = the running span
// cursor, stepped by 0x1000/param_1 each part (its low 12 bits, captured
// BEFORE the step, go to record word 18).
// ============================================================================
inline void impl_DrawSquareMask(int param_1, int param_2, int param_3) {
    if (0 < param_1) {
        const int r8 = -param_2;                    // 0x20e528 rsb (once)
        const int iVar1 = 0x1000 / param_1;         // 0x20e52e idiv(0x1000, p1)
        int iVar2 = 0;                              // 0x20e52c i = 0
        dsm_detail::RegPoly poly;                   // sp+4 (0x4c bytes)
        if (!dsm_detail::rpsrc) return;  // unbound template: skip the emission
                                          // (unbound fallback; the production host
                                          // binds rpsrc from k_rpsrc_template)
        do {
            std::memcpy(&poly, dsm_detail::rpsrc, 0x4c);  // 0x20e540
            iVar2 = iVar2 + 1;                      // 0x20e544
            const uint32_t local_1c =
                static_cast<uint32_t>(param_3) & 0xfff;   // 0x20e546 ubfx
            poly.w[15] = static_cast<uint32_t>(r8);  // 0x20e54e str [sp,#0x40]
            param_3 = param_3 + iVar1;              // 0x20e552 add
            poly.w[18] = local_1c;                  // 0x20e554 str [sp,#0x4c]
            if (dsm_detail::s_entryBox1)
                dsm_detail::s_entryBox1(nullptr, &poly);  // 0x20e556 bl
        } while (iVar2 != param_1);                 // 0x20e55a/5c
    }
}

// ============================================================================
// The host binding: drawSquareMask(int,int,int) @ 0x20e515 — the function the
// game's code calls. Materializes rpsrc from the verified template when
// unbound, then calls the port. Self-contained in this header (no
// native_ports.h include-order dependencies) so the draw_square_mask test can
// call the real forwarder.
inline void drawSquareMask(int a, int b, int c) {
    if (dsm_detail::rpsrc == nullptr)
        dsm_detail::bindRpsrcFromTemplate();  // materialize the
                                               // verified 19-word template
    impl_DrawSquareMask(a, b, c);
}
}  // namespace dgf
