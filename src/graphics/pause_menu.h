// pause_menu.h - the in-game PAUSE MENU of the original (mainMapMode 7, pauseFunc 0x1e7764), ported from the original binary
// (Ghidra and Binary Ninja read side by side for every function below; where the two decompilers disagree the raw disassembly decides).
//
//   0x1e7764 pauseFunc (mainFunc[7])    0x1eb3fc checkPause (gamelogic/native_ports.h, game_loop.h)   0x1eb43c initPause
//   0x1eb544 pauseFuncMain              0x1ea060 controlFadeCursor (.part.5)   0x1ca740 initGamePadPut / 0x1ca924 procGamePadPut
//   0x1ea45c entryPauseMenuSound        0x1ea738 entryPauseMenuYesNo           0x1eaba8 entryPauseMenuMain   0x1eaf14 entryPauseMenuDispPat
//   0x1ea02c pFuncWinIn   0x1ea3b0 pFuncChange   0x1eaa1c pFuncSelect   0x1e9f58 pFuncSelYesNo   0x1e9ec0 pFuncSoundSet
//   0x1eb218 pFuncSelDispPat   0x1eae90 pFuncSave   0x1ea2dc pFuncAllEnd   0x1ea200 changeDispPattern
//
// Like the game-over overlay (gm_over.h) it is NOT a separate screen: pauseFunc returns 1 and GameTask keeps running the active frame, so the scene
// (frozen: GameCondition bit 1), the HUD and the menu sprites share one frame. The menu is a page machine: pFunc selects the page function from the
// table at 0x42c448 {WinIn, Change, Select, SelYesNo, SoundSet, SelDispPat, Save, AllEnd}; menuNo is the page (0 main, 1 stop driving, 2 back to the
// start station, 3 sound, 4 display, 5 save; entryPMenuSp 0x42c378 = {Main, YesNo, YesNo, Sound, DispPat, YesNo}); selMenu the cursor row.
//
// The state block is the original's 0x6d7988 block (menuNo +0x00, pFunc +0x04, selMenu +0x08, fadeWFlg +0x10, fadeMFlg +0x14, controlFadeCursor
// mbk / frm / reg +0x18 / +0x1c / +0x20, fadeMCnt +0x24, pauseSpm +0x28 (51 sprite slots 0x6d79b0), toneMode +0x110, scrnTPoly +0x114, nextSel +0x11c,
// selBk +0x120, pFuncSave::mde +0x124, fadeWCnt +0x128, setScreenTone()::poly +0x12c, toneFrm +0x178) and the display pattern words dpat 0x6d7a80
// .. 0x6d7a90 (dpat[0] speed meter 0..2, dpat[1..4] distance / G sensor / navigation / signs 0..1).
//
// Slot map of pauseSpm (word index from 0x6d79b0): [0] the "PAUSE MENU" banner (initPause; cancelled only by pFuncAllEnd), [1..6] the page labels,
// [8..13] their yellow copies (the cursor highlight; controlFadeCursor / the slide of pauseFuncMain write them), the display page adds the value
// sprites [15 + r] (tex 0x134), [21 + r] (0x130, the 有 / 無 / 通常 text), [27 + r] (0x135) with yellow twins [33 + r], [39 + r], [45 + r].
//
// The sprites and the dark tone box live in the same sprite and box pools the HUD uses, so they flow through procSprMove/Attach/Shade ->
// sortSprite -> the sprite batch and polyDrain. Assets: game2d_mem.dat (gamespman) ids 0x11c .. 0x13a.
#pragma once

