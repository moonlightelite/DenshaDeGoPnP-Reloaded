// item_choice_test.cpp - the Enjoy mode item screens (graphics/item_choice.h: item_choice 0x1f0524, item_choice2 0x1f02f8, the square menu
// mn_inSquareMenu 0x1fdb84 with __squaremenuin 0x1fd348 / __show 0x1fd780 / __squaremenuout 0x1fd53c / __free 0x1fd734, procChoiceMenu 0x1a9d4c)
// against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/item_choice.h"
using namespace dgf;
namespace ic = dgf::itemchoice;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head fjHeads[0x200], comHeads[0x200];

static std::vector<int> se, setItems, explains, pads;
static int replays = 0, dencon = 0;

static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static int rdI(const void* rec, int off) { return static_cast<int>(rdU(rec, off)); }

static void bind() {
    auto& h = ic::hooks();
    h.fjHead = [](int id) -> void* { return id >= 0 && id < 0x200 ? &fjHeads[id] : nullptr; };
    h.comHead = [](int id) -> void* { return id >= 0 && id < 0x200 ? &comHeads[id] : nullptr; };
    h.menuSe = [](int n) { se.push_back(n); };
    h.initMenuPadPut = [] { pads.push_back(-1); };
    h.entryMenuPadPut = [](int n) { pads.push_back(n); };
    h.entryExplainMsg = [](int n) { explains.push_back(n); };
    h.cancelExplainMsg = [] { explains.push_back(-1); };
    h.getIsDencon = [] { return dencon; };
    h.setItem = [](int slot, int item) { setItems.push_back(slot * 100 + item); };
    h.clearReplay = [] { ++replays; };
}

