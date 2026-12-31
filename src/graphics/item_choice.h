// item_choice.h - the ENJOY MODE item screens of the original: SubProc 11 item_choice (0x1f0524, slot A) and SubProc 18 item_choice2
// (0x1f02f8, slot B), the square (grid) choice menu they are made of (mn_inSquareMenu 0x1fdb84, mn_outSquareMenu 0x1fdf84, the
// callbacks __squaremenuin 0x1fd348 / __show 0x1fd780 / __squaremenuout 0x1fd53c / __free 0x1fd734) and the generic choice-menu
// machinery (openChoiceMenu 0x1a9ce4, closeChoiceMenu 0x1a9d04, inChoiceMenu 0x1a9d20, outChoiceMenu 0x1a9d3c, procChoiceMenu 0x1a9d4c).
// Every function was read in Ghidra and Binary Ninja side by side; the two agree except for the decompilers' own artefacts
// (the 64-bit `x >> 0x20` sign idiom of BN, Ghidra's bit-28 test of the same idiom), which are the compiler's `x / 128` with truncation.
//
// The flow (loot_play 0x1f0bc8 with loot_states+0x18 == 0, the route-select page confirmed in Enjoy mode):
//   loot_play(0) state 5, confirm 1, rinfo 0:  dia_status+0x20 = 1; SubProc = 0xb; item_choice(1); Get_CopyGameStates(sel != 0 ? 0 : 1)
//   item_choice(1):  cm = mn_inSquareMenu(0, 0, 0); once (item_init_flg): initMenuPadPut, entryMenuPadPut(1), entryExplainMsg(6)
//   item_choice(0):  cm->state 3 (active) + the cancel key -> menuSe(3), item_init_flg = 0, mn_outSquareMenu(0), SubProc = 5, loot_play(1)
//                    cm->state 4 (closing after the decide) -> latched != 1: back to the page (as above, without the menu close);
//                    latched == 1: setItem(0, cm->cur), SubProc = 0x12, item_choice2(1)
//   item_choice2(1): cm2 = mn_inSquareMenu(1, 1, 0)
//   item_choice2(0): state 3 + cancel -> menuSe(3), mn_outSquareMenu(1), SubProc = 0xb, item_choice(1) (the menu 0 reopens; item_init_flg stays 1)
//                    state 4 -> cancelExplainMsg(); latched != 1: SubProc = 0xb, item_choice(1); latched == 1: setItem(1, cm2->cur), item_init_flg = 0,
//                    clearReplay() when the confirmed row is not 0, then getIsDencon(): 0 -> GameGo(1); 1..4 -> SubProc 0xd, exam_play(1)
// The square menu has 5 items (squmenudata word 7), 5 columns (word 8, one row): Up / Down (0x1000 / 0x4000) step +-1 with wrap, Left / Right
// (0x8000 / 0x2000) move along the one-row grid and do nothing; decide (0x20) latches the choice (menuSe(2)), the 24-frame confirm animation of
// __show runs, then the menu closes (state 4, __squaremenuout) while the next step already starts.
//
// Assets: getTxmDatHead(DAT_006dca7c, id) = the FJ menu pack (CD file 0x16, menu_mem_fj.dat): headers 23 / 15, the title text 17, the five item
// labels 18 .. 22 and the cursor plate 1; the controller picture of __show is getTxmDatHead(com_mem, id).
#pragma once

