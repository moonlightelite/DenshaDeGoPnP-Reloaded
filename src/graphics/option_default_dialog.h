// option_default_dialog.h - the "Default initialize" dialog of the Options list (row 4), ported from the original binary (Ghidra and Binary Ninja
// read side by side).
//
// The list's row 4 has the next-menu id -1 (mdgroup descriptor 2, nextId {5, 6, 7, 8, -1}): MMenu finishes, MenuTask (0x1ef81c, case 2, state_b != 2)
// starts the sub process 2 = default_choice 0x1eff08 (menu_subprocF[2]) with menu_subProc_real(1, 2) and then runs it once per menu tick
// (menu_subProc_real(0, 0)) until it returns 1, when menuinfo returns to 3 and the MMenu (re-opened by default_choice with MMenu_Open(2)) runs again.
//
//   default_choice(1)   0x1eff08   cm = mn_inCircleMenu(4, 0, 0); cm[1] = 1 (the cursor starts on the second item); initMenuPadPut; entryMenuPadPut(9)
//   default_choice(0)   0x1eff08   when cm.state == 4 (closing) and cm.latched == 1: the cursor on item 0 (Yes): initOptionData, PcmChangeVolume,
//                                  Set_Autoflg, MMenu_Open(2), return 1; on item 1 (No): MMenu_Open(2), mn_outCircleMenu, return 1
//   mn_inCircleMenu     0x1f2150   builds the circle choice menu of cirmenudata row 4 (130, 120, ...): the panel FJ glyph 0xe (slot 0) and glyph 0
//                                  (slot 1), the two texts glyph 6 / 7 (slots 2 / 3), the cursor circle glyph 1 (slot 0x22)
//   procChoiceMenu      0x1a9d4c   the per-tick driver of the choice menu object (states 2 opening, 3 active, 4 closing)
//   __choicemenuin      0x1f1738   the open animation (17 ticks)       __choicemenuout 0x1f1938   the close animation (18 ticks)
//   __show              0x1f1b38   the cursor circle (idle pulse after a move, the decide pulse of 24 ticks)    __free 0x1f1b08   releases the group
//   openChoiceMenu 0x1a9ce4 / inChoiceMenu 0x1a9d28 / outChoiceMenu 0x1a9d3c / closeChoiceMenu 0x1a9d1c / mn_outCircleMenu 0x1f2b7c
//
// The sprites are the FJ menu pack's glyphs (getTxmDatHead(DAT_006dca7c, id)); the slots are the words 0x6dcc10 + 4 n of the original's circle region
// (sprite n of the group 0x6dcc9c, 0x23 slots), kept here as host pointers. The pad prompt (entryMenuPadPut(9)) draws nothing on the keyboard runs.
//
// The same menu serves the sub processes of the priced rows (trainbuyq_choice 0x1f0118: mn_inCircleMenu(0 or 2, cost, credits) = the buy question / the not-enough-
// credits message; trainbuy_choice 0x1f0064: mn_inCircleMenu(1, 0, 0) = the start question): rows 0 / 2 carry the optional counter groups of mn_inCircleMenu
// (cirmenudata +0x4c the price (label sprites 5 / 6, an optional sign 0xe, seven digits 7 .. 13), +0x58 the credits (sign 0x16, digits 0xf .. 0x15), +0x64 the
// balance credits - cost through __put_credit 0x1f1f20 (sign 0x20, eight digits 0x18 .. 0x1f), +0x70 the pulse sprite 0x21 that __show animates).
#pragma once

#include "option_page.h"
#include "hud_recops.h"
#include "record_ghost.h"

#include <cstring>

