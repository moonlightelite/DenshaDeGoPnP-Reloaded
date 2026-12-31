// src/graphics/menu_texmap.h — the menu texture-index mapping (the
// _T_entry_command_N tables + the combined menu texture archive) and the
// remaining menu-proc ports: MMenu_Close (0x219b00), MMenu_Gettop (0x219c44),
// MMenu_Incommand (0x21e4cc) and _putmenunomove1 (0x220190).
//
// Source of truth: Ghidra program `dgf` (ARM/little/32/v8, image base 0x8000).
// Every constant below is cited to the original address it came from. The
// four ports mirror the raw disassembly instruction-for-instruction;
// global data they touch (command_attach, the pmenufunc block, gn_denkon)
// are bindable seams (null by default; an unbound seam skips its store /
// takes the documented no-session value), matching the port convention of
// station_int.h / conductor_ui.h / allmenu_arrow_*.h.
//
// ── The combined menu texture archive (deliverable: the offset) ───────────
// The global at 0x6dca74 (read as *0x6dca60+0x14 by the sprite-creation
// call bl 0x213ffc = getTxmDatHead) is set by MenuQueue @ 0x1ef690
// (Ghidra name; the write sites are 0x1ef6ba/0x1ef6c2):
//
//   0x6dca74 = queueTxmDatIDCB(-1, 1, 0x15, 0);
//   0x6dca7c = queueTxmDatIDCB(-1, 1, 0x16, 0x1ef4d1);
//
// i.e. 0x6dca74 is the TXM DAT queue for CD DAT file 0x15 (21) — the
// COMBINED menu texture archive. A combined-archive index N (the words
// dumped from the _T_entry_command_N tables below, e.g. 602) is used
// DIRECTLY as the DAT entry index (the sprite loop at 0x21a60a passes the
// raw table word to getTxmDatHead with no adjustment):
//
//     combined index N  ->  getTxmDatHead(*0x6dca74, N)      (offset 0)
//
// ── The _T_entry_command_N tables (per-menu-type texture refs) ────────────
// Entry_MenuCommandSprite_0 (0x21a3b0) picks the per-type table in its two
// type switches (0x21a4ce for types 0..0xa; 0x21a5f0/0x21a8ca for the rest)
// and stores the per-item table pointer at 0x6f5884
// (0x6f53e0+0x4a4: str.w [r6,#0x4a4]). The sprite loop (0x21a5d2..0x21a65e)
// keeps the in-record offset in r10 (starts 0, 0x21a5c4) and advances it by
// 4 per sprite slot (0x21a64a); slot s of item N reads
//
//     *(table_base + N*stride + s*4)          (r1: 0x21a60a ldr.w [r3,r10])
//
// as the combined-archive index. The per-type bases/strides (the switch
// bodies at 0x21a502 / 0x21ac52 / 0x21ac6c / 0x21ac86 / 0x21aca0 /
// 0x21accc / 0x21ace6 / 0x21ad00):
//
//   menu type 0  -> 0x61e2e8, stride 0x14   (0x21a502: lsl #0x2)  TopMenu
//   menu type 1  -> 0x61e158, stride 0x14   (0x21ac52: lsl #0x2)
//   menu type 2  -> 0x61c6c8, stride 0x50   (0x21ad00: lsl #0x4)
//   menu type 5  -> 0x61cd08, stride 0x50   (0x21ac6c: lsl #0x4)
//   menu type 6  -> 0x61d348, stride 0x50   (0x21ac86: lsl #0x4)
//   menu type 7  -> 0x61d988, stride 0x50   (0x21aca0: lsl #0x4)
//   menu type 8  -> 0x61dfc8, stride 0x14   (0x21accc: lsl #0x2)
//   menu type 10 -> 0x61c538, stride 0x14   (0x21ace6: lsl #0x2)
//
// The table starts at the base (NO header — the first 20 bytes are item 0;
// the "8-byte header" seen in the flat-file view is a layout artifact).
// Record words are the combined-archive indices (see the offset note
// above). The type-0 TopMenu records (0x61e2e8, dumped 0x61e2e8..0x61e337):
//
//   item0 @ 0x61e2e8: (1, 0, 602, 468, 675)
//   item1 @ 0x61e2fc: (1, 0, 607, 469, 681)
//   item2 @ 0x61e310: (1, 0, 608, 470, 682)
//   item3 @ 0x61e324: (1, 0, 609, 471, 683)
//
// so TopMenu item N's slots 0..4 = (1, 0, 602+5N, 468+5N, 675+5N); the
// three non-trivial texture refs of item N are words 2..4
// ((602,468,675) / (607,469,681) / (608,470,682) / (609,471,683)).
//
// MMenu_Close (0x219b00) is ported below (the native_ports.h stub is a
// no-op today; the cutover is in the report). Note: the earlier-landed
// graphics/mmenu.h mmenuClose() matches the 0x219b00 disassembly on all
// stores EXCEPT the last — it writes 0 to the mirror offset +0x04
// (WK_ROW) where the original writes +0x10 (0x6f2b08+0x10 = 0x6f2b18, the
// view-relative +0x04 reset word; the view base is 0x6f2b14 =
// MMenu_GetCurMenuWork (0x219144) = global +0xc). Flagged for the
// orchestrator; this port uses the original's +0x10.

