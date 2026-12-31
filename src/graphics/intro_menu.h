// intro_menu.h - the museum gallery of the original ("Train introduction" and "Movie show", mn_intromenu.cpp, the menu task's SubProc 8
// introduction_train), ported from the original binary (Ghidra and Binary Ninja read side by side for every function below).
//
//   0x1f5088 inIntroMenu           0x1f4b40 Entry_IntroMenuSprite   0x1f5354 procIntroMenu   0x1f6634 outIntroMenu
//   0x1f4854 Intro_Tra_Posicolor   0x1f49a8 Intro_Tra_Alphacolor    0x1f4cec Intro_Up_Movecheck   0x1f4de4 Intro_Down_Movecheck
//   0x1f5020 Intro_Key0 .. 0x1f4edc Intro_Key4 (the Intro_Keyproc table 0x42ce68)   0x1f06a4 introduction_train (the host's hand-off)
//   0x1f6724 Destroy_Intromenu (the host frees the page by outIntroMenu / freePage)
//
// The page opens when the MUSEUM list (MMenu type 1) confirms a row: row 0 = tab 0 "Train introduction" (11 rows x 4 columns of train
// cards, page jumps), row 1 = tab 1 "Movie show" (8 rows x 4 columns of movie cards; a card the player has not unlocked shows the "?" face
// and its decide key only jiggles the card). The cursor is a ring of two sprites (the rotating gear) that moves between the cards; the cards
// scroll by rows (states 4 / 5), the page fades in (state 2) and out (state 6). Everything the original keeps in the 0x6dce30 block
// (intro_states and the cursor words) is in State below; the tables are the ELF's (gamelogic/intro_menu_data.h, tools/extract_intro_menu_data.py).
//
//   state 1 layout  2 fade in (21 frames)  3 active (Intro_Keyproc[getIsDencon()])  4 / 5 scroll up / down (20 frames)
//         6 exit fade (20 frames)  7 close flicker of the chosen card (40 frames)  8 done (the host's introduction_train routes)  9 jiggle (30 frames)
//   exit reason (the second word of the 0x6dce68 pair): 0 cancel -> MMenu_Open(1), 1 -> PhotoMenu / MovieMenu, 2 -> ModelMenu
//
// Assets: the card faces and plates are pages of the US menu pack (DAT_006dca74), the movie thumbnails pages of the FJ pack (DAT_006dca7c,
// through movie_libGetThumbnail 0x200190: movie_txmno[library_moviesort[i]]).
#pragma once

