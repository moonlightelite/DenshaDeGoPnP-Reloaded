// src/graphics/free_se_all.h — the byte-exact port of freeSeAll (0x20d505),
// the full SE (sound-event) slot release. It tears down all 8 SE slots: for
// each slot it keys off every voice bound to it, frees the slot's data buffers
// (two candidate pointers, selected by a flag), resets the slot's flag fields
// to 0xFFFFFFFF, and frees + flags the slot's main pointer.
//
// Source of truth: Ghidra program `dgf` — freeSeAll @ 0x20d505 (Thumb label;
// the disassembly lists the entry at 0x20d504, 52 instructions, code
// 0x20d504-0x20d59b, literal pool at 0x20d59c). Raw disassembly (GROUND
// TRUTH) verified instruction-by-instruction:
//
//   0020d504: push {r3,r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   0020d508: movs r5, #0x0          r5 = 0        (outer slot index i, 0..7)
//   0020d50a: ldr  r7, [0x20d59c]    r7 = 0x6ec0a4 (literal; the loaded base =
//                                                semem+0xc; semem @ 0x6ec098)
//   0020d50c: mov  r10, r5           r10 = 0
//   0020d50e: mov.w r8, #0xffffffff  r8 = 0xFFFFFFFF
//   0020d512: sub.w r9,  r7, #0x19c  r9  = r7 - 0x19c
//   0020d516: sub.w r11, r7, #0x194  r11 = r7 - 0x194
//   0020d51a: sub.w r6,  r7, #0xcc   r6  = r7 - 0xcc = 0x6ebfd8 (sechan base)
// LOOP_TOP:  0020d51e
//   0020d51e: ldr.w r3, [r11,#-0x8]  r3 = freeA = *(slot - 0x19c)
//   0020d522: cbz  r3, 0x20d56a      if (freeA == 0) skip Part A -> Part B
//   0020d524: movs r4, #0x0          r4 = 0        (voice index v)
//   0020d526: b    0x20d52e
// KEYOFF_INC:0020d528
//   0020d528: adds r4, #0x1          v++
//   0020d52a: cmp  r4, #0x18
//   0020d52c: beq  0x20d542          if (v == 0x18) exit keyoff
// KEYOFF_TOP:0020d52e
//   0020d52e: ldr.w r3, [r6,r4,lsl #3]  r3 = sechan[v] = *(sechanBase + v*8)
//   0020d532: cmp  r5, r3
//   0020d534: bne  0x20d528          if (i != sechan[v]) v++ (no keyoff)
//   0020d536: mov  r0, r4            r0 = v
//   0020d538: adds r4, #0x1          v++
//   0020d53a: bl   0x0020ccb8        SeManVoiceKeyOff(v)
//   0020d53e: cmp  r4, #0x18
//   0020d540: bne  0x20d52e          if (v != 0x18) next voice
// AFTER_KEY: 0020d542
//   0020d542: ldr.w r3, [r11,#-0x18] r3 = flag1 = *(slot - 0x1ac)
//   0020d546: adds r3, #0x1
//   0020d548: beq  0x20d556          if (flag1 == 0xFFFFFFFF) skip the free
//   0020d54a: ldr.w r3, [r11,#-0x14] r3 = flag2 = *(slot - 0x1a8)
//   0020d54e: cbnz r3, 0x20d594      if (flag2 != 0) -> free freeB
//   0020d550: mov  r0, r9            r0 = slot - 0x19c (freeA slot addr)
//   0020d552: bl   0x001ad340        XfreeN(freeA)
//   0020d556: str.w r8, [r11,#-0x18] flag1  = 0xFFFFFFFF  (slot - 0x1ac)
//   0020d55a: str.w r8, [r11,#-0x10] field3 = 0xFFFFFFFF  (slot - 0x1a4)
//   0020d55e: str.w r10,[r9,#0x8]    freeB  = 0            (slot - 0x194)
//   0020d562: str.w r10,[r11,#-0x8]  freeA  = 0            (slot - 0x19c)
//   0020d566: str.w r10,[r11,#-0x4]  other  = 0            (slot - 0x198)
// PART_B:    0020d56a
//   0020d56a: ldr  r3, [r7,#0x0]     r3 = ptr = *(slot + 0x00)
//   0020d56c: cbz  r3, 0x20d580      if (ptr == 0) skip the Part B free
//   0020d56e: mov  r0, r7            r0 = slot (ptr slot addr)
//   0020d570: bl   0x001ad340        XfreeN(ptr)
//   0020d574: str.w r8, [r7,#-0xc]   *(slot - 0xc) = 0xFFFFFFFF
//   0020d578: str.w r8, [r7,#-0x8]   *(slot - 0x8) = 0xFFFFFFFF
//   0020d57c: str.w r8, [r7,#-0x4]   *(slot - 0x4) = 0xFFFFFFFF
// ADVANCE:   0020d580
//   0020d580: adds r5, #0x1          i++
//   0020d582: adds r7, #0x10         r7 += 0x10   (next slot)
//   0020d584: cmp  r5, #0x8
//   0020d586: add.w r9,  r9,  #0x1c
//   0020d58a: add.w r11, r11, #0x1c
//   0020d58e: bne  0x20d51e          if (i != 8) next slot
//   0020d590: pop.w {r3,...,pc}
// FREE_B:    0020d594
//   0020d594: mov  r0, r11           r0 = slot - 0x194 (freeB slot addr)
//   0020d596: bl   0x001ad340        XfreeN(freeB)
//   0020d59a: b    0x20d556          -> the 5 stores
//
// Decompiled (control flow identical; the inner keyoff loop reduces to the
// plain form):
//
//   for (i = 0; i < 8; i++) {
//     if (freeA(i) != 0) {
//       for (v = 0; v < 0x18; v++)
//         if (sechan[v] == i) SeManVoiceKeyOff(v);
//       if (flag1(i) != 0xFFFFFFFF) {
//         if (flag2(i) == 0) XfreeN(&freeA(i));
//         else               XfreeN(&freeB(i));
//       }
//       flag1(i) = field3(i) = 0xFFFFFFFF;
//       freeB(i) = freeA(i) = other(i) = 0;
//     }
//     if (ptr(i) != 0) {
//       XfreeN(&ptr(i));
//       b(i-0xc) = b(i-0x8) = b(i-0x4) = 0xFFFFFFFF;   // the 3 words before ptr
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified; TWO STRIDES) ──────────────
// The loaded base (r7 for slot 0) = 0x6ec0a4 (the literal at 0x20d59c) =
// semem + 0xc, where `semem` is the Ghidra symbol at 0x6ec098. The three
// registers walk the slots at DIFFERENT strides (the ADVANCE block does
// `r7 += 0x10; r9 += 0x1c; r11 += 0x1c`):
//   r7  = base + i*0x10   the slot base — the `ptr` lives here (Part B)
//   r9  = base - 0x19c + i*0x1c   the freeA slot (Part A)
//   r11 = base - 0x194 + i*0x1c   the freeB slot (Part A)
//
//   Part A (only when freeA != 0), as BYTE offsets from r11 (= base-0x194+i*0x1c):
//     -0x18   flag1    int32 — read: != 0xFFFFFFFF gates the buffer free;
//                              written 0xFFFFFFFF
//     -0x14   flag2    int32 — read: == 0 -> free freeA, else free freeB
//     -0x10   field3   int32 — written 0xFFFFFFFF (never read here)
//     -0x08   freeA    ptr32 — read: != 0 makes the slot "active" (the Part A
//                              gate); XfreeN'd (at r9) when flag2==0; written 0
//     -0x04   other    ptr32 — written 0 (never read here)
//      0x00   freeB    ptr32 — XfreeN'd (at r11) when flag2!=0; written 0
//   Part B (unconditional per slot), as BYTE offsets from r7 (= base + i*0x10):
//      0x00   ptr     ptr32 — read: != 0 -> XfreeN'd (at r7; frees + nulls)
//     -0x0c/-0x08/-0x04  three int32 — written 0xFFFFFFFF (the first 3 words
//                              of the 0x10-byte semem row at 0x6ec098 + i*0x10;
//                              freeSeMem 0x20d4e1 nulls the same 3 words,
//                              freeSeAll additionally frees ptr)
//   sechan (fixed, not per-slot): base 0x6ebfd8 (= loaded base - 0xcc), 24
//     entries, STRIDE 8; sechan[v] = *(sechanBase + v*8) = the SE slot index
//     bound to voice v (the keyoff loop compares it against i).
//
// The 0x1c Part A stride (vs the 0x10 slot stride) is what keeps adjacent
// slots' Part A fields 4 bytes apart; the naive single-stride reading would
// overlap them.
//
// ── Callee side-effects (verified against their disassembly) ─────────────────
//   XfreeN @ 0x1ad340:  void XfreeN(void** p) { void* q = *p;
//                        if (q) { free(q); *p = 0; } }   // frees + nulls
//   SeManVoiceKeyOff @ 0x20ccb8: keys off one SE voice (the original's
//                        sound-engine voice-keyoff; no observable state the
//                        port models).
// The free + null of each buffer/ptr is the XfreeN callee's side-effect —
// carried by the seam (host: the real native_ports.h XfreeN; test: a recording
// fixture that leaves the field untouched so the impl's own stores are the only
// writes). The port body performs no other stores, keeping the sequence exact.
//
// ── Porting conventions (matching free_car_event_tbl.h / map_free.h) ─────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * XfreeN / SeManVoiceKeyOff are STATIC functions: SEAMS — bindable function
//    pointers. The host binds them to the real native_ports.h / sound targets;
//    the byte-exact test binds recording fixtures. An unbound seam is skipped.
//  * The SE state is one process-global region: the SEAM p_seBase (uint8_t*)
//    bound to the loaded base 0x6ec0a4; every field address is derived from it
//    (slot = p_seBase + i*0x10, sechanBase = p_seBase - 0xcc). The host binds
//    it to the real region; the test binds it to a fixture buffer.
//
// ── UNBOUND in the host (not live teardown) ─────────────────────────────────
//  The stub dgf::freeSeAll() in native_ports.h:6195 is replaced by a forwarder
//  to impl_freeSeAll at integration; the seams are bound there (the real
//  native_ports.h XfreeN, the sound-engine SeManVoiceKeyOff, and the SE region
//  mirror). Until then the byte-exact test (tests/free_se_all_test.cpp) is the
//  only consumer; it supplies recording fixtures for every seam.
#pragma once

