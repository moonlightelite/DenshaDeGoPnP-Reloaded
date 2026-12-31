// loot_menu_test.cpp - the route-select page "Normal Mode" (graphics/loot_menu.h: inLootMenu 0x1f7cf0, procLootMenu 0x1f9214,
// outLootMenu 0x1f9108, Push_LRkey_Proc 0x1f7810) against the original's behaviour as read from the decompiles (Ghidra and Binary
// Ninja agree): the chip count and the chip station / colour words written into _T_loot_spentry, the whole-route chip, the opening
// timeline (the groups slide in on cnt 1 / 5 / 10 / 15, state 3 from cnt 20), the chip cursor (Left / Right, the strip window, the
// edge arrows), the decide / cancel / refused-decide rules and the closing (state 4 -> free -> state 5).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/loot_menu.h"
using namespace dgf;
namespace lm = dgf::lootmenu;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head heads[0x800];

static std::vector<int> se;
static std::vector<int> titles, explains;
static int modelInits = 0, modelExits = 0, modelBusyFrames = 0;
static bool modelExitKeep = false;

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static void bind() {
    auto& h = lm::hooks();
    h.usHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.sePlay = [](int c) { se.push_back(c); };
    h.inTitPut = [](int n) { titles.push_back(n); };
    h.entryExplainMsg = [](int n) { explains.push_back(n); };
    h.cancelExplainMsg = [] { explains.push_back(-1); };
    h.modelInit = [](int) { ++modelInits; };
    h.modelReenter = [] {};
    h.modelExit = [](bool keep) { ++modelExits; modelExitKeep = keep; modelBusyFrames = 3; };
    h.modelBusy = [] { return modelBusyFrames > 0 ? (--modelBusyFrames, true) : false; };
}

// _T_loot_pointstation of the test: block 0 (Yamanote), row 1 = a four-boundary diagram, row 6 = three boundaries, row 3 = two
static int points[5 * 120];
// getPlayerData(): word 0 credits, the 78 diagram records of 0x4c bytes
static int player[1 + 78 * 19];
static int names[5 * 100];
static int16_t stars[32];

static void setPlayer(int dia, int off, int v) { player[(dia * 0x4c + off) / 4] = v; }

