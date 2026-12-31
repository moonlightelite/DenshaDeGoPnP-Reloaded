// src/graphics/allmenu_arrow_moveloop.h — the byte-exact port of
// Allmenu_Arrow_Moveloop (0x21f661), the all-menu arrow per-frame move loop:
// it branches on (short)field_28 % 24:
//   * == 12 ("arrived" frame): writes FLOATS to the FIRST word of both
//     command items — *(item1) = (float)(yoff - 30), *(item2) =
//     (float)(yoff + 30) — via vcvt.f32.s32 (round-to-nearest-even).
//   * != 12: only when (field_28 & 7) == 0 (frame step) does it write both
//     items: +0x34 = field_28 & 7, +0x28 = param_2 + xoff, +0x24 = yoff.
//     Otherwise (a non-step frame) it does NOTHING (no MMenu_Gettop either).
//
// Source of truth: Ghidra program `dgf` — Allmenu_Arrow_Moveloop @ 0x21f661
// (Thumb; the disassembly lists the entry at 0x21f660, 83 instructions,
// body to 0x21f764; the literal pool at 0x21f768 is part of the function).
// Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   0021f660: ldrh r2, [r0,#0x1c]      r2 = (ushort)m[0x1c..0x1d] (field_28)
//   0021f662: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   0021f666: movw r4, #0xaaab  ┐
//   0021f66a: movt r4, #0x2aaa  ┘ r4 = 0x2aaaaaab (magic for /24)
//   0021f66e: mov r7, r1               r7 = param_2 (x delta)
//   0021f670: sub sp, #0xc
//   0021f672: mov r5, r0               r5 = param
//   0021f674: sxth r3, r2              r3 = (short)field_28
//   0021f676: smull r1, r4, r4, r3  ┐
//   0021f67a: asrs r6, r3, #0x1f    │
//   0021f67c: rsb r4, r6, r4, asr #0x2 │
//   0021f680: add.w r4, r4, r4, lsl #1 │
//   0021f684: sub.w r3, r3, r4, lsl #3 │ r3 = (short)(field_28 % 24),
//   0021f688: sxth r3, r3          ┘ truncating (C % semantics)
//   0021f68a: cmp r3, #0xc
//   0021f68c: beq 0x0021f704         mod == 12 -> branch B (floats)
//   ; ── branch A (mod != 12) ──
//   0021f68e: ands r4, r2, #0x7        r4 = field_28 & 7
//   0021f692: bne 0x0021f6fe           (field_28 & 7) != 0 -> return (NO-OP)
//   0021f694: bl 0x00219c44            top = MMenu_Gettop(param)
//   0021f698: ldrsh.w lr, [r5,#0x0]    lr = (short)type
//   0021f69c: movw r1, #0x6918         r1 low16 (movt at 0x21f6a4)
//   0021f6a0: ldrsh.w r5, [r5,#0xa]    r5 = (short)sel_index
//   0021f6a4: movt r1, #0x61           r1 = 0x616918 (menu_entrytable base)
//   0021f6a8: ldr r6, [0x0021f768]    r6 = [literal pool] = 0x6f32f0
//   0021f6aa: movw r3, #0x53e0  ┐
//   0021f6ae: movt r3, #0x6f    ┘ r3 = 0x6f053e0 (pmenufunc block base)
//   0021f6b2: movs r2, #0x94           r2 = 0x94 (row stride)
//   0021f6b4: str r5, [sp,#0x4]        [sp+4] = sel_index (spilled)
//   0021f6b6: ldr.w r5, [r1,lr,lsl #3] r5 = menu_entrytable[type] (entry)
//   0021f6ba: ldr.w r9, [r3,#0x4a0]    r9 = [0x6f05880] (pmenufunc0.xMul)
//   0021f6be: ldr.w r8, [r3,#0x498]    r8 = [0x6f05878] (pmenufunc0.xAdd)
//   0021f6c2: ldr.w r12, [r3,#0x49c]   r12 = [0x6f0587c] (pmenufunc0.yMul)
//   0021f6c6: mla r11, r2, r5, r6      r11 = command_attach + 0x94*entry
//   0021f6ca: ldr r5, [sp,#0x4]        r5 = sel_index
//   0021f6cc: ldr.w r10, [r3,#0x494]   r10 = [0x6f05874] (pmenufunc0.yAdd)
//   0021f6d0: add.w r9, r9, #0x38      r9 = xMul + 0x38 (step)
//   0021f6d4: subs r3, r5, r0          r3 = sel_index - top
//   0021f6d6: subs r0, r0, r5          r0 = top - sel_index
//   0021f6d8: mla r9, r9, r3, r8       off = (sel-top)*step + xAdd
//   0021f6dc: ldr.w r3, [r11,#0xc]     r3 = item1 = row[entry] + 0xc
//   0021f6e0: mla r0, r12, r0, r10     yoff = (top-sel)*yMul + yAdd
//   0021f6e4: str r4, [r3,#0x34]       *(item1 + 0x34) = field_28 & 7
//   0021f6e6: add r7, r9               r7 = param_2 + off
//   0021f6e8: str r7, [r3,#0x28]       *(item1 + 0x28) = param_2 + off
//   0021f6ea: str r0, [r3,#0x24]       *(item1 + 0x24) = yoff
//   0021f6ec: ldr.w r3, [r1,lr,lsl #3] r3 = entry (reloaded)
//   0021f6f0: mla r2, r3, r2, r2       r2 = 0x94*(entry+1)
//   0021f6f4: add r6, r2               r6 = command_attach + 0x94*(entry+1)
//   0021f6f6: ldr r3, [r6,#0xc]        r3 = item2
//   0021f6f8: str r0, [r3,#0x24]       *(item2 + 0x24) = yoff
//   0021f6fa: str r7, [r3,#0x28]       *(item2 + 0x28) = param_2 + off
//   0021f6fc: str r4, [r3,#0x34]       *(item2 + 0x34) = field_28 & 7
//   0021f6fe: add sp, #0xc
//   0021f700: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//   ; ── branch B (mod == 12) ──
//   0021f704: bl 0x00219c44            top = MMenu_Gettop(param)
//   0021f708: movw r3, #0x53e0  ┐
//   0021f710: ldrsh.w r1, [r5,#0xa]   r1 = (short)sel_index
//   0021f714: ldrsh.w r6, [r5,#0x0]   r6 = (short)type
//   0021f718: ldr.w r4, [r3,#0x494]   r4 = [0x6f05874] (pmenufunc0.yAdd)
//   0021f71c: movw r2, #0x6918  ┐
//   0021f720: ldr.w r5, [r3,#0x49c]   r5 = [0x6f0587c] (pmenufunc0.yMul)
//   0021f724: subs r0, r0, r1          r0 = top - sel_index
//   0021f726: movt r2, #0x61           r2 = 0x616918 (menu_entrytable base)
//   0021f72a: ldr r1, [0x0021f768]     r1 = [literal pool] = 0x6f32f0
//   0021f72c: ldr.w r2, [r2,r6,lsl #3] r2 = entry
//   0021f730: movs r3, #0x94           r3 = 0x94
//   0021f732: mla r0, r5, r0, r4       yoff = (top-sel)*yMul + yAdd
//   0021f736: mla r4, r2, r3, r3       r4 = 0x94*(entry+1)
//   0021f73a: sub.w r5, r0, #0x1e      r5 = yoff - 30
//   0021f73e: mla r3, r3, r2, r1       r3 = command_attach + 0x94*entry
//   0021f742: vmov s14, r5
//   0021f746: adds r0, #0x1e           r0 = yoff + 30
//   0021f748: vcvt.f32.s32 s14, s14    s14 = (float)(yoff - 30)  (RN mode)
//   0021f74c: add r1, r4               r1 = command_attach + 0x94*(entry+1)
//   0021f74e: vmov s13, r0
//   0021f752: vcvt.f32.s32 s15, s13    s15 = (float)(yoff + 30)  (RN mode)
//   0021f756: ldr r2, [r3,#0xc]        r2 = item1 (row[entry] + 0xc)
//   0021f758: ldr r3, [r1,#0xc]        r3 = item2 (row[entry+1] + 0xc)
//   0021f75a: vstr.32 s14, [r2]        *(item1 + 0) = (float)(yoff - 30)
//   0021f75e: vstr.32 s15, [r3]        *(item2 + 0) = (float)(yoff + 30)
//   0021f762: add sp, #0xc
//   0021f764: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Decompiler output (shape identical; `in_fpscr` is a VFP decode artifact —
// vcvt.f32.s32 has no fpscr operand; the `**` double-deref is a store into
// the item's FIRST word):
//
//   void Allmenu_Arrow_Moveloop(_menuwk *p, int delta)
//   {
//     ushort f28 = p->field_28;                       // @ +0x1c
//     if ((short)f28 % 0x18 != 0xc) {
//       if ((f28 & 7) == 0) {
//         int top = MMenu_Gettop(p);
//         int off  = (pmenufunc0.xMul + 0x38) * (p->sel_index - top)
//                   + pmenufunc0.xAdd;
//         int yoff = pmenufunc0.yMul * (top - p->sel_index)
//                   + pmenufunc0.yAdd;
//         item1 = *(command_attach + entry*0x94 + 0xc);
//         item1[0x34/4] = f28 & 7; item1[0x28/4] = delta + off;
//         item1[0x24/4] = yoff;
//         item2 = *(command_attach + entry*0x94 + 0xa0);
//         item2[0x24/4] = yoff; item2[0x28/4] = delta + off;
//         item2[0x34/4] = f28 & 7;
//       }
//       return;
//     }
//     int top = MMenu_Gettop(p);
//     int yoff = pmenufunc0.yMul * (top - p->sel_index) + pmenufunc0.yAdd;
//     *(float *)*(command_attach + entry*0x94 + 0xc)  = (float)(yoff - 30);
//     *(float *)*(command_attach + entry*0x94 + 0xa0) = (float)(yoff + 30);
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x616918  menu_entrytable  int32[] — read: entry = table[(short)type]
//                                    (0x21f6b6 branch A, 0x21f72c branch B)
//   0x6f05874  pmenufunc0[0]   int32   — read: yAdd (both branches)
//   0x6f05878  pmenufunc0[1]   int32   — read: xAdd (branch A only)
//   0x6f0587c  pmenufunc0[2]   int32   — read: yMul (both branches)
//   0x6f05880  pmenufunc0[3]   int32   — read: xMul (branch A only)
//   0x6f32f0  command_attach   rows    — read: item1 = row[entry] +0xc,
//                                    item2 = row[entry+1] +0xc (both branches;
//                                    stride 0x94 bytes; the host resolves it
//                                    through the shadow)
// No process-global is WRITTEN; every store goes through an item pointer.
//
// _menuwk parameter fields (not seams): type short@+0x0, sel_index short@+0xa,
// field_28 short@+0x1c.
//
// ── Callee side-effects (verified against its disassembly) ──────────────────
//   MMenu_Gettop @ 0x219c44:  int MMenu_Gettop(_menuwk*) — PURE (26
//     instructions, no globals, no side effects): reads type short@+0x8,
//     field short@+0xc, sel short@+0xa and returns the top item's row.
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * (short)field_28 % 24 is a MAGIC-MULTIPLY idiom (0x2aaaaaab,
//    0x21f676..0x21f688). It is bit-identical to C's TRUNCATING signed
//    remainder % 24 for ALL 65536 shorts (verified against a faithful
//    32-bit model of the smull/asrs/rsb/add/sub/sxth sequence). The
//    decompiler shows it as `(short)uVar1 % 0x18`.
//  * DOUBLE condition in branch A: the work happens ONLY when
//    (field_28 % 24 != 12) AND (field_28 & 7 == 0). On a non-step frame the
//    function returns WITHOUT calling MMenu_Gettop and WITHOUT any store.
//  * Branch B stores FLOATS into the item's FIRST WORD (offset +0x0) — not
//    +0x24/+0x28. vcvt.f32.s32 uses the DEFAULT round-to-nearest-even mode;
//    x86-64 C++ (float)int32 (cvtsi2ss) rounds identically, so the cast is
//    bit-exact for every int32 input.
//  * `add r1, r4` (0x21f74c) is an IN-PLACE add (r1 = r1 + r4), not a move;
//    same for `add r7, r9` (0x21f6e6) and `add r6, r2` (0x21f6f4).
//  * The decompiler's `in_fpscr` argument on VectorSignedToFloat is a decode
//    artifact of the VFP flag-sync; the real instructions carry no operand.
//  * Literal pool: 0x21f768 = 0x6f32f0 (command_attach base).
//
// ── Porting conventions (matching map_free.h) ───────────────────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exact is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * MMenu_Gettop is a STATIC function: SEAM — a bindable function pointer.
//    An unbound seam is skipped (top falls back to 0); the original always
//    calls (but only on the taken branches — see the double condition).
//  * The process-globals are SEAMS: file-static inline slot pointers the host
//    binds to the real mirrors and the test binds to fixtures. A null global
//    reads as 0; item stores are skipped when the item slot is unbound.
//  * The item (the row's move record, the 32-bit word at row +0xc) is a HOST
//    pointer: it resolves through the command_attach shadow by ROW INDEX
//    (menu_attach_shadow.h menuRowMove(entry + i) = the original's
//    `*(command_attach + 0x94 * (entry + i) + 0xc)`; the builder
//    Entry_MenuCommandSprite_0 keeps the full pointer there). A `void**`
//    mirror with the ARM stride of 0x25 words is 0x128 bytes per row on a
//    64-bit host, so the raw row is never read as host pointers.
//  * The item is a SprMoveEntry: branch A stores +0x24 / +0x28 / +0x34 to its
//    named fields tgtX / tgtY / done and branch B stores the float at +0x00
//    to curX (sprmove_entry.h): those are the same offsets on a 32-bit build
//    (+0x00 on both widths) and +8 for tgtX / tgtY / done on a 64-bit host
//    (the two output pointers widen).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Allmenu_Arrow_Moveloop(void*, int) in native_ports.h:6884 is
//  replaced by a forwarder to impl_AllmenuArrowMoveloop at integration; the
//  seams are bound there (MMenu_Gettop from native_ports.h and the
//  menu_entrytable / command_attach / pmenufunc0 mirrors from
//  src/gamelogic/native_globals.h). Until then the byte-exact test
//  (tests/allmenu_arrow_moveloop_test.cpp) is the only consumer; it supplies
//  recording fixtures for every seam.

#pragma once

#include <cstdint>
#include <cstring>

#include "menu_attach_shadow.h"   // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"        // SprMoveEntry: curX / tgtX / tgtY / done at the host offsets of f00 / f24 / f28 / f34

namespace dgf {

namespace allmenuarrowmoveloop_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c44)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int32_t* p_menuEntrytable = nullptr;   // 0x616918
inline int32_t* p_pmenufunc0     = nullptr;   // 0x6f05874 ([0]=yAdd, [1]=xAdd,
                                              //  [2]=yMul, [3]=xMul)

// ── Small helpers (null-safe: unbound seams read as 0 / skip) ───────────────
inline int16_t m16(const void* p, int off) {
    return *reinterpret_cast<const int16_t*>(static_cast<const uint8_t*>(p) + off);
}
inline int32_t word(const int32_t* p, int i) { return p ? p[i] : 0; }
// item = *(command_attach + 0x94*(entry+i) + 0xc) — the row's move record,
// resolved through the command_attach shadow (0x6f32f0, row stride 0x94).
inline void* itemAt(int entry, int i) {
    return menuRowMove(entry + i);
}
// vstr.32 at item offset 0 (SprMoveEntry::curX, f00 — the same offset on both
// widths): the float's exact 32-bit pattern.
inline void setF0(void* item, float f) {
    int32_t bits;
    std::memcpy(&bits, &f, 4);
    std::memcpy(static_cast<uint8_t*>(item) + offsetof(SprMoveEntry, curX), &bits, 4);
}

}  // namespace allmenuarrowmoveloop_detail