#include <cstdint>

namespace dgf {

namespace free_se_all_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using XfreeNFn = void (*)(void**);                  // 0x1ad341 XfreeN(void**)
inline XfreeNFn s_xfreeN = nullptr;
inline void bindXfreeN(XfreeNFn f) { s_xfreeN = f; }

using VoiceKeyOffFn = void (*)(int32_t);            // 0x20ccb9 SeManVoiceKeyOff(int)
inline VoiceKeyOffFn s_seManVoiceKeyOff = nullptr;
inline void bindSeManVoiceKeyOff(VoiceKeyOffFn f) { s_seManVoiceKeyOff = f; }

// ── Global-data seam (bindable base pointer; 32-bit address in comment) ─────
// The loaded base (0x20d50a ldr r7,[0x20d59c] = 0x6ec0a4 = semem+0xc). All
// field addresses derive from it: slot i = p_seBase + i*0x10, and
// sechanBase = p_seBase - 0xcc (0x6ebfd8).
inline uint8_t* p_seBase = nullptr;                 // 0x6ec0a4
inline void bindSeBase(uint8_t* p) { p_seBase = p; }

}  // namespace free_se_all_detail

// ── freeSeAll (0x20d505) — the byte-exact port ──────────────────────────────
// The operations in the ORIGINAL's address order. No parameter: the original
// reads only process-globals (never the session), so the impl takes none (the
// native_ports.h forwarder calls impl_freeSeAll() as-is).
inline void impl_freeSeAll() {
    namespace d = free_se_all_detail;
    if (!d::p_seBase) return;
    uint8_t* const base = d::p_seBase;              // 0x6ec0a4 (slot 0's r7)
    const uint8_t* const sechanBase = base - 0xcc;  // 0x6ebfd8

    for (int i = 0; i < 8; i++) {
        // r7 = base + i*0x10 (the slot base; the ptr lives here, stride 0x10).
        uint8_t* const slot = base + i * 0x10;
        // r11 = base - 0x194 + i*0x1c, r9 = base - 0x19c + i*0x1c. The Part A
        // field references advance at STRIDE 0x1c (NOT the slot's 0x10): the
        // ADVANCE block does `r7 += 0x10; r9 += 0x1c; r11 += 0x1c`.
        uint8_t* const a11 = base - 0x194 + i * 0x1c;
        uint8_t* const a9  = base - 0x19c + i * 0x1c;

        // 0020d51e/0020d522: freeA = *(r11 - 0x8) = *(r9); if 0, skip Part A.
        const int32_t freeA = *reinterpret_cast<const int32_t*>(a11 - 0x8);
        if (freeA != 0) {
            // Keyoff loop (0x20d524-0x20d540): for each voice v, if
            // sechan[v] == i, key it off. sechan[v] = *(sechanBase + v*8).
            for (int v = 0; v < 0x18; v++) {
                const int32_t s = *reinterpret_cast<const int32_t*>(sechanBase + v * 8u);
                if (s == i && d::s_seManVoiceKeyOff) d::s_seManVoiceKeyOff(v);
            }
            // 0020d542/0020d546/0020d548: flag1 = *(r11 - 0x18); if
            // (flag1 == 0xFFFFFFFF) skip the buffer free.
            const int32_t flag1 = *reinterpret_cast<const int32_t*>(a11 - 0x18);
            if (flag1 != static_cast<int32_t>(0xFFFFFFFFu)) {
                // 0020d54a/0020d54e: flag2 = *(r11 - 0x14); selects the buffer.
                const int32_t flag2 = *reinterpret_cast<const int32_t*>(a11 - 0x14);
                if (flag2 == 0) {
                    // 0020d550/0020d552: XfreeN(r9) — the freeA slot.
                    if (d::s_xfreeN) d::s_xfreeN(reinterpret_cast<void**>(a9));
                } else {
                    // 0020d594/0020d596: XfreeN(r11) — the freeB slot.
                    if (d::s_xfreeN) d::s_xfreeN(reinterpret_cast<void**>(a11));
                }
            }
            // The 5 stores (0x20d556-0x20d566), in the original's order:
            *reinterpret_cast<uint32_t*>(a11 - 0x18) = 0xFFFFFFFFu;  // flag1
            *reinterpret_cast<uint32_t*>(a11 - 0x10) = 0xFFFFFFFFu;  // field3
            *reinterpret_cast<uint32_t*>(a9 + 0x8) = 0u;             // freeB (= r11)
            *reinterpret_cast<uint32_t*>(a11 - 0x8) = 0u;            // freeA (= r9)
            *reinterpret_cast<uint32_t*>(a11 - 0x4) = 0u;            // other
        }

        // Part B (0x20d56a-0x20d57c), unconditional per slot (the ptr lives at
        // the slot base, stride 0x10):
        // 0020d56a/0020d56c: ptr = *(r7); if (ptr == 0) skip.
        const int32_t ptr = *reinterpret_cast<const int32_t*>(slot + 0x0);
        if (ptr != 0) {
            // 0020d56e/0020d570: XfreeN(r7) — the ptr slot.
            if (d::s_xfreeN) d::s_xfreeN(reinterpret_cast<void**>(slot));
            // 0020d574/0020d578/0020d57c: the 3 words before ptr -> 0xFFFFFFFF.
            *reinterpret_cast<uint32_t*>(slot - 0xc) = 0xFFFFFFFFu;
            *reinterpret_cast<uint32_t*>(slot - 0x8) = 0xFFFFFFFFu;
            *reinterpret_cast<uint32_t*>(slot - 0x4) = 0xFFFFFFFFu;
        }
    }
}

}  // namespace dgf
