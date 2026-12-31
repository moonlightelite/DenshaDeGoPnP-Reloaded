// src/graphics/free_txm_trans.h — the byte-exact port of freeTxmTrans
// (0x214251), the texture-transfer buffer teardown. If ttrmax (0x6f2af8) is
// positive, it walks the ttrBuff (0x6f2af4) array of 0x12-byte entries
// (stride 0xc) and XfreeN's the per-entry pointer word at +8 for every entry
// that still holds one; then it XfreeN's the array itself (the ttrBuff word
// at 0x6f2af4, passed by ADDRESS).
//
// Source of truth: Ghidra program `dgf` — freeTxmTrans @ 0x214251 (Thumb
// label; the disassembly lists the entry at 0x214250, 22 instructions, body
// to 0x214288, 56 bytes). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   00214250: push {r4,r5,r6,lr}
//   00214252: movw r6, #0x2af4  ┐
//   00214256: movt r6, #0x6f     │ r6 = 0x6f2af4 (ttrBuff) / +4 = ttrmax
//   0021425a: ldr r2, [r6,#0x4]  r2 = ttrmax        (read at ENTRY)
//   0021425c: ldr r4, [r6,#0x0]  r4 = ttrBuff       (read at ENTRY)
//   0021425e: cmp r2, #0x0
//   00214260: it gt
//   00214262: mov.gt r5, #0x0    r5 = 0 (ONLY when ttrmax > 0)
//   00214264: ble 0x0021427c     if ttrmax <= 0, skip to the array free
// ┌─ 00214266: ldr r3, [r4,#0x8]     r3 = *(entry + 8)
// │  00214268: add.w r0, r4, #0x8    r0 = entry + 8 (the XfreeN argument)
// │  0021426c: adds r5, #0x1         i++   (r5 = the loop counter)
// │  0021426e: adds r4, #0xc         entry += 0xc
// │  00214270: cbz r3, 0x00214278    if r3 == 0, skip the free
// │  00214272: bl 0x001ad340         XfreeN(entry + 8)   [r0, the word ADDR]
// │  00214276: ldr r2, [r6,#0x4]     r2 = ttrmax  (RELOAD — only here)
// │  00214278: cmp r5, r2
// └  0021427a: blt 0x00214266        loop while i < r2
//   0021427c: movw r0, #0x2af4  ┐
//   00214280: pop.w {r4,r5,r6,lr}
//   00214284: movt r0, #0x6f     │ r0 = 0x6f2af4 (the ttrBuff GLOBAL itself)
//   00214288: b.w 0x001ad340     XfreeN(&ttrBuff)  [TAIL — the word ADDRESS]
//
// Decompiler output (control flow identical to the disassembly above):
//
//   void freeTxmTrans(void)
//   {
//     if (0 < ttrmax) {
//       int i = 0;
//       int bound = ttrmax;            // r2 — the entry-time value
//       _ttrentry *e = ttrBuff;
//       do {
//         void **w = &e->trans;        // entry + 8
//         i++; e += 0xc;
//         if (*w != 0) {
//           XfreeN(w);
//           bound = ttrmax;            // RELOAD, only on a live free
//         }
//       } while (i < bound);
//     }
//     XfreeN((void **)&ttrBuff);       // the array word itself
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6f2af4  ttrBuff  ptr — the texture-transfer buffer array (Xcalloc'd).
//                            Read ONCE at entry; the ADDRESS of this word is
//                            the final XfreeN argument (the array is freed
//                            and the word nulled).
//   0x6f2af8  ttrmax   s32 — the entry count. Read at entry (the loop gate:
//                            `cmp #0; ble` — strictly positive) and RE-READ
//                            from the global only when an entry pointer is
//                            actually freed (0x214276); the loop bound r2
//                            otherwise keeps the entry-time value.
//
//   The _ttrentry record (0x12 = 3 words, stride 0xc):
//     +0x00  (word 0, unused by this function)
//     +0x04  (word 1, unused by this function)
//     +0x08  trans  ptr — the per-entry texture-transfer pointer; READ as
//                         the free gate and passed BY ADDRESS to XfreeN
//                         (the callee frees it and nulls the word).
//
// ── Callee side-effects (verified against the 0x1ad340 disassembly) ──────────
//   XfreeN(void** p) @ 0x1ad340: void* q = *p; if (q) { free(q); *p = 0; }
//   — frees and nulls *p only when non-zero (the cbz skips the store); the
//   end state is 0 either way. The nulling of each entry's +8 word and of
//   the ttrBuff word itself is a side-effect of this callee — carried by the
//   seam below (host: the real native_ports.h XfreeN; test: a recording
//   fixture). freeTxmTrans's OWN observable work is exactly: the ttrmax/ttrBuff
//   reads, up to ttrmax XfreeN calls on the live entry +8 words (in index
//   order), and the final XfreeN on the ttrBuff word.
//
// ── Porting conventions (matching map_free.h / free_car_event_tbl.h) ─────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * XfreeN is a STATIC function: a SEAM — a bindable function pointer (the
//    map_free.h pattern). The host binds it to the real native_ports.h
//    XfreeN; the byte-exact test binds a recording fixture. An unbound seam
//    is skipped (the original always calls; the bindings are the port's
//    wiring).
//  * ttrBuff / ttrmax are SEAMS: bindable slot pointers. The entry walk
//    operates on the pointer value read from the ttrBuff seam at entry
//    (r4 = ldr [r6,#0]), exactly as the original — the original's final
//    XfreeN(&ttrBuff) therefore becomes XfreeN(seam slot): the ADDRESS of
//    the ttrBuff word, not its value.
//  * Hardening (not in the original, noted): a null ttrmax seam / null
//    ttrBuff word yields a skipped walk instead of a fault; the original
//    always dereferences. The final XfreeN on the ttrBuff word still runs
//    (it is unconditional in the original and a no-op inside XfreeN when
//    the word is null).
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::freeTxmTrans() in native_ports.h:3524 is replaced by a
//  forwarder to impl_freeTxmTrans at integration; the seam is bound there
//  (the real native_ports.h XfreeN, and the session mirrors for the 0x6f2af4
//  ttrBuff / 0x6f2af8 ttrmax pair). Until then the byte-exact test
//  (tests/free_txm_trans_test.cpp) is the only consumer; it supplies a
//  recording fixture for XfreeN and fixture slots for both globals.
#pragma once

#include <cstdint>

namespace dgf {

namespace free_txm_trans_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
// XfreeN(void** p) @ 0x1ad340 — frees and nulls *p when non-zero.
using XfreeNFn = void (*)(void** p);
inline XfreeNFn s_xfreeN = nullptr;                            // 0x1ad340
inline void bindXfreeN(XfreeNFn f) { s_xfreeN = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// 0x6f2af4: the ttrBuff array pointer.
inline void** p_ttrBuff = nullptr;                            // 0x6f2af4
inline void bindTtrBuff(void** p) { p_ttrBuff = p; }

// 0x6f2af8: the ttrmax entry count.
inline int32_t* p_ttrmax = nullptr;                           // 0x6f2af8
inline void bindTtrmax(int32_t* p) { p_ttrmax = p; }

}  // namespace free_txm_trans_detail

// ── freeTxmTrans (0x214251) — the byte-exact port ───────────────────────────
// The original's exact operation sequence: the two entry-time reads, the
// strictly-positive gate, the ttrmax-entry walk (gate on the +8 word, XfreeN
// by address, bound RELOAD only on a live free), and the final XfreeN of the
// ttrBuff word. No parameter: the original reads only process-globals.
inline void impl_freeTxmTrans() {
    namespace ftt = free_txm_trans_detail;

    // 0x21425a: ldr r2,[r6,#4] — r2 = ttrmax (the entry-time value).
    const int32_t maxEntry = ftt::p_ttrmax != nullptr ? *ftt::p_ttrmax : 0;
    // 0x21425c: ldr r4,[r6,#0] — r4 = ttrBuff (the entry-time value).
    char* entry = ftt::p_ttrBuff != nullptr
        ? static_cast<char*>(*ftt::p_ttrBuff)
        : nullptr;

    // 0x21425e-0x214264: cmp r2,#0; ble — the walk runs only when
    // ttrmax is STRICTLY positive (zero and negative both skip).
    if (maxEntry > 0 && entry != nullptr) {
        // 0x214262: mov.gt r5,#0 — the counter (set only in this branch).
        int32_t i = 0;
        // r2 keeps the entry-time bound UNLESS reloaded at 0x214276.
        int32_t bound = maxEntry;

        do {
            // 00214266: ldr r3,[r4,#8] — the +8 word (the free gate).
            void** w = reinterpret_cast<void**>(entry + 8);
            // 00214268: add.w r0,r4,#8 — r0 = entry + 8 (BEFORE the advance).
            // 0021426c: adds r5,#1 — i++.
            // 0021426e: adds r4,#0xc — entry += 0xc.
            ++i;
            entry += 0xc;
            // 00214270: cbz r3 — skip when the +8 word was null;
            // 00214272: bl XfreeN(r0) — the word ADDRESS;
            // 00214276: ldr r2,[r6,#4] — the bound RELOAD (only on a live
            // free — the 0x214270 cbz jumps past it).
            if (*w != nullptr) {
                if (ftt::s_xfreeN) ftt::s_xfreeN(w);
                bound = ftt::p_ttrmax != nullptr ? *ftt::p_ttrmax : 0;
            }
        } while (i < bound);
        // 00214278/0021427a: cmp r5,r2; blt — the counter is compared
        // against the (possibly reloaded) bound each iteration.
    }

    // 0x21427c-0x214288: r0 = 0x6f2af4 (the ttrBuff global ADDRESS);
    // b.w XfreeN — XfreeN(&ttrBuff). UNCONDITIONAL (the ble at 0x214264 and
    // the loop both fall through here).
    if (ftt::s_xfreeN && ftt::p_ttrBuff != nullptr)
        ftt::s_xfreeN(ftt::p_ttrBuff);
}

}  // namespace dgf
