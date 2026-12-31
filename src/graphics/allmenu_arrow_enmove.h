// src/graphics/allmenu_arrow_enmove.h — the byte-exact port of
// Allmenu_Arrow_Enmove (0x21eb45), the all-menu arrow "exit motion": it sets
// the first command item's move factor (item+8 = SprMoveEntry::factor f08 =
// 0x3e99999a = 0.3f, unconditionally) and then,
// depending on the menu state, writes the computed x offset into BOTH command
// items of the selected menu entry — 0x2ee (734) when state != 1, and
// 0xfffffda8 (the int -600, the off-screen left x of entrySprAttachID(-1, -600, ...))
// when state == 1. Each item also gets its done latch (+0x34, f34) cleared.
//
// Source of truth: Ghidra program `dgf` — Allmenu_Arrow_Enmove @ 0x21eb45
// (Thumb; the disassembly lists the entry at 0x21eb44, 66 instructions,
// body to 0x21ec10; the literal pool at 0x21ec14 is part of the function).
// Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   0021eb44: ldrsh.w r3, [r0,#0x0]    r3 = (short)m[0..1] (type)
//   0021eb48: push {r4,r5,r6,r7,r8,lr}
//   0021eb4c: movw r4, #0x6918  ┐
//   0021eb50: movt r4, #0x61    ┘ r4 = 0x616918 (menu_entrytable base)
//   0021eb54: ldr r7, [0x0021ec14]     r7 = [literal pool] = 0x6f32f0
//   0021eb56: movs r5, #0x94           r5 = 0x94 (command_attach row stride)
//   0021eb58: mov r6, r0               r6 = param
//   0021eb5a: ldr.w r3, [r4,r3,lsl #3] r3 = menu_entrytable[type] (entry)
//   0021eb5e: mla r8, r5, r3, r7       r8 = command_attach + 0x94*entry
//   0021eb62: bl 0x00219c44            top = MMenu_Gettop(param)
//   0021eb66: ldrsh.w r12, [r6,#6]     r12 = (short)m[6..7] (state_b)
//   0021eb6a: movw r3, #0x53e0  ┐
//   0021eb76: movt r3, #0x6f    ┘ r3 = 0x6f053e0 (pmenufunc block base)
//   0021eb6e: ldr.w r1, [r8,#0xc]      r1 = *(command_attach + 0x94*entry + 0xc)
//   0021eb72: movw lr, #0x999a  ┐
//   0021eb7a: movt lr, #0x3e99  ┘ lr = 0x3e99999a (float 0.3f, raw bits)
//   0021eb7e: cmp.w r12, #0x1
//   0021eb82: ldr.w r2, [r3,#0x498]    r2 = [0x6f05878] (pmenufunc0.xAdd)
//   0021eb86: str.w lr, [r1,#0x8]      *(item1 + 8) = 0x3e99999a  (UNCONDITIONAL)
//   0021eb8a: ldr.w r1, [r3,#0x4a0]    r1 = [0x6f05880] (pmenufunc0.xMul)
//   0021eb8e: ldrh.w lr, [r6,#0x0]     lr = (ushort)m[0..1] (type)
//   0021eb92: ldrh r3, [r6,#0xa]       r3 = (ushort)m[10..11] (sel_index)
//   0021eb94: beq 0x0021ebd6           state == 1 -> branch B
//   ; ── branch A: state != 1 ──
//   0021eb96: sxth.w r6, lr            r6 = (short)type
//   0021eb9a: sxth.w lr, r3            lr = (short)sel_index
//   0021eb9e: ldr.w r3, [r4,r6,lsl #3] r3 = entry (reloaded)
//   0021eba2: rsb r0, r0, lr           r0 = sel_index - top
//   0021eba6: add.w lr, r1, #0x38      lr = xMul + 0x38 (step)
//   0021ebaa: movw r1, #0x2ee          r1 = 0x2ee
//   0021ebae: mla r0, r0, lr, r2       off = (sel-top)*step + xAdd
//   0021ebb2: movs r2, #0x0
//   0021ebb4: mla r3, r5, r3, r7       r3 = command_attach + 0x94*entry
//   0021ebb8: ldr r3, [r3,#0xc]        r3 = item1 (reloaded)
//   0021ebba: str r0, [r3,#0x28]       *(item1 + 0x28) = off
//   0021ebbc: str r1, [r3,#0x24]       *(item1 + 0x24) = 0x2ee
//   0021ebbe: str r2, [r3,#0x34]       *(item1 + 0x34) = 0
//   0021ebc0: ldr.w r3, [r4,r6,lsl #3] r3 = entry
//   0021ebc4: mla r5, r3, r5, r5       r5 = 0x94*(entry+1)
//   0021ebc8: add r7, r5               r7 = command_attach + 0x94*(entry+1)
//   0021ebca: ldr r3, [r7,#0xc]        r3 = item2
//   0021ebcc: str r1, [r3,#0x24]       *(item2 + 0x24) = 0x2ee
//   0021ebce: str r0, [r3,#0x28]       *(item2 + 0x28) = off
//   0021ebd0: str r2, [r3,#0x34]       *(item2 + 0x34) = 0
//   0021ebd2: pop.w {r4,r5,r6,r7,r8,pc}
//   ; ── branch B: state == 1 ──
//   0021ebd6: sxth r3, r3              r3 = (short)sel_index
//   0021ebd8: sxth.w lr, lr            lr = (short)type
//   0021ebdc: subs r0, r3, r0          r0 = sel_index - top
//   0021ebde: adds r1, #0x38           r1 = xMul + 0x38 (step)
//   0021ebe0: mla r2, r0, r1, r2       off = (sel-top)*step + xAdd
//   0021ebe4: ldr.w r1, [r4,lr,lsl #3] r1 = entry
//   0021ebe8: movw r6, #0xfda8  ┐
//   0021ebec: movt r6, #0xffff  ┘ r6 = 0xfffffda8 (int -600)
//   0021ebf0: mla r3, r5, r1, r7       r3 = command_attach + 0x94*entry
//   0021ebf4: movs r1, #0x0
//   0021ebf6: ldr r3, [r3,#0xc]        r3 = item1 (reloaded)
//   0021ebf8: str r2, [r3,#0x28]       *(item1 + 0x28) = off
//   0021ebfa: str r6, [r3,#0x24]       *(item1 + 0x24) = 0xfffffda8
//   0021ebfc: str r1, [r3,#0x34]       *(item1 + 0x34) = 0
//   0021ebfe: ldr.w r3, [r4,lr,lsl #3] r3 = entry
//   0021ec02: mla r5, r3, r5, r5       r5 = 0x94*(entry+1)
//   0021ec06: add r7, r5
//   0021ec08: ldr r4, [r7,#0xc]        r4 = item2
//   0021ec0a: str r6, [r4,#0x24]       *(item2 + 0x24) = 0xfffffda8
//   0021ec0c: str r2, [r4,#0x28]       *(item2 + 0x28) = off
//   0021ec0e: str r1, [r4,#0x34]       *(item2 + 0x34) = 0
//   0021ec10: pop.w {r4,r5,r6,r7,r8,pc}
//
// Decompiler output (branch shape identical to the disassembly; the
// pmenufunc0 field offsets below are relative to Ghidra's mislocated struct
// base — the RAW loads are from 0x6f053e0+0x498 / +0x4a0, i.e. 0x6f05878 /
// 0x6f05880, see the layout below):
//
//   void Allmenu_Arrow_Enmove(_menuwk *p)
//   {
//     int top = MMenu_Gettop(p);
//     int off;
//     *(float *)(*(int *)(command_attach +
//                        menu_entrytable[p->type * 8] * 0x94 + 0xc) + 8) = 0.3f;
//     if (p->state_b != 1) {
//       off = (p->sel_index - top) * (pmenufunc0.xMul + 0x38) + pmenufunc0.xAdd;
//       item1 = *(command_attach + entry*0x94 + 0xc);
//       item2 = *(command_attach + entry*0x94 + 0xa0);   // row entry+1, +0xc
//       item1[0x28/4] = off; item1[0x24/4] = 0x2ee; item1[0x34/4] = 0;
//       item2[0x24/4] = 0x2ee; item2[0x28/4] = off; item2[0x34/4] = 0;
//     } else {
//       off = (p->sel_index - top) * (pmenufunc0.xMul + 0x38) + pmenufunc0.xAdd;
//       item1[0x28/4] = off; item1[0x24/4] = 0xfffffda8; item1[0x34/4] = 0;
//       item2[0x24/4] = 0xfffffda8; item2[0x28/4] = off; item2[0x34/4] = 0;
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x616918  menu_entrytable  int32[] — read: entry = table[(short)type]
//                                    (0x21eb5a; reloaded at 0x21eb9e /
//                                    0x21ebe4 / 0x21ebfe — same value)
//   0x6f32f0  command_attach   rows    — read: item1 = row[entry] +0xc,
//                                    item2 = row[entry+1] +0xc (row stride
//                                    0x94 bytes); the decompiler
//                                    writes item2 as entry*0x94 + 0xa0, which
//                                    is the SAME word (0x94*(entry+1) + 0xc);
//                                    the host resolves it through the shadow
//   0x6f05878  pmenufunc0[1]   int32   — read: xAdd (0x21eb82)
//   0x6f05880  pmenufunc0[3]   int32   — read: xMul (0x21eb8a)
// No process-global is WRITTEN by Enmove; every store goes through an item
// pointer loaded from command_attach.
//
// _menuwk parameter fields (not seams): type short@+0x0, state_b short@+0x6,
// sel_index short@+0xa.
//
// ── Callee side-effects (verified against its disassembly) ──────────────────
//   MMenu_Gettop @ 0x219c44:  int MMenu_Gettop(_menuwk*) — PURE (26
//     instructions, no globals, no side effects): reads type short@+0x8,
//     field short@+0xc, sel short@+0xa and returns the top item's row.
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * Literal pool: 0x21ec14 = 0x6f32f0 (command_attach base) — the
//    decompiler inlined it; the pool slot is part of this function.
//  * The *(item1+8) = 0x3e99999a store (0x21eb86) is UNCONDITIONAL and
//    happens BEFORE the state branch.
//  * The +0x24 word (f24, SprMoveEntry::tgtX) is the int target x in BOTH
//    branches: 0x2ee is 734 (branch A), 0xfffffda8 is -600 (branch B; as a
//    float that pattern is a NaN, and procSprMove lerps toward (float)tgtX).
//    The port stores the int32 value either way — the same 32 bits.
//  * `add r7, r5` (0x21ebc8 / 0x21ec06) is an IN-PLACE add (r7 = r7 + r5),
//    not a move.
//  * The item pointers are reloaded in each branch (0x21ebb8 / 0x21ebca /
//    0x21ebf6 / 0x21ec08); the values are invariant (the stores never touch
//    the command_attach rows themselves), so the port loads them once and
//    reuses them.
//
// ── Porting conventions (matching map_free.h) ───────────────────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * MMenu_Gettop is a STATIC function: SEAM — a bindable function pointer.
//    An unbound seam is skipped (top falls back to 0); the original always
//    calls.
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
//  * The item is a SprMoveEntry: the stores at +0x08 / +0x24 / +0x28 / +0x34
//    go to its named fields factor / tgtX / tgtY / done (sprmove_entry.h),
//    which are those offsets on a 32-bit build (+0x08 on both widths) and +8
//    for the last three on a 64-bit host (the two output pointers widen).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Allmenu_Arrow_Enmove(void*) in native_ports.h:6649 is
//  replaced by a forwarder to impl_AllmenuArrowEnmove at integration; the
//  seams are bound there (MMenu_Gettop from native_ports.h and the
//  menu_entrytable / command_attach / pmenufunc0 mirrors from
//  src/gamelogic/native_globals.h). Until then the byte-exact test
//  (tests/allmenu_arrow_enmove_test.cpp) is the only consumer; it supplies
//  recording fixtures for every seam.

