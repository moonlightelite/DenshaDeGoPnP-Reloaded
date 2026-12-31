// pause_menu_test.cpp - the in-game pause menu (graphics/pause_menu.h: initPause 0x1eb43c, pauseFuncMain 0x1eb544, the page functions pFuncWinIn /
// pFuncChange / pFuncSelect / pFuncSelYesNo / pFuncSoundSet / pFuncSelDispPat / pFuncSave / pFuncAllEnd, controlFadeCursor 0x1ea060, the page builders
// entryPauseMenuMain / Sound / YesNo / DispPat) against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree, the raw
// disassembly decides where they differ) and the draws of the original on the RPi5 (mb3 trace: the pause_00 frame's banner, rows, highlight and tone box).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/pause_menu.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

// A mode-0 TXM package: getTxmDatHead(pkg, i) == pkg + 4 + i*0x14; the width / height are the shorts at +2 / +4 of a head.
struct TxmPkg {
    int mode;
    char heads[0x140 * 0x14];
    void setSize(int i, short w, short h) {
        *reinterpret_cast<short*>(heads + i * 0x14 + 2) = w;
        *reinterpret_cast<short*>(heads + i * 0x14 + 4) = h;
    }
};
static TxmPkg pkg;

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static std::vector<int> seCodes;
static std::vector<int> modeReq;
static std::vector<std::pair<int, std::vector<int>>> dispCalls;
static int pcmStopCalls = 0, mcardInits = 0, mcardMains = 0, procPads = 0, freePads = 0, initPads = 0;
static bool mcardDone = true;

static void bindHooks() {
    pausemenu::hooks().sePlay = [](int c) { seCodes.push_back(c); };
    pausemenu::hooks().setMainMapMode = [](int m) { modeReq.push_back(m); };
    pausemenu::hooks().pcmStop = [] { ++pcmStopCalls; };
    pausemenu::hooks().initPad = [] { ++initPads; };
    pausemenu::hooks().procPad = [] { ++procPads; };
    pausemenu::hooks().freePad = [] { ++freePads; };
    pausemenu::hooks().changeDispPattern = [](int row, const int* d) { dispCalls.push_back({row, std::vector<int>(d, d + 5)}); };
    pausemenu::hooks().mcardInit = [](int) { ++mcardInits; };
    pausemenu::hooks().mcardMain = [] { ++mcardMains; return mcardDone; };
}

static int countSe(int code) {
    int n = 0;
    for (int c : seCodes) n += (c == code);
    return n;
}

