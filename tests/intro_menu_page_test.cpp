// intro_menu_page_test.cpp - the museum gallery page (graphics/intro_menu.h: inIntroMenu 0x1f5088, Entry_IntroMenuSprite 0x1f4b40,
// procIntroMenu 0x1f5354, outIntroMenu 0x1f6634, the Intro_Tra_* colour passes, Intro_Key0..4) against the original's behaviour as read from the
// decompiles (Ghidra and Binary Ninja agree): the card window and the ring built at the open, the first-visit cursor reset, the movie permit patch
// of the "Movie show" tab, the opening timeline (layout, 21 fade frames, state 3), the cursor moves (Left / Right wrap, Up / Down with the scroll
// rows), the decide / cancel / aux commands, the denied card's jiggle, the exit fade and the hand-off at state 8.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/intro_menu.h"
using namespace dgf;
namespace im = dgf::intromenu;
namespace imd = dgf::intro_menu_data;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;
struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head heads[0x800];
static std::vector<int> se, titles;
static int outTitCalls = 0, cancelBg = 0, freeBg = 0, offWords = 0, explainCancel = 0;
static int32_t permit[24];

static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static void bind() {
    auto& h = im::hooks();
    h.usHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.fjHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.sePlay = [](int c) { se.push_back(c); };
    h.inTitPut = [](int n) { titles.push_back(n); };
    h.outTitPut = [] { ++outTitCalls; };
    h.cancelExplainMsg = [] { ++explainCancel; };
    h.offBgWord = [] { ++offWords; };
    h.cancelBgPic = [](int) { ++cancelBg; };
    h.freeBgPic = [](int) { ++freeBg; };
    h.thumbnail = [](int lib) { return 0x10c + lib; };
}