#pragma once

#include <cstdint>
#include <cstring>

#include "menu_attach_shadow.h"   // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"        // SprMoveEntry: factor / tgtX / tgtY / done at the host offsets of f08 / f24 / f28 / f34

namespace dgf {

namespace allmenuarrowenmove_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c44)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int32_t* p_menuEntrytable = nullptr;   // 0x616918
inline int32_t* p_pmenufunc0     = nullptr;   // 0x6f05874 ([1]=xAdd 0x6f05878,
                                              //  [3]=xMul 0x6f05880)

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
// str [item, #8] = the raw 32-bit pattern (0x3e99999a): SprMoveEntry::factor (f08).
inline void setFactorBits(void* item, uint32_t bits) {
    std::memcpy(static_cast<uint8_t*>(item) + offsetof(SprMoveEntry, factor), &bits, sizeof(bits));
}

}  // namespace allmenuarrowenmove_detail

// ── Allmenu_Arrow_Enmove (0x21eb45) — the byte-exact port ───────────────────
// The operations in the ORIGINAL's address order. Signature matches the
// native_ports.h stub: void Allmenu_Arrow_Enmove(void*).
inline void impl_AllmenuArrowEnmove(void* p) {
    namespace am = allmenuarrowenmove_detail;

    // 0021eb44: ldrsh.w r3, [r0,#0x0] — r3 = (short)m[0..1]
    const int32_t type = am::m16(p, 0);

    // 0021eb5a: ldr.w r3, [r4,r3,lsl #3] — entry = menu_entrytable[type]
    // (r4 = 0x616918 from 0x21eb4c/50; the pool load at 0x21eb54 gives
    // r7 = 0x6f32f0; r5 = 0x94 from 0x21eb56; r6 = param from 0x21eb58)
    const int32_t entry = am::word(am::p_menuEntrytable, type);

    // 0021eb62: bl 0x00219c44 — top = MMenu_Gettop(param)
    const int32_t top = am::s_menuGettop ? am::s_menuGettop(p) : 0;

    // 0021eb66: ldrsh.w r12, [r6,#0x6] — state = (short)m[6..7]
    const int32_t state = am::m16(p, 6);

    // 0021eb6e: ldr.w r1, [r8,#0xc] — item1 = command_attach row[entry] + 0xc
    void* const item1 = am::itemAt(entry, 0);

    // 0021eb72/0021eb7a: lr = 0x3e99999a
    // 0021eb7e: cmp.w r12, #0x1
    // 0021eb82: ldr.w r2, [r3,#0x498] — xAdd = pmenufunc0[1] (0x6f05878)
    const int32_t xAdd = am::word(am::p_pmenufunc0, 1);

    // 0021eb86: str.w lr, [r1,#0x8] — *(item1+8) = 0x3e99999a (0.3f = SprMoveEntry::factor, f08).
    // UNCONDITIONAL — before the state branch, after MMenu_Gettop.
    if (item1) am::setFactorBits(item1, 0x3e99999a);

    // 0021eb8a: ldr.w r1, [r3,#0x4a0] — xMul = pmenufunc0[3] (0x6f05880)
    const int32_t xMul = am::word(am::p_pmenufunc0, 3);

    // 0021eb8e: ldrh.w lr, [r6,#0x0] — (ushort)type (sxth in each branch)
    // 0021eb92: ldrh r3, [r6,#0xa]    — (ushort)sel_index (sxth in each branch)
    const int32_t sel = am::m16(p, 0xa);
    // 0021eb94: beq 0x21ebd6
    void* const item2 = am::itemAt(entry, 1);

    if (state != 1) {
        // ── branch A (state != 1) ──
        // 0021eba2: rsb r0, r0, lr — sel - top
        // 0021eba6: add.w lr, r1, #0x38 — step = xMul + 0x38
        // 0021ebae: mla r0, r0, lr, r2 — off = (sel-top)*step + xAdd
        const int32_t off = (sel - top) * (xMul + 0x38) + xAdd;
        // 0021ebb4/0021ebb8: row + item1 reload (invariant; loaded above)
        if (item1) {
            // 0021ebba: str r0, [r3,#0x28]
            static_cast<SprMoveEntry*>(item1)->tgtY = off;
            // 0021ebbc: str r1, [r3,#0x24]  (r1 = 0x2ee from 0x21ebaa)
            static_cast<SprMoveEntry*>(item1)->tgtX = 0x2ee;
            // 0021ebbe: str r2, [r3,#0x34]  (r2 = 0 from 0x21ebb2)
            static_cast<SprMoveEntry*>(item1)->done = 0;
        }
        // 0021ebc0..0021ebca: row entry+1 + item2 (loaded above)
        if (item2) {
            // 0021ebcc: str r1, [r3,#0x24]
            static_cast<SprMoveEntry*>(item2)->tgtX = 0x2ee;
            // 0021ebce: str r0, [r3,#0x28]
            static_cast<SprMoveEntry*>(item2)->tgtY = off;
            // 0021ebd0: str r2, [r3,#0x34]
            static_cast<SprMoveEntry*>(item2)->done = 0;
        }
    } else {
        // ── branch B (state == 1) ──
        // 0021ebdc: subs r0, r3, r0 — sel - top
        // 0021ebde: adds r1, #0x38 — step = xMul + 0x38
        // 0021ebe0: mla r2, r0, r1, r2 — off = (sel-top)*step + xAdd
        const int32_t off = (sel - top) * (xMul + 0x38) + xAdd;
        // 0021ebf6: ldr r3, [r3,#0xc] — item1 reload (invariant)
        if (item1) {
            // 0021ebf8: str r2, [r3,#0x28]
            static_cast<SprMoveEntry*>(item1)->tgtY = off;
            // 0021ebfa: str r6, [r3,#0x24]  (r6 = 0xfffffda8 from 0x21ebe8/ec)
            static_cast<SprMoveEntry*>(item1)->tgtX = static_cast<int32_t>(0xfffffda8u);
            // 0021ebfc: str r1, [r3,#0x34]  (r1 = 0 from 0x21ebf4)
            static_cast<SprMoveEntry*>(item1)->done = 0;
        }
        // 0021ec08: ldr r4, [r7,#0xc] — item2 (loaded above)
        if (item2) {
            // 0021ec0a: str r6, [r4,#0x24]
            static_cast<SprMoveEntry*>(item2)->tgtX = static_cast<int32_t>(0xfffffda8u);
            // 0021ec0c: str r2, [r4,#0x28]
            static_cast<SprMoveEntry*>(item2)->tgtY = off;
            // 0021ec0e: str r1, [r4,#0x34]
            static_cast<SprMoveEntry*>(item2)->done = 0;
        }
    }
}

}  // namespace dgf
