// src/graphics/allmenu_arrow_pomove.h — the byte-exact port of
// Allmenu_Arrow_Pomove (0x21f519), the all-menu arrow "position move": it
// takes a divisor (param_2) and an x delta (param_3), computes
// div = num / divisor (signed, truncating) where num is either 0x1900
// (field_28 == 0) or y*y (y = the function-local static at 0x6f059bc),
// writes back the cursor-y state (y+8 or -0x48), and positions BOTH command
// items of the selected menu entry: item1 gets (yoff - div) at +0x24, item2
// gets (yoff - div) + div*2 at +0x24, and both get param_3 + xoff at +0x28
// and 0 at +0x34.
//
// Source of truth: Ghidra program `dgf` — Allmenu_Arrow_Pomove @ 0x21f519
// (Thumb; the disassembly lists the entry at 0x21f518, 61 instructions,
// body to 0x21f5d6; the literal pool at 0x21f5d8 is part of the function).
// Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   0021f518: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
//   0021f51c: mov r8, r0               r8 = param
//   0021f51e: sub sp, #0xc
//   0021f520: mov r6, r1               r6 = param_2 (divisor)
//   0021f522: mov r9, r2               r9 = param_3 (x delta)
//   0021f524: movw r4, #0x53e0         r4 low16 = 0x53e0 (movt later)
//   0021f528: bl 0x00219c44            top = MMenu_Gettop(param)
//   0021f52c: ldrsh.w r3, [r8,#0x1c]   r3 = (short)m[0x1c..0x1d] (field_28)
//   0021f530: mov r5, r0               r5 = top
//   0021f532: cmp r3, #0x0
//   0021f534: beq 0x0021f5c8           field_28 == 0 -> zero path
//   ; ── non-zero path ──
//   0021f536: movt r4, #0x6f           r4 = 0x6f053e0 (pmenufunc block base)
//   0021f53a: ldr.w r0, [r4,#0x5dc]    r0 = [0x6f059bc] (Pomove static y)
//   0021f53e: add.w r2, r0, #0x8       local2c = y + 8
//   0021f542: mul r0, r0, r0           num = y * y
//   0021f546: str r2, [sp,#0x4]        [sp+4] = local2c
//   ; (zero path at 0x21f5c8: local2c = -0x48, num = 0x1900, b 0x21f548)
//   0021f548: mov r1, r6               r1 = divisor
//   0021f54a: ldr r6, [0x0021f5d8]     r6 = [literal pool] = 0x6f32f0
//   0021f54c: blx 0x0017c1c8           div = __aeabi_idiv(num, divisor)
//   0021f550: ldrsh.w r7, [r8,#0x0]    r7 = (short)type
//   0021f554: movw r3, #0x6918  ┐
//   0021f55c: movt r3, #0x61    ┘ r3 = 0x616918 (menu_entrytable base)
//   0021f558: ldr.w r1, [r4,#0x49c]    r1 = [0x6f0587c] (pmenufunc0.yMul)
//   0021f560: movs r2, #0x94           r2 = 0x94 (row stride)
//   0021f562: ldrsh.w lr, [r8,#0xa]    lr = (short)sel_index
//   0021f566: ldr.w r12, [r4,#0x494]   r12 = [0x6f05874] (pmenufunc0.yAdd)
//   0021f56a: str r1, [sp,#0x0]        [sp+0] = yMul (spilled)
//   0021f56c: ldr.w r1, [r3,r7,lsl #3] r1 = menu_entrytable[type] (entry)
//   0021f570: rsb r8, lr, r5           r8 = sel_index - top
//   0021f574: ldr.w r10, [r4,#0x4a0]   r10 = [0x6f05880] (pmenufunc0.xMul)
//   0021f578: rsb lr, r5, lr           lr = top - sel_index
//   0021f57c: ldr.w r5, [r4,#0x498]    r5 = [0x6f05878] (pmenufunc0.xAdd)
//   0021f580: mla r11, r2, r1, r6      r11 = command_attach + 0x94*entry
//   0021f584: ldr r1, [sp,#0x4]        r1 = local2c
//   0021f586: add.w r10, r10, #0x38    r10 = xMul + 0x38 (step)
//   0021f58a: str.w r1, [r4,#0x5dc]    [0x6f059bc] = local2c  (WRITE-BACK)
//   0021f58e: mla r10, r10, lr, r5     xoff = (top-sel)*step + xAdd
//   0021f592: ldr r1, [sp,#0x0]        r1 = yMul
//   0021f594: ldr.w r4, [r11,#0xc]     r4 = item1 = row[entry] + 0xc
//   0021f598: mla r12, r1, r8, r12     yoff = (sel-top)*yMul + yAdd
//   0021f59c: movs r1, #0x0            r1 = 0
//   0021f59e: str r1, [r4,#0x34]       *(item1 + 0x34) = 0
//   0021f5a0: rsb r5, r0, r12          a = yoff - div
//   0021f5a4: str r5, [r4,#0x24]       *(item1 + 0x24) = a
//   0021f5a6: add.w r0, r5, r0, lsl #1 b = a + div*2
//   0021f5aa: add.w r5, r9, r10        xd = param_3 + xoff
//   0021f5ae: str r5, [r4,#0x28]       *(item1 + 0x28) = xd
//   0021f5b0: ldr.w r3, [r3,r7,lsl #3] r3 = entry (reloaded)
//   0021f5b4: mla r2, r3, r2, r2       r2 = 0x94*(entry+1)
//   0021f5b8: add r6, r2               r6 = command_attach + 0x94*(entry+1)
//   0021f5ba: ldr r3, [r6,#0xc]        r3 = item2
//   0021f5bc: str r0, [r3,#0x24]       *(item2 + 0x24) = b
//   0021f5be: str r5, [r3,#0x28]       *(item2 + 0x28) = xd
//   0021f5c0: str r1, [r3,#0x34]       *(item2 + 0x34) = 0
//   0021f5c2: add sp, #0xc
//   0021f5c4: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//   ; ── zero path (field_28 == 0) — branches at 0x21f534 ──
//   0021f5c8: mvn r3, #0x47            local2c = -0x48
//   0021f5cc: movt r4, #0x6f
//   0021f5d0: str r3, [sp,#0x4]
//   0021f5d2: mov.w r0, #0x1900        num = 0x1900
//   0021f5d6: b 0x0021f548             join the common path (idiv onward)
//
// Decompiler output (shape identical; the pmenufunc0 field offsets are
// relative to Ghidra's mislocated struct base — the RAW loads are from
// 0x6f053e0+0x494/+0x498/+0x49c/+0x4a0 = 0x6f05874/878/87c/880; the
// `::y` local static is the process-global at 0x6f059bc):
//
//   void Allmenu_Arrow_Pomove(_menuwk *p, int divisor, int xdelta)
//   {
//     int top = MMenu_Gettop(p);
//     int local2c, num;
//     if (p->field_28 == 0) { local2c = -0x48; num = 0x1900; }
//     else { local2c = y + 8; num = y * y; }        // y @ 0x6f059bc
//     int div = num / divisor;                        // __aeabi_idiv, trunc
//     y = local2c;                                    // write-back
//     int yoff = pmenufunc0.yMul * (p->sel_index - top) + pmenufunc0.yAdd;
//     int xoff = (pmenufunc0.xMul + 0x38) * (top - p->sel_index)
//              + pmenufunc0.xAdd;
//     item1 = *(command_attach + entry*0x94 + 0xc);
//     item2 = *(command_attach + entry*0x94 + 0xa0); // row entry+1, +0xc
//     item1[0x34/4] = 0; item1[0x24/4] = yoff - div;
//     item1[0x28/4] = xdelta + xoff;
//     item2[0x24/4] = (yoff - div) + div*2;          // = yoff + div
//     item2[0x28/4] = xdelta + xoff; item2[0x34/4] = 0;
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x616918  menu_entrytable  int32[] — read: entry = table[(short)type]
//                                    (0x21f56c; reloaded at 0x21f5b0)
//   0x6f05874  pmenufunc0[0]   int32   — read: yAdd (0x21f566)
//   0x6f05878  pmenufunc0[1]   int32   — read: xAdd (0x21f57c)
//   0x6f0587c  pmenufunc0[2]   int32   — read: yMul (0x21f558)
//   0x6f05880  pmenufunc0[3]   int32   — read: xMul (0x21f574)
//   0x6f32f0  command_attach   rows    — read: item1 = row[entry] +0xc,
//                                    item2 = row[entry+1] +0xc (0x21f594/0xba);
//                                    stride 0x94 bytes; the host resolves it
//                                    through the shadow (Porting conventions)
//   0x6f059bc  y (Pomove static) int32 — read (0x21f53a, only when
//                                    field_28 != 0) and WRITTEN
//                                    unconditionally (0x21f58a):
//                                    _ZZ20Allmenu_Arrow_PomoveP7_menuwkiiE1y
//
// _menuwk parameter fields (not seams): type short@+0x0, sel_index short@+0xa,
// field_28 short@+0x1c.
//
// ── Callee side-effects (verified) ──────────────────────────────────────────
//   MMenu_Gettop @ 0x219c44:  int MMenu_Gettop(_menuwk*) — PURE (26
//     instructions, no globals, no side effects): reads type short@+0x8,
//     field short@+0xc, sel short@+0xa and returns the top item's row.
//   __aeabi_idiv @ 0x17c1c8:  ARM EABI signed-division RUNTIME HELPER
//     (r0 = r0 / r1, truncating) — not a game function; the port uses C's
//     signed `/`, which is bit-identical (both truncate toward zero).
//
// ── Traps ───────────────────────────────────────────────────────────────────
//  * The `y` static at 0x6f059bc is a FUNCTION-LOCAL static (mangled
//    _ZZ20Allmenu_Arrow_PomoveP7_menuwkiiE1y) — process-global address, read
//    and written by Pomove only.
//  * The write-back [0x6f059bc] = local2c (0x21f58a) happens in the COMMON
//    path (both branches merge at 0x21f548) — AFTER the idiv, BEFORE the
//    item stores. Zero path writes -0x48; non-zero path writes y+8.
//  * __aeabi_idiv is an EABI runtime helper, not a game callee — replayed as
//    C `/` (no seam; the original has no guard against divisor == 0, and
//    neither does the port — the same UB/crash semantics).
//  * The decompiler's `iVar6 + iVar3 * 2` for item2+0x24: the port computes
//    a = yoff - div, then b = a + div*2 — reproducing the exact arithmetic
//    (0x21f5a0/0x21f5a6), not the simplified yoff + div.
//  * Literal pool: 0x21f5d8 = 0x6f32f0 (command_attach base).
//  * field_28 is loaded with ldrsh.w (sign-extended short), NOT ldrh.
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
//    reads as 0; item stores / the y write-back are skipped when unbound.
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
//  The stub dgf::Allmenu_Arrow_Pomove(void*, int, int) in native_ports.h:6485
//  is replaced by a forwarder to impl_AllmenuArrowPomove at integration; the
//  seams are bound there (MMenu_Gettop from native_ports.h and the
//  menu_entrytable / command_attach / pmenufunc0 / y mirrors from
//  src/gamelogic/native_globals.h). Until then the byte-exact test
//  (tests/allmenu_arrow_pomove_test.cpp) is the only consumer; it supplies
//  recording fixtures for every seam.