#include "../gamelogic/libc_rand.h"   // the original's libc rand() stream (one stream with the list opens, the menu photograph ...)
#include "hud_common.h"
#include "../gamelogic/intro_menu_data.h"
#include "../gamelogic/native_ports.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {
namespace intromenu {

namespace imd = dgf::intro_menu_data;

// -- seams to the host --------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> usHead;          // getTxmDatHead(DAT_006dca74, id)
    std::function<void*(int)> fjHead;          // getTxmDatHead(DAT_006dca7c, id)
    std::function<void(int)> sePlay;           // SePlay (0x20185c)
    std::function<void(int)> inTitPut;         // inTitPut(n): the title banner (titputdata row n)
    std::function<void()> outTitPut;           // outTitPut(): the title leaves
    std::function<void()> cancelExplainMsg;
    std::function<void()> outCredit;           // outCredit() 0x1ab62c: inIntroMenu's second statement (0x1f50a8, Binary Ninja): the credit panel is sent away again at every open of the page
    std::function<void()> offBgWord;           // offBgWord(): the decorative glyph animation off
    std::function<void(int)> cancelBgPic;      // com_cancelBgPic(n)
    std::function<void(int)> freeBgPic;        // com_freeBgPic(n)
    std::function<int(int)> thumbnail;         // movie_libGetThumbnail(library index)
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

// menuSe (0x20a890): the menu sound id -> SePlay code (0 = silent)
inline int menuSeCode(int id) {
    static const int kSe[10] = {2, 0x13, 3, 7, 8, 4, 0, 0xf, 0xc, 0xc};
    return (id < 0 || id > 9) ? 0 : kSe[id];
}
inline void menuSe(int id) {
    if (menuSeCode(id) == 0) return;
    if (hooks().sePlay) hooks().sePlay(menuSeCode(id));
}

// -- the host inputs of one tick ----------------------------------------------------------------------------------------------
struct Env {
    int tab = 0;                       // DAT_006dce48: set_introstep_no (0 Train introduction, 1 Movie show)
    int menuKey = 0;                   // getMenuKey(0) of this tick
    int dencon = 0;                    // getIsDencon(): selects Intro_Key0..4
    const int32_t* moviePermit = nullptr;   // playerdata + 0x172c: the 24 movie permit words
};
inline Env& env() {
    static Env e;
    return e;
}

// -- the state ------------------------------------------------------------------------------------------------------------------
constexpr int kMaxEntries = 44;          // _T_proto_movie is int[44]
constexpr int kMaxSprites = 3;           // a card: face, frame, plate

// _commandattach (0x94 bytes): +8 the attach group, +0xc its slowdown move, +0x10.. the sprites, +0x90 the sprite count.
struct Block {
    void* attach = nullptr;
    void* move = nullptr;
    void* spr[4] = {};
    int count = 0;
};

struct State {
    int st = 0;                          // intro_states 0x6dce30: 0 idle .. 9
    int cols = 0, rows = 0;              // 0x6dce34 / 0x6dce38
    int strideX = 0, strideY = 0;        // 0x6dce3c / 0x6dce40 (cursor steps)
    int perPage = 0;                     // 0x6dce44 (cards of the window)
    int tab = 0;                         // 0x6dce48
    int scroll = 0, prevScroll = 0;      // 0x6dce4c / 0x6dce50
    int col = 0, row = 0;                // 0x6dce54 / 0x6dce58
    int photono = 0;                     // 0x6dce5c: the selected card (Get_Photono)
    int moveDir = 0, rowDelta = 0;       // 0x6dce60 / 0x6dce64
    int slideDir = 0, exitReason = 0;    // 0x6dce68 / 0x6dce6c
    int initFlag = 0;                    // 0x6dce70 (set_introinit_flg): 1 keeps the cursor of the last visit
    int jiggle = 0;                      // 0x6dce74 (the denied card's shake, 0x1e frames)
    int retX = 0, retY = 0;              // intro_ret_x / intro_ret_y 0x6de914 / 0x6de918
    int procTime = 0;                    // procIntroMenu()::proc_time 0x6de910
    int32_t spTrain[44][21];             // _T_intro_sptrain: the .data image (inIntroMenu patches the movie one at every open)
    int32_t spMovie[32][21];
    int32_t protoMovie[kMaxEntries] = {};    // _T_proto_movie 0x6de7f0 (1 = unlocked)
    const int32_t (*at)[4] = nullptr;    // _T_intro_at 0x6dce78
    int32_t (*sp)[21] = nullptr;         // _T_intro_sp 0x6de7ec
    bool tablesReady = false;
    Block nor[kMaxEntries];              // intro_nor_attach 0x6dce7c
    Block arr;                           // intro_arr_attach 0x6de874
    void* arrShade[2] = {};              // intro_arr_shade 0x6de908
    bool opened = false;                 // a page is live (between inIntroMenu and outIntroMenu)
};
inline State& state() {
    static State s;
    return s;
}

inline void ensureTables() {
    State& s = state();
    if (s.tablesReady) return;
    for (int i = 0; i < 44; ++i)
        for (int j = 0; j < 21; ++j) s.spTrain[i][j] = imd::kSpTrain[i][j];
    for (int i = 0; i < 32; ++i)
        for (int j = 0; j < 21; ++j) s.spMovie[i][j] = imd::kSpMovie[i][j];
    s.tablesReady = true;
}

// the sprite records are plain sprite-pool records (entrySprite 0x1b1724); a colour word is r | g << 8 | b << 16 | a << 24
inline void paint(void* spr, uint32_t c) {
    if (spr) Paint_Color(static_cast<char*>(spr) + 0x18, c);
}
inline void coat(void* spr, uint32_t c, int k) {
    if (spr) Coating_Color(static_cast<char*>(spr) + 0x18, c, k);
}
inline uint32_t colorWord(const int32_t* c, int r, int g, int b, int a) {
    (void)c;
    return uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
}
// Paint_Color(sprite + 0x18, c2 << 16 | c1 << 8 | c0 | a << 24) with the divisor d (the dim variant halves every channel)
inline uint32_t introColor(int flag, int alphaLimit, int div) {
    const int32_t* c = imd::kColor[flag];
    int a = c[3];
    if (alphaLimit >= 0 && alphaLimit <= a) a = alphaLimit;
    if (div == 2) return uint32_t(c[2] / 2) << 16 | uint32_t(c[1] / 2) << 8 | uint32_t(c[0] / 2) | uint32_t(a / 2) << 24;
    return uint32_t(c[2]) << 16 | uint32_t(c[1]) << 8 | uint32_t(c[0]) | uint32_t(a) << 24;
}

inline RegSprite baseReg() {
    RegSprite r{};
    r.flags = 0x8000;
    r.field04 = 0;
    r.field08 = -100;                    // 0xffffff9c
    r.field0c = -100;
    r.field10 = 0;
    r.field14 = 0;
    r.cropWidth = 0;
    r.cropHeight = 0;
    r.field20 = 0x1001;
    r.field24 = 0x1001;
    r.field28 = 0;
    return r;
}

// entrySprAttachID(-1, x, y, n) + entrySprMoveSlowdown(group, group + 4, *group, group[1], 0.2): the group waits at its start position
// until Position_Set retargets it.
inline void newAttach(Block& a, int x, int y, int count) {
    a.count = count;
    for (void*& p : a.spr) p = nullptr;
    a.attach = entrySprAttachID(-1, x, y, count);
    auto* g = static_cast<dgf::gfx::SprAttachGroup*>(a.attach);
    a.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;   // 0x3e4ccccd
}
inline void attachSprite(Block& a, int j, void* spr, int dx, int dy) {
    if (j >= 0 && j < 4) a.spr[j] = spr;
    if (spr) setSprAttach(a.attach, j, spr, dx, dy);
}
// Position_Set (0x21f83c): retarget the group's move.
inline void positionSet(Block& a, int x, int y) {
    if (a.move) setSprMoveTo(a.move, x, y);
}
// Free_Attach (0x21f87c): cancelSprite on every sprite slot, then cancelSprAttach + cancelSprMove (the port also frees the host-owned sub
// array of the group).
inline void freeAttach(Block& a, int n) {
    for (int j = 0; j < n && j < 4; ++j)
        if (a.spr[j]) cancelSprite(&a.spr[j]);
    if (a.attach) {
        auto* g = static_cast<dgf::gfx::SprAttachGroup*>(a.attach);
        if (g->sub_ptr) {
            std::free(g->sub_ptr);
            g->sub_ptr = nullptr;
        }
        cancelSprAttach(&a.attach);
    }
    if (a.move) cancelSprMove(&a.move);
}
// Entry_Shadow (0x21f848)
inline void entryShadow(Block& a, int idx, int sprIdx, void** list, int p5, int p6) {
    void* base = (sprIdx >= 0 && sprIdx < 4) ? a.spr[sprIdx] : nullptr;
    void* sh = reinterpret_cast<void*>(entrySprShade(base, p6));
    list[idx] = sh;
    shadeAlpha(sh, p5, p5 / p6);
}
inline void freeShade(void** list, int n) {
    for (int i = 0; i < n; ++i)
        if (list[i]) cancelSprShade(&list[i]);
}

// -- Entry_IntroMenuSprite (0x1f4b40): the sprites of one card ---------------------------------------------------------------
inline void entryIntroMenuSprite(int p1) {
    State& s = state();
    Block& b = s.nor[p1];
    RegSprite rs = baseReg();
    const int count = s.at[p1][3];
    b.count = count;
    int pageIdx = (p1 - s.scroll * s.cols) / s.cols;   // __aeabi_idiv
    pageIdx = pageIdx == 1 ? 0xe2 : pageIdx == 2 ? 0x260 : -0x9c;
    newAttach(b, s.at[p1][1], pageIdx, count);
    if (s.tab == 1) {
        if (s.protoMovie[p1] < 1) {
            s.sp[p1][0] = 0x267;               // the "?" face
        } else {
            const int lib = imd::kPrintMovie[p1];
            s.sp[p1][0] = hooks().thumbnail ? hooks().thumbnail(lib) : 0;
        }
    }
    for (int i = 0; i < count && i < kMaxSprites; ++i) {
        rs.field04 = s.sp[p1][i * 7 + 1];
        void* head;
        if (s.tab == 1 && s.protoMovie[p1] == 1 && i == 0)
            head = hooks().fjHead ? hooks().fjHead(s.sp[p1][0]) : nullptr;
        else
            head = hooks().usHead ? hooks().usHead(s.sp[p1][i * 7]) : nullptr;
        void* spr = head ? entrySprite(nullptr, head, &rs) : nullptr;
        attachSprite(b, i, spr, s.sp[p1][i * 7 + 2], s.sp[p1][i * 7 + 3]);
    }
}

// -- Intro_Tra_Posicolor (0x1f4854) / Intro_Tra_Alphacolor (0x1f49a8): the window's card colours ----------------------------------
inline void introTraPosicolor() {
    State& s = state();
    const int base = s.cols * s.scroll;
    for (int i = base; i < base + s.perPage; ++i) {
        Block& b = s.nor[i];
        const bool sel = i == s.photono;
        for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j)
            paint(b.spr[j], introColor(s.sp[i][j * 7 + 5], -1, sel ? 1 : 2));
    }
}
inline void introTraAlphacolor(int limit, int p2) {
    State& s = state();
    const int base = s.cols * s.scroll;
    for (int i = base; i < base + s.perPage; ++i) {
        Block& b = s.nor[i];
        if (i == s.photono) {
            for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j)
                paint(b.spr[j], introColor(s.sp[i][j * 7 + 5], limit, 1));
        } else if (p2 == 0) {
            for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j)
                paint(b.spr[j], introColor(s.sp[i][j * 7 + 5], limit, 2));
        }
    }
}