// one menu task frame: the SubProc handler first (menu_subProc(0, 0)), then procChoiceMenu (MenuTask 0x1ef81c order)
static void tick(int key = 0, bool cancel = false) {
    ic::env().menuKey = key;
    ic::env().cancelKey = cancel;
    ic::stepSubProc();
    ic::procChoiceMenu();
}
static void freshState() {
    ic::state() = ic::State{};
    se.clear(); setItems.clear(); explains.clear(); pads.clear();
    replays = 0;
}

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x400);
    initSprAttach(0x40, 0x40);
    initSprMove(0x80);
    initSprShade(0x40);
    CHECK(gs.spBuff && gs.sprattachPool, "pools allocated");
    for (int i = 0; i < 0x200; ++i) { fjHeads[i] = Head{0, 40, 16, 0, 0, 0}; comHeads[i] = Head{0, 20, 20, 0, 0, 0}; }
    bind();

    // ── 1. SubProc 11 entry: item_choice(1) = mn_inSquareMenu(0, 0, 0) + the pad prompt / ticker once ──
    freshState();
    ic::env().menuSel = 1;
    ic::enter();
    ic::State& s = ic::state();
    CHECK(s.subProc == 0xb, "SubProc 11");
    CHECK(s.cm == &s.pool[0] && s.pool[0].state == 2, "the first free pool entry, opening (state 2)");
    CHECK(s.pool[0].count == 5 && s.pool[0].cols == 5 && s.pool[0].cur == 0 && s.pool[0].jump == -1 && s.pool[0].keyIndex == 0,
          "5 items, 5 columns, cursor 0, jump -1 (squmenudata row 0 words 7 / 8 / 9 / 10)");
    CHECK(explains.size() == 1 && explains[0] == 6, "entryExplainMsg(6)");
    CHECK(pads.size() == 2 && pads[0] == -1 && pads[1] == 1, "initMenuPadPut + entryMenuPadPut(1)");
    ic::SquRow& R = s.row[0];
    CHECK(R.menu == &s.pool[0] && R.cur == 0 && R.jump == -1 && R.data == ic::kSqumenudata[0], "the squmenu row");
    CHECK(R.attach && static_cast<gfx::SprAttachGroup*>(R.attach)->base_x == 200 && static_cast<gfx::SprAttachGroup*>(R.attach)->base_y == 86 &&
              static_cast<gfx::SprAttachGroup*>(R.attach)->count == 0x13,
          "the attach group: base (200, 86), 0x13 slots");
    CHECK(R.spr0 && R.spr1 && R.conf, "header sprites and the cursor plate exist");
    int nopt = 0;
    for (void* o : R.opt) nopt += o ? 1 : 0;
    CHECK(nopt == 6 && R.opt[0] && R.opt[5] && !R.opt[6], "6 valid descriptors (the title text and the five items), the other 10 skipped");
    auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(R.attach)->sub_ptr);
    CHECK(subs[0].obj == R.spr0 && subs[0].dx == 20 && subs[0].dy == 8, "header 0 attached at half its size");
    CHECK(subs[1].obj == R.spr1 && subs[1].dx == 20 && subs[1].dy == 8, "header 1 attached at half its size");
    CHECK(subs[2].dx == 30 && subs[2].dy == 2 && subs[3].dx == 20 && subs[3].dy == 62 && subs[7].dx == 20 && subs[7].dy == 222,
          "descriptors: the title (30, 2), the items (20, 62 + 40 k)");
    CHECK(subs[0x12].obj == R.conf && subs[0x12].dx == 43 && subs[0x12].dy == 79, "the plate at (43, 79) for cursor 0");
    CHECK((rdU(R.spr0, 0x30) & 0xffffff) == 0x70715c && (rdU(R.spr0, 0x48) & 0xffffff) == 0x181c0c && (rdU(R.spr0, 0x38) & 0xffffff) == 0x4e4e38,
          "header 0 colours");
    CHECK((rdU(R.opt[1], 0x30) & 0xffffff) == 0x141414 && (rdU(R.conf, 0x30) & 0xffffff) == 0x146478, "option and plate colours");
    ic::item_choice(1);                      // the second call (item_choice2 -> item_choice(1)): the prompt is not repeated
    CHECK(explains.size() == 1, "item_init_flg: the ticker and the prompts only once");
    CHECK(s.pool[1].state == 0 || s.pool[0].state != 0, "a second mn_inSquareMenu(0) closed the first and took a pool entry");
    freshState();
    ic::env().menuSel = 1;
    ic::enter();

    // ── 2. the opening: 17 calls of __squaremenuin; headers fade by frame * 7 / frame * 6, options by 104 * (frame - 8) * 16 / 128 ──
    for (int f = 0; f < 17; ++f) {
        CHECK(s.pool[0].state == 2, "opening until the 17th call");
        tick();
        if (f == 3) CHECK((rdU(s.row[0].spr0, 0x30) >> 24) == 21 && (rdU(s.row[0].spr1, 0x30) >> 24) == 18, "alpha of the headers at frame 3: 21 / 18");
        if (f == 10) CHECK((rdU(s.row[0].opt[1], 0x30) >> 24) == 104 * 32 / 128 + 0 && rdI(s.row[0].spr0, 0x60) == 10 * 0xc0 + 0x400,
                           "options fade from frame 8 (frame 10: 104 * 32 / 128 = 26), header 0 scale");
    }
    CHECK(s.pool[0].state == 3 && s.row[0].frame == 17 && s.row[0].flag == 0, "state 3 after 17 calls, the counter at 17");
    CHECK((rdU(s.row[0].opt[1], 0x30) >> 24) == 104, "options fully shown (104)");

    // ── 3. the cursor: Up / Down step +-1 with wrap, Left / Right (the one-row grid) do nothing ──
    se.clear();
    tick(0x4000);
    CHECK(s.pool[0].cur == 1, "Down: 1");
    tick(0x4000); tick(0x4000); tick(0x4000);
    CHECK(s.pool[0].cur == 4, "Down x3 more: 4");
    tick(0x4000);
    CHECK(s.pool[0].cur == 0, "Down wraps to 0");
    tick(0x1000);
    CHECK(s.pool[0].cur == 4, "Up wraps to 4");
    tick(0x8000);
    CHECK(s.pool[0].cur == 4, "Left: unchanged (one row)");
    tick(0x2000);
    CHECK(s.pool[0].cur == 4, "Right: unchanged (one row)");
    bool sawMove = false;
    for (int v : se) sawMove = sawMove || v == 1;
    CHECK(sawMove, "the plate follows with menuSe(1)");
    tick(0x1000); tick(0x1000);
    CHECK(s.pool[0].cur == 2, "cursor 2");
    tick();
    auto* sub2 = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(s.row[0].attach)->sub_ptr);

    // ── 4. the decide: latched, menuSe(2), the 24-frame confirm animation of the plate, then state 4 and on to item_choice2 ──
    se.clear();
    tick(0x20);
    CHECK(s.pool[0].latched == 1 && !se.empty() && se[0] == 2, "decide latches the choice with menuSe(2)");
    CHECK(sub2[0x12].dx == 43 && sub2[0x12].dy == 79 + 40 * 2, "the plate sits at the cursor: y 79 + 40 * 2");
    CHECK(s.pool[0].state == 3, "still active during the animation");
    int guard = 0;
    while (s.pool[0].state == 3 && guard++ < 40) tick();
    CHECK(s.pool[0].state == 4 && s.subProc == 0xb && setItems.empty(), "the animation ends after 24 frames: state 4 (the SubProc handler runs first in the next tick)");
    tick();
    CHECK(setItems.size() == 1 && setItems[0] == 0 * 100 + 2, "item_choice(0) at state 4: setItem(0, cm->cur = 2)");
    CHECK(s.subProc == 0x12 && s.cm2 == &s.pool[1] && s.pool[1].state == 2, "SubProc 18: item_choice2(1) opened the second menu in the other pool entry");
    CHECK(s.row[1].data == ic::kSqumenudata[1] && s.row[0].menu == &s.pool[0] && s.row[1].menu == &s.pool[1], "squmenu rows 0 / 1");
    CHECK(explains.size() == 1, "the ticker 6 stays until item_choice2 confirms");
    // the first menu closes in parallel: 19 calls of __squaremenuout (the counter 17 .. -1), then __free
    guard = 0;
    while (s.pool[0].state != 0 && guard++ < 40) tick();
    CHECK(s.pool[0].state == 0 && !s.row[0].spr0 && !s.row[0].conf && !s.row[0].opt[1] && !s.row[0].attach, "menu 0 closed: free cancelled the sprites and the group");
    CHECK(s.row[0].menu == &s.pool[0], "the slot keeps its stale pointer (like the original)");

    // ── 5. item_choice2: back (cancel) closes it and reopens menu 0 without the ticker; then forward again ──
    for (int i = 0; i < 20; ++i) tick();
    CHECK(s.pool[1].state == 3, "menu 1 is active");
    se.clear();
    tick(0, true);
    CHECK(!se.empty() && se[0] == 3 && s.pool[1].state == 4 && s.subProc == 0xb && s.result6c == -0xb,
          "cancel: menuSe(3), menu 1 closes, SubProc 11, DAT_006dca6c = -0xb");
    CHECK(s.cm == &s.pool[0] && s.pool[0].state == 2 && explains.size() == 1, "menu 0 reopened in its (free) pool entry, no new ticker (item_init_flg)");
    guard = 0;
    while (s.pool[1].state != 0 && guard++ < 40) tick();
    CHECK(s.pool[1].state == 0 && !s.row[1].conf, "menu 1 freed");
    for (int i = 0; i < 20; ++i) tick();
    tick(0x4000);
    tick(0x4000); tick(0x4000);
    CHECK(s.pool[0].cur == 3, "item 3 for the first slot");
    tick(0x20);
    guard = 0;
    while (s.subProc != 0x12 && guard++ < 60) tick();
    CHECK(s.subProc == 0x12 && setItems.size() == 2 && setItems[1] == 3, "item_choice again: setItem(0, 3)");
    for (int i = 0; i < 30; ++i) tick();
    CHECK(s.pool[1].state == 3 && s.pool[0].state == 0, "menu 1 active, menu 0 gone");

    // ── 6. item_choice2 confirm: setItem(1, cur), cancelExplainMsg, clearReplay (row != 0), GameGo (keyboard) ──
    tick(0x1000);
    CHECK(s.pool[1].cur == 4, "slot B cursor");
    explains.clear();
    dencon = 0;
    tick(0x20);
    guard = 0;
    while (!s.goGame && guard++ < 60) tick();
    CHECK(s.goGame && !s.toExam, "isdencon 0: GameGo(1)");
    CHECK(setItems.size() == 3 && setItems[2] == 100 + 4, "setItem(1, 4)");
    CHECK(!explains.empty() && explains[0] == -1, "cancelExplainMsg");
    CHECK(replays == 1, "clearReplay (the confirmed row is not 0)");
    CHECK(s.itemInitFlg == 0, "item_init_flg cleared");

    // ── 7. a master controller: item_choice2 -> exam_play(1) (SubProc 13) ──
    freshState();
    ic::env().menuSel = 2;
    dencon = 2;
    ic::enter();
    for (int i = 0; i < 20; ++i) tick();
    tick(0x20);
    guard = 0;
    while (s.subProc != 0x12 && guard++ < 60) tick();
    for (int i = 0; i < 20; ++i) tick();
    tick(0x20);
    guard = 0;
    while (!s.toExam && guard++ < 60) tick();
    CHECK(s.toExam && !s.goGame && s.subProc == 0xd, "isdencon 2: exam_play(1), SubProc 13");

    // ── 8. item_choice: cancel returns to the route-select page (loot_play(1)) ──
    freshState();
    dencon = 0;
    ic::env().menuSel = 1;
    ic::enter();
    for (int i = 0; i < 20; ++i) tick();
    se.clear();
    tick(0, true);
    CHECK(!se.empty() && se[0] == 3 && s.pool[0].state == 4 && s.subProc == 5 && s.toPage && s.itemInitFlg == 0,
          "cancel in item_choice: menuSe(3), menu 0 closes, SubProc 5, the page reopens, item_init_flg 0");
    guard = 0;
    while (s.pool[0].state != 0 && guard++ < 40) tick();
    CHECK(s.pool[0].state == 0 && !s.row[0].attach, "freed");
    CHECK(setItems.empty(), "no item was set");

    // ── 9. the controller picture of __show (rows 0 / 1, state 3 before the decide): two entryFastSprite1 per frame ──
    freshState();
    ic::env().menuSel = 1;
    initEntry1(0x40);
    dencon = 4;
    ic::enter();
    for (int i = 0; i < 20; ++i) tick();
    gs.entry1cnt = 0;
    tick();
    CHECK(gs.entry1cnt == 2, "the controller picture and its shadow: two fast sprites in the frame (row 0, state 3)");
    tick(0x20);
    gs.entry1cnt = 0;
    tick();
    CHECK(gs.entry1cnt == 0, "no picture once the choice is latched");

    std::printf(failures ? "item_choice_test: %d FAILED\n" : "item_choice_test: all passed\n", failures);
    return failures ? 1 : 0;
}
