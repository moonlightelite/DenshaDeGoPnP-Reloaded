// hud_gameitem.h - the ITEM PANEL of the original's in-game HUD: the two boxes (slot A, slot B) of the Enjoy mode that show which item
// the player carries, how many uses are left, and that glow while the item runs. The panel exists in every run (initGameSp builds it
// unconditionally) but only slides in when the Enjoy flag (dia_status+0x20, GameState::diaStatus20) is set (inGameSp, hud_gamesp.h).
//
// Ported from the original ELF (Ghidra and Binary Ninja pseudo-C read side by side, every offset and literal checked against the raw
// Thumb-2 disassembly 0x1d02f8..0x1d0cc4):
//
//   0x1d02f8 __itemcnt   0x1d03a0 setGameItem   0x1d03b8 initGameItem   0x1d06c8 inGameItem   0x1d0704 outGameItem
//   0x1d0730 changeGameItemStatus   0x1d0750 freeGameItem   0x1d0790 procGameItem
//
// The state block is 0x6d4a60..0x6d4acf (`gameitem`), here the GameState::gameItem* fields (game_loop.h) - ONE store for every function:
//   +0x00 mode (0 = not built, 1 = hidden/idle, 2 = sliding in, 3 = in, 4 = sliding out)   +0x04 fade value (0..0x80, +-8 per frame)
//   +0x08 / +0x0c item index of slot A / B BY VALUE (setGameItem a / c)   +0x10 / +0x14 the remaining-use counts of slot A / B BY ADDRESS
//   (setGameItem p1 / p2: dia_status+0x28 / +0x30, so the digit follows controlItem's decrement)   +0x18 / +0x1c slot A / B status (1 while
//   its item runs; changeGameItemStatus)   +0x20 / +0x24 the slot's frame timer (reset by changeGameItemStatus, frozen while paused)
//   +0x28 a shared 60-frame timer   +0x2c the sprattach group   +0x30 its slowdown sprmove   +0x34.. 14 sprite records (7 per slot)   +0x6c count (14).
//
// The 7 sprites of a slot (index in the pool, template depth, texture, attach offset (dx, dy) inside the slot box; slot B is 0x35 to the right):
//   0 fast  d=0x44 big tex 0x37  (0, 0)         the box frame
//   1 crop  d=0x42 big tex 0x39  (0x11, 0x14)   the glow (flags 0x40000000 = additive); its alpha is the "pulse" while the item runs
//   2 fast  d=0x42 big tex 0x3a  (0 | 0xf, 0x32) a label strip (u 160 / 200, w 40 / 48); its alpha multiplier is cleared every frame: never visible
//   3 fast  d=0x41 big tex 0x38  (0, 0)         the start flash overlay (alpha = the flash word: (0x20 - t) * 4 in the first 33 frames of a use)
//   4 crop  d=0x43 gamespman tex 0xab + item index (0x1c, 0x1a), w 40, vertex colours 808080 6a6a6a 6a6a6a 555555: the icon, scaled up and
//                                               faded each loop of the 60-frame pulse (the "ripple")
//   5 crop  same as 4                          the icon itself
//   6 fast  d=0x41 big tex 0x3a  (0x22, 0x1c)   the remaining-use digit (w 16; u = count * 16, __itemcnt)
//
// Included at the end of native_ports.h (the entry points are forward-declared there).
#pragma once

#include "hud_recops.h"
#include <cstdio>
#include <cstdlib>
#include "../gamelogic/game_loop.h"