#pragma once

#include <cstdint>
#include <cstdlib>

#include "menu_attach_shadow.h"   // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"        // SprMoveEntry: tgtX / tgtY / done at the host offsets of f24 / f28 / f34

namespace dgf {

namespace allmenuarrowpomove_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using MenuGettopFn = int (*)(void*);                   // MMenu_Gettop (0x219c44)
inline MenuGettopFn s_menuGettop = nullptr;
inline void bindMenuGettop(MenuGettopFn f) { s_menuGettop = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline int32_t* p_menuEntrytable = nullptr;   // 0x616918
inline int32_t* p_pmenufunc0     = nullptr;   // 0x6f05874 ([0]=yAdd, [1]=xAdd,
                                              //  [2]=yMul, [3]=xMul)
inline int32_t* p_pomoveY        = nullptr;   // 0x6f059bc (Pomove static y)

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

}  // namespace allmenuarrowpomove_detail

// ── Allmenu_Arrow_Pomove (0x21f519) — the byte-exact port ───────────────────
// The operations in the ORIGINAL's address order. Signature matches the
// native_ports.h stub: void Allmenu_Arrow_Pomove(void*, int, int).
inline void impl_AllmenuArrowPomove(void* p, int d1, int d2) {
    namespace ap = allmenuarrowpomove_detail;

    // 0021f528: bl 0x00219c44 — top = MMenu_Gettop(param)
    const int32_t top = ap::s_menuGettop ? ap::s_menuGettop(p) : 0;

    // 0021f52c: ldrsh.w r3, [r8,#0x1c] — f28 = (short)m[0x1c..0x1d]
    const int32_t f28 = ap::m16(p, 0x1c);

    // 0021f532: cmp r3, #0x0; 0021f534: beq 0x21f5c8
    int32_t local2c, num;
    if (f28 == 0) {
        // 0021f5c8: mvn r3, #0x47 — local2c = -0x48
        local2c = -0x48;
        // 0021f5d2: mov.w r0, #0x1900
        num = 0x1900;
        // 0021f5d6: b 0x21f548 (join)
    } else {
        // 0021f53a: ldr.w r0, [r4,#0x5dc] — y = *pomoveY (0x6f059bc)
        const int32_t y = ap::word(ap::p_pomoveY, 0);
        // 0021f53e: add.w r2, r0, #0x8 — local2c = y + 8
        local2c = y + 8;
        // 0021f542: mul r0, r0, r0 — num = y * y
        num = y * y;
    }

    // 0021f548: mov r1, r6; 0021f54c: blx __aeabi_idiv
    // div = num / d1 (signed, truncating — EABI helper replayed as C /)
    const int32_t div = num / d1;

    // 0021f550: ldrsh.w r7, [r8,#0x0] — type
    const int32_t type = ap::m16(p, 0);
    // 0021f562: ldrsh.w lr, [r8,#0xa] — sel_index
    const int32_t sel = ap::m16(p, 0xa);
    // 0021f56c: ldr.w r1, [r3,r7,lsl #3] — entry = menu_entrytable[type]
    const int32_t entry = ap::word(ap::p_menuEntrytable, type);

    // 0021f558: yMul = pmenufunc0[2] (0x6f0587c)
    const int32_t yMul = ap::word(ap::p_pmenufunc0, 2);
    // 0021f566: yAdd = pmenufunc0[0] (0x6f05874)
    const int32_t yAdd = ap::word(ap::p_pmenufunc0, 0);
    // 0021f574: xMul = pmenufunc0[3] (0x6f05880)
    const int32_t xMul = ap::word(ap::p_pmenufunc0, 3);
    // 0021f57c: xAdd = pmenufunc0[1] (0x6f05878)
    const int32_t xAdd = ap::word(ap::p_pmenufunc0, 1);

    // 0021f58a: str.w r1, [r4,#0x5dc] — pomoveY = local2c (WRITE-BACK,
    // common path, unconditionally — after idiv, before the item stores)
    if (ap::p_pomoveY) *ap::p_pomoveY = local2c;

    // 0021f578 `rsb lr, r5, lr` = sel - top; 0021f586/0021f58e: xoff = (xMul+0x38) * (sel - top) + xAdd   (Binary Ninja: r5_3 = arg3 + pm[1] + (pm[3] + 0x38) * (lr - r0))
    // The first port had both products the other way round (the `rsb` operand order read as `Rn - Op2`): the Options pages' cursor arrows glided to
    // a target mirrored about the window top for the nine ticks of a cursor move (originals's ot_ series: the arrow went up while the row moved down).
    // DGF_ARROW_POMOVE_LEGACY=1 restores the first port's swapped products (A/B only).
    static const bool legacySigns = std::getenv("DGF_ARROW_POMOVE_LEGACY") && std::getenv("DGF_ARROW_POMOVE_LEGACY")[0] == '1';
    const int32_t xoff = legacySigns ? (top - sel) * (xMul + 0x38) + xAdd : (sel - top) * (xMul + 0x38) + xAdd;
    // 0021f570 `rsb r8, lr, r5` = top - sel; 0021f598: yoff = yMul * (top - sel) + yAdd   (Binary Ninja: r5_2 = pm[0] + pm[2] * (r0 - lr) - div)
    const int32_t yoff = legacySigns ? (sel - top) * yMul + yAdd : (top - sel) * yMul + yAdd;
    // 0021f594: ldr.w r4, [r11,#0xc] — item1
    void* const item1 = ap::itemAt(entry, 0);

    // 0021f5a0: rsb r5, r0, r12 — a = yoff - div
    const int32_t a = yoff - div;
    // 0021f5a6: add.w r0, r5, r0, lsl #1 — b = a + div*2
    const int32_t b = a + div * 2;
    // 0021f5aa: add.w r5, r9, r10 — xd = d2 + xoff
    const int32_t xd = d2 + xoff;

    if (item1) {
        auto* const mv1 = static_cast<SprMoveEntry*>(item1);
        // 0021f59e: str r1, [r4,#0x34]  (r1 = 0 from 0x21f59c; +0x34 = f34 = done)
        mv1->done = 0;
        // 0021f5a4: str r5, [r4,#0x24]  (+0x24 = f24 = tgtX)
        mv1->tgtX = a;
        // 0021f5ae: str r5, [r4,#0x28]  (+0x28 = f28 = tgtY)
        mv1->tgtY = xd;
    }
    // 0021f5b0..0021f5ba: row entry+1 + item2
    void* const item2 = ap::itemAt(entry, 1);
    if (item2) {
        auto* const mv2 = static_cast<SprMoveEntry*>(item2);
        // 0021f5bc: str r0, [r3,#0x24]
        mv2->tgtX = b;
        // 0021f5be: str r5, [r3,#0x28]
        mv2->tgtY = xd;
        // 0021f5c0: str r1, [r3,#0x34]
        mv2->done = 0;
    }
}

}  // namespace dgf