// ── Allmenu_Arrow_Moveloop (0x21f661) — the byte-exact port ─────────────────
// The operations in the ORIGINAL's address order. Signature matches the
// native_ports.h stub: void Allmenu_Arrow_Moveloop(void*, int).
inline void impl_AllmenuArrowMoveloop(void* p, int d1) {
    namespace am = allmenuarrowmoveloop_detail;

    // 0021f660: ldrh r2, [r0,#0x1c] — f28u = (ushort)m[0x1c..0x1d]
    // 0021f674: sxth r3, r2 — f28 = (short)field_28
    const int32_t f28 = am::m16(p, 0x1c);

    // 0021f666/0021f66a: r4 = 0x2aaaaaab (magic)
    // 0021f676..0021f688: magic-multiply idiom
    // mod = field_28 % 24 — C truncating remainder, bit-identical over
    // the full short domain (see the Traps note)
    const int32_t mod = f28 % 24;

    // 0021f68a: cmp r3, #0xc; 0021f68c: beq 0x21f704
    if (mod != 12) {
        // ── branch A (mod != 12) ──
        // 0021f68e: ands r4, r2, #7 — mask = field_28 & 7
        // 0021f692: bne 0x21f6fe — non-step frame: NO-OP (no Gettop, no stores)
        if ((f28 & 7) != 0) return;

        // 0021f694: bl 0x00219c44 — top = MMenu_Gettop(param)
        const int32_t top = am::s_menuGettop ? am::s_menuGettop(p) : 0;
        // 0021f698: ldrsh.w lr, [r5,#0x0] — type
        const int32_t type = am::m16(p, 0);
        // 0021f6a0: ldrsh.w r5, [r5,#0xa] — sel_index
        const int32_t sel = am::m16(p, 0xa);
        // 0021f6b6: ldr.w r5, [r1,lr,lsl #3] — entry = menu_entrytable[type]
        const int32_t entry = am::word(am::p_menuEntrytable, type);
        // 0021f6ba: xMul = pmenufunc0[3] (0x6f05880)
        const int32_t xMul = am::word(am::p_pmenufunc0, 3);
        // 0021f6be: xAdd = pmenufunc0[1] (0x6f05878)
        const int32_t xAdd = am::word(am::p_pmenufunc0, 1);
        // 0021f6c2: yMul = pmenufunc0[2] (0x6f0587c)
        const int32_t yMul = am::word(am::p_pmenufunc0, 2);
        // 0021f6cc: yAdd = pmenufunc0[0] (0x6f05874)
        const int32_t yAdd = am::word(am::p_pmenufunc0, 0);

        // 0021f6d0/0021f6d4/0021f6d8: off = (sel-top)*(xMul+0x38) + xAdd
        const int32_t off = (sel - top) * (xMul + 0x38) + xAdd;
        // 0021f6d6/0021f6e0: yoff = (top-sel)*yMul + yAdd
        const int32_t yoff = (top - sel) * yMul + yAdd;
        // 0021f6e6: add r7, r9 — x2 = d1 + off (IN-PLACE add)
        const int32_t x2 = d1 + off;
        const int32_t mask = f28 & 7;

        // 0021f6dc: ldr.w r3, [r11,#0xc] — item1
        void* const item1 = am::itemAt(entry, 0);
        if (item1) {
            // 0021f6e4: str r4, [r3,#0x34]
            static_cast<SprMoveEntry*>(item1)->done = mask;
            // 0021f6e8: str r7, [r3,#0x28]
            static_cast<SprMoveEntry*>(item1)->tgtY = x2;
            // 0021f6ea: str r0, [r3,#0x24]
            static_cast<SprMoveEntry*>(item1)->tgtX = yoff;
        }
        // 0021f6f0..0021f6f6: row entry+1 + item2
        void* const item2 = am::itemAt(entry, 1);
        if (item2) {
            // 0021f6f8: str r0, [r3,#0x24]
            static_cast<SprMoveEntry*>(item2)->tgtX = yoff;
            // 0021f6fa: str r7, [r3,#0x28]
            static_cast<SprMoveEntry*>(item2)->tgtY = x2;
            // 0021f6fc: str r4, [r3,#0x34]
            static_cast<SprMoveEntry*>(item2)->done = mask;
        }
    } else {
        // ── branch B (mod == 12): float stores into the items' first word ──
        // 0021f704: bl 0x00219c44 — top = MMenu_Gettop(param)
        const int32_t top = am::s_menuGettop ? am::s_menuGettop(p) : 0;
        // 0021f70c: ldrsh.w r1, [r5,#0xa] — sel_index
        const int32_t sel = am::m16(p, 0xa);
        // 0021f714: ldrsh.w r6, [r5,#0x0] — type
        const int32_t type = am::m16(p, 0);
        // 0021f718: yAdd = pmenufunc0[0] (0x6f05874)
        const int32_t yAdd = am::word(am::p_pmenufunc0, 0);
        // 0021f720: yMul = pmenufunc0[2] (0x6f0587c)
        const int32_t yMul = am::word(am::p_pmenufunc0, 2);
        // 0021f72c: ldr.w r2, [r2,r6,lsl #3] — entry = menu_entrytable[type]
        const int32_t entry = am::word(am::p_menuEntrytable, type);
        // 0021f724/0021f732: yoff = (top-sel)*yMul + yAdd
        const int32_t yoff = (top - sel) * yMul + yAdd;
        // 0021f73a: sub.w r5, r0, #0x1e — yoff - 30
        // 0021f746: adds r0, #0x1e — yoff + 30
        // 0021f748/0021f752: vcvt.f32.s32 (RN — x86-64 (float)int32 is
        // bit-identical: round-to-nearest-even)
        const float flo = static_cast<float>(yoff - 30);
        const float fhi = static_cast<float>(yoff + 30);
        // 0021f73e: r3 = command_attach + 0x94*entry
        // 0021f736/0021f74c: r1 = command_attach + 0x94*(entry+1)
        void* const item1 = am::itemAt(entry, 0);
        void* const item2 = am::itemAt(entry, 1);
        // 0021f756: ldr r2, [r3,#0xc] — item1
        // 0021f758: ldr r3, [r1,#0xc] — item2
        // 0021f75a: vstr.32 s14, [r2] — *(item1+0) = (float)(yoff - 30)
        if (item1) am::setF0(item1, flo);
        // 0021f75e: vstr.32 s15, [r3] — *(item2+0) = (float)(yoff + 30)
        if (item2) am::setF0(item2, fhi);
    }
}

}  // namespace dgf
