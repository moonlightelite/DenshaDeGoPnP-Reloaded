// src/graphics/allmenu_arrow_psmove.h — the byte-exact port of
// Allmenu_Arrow_Psmove (0x21f5dd), the arrow "position move" driver: it asks
// MMenu_Gettop for the menu's top index, then writes the arrow's two move
// records (the row-t entry of the command_attach array and the row-t+1
// entry) with the interpolated x/y targets derived from the pmenufunc block.
//
// Source of truth: Ghidra program `dgf` — Allmenu_Arrow_Psmove @ 0x21f5dd
// (Thumb; the disassembly lists the entry at 0x21f5dc, 41 instructions, body
// to 0x21f656). Raw disassembly (GROUND TRUTH) verified instruction-by-
// instruction:
//
//   0021f5dc: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   0021f5e0: sub sp, #0xc
//   0021f5e2: mov r8, r1          r8 = param_2 (target x)
//   0021f5e4: mov r5, r0          r5 = param_1 (_menuwk*)
//   0021f5e6: movs r4, #0x94      row stride 0x94
//   0021f5e8: movs r6, #0x0       r6 = 0 (the 0x34 stores)
//   0021f5ea: bl 0x00219c44       ret = MMenu_Gettop(param_1)
//   0021f5ee: movw r3, #0x53e0  ┐
//   0021f5f6: movt r3, #0x6f    ┘ r3 = 0x6f53e0 (global base)
//   0021f5f2: ldrsh.w lr, [r5,#0x0]   type = (int16)(wk+0x0)
//   0021f5fa: movw r2, #0x6918  ┐
//   0021f602: movt r2, #0x61    ┘ r2 = 0x616918 (menu_entrytable)
//   0021f5fe: ldr.w r1, [r3,#0x49c]   pm2 = pmenufunc[2] (0x6f587c)
//   0021f606: ldr r7, [0x0021f65c]    base = 0x6f32f0 (literal pool =
//                                     command_attach; the pool sits at
//                                     0x21f65c, AFTER the body)
//   0021f608: ldrsh.w r5, [r5,#0xa]   sel = (int16)(wk+0xa)
//   0021f60c: str r1, [sp,#0x4]       (spill pm2; reloaded at 0x21f624)
//   0021f60e: ldr.w r1, [r2,lr,lsl #0x3]  t = menu_entrytable[type].w0
//   0021f612: ldr.w r9, [r3,#0x4a0]   pm3 = pmenufunc[3] (0x6f5880)
//   0021f616: ldr.w r12, [r3,#0x498]  pm1 = pmenufunc[1] (0x6f5878)
//   0021f61a: ldr.w r10, [r3,#0x494]  pm0 = pmenufunc[0] (0x6f5874)
//   0021f61e: subs r3, r5, r0         dA = sel - ret
//   0021f620: mla r11, r4, r1, r7     rowA = base + 0x94*t
//   0021f624: ldr r1, [sp,#0x4]       (pm2 unspill)
//   0021f626: add.w r9, r9, #0x38     stepA = pm3 + 0x38
//   0021f62a: mla r9, r9, r3, r12     v28 = stepA*dA + pm1
//   0021f62e: ldr.w r3, [r11,#0xc]    dstA = *(rowA + 0xc)
//   0021f632: subs r0, r0, r5         dB = ret - sel
//   0021f634: mla r0, r1, r0, r10     v24 = pm2*dB + pm0
//   0021f638: str r6, [r3,#0x34]      dstA[0x34] = 0
//   0021f63a: add.w r1, r8, r9        v28 += param_2
//   0021f63e: str r1, [r3,#0x28]      dstA[0x28] = param_2 + stepA*dA + pm1
//   0021f640: str r0, [r3,#0x24]      dstA[0x24] = pm2*dB + pm0
//   0021f642: ldr.w r3, [r2,lr,lsl #0x3]  t2 = menu_entrytable[type].w0
//                                     (RE-READ after the first store block)
//   0021f646: mla r4, r3, r4, r4     offB = 0x94*(t2+1)
//   0021f64a: add r7, r4              rowB = base + 0x94*(t2+1)
//   0021f64c: ldr r3, [r7,#0xc]       dstB = *(rowB + 0xc)
//                                     = *(base + 0x94*t2 + 0xa0)
//   0021f64e: str r0, [r3,#0x24]      dstB[0x24] = v24
//   0021f650: str r1, [r3,#0x28]      dstB[0x28] = param_2 + stepA*dA + pm1
//   0021f652: str r6, [r3,#0x34]      dstB[0x34] = 0
//   0021f654: add sp, #0xc
//   0021f656: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Decompiler output (matches the disasm; the store order 0x34/0x28/0x24 in
// the first block and 0x24/0x28/0x34 in the second is exactly as the
// disassembly shows):
//
//   void Allmenu_Arrow_Psmove(_menuwk *param_1, int param_2)
//   {
//     int iVar2 = MMenu_Gettop(param_1);
//     int uVar1 = param_1->type;                       // (short)@+0x0
//     int iVar4 = (pmenufunc0._12_4_ + 0x38) * ((short)param_1->sel_index - iVar2)
//                 + pmenufunc0._4_4_;
//     int iVar3 = *(int *)(command_attach + *(int *)(menu_entrytable +
//                   (short)uVar1 * 8) * 0x94 + 0xc);
//     iVar2 = pmenufunc0._8_4_ * (iVar2 - (short)param_1->sel_index)
//             + pmenufunc0._0_4_;
//     *(undefined4 *)(iVar3 + 0x34) = 0;
//     iVar4 = param_2 + iVar4;
//     *(int *)(iVar3 + 0x28) = iVar4;
//     *(int *)(iVar3 + 0x24) = iVar2;
//     iVar3 = *(int *)(command_attach + *(int *)(menu_entrytable +
//               (short)uVar1 * 8) * 0x94 + 0xa0);
//     *(int *)(iVar3 + 0x24) = iVar2;
//     *(int *)(iVar3 + 0x28) = iVar4;
//     *(undefined4 *)(iVar3 + 0x34) = 0;
//     return;
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6f32f0  command_attach  row[0x94]  — the per-row attach/move-record
//                                          array (stride 0x94); word +0xc of
//                                          each row is the live move record
//                                          pointer (dstA/dstB). The base is a
//                                          LITERAL-POOL slot: 0x21f65c holds
//                                          0x006f32f0 (the pool is placed
//                                          AFTER the pop/pc, a classic trap —
//                                          the `ldr r7,[0x21f65c]` at
//                                          0x21f606 reads it).
//   0x616918  menu_entrytable row[8]    — per-menu-type row table; w0 = the
//                                          row count t (signed; `type*8`
//                                          indexing, type = (int16)(wk+0x0)).
//                                          Re-read at 0x21f642 for dstB.
//   0x6f5874  pmenufunc[0]   int  — Ghidra `pmenufunc0._0_4_` — the v24
//                                          addend (r10)
//   0x6f5878  pmenufunc[1]   int  — Ghidra `pmenufunc0._4_4_` — the v28
//                                          addend (r12)
//   0x6f587c  pmenufunc[2]   int  — Ghidra `pmenufunc0._8_4_` — the v24
//                                          multiplier (r1)
//   0x6f5880  pmenufunc[3]   int  — Ghidra `pmenufunc0._12_4_` — the v28
//                                          multiplier base (r9; +0x38 at
//                                          0x21f626)
//
// The move records (dstA/dstB) are the objects the 0x21ea7e/0x21ea58-style
// attach writers target: +0x24 = x, +0x28 = y, +0x34 = the 0 clear (the same
// three words Entry_MenuArrowSprite 0x21e510 seeds in entry_menu_sprites.h).
//
// ── Callee side-effects (verified against its disassembly) ──────────────────
//   MMenu_Gettop @ 0x219c44 (26 instructions, 0x219c44-0x219c82):
//     reads (u16)field_8@+0x8 (a), (u16)field_10@+0xa (c), (int16)field_12@
//     +0xc (b) of its argument; m = min(a,b) SIGNED; r6 = m - (m<0); half =
//     r6 asr 1; t = (int16)(c - half + ((u16)m & 1) ? 0 : 1); clamped = max
//     (t,0); returns (m + clamped >= a) ? (int16)((u16)a - (u16)m) :
//     clamped. NOTE: the decompiler renders the half as `(short)m / 2` —
//     that MISRENDERS negative m (the binary computes (m - (m<0)) asr 1,
//     e.g. m=-3 -> -2, not -1). The test fixture replays the disasm
//     semantics exactly.
// Psmove's OWN observable work is therefore exactly: the one call plus the
// 17 data operations above (reads in the disasm order, then the 3+3 stores).
//
// ── Porting conventions (matching map_free.h / entry_menu_sprites.h) ────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (the exact
//    sequence of operations and their arguments, in the original's address
//    order).
//  * The one callee (MMenu_Gettop) is a SEAM — a bindable function pointer.
//    The host binds it to the real native_ports.h target; the byte-exact
//    test binds a recording fixture that replays the callee's verified
//    semantics. An unbound seam is skipped (the original always calls; the
//    bindings are the port's wiring; the return falls back to 0).
//  * The process-globals are SEAMS: file-static inline slot pointers the
//    host binds to the real mirrors and the test binds to fixtures. The
//    _menuwk* parameter is passed through as-is (the original reads it
//    directly; no seam).
//  * dstA / dstB (the rows' move records, the 32-bit word at row +0xc) are
//    HOST pointers: they resolve through the command_attach shadow by ROW
//    INDEX (menu_attach_shadow.h menuRowMove; the builder
//    Entry_MenuCommandSprite_0 keeps the full pointer there), not by an
//    8-byte host read of the raw row. They are SprMoveEntry records: the
//    stores at +0x24 / +0x28 / +0x34 go to the named fields tgtX / tgtY /
//    done (sprmove_entry.h) — those offsets on a 32-bit build, +8 on a
//    64-bit host (the two output pointers widen).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Allmenu_Arrow_Psmove() in native_ports.h:5781 stays no-op;
//  at integration a forwarder calls impl_Allmenu_Arrow_Psmove as-is (the
//  signature matches the stub: (void*, int)). The seams are bound there
//  (MMenu_Gettop in native_ports.h, the command_attach / menu_entrytable /
//  pmenufunc mirrors in the session state). Until then the byte-exact test
//  (tests/allmenu_arrow_psmove_test.cpp) is the only consumer; it supplies
//  recording fixtures for every seam.
#pragma once