// -- Intro_Key0..4 (0x1f5020 / 0x1f4850 / 0x1f4fb8 / 0x1f4f50 / 0x1f4edc): the menu key word -> the page's command ---------------
inline int introKey(int dencon, int key) {
    const auto has = [&](int bit) { return (key & bit) != 0; };
    switch (dencon) {
    case 1: return 0;
    case 4:
        if (has(0x1000)) return 1;
        if (has(0x4000)) return 2;
        if (has(0x8000)) return 3;
        if (has(0x2000)) return 4;
        if (has(0x20)) return 9;
        if (has(0x40)) return 7;
        if (has(4) || has(8)) return 8;
        return 0;
    default:   // 0, 2, 3
        if (has(0x1000)) return 1;
        if (has(0x4000)) return 2;
        if (has(0x8000)) return 3;
        if (has(0x2000)) return 4;
        if (has(0x20)) return 9;
        if (has(0x40)) return 7;
        if (has(0x80)) return 8;
        return 0;
    }
}

// -- inIntroMenu (0x1f5088) -----------------------------------------------------------------------------------------------------
// Builds the page for env().tab: the visible window of cards (the first perPage cards from the scroll row), the ring cursor and its
// shadows, the title banner. Leaves intro_states = 1 (layout).
inline void inIntroMenu() {
    State& s = state();
    const Env& e = env();
    ensureTables();
    if (hooks().outCredit) hooks().outCredit();   // debug_check = 0; outCredit(); initMenuPadPut(); inTitPut(3);
    if (hooks().inTitPut) hooks().inTitPut(3);
    s.tab = e.tab;
    if (s.initFlag == 0) {
        s.col = s.row = s.photono = s.prevScroll = s.scroll = 0;
        s.initFlag = 1;
    }
    s.moveDir = s.rowDelta = s.slideDir = s.exitReason = 0;   // the 16-byte zero store at 0x6dce60
    if (s.tab == 0) {
        s.sp = s.spTrain;
        s.rows = 0xb;
        s.at = imd::kAtTrain;
        s.cols = 4;
        s.strideY = 0x52;
        s.strideX = 0x81;
        s.perPage = 0xc;
    } else if (s.tab == 1) {
        s.rows = 8;
        s.cols = 4;
        s.strideY = 0x52;
        s.strideX = 0x81;
        s.perPage = 0xc;
        for (int i = 0; i < 24; ++i) {
            const int idx = imd::kCreateMovie[i];
            const int permit = e.moviePermit ? e.moviePermit[i] : 0;
            if (permit == 1) {
                s.protoMovie[idx] = 1;
                s.spMovie[idx][19] = s.spMovie[idx][20];   // +0x4c = +0x50
                s.spMovie[idx][12] = s.spMovie[idx][13];   // +0x30 = +0x34
            } else {
                s.spMovie[idx][12] = 2;                    // +0x30
                s.spMovie[idx][19] = 2;                    // +0x4c
                s.protoMovie[idx] = 0;
            }
        }
        s.at = imd::kAtMovie;
        s.sp = s.spMovie;
    }
    const int base = s.scroll * s.cols;
    for (int i = base; i < base + s.perPage; ++i) entryIntroMenuSprite(i);

    // the ring cursor: two sprites on a group parked at the tab's exit position, a shadow of each
    Block& a = s.arr;
    RegSprite rs = baseReg();
    rs.cropWidth = imd::kArrowMxy[s.tab][0];
    rs.cropHeight = imd::kArrowMxy[s.tab][1];
    const int n = imd::kAtArrow[s.tab][4];
    newAttach(a, imd::kAtArrow[s.tab][2], imd::kAtArrow[s.tab][3], n);
    for (int i = 0; i < n; ++i) {
        rs.field04 = imd::kSpArrow[i][1];
        rs.field10 = int32_t(i == 1 ? 0x805ee5b1u : 0x806cd282u);
        rs.field14 = 0;
        void* head = hooks().usHead ? hooks().usHead(imd::kSpArrow[i][0]) : nullptr;
        void* spr = head ? entrySprite(nullptr, head, &rs) : nullptr;
        attachSprite(a, i, spr, imd::kSpArrow[i][2], imd::kSpArrow[i][3]);
    }
    entryShadow(a, 0, 0, &s.arrShade[0], 0x80, 0x10);
    entryShadow(a, 0, 1, &s.arrShade[1], 0x80, 0x10);
    s.st = 1;
    s.opened = true;
}