#include "hud_common.h"
#include "../gamelogic/native_ports.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {
namespace itemchoice {

using hudsp::RI;
using hudsp::RU;
using hudsp::WI;
using hudsp::WU;

// -- data (read from the ELF) ------------------------------------------------------------------------------------------------------
constexpr int kRowWords = 62;     // one squmenudata row = 0xf8 bytes
// squmenudata 0x60d890: row 0 (item_choice) and row 1 (item_choice2) differ in word 0 only (the row index). Words: [0] row id, [1] [2] the attach
// group base (200, 86), [3] [4] the cursor plate position (43, 79), [5] [6] its step per row-of-grid / per column-in-row (0, 40), [7] item count 5,
// [8] columns 5, [9] first cursor 0, [10] jump target -1, [11] the plate scale base 0x1000, [12] [13] the two header textures (23, 15),
// [14 ..] 16 descriptors {texture or -1, x, y}: the title text (17, 30, 2) and the five items (18 .. 22, 20, 62 + 40 k).
inline constexpr int32_t kSqumenudata[2][kRowWords] = {
    {0, 200, 86, 43, 79, 0, 40, 5, 5, 0, -1, 4096, 23, 15, 17, 30, 2, 18, 20, 62, 19, 20, 102, 20, 20, 142, 21, 20, 182, 22, 20, 222,
     -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0},
    {1, 200, 86, 43, 79, 0, 40, 5, 5, 0, -1, 4096, 23, 15, 17, 30, 2, 18, 20, 62, 19, 20, 102, 20, 20, 142, 21, 20, 182, 22, 20, 222,
     -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0}};
// 0x42ff60: the option rows' alpha factor of __squaremenuin / __squaremenuout (word 2 + k for option k, word 18 for the cursor plate)
inline constexpr int32_t kAlphaTbl[19] = {112, 96, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 96};
// __putcontroller(_squmenu*)::tx_type2 0x42ffb0, tx_rj 0x42ffb8, tx_non 0x42ffc0 (com_mem textures of the controller picture, row 0 / row 1)
inline constexpr int32_t kTxType2[2] = {63, 55};
inline constexpr int32_t kTxRj[2] = {90, 93};
inline constexpr int32_t kTxNon[2] = {74, 77};

// -- seams to the host ---------------------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> fjHead;          // getTxmDatHead(DAT_006dca7c, id)
    std::function<void*(int)> comHead;         // getTxmDatHead(com_mem, id)
    std::function<void(int)> menuSe;           // menuSe(n) (0x20a890)
    std::function<void()> initMenuPadPut;
    std::function<void(int)> entryMenuPadPut;
    std::function<void(int)> entryExplainMsg;
    std::function<void()> cancelExplainMsg;
    std::function<int()> getIsDencon;          // 0 keyboard, 1..4 a master controller
    std::function<void(int, int)> setItem;     // setItem(slot, item) (0x1c5c78)
    std::function<void()> clearReplay;         // clearReplay() (the confirmed row is not 0)
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

// the host inputs of one tick
struct Env {
    int menuKey = 0;       // getMenuKey(0) of this tick: 0x20 decide, 0x40 cancel, 0x1000 up, 0x2000 right, 0x4000 down, 0x8000 left
    bool cancelKey = false;    // (*denkeyP + 0x34) bit 6 (the cancel pad bit) of this tick; the host passes the cancel edge
    int menuSel = 0;       // menuwk[5]: the confirmed row of the diagram list (MMenu_GetCurMenuWork()[5])
};
inline Env& env() {
    static Env e;
    return e;
}

// -- the _choicemenu pool (choicemenu 0x6ce160, 2 x 0x30 bytes) and the squmenu rows (0x6e1478, 2 x 0x70 bytes) ----------------------------
struct ChoiceMenu {
    int state = 0;      // +0x00  0 free, 1 taken, 2 opening, 3 active, 4 closing
    int cur = 0;        // +0x04  the cursor
    int frame = 0;      // +0x08
    int latched = 0;    // +0x0c  the decide was pressed
    int count = 0;      // +0x10
    int cols = 0;       // +0x14
    int jump = 0;       // +0x18  the cancel key's jump target (0: none, < 0: no jump)
    int (*cbIn)(ChoiceMenu*) = nullptr;     // +0x1c  __squaremenuin
    int (*cbShow)(ChoiceMenu*) = nullptr;   // +0x20  __show
    int (*cbOut)(ChoiceMenu*) = nullptr;    // +0x24  __squaremenuout
    void (*cbFree)(ChoiceMenu*) = nullptr;  // +0x28  __free
    int keyIndex = 0;   // +0x2c
};
struct SquRow {
    int frame = 0;                 // +0x08  the in / out animation counter
    int flag = 0;                  // +0x0c  cleared when the open animation completes
    int cur = -1;                  // +0x10  the cursor of the last __show
    void* spr0 = nullptr;          // +0x14  header sprite 0
    void* spr1 = nullptr;          // +0x18  header sprite 1
    void* opt[16] = {};            // +0x1c .. +0x58  the option sprites
    void* conf = nullptr;          // +0x5c  the cursor plate
    void* attach = nullptr;        // +0x60  the attach group
    const int32_t* data = nullptr; // +0x64  the squmenudata row
    ChoiceMenu* menu = nullptr;    // +0x68  data_6e14e0 / data_6e1550: the slot's _choicemenu* (stale after the close, like the original)
    int jump = -1;                 // +0x6c
};
struct State {
    ChoiceMenu pool[2];
    SquRow row[2];
    ChoiceMenu* cm = nullptr;      // item_choice()::cm 0x6dcb78
    ChoiceMenu* cm2 = nullptr;     // item_choice2()::cm 0x6dcb70
    int itemInitFlg = 0;           // item_init_flg 0x6dcb74
    int subProc = 0;               // SubProc 0x6dcb64 as far as this module changes it (5 page, 0xb item_choice, 0x12 item_choice2, 0xd exam_play)
    int result6c = 0;              // DAT_006dca6c
    bool goGame = false;           // item_choice2 -> GameGo(1) happened (the host starts the run / the fade)
    bool toExam = false;           // item_choice2 -> exam_play(1) (the host opens the start check)
    bool toPage = false;           // item_choice -> loot_play(1) (the host reopens the route-select page)
};
inline State& state() {
    static State s;
    return s;
}

// -- the generic choice-menu functions -------------------------------------------------------------------------------------------------
inline ChoiceMenu* openChoiceMenu() {      // 0x1a9ce4
    State& s = state();
    ChoiceMenu* r = &s.pool[0];
    if (r->state != 0) {
        if (s.pool[1].state != 0) return nullptr;
        r = &s.pool[1];
    }
    r->state = 1;
    return r;
}
inline void closeChoiceMenu(ChoiceMenu** slot) {   // 0x1a9d04
    ChoiceMenu* m = *slot;
    if (!m || m->state == 0) return;
    if (m->cbFree) m->cbFree(m);
    m->state = 0;
    *slot = nullptr;
}
inline void inChoiceMenu(ChoiceMenu* m) {          // 0x1a9d20
    if (m->state == 0) return;
    m->latched = 0;
    m->frame = 0;
    if (m->state == 1 || m->state == 4) m->state = 2;
}
inline void outChoiceMenu(ChoiceMenu* m) {         // 0x1a9d3c
    if (m && m->state != 0 && static_cast<unsigned>(m->state - 2) <= 1u) m->state = 4;
}

// the squmenu row of a _choicemenu*: data_6e14e0 (row 0) / data_6e1550 (row 1), else null (the original then dereferences 0)
inline SquRow* rowOf(ChoiceMenu* m) {
    State& s = state();
    if (m == s.row[0].menu) return &s.row[0];
    if (m == s.row[1].menu) return &s.row[1];
    return nullptr;
}

// -- the sprite word helpers -------------------------------------------------------------------------------------------------------------
// the four quad colour words (+0x30 / +0x38 / +0x40 / +0x48): `(w & 0xff000000) | rgb`, high words untouched
inline void paintRgb(void* spr, uint32_t rgb) {
    if (!spr) return;
    for (uint32_t off : {0x30u, 0x38u, 0x40u, 0x48u}) WU(spr, off, (RU(spr, off) & 0xff000000u) | rgb);
}
// `(w & 0xffffff) | (a << 24)` for the four colour words
inline void paintAlpha(void* spr, uint32_t a) {
    if (!spr) return;
    for (uint32_t off : {0x30u, 0x38u, 0x40u, 0x48u}) WU(spr, off, (RU(spr, off) & 0xffffffu) | (a << 24));
}
// the 64-bit pair at +0x30 shifted down by 24 (the NEON-free ldrd + lsrs / orr lsl 8 of the out animations): the current alpha byte
inline int alphaOf(void* spr) { return static_cast<int>((RU(spr, 0x30) >> 24) | (RU(spr, 0x34) << 8)); }
inline int r128(int v) { return (v < 0 ? v + 0x7f : v) >> 7; }   // the compiler's v / 128 (truncating)

// the callbacks of the square menu (defined below, installed by mn_inSquareMenu)
inline int squaremenuin(ChoiceMenu* m);
inline int show(ChoiceMenu* m);
inline int squaremenuout(ChoiceMenu* m);
inline void freeMenu(ChoiceMenu* m);

// -- mn_inSquareMenu (0x1fdb84) ----------------------------------------------------------------------------------------------------------
inline RegSprite squareReg() {
    // mn_inSquareMenu()::rsp 0x60dc70: {0x8000, 0x28, 0, 0, 0x808080, 0, crop -?, ...} - the static keeps what the previous call left
    RegSprite r{};
    r.flags = 0x8000;
    r.field04 = 0x28;
    r.field10 = 0x808080;
    r.field20 = 0x1000;
    r.field24 = 0x1000;
    return r;
}
inline int16_t headShort(void* head, int byteOff) {
    int16_t v = 0;
    if (head) std::memcpy(&v, static_cast<const char*>(head) + byteOff, 2);
    return v;
}
inline ChoiceMenu* mn_inSquareMenu(int slot, int rowIdx, int keyIdx) {
    State& s = state();
    SquRow& R = s.row[slot];
    const int32_t* d = kSqumenudata[rowIdx];
    closeChoiceMenu(&R.menu);
    ChoiceMenu* m = openChoiceMenu();
    if (!m) return nullptr;
    R.menu = m;
    m->cols = d[8];                       // +0x14 <- squmenudata+0x20
    m->keyIndex = keyIdx;                 // +0x2c
    m->count = d[7];                      // +0x10 <- +0x1c
    m->cur = d[9];                        // +0x04 <- +0x24
    m->jump = d[10];                      // +0x18 <- +0x28
    m->cbIn = &squaremenuin;              // +0x1c  0x1fd349
    m->cbShow = &show;                    // +0x20  0x1fd781
    m->cbOut = &squaremenuout;            // +0x24  0x1fd53d
    m->cbFree = &freeMenu;                // +0x28  0x1fd735
    inChoiceMenu(m);
    R.jump = -1;                          // 0x6e14e4
    R.data = d;                           // 0x6e14dc
    R.cur = d[9];                         // 0x6e1488
    R.attach = entrySprAttachID(-1, d[1], d[2], 0x13);   // 0x6e14d8
    void* att = R.attach;
    RegSprite rsp = squareReg();
    rsp.cropWidth = -999;                 // data_60dc88 = 0xfffffc19
    rsp.cropHeight = -999;                // data_60dc8c
    rsp.flags = 0x8000;
    rsp.field04 = 0x2c;
    auto head = [&](int id) { return hooks().fjHead ? hooks().fjHead(id) : nullptr; };
    // header sprite 0 (texture word 12 = squmenudata+0x30), attach slot 0 at half its size
    if (void* h0 = head(d[12])) {
        void* sp = entrySprite(nullptr, h0, &rsp);
        R.spr0 = sp;
        if (sp) {
            // setSprAttach(group, 0, spr, head.w / 2, head.h / 2): the sprite's head words +2 / +4 (int16, divided by 2 with truncation)
            setSprAttach(att, 0, sp, headShort(h0, 2) / 2, headShort(h0, 4) / 2);
            WU(sp, 0x30, (RU(sp, 0x30) & 0xff000000u) | 0x70715c);
            WU(sp, 0x40, (RU(sp, 0x40) & 0xff000000u) | 0x4e4e38);
            WU(sp, 0x38, (RU(sp, 0x38) & 0xff000000u) | 0x4e4e38);
            WU(sp, 0x48, (RU(sp, 0x48) & 0xff000000u) | 0x181c0c);
        }
    }
    // header sprite 1 (word 13); flags 0x8000 again, depth 0x2c, crop -999 stay
    rsp.flags = 0x8000;
    if (void* h1 = head(d[13])) {
        void* sp = entrySprite(nullptr, h1, &rsp);
        R.spr1 = sp;
        if (sp) {
            setSprAttach(att, 1, sp, headShort(h1, 2) / 2, headShort(h1, 4) / 2);
            WU(sp, 0x30, (RU(sp, 0x30) & 0xff000000u) | 0x70715c);
            WU(sp, 0x48, (RU(sp, 0x48) & 0xff000000u) | 0x181c0c);
            WU(sp, 0x38, (RU(sp, 0x38) & 0xff000000u) | 0x4e4e38);
            WU(sp, 0x40, (RU(sp, 0x40) & 0xff000000u) | 0x4e4e38);
        }
    }
    // the 16 option descriptors {texture, x, y} at word 14 (attach slots 2 ..): entryFastSprite, depth 0x2a, colours 0x141414
    rsp.cropWidth = 0;
    rsp.cropHeight = 0;
    for (int i = 0; i < 16; ++i) {
        const int32_t* ds = d + 14 + 3 * i;
        if (ds[0] < 0) continue;
        rsp.flags = 0x8000;
        rsp.field04 = 0x2a;
        void* hd = head(ds[0]);
        if (!hd) continue;
        void* sp = entryFastSprite(nullptr, hd, &rsp);
        R.opt[i] = sp;
        if (sp) {
            setSprAttach(att, 2 + i, sp, ds[1], ds[2]);
            paintRgb(sp, 0x141414);
        }
    }
    // the cursor plate: texture 1, additive (flags 0x40008000), depth 0x2b, attach slot 0x12 at the plate position of the first cursor
    rsp.cropWidth = -999;
    rsp.cropHeight = -999;
    rsp.flags = 0x40008000;
    rsp.field04 = 0x2b;
    if (void* hp = head(1)) {
        void* sp = entrySprite(nullptr, hp, &rsp);
        R.conf = sp;
        if (sp) {
            setSprAttach(att, 0x12, sp, d[3] + d[5] * d[9], d[4] + d[6] * d[9]);
            paintRgb(sp, 0x146478);
        }
    }
    return m;
}
inline void mn_outSquareMenu(int slot) {   // 0x1fdf84
    outChoiceMenu(state().row[slot].menu);
}

// -- the animations -----------------------------------------------------------------------------------------------------------------------
// __squaremenuin 0x1fd348: the open animation, 17 calls (frame 0 .. 16): the two headers scale / slide in and fade by frame * 7 / frame * 6, the
// option rows fade by 104 * max(0, frame - 8) * 16 / 128
inline int squaremenuin(ChoiceMenu* m) {
    SquRow* R = rowOf(m);
    if (!R) return 0;
    const int f = R->frame;
    const int scaleA = f * 0xc0 + 0x400;
    const int slideB = f * -0x177 + 0x2770;
    if (R->spr0) { WI(R->spr0, 0x60, scaleA); WI(R->spr0, 0x5c, slideB); }
    if (R->spr1) { WI(R->spr1, 0x60, slideB); WI(R->spr1, 0x5c, scaleA); }
    if (R->spr0) paintAlpha(R->spr0, static_cast<uint32_t>(r128(f * 0x380)));
    if (R->spr1) paintAlpha(R->spr1, static_cast<uint32_t>(r128(f * 0x300)));
    const int disp = f > 7 ? (f - 8) << 4 : 0;
    for (int i = 0; i < 16; ++i)
        if (R->opt[i]) paintAlpha(R->opt[i], static_cast<uint32_t>(r128(kAlphaTbl[2 + i] * disp)));
    R->frame = f + 1;
    if (f + 1 <= 0x10) return 0;
    R->flag = 0;
    return 1;
}
// __squaremenuout 0x1fd53c: the close animation (the counter runs down; done when it goes negative); an alpha is only ever lowered
inline int squaremenuout(ChoiceMenu* m) {
    SquRow* R = rowOf(m);
    if (!R) return 0;
    const int f = R->frame;
    const int scaleA = f * 0xc0 + 0x400;
    const int slideB = f * -0x177 + 0x2770;
    if (R->spr0) { WI(R->spr0, 0x60, scaleA); WI(R->spr0, 0x5c, slideB); }
    if (R->spr1) { WI(R->spr1, 0x60, slideB); WI(R->spr1, 0x5c, scaleA); }
    const auto lower = [](void* spr, int a) {
        if (spr && a < alphaOf(spr)) paintAlpha(spr, static_cast<uint32_t>(a));
    };
    lower(R->spr0, r128(f * 0x380));
    lower(R->spr1, r128(f * 0x300));
    const int disp = f > 7 ? (f - 8) << 4 : 0;
    for (int i = 0; i < 17; ++i) {
        void* spr = i < 16 ? R->opt[i] : R->conf;
        lower(spr, r128(kAlphaTbl[2 + i] * disp));
    }
    R->frame = f - 1;
    return (R->frame >> 31) & 1;
}
// __free 0x1fd734: the attach group and the 19 sprites (headers, 16 options, the plate)
inline void freeMenu(ChoiceMenu* m) {
    SquRow* R = rowOf(m);
    if (!R) return;
    if (R->attach) {
        auto* g = static_cast<dgf::gfx::SprAttachGroup*>(R->attach);
        if (g->sub_ptr) {
            std::free(g->sub_ptr);
            g->sub_ptr = nullptr;
        }
        cancelSprAttach(&R->attach);
    }
    cancelSprite(&R->spr0);
    cancelSprite(&R->spr1);
    for (void*& o : R->opt) cancelSprite(&o);
    cancelSprite(&R->conf);
    R->frame = 0;
}
// the cursor plate's attach offsets for the cursor `cur`: dx = data[3] + data[5] * (cur / cols), dy = data[4] + data[6] * (cur % cols)
inline void placePlate(SquRow* R, ChoiceMenu* m, int cur) {
    auto* g = static_cast<dgf::gfx::SprAttachGroup*>(R->attach);
    auto* subs = g ? static_cast<dgf::gfx::SprAttachSub*>(g->sub_ptr) : nullptr;
    if (!subs || g->count <= 0x12 || !R->data) return;
    subs[0x12].dx = R->data[3] + R->data[5] * (cur / m->cols);
    subs[0x12].dy = R->data[4] + R->data[6] * (cur % m->cols);
}
// __show 0x1fd780: the confirm callback, called every frame of state 3 (after the keys); returns 1 when the 24-frame decide animation is over
inline int show(ChoiceMenu* m) {
    SquRow* R = rowOf(m);
    if (!R) return 0;
    int cur;
    if (R->jump < 0) {
        cur = m->cur;
    } else {
        m->frame = 0x18;
        m->cur = R->jump;
        cur = R->jump;
        placePlate(R, m, cur);
    }
    if (R->cur != cur) {
        if (hooks().menuSe) hooks().menuSe(1);
        cur = m->cur;
        R->cur = cur;
    }
    void* plate = R->conf;
    if (m->latched == 1) {
        // the decide: the plate scales up and fades out over 24 frames
        const int fr = m->frame;
        if (plate) {
            if (fr == 0) placePlate(R, m, cur);
            const int k = fr > 0x18 ? 0x18 : fr;
            const uint32_t a = static_cast<uint32_t>(0x80 - (k << 7) / 0x18);
            const int sc = (k << 13) / 0x18;
            WI(plate, 0x60, R->data[11] + sc);
            WI(plate, 0x5c, sc + 0x1000);
            paintAlpha(plate, a);
            for (uint32_t off : {0x30u, 0x38u, 0x40u, 0x48u}) WU(plate, off, (RU(plate, off) & 0xff000000u) | 0x787878u);
        }
        return fr == 0x18 ? 1 : 0;
    }
    if (!plate) return 0;
    const int fr = m->frame;
    if (fr == 0) placePlate(R, m, cur);
    const int k = fr > 10 ? 10 : fr;
    const uint32_t a = static_cast<uint32_t>((k << 7) / 10);
    WI(plate, 0x60, (R->data[11] * k) / 10);
    for (uint32_t off : {0x30u, 0x38u, 0x40u, 0x48u}) WU(plate, off, (a << 24) | 0x146478u);
    WI(plate, 0x5c, 0x4000 - (k * 0x3000) / 10);
    if (R->data[0] > 1) return 0;
    // the controller picture of the pad type, drawn for this frame only (two entryFastSprite1: the picture and its shadow)
    const int dencon = hooks().getIsDencon ? hooks().getIsDencon() : 0;
    int tx, ox, oy;
    if (dencon >= 2 && dencon < 4) { tx = kTxType2[R->data[0]]; ox = 0x28; oy = 8; }
    else if (dencon == 4) { tx = kTxRj[R->data[0]]; ox = 0x18; oy = 6; }
    else { tx = kTxNon[R->data[0]]; ox = 0x1e; oy = 8; }
    if (hooks().comHead) {
        if (void* hd = hooks().comHead(tx)) {
            RegSprite r{};
            r.flags = 0x8000;                // __putcontroller()::rsp 0x60d860
            r.field04 = 0x28;                // depth
            r.field08 = R->data[1] + ox;     // x
            r.field0c = R->data[2] + oy;     // y
            r.field10 = static_cast<int32_t>(0x80808080u);
            r.field14 = 0;
            r.field20 = 0x1000;
            r.field24 = 0x1000;
            entryFastSprite1(nullptr, hd, &r);
            r.field08 += 2;
            r.field0c += 2;
            r.field04 += 1;
            r.field10 = 0x60101010;
            entryFastSprite1(nullptr, hd, &r);
        }
    }
    return 0;
}

// -- procChoiceMenu (0x1a9d4c): the per-frame driver of both pool entries ---------------------------------------------------------------
inline void procChoiceMenu() {
    State& s = state();
    for (ChoiceMenu& m : s.pool) {
        if (m.state == 0) continue;
        if (m.state == 3) {
            const int key = env().menuKey;                 // getMenuKey(m.keyIndex)
            if (m.latched != 1) {
                const int n = m.count;
                if (n > 1) {
                    // 0x8000 / 0x2000: along the grid's rows (idx / cols), the column kept
                    if (key & 0x8000) {
                        int row = m.cur / m.cols;
                        const int col = m.cur % m.cols;
                        int nidx;
                        do {
                            row -= 1;
                            if (row < 0) row = (n + m.cols - 1) / m.cols - 1;
                            nidx = col + row * m.cols;
                        } while (nidx < 0 || n <= nidx);
                        if (m.cur != nidx) { m.cur = nidx; m.frame = 0; }
                    } else if (key & 0x2000) {
                        int row = m.cur / m.cols;
                        const int col = m.cur % m.cols;
                        const int rows = (n + m.cols - 1) / m.cols;
                        int nidx;
                        do {
                            row += 1;
                            int base = row * m.cols;
                            if (row >= rows) { row = 0; base = 0; }
                            nidx = col + base;
                        } while (nidx < 0 || n <= nidx);
                        if (m.cur != nidx) { m.cur = nidx; m.frame = 0; }
                    }
                    // 0x1000 / 0x4000: +-1 with wrap, when the grid has more than one column
                    if (m.cols > 1) {
                        if (key & 0x1000) {
                            m.frame = 0;
                            m.cur = (m.cur - 1 < 0) ? n - 1 : m.cur - 1;
                        } else if (key & 0x4000) {
                            m.frame = 0;
                            int ni = m.cur + 1;
                            if (n <= ni) ni = 0;
                            m.cur = ni;
                        }
                    }
                }
                // the cancel key (0x40) confirms when the jump target is 0, jumps to the target and confirms when it is positive, and
                // leaves the decision to the decide key (0x20) when it is negative (the square menus: -1); without 0x40 only 0x20 confirms
                bool decide;
                if (!(key & 0x40)) {
                    decide = (key & 0x20) != 0;
                } else if (m.jump == 0) {
                    decide = true;
                } else if (m.jump < 0) {
                    decide = (key & 0x20) != 0;
                } else {
                    if (m.jump != m.cur) {
                        m.cur = m.jump;
                        m.frame = 0;
                        if (m.cbShow) m.cbShow(&m);
                    }
                    decide = true;
                }
                if (decide) {
                    if (hooks().menuSe) hooks().menuSe(2);
                    m.latched = 1;
                    m.frame = 0;
                }
            }
            if (m.cbShow && m.cbShow(&m) == 1) m.state = 4;
            m.frame += 1;
        } else if (m.state == 4) {
            if (m.cbOut && m.cbOut(&m) == 1) {
                if (m.cbFree) m.cbFree(&m);
                m.state = 0;
            }
        } else if (m.state == 2) {
            if (m.cbIn && m.cbIn(&m) == 1) m.state = 3;
        }
    }
}

// -- item_choice (0x1f0524) / item_choice2 (0x1f02f8) ------------------------------------------------------------------------------------
inline int item_choice2(int arg);
inline int item_choice(int arg) {
    State& s = state();
    if (arg != 0) {
        s.cm = mn_inSquareMenu(0, 0, 0);
        if (s.itemInitFlg == 0) {
            if (hooks().initMenuPadPut) hooks().initMenuPadPut();
            if (hooks().entryMenuPadPut) hooks().entryMenuPadPut(1);
            if (hooks().entryExplainMsg) hooks().entryExplainMsg(6);
            s.itemInitFlg = 1;
        }
        return 0;
    }
    ChoiceMenu* cm = s.cm;
    if (!cm) return 0;
    bool back = false;
    if (cm->state == 3) {
        if (env().cancelKey) {                              // (*denkeyP + 0x34) << 0x19 < 0: bit 6
            if (hooks().menuSe) hooks().menuSe(3);
            s.itemInitFlg = 0;
            mn_outSquareMenu(0);
            back = true;
        }
    } else if (cm->state == 4) {
        if (cm->latched != 1) {
            back = true;                                     // label_1f058a without the menu close
        } else {
            if (hooks().setItem) hooks().setItem(0, cm->cur);    // setItem(0, cm[1])
            s.subProc = 0x12;
            s.result6c = 0;
            item_choice2(1);
        }
    }
    if (back) {
        s.result6c = 0;
        s.subProc = 5;
        s.toPage = true;                                     // loot_play(1) -> inLootMenu(): the host reopens the page
    }
    return 0;
}
inline int item_choice2(int arg) {
    State& s = state();
    if (arg != 0) {
        s.cm2 = mn_inSquareMenu(1, 1, 0);
        return 0;
    }
    ChoiceMenu* cm = s.cm2;
    if (!cm) return 0;
    int ret = 0;
    if (cm->state == 3) {
        if (env().cancelKey) {
            if (hooks().menuSe) hooks().menuSe(3);
            mn_outSquareMenu(1);
            s.result6c = -0xb;                               // DAT_006dca6c = 0xfffffff5
            s.subProc = 0xb;
            item_choice(1);
        }
    } else if (cm->state == 4) {
        if (hooks().cancelExplainMsg) hooks().cancelExplainMsg();
        if (cm->latched != 1) {
            s.subProc = 0xb;
            s.result6c = 0;
            item_choice(1);
            return 0;
        }
        if (hooks().setItem) hooks().setItem(1, cm->cur);    // setItem(1, cm[1])
        s.itemInitFlg = 0;
        if (env().menuSel != 0 && hooks().clearReplay) hooks().clearReplay();
        const int dencon = hooks().getIsDencon ? hooks().getIsDencon() : 0;
        if (dencon == 0) {
            ret = 1;
            s.result6c = 0;
            s.goGame = true;                                  // GameGo(1)
        } else if (dencon < 0 || dencon > 4) {
            ret = 1;
        } else {
            s.subProc = 0xd;
            s.result6c = 0;
            s.toExam = true;                                  // exam_play(1)
        }
    }
    return ret;
}

// the step the menu task runs for SubProc 11 / 18 (menu_subProc(0, 0)) before procChoiceMenu: returns item_choice*'s result
inline int stepSubProc() {
    State& s = state();
    if (s.subProc == 0xb) return item_choice(0);
    if (s.subProc == 0x12) return item_choice2(0);
    return 0;
}
// entering SubProc 11 from loot_play(0): `SubProc = 0xb; item_choice(1)`
inline void enter() {
    State& s = state();
    s.subProc = 0xb;
    s.result6c = 0;
    s.goGame = s.toExam = s.toPage = false;
    item_choice(1);
}
// every sprite of both menus (a forced leave of the screens: the title, the line list)
inline void freeAll() {
    State& s = state();
    for (int i = 0; i < 2; ++i) {
        freeMenu(s.row[i].menu);
        s.row[i].menu = nullptr;
    }
    for (ChoiceMenu& m : s.pool) m = ChoiceMenu{};
    s.cm = s.cm2 = nullptr;
    s.itemInitFlg = 0;
    s.subProc = 0;
}

}  // namespace itemchoice
}  // namespace dgf