#pragma once
#include <cstddef>
#include <cstdint>

#include "allmenu_arrow_psmove.h"  // impl_Allmenu_Arrow_Psmove (0x21f5dd)
#include "allmenu_arrow_pomove.h"  // impl_AllmenuArrowPomove (0x21f519)
#include "menu_attach_shadow.h"    // menuRowMove: the command_attach row's move pointer (host width)
#include "sprmove_entry.h"         // SprMoveEntry: tgtX / tgtY / done at the host offsets of f24 / f28 / f34

namespace dgf {
namespace gfx {

namespace menu_texmap_detail {

// ── The extracted table data (lock-able constants) ─────────────────────────
// Combined-archive index tables (decimal). Each row = one item; trailing
// zeros were omitted (the tables are zero-extended past the last item).
inline constexpr int kMenuTexTable0Base = 0x61e2e8;  // type 0 (TopMenu), 0x14
inline constexpr int kMenuTexTable1Base = 0x61e158;  // type 1, 0x14
inline constexpr int kMenuTexTable2Base = 0x61c6c8;  // type 2, 0x50
inline constexpr int kMenuTexTable5Base = 0x61cd08;  // type 5, 0x50
inline constexpr int kMenuTexTable6Base = 0x61d348;  // type 6, 0x50
inline constexpr int kMenuTexTable7Base = 0x61d988;  // type 7, 0x50
inline constexpr int kMenuTexTable8Base = 0x61dfc8;  // type 8, 0x14
inline constexpr int kMenuTexTable10Base = 0x61c538; // type 10, 0x14

// TopMenu (type 0, 0x61e2e8, stride 0x14): 4 items.
inline constexpr int kTopMenuTexTable[4][5] = {
    {1, 0, 602, 468, 675},  // item0 @ 0x61e2e8
    {1, 0, 607, 469, 681},  // item1 @ 0x61e2fc
    {1, 0, 608, 470, 682},  // item2 @ 0x61e310
    {1, 0, 609, 471, 683},  // item3 @ 0x61e324
};

// Type 1 (0x61e158, stride 0x14): 2 items.
inline constexpr int kMenuTexTable1[2][5] = {
    {1, 0, 610, 472, 679},  // item0 @ 0x61e158
    {1, 0, 611, 473, 680},  // item1 @ 0x61e16c
};

// Type 2 (0x61c6c8, stride 0x50): 3 items.
inline constexpr int kMenuTexTable2[3][7] = {
    {3, 2, 547, 496, 678},             // item0 @ 0x61c6c8
    {3, 2, 548, 495, 677},             // item1 @ 0x61c718
    {3, 2, 549, 497, 380, 324, 323},   // item2 @ 0x61c768
};

// Type 5 (0x61cd08, stride 0x50): 2 items (no (1,0)/(3,2) header words).
inline constexpr int kMenuTexTable5[2][6] = {
    {369, 373, 381, 377, 391, 379},    // item0 @ 0x61cd08
    {370, 374, 382, 380, 392, 381},    // item1 @ 0x61cd58
};

// Type 6 (0x61d348, stride 0x50): 4 items.
inline constexpr int kMenuTexTable6[4][7] = {
    {3, 2, 689, 486},             // item0 @ 0x61d348
    {3, 2, 690, 487, 380, 327, 328},  // item1 @ 0x61d398
    {3, 2, 691, 488, 381, 4},   // item2 @ 0x61d3e8
    {3, 2, 694, 490, 381, 4},   // item3 @ 0x61d438
};

// Type 7 (0x61d988, stride 0x50): 4 items.
inline constexpr int kMenuTexTable7[4][8] = {
    {3, 2, 429, 479, 380, 324, 342, 325},  // item0 @ 0x61d988
    {3, 2, 430, 480, 380, 324, 323},       // item1 @ 0x61d9d8
    {3, 2, 431, 481, 380, 324, 323},       // item2 @ 0x61da28
    {3, 2, 432, 482, 380, 324, 323},       // item3 @ 0x61da78
};

// Type 8 (0x61dfc8, stride 0x14): 5 items (item5 @ 0x61e02c is zero).
inline constexpr int kMenuTexTable8[5][5] = {
    {1, 0, 612, 474, 684},  // item0 @ 0x61dfc8
    {1, 0, 613, 475, 685},  // item1 @ 0x61dfdc
    {1, 0, 614, 476, 686},  // item2 @ 0x61dff0
    {1, 0, 595, 477, 687},  // item3 @ 0x61e004
    {1, 0, 596, 478, 688},  // item4 @ 0x61e018
};

// Type 10 (0x61c538, stride 0x14): 2 items.
inline constexpr int kMenuTexTable10[2][5] = {
    {1, 0, 605, 499, 642},  // item0 @ 0x61c538
    {1, 0, 606, 498, 379},  // item1 @ 0x61c54c
};

// ── The global-data seams (bindable slot pointers; the reimpl mirrors) ────
// command_attach (0x6f32f0): the 0x94-byte move-record rows; row+0xc holds
// the per-command move record pointer. The host resolves it through the
// shadow, menuRowMove(row) (menu_attach_shadow.h; the same one the
// allmenu_arrow_*.h ports and the builder entry_menu_sprites.h use), not by an
// 8-byte host read of the raw row.
// The pmenufunc0 block (0x6f5874): four ints — [0]=yAdd, [1]=xAdd,
// [2]=yMul, [3]=xMul (the same block the arrow family reads at
// 0x6f53e0+0x494..0x4a0).
inline uint8_t* p_pmenufunc = nullptr;
// gn_denkon (0x6f59f8): the Den-controller-type word the nomove gate tests
// against 4 (the analog Den controller). NOTE: distinct from getIsDencon's
// source 0x6d557c — 0x6f59f8 has no reimpl session field, hence the seam.
inline int* p_gnDenkon = nullptr;
// The menuwk global (0x6f2b08; the 0x68-byte block MMenu_Close operates on
// directly). MMenu_GetCurMenuWork (0x219144) returns 0x6f2b14 = +0xc — the
// _menuwk view the other procs receive as their wk pointer (this header's
// Gettop/nomove/Incommand ports take that pointer; only Close needs the
// raw global). The reimpl's mmenu.h `menuwk()` mirror is the intended bind
// target; unbound = no session (Close is a no-op).
inline uint8_t* p_menuwk = nullptr;
// Command_Color_1 (0x21f971): the row-colour open helper _putmenunomove1
// calls for the first move. No port exists yet (the native_ports.h stub is
// a no-op) — a seam, skipped unbound.
using CommandColor1Fn = void (*)(void*, int);
inline CommandColor1Fn s_commandColor1 = nullptr;

inline void bindPmenufunc(uint8_t* p) { p_pmenufunc = p; }
inline void bindGnDenkon(int* p) { p_gnDenkon = p; }
inline void bindCommandColor1(CommandColor1Fn f) { s_commandColor1 = f; }
inline void bindMenuwk(uint8_t* p) { p_menuwk = p; }

}  // namespace menu_texmap_detail
// ── MMenu_Close (0x219b00) ──────────────────────────────────────────────────
// The menu close-request: arms the transition to __MM_menuclose (0x218f14)
// on the menuwk global (0x6f2b08). Raw disassembly (body 0x219b00..0x219b3a):
//
//   00219b00: movw r3,#0x2b08  ┐
//   00219b04: movt r3,#0x6f   ┘ r3 = 0x6f2b08 (the menuwk global)
//   00219b08: ldr r2,[r3,#0x50]       opclo = *(u32)(base+0x50)
//   00219b0a: cmp r2,#0x1
//   00219b0c: beq 0x219b3a             if opclo == 1: return
//   00219b0e: ldr r1,[r3,#0x4c]       state_fn = *(u32)(base+0x4c)
//   00219b10: movw r2,#0x8f15  ┐
//   00219b14: movt r2,#0x21   ┘ r2 = 0x218f15
//   00219b18: cmp r1,r2
//   00219b1a: beq 0x219b3a             if state_fn == 0x218f15: return
//   00219b1c: push {r4,r5}
//   00219b1e: movw r4,#0xffff          r4 = 0xffff
//   00219b22: ldrh r5,[r3,#0x24]       old24 = (u16)(base+0x24)
//   00219b24: movs r0,#0x1             r0 = 1
//   00219b26: movs r1,#0x0             r1 = 0
//   00219b28: strh r4,[r3,#0x12]       base+0x12 = 0xffff
//   00219b2a: strh r5,[r3,#0x22]       base+0x22 = old24
//   00219b2c: strh r4,[r3,#0x24]       base+0x24 = 0xffff
//   00219b2e: pop {r4,r5}
//   00219b30: str r2,[r3,#0x4c]        base+0x4c = 0x218f15
//   00219b32: strh r0,[r3,#0x26]       base+0x26 = 1
//   00219b34: str r0,[r3,#0x50]        base+0x50 = 1  (opclo)
//   00219b36: strh r1,[r3,#0x28]       base+0x28 = 0
//   00219b38: strh r1,[r3,#0x10]       base+0x10 = 0
//   00219b3a: bx lr
inline void MMenu_Close() {
    namespace d = menu_texmap_detail;
    if (d::p_menuwk == nullptr) return;                        // unbound
    uint8_t* b = d::p_menuwk;
    if (*reinterpret_cast<const uint32_t*>(b + 0x50) == 1) return;  // beq
    if (*reinterpret_cast<const uint32_t*>(b + 0x4c) == 0x218f15) return;  // beq
    const uint16_t old24 = *reinterpret_cast<const uint16_t*>(b + 0x24);
    *reinterpret_cast<uint16_t*>(b + 0x12) = 0xffff;           // strh
    *reinterpret_cast<uint16_t*>(b + 0x22) = old24;            // strh
    *reinterpret_cast<uint16_t*>(b + 0x24) = 0xffff;           // strh
    *reinterpret_cast<uint32_t*>(b + 0x4c) = 0x218f15;         // str
    *reinterpret_cast<uint16_t*>(b + 0x26) = 1;                // strh
    *reinterpret_cast<uint32_t*>(b + 0x50) = 1;                // str
    *reinterpret_cast<uint16_t*>(b + 0x28) = 0;                // strh
    *reinterpret_cast<uint16_t*>(b + 0x10) = 0;                // strh
}


// ── MMenu_Gettop (0x219c44) ────────────────────────────────────────────────
// The menu's top-row clamp. PURE: reads three shorts of the _menuwk view
// and returns a uint. Raw disassembly (26 instructions, body 0x219c44..
// 0x219c82; the push {r4,r5,r6} does not save lr — lr is caller-saved):
//
//   00219c46: ldrh r4,[r0,#0x8]        f8u = (u16)(wk+0x08)
//   00219c48: ldrsh.w r3,[r0,#0xc]     fc  = (s16)(wk+0x0c)
//   00219c4c: ldrh r0,[r0,#0xa]        sel = (u16)(wk+0x0a)  (sel_index)
//   00219c4e: sxth r2,r4               f8  = (s16)f8u
//   00219c50: cmp r3,r2
//   00219c52: it ge
//   00219c54: mov.ge r3,r2             mn  = min(fc, f8)      (signed)
//   00219c56: uxth r1,r3               mnu = (u16)mn
//   00219c58: sxth r3,r1               mns = (s16)mnu
//   00219c5a: uxth r1,r1               (redundant no-op)
//   00219c5c: add.w r6,r3,r3,lsr #0x1f r6  = mns + (mns>>31)   (round down)
//   00219c60: and r5,r1,#0x1
//   00219c64: eor r5,r5,#0x1           r5  = (mnu&1) ^ 1       (1 if even)
//   00219c68: sub.w r0,r0,r6,asr #0x1  r0  = sel - floor(mns/2)
//   00219c6c: add r0,r5
//   00219c6e: sxth r0,r0
//   00219c70: bic.w r0,r0,r0,asr #0x1f if r0 < 0: r0 = 0       (clamp >= 0)
//   00219c74: add r3,r0                sum = mns + clamped
//   00219c76: cmp r3,r2
//   00219c78: it ge
//   00219c7a: sub.ge r1,r4,r1          if sum >= f8: r1 = f8u - mnu (u32 sub)
//   00219c7c: pop {r4,r5,r6}           (flags preserved across the pop)
//   00219c7e: it ge
//   00219c80: sxth.ge r0,r1            return (s16)r1, else the clamped r0
//   00219c82: bx lr
//
// The arrow-family ports (allmenu_arrow_*.h, allmenu_attach_enmove.h) and
// entry_menu_sprites.h each hold an s_menuGettop
// seam of type int(*)(void*); on cutover the host binds them to this port
// (a one-line lambda adapting the uint return).
inline unsigned int MMenu_Gettop(void* wk) {
    const uint8_t* w = static_cast<const uint8_t*>(wk);
    const unsigned f8u = *reinterpret_cast<const uint16_t*>(w + 0x08);  // ldrh r4
    const int fc = *reinterpret_cast<const int16_t*>(w + 0x0c);         // ldrsh r3
    const unsigned sel = *reinterpret_cast<const uint16_t*>(w + 0x0a);  // ldrh r0
    const int f8 = static_cast<int>(static_cast<int16_t>(f8u));         // sxth r2
    const int mn = (fc < f8) ? fc : f8;                                 // mov.ge
    const unsigned mnu = static_cast<unsigned>(static_cast<int16_t>(mn));
    const int mns = static_cast<int>(static_cast<int16_t>(mnu));
    const int r6 = mns + (mns >> 31);                                   // lsr #0x1f
    const int r5 = (static_cast<int>(mnu & 1u)) ^ 1;                    // eor #1
    int r0 = static_cast<int>(sel) - (r6 >> 1);                         // asr #1
    r0 += r5;
    r0 = static_cast<int>(static_cast<int16_t>(r0));                    // sxth
    r0 = r0 & ~(r0 >> 31);                                              // bic
    const int sum = mns + r0;                                           // add r3,r0
    if (sum >= f8) {                                                    // it ge
        const int r1 = static_cast<int>(f8u) - static_cast<int>(mnu);   // sub.ge
        return static_cast<unsigned>(static_cast<int16_t>(r1));         // sxth.ge
    }
    return static_cast<unsigned>(r0);
}

// ── MMenu_Incommand (0x21e4cc) ─────────────────────────────────────────────
// Menu-command dispatch: writes the command row's move targets from the
// pmenufunc block. Raw disassembly (body 0x21e4cc..0x21e50a; the literal
// pool at 0x21e50c holds command_attach = 0x6f32f0):
//
//   0021e4cc: cmp r1,r2                if p2 >= p3: return
//   0021e4ce: bge 0x21e50a
//   0021e4d0: push {r4,r5,r6,r7,lr}
//   0021e4d2: movw r3,#0x53e0  ┐
//   0021e4d8: movt r3,#0x6f    ┘ r3 = 0x6f53e0 (the pmenufunc global base)
//   0021e4d6: ldr r6,[0x21e50c]       r6 = 0x6f32f0 (command_attach)
//   0021e4dc: mov.w lr,#0x94          (row stride)
//   0021e4e0: movs r2,#0x0            (the 0x34 store value)
//   0021e4e2: ldr.w r4,[r3,#0x4a0]    r4 = pm[3] (0x6f5880)
//   0021e4e6: ldr.w r7,[r3,#0x498]    r7 = pm[1] (0x6f5878)
//   0021e4ea: ldr.w r5,[r3,#0x49c]    r5 = pm[2] (0x6f587c)
//   0021e4ee: mla r0,lr,r0,r6         row = command_attach + 0x94*p1
//   0021e4f2: ldr.w r6,[r3,#0x494]    r6 = pm[0] (0x6f5874)
//   0021e4f6: adds r4,#0x38           r4 = pm[3] + 0x38
//   0021e4f8: mla r4,r1,r4,r7         r4 = p2*(pm[3]+0x38) + pm[1]
//   0021e4fc: ldr r3,[r0,#0xc]        rec = *(row + 0xc)
//   0021e4fe: mls r1,r5,r1,r6         r1 = pm[0] - p2*pm[2]
//   0021e502: str r4,[r3,#0x28]       rec+0x28 = p2*(pm[3]+0x38) + pm[1]
//   0021e504: str r2,[r3,#0x34]       rec+0x34 = 0
//   0021e506: str r1,[r3,#0x24]       rec+0x24 = pm[0] - p2*pm[2]
//   0021e508: pop {r4,r5,r6,r7,pc}
//
// (pm[0..3] = the pmenufunc0 block at 0x6f5874; the same four ints the
// arrow family uses: [0] yAdd, [1] xAdd, [2] yMul, [3] xMul.)
inline void MMenu_Incommand(int p1, int p2, int p3) {
    namespace d = menu_texmap_detail;
    if (!(p2 < p3)) return;                                   // cmp; bge
    if (d::p_pmenufunc == nullptr) return;
    const int pm0 = *reinterpret_cast<const int32_t*>(d::p_pmenufunc + 0x0);  // 0x6f5874
    const int pm1 = *reinterpret_cast<const int32_t*>(d::p_pmenufunc + 0x4);  // 0x6f5878
    const int pm2 = *reinterpret_cast<const int32_t*>(d::p_pmenufunc + 0x8);  // 0x6f587c
    const int pm3 = *reinterpret_cast<const int32_t*>(d::p_pmenufunc + 0xc);  // 0x6f5880
    // ldr [r0,#0xc]: row p1's move record (the host-width shadow of the row's
    // +0xc word); an unbuilt row has none (the original would fault).
    auto* r = static_cast<SprMoveEntry*>(menuRowMove(p1));
    if (r == nullptr) return;
    r->tgtY = p2 * (pm3 + 0x38) + pm1;                         // str [r3,#0x28] (f28)
    r->done = 0;                                               // str [r3,#0x34] (f34)
    r->tgtX = pm0 - p2 * pm2;                                  // str [r3,#0x24] (f24)
}

// ── _putmenunomove1 (0x220190) ─────────────────────────────────────────────
// The menu "no-move" arrow driver: advances the arrow one step unless the
// move is exhausted (field_28 > 8) or the controller is the analog Den type
// (gn_denkon == 4). Raw disassembly (body 0x220190..0x2201d6):
//
//   00220190: push {r3,r4,r5,lr}
//   00220192: mov r4,r0                r4 = wk
//   00220194: ldrh r5,[r0,#0x1c]       r5 = (u16)wk->field_28 (0x1c = dec 28)
//   00220196: sxth r3,r5
//   00220198: cmp r3,#0x8
//   0022019a: bgt 0x2201c0             if (s16)field_28 > 8: return 1
//   0022019c: movw r3,#0x59f8  ┐
//   002201a0: movt r3,#0x6f   ┘ r3 = 0x6f59f8
//   002201a4: ldr r3,[r3,#0x0]         r3 = gn_denkon
//   002201a6: cmp r3,#0x4
//   002201a8: beq 0x2201c4             if gn_denkon == 4: return 0
//   002201aa: cbz r5,0x2201c8          if field_28 == 0:
//   002201ac: mov r0,r4               ┐ (else) straight to Pomove
//   002201ae: movs r1,#0xc8           │
//   002201b0: movs r2,#0x0            │
//   002201b2: bl 0x21f518             │ Allmenu_Arrow_Pomove(wk, 200, 0)
//   002201b6: ldrh r3,[r4,#0x1c]      │ (RELOAD field_28 after the calls)
//   002201b8: movs r0,#0x0            │
//   002201ba: adds r3,#0x1            │ field_28++
//   002201bc: strh r3,[r4,#0x1c]      │
//   002201be: pop {r3,r4,r5,pc}       ┘ return 0
//   002201c0: movs r0,#0x1            return 1
//   002201c2: pop ...
//   002201c4: movs r0,#0x0            return 0
//   002201c8: mov r1,r5               ; field_28 == 0 path (r0 = wk, entry
//   002201ca: bl 0x21f970             ;   value still in r0/r1):
//                                       Command_Color_1(wk, field_28)
//   002201ce: mov r0,r4
//   002201d0: mov r1,r5
//   002201d2: bl 0x21f5dc             Allmenu_Arrow_Psmove(wk, field_28)
//   002201d6: b 0x2201ac              (fall into Pomove + the increment)
//
// The two arrow callees are the landed byte-exact ports (impl_Allmenu_
// Arrow_Psmove / impl_AllmenuArrowPomove — called directly, matching the
// original call graph); Command_Color_1 (0x21f971) has no port yet, so it
// is a seam (skipped unbound — the native_ports.h stub for it is a no-op).
// gn_denkon (0x6f59f8) is a distinct global from getIsDencon's source
// (0x6d557c); unbound = 0 (the ==4 gate never fires).
inline int putMenuNomove1(void* wk) {
    namespace d = menu_texmap_detail;
    const uint8_t* w = static_cast<const uint8_t*>(wk);
    const int f1c = *reinterpret_cast<const int16_t*>(w + 0x1c);  // ldrh; sxth
    if (f1c > 8) return 1;                                       // bgt
    const int denkon = d::p_gnDenkon ? *d::p_gnDenkon : 0;       // *0x6f59f8
    if (denkon == 4) return 0;                                   // beq
    if (f1c == 0) {                                              // cbz
        if (d::s_commandColor1) d::s_commandColor1(wk, f1c);     // bl 0x21f970
        impl_Allmenu_Arrow_Psmove(wk, f1c);                      // bl 0x21f5dc
    }
    impl_AllmenuArrowPomove(wk, 200, 0);                         // bl 0x21f518
    auto* wk8 = static_cast<uint8_t*>(wk);                       // ldrh (reload)
    *reinterpret_cast<uint16_t*>(wk8 + 0x1c) =
        static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(wk8 + 0x1c) + 1);
    return 0;                                                    // movs r0,#0
}

}  // namespace gfx
}  // namespace dgf