// -- outIntroMenu (0x1f6634): frees the ring, its shadows and the first three rows of the window (the original's bound) -----------
inline void outIntroMenu() {
    State& s = state();
    s.st = 0;
    freeShade(s.arrShade, 2);
    freeAttach(s.arr, imd::kAtArrow[s.tab][4]);
    const int base = s.scroll * s.cols;
    for (int i = base; i < base + s.cols * 3; ++i) freeAttach(s.nor[i], s.at[i][3]);
    s.opened = false;
}
// the page leaves before the original frees it (a forced screen change): free what is built, every row of the window
inline void freePage() {
    State& s = state();
    if (!s.opened) return;
    s.st = 0;
    freeShade(s.arrShade, 2);
    freeAttach(s.arr, imd::kAtArrow[s.tab][4]);
    for (int i = 0; i < kMaxEntries; ++i) freeAttach(s.nor[i], kMaxSprites);
    s.opened = false;
}

// the window row class of a card at window position k: the row's y while it is on screen
inline int rowY(int k, int cols) {
    const int r = k / cols;
    return r == 0 ? 0x90 : r == 1 ? 0xe2 : 0x134;
}

// -- Intro_Up_Movecheck (0x1f4cec) / Intro_Down_Movecheck (0x1f4de4) -------------------------------------------------------------
inline void introUpMovecheck() {
    State& s = state();
    if (s.prevScroll == s.scroll) return;
    s.prevScroll = s.scroll;
    const int cols = s.cols;
    int i = cols * s.scroll;
    const int bound = cols * (s.scroll + 4);
    for (int k = 0; i < bound; ++i, ++k) {
        Block& b = s.nor[i];
        switch (k / cols) {
        case 0:
            entryIntroMenuSprite(i);
            if (auto* mv = static_cast<SprMoveEntry*>(b.move)) {
                mv->curY = -56.0f;
                mv->curX = float(s.at[i][1]);
            }
            positionSet(b, s.at[i][0], 0x90);
            break;
        case 1: positionSet(b, s.at[i][0], 0xe2); break;
        case 2: positionSet(b, s.at[i][0], 0x134); break;
        case 3: positionSet(b, s.at[i][1], 0x1fc); break;
        }
    }
    s.st = 4;
}
inline void introDownMovecheck() {
    State& s = state();
    if (s.prevScroll == s.scroll) return;
    s.prevScroll = s.scroll;
    const int cols = s.cols;
    int i = cols * (s.row - 3);
    const int bound = cols * s.row + cols;
    for (int k = 0; i < bound; ++i, ++k) {
        Block& b = s.nor[i];
        switch (k / cols) {
        case 0: positionSet(b, s.at[i][1], -0x38); break;
        case 1: positionSet(b, s.at[i][0], 0x90); break;
        case 2: positionSet(b, s.at[i][0], 0xe2); break;
        case 3:
            entryIntroMenuSprite(i);
            if (auto* mv = static_cast<SprMoveEntry*>(b.move)) mv->curY = 508.0f;
            positionSet(b, s.at[i][0], 0x134);
            break;
        }
    }
    s.st = 5;
}

