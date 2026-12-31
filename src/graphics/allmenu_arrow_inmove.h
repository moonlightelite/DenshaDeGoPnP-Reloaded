// src/graphics/allmenu_arrow_inmove.h — the byte-exact port of
// Allmenu_Arrow_Inmove (0x21ea91), the all-menu arrow "in motion": a
// two-iteration loop (i = 0, 1) that, per iteration, draws the (entry+i)-th
// command item at a computed x offset jittered by rand() % 2 (±0x28), y
// offset, +0x34 = 0, and stores a rand()-derived cursor value into
// rand_cursor[i] = (rand % 2) * 100 + (rand % 8) + 6.
//
// Source of truth: Ghidra program `dgf` — Allmenu_Arrow_Inmove @ 0x21ea91
// (Thumb; the disassembly lists the entry at 0x21ea90, 56 instructions,
// body to 0x21eb3a; the literal pool at 0x21eb40 is part of the function).
// Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   0021ea90: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   0021ea94: movw r5, #0x53e0  ┐
//   0021ea9a: movt r5, #0x6f    ┘ r5 = 0x6f053e0 (pmenufunc block base)
//   0021ea9e: movw r6, #0x6918  ┐
//   0021eab4: movt r6, #0x61    ┘ r6 = 0x616918 (menu_entrytable base)
//   0021ea98: sub sp, #0xc
//   0021eaa2: mov r8, r0               r8 = param
//   0021eaa4: movs r4, #0x0            i = 0 (loop counter)
//   0021eaa6: add.w r10, r5, #0x610    r10 = 0x6f059f0 (rand_cursor base)
//   0021eaaa: bl 0x00219c44            top = MMenu_Gettop(param)
//   0021eaae: mov.w r11, #0x94         r11 = 0x94 (row stride)
//   0021eab2: mov r7, r0               r7 = top
//   0021eab8: str r6, [sp,#0x4]        [sp+4] = 0x616918 (entrytable base)
//   ; ── loop body (i = 0, 1) ──
//   0021eaba: blx 0x0017c340           r0 = rand()  (PLT -> libc rand)
//   0021eabe: ldrsh.w r1, [r8,#0x0]    r1 = (short)type
//   0021eac2: add.w r9, r0, r0, lsr #0x1f  ┐
//   0021eacc: and r9, r9, #0x1          │
//   0021ead4: sub.w r9, r9, r0, lsr #0x1f ┘ r9 = rand() % 2 (truncating idiom)
//   0021eac6: ldr.w r6, [r5,#0x4a0]    r6 = [0x6f05880] (pmenufunc0.xMul)
//   0021eaca: ldr r3, [sp,#0x4]        r3 = 0x616918 (entrytable)
//   0021ead0: ldrsh.w r2, [r8,#0xa]    r2 = (short)sel_index
//   0021ead8: ldr.w lr, [r3,r1,lsl #3] lr = menu_entrytable[type] (entry)
//   0021eadc: add.w r3, r6, #0x38      r3 = xMul + 0x38 (step)
//   0021eae0: ldr.w r6, [r5,#0x498]    r6 = [0x6f05878] (pmenufunc0.xAdd)
//   0021eae4: subs r1, r2, r7          r1 = sel_index - top
//   0021eae6: subs r2, r7, r2          r2 = top - sel_index
//   0021eae8: add.w r0, r9, r9, lsl #2 r0 = (rand%2) * 5
//   0021eaec: add lr, r4               lr = entry + i
//   0021eaee: mla r3, r3, r1, r6       xoff = (sel-top)*step + xAdd
//   0021eaf2: ldr r6, [0x0021eb40]     r6 = [literal pool] = 0x6f32f0
//   0021eaf4: ldr.w r1, [r5,#0x494]    r1 = [0x6f05874] (pmenufunc0.yAdd)
//   0021eaf8: mla lr, r11, lr, r6      lr = command_attach + 0x94*(entry+i)
//   0021eafc: ldr.w r6, [r5,#0x49c]    r6 = [0x6f0587c] (pmenufunc0.yMul)
//   0021eb00: subs r3, #0x14           xoff -= 0x14
//   0021eb02: add.w r3, r3, r0, lsl #3 xoff += (rand%2)*5*8 = (rand%2)*0x28
//   0021eb06: movs r0, #0x0
//   0021eb08: mla r2, r6, r2, r1       yoff = (top-sel)*yMul + yAdd
//   0021eb0c: ldr.w r1, [lr,#0xc]      r1 = item(i) = row[entry+i] + 0xc
//   0021eb10: str r3, [r1,#0x28]       *(item(i) + 0x28) = xoff
//   0021eb12: str r2, [r1,#0x24]       *(item(i) + 0x24) = yoff
//   0021eb14: str r0, [r1,#0x34]       *(item(i) + 0x34) = 0
//   0021eb16: blx 0x0017c340           r0 = rand()  (second rand, per iter)
//   0021eb1a: asrs r3, r0, #0x1f   ┐
//   0021eb1c: movs r2, #0x64         r2 = 100 (loaded mid-idiom)
//   0021eb1e: lsrs r3, r3, #0x1d   │
//   0021eb20: add r0, r3           │
//   0021eb22: and r0, r0, #0x7     │
//   0021eb26: subs r3, r0, r3   ┘ r3 = rand() % 8 (truncating idiom)
//   0021eb28: adds r3, #0x6          r3 = (rand%8) + 6
//   0021eb2a: mla r3, r2, r9, r3     r3 = 100*(rand1%2) + (rand2%8) + 6
//   0021eb2e: str.w r3, [r10,r4,lsl #2]  rand_cursor[i] = r3
//   0021eb32: adds r4, #0x1          i++
//   0021eb34: cmp r4, #0x2
//   0021eb36: bne 0x0021eaba         loop while i != 2
//   0021eb38: add sp, #0xc
//   0021eb3a: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Decompiler output (loop shape identical to the disassembly; the
// pmenufunc0 field offsets are relative to Ghidra's mislocated struct base —
// the RAW loads are from 0x6f053e0+0x494/+0x498/+0x49c/+0x4a0, i.e.
// 0x6f05874/878/87c/880):
//
//   void Allmenu_Arrow_Inmove(_menuwk *p)
//   {
//     int top = MMenu_Gettop(p);
//     for (int i = 0; i != 2; ++i) {
//       int a = rand();
//       int yoff = pmenufunc0.yMul * (top - p->sel_index) + pmenufunc0.yAdd;
//       int xoff = (pmenufunc0.xMul + 0x38) * (p->sel_index - top)
//                + pmenufunc0.xAdd - 0x14 + (a % 2) * 0x28;
//       int* item = (int *)(command_attach +
//          (menu_entrytable[p->type*8] + i) * 0x94 + 0xc);
//       item[0x28/4] = xoff; item[0x24/4] = yoff; item[0x34/4] = 0;
//       int b = rand();
//       rand_cursor[i] = (a % 2) * 100 + b % 8 + 6;
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x616918  menu_entrytable  int32[] — read: entry = table[(short)type]
//                                    (0x21ead8; the base sits in [sp+4] from
//                                    0x21eab8, reloaded each iteration at
//                                    0x21eaca)
//   0x6f05874  pmenufunc0[0]   int32   — read: yAdd (0x21eaf4)
//   0x6f05878  pmenufunc0[1]   int32   — read: xAdd (0x21eae0)
//   0x6f0587c  pmenufunc0[2]   int32   — read: yMul (0x21eafc)
//   0x6f05880  pmenufunc0[3]   int32   — read: xMul (0x21eac6)
//   0x6f32f0  command_attach   rows    — read: item(i) = row[entry+i] +0xc
//                                    (0x21eb0c); stride 0x94 bytes; the host
//                                    resolves it through the shadow (below)
//   0x6f059f0  rand_cursor[0]  int32   — WRITTEN each iteration: 0x21eb2e
//   0x6f059fc  rand_cursor[1]  int32   — WRITTEN each iteration
//
// _menuwk parameter fields (not seams): type short@+0x0, sel_index short@+0xa.
//
// ── Callee side-effects (verified) ──────────────────────────────────────────
//   MMenu_Gettop @ 0x219c44:  int MMenu_Gettop(_menuwk*) — PURE (26
//     instructions, no globals, no side effects): reads type short@+0x8,
//     field short@+0xc, sel short@+0xa and returns the top item's row.
//   rand @ 0x17c340:          PLT wrapper -> libc rand() (int in [0, RAND_MAX]).
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * rand() % 2 and rand() % 8 are COMPILER IDEOMS, not library calls:
//    bias-add + and + bias-sub (0x21eac2..ead4 and 0x21eb1a..eb26) = C's
//    TRUNCATING remainder exactly. The port uses C `%`.
//  * TWO separate rand() calls per iteration: rand1 feeds BOTH the item xoff
//    jitter AND the rand_cursor value (its %2); rand2 (after the three item
//    stores) feeds only rand_cursor (its %8). Order: rand1 -> 3 item stores
//    -> rand2 -> rand_cursor store.
//  * The xoff jitter is (rand%2)*5 computed at 0x21eae8 then *8 at 0x21eb02 —
//    net (rand%2)*0x28.
//  * Literal pool: 0x21eb40 = 0x6f32f0 (command_attach base).
//  * The loop is EXACTLY two iterations (i = 0, 1); MMenu_Gettop runs ONCE,
//    before the loop.
//  * The entrytable base lives in [sp+4] (0x21eab8/0x21eaca) — a spilled
//    constant, not a global.
//
// ── Porting conventions (matching map_free.h) ───────────────────────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * MMenu_Gettop and rand are STATIC functions: SEAMS — bindable function
//    pointers. An unbound seam is skipped (top / rand fall back to 0); the
//    original always calls.
//  * The process-globals are SEAMS: file-static inline slot pointers the host
//    binds to the real mirrors and the test binds to fixtures. A null global
//    reads as 0; item stores / rand_cursor stores are skipped when the item
//    slot is unbound.
//  * The item (the row's move record, the 32-bit word at row +0xc) is a HOST
//    pointer: it resolves through the command_attach shadow by ROW INDEX
//    (menu_attach_shadow.h menuRowMove(entry + i) = the original's
//    `*(command_attach + 0x94 * (entry + i) + 0xc)`; the builder
//    Entry_MenuCommandSprite_0 keeps the full pointer there). A `void**`
//    mirror with the ARM stride of 0x25 words is 0x128 bytes per row on a
//    64-bit host, so the raw row is never read as host pointers.
//  * The item is a SprMoveEntry: the stores at +0x24 / +0x28 / +0x34 go to
//    its named fields tgtX / tgtY / done (sprmove_entry.h), which are those
//    offsets on a 32-bit build and +8 on a 64-bit host (the two output
//    pointers widen).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::Allmenu_Arrow_Inmove(void*) in native_ports.h:6348 is
//  replaced by a forwarder to impl_AllmenuArrowInmove at integration; the
//  seams are bound there (MMenu_Gettop from native_ports.h, rand from
//  native_ports.h's libc mirror, and the menu_entrytable / command_attach /
//  pmenufunc0 / rand_cursor mirrors from src/gamelogic/native_globals.h).
//  Until then the byte-exact test (tests/allmenu_arrow_inmove_test.cpp) is
//  the only consumer; it supplies recording fixtures for every seam.