#include "hud_common.h"
#include "../gamelogic/native_ports.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {
namespace pausemenu {

// -- seams to the host loop ---------------------------------------------------------------------
// The world-facing side effects of the original, bound once by main.cpp. An unbound seam is skipped (headless tests).
struct Hooks {
    std::function<void(int)> setMainMapMode;                   // setMainMapMode (0x1e7974): AllEnd passes 2 (run), 8 (fadeOutMapFunc)
    std::function<void(int)> sePlay;                           // SePlay (0x20185c): SE code -> the audio path
    std::function<void()> pcmStop;                             // PcmStop (initPause)
    std::function<void()> initPad;                             // initGamePadPut (0x1ca740, the tail call of initPause)
    std::function<void()> procPad;                             // procGamePadPut (0x1ca924 = procPadPut), once per pauseFuncMain
    std::function<void()> freePad;                             // freeGamePadPut (0x1ca908), pFuncAllEnd
    std::function<void(int, const int*)> changeDispPattern;    // changeDispPattern (0x1ea200): the HUD widget of row `row` slides in / out
    std::function<void(int)> mcardInit;                        // mcardFunctionInit (0x1adfd4)
    std::function<bool()> mcardMain;                           // mcardFunctionMain (0x1ae014): true when the save UI is done
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

constexpr int kSlots = 51;   // pauseSpm 0x6d79b0 .. 0x6d7a78 (the cancel loops walk words 1 .. 50, pFuncAllEnd's from the word before: 0 .. 50)

struct Ui {
    int menuNo = 0;         // 0x6d7988
    int pFunc = 0;          // 0x6d798c
    int selMenu = 0;        // 0x6d7990
    int selBk = 0;          // 0x6d7aa8
    int nextSel = 0;        // 0x6d7aa4 (-1 once the page change took it)
    int fadeWFlg = 0;       // 0x6d7998: 2 fade in, 4 steady, 8 fade out, 1 gone
    int fadeMFlg = 0;       // 0x6d799c: 2 fade in, 4 steady, 8 fade out, 1 gone
    int fadeWCnt = 0;       // 0x6d7ab0: 0 .. 12
    int fadeMCnt = 0;       // 0x6d79ac: 0 .. 21
    int toneMode = 0;       // 0x6d7a98: 0 off, 1 fade in, 2 fade out, 3 held
    int toneFrm = 0;        // 0x6d7b00
    void* scrnTPoly = nullptr;   // 0x6d7a9c: the dark tone box (a poly-pool slot)
    void* slot[kSlots] = {};     // 0x6d79b0 pauseSpm
    int curFrm = 0xf;       // controlFadeCursor()::frm 0x6d79a4
    int curReg = 1;         // controlFadeCursor()::reg 0x6d79a8
    int curMbk = 0;         // controlFadeCursor()::mbk 0x6d79a0
    int winInMde = 0;       // pFuncWinIn()::mde
    int changeMde = 0;      // pFuncChange()::mde
    int allEndMde = 0;      // pFuncAllEnd()::mde
    int saveMde = 0;        // pFuncSave()::mde 0x6d7aac
    int dpat[5] = {};       // 0x6d7a80 .. 0x6d7a90: the display pattern working copy
    bool active = false;    // initPause ran and pFuncAllEnd has not finished
    int loop = 0;           // debug: frames since initPause
};
inline Ui& ui() {
    static Ui u;
    return u;
}

inline bool dbgOn() {
    static const bool on = std::getenv("DGF_PAUSE_DBG") != nullptr;
    return on;
}
// DGF_PAUSE_DBG's swap column: the presented swap count (set by main.cpp), so the per-sim-frame prints line up with a DGF_SHOT_SWAPS series.
inline int (*swapCountFn)() = nullptr;
inline int dbgSwap() { return swapCountFn ? swapCountFn() : -1; }

using hudsp::RI;
using hudsp::RU;
using hudsp::WI;
using hudsp::WU;

// menuSe (0x20a890): SePlay(2) for id 0, 0x13 for 1, 3 for 2, 7 for 3, 8 for 4, 4 for 5, 0xf for 7, 0xc for 8 and 9.
inline void menuSe(int id) {
    static const int kSe[10] = {2, 0x13, 3, 7, 8, 4, 0, 0xf, 0xc, 0xc};   // id 6 and > 9: no sound (switch default)
    if (id < 0 || id > 9 || kSe[id] == 0) return;
    if (hooks().sePlay) hooks().sePlay(kSe[id]);
}

// getMenuKey(*(getGameStatus() + 4)) (the page functions): the menu key word of the player. One sim frame reads the host's edge word once.
inline int menuKey() {
    auto* s = nativeGameSession();
    if (!s) return 0;
    const int idx = (s->gameStatus1 >= 0 && s->gameStatus1 < 4) ? s->gameStatus1 : 0;
    const int key = getMenuKey(idx);
    s->mnkey[idx] = 0;   // the host fills edge words once per key press; one sim frame consumes them
    return key;
}

// -- the data of the original (read from the ELF) --------------------------------------------------------------------
// entryPauseMenuMain()::texPt 0x42c400: the six row labels (the table starts one word earlier, 0x42c3fc; the first id is read at +4).
constexpr int kMainTex[6] = {0x11c, 0x11d, 0x11e, 0x11f, 0x120, 0x122};
// entryPauseMenuYesNo()::texPt 0x42c3e0: plate / text ids {0x125 .. 0x129}, the yes / no pair at 0x42c3f4 {0x123, 0x124}.
constexpr int kYesNoTex[5] = {0x125, 0x126, 0x127, 0x128, 0x129};
constexpr int kYesNoLoopTex[2] = {0x123, 0x124};
// CSWTCH.2277 0x42c398 (plate id index), CSWTCH.2278 0x42c3b0 (text id index), CSWTCH.2279 0x42c3c8 (x of the plate), per menuNo - 1 (0 .. 4).
constexpr int kYesNoPlateIdx[5] = {0, 1, 0, 0, 3};
constexpr int kYesNoTextIdx[5] = {2, 2, 0, 0, 4};
constexpr int kYesNoX[5] = {0x1c3, 0x1ac, 0x1c3, 0x1c3, 0x1b4};
// entryPauseMenuSound()::texPt 0x42c390.
constexpr int kSoundLoopTex[2] = {0x138, 0x139};
// entryPauseMenuDispPat()::texPt 0x42c418 (the five row labels) and setDispPatSprite()::texPt0 0x42c430 / texPt1 0x42c440 (the value text by value:
// the speed meter 0 .. 2 / the four switches 0 .. 1).
constexpr int kDispTex[5] = {0x12a, 0x12b, 0x12c, 0x12d, 0x12e};
constexpr int kDispTexPt0[3] = {0x131, 0x132, 0x133};
constexpr int kDispTexPt1[2] = {0x131, 0x130};

// The five `sp` blocks of the original (.data 0x605798 sound, 0x6057c8 yes/no, 0x6057f8 main, 0x605828 display page, 0x605858 banner; 11 words
// each, the ELF values): flags 0x8000, depth 0x29, x / y 0 (the entry functions write them), colour 0x808080 (alpha 0), no crop, scale 0x1000.
// The banner's block (entryPauseWin()::sp 0x605858) has depth 0x2e and x / y = (180, 64).
inline RegSprite makeSp(int depth, int x, int y) {
    RegSprite sp{};
    sp.flags = 0x8000u;
    sp.field04 = depth;
    sp.field08 = x;
    sp.field0c = y;
    sp.field10 = 0x808080;
    sp.field14 = 0;
    sp.cropWidth = 0;
    sp.cropHeight = 0;
    sp.field20 = 0x1000;
    sp.field24 = 0x1000;
    sp.field28 = 0;
    return sp;
}

inline void* head(int texId) { return hudsp::headMem(texId); }

// The 4-pair colour paint: the low words (+0x30 / +0x38 / +0x40 / +0x48) = (word & 0xff000000) | lo, the high words |= hi.
inline void paint4(void* h, uint32_t lo, uint32_t hi = 0) {
    if (!h) return;
    for (uint32_t off = 0x30; off <= 0x48; off += 8) {
        WU(h, off, (RU(h, off) & 0xff000000u) | lo);
        WU(h, off + 4, RU(h, off + 4) | hi);
    }
}

// The cancel loops (entryPauseMenu*: words 1 .. 50, the banner stays; pFuncAllEnd: words 0 .. 50): cancelSprite on every non-zero slot.
inline void cancelSlots(Ui& u, int first) {
    for (int i = first; i < kSlots; ++i) {
        if (u.slot[i]) cancelSprite(&u.slot[i]);
    }
}

// -- the page builders ------------------------------------------------------------------------------------------
// entryPauseMenuMain 0x1eaba8: six rows of (teal label, yellow copy) at (406 - 10 r, 120 + 38 r), pivot x = the width (right-aligned). The paint
// constant 0x404080 (pool 0x1eae58 / 0x1eae60) is the "not available" colour: rows 3 .. 5 in game modes 1 and 2, rows 3 and 5 in mode 3, the save
// row when the autosave option (+0x48) is on.
inline void entryMain(Ui& u) {
    cancelSlots(u, 1);
    auto* s = nativeGameSession();
    const int mode = getGameMode();   // *getGameStatus() (0x6d32f8)
    const bool autosave = s && s->save.options.autosave_enabled == 1;   // M[getOptionData() + 0x48]
    RegSprite sp = makeSp(0x29, 0, 0);
    for (int i = 0; i != 6; ++i) {
        // vmla.i32: pos = (0x196, 0x78) + i * (-10, 0x26), per 32-bit lane
        sp.field08 = static_cast<int32_t>(0x196u + static_cast<uint32_t>(i) * 0xfffffff6u);
        sp.field0c = static_cast<int32_t>(0x78u + static_cast<uint32_t>(i) * 0x26u);
        const int tex = kMainTex[i];
        void* h = entrySprite(nullptr, head(tex), &sp);
        if (h) {
            paint4(h, 0x769047u);
            WI(h, 0x54, RI(h, 0x20));
            bool dim;
            if (static_cast<unsigned>(mode - 1) > 1u)   // not game mode 1 / 2
                dim = (mode == 3) ? (i == 3 || i == 5) : (i == 5 && autosave);
            else
                dim = (i >= 3 && i <= 5);
            if (dim) paint4(h, 0x404080u);
        }
        u.slot[1 + i] = h;
        void* hv = entrySprite(nullptr, head(tex), &sp);
        if (hv) {
            paint4(hv, 0xc4ffu);
            WI(hv, 0x54, RI(hv, 0x20));
            WI(hv, 0x08, 0x28);
        }
        u.slot[8 + i] = hv;
    }
}

// entryPauseMenuSound 0x1ea45c: the yellow plate (0x136 at 0x1a8, 0x78) and text (0x137 at 0x19e, 0x9e), then the two choices (0x138 in-car announce,
// 0x139 BGM) at (0x180 - 10 k, 0x110 + 0x26 k), teal with a yellow copy; the choices are rows 2 and 3 of the cursor.
inline void entrySound(Ui& u) {
    cancelSlots(u, 1);
    RegSprite sp = makeSp(0x29, 0, 0);
    sp.field08 = 0x1a8;
    sp.field0c = 0x78;
    void* h1 = entrySprite(nullptr, head(0x136), &sp);
    if (h1) { paint4(h1, 0xc4ffu); WI(h1, 0x54, RI(h1, 0x20)); }
    u.slot[1] = h1;
    sp.field08 = 0x19e;
    sp.field0c = 0x9e;
    void* h2 = entrySprite(nullptr, head(0x137), &sp);
    if (h2) { paint4(h2, 0xc4ffu); WI(h2, 0x54, RI(h2, 0x20)); }
    u.slot[2] = h2;
    int x = 0x180, y = 0x110;
    for (int k = 0; k < 2; ++k) {
        sp.field08 = x;
        sp.field0c = y;
        void* h = entrySprite(nullptr, head(kSoundLoopTex[k]), &sp);
        if (h) { paint4(h, 0x769047u); WI(h, 0x54, RI(h, 0x20)); }
        u.slot[3 + k] = h;
        void* hv = entrySprite(nullptr, head(kSoundLoopTex[k]), &sp);
        if (hv) { paint4(hv, 0xc4ffu); WI(hv, 0x54, RI(hv, 0x20)); WI(hv, 0x08, 0x28); }
        u.slot[10 + k] = hv;
        x -= 10;
        y += 0x26;
    }
}

// entryPauseMenuYesNo 0x1ea738: the question (plate + text, yellow) and the choices はい / いいえ (0x123 / 0x124, rows 2 and 3 of the cursor). menuNo - 1 > 4
// takes the fallback (plate x 0x1c3, ids 0).
inline void entryYesNo(Ui& u) {
    cancelSlots(u, 1);
    const unsigned idx = static_cast<unsigned>(u.menuNo - 1);
    int px, plateIdx, textIdx;
    if (idx > 4u) {
        px = 0x1c3; plateIdx = 0; textIdx = 0;
    } else {
        px = kYesNoX[idx]; plateIdx = kYesNoPlateIdx[idx]; textIdx = kYesNoTextIdx[idx];
    }
    RegSprite sp = makeSp(0x29, 0, 0);
    sp.field08 = px;
    sp.field0c = 0x78;
    void* h1 = entrySprite(nullptr, head(kYesNoTex[plateIdx]), &sp);
    if (h1) { paint4(h1, 0xc4ffu); WI(h1, 0x54, RI(h1, 0x20)); }
    u.slot[1] = h1;
    sp.field08 = px - 10;
    sp.field0c = 0x9e;
    void* h2 = entrySprite(nullptr, head(kYesNoTex[textIdx]), &sp);
    if (h2) { paint4(h2, 0xc4ffu); WI(h2, 0x54, RI(h2, 0x20)); }
    u.slot[2] = h2;
    int x = px - 0x28, y = 0x110;
    for (int k = 0; k < 2; ++k) {
        sp.field08 = x;
        sp.field0c = y;
        void* h = entrySprite(nullptr, head(kYesNoLoopTex[k]), &sp);
        if (h) { paint4(h, 0x769047u); WI(h, 0x54, RI(h, 0x20)); }
        u.slot[3 + k] = h;
        void* hv = entrySprite(nullptr, head(kYesNoLoopTex[k]), &sp);
        if (hv) { paint4(hv, 0xc4ffu); WI(hv, 0x54, RI(hv, 0x20)); WI(hv, 0x08, 0x28); }
        u.slot[10 + k] = hv;
        x -= 10;
        y += 0x26;
    }
}

// The value text of a display row: +0x50 (the texture handle) of the teal and the yellow copy ([21 + r], [39 + r]) = the head of the text for the
// value (setDispPatSprite()::texPt0 for row 0, texPt1 for the others). The size words (+0x20 / +0x24) stay those of the 0x130 texture.
inline void setDispValueTex(Ui& u, int row) {
    const int v = u.dpat[row];
    const int id = row == 0 ? kDispTexPt0[(v >= 0 && v < 3) ? v : 0] : kDispTexPt1[(v >= 0 && v < 2) ? v : 0];
    const uint32_t hd = spRegisterHandle(head(id));
    if (u.slot[21 + row]) WU(u.slot[21 + row], 0x50, hd);
    if (u.slot[39 + row]) WU(u.slot[39 + row], 0x50, hd);
}

// entryPauseMenuDispPat 0x1eaf14: five rows, entryFastSprite (no pivot: x is the left edge). Per row r (y = 0x78 + 0x26 r): the label (texPt[r], x 0x9c - 10 r),
// the colon 0x134 (x 0x158 - 10 r), the value text 0x130 (x 0x16c - 10 r) and the "<< >>" frame pieces 0x135 (x 0x1a8 - 10 r), each teal with a yellow
// twin (depth 0x28).
inline void entryDispPat(Ui& u) {
    cancelSlots(u, 1);
    RegSprite sp = makeSp(0x29, 0, 0);
    for (int r = 0; r < 5; ++r) {
        sp.field0c = 0x26 * r + 0x78;
        auto mk = [&](int x, int tex, int tealSlot, int yellowSlot) {
            sp.field08 = x - 10 * r;
            void* t = entryFastSprite(nullptr, head(tex), &sp);
            if (t) paint4(t, 0x769047u);
            u.slot[tealSlot] = t;
            void* y = entryFastSprite(nullptr, head(tex), &sp);
            if (y) { paint4(y, 0xc4ffu); WI(y, 0x08, 0x28); }
            u.slot[yellowSlot] = y;
        };
        mk(0x9c, kDispTex[r], 1 + r, 8 + r);
        mk(0x158, 0x134, 15 + r, 33 + r);
        mk(0x1a8, 0x135, 27 + r, 45 + r);
        mk(0x16c, 0x130, 21 + r, 39 + r);
        setDispValueTex(u, r);
    }
}

// -- changeDispPattern 0x1ea200 -------------------------------------------------------------------------------
inline void changeDispPattern(Ui& u, int row) {
    if (hooks().changeDispPattern) hooks().changeDispPattern(row, u.dpat);
}

// -- the page functions -------------------------------------------------------------------------------------------
// 0x1ea02c pFuncWinIn: the banner fades in (fadeWFlg 4), then the rows (fadeMFlg 4), then the main page runs.
inline void pFuncWinIn(Ui& u) {
    if (u.winInMde == 0) {
        if (u.fadeWFlg == 4) {
            u.fadeMFlg = 2;
            u.winInMde = 1;
        }
    } else if (u.winInMde == 1) {
        if (u.fadeMFlg == 4) {
            u.pFunc = 2;
            u.winInMde = 0;
        }
    }
}

// 0x1ea3b0 pFuncChange: the rows fade out (fadeMFlg 8), the new page's sprites are built (entryPMenuSp[menuNo], 0x42c378), the cursor goes to
// nextSel (a new page) or selBk (the way back), the rows fade in, then the page's function runs.
inline void pFuncChange(Ui& u) {
    if (u.changeMde == 1) {
        if (u.fadeMFlg == 1) {
            switch (u.menuNo) {   // entryPMenuSp = {Main, YesNo, YesNo, Sound, DispPat, YesNo}
                case 0: entryMain(u); break;
                case 1: case 2: case 5: entryYesNo(u); break;
                case 3: entrySound(u); break;
                case 4: entryDispPat(u); break;
                default: break;
            }
            const int nextSel = u.nextSel;
            u.fadeMFlg = 2;
            if (nextSel == -1) {
                if (u.selBk) {
                    u.selMenu = u.selBk;
                    u.selBk = 0;
                }
            } else {
                u.selMenu = nextSel;
                u.nextSel = -1;
            }
            u.changeMde = 2;
            u.curFrm = 0xf;
            u.curReg = 1;
            u.curMbk = 0;
        }
    } else if (u.changeMde == 2) {
        if (u.fadeMFlg == 4) {
            switch (u.menuNo) {
                case 0: u.pFunc = 2; break;
                case 1: case 2: case 5: u.pFunc = 3; break;
                case 3: u.pFunc = 4; break;
                case 4: u.pFunc = 5; break;
                default: break;
            }
            u.changeMde = 0;
        }
    } else if (u.changeMde == 0) {
        u.fadeMFlg = 8;
        u.changeMde = 1;
    }
}

// 0x1eaa1c pFuncSelect: the main page. getMenuKey: 0x840 (the pause key / cancel) resumes, 0x1000 / 0x4000 move the cursor over the rows the game
// mode allows (modes 1 and 2: rows 0 .. 2, mode 3: no sound row, the autosave option hides the save row), 0x20 chooses.
inline void pFuncSelect(Ui& u) {
    auto* s = nativeGameSession();
    const int key = menuKey();
    const int mode = getGameMode();
    const bool autosave = s && s->save.options.autosave_enabled == 1;
    if (key & 0x840) {
        menuSe(3);
        u.pFunc = 7;
        return;
    }
    if (key & 0x1000) {   // up
        const int prev = u.selMenu;
        if (prev - 1 < 0) {
            u.selMenu = 5;
            if (static_cast<unsigned>(mode - 1) <= 1u) u.selMenu = 2;
            else if (mode == 3 || autosave) u.selMenu = 4;
        } else {
            u.selMenu = prev - 1;
            if (static_cast<unsigned>(mode - 1) <= 1u) {
                if (prev - 1 >= 3 && (prev - 1 <= 4 || prev == 6)) u.selMenu = 2;
            } else if (mode == 3) {
                if (prev == 4) u.selMenu = 2;
                else if (prev == 6) u.selMenu = 4;
            } else if (prev == 6 && autosave) {
                u.selMenu = 4;
            }
        }
        menuSe(0);
        return;
    }
    if (!(key & 0x4000)) {   // neither up nor down
        if (!(key & 0x20)) return;
        switch (u.selMenu) {
            case 0:
                u.pFunc = 7;
                break;
            case 1:
                u.pFunc = 1;
                u.menuNo = 1;
                u.nextSel = 3;
                break;
            case 2:
                u.pFunc = 1;
                u.menuNo = 2;
                u.nextSel = 3;
                break;
            case 3:
                u.menuNo = 3;
                u.pFunc = 1;
                u.nextSel = (s ? s->save.options.voiceAnnounceDisabled : 0) + 2;   // optiondata + 0x20 (data_6e182c)
                break;
            case 4:
                u.pFunc = 1;
                u.menuNo = 4;
                u.nextSel = 0;
                if (s) {   // dpat = optiondata + 0 .. +0x10 (the display pattern words)
                    u.dpat[0] = s->save.options.flag_00;
                    u.dpat[1] = s->save.options.flag_04;
                    u.dpat[2] = s->save.options.flag_08;
                    u.dpat[3] = s->save.options.flag_0c;
                    u.dpat[4] = s->save.options.flag_10;
                }
                break;
            case 5:
                u.pFunc = 1;
                u.menuNo = 5;
                u.nextSel = 2;
                break;
            default:
                break;
        }
        menuSe(2);
        u.selBk = u.selMenu;
        return;
    }
    // down
    const int next = u.selMenu + 1;
    if (next > 5) {
        u.selMenu = 0;
        menuSe(0);
        return;
    }
    u.selMenu = next;
    if (static_cast<unsigned>(mode - 1) <= 1u) {
        if (next >= 3 && (next <= 4 || next == 5)) {
            u.selMenu = 0;
            menuSe(0);
            return;
        }
    } else if (mode == 3) {
        if (next == 3) u.selMenu = 4;
        else if (next == 5) {
            u.selMenu = 0;
            menuSe(0);
            return;
        }
    } else if (next == 5 && autosave) {
        u.selMenu = 0;
        menuSe(0);
        return;
    }
    menuSe(0);
}

// 0x1e9f58 pFuncSelYesNo: the confirmation pages (cursor rows 2 = yes, 3 = no). 0x800 resumes the whole pause, 0x40 goes back, 0x20 chooses: yes on
// the save page opens the save UI (pFunc 6), yes on a leave page ends the pause (pFunc 7, pFuncAllEnd reads menuNo), no goes back to the main page.
inline void pFuncSelYesNo(Ui& u) {
    const int key = menuKey();
    if (key & 0x800) {
        menuSe(3);
        u.menuNo = 0;
        u.pFunc = 7;
        return;
    }
    if (key & 0x1000) {
        u.selMenu -= 1;
        if (static_cast<unsigned>(u.selMenu) <= 1u) u.selMenu = 3;
        menuSe(0);
        return;
    }
    if (key & 0x4000) {
        u.selMenu += 1;
        if (u.selMenu == 4) u.selMenu = 2;
        menuSe(0);
        return;
    }
    if (!(key & 0x20)) {
        if (key & 0x40) {
            menuSe(3);
            u.menuNo = 0;
            u.pFunc = 1;
        }
        return;
    }
    if (u.selMenu != 2) {
        u.menuNo = 0;
        u.pFunc = 1;
    } else {
        if (u.menuNo == 2) {
            u.pFunc = 7;
        } else if (u.menuNo == 5) {
            if (hooks().mcardInit) hooks().mcardInit(1);
            u.pFunc = 6;
        } else if (u.menuNo == 1) {
            u.pFunc = 7;
        }
    }
    menuSe(2);
}

// 0x1e9ec0 pFuncSoundSet: the sound page (cursor rows 2 = in-car announce, 3 = BGM). 0x800 resumes, up / down move, 0x20 or 0x40 stores the choice in
// optiondata + 0x20 (row - 2) and goes back to the main page.
inline void pFuncSoundSet(Ui& u) {
    auto* s = nativeGameSession();
    const int key = menuKey();
    if (key & 0x800) {
        menuSe(3);
        u.menuNo = 0;
        u.pFunc = 7;
        return;
    }
    if (key & 0x1000) {
        menuSe(0);
        u.selMenu -= 1;
        if (static_cast<unsigned>(u.selMenu) <= 1u) u.selMenu = 3;
    } else if (key & 0x4000) {
        menuSe(0);
        u.selMenu += 1;
        if (u.selMenu == 4) u.selMenu = 2;
    } else if (key & 0x60) {
        menuSe(2);
        if (s) s->save.options.voiceAnnounceDisabled = u.selMenu - 2;   // data_6e182c = optiondata + 0x20
        u.menuNo = 0;
        u.pFunc = 1;
    }
}

// The write-back at the end of pFuncSelDispPat: optiondata + 0 .. +0x10 = dpat.
inline void storeDispPattern(Ui& u) {
    auto* s = nativeGameSession();
    if (!s) return;
    s->save.options.flag_00 = u.dpat[0];
    s->save.options.flag_04 = u.dpat[1];
    s->save.options.flag_08 = u.dpat[2];
    s->save.options.flag_0c = u.dpat[3];
    s->save.options.flag_10 = u.dpat[4];
}

// 0x1eb218 pFuncSelDispPat: the display page (five rows). 0x800 resumes (storing), up / down move (wrapping), left / right change the row's value
// (the speed meter 0 .. 2, the others 0 .. 1; the value text swaps and changeDispPattern slides the HUD widget in or out at once), 0x20 / 0x40 store
// and go back to the main page.
inline void pFuncSelDispPat(Ui& u) {
    const int key = menuKey();
    if (key & 0x800) {
        menuSe(2);
        u.menuNo = 0;
        u.pFunc = 7;
    } else {
        if (key & 0x1000) {
            u.selMenu -= 1;
            if (u.selMenu < 0) u.selMenu = 4;
            menuSe(0);
            return;
        }
        if (key & 0x4000) {
            int n = u.selMenu + 1;
            if (n > 4) n = 0;
            u.selMenu = n;
            menuSe(0);
            return;
        }
        if (key & 0x8000) {   // left: value - 1, wrapping to the top value
            const int sm = u.selMenu;
            int v = u.dpat[sm] - 1;
            u.dpat[sm] = v;
            if (v < 0) {
                v = sm == 0 ? 2 : 1;
                u.dpat[sm] = v;
            }
            setDispValueTex(u, sm);
            changeDispPattern(u, u.selMenu);
            menuSe(1);
            return;
        }
        if (key & 0x2000) {   // right: value + 1, wrapping to 0
            const int sm = u.selMenu;
            int v = u.dpat[sm] + 1;
            u.dpat[sm] = v;
            if (v > (sm == 0 ? 2 : 1)) u.dpat[sm] = 0;
            setDispValueTex(u, sm);
            changeDispPattern(u, u.selMenu);
            menuSe(1);
            return;
        }
        if (!(key & 0x20) && !(key & 0x40)) return;
        menuSe(2);
        u.menuNo = 0;
        u.pFunc = 1;
    }
    storeDispPattern(u);
}

// 0x1eae90 pFuncSave: the save page's "yes": the rows fade out (fadeMFlg 8), then the banner (fadeWFlg 8), then the memory-card UI runs
// (mcardFunctionMain) until it reports done, and the main page comes back (selMenu = selBk, the banner fades in again).
inline void pFuncSave(Ui& u) {
    switch (u.saveMde) {
        case 0:
            u.fadeMFlg = 8;
            u.saveMde = 1;
            break;
        case 1:
            if (u.fadeMFlg == 1) {
                u.fadeWFlg = 8;
                u.saveMde = 2;
            }
            break;
        case 2:
            if (u.fadeWFlg == 1) u.saveMde = 3;
            break;
        case 3: {
            const bool done = hooks().mcardMain ? hooks().mcardMain() : true;
            if (done) {
                u.curReg = 1;
                u.selMenu = u.selBk;
                u.menuNo = 0;
                u.selBk = 0;
                u.pFunc = 0;
                u.curMbk = 0;
                u.fadeWFlg = 2;
                u.curFrm = 0xf;
                entryMain(u);
                u.saveMde = 0;
            }
            break;
        }
        default:
            break;
    }
}

// 0x1ea2dc pFuncAllEnd: the end of the pause. The rows fade out, then the banner (and, when the run goes on, the dark box). When the banner is gone:
// menuNo 1 (stop driving) -> endmode 4, menuNo 2 (back to the start station) -> endmode 1, both through the fade-out map mode 8; otherwise the run
// resumes (GameConditionBk &= ~2, mode 2, the map music restarts when the option says BGM instead of the announcements and the start-station
// display ran). Every pause sprite and the box are cancelled.
inline void pFuncAllEnd(Ui& u, GameState& s) {
    const int mde = u.allEndMde;
    if (mde == 1) {
        if (u.fadeMFlg == 1) {
            u.fadeWFlg = 8;
            if (static_cast<unsigned>(u.menuNo - 1) > 1u) u.toneMode = 2;
            u.allEndMde = 2;
        }
    } else if (mde == 2) {
        if (u.fadeWFlg == 1) {
            if (u.menuNo == 1) {
                setEndMapMode(4);
                if (hooks().setMainMapMode) hooks().setMainMapMode(static_cast<int>(MainMapMode::FadeOut));
            } else if (u.menuNo == 2) {
                setEndMapMode(1);   // fadeWFlg is 1 here (the `setEndMapMode(fadeWFlg_1)` of the decompile)
                if (hooks().setMainMapMode) hooks().setMainMapMode(static_cast<int>(MainMapMode::FadeOut));
            } else {
                s.gameConditionBk &= ~GameCond::PAUSE;                        // GameConditionBk &= 0xfffffffd
                if (hooks().setMainMapMode) hooks().setMainMapMode(static_cast<int>(MainMapMode::Run));   // setMainMapMode(mde = 2)
                s.viewChWait = 0;                                             // runMapFunc(-1) (0x1e940c): ch_wait = 0
                if (s.save.options.voiceAnnounceDisabled == 1 && s.startStationDispFlg == 1) MapMusicPlay();   // data_6e182c == 1 && getStartStationDispFlg() == 1
            }
            cancelSlots(u, 0);
            if (u.scrnTPoly) cancelPoly(&u.scrnTPoly);
            if (hooks().freePad) hooks().freePad();
            u.allEndMde = 0;
            u.active = false;
        }
    } else if (mde == 0) {
        u.fadeMFlg = 8;
        u.allEndMde = 1;
    }
}

// -- controlFadeCursor 0x1ea060 ------------------------------------------------------------------------------------
// The yellow copies [8 + r] carry the cursor: the cursor row's alpha follows frm (0 .. 16, a triangle wave of period 32 frames, alpha frm * 8 once
// the rows are in, ((cnt << 7) / 6 * frm) >> 4 while they slide in), the other rows' decays by 16 a frame. The display page's twins ([33 + r],
// [39 + r], [45 + r]) take the same alpha on their first colour word.
inline void controlFadeCursor(Ui& u) {
    const int sel = u.selMenu;
    if (u.curMbk != sel) {
        u.curMbk = sel;
        u.curFrm = 0xf;
        u.curReg = 1;
    }
    const int cntSel = u.fadeMCnt - sel * 3;   // the cursor row's slide-in count (the rows stagger by 3 frames)
    int frm = u.curFrm, reg = u.curReg;
    for (int i = 0; i != 6; ++i) {
        void* r = u.slot[8 + i];
        if (!r) continue;
        const uint32_t alpha0 = RU(r, 0x30) >> 24;
        uint32_t a;
        if (sel == i) {
            frm += reg;
            if (frm == 0x10) reg = -1;
            else if (frm == 0) reg = 1;
            const int cnt = (sel == 0 || cntSel >= 0) ? cntSel : 0;   // (cntSel == fadeMCnt for row 0)
            if (cnt > 5) {
                a = static_cast<uint32_t>(frm * 8);
            } else {
                const int t = ((cnt << 7) / 6) * frm;
                a = static_cast<uint32_t>((t < 0 ? t + 0xf : t) >> 4);
            }
        } else {
            if (alpha0 == 0) continue;
            const int d = static_cast<int>(alpha0) - 0x10;
            a = static_cast<uint32_t>(d < 0 ? 0 : d);
        }
        const uint32_t av = a << 24;
        for (uint32_t off : {0x30u, 0x38u, 0x40u, 0x48u}) WU(r, off, (RU(r, off) & 0xffffffu) | av);
        if (u.slot[15 + i]) {
            for (int k : {33, 39, 45}) {
                void* e = u.slot[k + i];
                if (e) WU(e, 0x30, (RU(e, 0x30) & 0xffffffu) | av);
            }
        }
    }
    u.curFrm = frm;
    u.curReg = reg;
}

// -- initPause 0x1eb43c ---------------------------------------------------------------------------------------------
// GameCondition / GameConditionBk |= 2 (the scene stands still), the state block, the banner (entryFastSprite of tex 0x13a, entryPauseWin()::sp), the main
// page, SePlay(4), stopNoiseSe, PcmStop, stopKanko, viberation(-1, 0, 0) (the haptics: nothing on a PC), the dark box (setScreenTone()::poly: flags 0x1000,
// depth 0x2e, corners (-0x4b, 0) .. (0x2a2, 0x1a4), colour 0 = black with alpha toneFrm * 6) and initGamePadPut.
inline void init() {
    Ui& u = ui();
    auto* s = nativeGameSession();
    if (s) {
        s->gameCondition |= GameCond::PAUSE;
        s->gameConditionBk |= GameCond::PAUSE;
        const int idx = (s->gameStatus1 >= 0 && s->gameStatus1 < 4) ? s->gameStatus1 : 0;
        s->mnkey[idx] = 0;   // the key word of the frame that opened the pause (the pause key) is not the menu's
    }
    if (u.active) {   // a second initPause without the end of the first (an abnormal restart): the old sprites go first
        cancelSlots(u, 0);
        if (u.scrnTPoly) cancelPoly(&u.scrnTPoly);
    }
    u.fadeWFlg = 2;
    u.menuNo = 0;
    u.selMenu = 0;
    u.selBk = 0;
    u.nextSel = 0;
    u.fadeWCnt = 0;
    u.fadeMCnt = 0;
    u.pFunc = 0;
    u.fadeMFlg = 1;
    u.winInMde = u.changeMde = u.allEndMde = u.saveMde = 0;
    for (int& d : u.dpat) d = 0;
    for (void*& sl : u.slot) sl = nullptr;
    const RegSprite win = makeSp(0x2e, 180, 64);   // entryPauseWin()::sp 0x605858
    u.slot[0] = entryFastSprite(nullptr, head(0x13a), &win);
    entryMain(u);
    u.curFrm = 0xf;
    u.curReg = 1;
    u.curMbk = 0;
    if (hooks().sePlay) hooks().sePlay(4);
    stopNoiseSe();
    if (hooks().pcmStop) hooks().pcmStop();
    stopKanko();
    if (u.scrnTPoly) cancelPoly(&u.scrnTPoly);
    uint32_t poly[19] = {};
    poly[0] = 0x1000;          // setScreenTone()::poly 0x6d7ab4 + 0x00
    poly[1] = 0x2e;            // +0x04 depth
    poly[2] = 0xffffffb5u;     // +0x08 x0 = -0x4b
    poly[3] = 0;               // +0x0c y0
    poly[4] = 0;               // +0x10 colour (alpha in the top byte)
    poly[5] = 0x2a2;           // +0x14 x1
    poly[6] = 0;               // +0x18 y1
    poly[8] = 0xffffffb5u;     // +0x20 x2
    poly[9] = 0x1a4;           // +0x24 y2
    poly[11] = 0x2a2;          // +0x2c x3
    poly[12] = 0x1a4;          // +0x30 y3
    u.scrnTPoly = entryFastBox(nullptr, poly);
    u.toneFrm = 0;
    u.toneMode = 1;
    if (hooks().initPad) hooks().initPad();
    u.active = true;
    u.loop = 0;
}

// -- pauseFuncMain 0x1eb544 ---------------------------------------------------------------------------------------
inline int funcMain(GameState& s) {
    Ui& u = ui();
    if (!u.active) return 1;
    ++u.loop;
    switch (u.pFunc) {   // pFuncMain 0x42c448
        case 0: pFuncWinIn(u); break;
        case 1: pFuncChange(u); break;
        case 2: pFuncSelect(u); break;
        case 3: pFuncSelYesNo(u); break;
        case 4: pFuncSoundSet(u); break;
        case 5: pFuncSelDispPat(u); break;
        case 6: pFuncSave(u); break;
        case 7: pFuncAllEnd(u, s); break;
        default: break;
    }
    {   // the menu key word is one frame's: a press that no page function asked for (the fades) is gone, not kept for the next page
        const int idx = (s.gameStatus1 >= 0 && s.gameStatus1 < 4) ? s.gameStatus1 : 0;
        s.mnkey[idx] = 0;
    }
    // the banner's fade: fadeWFlg 2 ramps fadeWCnt up to 12 (then 4), 8 ramps it down to 0 (then 1); the alpha is fadeWCnt * 128 / 12
    int fadeW2;
    if ((u.fadeWFlg & 5) == 0) {
        if (u.fadeWFlg == 2) {
            if (u.fadeWCnt < 0xc) ++u.fadeWCnt;
            if (u.fadeWCnt == 0xc) u.fadeWFlg = 4;
            fadeW2 = 0;
        } else {
            if (u.fadeWCnt > 0) --u.fadeWCnt;
            if (u.fadeWCnt == 0) {
                fadeW2 = 1;
                u.fadeWFlg = 1;
            } else {
                fadeW2 = u.fadeWFlg & 1;
            }
        }
        if (u.slot[0]) hudsp::setAlphaWords(u.slot[0], static_cast<uint32_t>((u.fadeWCnt << 7) / 0xc) << 24);
    } else {
        fadeW2 = u.fadeWFlg & 1;
    }
    // the rows' fade and slide: fadeMFlg 2 ramps fadeMCnt up to 21 (then 4), 8 ramps it down (then 1); row r follows the count with a delay of 3 r
    // frames: alpha (cnt << 7) / 6 while cnt <= 6, x = the base x + 0x28 * (6 - cnt) / 6 sliding in from the left (from the right when leaving)
    if ((u.fadeMFlg & 5) == 0) {
        int cnt;
        int var34;
        if (u.fadeMFlg == 2) {
            if (u.fadeMCnt <= 0x14) ++u.fadeMCnt;
            cnt = u.fadeMCnt;
            if (cnt == 0x15) u.fadeMFlg = 4;
            var34 = 0x28;
        } else {
            if (u.fadeMCnt > 0) --u.fadeMCnt;
            cnt = u.fadeMCnt;
            if (cnt == 0) u.fadeMFlg = 1;
            var34 = -0x28;
        }
        int cnt3 = cnt;
        for (int i = 0; i != 6; ++i) {
            void* r0 = u.slot[1 + i];
            if (r0) {
                int c4;
                if (i == 0) {
                    if (cnt < 0) break;
                    c4 = cnt;
                } else {
                    c4 = cnt3 < 0 ? 0 : cnt3;
                }
                if (c4 <= 6) {
                    const uint32_t alpha = static_cast<uint32_t>((c4 << 7) / 6) << 24;
                    const int off = var34 * (6 - c4) / 6;
                    hudsp::setAlphaWords(r0, alpha);
                    const int x = RI(r0, 0x6c) + off;
                    WI(r0, 0x18, x);
                    if (void* v = u.slot[8 + i]) WI(v, 0x18, x);
                    void* e0 = u.slot[15 + i];
                    if (e0) {
                        void* e1 = u.slot[21 + i];
                        void* e2 = u.slot[27 + i];
                        void* g0 = u.slot[33 + i];
                        void* g1 = u.slot[39 + i];
                        void* g2 = u.slot[45 + i];
                        // (the original does not test these: a pool that could not give a sprite is not a case it handles)
                        auto alphaSlide = [&](void* t, void* y) {
                            if (!t) return;
                            WU(t, 0x30, (RU(t, 0x30) & 0xffffffu) | alpha);
                            const int xs = off + RI(t, 0x6c);
                            WI(t, 0x18, xs);
                            if (y) WI(y, 0x18, xs);
                        };
                        alphaSlide(e0, g0);
                        alphaSlide(e1, g1);
                        alphaSlide(e2, g2);
                    }
                }
            }
            cnt3 -= 3;
        }
    }
    if (fadeW2 == 0) controlFadeCursor(u);
    if (hooks().procPad) hooks().procPad();   // procGamePadPut 0x1ca924
    // the dark box: toneMode 1 / 2 (not 0, not 3) steps toneFrm (+1 up to 16 where the mode becomes 3, -1 down to 0 where it becomes 0); the
    // alpha is toneFrm * 6 (0x6000000 per step, 0x60 held = 3/4 black)
    if (u.toneMode != 0 && u.toneMode != 3 && u.scrnTPoly) {
        if (u.toneMode == 1) {
            ++u.toneFrm;
            if (u.toneFrm == 0x10) u.toneMode = 3;
        } else {
            --u.toneFrm;
            if (u.toneFrm == 0) u.toneMode = 0;
        }
        WU(u.scrnTPoly, 0x1c, (RU(u.scrnTPoly, 0x1c) & 0xffffffu) | (static_cast<uint32_t>(u.toneFrm) * 0x6000000u));
    }
    if (dbgOn()) {
        std::fprintf(stderr,
                     "[pause] swap=%d loop=%d pFunc=%d menuNo=%d sel=%d selBk=%d nextSel=%d fadeW=%d/%d fadeM=%d/%d tone=%d/%d cur=%d/%d/%d\n",
                     dbgSwap(), u.loop, u.pFunc, u.menuNo, u.selMenu, u.selBk, u.nextSel, u.fadeWFlg, u.fadeWCnt, u.fadeMFlg, u.fadeMCnt, u.toneMode,
                     u.toneFrm, u.curMbk, u.curFrm, u.curReg);
    }
    return 1;
}

// Abnormal end (the run is left by another route while the menu is up): drop the sprites and the box.
inline void teardown() {
    Ui& u = ui();
    cancelSlots(u, 0);
    if (u.scrnTPoly) cancelPoly(&u.scrnTPoly);
    u.active = false;
}

}  // namespace pausemenu
}  // namespace dgf