static void openPage(int type, int sel, int train) {
    lm::Env& e = lm::env();
    e = lm::Env{};
    e.menuType = type;
    e.menuSel = sel;
    e.trainNo = train;
    e.pointStation = points;
    e.entryName = names;
    e.player = player;
    e.starCount = stars;
    lm::state() = lm::State{};
    lm::setTrainStates(names, train, sel);
    lm::inLootMenu();
}
static int tick(int key = 0) {
    lm::env().menuKey = key;
    return lm::procLootMenu();
}
static void* moveOf(int g) { return lm::state().attach[g].move; }
static int tgtX(int g) { return static_cast<SprMoveEntry*>(moveOf(g))->tgtX; }

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x400);
    initSprAttach(0x40, 0x40);
    initSprMove(0x80);
    initSprShade(0x40);
    CHECK(gs.spBuff && gs.sprattachPool && gs.sprmove, "pools allocated");
    for (int i = 0; i < 0x800; ++i) heads[i] = Head{0, 40, 16, 0, 0, 0};
    bind();
    for (int i = 0; i < 32; ++i) stars[i] = static_cast<int16_t>(i % 5 + 1);
    std::memset(points, 0, sizeof(points));
    // Yamanote row 1: boundaries Osaki, Ueno, Shinjuku, Osaki (glyph words 301..304), row 2: three, row 3: two
    points[1 * 6 + 0] = 4; points[1 * 6 + 1] = 301; points[1 * 6 + 2] = 302; points[1 * 6 + 3] = 303; points[1 * 6 + 4] = 304;
    points[2 * 6 + 0] = 3; points[2 * 6 + 1] = 311; points[2 * 6 + 2] = 312; points[2 * 6 + 3] = 313;
    points[3 * 6 + 0] = 2; points[3 * 6 + 1] = 321; points[3 * 6 + 2] = 322;
    for (int i = 0; i < 100; ++i) names[i] = 700 + i;

    // ── 1. a four-boundary diagram (3 legs + the whole route) ──
    setPlayer(1, 4, 12345);          // hi-score
    setPlayer(1, 0x48, 1);           // availability 1: the whole route chip is locked
    setPlayer(1, 0x44, 1);
    setPlayer(1, 0x30, 1);           // leg 0 cleared
    openPage(0xb, 1, 0);
    lm::State& s = lm::state();
    CHECK(s.st == 2 && s.cnt == 0, "opened: state 2, counter 0");
    CHECK(s.gloDiaNo == 1, "glo_dia_no of Yamanote row 1");
    CHECK(s.cmax == 3, "three legs + the whole-route chip: cmax 3");
    CHECK(s.attachMax == 12, "8 base groups + 4 chips");
    CHECK(s.hiscore == 12345, "hi-score from the player record");
    CHECK(s.spentry[8][5] == 301 && s.spentry[8][15] == 302, "chip 0 stations Osaki - Ueno");
    CHECK(s.spentry[9][5] == 302 && s.spentry[9][15] == 303, "chip 1 stations");
    CHECK(s.spentry[10][5] == 303 && s.spentry[10][15] == 304, "chip 2 stations");
    CHECK(s.spentry[8][4] == 0xd && s.spentry[9][4] == 0xe && s.spentry[10][4] == 0xe, "chip colours: cleared leg 0xd, others 0xe");
    CHECK(s.spentry[11][5] == 301 && s.spentry[11][15] == 304, "the whole-route chip: first - last");
    CHECK(s.spentry[11][4] == 0xf, "whole route locked (availability 1): colour 0xf");
    CHECK(s.lootTest[3] == (s.lootTest[0] | s.lootTest[1] | s.lootTest[2]), "whole route mask = union");
    CHECK(s.attach[3].count == 6 && s.attach[4].count == 4 && s.attach[5].count == 16, "label groups: 6 / 4 / 16 sprites");
    CHECK(s.attach[6].count == 2 * stars[1], "star group: 2 x the row's star count");
    CHECK(s.attach[7].count == 14 - 2 * 1 && s.spentry[7][10] == 5 + 8 && s.spentry[7][20] == 4 + 8,
          "hi-score 12345: five digits (12 sprites), digit sprites id + 8");
    CHECK(s.arrow[0].count == 1 && s.arrow[1].count == 1, "two edge arrows");
    CHECK(s.arrowFlg[1] == 1 && s.arrowFlg[0] == 0, "the right arrow shows (more than 2 chips)");
    CHECK(titles.size() == 1 && titles[0] == 9 && explains.size() == 1 && explains[0] == 3,
          "Normal Mode (the .data default rinfo 1): inTitPut(9) + entryExplainMsg(3)");
    CHECK(modelInits == 1, "the train model starts");
    CHECK(s.rinfo == 1, "Normal / Enjoy flag: the .data default 1 (Normal Mode)");
    CHECK(s.attach[8].spr[0] && s.attach[8].spr[3], "chip sprites exist");

    // ── 2. the opening: groups slide in on their own frames; state 3 after 20 frames ──
    int guard = 0;
    while (s.st == 2 && guard++ < 40) {
        const int c = s.cnt;
        tick();
        if (c == 5) CHECK(static_cast<SprMoveEntry*>(moveOf(0))->tgtX == 0x154, "group 0 slides in at cnt 5");
        if (c == 1) CHECK(tgtX(8) == 0x61 && tgtX(9) == 0xed && tgtX(10) == 0x179 && tgtX(11) == 600,
                          "chips take their places at cnt 1 (97 / 237 / 377 / parked 600)");
    }
    CHECK(s.st == 3 && s.cnt == 1, "state 3 after 20 frames of opening");

    {   // Train_Cpoint_Proc::cpoint_cnt / Train_Line_Proc::cource_cnt are function statics that start at 0: the first evaluation (counter 1, no reset) sets 0x80, the next steps by 2 (hold msa2 rs_)
        CHECK(s.cpointCnt == 0 && s.courceCnt == 0, "the pulse counters start at 0 (BSS)");
        tick();
        CHECK(s.cpointCnt == 0x80 && s.courceCnt == 0x80, "first state-3 evaluation: 0 - 2 < 1 sets 0x80");
        tick();
        CHECK(s.cpointCnt == 0x7e && s.courceCnt == 0x7e, "the next evaluation steps by 2");
    }

    // ── 3. the chip cursor ──
    tick(0x2000);
    CHECK(s.chip == 1 && s.cnt == 1, "right moves the chip cursor (counter restarts, then +1)");
    CHECK(se.size() >= 1 && se.back() == 0x13, "menuSe(1) = SE 0x13");
    CHECK(s.arrowFlg[0] == 0 && s.arrowFlg[1] == 1, "chip 1: no chips scrolled off on the left");
    tick(0x2000);
    CHECK(s.chip == 2 && s.arrowFlg[0] == 1, "chip 2: the left arrow shows (the strip scrolled)");
    CHECK(tgtX(8) == -300, "chip 0 parked off to the left once the window moved");
    tick(0x2000);
    CHECK(s.chip == 3, "chip 3 (the whole route) reachable");
    tick(0x2000);
    CHECK(s.chip == 3, "right at the last chip does nothing");
    tick(0x8000);
    CHECK(s.chip == 2, "left moves back");

    // ── 4. decide on the locked whole-route chip is refused (availability != 0, last chip, chip >= 2) ──
    tick(0x2000);
    CHECK(s.chip == 3, "back on the whole-route chip");
    se.clear();
    tick(0x20);
    CHECK(s.st == 3 && s.jig == 0x1e && se.size() == 1 && se[0] == 8, "refused: menuSe(4) = SE 8, jiggle 0x1e, still state 3");
    for (int i = 0; i < 0x1e; ++i) tick();
    CHECK(s.jig == 0 && s.st == 3, "the jiggle runs out after 0x1e frames");

    // ── 5. decide on a leg: closing -> state 4 -> the model leaves -> the page is freed -> state 5 ──
    tick(0x8000);
    tick(0x8000);
    CHECK(s.chip == 1, "chip 1");
    se.clear();
    tick(0x20);
    CHECK(s.st == 4 && s.conf == 1 && se.size() == 1 && se[0] == 3, "decide: state 4, confirmed, menuSe(2) = SE 3");
    int freed = 0;
    for (int i = 0; i < 10 && !freed; ++i) freed = tick();
    CHECK(freed == 1 && s.st == 5, "the closing frees the page once the model has left");
    CHECK(modelExits == 1 && modelExitKeep, "confirm keeps the model (exitMenuTrainModel_nofree)");
    CHECK(!s.opened, "page freed");

    // ── 6. cancel ──
    openPage(0xb, 2, 0);      // three boundaries: 2 legs + the whole route
    CHECK(s.cmax == 2 && s.attachMax == 11, "three boundaries: cmax 2, 11 groups");
    for (int i = 0; i < 21; ++i) tick();
    CHECK(s.st == 3, "state 3");
    modelExits = 0;
    se.clear();
    tick(0x40);
    CHECK(s.st == 4 && s.conf == 2 && se.size() == 1 && se[0] == 7, "cancel: state 4, conf 2, menuSe(3) = SE 7");
    freed = 0;
    for (int i = 0; i < 10 && !freed; ++i) freed = tick();
    CHECK(freed == 1 && !modelExitKeep && s.stenflg == 0, "cancel frees the model (exitMenuTrainModel) and clears stenflg");

    // ── 7. a single-leg diagram: one chip (the whole route), no refusal ──
    setPlayer(3, 0x48, 1);
    openPage(0xb, 3, 0);
    CHECK(s.cmax == 0 && s.attachMax == 9, "two boundaries: one chip, 9 groups");
    CHECK(s.spentry[8][5] == 321, "the single chip starts at the first station");
    for (int i = 0; i < 21; ++i) tick();
    tick(0x2000);
    CHECK(s.chip == 0, "right with a single chip does nothing");
    tick(0x20);
    CHECK(s.st == 4 && s.conf == 1, "a single chip confirms (chip < 2: never refused)");

    std::printf(failures ? "loot_menu_test: %d FAILED\n" : "loot_menu_test: all passed\n", failures);
    return failures ? 1 : 0;
}