#include <cstddef>
#include <cstdint>

#include "menu_attach_shadow.h"   // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"        // SprMoveEntry: tgtX / tgtY / done at the host offsets of f24 / f28 / f34

namespace dgf {

namespace allmenu_arrow_psmove_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c45)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// 0x6f32f0 command_attach (row stride 0x94; word +0xc of each row is the
// move-record pointer): resolved through the shadow, menuRowMove(row)
// (menu_attach_shadow.h) — not a seam of this header any more.
inline uint8_t* p_menuEntrytable = nullptr;   // 0x616918 (8-byte rows; w0 =
                                              //   the row count)
inline int*     p_pmenufunc      = nullptr;   // 0x6f5874 (the 4-word
                                              //   pmenufunc block: [0]
                                              //   0x6f5874 / [1] 0x6f5878 /
                                              //   [2] 0x6f587c / [3]
                                              //   0x6f5880)

}  // namespace allmenu_arrow_psmove_detail

// ── Allmenu_Arrow_Psmove (0x21f5dd) — the byte-exact port ───────────────────
// Signature matches the native_ports.h stub (void*, int) so the future
// forwarder calls impl_Allmenu_Arrow_Psmove as-is. The 17 operations in the
// ORIGINAL's address order: 1 call, 10 reads, 6 stores.
inline void impl_Allmenu_Arrow_Psmove(void* wk, int target) {
    namespace am = allmenu_arrow_psmove_detail;
    const uint8_t* w = static_cast<const uint8_t*>(wk);

    // 0021f5ea: bl MMenu_Gettop — ret = MMenu_Gettop(wk)
    int ret = 0;
    if (am::s_menuGettop) ret = am::s_menuGettop(wk);

    // 0021f5f2: ldrsh.w lr, [r5,#0x0] — type = (int16)(wk+0x0)
    const int type = *reinterpret_cast<const int16_t*>(w);

    // 0021f5fe: ldr.w r1, [r3,#0x49c] — pm2 = pmenufunc[2] (0x6f587c)
    int pm2 = 0;
    if (am::p_pmenufunc) pm2 = am::p_pmenufunc[2];

    // 0021f608: ldrsh.w r5, [r5,#0xa] — sel = (int16)(wk+0xa)
    const int sel = *reinterpret_cast<const int16_t*>(w + 0xa);

    // 0021f60e: ldr.w r1, [r2,lr,lsl #0x3] — t = menu_entrytable[type].w0
    int t = 0;
    if (am::p_menuEntrytable)
        t = *reinterpret_cast<int*>(am::p_menuEntrytable + static_cast<ptrdiff_t>(type) * 8);

    // 0021f612: ldr.w r9, [r3,#0x4a0] — pm3 = pmenufunc[3] (0x6f5880)
    int pm3 = 0;
    if (am::p_pmenufunc) pm3 = am::p_pmenufunc[3];

    // 0021f616: ldr.w r12, [r3,#0x498] — pm1 = pmenufunc[1] (0x6f5878)
    int pm1 = 0;
    if (am::p_pmenufunc) pm1 = am::p_pmenufunc[1];

    // 0021f61a: ldr.w r10, [r3,#0x494] — pm0 = pmenufunc[0] (0x6f5874)
    int pm0 = 0;
    if (am::p_pmenufunc) pm0 = am::p_pmenufunc[0];

    // 0021f620/0021f626/0021f62a: v28 = (pm3+0x38)*(sel-ret) + pm1
    const int v28 = (pm3 + 0x38) * (sel - ret) + pm1;

    // 0021f62e: ldr.w r3, [r11,#0xc] — dstA = *(base + 0x94*t + 0xc)
    // = the row t's move record (the host-width shadow of the row's +0xc word)
    void* dstA = menuRowMove(t);

    // 0021f632/0021f634: v24 = pm2*(ret-sel) + pm0
    const int v24 = pm2 * (ret - sel) + pm0;

    // 0021f638/0021f63e/0021f640: the first store block (order 0x34,0x28,0x24)
    // = SprMoveEntry done (f34), tgtY (f28), tgtX (f24)
    if (dstA) {
        auto* const mvA = static_cast<SprMoveEntry*>(dstA);
        mvA->done = 0;
        mvA->tgtY = target + v28;
        mvA->tgtX = v24;
    }

    // 0021f642: ldr.w r3, [r2,lr,lsl #0x3] — t2 = menu_entrytable[type].w0
    // (RE-READ: the original re-fetches the row count before the second
    // block; a mid-call mutation of the table would change dstB)
    int t2 = 0;
    if (am::p_menuEntrytable)
        t2 = *reinterpret_cast<int*>(am::p_menuEntrytable + static_cast<ptrdiff_t>(type) * 8);

    // 0021f646/0021f64a/0021f64c: dstB = *(base + 0x94*(t2+1) + 0xc)
    // = *(base + 0x94*t2 + 0xa0)  (0x94 + 0xc = 0xa0)
    // = the row t2+1's move record (shadow)
    void* dstB = menuRowMove(t2 + 1);

    // 0021f64e/0021f650/0021f652: the second store block (order 0x24,0x28,0x34)
    // = SprMoveEntry tgtX (f24), tgtY (f28), done (f34)
    if (dstB) {
        auto* const mvB = static_cast<SprMoveEntry*>(dstB);
        mvB->tgtX = v24;
        mvB->tgtY = target + v28;
        mvB->done = 0;
    }
}

}  // namespace dgf