// the page-jump tail (LAB_001f57fc ..): free the window's first 16 cards, re-enter the new page
inline void pageJumpTail(int rowT, int page) {
    State& s = state();
    const int cols = s.cols;
    s.row = rowT;
    menuSe(1);
    {
        const int start = cols * s.scroll;
        for (int k = 0; k < 0x10; ++k) freeAttach(s.nor[start + k], s.at[start + k][3]);
    }
    s.scroll = imd::kIntroPage[page][1];
    s.rowDelta = s.row;
    s.photono = cols * s.row;
    s.col = 0;
    s.prevScroll = s.scroll;
    const int base = cols * s.scroll;
    for (int i = base; i < base + s.perPage; ++i) entryIntroMenuSprite(i);
    for (int i = base, k = 0; i < base + s.perPage; ++i, ++k) positionSet(s.nor[i], s.at[i][0], rowY(k, cols));
    positionSet(s.arr, s.col * s.strideX + imd::kAtArrow[s.tab][0], s.strideY * (s.row - s.scroll) + imd::kAtArrow[s.tab][1]);
    s.st = 2;
}

// the flag word (colour index) of sprite 0 of card i (the occupied test of the cursor moves: 2 = no card)
inline int spFlag(int card) {
    State& s = state();
    return (card >= 0 && card < kMaxEntries) ? s.sp[card][5] : 0;
}