#pragma once

#include <cstdint>

#include "menu_attach_shadow.h"   // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"        // SprMoveEntry: tgtX / tgtY / done at the host offsets of f24 / f28 / f34

namespace dgf {

namespace allmenuarrowinmove_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c44)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

using RandFn = int (*)(void);                          // rand (0x17c340, PLT)
inline RandFn s_rand = nullptr;
inline void bindRand(RandFn f) { s_rand = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int32_t* p_menuEntrytable = nullptr;   // 0x616918
inline int32_t* p_pmenufunc0     = nullptr;   // 0x6f05874 ([0]=yAdd, [1]=xAdd,
                                              //  [2]=yMul, [3]=xMul)
inline int32_t* p_randCursor     = nullptr;   // 0x6f059f0 (2 words)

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

}  // namespace allmenuarrowinmove_detail

// ── Allmenu_Arrow_Inmove (0x21ea91) — the byte-exact port ───────────────────
// The operations in the ORIGINAL's address order. Signature matches the
// native_ports.h stub: void Allmenu_Arrow_Inmove(void*).
inline void impl_AllmenuArrowInmove(void* p) {
    namespace ai = allmenuarrowinmove_detail;

    // 0021eaaa: bl 0x00219c44 — top = MMenu_Gettop(param) (ONCE, pre-loop)
    const int32_t top = ai::s_menuGettop ? ai::s_menuGettop(p) : 0;

    // 0021eabe: ldrsh.w r1, [r8,#0x0] — type (reloaded per iteration in the
    // original; invariant, so loaded once)
    const int32_t type = ai::m16(p, 0);
    // 0021ead0: ldrsh.w r2, [r8,#0xa] — sel_index (same)
    const int32_t sel = ai::m16(p, 0xa);
    // 0021ead8: ldr.w lr, [r3,r1,lsl #3] — entry = menu_entrytable[type]
    const int32_t entry = ai::word(ai::p_menuEntrytable, type);

    // 0021eaa4: i = 0; 0021eb32/34/36: i++, loop while i != 2
    for (int i = 0; i < 2; ++i) {
        // 0021eaba: blx 0x0017c340 — r1 = rand()
        const int32_t r1 = ai::s_rand ? ai::s_rand() : 0;
        // 0021eac2..0021ead4: r1 % 2 (truncating idiom)
        const int32_t r1mod2 = r1 % 2;

        // 0021eac6: xMul = pmenufunc0[3] (0x6f05880)
        const int32_t xMul = ai::word(ai::p_pmenufunc0, 3);
        // 0021eadc: step = xMul + 0x38
        // 0021eae0: xAdd = pmenufunc0[1] (0x6f05878)
        const int32_t xAdd = ai::word(ai::p_pmenufunc0, 1);
        // 0021eae4/0021eaee/0021eb00/0021eb02:
        // xoff = (sel-top)*step + xAdd - 0x14 + (r1%2)*5*8
        const int32_t xoff = (sel - top) * (xMul + 0x38) + xAdd - 0x14
                             + r1mod2 * 0x28;

        // 0021eaf4: yAdd = pmenufunc0[0] (0x6f05874)
        const int32_t yAdd = ai::word(ai::p_pmenufunc0, 0);
        // 0021eafc: yMul = pmenufunc0[2] (0x6f0587c)
        const int32_t yMul = ai::word(ai::p_pmenufunc0, 2);
        // 0021eae6/0021eb08: yoff = (top-sel)*yMul + yAdd
        const int32_t yoff = (top - sel) * yMul + yAdd;

        // 0021eaf8: lr = command_attach + 0x94*(entry+i)
        // 0021eb0c: ldr.w r1, [lr,#0xc] — item(i)
        void* const item = ai::itemAt(entry, i);
        if (item) {
            auto* const mv = static_cast<SprMoveEntry*>(item);
            // 0021eb10: str r3, [r1,#0x28]  (+0x28 = f28 = tgtY)
            mv->tgtY = xoff;
            // 0021eb12: str r2, [r1,#0x24]  (+0x24 = f24 = tgtX)
            mv->tgtX = yoff;
            // 0021eb14: str r0, [r1,#0x34]  (r0 = 0 from 0x21eb06; +0x34 = f34 = done)
            mv->done = 0;
        }

        // 0021eb16: blx 0x0017c340 — r2 = rand() (AFTER the item stores)
        const int32_t r2 = ai::s_rand ? ai::s_rand() : 0;
        // 0021eb1a..0021eb26: r2 % 8 (truncating idiom)
        // 0021eb1c/0021eb28/0021eb2a: 100*(r1%2) + (r2%8) + 6
        const int32_t rc = r1mod2 * 100 + (r2 % 8) + 6;
        // 0021eb2e: str.w r3, [r10,r4,lsl #2] — rand_cursor[i] = rc
        if (ai::p_randCursor) ai::p_randCursor[i] = rc;
    }
}

}  // namespace dgf