namespace dgf {
namespace optdlg {

namespace pd = dgf::option_page_data;
using dgf::hudsp::RI;
using dgf::hudsp::RU;
using dgf::hudsp::WI;
using dgf::hudsp::WU;

constexpr int kSlots = 0x23;       // sprite slots of the circle group (0x6dcc10 .. 0x6dcc98)
constexpr int kExtraSlot = 0x21;   // the optional pulse sprite of __show (cirmenudata +0x70)
constexpr int kCursorSlot = 0x22;  // the cursor circle
constexpr int kStateFree = 0, kStateOpened = 1, kStateOpening = 2, kStateActive = 3, kStateClosing = 4;

// the _choicemenu object (0x30 bytes at 0x6ce160 / 0x6ce190; one instance is enough here) and the circle region 0x6dcc04..0x6dcca4
struct Dialog {
    int state = kStateFree;     // +0x00
    int cur = 0;                // +0x04 cursor item
    int frameCnt = 0;           // +0x08
    int latched = 0;            // +0x0c 1 once an item was chosen
    int count = 0;              // +0x10 items
    int columns = 1;            // +0x14
    int jump = 0;               // +0x18 the item the cancel key jumps to (0 none, < 0 no jump)
    int keyIndex = 0;           // +0x2c getMenuKey player
    int F = 0;                  // 0x6dcc04 frame counter of __choicemenuin / __choicemenuout
    int cnt2 = 0;               // 0x6dcc08
    int lastCur = 0;            // 0x6dcc0c the cursor __show saw last
    void* spr[kSlots] = {};     // 0x6dcc10 + 4 n
    void* group = nullptr;      // 0x6dcc9c
    const int32_t* row = nullptr;  // 0x6dcca0 the cirmenudata row
    bool circle = false;        // DAT_006dcca4 != 0
    bool subActive = false;     // default_choice's sub process is running (between its init call and its return)
    int result = 0;             // 0 running, 1 No (nothing changed), 2 Yes (optiondata reset)
    int cancelPending = 0;      // the cancel bit (0x40) of the last tick, applied one tick later (see procChoiceMenu)
    int owner = 0;              // the sub process that built it: 1 = default_choice, 2 = trainbuyq_choice / trainbuy_choice (one circle menu object serves both hosts)
    int rowIdx = 4;             // the cirmenudata row of mn_inCircleMenu(row, cost, credits)
    int cost = 0, credits = 0;  // mn_inCircleMenu's arguments 2 / 3 (the counters' values)
    // The pre-change copy of every sprite that the tick changes (graphics/record_ghost.h, measured on the original's frames)
    recghost::Ghost gh[kSlots];
};
inline Dialog& dlg() {
    static Dialog d;
    return d;
}
// the dialog exists (its sprites or its sub process)
inline bool live() { return dlg().state != kStateFree || dlg().subActive; }
// ... and was built by the sub process `owner` (1 = default_choice, 2 = the priced rows' trainbuyq_choice / trainbuy_choice): each host steps only its own
inline bool liveOwner(int owner) { return live() && dlg().owner == owner; }

// -- colour words: the sprite record keeps four corner colours at +0x30, +0x38, +0x40, +0x48 (r | g << 8 | b << 16 | a << 24) --------------------------------
constexpr uint32_t kCorner[4] = {0x30, 0x38, 0x40, 0x48};
// `word & 0xff000000 | rgb`: the colour with the alpha kept
inline void colourKeepAlpha(void* spr, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3) {
    const uint32_t c[4] = {c0, c1, c2, c3};
    for (int k = 0; k < 4; ++k) WU(spr, kCorner[k], (RU(spr, kCorner[k]) & 0xff000000u) | c[k]);
}
// `word & 0xffffff | alpha << 24`: the alpha with the colour kept
inline void alphaOnly(void* spr, int a) {
    for (int k = 0; k < 4; ++k) WU(spr, kCorner[k], (RU(spr, kCorner[k]) & 0xffffffu) | (static_cast<uint32_t>(a) << 24));
}
// the whole word (a << 24 | rgb) of the four corners
inline void colourAll(void* spr, uint32_t word) {
    for (int k = 0; k < 4; ++k) WU(spr, kCorner[k], word);
}
inline int alphaOf(const void* spr) { return static_cast<int>(RU(spr, 0x30) >> 24); }
// `(x < 0 ? x + 0x7f : x) >> 7`: the signed divide by 128 of the alpha ramps
inline int div128(int x) { return x / 128; }

inline void* fjSprite(int glyph, const RegSprite& reg, bool fast) {
    void* head = optpage::hooks().fjHead ? optpage::hooks().fjHead(glyph) : nullptr;
    if (!head) return nullptr;
    return fast ? entryFastSprite(nullptr, head, &reg) : entrySprite(nullptr, head, &reg);
}

// __free (0x1f1b08): cancelSprAttach(&0x6dcc9c), cancelSprite of the 0x23 slots, 0x6dcc04 = 0 (the host also frees the group's sub array)
inline void freeAll() {
    Dialog& d = dlg();
    for (int i = 0; i < kSlots; ++i) recghost::release(d.gh[i]);
    for (int i = 0; i < kSlots; ++i) cancelSprite(&d.spr[i]);
    if (auto* g = static_cast<gfx::SprAttachGroup*>(d.group)) {
        if (g->sub_ptr) {
            std::free(g->sub_ptr);
            g->sub_ptr = nullptr;
        }
        cancelSprAttach(&d.group);
    }
    d.group = nullptr;
    d.F = 0;
}

// closeChoiceMenu (0x1a9d1c) of the circle pointer: the free callback, state 0
inline void closeCircle() {
    Dialog& d = dlg();
    if (d.circle && d.state != kStateFree) {
        freeAll();
        d.state = kStateFree;
        d.circle = false;
    }
}
// outChoiceMenu (0x1a9d3c) / mn_outCircleMenu (0x1f2b7c): a menu that is opening or active starts to close
inline void outCircle() {
    Dialog& d = dlg();
    if (d.circle && d.state != kStateFree && static_cast<unsigned>(d.state - 2) < 2u) d.state = kStateClosing;
}

// The credit counters' register: __put_credit(10 args)::rsp 0x609118 = {0x8000, 0x28, 0, 0, 0x808080, 0, 0, 0, 0x1000, 0x1000, 0, 0} (the digit sprites of mn_inCircleMenu's price /
// credit groups use it, not mn_inCircleMenu::rsp: the same depth 0x28, no crop)
inline RegSprite putCreditReg() {
    RegSprite rs{};
    rs.flags = static_cast<uint32_t>(pd::kPutCreditRsp[0]);
    rs.field04 = pd::kPutCreditRsp[1];
    rs.field08 = pd::kPutCreditRsp[2];
    rs.field0c = pd::kPutCreditRsp[3];
    rs.field10 = pd::kPutCreditRsp[4];
    rs.field14 = pd::kPutCreditRsp[5];
    rs.field20 = pd::kPutCreditRsp[8];
    rs.field24 = pd::kPutCreditRsp[9];
    rs.field28 = pd::kPutCreditRsp[10];
    return rs;
}
// one digit sprite of a counter (the loop bodies of mn_inCircleMenu 0x1f2150 and __put_credit 0x1f1f20): `v` = the value still to print at this place (|value| / 10^i), colour
// `col` (low 24 bits of the four corners). The glyph frame is the digit * 0x10 (+0x28); a leading zero (i > 0 and nothing left to print) is hidden (+0x20 = 0)
inline void digitSprite(void* spr, int i, int v, uint32_t col) {
    if (!spr) return;
    WI(spr, 0x20, 0x10);
    colourKeepAlpha(spr, col, col, col, col);
    if (i > 0 && v == 0) WI(spr, 0x20, 0);
    else WI(spr, 0x28, (v % 10) * 0x10);
}
inline int absInt(int v) { return (v ^ (v >> 31)) - (v >> 31); }
// __put_credit(value, glyph, x, y, colLo, colHi) 0x1f1f20: the sign (slot 0x20, when value < 0) and the eight digits (slots 0x18 .. 0x1f at x + 0x54 - 12 i) of the balance
inline void putCredit(Dialog& d, int value, int glyph, int x, int y, int colLo, int colHi) {
    const uint32_t col = static_cast<uint32_t>(colHi << 16 | 0xc8 | colLo << 8);
    const RegSprite reg = putCreditReg();
    if (value < 0) {
        void* sp = fjSprite(glyph, reg, true);
        d.spr[0x20] = sp;
        if (sp) {
            setSprAttach(d.group, 0x20, sp, x, y);
            WI(sp, 0x28, 0xa0);
            colourKeepAlpha(sp, col, col, col, col);
            WI(sp, 0x20, 0x10);
        }
    }
    int v = absInt(value);
    int px = x + 0x54;
    for (int i = 0; i < 8; ++i) {
        void* sp = fjSprite(glyph, reg, true);
        d.spr[0x18 + i] = sp;
        if (sp) setSprAttach(d.group, 0x18 + i, sp, px, y);
        digitSprite(sp, i, v, col);
        px -= 0xc;
        v /= 10;
    }
}

// mn_inCircleMenu(rowIdx, cost, credits) (0x1f2150): the circle choice menu of cirmenudata row `rowIdx` (4 = the Default initialize dialog, 0 / 2 = the buy question / the
// not-enough-credits message, 1 = the start question)
inline bool inCircleMenu(int rowIdx = 4, int cost = 0, int credits = 0) {
    Dialog& d = dlg();
    const int32_t* row = pd::kCirmenuRows[rowIdx];
    closeCircle();
    // openChoiceMenu + the callbacks + inChoiceMenu (latched 0, frame 0, state 1 -> 2)
    d = Dialog{};
    d.rowIdx = rowIdx;
    d.cost = cost;
    d.credits = credits;
    d.state = kStateOpening;
    d.cur = row[8];
    d.count = row[6];
    d.columns = row[7];
    d.jump = row[9];
    d.keyIndex = 0;
    d.circle = true;
    d.lastCur = row[8];
    d.row = row;
    d.group = entrySprAttachID(-1, row[0], row[1], kSlots);
    if (!d.group) return false;

    RegSprite rs{};
    rs.flags = static_cast<uint32_t>(pd::kCirRsp[0]);
    rs.field04 = pd::kCirRsp[1];
    rs.field08 = pd::kCirRsp[2];
    rs.field0c = pd::kCirRsp[3];
    rs.field10 = pd::kCirRsp[4];
    rs.field14 = pd::kCirRsp[5];
    rs.field20 = pd::kCirRsp[8];
    rs.field24 = pd::kCirRsp[9];
    rs.field28 = pd::kCirRsp[10];
    // slots 0 and 1: the panel glyphs 0xe and 0 (depth 0x2a, the pivot at the middle of the texture: crop -999), tinted, alpha 0 until __choicemenuin
    rs.cropWidth = rs.cropHeight = static_cast<int32_t>(0xfffffc19);
    rs.flags = 0x8000;
    rs.field04 = 0x2a;
    for (int s = 0; s < 2; ++s) {
        void* spr = fjSprite(s == 0 ? 0xe : 0, rs, false);
        d.spr[s] = spr;
        if (!spr) continue;
        setSprAttach(d.group, s, spr, RI(spr, 0x20) / 2, RI(spr, 0x24) / 2);
        colourKeepAlpha(spr, 0x70715c, 0x4e4e38, 0x4e4e38, 0x181c0c);
    }
    // slots 2 ..: the item texts (fast sprites, depth 0x28, no crop), colour 0x141414
    rs.cropWidth = rs.cropHeight = 0;
    rs.flags = 0x8000;
    rs.field04 = 0x28;
    for (int i = 0; i < 3; ++i) {
        const int32_t* it = row + 10 + 3 * i;
        if (it[0] < 0) continue;
        void* spr = fjSprite(it[0], rs, true);
        d.spr[2 + i] = spr;
        if (!spr) continue;
        setSprAttach(d.group, 2 + i, spr, it[1], it[2]);
        colourKeepAlpha(spr, 0x141414, 0x141414, 0x141414, 0x141414);
    }
    // the optional counter groups (+0x4c, +0x58, +0x64) and the pulse sprite (+0x70) of the other cirmenudata rows (all -1 in rows 1, 3 and 4)
    rs.cropWidth = rs.cropHeight = 0;
    const RegSprite pc = putCreditReg();
    if (row[19] >= 0) {                      // +0x4c the price: the two label sprites (slots 5 / 6), the sign (0xe) and seven digits (7 .. 13 at x + 0x59 - 9 i)
        const int g = row[19], x = row[20], y = row[21];
        rs.flags = 0x8000;
        rs.field04 = 0x28;
        void* a = fjSprite(g, rs, false);
        d.spr[5] = a;
        if (a) {
            setSprAttach(d.group, 5, a, x, y);
            WI(a, 0x20, 0x20);
            colourKeepAlpha(a, 0x141414, 0x141414, 0x141414, 0x141414);
            WI(a, 0x28, 0xa0);
        }
        void* b = fjSprite(g, rs, false);
        d.spr[6] = b;
        if (b) {
            setSprAttach(d.group, 6, b, x + 100, y);
            WI(b, 0x28, 0xc0);
            colourKeepAlpha(b, 0x141414, 0x141414, 0x141414, 0x141414);
            WI(b, 0x20, 0x10);
        }
        if (cost < 0) {
            void* m = fjSprite(g, pc, true);
            d.spr[0xe] = m;
            if (m) {
                setSprAttach(d.group, 0xe, m, x + 0x23, y);
                WI(m, 0x28, 0xa0);
                colourKeepAlpha(m, 0x141414, 0x141414, 0x141414, 0x141414);
                WI(m, 0x20, 0x10);
            }
        }
        int v = absInt(cost);
        int px = x + 0x59;
        for (int i = 0; i < 7; ++i) {
            void* sp = fjSprite(g, pc, true);
            d.spr[7 + i] = sp;
            if (sp) setSprAttach(d.group, 7 + i, sp, px, y);
            digitSprite(sp, i, v, 0x141414);
            px -= 9;
            v /= 10;
        }
    }
    if (row[22] >= 0) {                      // +0x58 the credits: the sign (0x16) and seven digits (0xf .. 0x15 at x + 0x48 - 12 i)
        const int g = row[22], x = row[23], y = row[24];
        if (credits < 0) {
            void* m = fjSprite(g, pc, true);
            d.spr[0x16] = m;
            if (m) {
                setSprAttach(d.group, 0x16, m, x, y);
                colourKeepAlpha(m, 0x96c8, 0x96c8, 0x96c8, 0x96c8);
                WI(m, 0x28, 0xa0);
                WI(m, 0x20, 0x10);
            }
        }
        int v = absInt(credits);
        int px = x + 0x48;
        for (int i = 0; i < 7; ++i) {
            void* sp = fjSprite(g, pc, true);
            d.spr[0xf + i] = sp;
            if (sp) setSprAttach(d.group, 0xf + i, sp, px, y);
            digitSprite(sp, i, v, 0x96c8);
            px -= 0xc;
            v /= 10;
        }
    }
    if (row[25] >= 0) {                      // +0x64 the balance credits - cost
        const int diff = credits - cost;
        if (diff < 0) putCredit(d, diff, row[25], row[26], row[27], 0x3c, 0x1e);
        else putCredit(d, diff, row[25], row[26], row[27], 0x96, 0);
    }
    if (row[28] >= 0) {                      // +0x70 the pulse sprite (slot 0x21): crop (0, -999), animated by __show
        rs.cropWidth = 0;
        rs.cropHeight = static_cast<int32_t>(0xfffffc19);
        rs.flags = 0x8000;
        rs.field04 = 0x28;
        void* sp = fjSprite(row[28], rs, false);
        d.spr[kExtraSlot] = sp;
        if (sp) {
            setSprAttach(d.group, kExtraSlot, sp, row[29], row[30]);
            WI(sp, 0x28, 0xb0);
            colourKeepAlpha(sp, 0x96c8, 0x96c8, 0x96c8, 0x96c8);
            WI(sp, 0x20, 0x30);
        }
    }
    // the cursor circle, glyph 1 (depth 0x29, flags 0x40008000, the pivot at the middle), tint 0x146478
    rs.cropWidth = rs.cropHeight = static_cast<int32_t>(0xfffffc19);
    rs.flags = 0x40008000u;
    rs.field04 = 0x29;
    void* c = fjSprite(1, rs, false);
    d.spr[kCursorSlot] = c;
    if (c) {
        setSprAttach(d.group, kCursorSlot, c, row[4] * row[8] + row[2], row[5] * row[8] + row[3]);
        colourKeepAlpha(c, 0x146478, 0x146478, 0x146478, 0x146478);
    }
    return true;
}

// __choicemenuin (0x1f1738): the open animation, F = 0 .. 16
inline int choiceIn() {
    Dialog& d = dlg();
    const int F = d.F;
    const int i2 = F * 0xc0 + 0x400;
    const int i3 = F * -0x177 + 0x2770;
    void* s0 = d.spr[0];
    void* s1 = d.spr[1];
    if (s0) {
        WI(s0, 0x60, i2);
        WI(s0, 0x5c, i3);
    }
    if (s1) {
        WI(s1, 0x60, i3);
        WI(s1, 0x5c, i2);
    }
    if (s0) alphaOnly(s0, div128(F * 0x380));
    if (s1) alphaOnly(s1, div128(F * 0x300));
    const int disp = F < 8 ? 0 : (F - 8) * 0x10;
    for (int n = 2; n < kExtraSlot; ++n)        // slots 2 .. 0x20 (0x21 is skipped, 0x22 ends the loop)
        if (d.spr[n]) alphaOnly(d.spr[n], div128(pd::kCirAlphatbl[n] * disp));
    d.F = F + 1;
    if (d.F > 0x10) d.cnt2 = 0;
    return d.F > 0x10 ? 1 : 0;
}

// __choicemenuout (0x1f1938): the close animation, F = 17 .. 0. It stores the panel's rotation word (+0x64) where __choicemenuin stores the scales
// (0x1f1968), lowers the alpha only (the compare against the current alpha) and walks slots 2 .. 0x22 with the table at 0x42c620.
inline int choiceOut() {
    Dialog& d = dlg();
    const int F = d.F;
    void* s0 = d.spr[0];
    void* s1 = d.spr[1];
    if (s0) WI(s0, 0x64, F * 0xc0);
    if (s1) {
        WI(s1, 0x60, F * -0x177 + 0x2770);
        WI(s1, 0x5c, F * 0xc0 + 0x400);
    }
    if (s0) {
        const int a = div128(F * 0x380);
        if (a < alphaOf(s0)) alphaOnly(s0, a);
    }
    if (s1) {
        const int a = div128(F * 0x300);
        if (a < alphaOf(s1)) alphaOnly(s1, a);
    }
    const int disp = F < 8 ? 0 : (F - 8) * 0x10;
    for (int k = 0; k < 33; ++k) {
        void* spr = d.spr[2 + k];
        if (!spr) continue;
        const int a = div128(pd::kCirDisptbl[k] * disp);
        if (a < alphaOf(spr)) alphaOnly(spr, a);
    }
    d.F = F - 1;
    return d.F < 0 ? 1 : 0;
}

// __show (0x1f1b38): the confirm callback, called every tick of the active state. The cursor circle: after a move it grows over 10 ticks (scale x 4.0 -> 1.0,
// scale y 0 -> 0.625, alpha 0 -> 0x80); once an item is chosen it expands and fades over 24 ticks and the callback reports completion.
inline int show() {
    Dialog& d = dlg();
    int cur = d.cur;
    if (d.lastCur != cur) {
        optpage::menuSe(1);
        cur = d.cur;
        d.lastCur = cur;
    }
    const int32_t* row = d.row;
    // the pulse sprite (slot 0x21, cirmenudata +0x70: rows 0 / 2): a 64-tick loop on the counter 0x6dcc08 (zeroed when the open animation completes): F < 0x20 the alpha grows 4 F, the
    // x attach offset is row[+0x74] - 8 + (12 F >> 5), the scale word +0x60 (F + 0x20) * 0x80; F >= 0x20 the alpha falls (0x40 - F) * 4, x = row[+0x74] + 4 + ((F - 0x20) * 3 >> 3), +0x60 (0x60 - F) * 0x80
    if (void* p = d.spr[kExtraSlot]) {
        const int F = d.cnt2 % 0x40;
        int dx, a;
        if (F < 0x20) {
            a = F * 4;
            dx = row[29] - 8 + ((F * 12) >> 5);
            WI(p, 0x60, (F + 0x20) * 0x80);
        } else {
            a = (0x40 - F) * 4;
            dx = row[29] + 4 + (((F - 0x20) * 3) >> 3);
            WI(p, 0x60, (0x60 - F) * 0x80);
        }
        if (auto* g = static_cast<gfx::SprAttachGroup*>(d.group))
            if (g->sub_ptr) static_cast<gfx::SprAttachSub*>(g->sub_ptr)[kExtraSlot].dx = dx;
        alphaOnly(p, a);
        d.cnt2 += 1;
        if (d.cnt2 > 0x3f) d.cnt2 = 0;
    }
    void* c = d.spr[kCursorSlot];
    auto place = [&] {      // the circle's attach offsets: the item's grid position (cursor x + step x * (item / columns), ...)
        auto* g = static_cast<gfx::SprAttachGroup*>(d.group);
        if (!g || !g->sub_ptr || !row) return;
        auto* sub = static_cast<gfx::SprAttachSub*>(g->sub_ptr) + kCursorSlot;
        sub->dx = row[2] + row[4] * (cur / d.columns);
        sub->dy = row[3] + row[5] * (cur % d.columns);
    };
    const int f = d.frameCnt;
    if (d.latched == 1) {
        if (c) {
            if (f == 0) place();
            const int fm = f < 0x18 ? f : 0x18;
            const uint32_t a = static_cast<uint32_t>(0x80 - (fm << 7) / 0x18) << 24;
            const int f2 = (fm << 13) / 0x18;
            colourAll(c, a | 0x787878u);
            WI(c, 0x5c, f2 + 0x1000);
            WI(c, 0x60, f2 + 0xa00);
        }
        return f == 0x18 ? 1 : 0;
    }
    if (!c) return 0;
    if (f == 0) place();
    const int fm = f < 10 ? f : 10;
    WI(c, 0x60, fm << 8);
    const uint32_t a = static_cast<uint32_t>((fm << 7) / 10) << 24;
    colourAll(c, a | 0x146478u);
    WI(c, 0x5c, 0x4000 - fm * 0x3000 / 10);
    return 0;
}

// procChoiceMenu (0x1a9d4c) for the one instance; `key` is getMenuKey(0): 0x8000 left (item - 1), 0x2000 right (item + 1) with one column; with more
// columns 0x1000 / 0x4000 step inside the row; 0x40 cancel jumps to `jump`, 0x20 decide chooses the item.
inline void procChoiceMenu(int key) {
    Dialog& d = dlg();
    if (d.state == kStateFree) return;
    // The cancel key (0x40) acts ONE TICK AFTER the decide key in the original's circle menus (measured, not decompiled: procChoiceMenu 0x1a9d4c's 0x40 and 0x20 paths are the same code, and the timeline's
    // `mnkey` word shows both keys at the same tick): the Default dialog's Escape (hold msb2 dE_ against dN_ / dY_: the decide pulse's alpha ladder 0.965 / 0.925 / 0.878 starts one tick later,
    // the Options list is back at key + 29 against + 28) and the priced row's not-enough-credits message answered by Escape (hold mcrdk: the list is back at key + 29, the Returns of hold mcr at key + 28).
    // DGF_DIALOG_CANCEL_LEGACY=1 applies it at once.
    static const bool cancelLegacy = std::getenv("DGF_DIALOG_CANCEL_LEGACY") != nullptr;
    if (!cancelLegacy) {
        if (d.state == kStateActive) {
            const int fresh = key & 0x40;
            key = (key & ~0x40) | d.cancelPending;
            d.cancelPending = fresh;
        } else {
            d.cancelPending = 0;
        }
    }
    if (d.state == kStateActive) {
        if (d.latched != 1) {
            const int count = d.count;
            const int cols = d.columns > 0 ? d.columns : 1;
            if (count > 1) {
                const int rows = (count + cols - 1) / cols;
                const int col = d.cur % cols;
                if (key & 0x8000) {
                    int row = d.cur / cols;
                    int n;
                    do {
                        row -= 1;
                        if (row < 0) row = rows - 1;
                        n = row * cols + col;
                    } while (n < 0 || count <= n);
                    if (d.cur != n) {
                        d.cur = n;
                        d.frameCnt = 0;
                    }
                } else if (key & 0x2000) {
                    int row = d.cur / cols;
                    int n;
                    do {
                        row += 1;
                        int base = row * cols;
                        if (rows <= row) {
                            base = 0;
                            row = 0;
                        }
                        n = col + base;
                    } while (n < 0 || count <= n);
                    if (d.cur != n) {
                        d.cur = n;
                        d.frameCnt = 0;
                    }
                }
                if (cols > 1) {
                    if (key & 0x1000) {
                        d.frameCnt = 0;
                        d.cur = d.cur - 1 < 0 ? count - 1 : d.cur - 1;
                    } else if (key & 0x4000) {
                        d.frameCnt = 0;
                        int ni = d.cur + 1;
                        if (count <= ni) ni = 0;
                        d.cur = ni;
                    }
                }
            }
            // the keys: 0x40 (cancel) with a jump target moves the cursor there and chooses; 0x20 (decide) chooses the current item
            bool choose = false;
            if (key & 0x40) {
                const int jt = d.jump;
                if (jt == 0) {
                    choose = true;
                } else if (jt < 0) {
                    choose = (key & 0x20) != 0;
                } else {
                    if (jt != d.cur) {
                        d.cur = jt;
                        d.frameCnt = 0;
                        show();
                    }
                    choose = true;
                }
            } else if (key & 0x20) {
                choose = true;
            }
            if (choose) {
                optpage::menuSe(2);
                d.latched = 1;
                d.frameCnt = 0;
            }
        }
        if (show() == 1) d.state = kStateClosing;
        d.frameCnt += 1;
    } else if (d.state == kStateClosing) {
        if (choiceOut() == 1) {
            freeAll();
            d.state = kStateFree;
            d.circle = false;
        }
    } else if (d.state == kStateOpening) {
        if (choiceIn() == 1) d.state = kStateActive;
    }
}

// default_choice (0x1eff08). init != 0: build the dialog; the cursor starts on item 1 (No). Returns 1 when the sub process is over (the dialog is
// closing: the host re-opens the Options list), 0 while it runs. `result` is 2 when the options were reset (Yes), 1 for No.
inline int defaultChoice(bool init) {
    Dialog& d = dlg();
    if (init) {
        inCircleMenu();
        d.owner = 1;
        d.cur = 1;
        d.subActive = true;
        d.result = 0;
        // initMenuPadPut(); entryMenuPadPut(9): the pad prompt (no visual on the keyboard runs)
        return 0;
    }
    if (!d.subActive || d.owner != 1) return 0;
    if (d.state == kStateClosing && d.latched == 1) {
        d.subActive = false;
        if (d.cur != 0) {            // No: MMenu_Open(2); mn_outCircleMenu()
            d.result = 1;
            outCircle();
            return 1;
        }
        // Yes: initOptionData(); PcmChangeVolume(bgm, bgm, 10); Set_Autoflg(); MMenu_Open(2)
        initOptionData();
        if (auto* s = nativeGameSession()) {
            if (optpage::hooks().bgmSetVolume) optpage::hooks().bgmSetVolume(s->save.options.bgmVolume);
        }
        Set_Autoflg();
        d.result = 2;
        return 1;
    }
    return 0;
}

// The pre-change copies (graphics/record_ghost.h): ghostBegin keeps every sprite as it is before the tick's changes, ghostEnd shows the copy of the sprites that the
// tick changed.
inline void ghostBegin() {
    Dialog& d = dlg();
    for (int i = 0; i < kSlots; ++i) recghost::begin(d.gh[i], d.spr[i]);
}
inline void ghostEnd() {
    Dialog& d = dlg();
    for (int i = 0; i < kSlots; ++i)
        if (d.spr[i]) recghost::end(d.gh[i], d.spr[i]);
}

// the dialog's tick on the first menu tick (the list's finish: default_choice(1), then procChoiceMenu runs frame 0 of the open animation) and every later one
// (default_choice(0), then procChoiceMenu). Returns 1 on the tick the sub process returns.
inline int tick(int key, bool first) {
    int done = 0;
    ghostBegin();
    if (first) defaultChoice(true);
    else done = defaultChoice(false);
    procChoiceMenu(key);
    ghostEnd();
    return done;
}

// -- the priced rows' sub processes (MenuTask 0x1ef81c cases 0xb .. 0xf with the row item -2) ------------------------------------------------------------------------
// trainbuyq_choice 0x1f0118 (SubProc 3), both decompilers:
//   (1)  inCredit(); initMenuPadPut(); cm = mn_inCircleMenu(cost > credits ? 2 : 0, cost, credits); entryMenuPadPut(cost > credits ? 0xb : 0xa)
//   (0)  runs every menu tick before the chain; acts only when cm.state == 4 (closing) and cm.latched == 1 (an item was chosen):
//          cursor on an item != 0 (No): CancelDiaDecisionGameData; queueCancelLecture; MMenu_Open(menuwk); mn_outCircleMenu; return 1            (no outCredit)
//          cost <= credits: availability = 1, credits -= cost, the per-line mode flag cleared, mn_outCircleMenu, SubProc = 4, trainbuy_choice(1); return 0
//          else (the not-enough-credits message): CancelDiaDecisionGameData; queueCancelLecture; outCredit; MMenu_Open(menuwk); mn_outCircleMenu; return 1
// trainbuy_choice 0x1f0064 (SubProc 4):
//   (1)  cm = mn_inCircleMenu(1, 0, 0); initMenuPadPut; entryMenuPadPut(0xb)
//   (0)  cm.state == 4: outCredit; mn_outCircleMenu; SubProc = 5; loot_play(1) (the route-select page opens in this tick)
enum class BuyEvent { None = 0, Back, BackCredit, Bought, Start };
inline void buyQInit(int cost, int credits) {
    inCircleMenu(cost > credits ? 2 : 0, cost, credits);
    dlg().owner = 2;
    dlg().subActive = true;
}
inline BuyEvent buyQStep(int cost, int credits) {
    Dialog& d = dlg();
    if (!d.subActive || d.owner != 2 || d.state != kStateClosing || d.latched != 1) return BuyEvent::None;
    if (d.cur != 0) {
        d.subActive = false;
        outCircle();
        return BuyEvent::Back;
    }
    if (cost <= credits) return BuyEvent::Bought;     // the host applies the purchase, then calls buyInit() (closeChoiceMenu inside mn_inCircleMenu frees this dialog at once)
    d.subActive = false;
    outCircle();
    return BuyEvent::BackCredit;
}
inline void buyInit() {
    inCircleMenu(1, 0, 0);
    dlg().owner = 2;
    dlg().subActive = true;
}
inline BuyEvent buyStep() {
    Dialog& d = dlg();
    if (!d.subActive || d.owner != 2 || d.state != kStateClosing) return BuyEvent::None;
    d.subActive = false;
    outCircle();
    return BuyEvent::Start;
}

// the host leaves the screen for good: free everything at once
inline void freeNow() {
    Dialog& d = dlg();
    if (d.state != kStateFree || d.group) freeAll();
    d = Dialog{};
}

}  // namespace optdlg
}  // namespace dgf