// the ring's rotation: +0x64 of both sprites (one turns each way)
inline void ringSlide() {
    State& s = state();
    void* a0 = s.arr.spr[0];
    void* a1 = s.arr.spr[1];
    if (!a0 || !a1) return;
    namespace sd = dgf::gfx::spritedrain;
    int32_t v0 = int32_t(sd::recLoad(a0, 0x64));
    int32_t v1 = int32_t(sd::recLoad(a1, 0x64));
    if (s.slideDir == 0) {
        v0 += 0x50;
        v1 -= 0x50;
        if (v0 > 0xfff) v0 = v1 = 0;
    } else if (s.slideDir == 1) {
        v0 -= 0x50;
        v1 += 0x50;
        if (v0 < -0xfff) v0 = v1 = 0;
    } else {
        return;
    }
    sd::recStore(a0, 0x64, uint32_t(v0));
    sd::recStore(a1, 0x64, uint32_t(v1));
}

// -- procIntroMenu (0x1f5354): one menu tick; returns 0 ---------------------------------------------------------------------
inline int procIntroMenu() {
    State& s = state();
    const Env& e = env();
    if (s.st == 0) return 0;
    ringSlide();

    const int retYAtEntry = s.retY;
    const int scrollAtEntry = s.scroll;
    const int tab = s.tab;
    const int cols = s.cols;
    const int rows = s.rows;
    const int32_t* aa = imd::kAtArrow[tab];

    switch (s.st) {
    case 1: {   // layout
        positionSet(s.arr, s.col * s.strideX + aa[0], s.strideY * (s.row - s.scroll) + aa[1]);
        const int base = s.scroll * cols;
        for (int i = base, k = 0; i < base + s.perPage; ++i, ++k) positionSet(s.nor[i], s.at[i][0], rowY(k, cols));
        s.st = 2;
        break;
    }
    case 2: {   // fade in
        const int t = s.procTime;
        if (t < 0x15) {
            s.procTime = t + 1;
            introTraAlphacolor((t + 1) * 6, 0);
        } else {
            s.procTime = t + 1;
            introTraPosicolor();
            s.st = 3;
            s.procTime = 0;
        }
        break;
    }
    case 3: {   // active navigation
        const int cmd = introKey(e.dencon, e.menuKey);
        switch (cmd) {
        case 1: {   // up
            if (s.row < 1) return 0;
            s.row--;
            s.moveDir = 1;
            s.rowDelta--;
            s.photono = s.col + cols * s.row;
            while (spFlag(s.photono) == 2) {   // the card is missing: slide left
                s.col--;
                s.photono = cols * s.row + s.col;
            }
            int d;
            if (s.row < rows - 3) {
                d = s.row - s.scroll;
                if (d < 0) {
                    d = 0;
                    s.scroll = s.row;
                }
            } else {
                d = s.row - s.scroll;
            }
            positionSet(s.arr, s.strideX * s.col + aa[0], s.strideY * d + aa[1]);
            introUpMovecheck();
            introTraPosicolor();
            if (s.st == 4) {
                // the incoming (scroll) row is blanked: the transition fades it back in
                const int w0 = cols * s.scroll;
                for (int i = w0, k = 0; i < w0 + cols * 4; ++i, ++k)
                    if (k / cols == 0)
                        for (int j = 0; j < s.nor[i].count && j < kMaxSprites; ++j) paint(s.nor[i].spr[j], 0);
            }
            menuSe(0);
            break;
        }
        case 2: {   // down
            if (rows - 1 <= s.row) return 0;
            const int newRow = s.row + 1;
            s.moveDir = 2;
            s.photono = s.col + cols * newRow;
            while (spFlag(s.photono) == 2) {
                s.col--;
                s.photono = cols * newRow + s.col;
            }
            int d;
            if (newRow < 3) {
                d = newRow - s.scroll;
            } else {
                d = newRow - s.scroll;
                if (d == 3) {
                    s.scroll = s.row - 1;
                    d = newRow - s.scroll;
                }
            }
            const int x = s.strideX * s.col + aa[0];
            const int y = s.strideY * d + aa[1];
            s.rowDelta++;
            s.row = newRow;
            positionSet(s.arr, x, y);
            introDownMovecheck();
            introTraPosicolor();
            menuSe(0);
            break;
        }
        case 3: {   // left
            if (s.col > 0) {
                s.col--;
                s.photono = cols * s.row + s.col;
                positionSet(s.arr, s.strideX * s.col + aa[0], s.strideY * (s.row - scrollAtEntry) + aa[1]);
                introTraPosicolor();
                menuSe(0);
                return 0;
            }
            if (s.row < 1) return 0;
            s.row--;
            s.col = cols - 1;
            const int rowBase = s.row * cols;
            s.rowDelta--;
            s.photono = s.col + rowBase;
            if (spFlag(s.photono) == 2) {
                int f;
                int prev = s.photono;
                do {
                    f = spFlag(prev - 1);   // the flag of the card before (the one-ahead read)
                    s.col--;
                    s.photono = rowBase + s.col;
                    prev = s.photono;
                } while (f == 2);
            }
            int d = s.row - s.scroll;
            if (s.row < rows - 3 && d == -1) {
                d = 0;
                s.scroll = s.row;
            }
            positionSet(s.arr, s.strideX * s.col + aa[0], s.strideY * d + aa[1]);
            introUpMovecheck();
            introTraPosicolor();
            menuSe(0);
            break;
        }
        case 4: {   // right
            if (s.col < cols - 1) {
                const int newCol = s.col + 1;
                const int sel = s.row * cols + newCol;
                if (spFlag(sel) != 2) {
                    s.col = newCol;
                    s.photono = sel;
                    positionSet(s.arr, s.strideX * newCol + aa[0], s.strideY * (s.row - scrollAtEntry) + aa[1]);
                    introTraPosicolor();
                    menuSe(0);
                    return 0;
                }
            }
            if (rows - 1 <= s.row) return 0;
            const int newRow = s.row + 1;
            s.col = 0;
            int d = newRow - s.scroll;
            if (2 < newRow && d == 3) {
                s.scroll = s.row - 1;
                d = newRow - s.scroll;
            }
            s.photono = cols * newRow;
            const int x = aa[0];
            const int y = s.strideY * d + aa[1];
            s.rowDelta++;
            s.row = newRow;
            positionSet(s.arr, x, y);
            introDownMovecheck();
            introTraPosicolor();
            menuSe(0);
            break;
        }
        case 7:   // cancel
            s.st = 6;
            menuSe(3);
            break;
        case 8:   // exit to the model ring (the Train introduction tab only)
            if (tab != 1) {
                if (hooks().cancelBgPic) hooks().cancelBgPic(0);
                s.exitReason = 2;
                s.st = 7;
                if (hooks().outTitPut) hooks().outTitPut();
                menuSe(2);
            }
            break;
        case 9: {   // decide
            if (tab == 1 && s.protoMovie[s.photono] == 0 && s.jiggle == 0) {
                // a locked movie: the card shakes
                menuSe(4);
                const auto* g = static_cast<const dgf::gfx::SprAttachGroup*>(s.nor[s.photono].attach);
                if (!g) {
                    break;
                }
                s.retX = g->base_x;
                s.retY = g->base_y;
                void* spr = s.nor[s.photono].spr[0];
                coat(spr, 0x80505aa2u, 0);
                coat(spr, 0x800f1933u, 1);
                coat(spr, 0x80505aa2u, 2);
                coat(spr, 0x800f1933u, 3);
                s.st = 9;
                s.jiggle = 0x1e;
            } else {
                if (hooks().cancelBgPic) hooks().cancelBgPic(0);
                s.exitReason = 1;
                s.st = 7;
                if (hooks().outTitPut) hooks().outTitPut();
                menuSe(2);
            }
            break;
        }
        case 10: {   // page up (the Train introduction tab)
            if (tab != 0) return 0;
            int rowT, page;
            if (s.row > 5)       { rowT = 5; page = 3; }
            else if (s.row > 3)  { rowT = 3; page = 2; }
            else if (s.row > 1)  { rowT = 1; page = 1; }
            else if (s.row <= 0) return 0;
            else                 { rowT = 0; page = 0; }
            pageJumpTail(rowT, page);
            break;
        }
        case 0xb: {  // page down
            if (tab != 0) return 0;
            int rowT, page;
            if (s.row < 0)       { rowT = 0; page = 0; }
            else if (s.row == 0) { rowT = 1; page = 1; }
            else if (s.row < 3)  { rowT = 3; page = 2; }
            else if (s.row > 4)  return 0;
            else                 { rowT = 5; page = 3; }
            pageJumpTail(rowT, page);
            break;
        }
        default:
            break;
        }
        break;
    }
    case 4:
    case 5: {   // scroll transition (up = 4, down = 5)
        const bool isDown = (s.st == 5);
        const int t = s.procTime;
        if (t < 0x14) {
            // part A: the departing row fades out (halved colour, alpha = min(table alpha, (0x14 - t) * 6) / 2)
            {
                const int aRow = isDown ? cols * (s.row - 3) : cols * (s.scroll + 3);
                const int lim = (0x14 - t) * 6;
                for (int i = aRow, k = 0; k < cols; ++k, ++i)
                    for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j)
                        paint(s.nor[i].spr[j], introColor(s.sp[i][j * 7 + 5], lim, 2));
            }
            // part B: the incoming row fades in (alpha = min(table alpha, 6 t) / 2)
            {
                const int bRow = isDown ? cols * s.row : cols * s.scroll;
                const int lim = 6 * t;
                for (int i = bRow, k = 0; k < cols; ++k, ++i)
                    for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j)
                        paint(s.nor[i].spr[j], introColor(s.sp[i][j * 7 + 5], lim, 2));
            }
            // tail: the selected card repaints in full colour (alpha = min(table alpha, 12 t))
            {
                const int lim = 12 * t;
                const int base = cols * s.scroll;
                for (int i = base; i < base + s.perPage; ++i)
                    if (i == s.photono)
                        for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j)
                            paint(s.nor[i].spr[j], introColor(s.sp[i][j * 7 + 5], lim, 1));
            }
            s.procTime = t + 1;
            return 0;
        }
        // past the ramp: the departed row is freed, back to the active state
        {
            const int fRow = isDown ? cols * (s.row - 3) : cols * (s.scroll + 3);
            for (int k = 0; k < cols; ++k) freeAttach(s.nor[fRow + k], s.at[fRow + k][3]);
        }
        s.st = 3;
        introTraPosicolor();
        s.procTime = 0;
        break;
    }
    case 6: {   // exit fade
        if (s.procTime == 0) {
            positionSet(s.arr, aa[2], aa[3]);   // the ring parks at the tab's exit position
            const int base = s.scroll * cols;
            for (int i = base, k = 0; i < base + s.perPage; ++i, ++k) {
                const int r = k / cols;
                const int y = (r == 0) ? -0x38 : (r == 1) ? 0xe2 : 0x1fc;
                positionSet(s.nor[i], s.at[i][1], y);
            }
            if (s.exitReason != 0) {
                if (hooks().offBgWord) hooks().offBgWord();
                if (hooks().cancelExplainMsg) hooks().cancelExplainMsg();
            }
        }
        const int a = 0x13 - s.procTime;
        s.procTime = s.procTime + 1;
        introTraAlphacolor(a * 6, 0);
        if (s.procTime > 0x13) {
            s.st = 8;
            s.procTime = 0;
        }
        break;
    }
    case 7: {   // the chosen card flickers for 40 frames
        if (s.procTime < 0x28) {
            const int i = s.photono;
            if ((s.procTime & 1) == 0) {
                for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j)
                    paint(s.nor[i].spr[j], introColor(s.sp[i][j * 7 + 5], -1, 1));
            } else {
                for (int j = 0; j < s.at[i][3] && j < kMaxSprites; ++j) {
                    const int32_t* c = imd::kColor[s.sp[i][j * 7 + 5]];
                    paint(s.nor[i].spr[j], uint32_t(c[1]) << 8 | uint32_t(c[2]) << 16 | uint32_t(c[0]) | uint32_t(c[3] + 0x20) * 0x1000000u);
                }
            }
            s.procTime = s.procTime + 1;
        } else {
            s.st = 6;
            introTraPosicolor();
            s.procTime = 0;
            if (hooks().freeBgPic) hooks().freeBgPic(0);
        }
        break;
    }
    case 9: {   // the denied card's shake (30 frames)
        Block& b = s.nor[s.photono];
        auto* g = static_cast<dgf::gfx::SprAttachGroup*>(b.attach);
        if (!g) return 0;
        g->base_x = s.retX;
        g->base_y = retYAtEntry;
        // rand() % 9: an inlined NEON pair-add per 32-bit lane (no carry between the lanes); case 4 nudges nothing, case 6 is (-1, -1)
        switch (libcrand::stream().next() % 9) {
        case 0: g->base_x += -1; g->base_y += 1;  break;
        case 1: g->base_y += 1;                   break;
        case 2: g->base_x += 1; g->base_y += 1;   break;
        case 3: g->base_x += -1;                  break;
        case 5: g->base_x += 1;                   break;
        case 6: g->base_x += -1; g->base_y += -1; break;
        case 7: g->base_y += -1;                  break;
        case 8: g->base_x += 1; g->base_y += -1;  break;
        default: break;
        }
        s.jiggle = s.jiggle - 1;
        if (s.jiggle < 1) {
            s.jiggle = 0;
            s.st = 3;
            g->base_y = s.retY;
            g->base_x = s.retX;
            paint(b.spr[0], 0x80808080u);
        }
        break;
    }
    default:
        break;   // state 8: terminal, introduction_train() routes
    }
    return 0;
}

// introduction_train (0x1f06a4) param_1 == 0, once per menu tick before the chain: at state 8 the page is freed and the exit reason says
// where to go. Returns -1 while the page runs, else the exit reason (0 cancel -> MMenu_Open(1), 1 photo / movie, 2 model).
inline int pollHandoff() {
    State& s = state();
    if (s.st != 8) return -1;
    const int reason = s.exitReason;
    outIntroMenu();
    return reason;
}

}  // namespace intromenu
}  // namespace dgf