static void open(int tab, bool resume = false) {
    im::Env& e = im::env();
    e = im::Env{};
    e.tab = tab;
    e.moviePermit = permit;
    im::State& s = im::state();
    if (!resume) s.initFlag = 0;
    se.clear();
    titles.clear();
    im::inIntroMenu();
}
static void tick(int key = 0) {
    im::env().menuKey = key;
    im::procIntroMenu();
}
static void untilState(int st, int maxTicks = 200) {
    int g = 0;
    while (im::state().st != st && g++ < maxTicks) tick();
}

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x400);
    initSprAttach(0x80, 0x40);
    initSprMove(0x100);
    initSprShade(0x40);
    CHECK(gs.spBuff && gs.sprattachPool && gs.sprmove, "pools allocated");
    for (int i = 0; i < 0x800; ++i) heads[i] = Head{0, 40, 16, 0, 0, 0};
    bind();
    std::memset(permit, 0, sizeof(permit));
    permit[0] = permit[1] = 1;     // initPlayerData: the two initially available library slots

    // -- 1. tab 0 "Train introduction": the first window --
    open(0);
    im::State& s = im::state();
    CHECK(s.opened && s.st == 1, "opened: state 1 (layout)");
    CHECK(titles.size() == 1 && titles[0] == 3, "inTitPut(3)");
    CHECK(s.rows == 0xb && s.cols == 4 && s.perPage == 0xc && s.strideX == 0x81 && s.strideY == 0x52, "tab 0 grid: 11 rows x 4 columns, window of 12");
    CHECK(s.row == 0 && s.col == 0 && s.photono == 0 && s.scroll == 0 && s.initFlag == 1, "first visit: the cursor at the first card");
    int built = 0;
    for (int i = 0; i < 12; ++i) built += s.nor[i].attach != nullptr && s.nor[i].count == 3 && s.nor[i].spr[2] != nullptr;
    CHECK(built == 12, "the 12 cards of the window are built with 3 sprites each");
    CHECK(s.nor[12].attach == nullptr, "the card after the window is not");
    CHECK(s.arr.attach && s.arr.spr[0] && s.arr.spr[1] && s.arrShade[0] && s.arrShade[1], "the ring: two sprites and their shadows");
    // the first row starts at its parked x (start x of _T_intro_attrain), the second row at the column's x, below the first
    {
        const auto* g0 = static_cast<const gfx::SprAttachGroup*>(s.nor[0].attach);
        const auto* g1 = static_cast<const gfx::SprAttachGroup*>(s.nor[1].attach);
        CHECK(g0->base_x == imd::kAtTrain[0][1] && g0->base_y == -0x9c, "card 0: start x, row class 0 -> y -0x9c");
        CHECK(g1->base_x == imd::kAtTrain[1][1] && g1->base_y == -0x9c, "card 1");
        const auto* g4 = static_cast<const gfx::SprAttachGroup*>(s.nor[4].attach);
        CHECK(g4->base_y == 0xe2, "row class 1 starts at y 0xe2");
        const auto* g8 = static_cast<const gfx::SprAttachGroup*>(s.nor[8].attach);
        CHECK(g8->base_y == 0x260, "row class 2 starts at y 0x260");
    }
    // layout (state 1) then the 21-frame fade-in, state 3 after it
    tick();
    CHECK(s.st == 2, "state 2 after the layout tick");
    {
        auto* mv = static_cast<SprMoveEntry*>(s.nor[0].move);
        CHECK(mv && mv->tgtX == imd::kAtTrain[0][0] && mv->tgtY == 0x90, "card 0 moves to (x, 0x90)");
        auto* mv4 = static_cast<SprMoveEntry*>(s.nor[4].move);
        CHECK(mv4 && mv4->tgtY == 0xe2, "row 1 moves to y 0xe2");
        auto* mva = static_cast<SprMoveEntry*>(s.arr.move);
        CHECK(mva && mva->tgtX == 0 * s.strideX + imd::kAtArrow[0][0] && mva->tgtY == imd::kAtArrow[0][1], "the ring moves to the cursor card");
    }
    untilState(3);
    CHECK(s.st == 3 && s.procTime == 0, "state 3 (active) after the fade");
    // the selected card is lit, the others dimmed (Intro_Tra_Posicolor)
    {
        const uint32_t sel = rdU(s.nor[0].spr[0], 0x30);
        const uint32_t other = rdU(s.nor[1].spr[0], 0x30);
        const int32_t* c = imd::kColor[imd::kSpTrain[0][5]];
        CHECK(sel == (uint32_t(c[2]) << 16 | uint32_t(c[1]) << 8 | uint32_t(c[0]) | uint32_t(c[3]) << 24), "the selected card: the table colour");
        const int32_t* c1 = imd::kColor[imd::kSpTrain[1][5]];
        CHECK(other == (uint32_t(c1[2] / 2) << 16 | uint32_t(c1[1] / 2) << 8 | uint32_t(c1[0] / 2) | uint32_t(c1[3] / 2) << 24), "the others: half");
    }

    // -- 2. the cursor --
    se.clear();
    tick(0x2000);                              // Right
    CHECK(s.col == 1 && s.photono == 1, "Right: column 1");
    CHECK(se.size() == 1 && se[0] == 2, "menuSe(0) = SePlay(2)");
    tick(0x2000); tick(0x2000);
    CHECK(s.col == 3 && s.photono == 3, "Right x3: column 3");
    tick(0x2000);                              // Right at the last column: the first card of the next row
    CHECK(s.col == 0 && s.row == 1 && s.photono == 4, "Right at the end of the row: next row, column 0");
    tick(0x8000);                              // Left at column 0: the last card of the row above
    CHECK(s.col == 3 && s.row == 0 && s.photono == 3, "Left at column 0: the row above, last column");
    tick(0x4000);                              // Down: card 7 is an empty slot (colour index 2): the cursor slides left to a card
    {
        int exp = 7, col = 3;
        while (imd::kSpTrain[exp][5] == 2) { --exp; --col; }
        CHECK(s.row == 1 && s.photono == exp && s.col == col, "Down: row 1, an empty slot is skipped to the left");
    }
    tick(0x1000);                              // Up
    CHECK(s.row == 0 && s.photono == s.col, "Up: row 0");
    tick(0x1000);
    CHECK(s.row == 0, "Up at the top: nothing");

    // -- 3. scrolling: Down to row 3 moves the window (state 5, 20 frames) --
    s.col = 0; s.photono = 0;
    tick(0x4000); tick(0x4000);                // rows 1, 2
    CHECK(s.row == 2 && s.scroll == 0, "row 2: the window stays");
    tick(0x4000);                              // row 3: the window scrolls by one row
    CHECK(s.row == 3 && s.scroll == 1 && s.st == 5, "row 3: scroll 1, state 5");
    untilState(3);
    CHECK(s.st == 3 && s.procTime == 0, "the scroll transition ends in state 3");
    CHECK(s.nor[0].attach == nullptr && s.nor[3].attach == nullptr, "the departed row (row 0) is freed");
    CHECK(s.nor[12].attach != nullptr, "the new row (row 3) is built");

    // -- 4. exit by cancel: state 6 (20 frames), then 8, the hand-off says 0 --
    se.clear();
    tick(0x40);
    CHECK(s.st == 6 && se.size() == 1 && se[0] == 7, "cancel: state 6, menuSe(3) = SePlay(7)");
    untilState(8);
    CHECK(s.st == 8 && s.exitReason == 0, "state 8 after the exit fade, reason 0");
    CHECK(im::pollHandoff() == 0 && !s.opened && s.st == 0, "introduction_train: outIntroMenu, reason 0 -> the Museum list");
    CHECK(s.nor[4].attach == nullptr && s.arr.attach == nullptr, "everything freed");

    // -- 5. reopened as a visit: the cursor of the last visit stays (set_introinit_flg stays 1) --
    open(0, true);
    CHECK(s.row == 3 && s.scroll == 1, "resumed: the cursor and the scroll row of the last visit");
    CHECK(s.nor[4].attach != nullptr && s.nor[15].attach != nullptr && s.nor[3].attach == nullptr && s.nor[16].attach == nullptr,
          "the window is rows 1..3 (cards 4..15)");
    untilState(3);

    // -- 6. decide: state 7 (the chosen card flickers for 40 frames), 6, 8 with reason 1 --
    cancelBg = 0; freeBg = 0; outTitCalls = 0; offWords = 0; explainCancel = 0;
    tick(0x20);
    CHECK(s.st == 7 && s.exitReason == 1 && cancelBg == 1 && outTitCalls == 1, "decide: state 7, reason 1, the backdrop picture and the title leave");
    untilState(8, 200);
    CHECK(s.st == 8 && freeBg == 1 && offWords == 1 && explainCancel == 1, "the close: com_freeBgPic, offBgWord, cancelExplainMsg");
    CHECK(im::pollHandoff() == 1, "hand-off: photo / movie ring");
    open(0, true);
    untilState(3);
    tick(0x80);                                // the aux key: the model ring (tab 0 only)
    CHECK(s.st == 7 && s.exitReason == 2, "aux key: reason 2");
    untilState(8, 200);
    CHECK(im::pollHandoff() == 2, "hand-off: model ring");

    // -- 7. tab 1 "Movie show" --
    permit[0] = permit[1] = 1;
    open(1);
    CHECK(s.rows == 8 && s.cols == 4 && s.perPage == 0xc, "tab 1 grid: 8 rows x 4 columns");
    // permit slot 0 / 1 -> create_movie entries 0 / 1: unlocked, the others show the "?" face
    CHECK(s.protoMovie[imd::kCreateMovie[0]] == 1 && s.protoMovie[imd::kCreateMovie[1]] == 1 && s.protoMovie[imd::kCreateMovie[2]] == 0,
          "the permit words unlock the movies of slots 0 and 1");
    CHECK(s.sp[imd::kCreateMovie[2]][0] == 0x267, "a locked card shows the '?' face (0x267)");
    CHECK(s.sp[imd::kCreateMovie[0]][0] == 0x10c + imd::kPrintMovie[imd::kCreateMovie[0]], "an unlocked card shows its library thumbnail");
    CHECK(s.spMovie[imd::kCreateMovie[2]][12] == 2 && s.spMovie[imd::kCreateMovie[2]][19] == 2, "a locked card hides its frame and plate (colour 2)");
    untilState(3);
    tick(0x2000);                              // card 1 (EAST OP.)
    CHECK(s.col == 1 && s.photono == 1 && s.protoMovie[1] == 1, "Right: the second movie");
    tick(0x2000);                              // cards 2 and 3 of the row are empty slots: the cursor goes to the next row
    CHECK(s.row == 1 && s.col == 0 && s.photono == 4 && s.protoMovie[4] == 0, "Right: the empty slots are skipped, next row: a locked card");
    se.clear();
    tick(0x20);
    CHECK(s.st == 9 && s.jiggle == 0x1e, "decide on a locked card: the jiggle (state 9, 30 frames)");
    CHECK(se.size() == 1 && se[0] == 8, "menuSe(4) = SePlay(8)");
    untilState(3, 60);
    CHECK(s.st == 3 && s.jiggle == 0, "the jiggle ends in state 3");
    {
        const auto* g = static_cast<const gfx::SprAttachGroup*>(s.nor[s.photono].attach);
        CHECK(g && g->base_x == s.retX && g->base_y == s.retY, "the card is back on its place");
    }
    tick(0x80);                                // aux key on tab 1: nothing
    CHECK(s.st == 3, "aux key on the Movie show tab: nothing");
    tick(0x8000);                              // Left from column 0: the row above, the last card that exists
    CHECK(s.row == 0 && s.photono == 1 && s.col == 1, "Left: back to the second movie");
    tick(0x20);                                // decide on an unlocked card
    CHECK(s.st == 7 && s.exitReason == 1, "decide on an unlocked movie: state 7, reason 1");
    untilState(8, 200);
    CHECK(im::pollHandoff() == 1, "hand-off: the movie ring");

    // -- 8. the key table of Intro_Key0..4 --
    CHECK(im::introKey(0, 0x1000) == 1 && im::introKey(0, 0x4000) == 2 && im::introKey(0, 0x8000) == 3 && im::introKey(0, 0x2000) == 4, "Intro_Key0 directions");
    CHECK(im::introKey(0, 0x20) == 9 && im::introKey(0, 0x40) == 7 && im::introKey(0, 0x80) == 8 && im::introKey(0, 0) == 0, "Intro_Key0 decide / cancel / aux");
    CHECK(im::introKey(1, 0x1000) == 0, "Intro_Key1 returns 0");
    CHECK(im::introKey(4, 4) == 8 && im::introKey(4, 8) == 8 && im::introKey(4, 0x80) == 0, "Intro_Key4: the shoulder buttons are the aux command");

    std::printf(failures ? "intro_menu_page_test: %d FAILED\n" : "intro_menu_page_test: all passed\n", failures);
    return failures ? 1 : 0;
}