namespace dgf {
namespace gameitem {

inline constexpr int kSlots = 2;
inline constexpr int kPerSlot = 7;  // sprites per slot (stride 28 bytes in the state block)
inline constexpr int kSprites = 14; // 0xe, [0x6d4acc]
inline constexpr int kSlotDx = 0x35;  // r8 += 0x35 per slot (0x1d0666)

enum Mode : int { kNone = 0, kHidden = 1, kSlideIn = 2, kIn = 3, kSlideOut = 4 };

// The panel's group base: hidden above the screen at (240, -180) (entrySprAttachID(-1, 0xf0, -0xb4, 0xe), 0x1d03f8..0x1d040a, outGameItem
// 0x1d071a..0x1d0722) and slid down to (240, 20) by inGameItem (0x1d06e8..0x1d06f4).
inline constexpr int kHomeX = 0xf0;
inline constexpr int kHomeY = -0xb4;
inline constexpr int kShownY = 0x14;

// The "alphatbl" (0x5bd850) word indices the proc and init touch.
inline int* alphaTbl(GameState* s) { return s->gameItemAlphaTbl ? static_cast<int*>(s->gameItemAlphaTbl) : s->gameItemAlpha; }

}  // namespace gameitem

// 0x1d03a0 setGameItem(int a, int* p1, int c, int* p2): remember the item index of both slots (by value) and where their counts live.
inline void setGameItem(int a, void* p1, int c, void* p2) {
    auto* s = nativeGameSession();
    if (!s) return;
    s->gameItemA = a;
    s->gameItemC = c;
    s->gameItemSlotValPtr[0] = p1;
    s->gameItemSlotValPtr[1] = p2;
}

// 0x1d02f8 __itemcnt(slot) [the .constprop.228 clone: the second argument of the source is dropped]: the remaining-use digit of a slot. The
// digit sprite shows cell `count` (u = count << 4, +0x28); the vertex colours (RGB only, the alpha byte is kept, the odd words are cleared)
// are 0x6c6040 for more than one use left, 0x2c6464 for exactly one, 0x202464 for none (the pool words at 0x1d0370 / 0x1d0380 / 0x1d0390).
inline void __itemcnt(GameState* s, int slot) {
    void* rec = s->gameItemCntRec[slot];
    if (!rec) return;  // (the original is unguarded)
    int count = 0;
    if (s->gameItemSlotValPtr[slot]) count = *static_cast<const int*>(s->gameItemSlotValPtr[slot]);
    hudsp::WU(rec, 0x28, static_cast<uint32_t>(count << 4));
    const uint32_t col = (count > 1) ? 0x6c6040u : (count == 1 ? 0x2c6464u : 0x202464u);
    static const uint32_t kEven[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kEven) {
        hudsp::WU(rec, off, (hudsp::RU(rec, off) & 0xff000000u) | col);
        hudsp::WU(rec, off + 4, 0);
    }
}

// 0x1d0730 changeGameItemStatus(int slot, int v): the slot's status (1 = its item runs) and its frame timer back to 0.
inline void changeGameItemStatus(int slot, int v) {
    auto* s = nativeGameSession();
    if (!s || slot < 0 || slot >= gameitem::kSlots) return;
    s->gameItemSlotFlag[slot] = v;   // block[(slot + 6) * 4] = +0x18 / +0x1c
    s->gameItemSlotTimer[slot] = 0;  // block[(slot + 8) * 4] = +0x20 / +0x24
}

// 0x1d03b8 initGameItem(): (initGameSp, unconditionally, after initChainScore) build the panel hidden: cancel what was there, mode 1,
// fade 0, status / timers of both slots 0 (the shared 60-frame timer is NOT reset), the sprattach group of 14 at (240, -180) with its
// slowdown move (0.2), then the seven sprites of each slot (see the file header), then __itemcnt(slot).
inline void initGameItem() {
    auto* s = nativeGameSession();
    if (!s) return;
    cancelSprAttach(&s->gameItemAttach);
    cancelSprMove(&s->gameItemFlagPtr);
    for (int i = 0; i < gameitem::kSprites; ++i)
        if (s->gameItemSprites[i]) cancelSprite(&s->gameItemSprites[i]);
    s->gameItemRec = s->gameItemSprites;
    s->gameItemCount = gameitem::kSprites;       // 0xe -> [0x6d4acc]
    s->gameItemMode = gameitem::kHidden;         // gameitem = 1
    s->gameItemVal = 0;                          // [0x6d4a64]
    s->gameItemSlotFlag[0] = s->gameItemSlotFlag[1] = 0;
    s->gameItemSlotTimer[0] = s->gameItemSlotTimer[1] = 0;
    s->gameItemAlphaTbl = s->gameItemAlphaTbl ? s->gameItemAlphaTbl : static_cast<void*>(s->gameItemAlpha);
    int* tbl = gameitem::alphaTbl(s);
    s->gameItemAttach = entrySprAttachID(-1, gameitem::kHomeX, gameitem::kHomeY, gameitem::kSprites);
    auto* g = static_cast<gfx::SprAttachGroup*>(s->gameItemAttach);
    s->gameItemFlagPtr = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;  // s0 = 0x3e4ccccd

    // initGameItem()::sp (0x5bd820, rd.py: 0 0 0 0 808080 0 -999 -999 1000 1000 0 0): the flags and the depth are rewritten per sprite.
    RegSprite sp = {};
    sp.field10 = 0x808080;
    sp.cropWidth = -999;
    sp.cropHeight = -999;
    sp.field20 = 0x1000;
    sp.field24 = 0x1000;
    void* const big = s->spManTxmBig;   // DAT_006d4b98
    void* const small = s->gameSpMan;   // gamespman (0x6d4b94)
    const int kind[2] = {s->gameItemA, s->gameItemC};
    for (int k = 0; k < gameitem::kSlots; ++k) {
        const int id = k * gameitem::kPerSlot;
        const int dx = k * gameitem::kSlotDx;
        void** P = &s->gameItemSprites[id];
        sp.field04 = 0x44;  // 0
        sp.flags = 0;
        P[0] = entryFastSprite(nullptr, getTxmDatHead(big, 0x37), &sp);
        setSprAttach(s->gameItemAttach, id + 0, P[0], dx, 0);
        sp.flags = 0x40000000u;  // 1: additive glow
        sp.field04 = 0x42;
        P[1] = entrySprite(nullptr, getTxmDatHead(big, 0x39), &sp);
        setSprAttach(s->gameItemAttach, id + 1, P[1], dx + 0x11, 0x14);
        sp.field04 = 0x42;  // 2
        sp.flags = 0;
        P[2] = entryFastSprite(nullptr, getTxmDatHead(big, 0x3a), &sp);
        if (P[2]) {
            if (k == 0) {
                hudsp::WI(P[2], 0x28, 160);
                hudsp::WI(P[2], 0x20, 0x28);
            } else {
                hudsp::WI(P[2], 0x28, 200);
                hudsp::WI(P[2], 0x20, 0x30);
            }
        }
        setSprAttach(s->gameItemAttach, id + 2, P[2], k == 0 ? dx : dx + 0xf, 0x32);
        sp.flags = 0;  // 3
        sp.field04 = 0x41;
        P[3] = entryFastSprite(nullptr, getTxmDatHead(big, 0x38), &sp);
        setSprAttach(s->gameItemAttach, id + 3, P[3], dx, 0);
        tbl[id + 3] = 0;  // *(alphatbl + slot_id * 4 + 0xc) = 0 (0x1d057a)
        for (int j = 4; j <= 5; ++j) {  // 4 and 5: the icon and its ripple copy
            sp.flags = 0x8000;
            sp.field04 = 0x43;
            P[j] = entrySprite(nullptr, getTxmDatHead(small, kind[k] + 0xab), &sp);
            if (P[j]) hudsp::WI(P[j], 0x20, 0x28);
            setSprAttach(s->gameItemAttach, id + j, P[j], dx + 0x1c, 0x1a);
            if (P[j]) {
                hudsp::WU(P[j], 0x30, 0x808080); hudsp::WU(P[j], 0x34, 0);
                hudsp::WU(P[j], 0x38, 0x6a6a6a); hudsp::WU(P[j], 0x3c, 0);
                hudsp::WU(P[j], 0x40, 0x6a6a6a); hudsp::WU(P[j], 0x44, 0);
                hudsp::WU(P[j], 0x48, 0x555555); hudsp::WU(P[j], 0x4c, 0);
            }
        }
        sp.flags = 0;  // 6: the digit
        sp.field04 = 0x41;
        P[6] = entryFastSprite(nullptr, getTxmDatHead(big, 0x3a), &sp);
        if (P[6]) hudsp::WI(P[6], 0x20, 0x10);
        setSprAttach(s->gameItemAttach, id + 6, P[6], dx + 0x22, 0x1c);
        s->gameItemSlotRec[k] = P[4];  // procGameItem scales this record
        s->gameItemCntRec[k] = P[6];   // __itemcnt colours this one
        __itemcnt(s, k);
    }
}

// 0x1d06c8 inGameItem(): (inGameSp, only when the Enjoy flag is set) slide the panel in to (240, 20). Hidden (1) or sliding out (4) only.
inline void inGameItem() {
    auto* s = nativeGameSession();
    if (!s) return;
    if (s->gameItemMode != gameitem::kHidden && s->gameItemMode != gameitem::kSlideOut) return;
    setSprMoveTo(s->gameItemFlagPtr, gameitem::kHomeX, gameitem::kShownY);  // tgt (240, 20), done = 0
    s->gameItemMode = gameitem::kSlideIn;
    s->gameItemTimer60 = 0;      // [0x6d4a88]
    int* tbl = gameitem::alphaTbl(s);
    tbl[9] = 0;                  // str r1,[r2,#84]: 0x5bd874
    tbl[2] = 0;                  // str r1,[r2,#56]: 0x5bd858
}

// 0x1d0704 outGameItem(): slide the panel back up to (240, -180) while it slides in (2) or is in (3) (the original tests mode - 2 <= 1).
inline void outGameItem() {
    auto* s = nativeGameSession();
    if (!s) return;
    if (static_cast<unsigned>(s->gameItemMode - 2) > 1u) return;
    setSprMoveTo(s->gameItemFlagPtr, gameitem::kHomeX, gameitem::kHomeY);  // tgt (240, -180), done = 0
    s->gameItemMode = gameitem::kSlideOut;
}

// 0x1d0750 freeGameItem(): (freeGameSp) cancel the group, the move and the 14 sprites; mode 0.
inline void freeGameItem() {
    auto* s = nativeGameSession();
    if (!s) return;
    cancelSprAttach(&s->gameItemAttach);
    cancelSprMove(&s->gameItemFlagPtr);
    for (int i = 0; i < gameitem::kSprites; ++i)
        if (s->gameItemSprites[i]) cancelSprite(&s->gameItemSprites[i]);
    s->gameItemMode = gameitem::kNone;
}

// 0x1d0790 procGameItem(): the per-frame driver (procGameSp, after procChainScore).
//   mode 1: done latch of the move -> 4, then as 4.   mode 4: fade -= 8 (>= 0).   mode 2: fade += 8, the done latch -> 3, clamp 0x80.
//   mode 3 (the panel is in): fade += 8 (clamp 0x80), then per slot:
//     idle (status 0): slot record scale 0x1000; pulse word (tbl[7i+4]) 0x80; scale word (tbl[7i+2]) = (count != 0) ? timer60 * 0x50 / 60 + 0x10 : 0;
//                      flash word (tbl[7i+3]) 0;
//     running: m = timer % 60; slot record scale = m * 0xa00 / 60 + 0x1000 (both axes); pulse word = 0x80 - m * 0x80 / 60;
//              timer <= 0x20: flash word = (0x20 - timer) * 4; the timer advances unless GameCondition bit 1 (pause) is set;
//              timer <= 0x10 (after the advance): scale word = (0x10 - timer) * 8;
//     then __itemcnt(slot);   after both slots the shared timer60 advances, 0x3c wraps to 0 (the value 0x3c itself exists for a frame).
//   every mode: the scale words [2] and [9] are cleared, and every sprite's alpha = round(gameSpAnim * fade / 128) * tbl[i] / 128 (truncating).
inline void procGameItem() {
    auto* s = nativeGameSession();
    if (!s) return;
    // The original's truncating signed round(x/128): (prod < 0 ? prod + 0x7f : prod) >> 7.
    auto r128 = [](int p) { int r = p; if (r < 0) r += 0x7f; r >>= 7; return r; };
    const bool flag = sprMoveDone(s->gameItemFlagPtr);  // *(0x6d4a90 + 0x34) == 1
    int* tbl = gameitem::alphaTbl(s);
    switch (s->gameItemMode) {
    case 1:  // 0x1d07b2
        if (flag) s->gameItemMode = 4;  // 0x1d07c0..0x1d07c6
        [[fallthrough]];
    case 4:  // 0x1d07c8
        s->gameItemVal -= 8;  // 0x1d07d4
        if (s->gameItemVal < 0) s->gameItemVal = 0;  // bmi 0x1d09f4
        break;
    case 2:  // 0x1d092e: += 8 BEFORE the latch, no animator
        s->gameItemVal += 8;
        if (flag) s->gameItemMode = 3;
        if (s->gameItemVal > 0x80) s->gameItemVal = 0x80;
        break;
    case 3: {  // 0x1d08a6: the animator, no exit
        s->gameItemVal += 8;
        if (s->gameItemVal > 0x80) s->gameItemVal = 0x80;
        for (int i = 0; i < gameitem::kSlots; i++) {
            const int* vp = static_cast<const int*>(s->gameItemSlotValPtr[i]);
            void* rec = s->gameItemSlotRec[i];
            if (s->gameItemSlotFlag[i] == 0) {  // idle: 0x1d08de..0x1d08fa
                if (rec) { hudsp::WI(rec, 0x60, 0x1000); hudsp::WI(rec, 0x5c, 0x1000); }
                tbl[7 * i + 4] = 0x80;  // pulse
                int sc = 0;
                if (vp && *vp != 0) sc = (s->gameItemTimer60 * 0x50) / 60 + 0x10;  // the shared timer
                tbl[7 * i + 2] = sc;    // scale (cleared again below before anything reads it)
                tbl[7 * i + 3] = 0;     // flash
            } else {  // running: 0x1d0960..0x1d09d8
                int t = s->gameItemSlotTimer[i];
                const int m = t % 60;
                const int scale = (m * 0xa00) / 60 + 0x1000;
                if (rec) { hudsp::WI(rec, 0x60, scale); hudsp::WI(rec, 0x5c, scale); }
                tbl[7 * i + 4] = 0x80 - (m * 0x80) / 60;
                if (t <= 0x20) tbl[7 * i + 3] = (0x20 - t) * 4;  // cmp #0x20: the start flash; the flash word is left alone above it
                if ((s->gameCondition & 2) == 0) {  // lsls #0x1e / bmi: bit 1 = pause freezes the timer
                    t = t + 1;
                    s->gameItemSlotTimer[i] = t;
                }
                if (t <= 0x10) tbl[7 * i + 2] = (0x10 - t) * 8;  // the POST-increment t
            }
            __itemcnt(s, i);
        }
        s->gameItemTimer60 += 1;  // the store comes first: 0x3c is reachable for one frame
        if (s->gameItemTimer60 > 0x3c) s->gameItemTimer60 = 0;
        break;
    }
    default:  // 0x1d095a
        break;
    }
    // DGF_GAMEITEM_DBG=1 (diagnostic, default off): the panel's state every call, for the comparison with the original's DUMP of the 0x6d4a60 block.
    static const bool dbg = std::getenv("DGF_GAMEITEM_DBG") != nullptr;
    if (dbg)
        std::fprintf(stderr, "[gameitem] f=%d mode=%d val=%d flag=%d,%d timer=%d,%d t60=%d count=%d,%d use=%d,%d\n", s->sysCount, s->gameItemMode,
                     s->gameItemVal, s->gameItemSlotFlag[0], s->gameItemSlotFlag[1], s->gameItemSlotTimer[0], s->gameItemSlotTimer[1],
                     s->gameItemTimer60, s->itemSlotACount, s->itemSlotBCount, s->useItem[0], s->useItem[1]);
    // EPILOGUE 0x1d07dc (every path): the aux scale words [9] and [2] are zeroed, then the alpha of every sprite.
    tbl[9] = 0;
    tbl[2] = 0;
    const int base = r128(s->gameSpAnim * s->gameItemVal);  // 0x1d07f8..0x1d0806
    if (s->gameItemCount > 0) {
        void** recs = static_cast<void**>(s->gameItemRec);
        if (!recs) return;
        for (int i = 0; i < s->gameItemCount; i++) {
            void* rec = recs[i];
            if (!rec) continue;  // (the original is unguarded)
            const uint32_t a = static_cast<uint32_t>(r128(tbl[i] * base)) << 24;  // 0x1d0826..0x1d084e
            static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
            for (uint32_t off : kOff) hudsp::WU(rec, off, (hudsp::RU(rec, off) & 0xffffffu) | a);
        }
    }
}

}  // namespace dgf