static int frameNo = 0;
static void step() {
    ++frameNo;
    pausemenu::funcMain(gs);
}
// One frame with a menu key word (the host's edge word): the page function reads it.
static void key(int bits) {
    gs.mnkey[0] = bits;
    step();
}
static void runFrames(int n) { for (int i = 0; i < n; ++i) step(); }
// Run until the main page takes keys (pFunc 2).
static void settle() {
    int guard = 0;
    while (pausemenu::ui().pFunc != 2 && ++guard < 200) step();
}

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(8);
    initSprPool(0x100);
    CHECK(gs.polyBuff && gs.spBuff, "pools allocated");
    pkg.mode = 0;
    for (int i = 0x11c; i <= 0x13a; ++i) pkg.setSize(i, 160, 30);
    pkg.setSize(0x13a, 240, 36);   // the banner (the trace's 240x36 draw)
    gs.gameSpMan = &pkg;
    gs.gameStatus1 = 0;
    gs.gameMode = GameMode::Driver;
    gs.mainMapMode = MainMapMode::Pause;
    bindHooks();
    pausemenu::Ui& u = pausemenu::ui();

    // ── 1. initPause: the banner, the six rows, the tone box ──
    gs.gameCondition = GameCond::RUNNING;
    gs.gameConditionBk = GameCond::RUNNING;
    gs.mnkey[0] = 0x20 | 0x800;   // the key word of the frame that opened the pause
    pausemenu::init();
    CHECK(u.active, "active");
    CHECK((gs.gameCondition & GameCond::PAUSE) && (gs.gameConditionBk & GameCond::PAUSE), "GameCondition and Bk |= 2");
    CHECK(gs.mnkey[0] == 0, "the opening key word is dropped");
    CHECK(countSe(4) == 1 && pcmStopCalls == 1 && initPads == 1, "SePlay(4), PcmStop, initGamePadPut");
    CHECK(u.fadeWFlg == 2 && u.fadeMFlg == 1 && u.pFunc == 0 && u.menuNo == 0 && u.selMenu == 0 && u.nextSel == 0 && u.toneMode == 1 && u.toneFrm == 0,
          "state block");
    CHECK(u.slot[0] != nullptr, "banner sprite");
    CHECK(rdI(u.slot[0], 0x08) == 0x2e && rdI(u.slot[0], 0x18) == 180 && rdI(u.slot[0], 0x1c) == 64 && (rdU(u.slot[0], 0x30) >> 24) == 0,
          "banner: depth 0x2e at (180, 64), alpha 0");
    CHECK(rdI(u.slot[0], 0x20) == 240 && rdI(u.slot[0], 0x24) == 36 && rdI(u.slot[0], 0x54) == 0, "banner: 240x36, no pivot (entryFastSprite)");
    for (int i = 0; i < 6; ++i) {
        void* l = u.slot[1 + i];
        void* y = u.slot[8 + i];
        CHECK(l && y, "row sprites");
        CHECK(rdI(l, 0x18) == 0x196 - 10 * i && rdI(l, 0x1c) == 0x78 + 0x26 * i, "row position (406 - 10 r, 120 + 38 r)");
        CHECK(rdI(l, 0x54) == 160 && rdI(y, 0x54) == 160, "pivot x = the width (right aligned)");
        CHECK((rdU(l, 0x30) & 0xffffffu) == 0x769047u && (rdU(y, 0x30) & 0xffffffu) == 0xc4ffu, "teal 0x769047 / yellow 0xc4ff");
        CHECK(rdI(l, 0x08) == 0x29 && rdI(y, 0x08) == 0x28, "depth 0x29 / the yellow copy 0x28");
    }
    CHECK(u.scrnTPoly != nullptr, "tone box");
    CHECK((rdU(u.scrnTPoly, 0x0c) & 0x1000u) != 0 && rdI(u.scrnTPoly, 0x08) == 0x2e, "tone box: flat colour, depth 0x2e");
    CHECK(rdI(u.scrnTPoly, 0x14) == -0x4b && rdI(u.scrnTPoly, 0x38) == 0x2a2 && rdI(u.scrnTPoly, 0x3c) == 0x1a4, "tone box corners (-0x4b, 0) .. (0x2a2, 0x1a4)");

    // ── 2. the timeline: the banner 12 frames, the rows 21 frames from frame 13, the main page from frame 35; the tone 16 frames ──
    frameNo = 0;
    runFrames(11);
    CHECK(u.fadeWFlg == 2 && u.fadeWCnt == 11 && (rdU(u.slot[0], 0x30) >> 24) == static_cast<uint32_t>((11 << 7) / 12), "banner alpha ramps cnt * 128 / 12");
    step();   // frame 12
    CHECK(u.fadeWFlg == 4 && u.fadeWCnt == 12 && (rdU(u.slot[0], 0x30) >> 24) == 0x80, "banner fully in after 12 frames");
    CHECK(u.toneMode == 1 && u.toneFrm == 12 && (rdU(u.scrnTPoly, 0x1c) >> 24) == 12u * 6u, "tone: toneFrm * 6");
    step();   // 13: pFuncWinIn starts the rows
    CHECK(u.fadeMFlg == 2 && u.fadeMCnt == 1, "frame 13: the rows start sliding in");
    runFrames(3);   // 16
    CHECK(u.toneMode == 3 && u.toneFrm == 16 && (rdU(u.scrnTPoly, 0x1c) >> 24) == 0x60u, "tone held at 0x60 after 16 frames");
    runFrames(20);   // 36 > 34
    CHECK(u.toneMode == 3 && u.toneFrm == 16 && (rdU(u.scrnTPoly, 0x1c) >> 24) == 0x60u, "tone stays at 0x60 (mode 3 is skipped, not decayed)");
    CHECK(u.pFunc == 2 && u.fadeMFlg == 4 && u.fadeMCnt == 21, "main page live after the rows are in");
    for (int i = 0; i < 6; ++i) {
        CHECK((rdU(u.slot[1 + i], 0x30) >> 24) == 0x80 && rdI(u.slot[1 + i], 0x18) == 0x196 - 10 * i, "rows fully in at their base x");
    }
    CHECK(procPads == 36, "procGamePadPut once per frame");

    // ── 3. the cursor highlight: row 0, a triangle wave of frm (alpha frm * 8), the other rows stay 0 ──
    {
        uint32_t a = rdU(u.slot[8], 0x30) >> 24;
        CHECK(a == static_cast<uint32_t>(u.curFrm * 8), "highlight alpha = frm * 8 on the cursor row");
        CHECK((rdU(u.slot[9], 0x30) >> 24) == 0, "other rows: no highlight");
        int lo = 1000, hi = -1;
        for (int i = 0; i < 40; ++i) {
            step();
            lo = std::min(lo, u.curFrm);
            hi = std::max(hi, u.curFrm);
        }
        CHECK(lo == 0 && hi == 16, "frm sweeps 0 .. 16");
    }

    // ── 4. the cursor over the rows (driver mode: all six rows, the save row hidden by the autosave option) ──
    key(0x4000);
    CHECK(u.selMenu == 1 && seCodes.back() == 2, "down: row 1, menuSe(0) = SePlay(2)");
    runFrames(2);
    CHECK((rdU(u.slot[9], 0x30) >> 24) > 0, "the highlight moves to row 1");
    for (int i = 0; i < 4; ++i) key(0x4000);
    CHECK(u.selMenu == 5, "down to the save row");
    key(0x4000);
    CHECK(u.selMenu == 0, "down from row 5 wraps to row 0");
    key(0x1000);
    CHECK(u.selMenu == 5, "up from row 0 wraps to row 5");
    gs.save.options.autosave_enabled = 1;
    key(0x1000);
    CHECK(u.selMenu == 4, "up");
    key(0x4000);
    CHECK(u.selMenu == 0, "the autosave option hides the save row (down from row 4 wraps)");
    key(0x1000);
    CHECK(u.selMenu == 4, "... and up from row 0 lands on row 4");
    gs.save.options.autosave_enabled = 0;
    gs.gameMode = GameMode::Conductor2;
    u.selMenu = 2;
    key(0x4000);
    CHECK(u.selMenu == 4, "mode 3: the sound row is skipped (down from row 2 -> 4)");
    key(0x1000);
    CHECK(u.selMenu == 2, "mode 3: up from row 4 -> 2");
    gs.gameMode = GameMode::Conductor;
    u.selMenu = 2;
    key(0x4000);
    CHECK(u.selMenu == 0, "mode 2: rows 3 .. 5 are not selectable (down from row 2 wraps)");
    key(0x1000);
    CHECK(u.selMenu == 2, "mode 2: up from row 0 -> row 2");
    gs.gameMode = GameMode::Driver;
    u.selMenu = 0;

    // ── 5. the page machine: row 1 -> the "stop driving" yes / no page ──
    u.selMenu = 1;
    key(0x20);
    CHECK(u.pFunc == 1 && u.menuNo == 1 && u.nextSel == 3 && u.selBk == 1 && seCodes.back() == 3, "row 1 + 0x20: pFunc 1, menuNo 1, nextSel 3, selBk 1, menuSe(2) = SePlay(3)");
    int guard = 0;
    while (u.pFunc != 3 && ++guard < 200) step();
    CHECK(u.pFunc == 3 && u.selMenu == 3 && u.nextSel == -1, "the yes / no page: cursor on no (3)");
    CHECK(u.slot[1] && u.slot[2] && u.slot[3] && u.slot[4] && u.slot[10] && u.slot[11] && !u.slot[5] && !u.slot[8], "yes / no page sprites: plate, text, two choices with their copies");
    CHECK(rdI(u.slot[1], 0x18) == 0x1c3 && rdI(u.slot[1], 0x1c) == 0x78, "plate at (0x1c3, 0x78) for menuNo 1");
    CHECK(rdI(u.slot[2], 0x18) == 0x1c3 - 10 && rdI(u.slot[2], 0x1c) == 0x9e, "text at (x - 10, 0x9e)");
    CHECK(rdI(u.slot[3], 0x18) == 0x1c3 - 0x28 && rdI(u.slot[3], 0x1c) == 0x110 && rdI(u.slot[4], 0x18) == 0x1c3 - 0x28 - 10 && rdI(u.slot[4], 0x1c) == 0x110 + 0x26,
          "yes / no at (x - 0x28 - 10 k, 0x110 + 0x26 k)");
    CHECK((rdU(u.slot[1], 0x30) & 0xffffffu) == 0xc4ffu && (rdU(u.slot[3], 0x30) & 0xffffffu) == 0x769047u, "the question is yellow, the choices teal");
    // up / down: rows 2 and 3 only
    key(0x1000);
    CHECK(u.selMenu == 2, "up: yes");
    key(0x1000);
    CHECK(u.selMenu == 3, "up from yes wraps to no");
    key(0x4000);
    CHECK(u.selMenu == 2, "down from no wraps to yes");
    key(0x4000);
    CHECK(u.selMenu == 3, "down: no");
    // no -> back to the main page, the cursor on the row it came from
    key(0x20);
    CHECK(u.pFunc == 1 && u.menuNo == 0, "no: back (menuNo 0, pFunc 1)");
    guard = 0;
    while (u.pFunc != 2 && ++guard < 200) step();
    CHECK(u.pFunc == 2 && u.selMenu == 1 && u.selBk == 0, "main page again with the cursor on row 1 (selBk)");
    // Escape on the yes / no page also goes back
    key(0x20);
    guard = 0;
    while (u.pFunc != 3 && ++guard < 200) step();
    key(0x40);
    CHECK(u.pFunc == 1 && u.menuNo == 0 && seCodes.back() == 7, "0x40 on yes / no: back, menuSe(3) = SePlay(7)");
    guard = 0;
    while (u.pFunc != 2 && ++guard < 200) step();

    // ── 6. the sound page: the cursor starts on the stored choice, 0x20 / 0x40 store it in optiondata + 0x20 ──
    u.selMenu = 3;
    key(0x20);
    CHECK(u.menuNo == 3 && u.nextSel == 2, "sound page opens on the announcements (optiondata + 0x20 = 0)");
    guard = 0;
    while (u.pFunc != 4 && ++guard < 200) step();
    CHECK(u.pFunc == 4 && u.selMenu == 2, "sound page live, cursor on row 2");
    CHECK(u.slot[1] && u.slot[2] && u.slot[3] && u.slot[4] && u.slot[10] && u.slot[11], "sound page sprites");
    CHECK(rdI(u.slot[1], 0x18) == 0x1a8 && rdI(u.slot[1], 0x1c) == 0x78 && rdI(u.slot[2], 0x18) == 0x19e && rdI(u.slot[2], 0x1c) == 0x9e, "plate (0x1a8, 0x78), text (0x19e, 0x9e)");
    CHECK(rdI(u.slot[3], 0x18) == 0x180 && rdI(u.slot[3], 0x1c) == 0x110 && rdI(u.slot[4], 0x18) == 0x176 && rdI(u.slot[4], 0x1c) == 0x136, "choices (0x180 - 10 k, 0x110 + 0x26 k)");
    key(0x4000);
    CHECK(u.selMenu == 3, "down: BGM");
    key(0x4000);
    CHECK(u.selMenu == 2, "down wraps to the announcements");
    key(0x4000);
    key(0x20);
    CHECK(gs.save.options.voiceAnnounceDisabled == 1 && u.pFunc == 1 && u.menuNo == 0, "0x20 on BGM: optiondata + 0x20 = 1, back");
    guard = 0;
    while (u.pFunc != 2 && ++guard < 200) step();
    CHECK(u.selMenu == 3, "main page, cursor on the sound row");
    key(0x20);
    guard = 0;
    while (u.pFunc != 4 && ++guard < 200) step();
    CHECK(u.selMenu == 3, "the sound page opens on BGM now");
    key(0x1000);
    key(0x40);   // the cancel key stores the choice too
    CHECK(gs.save.options.voiceAnnounceDisabled == 0 && u.pFunc == 1, "0x40 stores the highlighted choice (announcements)");
    guard = 0;
    while (u.pFunc != 2 && ++guard < 200) step();

    // ── 7. the display page: left / right change the value, the HUD widget follows at once, 0x20 stores in optiondata + 0 .. 0x10 ──
    gs.save.options.flag_00 = 1;
    gs.save.options.flag_04 = 1;
    gs.save.options.flag_08 = 0;
    gs.save.options.flag_0c = 1;
    gs.save.options.flag_10 = 1;
    u.selMenu = 4;
    key(0x20);
    guard = 0;
    while (u.pFunc != 5 && ++guard < 300) step();
    CHECK(u.pFunc == 5 && u.menuNo == 4 && u.selMenu == 0 && u.dpat[0] == 1 && u.dpat[2] == 0, "display page live, dpat = optiondata");
    for (int r = 0; r < 5; ++r) {
        CHECK(u.slot[1 + r] && u.slot[8 + r] && u.slot[15 + r] && u.slot[33 + r] && u.slot[21 + r] && u.slot[39 + r] && u.slot[27 + r] && u.slot[45 + r], "display row sprites");
        CHECK(rdI(u.slot[1 + r], 0x1c) == 0x78 + 0x26 * r && rdI(u.slot[1 + r], 0x18) == 0x9c - 10 * r, "label (0x9c - 10 r, 0x78 + 0x26 r)");
        CHECK(rdI(u.slot[15 + r], 0x18) == 0x158 - 10 * r && rdI(u.slot[21 + r], 0x18) == 0x16c - 10 * r && rdI(u.slot[27 + r], 0x18) == 0x1a8 - 10 * r, "colon / value / frame x");
        CHECK(rdI(u.slot[1 + r], 0x54) == 0, "no pivot (entryFastSprite)");
    }
    CHECK(rdU(u.slot[21], 0x50) == spRegisterHandle(hudsp::headMem(0x132)) && rdU(u.slot[39], 0x50) == spRegisterHandle(hudsp::headMem(0x132)),
          "row 0 value text: texPt0[1] (0x132)");
    CHECK(rdU(u.slot[22], 0x50) == spRegisterHandle(hudsp::headMem(0x130)), "row 1 value text: texPt1[1] (0x130)");
    CHECK(rdU(u.slot[23], 0x50) == spRegisterHandle(hudsp::headMem(0x131)), "row 2 value text: texPt1[0] (0x131)");
    dispCalls.clear();
    key(0x2000);   // right on the speed meter: 1 -> 2
    CHECK(u.dpat[0] == 2 && dispCalls.size() == 1 && dispCalls[0].first == 0 && dispCalls[0].second[0] == 2 && seCodes.back() == 0x13, "right: speed meter 2, changeDispPattern(0), menuSe(1)");
    CHECK(rdU(u.slot[21], 0x50) == spRegisterHandle(hudsp::headMem(0x133)), "value text 0x133");
    key(0x2000);   // 2 -> 3 -> wraps to 0
    CHECK(u.dpat[0] == 0, "right from 2 wraps to 0");
    key(0x8000);   // left from 0 wraps to 2
    CHECK(u.dpat[0] == 2, "left from 0 wraps to 2");
    key(0x4000);
    CHECK(u.selMenu == 1, "down: row 1");
    key(0x8000);   // 1 -> 0
    CHECK(u.dpat[1] == 0 && dispCalls.back().first == 1 && dispCalls.back().second[1] == 0, "left on a switch: 0, changeDispPattern(1)");
    key(0x8000);   // 0 -> wraps to 1
    CHECK(u.dpat[1] == 1, "left from 0 wraps to 1");
    key(0x2000);   // 1 -> wraps to 0
    CHECK(u.dpat[1] == 0, "right from 1 wraps to 0");
    key(0x4000);   // row 2
    key(0x2000);   // 0 -> 1
    CHECK(u.dpat[2] == 1 && dispCalls.back().first == 2, "G sensor on");
    key(0x1000);
    key(0x1000);
    key(0x1000);   // up from row 0 wraps to 4
    CHECK(u.selMenu == 4, "up wraps from row 0 to row 4 (five rows)");
    key(0x20);
    CHECK(u.pFunc == 1 && u.menuNo == 0, "0x20: back to the main page");
    CHECK(gs.save.options.flag_00 == 2 && gs.save.options.flag_04 == 0 && gs.save.options.flag_08 == 1 && gs.save.options.flag_0c == 1 && gs.save.options.flag_10 == 1,
          "optiondata + 0 .. 0x10 = dpat");
    guard = 0;
    while (u.pFunc != 2 && ++guard < 300) step();
    CHECK(u.selMenu == 4, "main page, cursor on the display row");

    // ── 8. the save page: yes -> mcardFunctionInit(1), the rows and the banner fade out, mcardFunctionMain, the main page comes back ──
    u.selMenu = 5;
    key(0x20);
    CHECK(u.menuNo == 5 && u.nextSel == 2, "save: menuNo 5, nextSel 2 (yes)");
    guard = 0;
    while (u.pFunc != 3 && ++guard < 300) step();
    CHECK(u.selMenu == 2, "the save question opens on yes");
    mcardDone = false;
    key(0x20);
    CHECK(mcardInits == 1 && u.pFunc == 6, "yes: mcardFunctionInit(1), pFunc 6");
    guard = 0;
    while (mcardMains == 0 && ++guard < 300) step();
    CHECK(u.fadeMFlg == 1 && u.fadeWFlg == 1 && u.saveMde == 3, "rows and banner are gone when the save UI runs");
    runFrames(5);
    CHECK(mcardMains >= 5 && u.pFunc == 6, "the save UI runs until it reports done");
    mcardDone = true;
    step();
    CHECK(u.pFunc == 0 && u.menuNo == 0 && u.fadeWFlg == 2 && u.saveMde == 0 && u.selMenu == 5 && u.selBk == 0, "done: the main page is rebuilt, the banner fades in again");
    settle();
    CHECK(u.pFunc == 2 && u.selMenu == 5, "main page live again on the save row");

    // ── 9. leaving through "stop driving": yes -> endmode 4 and the fade-out map mode 8, the box stays until the sprites go ──
    u.selMenu = 1;
    key(0x20);
    guard = 0;
    while (u.pFunc != 3 && ++guard < 300) step();
    key(0x4000);   // down -> wraps to yes
    CHECK(u.selMenu == 2, "yes");
    modeReq.clear();
    key(0x20);
    CHECK(u.pFunc == 7 && u.menuNo == 1, "yes on menuNo 1: pFuncAllEnd");
    guard = 0;
    while (u.active && ++guard < 300) step();
    CHECK(!u.active && gs.endmode == 4, "endmode 4");
    CHECK(modeReq.size() == 1 && modeReq[0] == 8, "setMainMapMode(8)");
    CHECK((gs.gameConditionBk & GameCond::PAUSE) != 0, "the pause bit stays through the fade-out (the scene stands still)");
    for (int i = 0; i < pausemenu::kSlots; ++i) CHECK(u.slot[i] == nullptr, "every slot cancelled");
    CHECK(u.scrnTPoly == nullptr && freePads == 1, "tone box cancelled, freeGamePadPut");

    // ── 10. back to the start station: endmode 1 ──
    gs.mnkey[0] = 0;
    gs.endmode = 0;
    modeReq.clear();
    pausemenu::init();
    settle();
    u.selMenu = 2;
    key(0x20);
    guard = 0;
    while (u.pFunc != 3 && ++guard < 300) step();
    key(0x4000);
    key(0x20);
    guard = 0;
    while (u.active && ++guard < 300) step();
    CHECK(gs.endmode == 1 && modeReq.size() == 1 && modeReq[0] == 8, "menuNo 2 yes: endmode 1, mode 8");

    // ── 11. resume (row 0 with 0x20, the pause key 0x800, cancel 0x40): the box fades, the pause bit clears, mode 2 ──
    for (int how = 0; how < 3; ++how) {
        gs.mnkey[0] = 0;
        gs.endmode = 0;
        modeReq.clear();
        seCodes.clear();
        gs.viewChWait = 7;
        gs.startStationDispFlg = 0;
        gs.save.options.voiceAnnounceDisabled = 0;
        pausemenu::init();
        settle();
        key(how == 0 ? 0x20 : how == 1 ? (0x20 | 0x800) : 0x40);
        CHECK(u.pFunc == 7 && seCodes.back() == (how == 0 ? 3 : 7), "resume: pFunc 7");
        int frames = 0;
        while (u.active && ++frames < 300) step();
        CHECK(!u.active, "resume ends");
        CHECK(modeReq.size() == 1 && modeReq[0] == 2, "setMainMapMode(2)");
        CHECK((gs.gameConditionBk & GameCond::PAUSE) == 0, "GameConditionBk &= ~2");
        CHECK(gs.endmode == 0, "no end mode");
        CHECK(gs.viewChWait == 0, "runMapFunc(-1): ch_wait = 0");
        for (int i = 0; i < pausemenu::kSlots; ++i) CHECK(u.slot[i] == nullptr, "slots cancelled");
    }

    // ── 12. the Return key word resumes from every page (0x800 / 0x840), q does not ──
    gs.mnkey[0] = 0;
    pausemenu::init();
    settle();
    u.selMenu = 3;
    key(0x20);
    guard = 0;
    while (u.pFunc != 4 && ++guard < 300) step();
    key(0x20 | 0x800);
    CHECK(u.pFunc == 7 && u.menuNo == 0, "sound page: 0x800 = resume the whole pause");
    guard = 0;
    while (u.active && ++guard < 300) step();

    // ── 13. a key pressed in the fade-in frames is not kept for the page ──
    gs.mnkey[0] = 0;
    pausemenu::init();
    gs.mnkey[0] = 0x4000;
    step();
    CHECK(gs.mnkey[0] == 0, "the unread key word is dropped");
    settle();
    CHECK(u.selMenu == 0, "the early down press did not move the cursor");
    pausemenu::teardown();
    CHECK(!u.active && u.scrnTPoly == nullptr && u.slot[0] == nullptr, "teardown");

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("pause_menu_test: all checks passed\n");
    return 0;
}
