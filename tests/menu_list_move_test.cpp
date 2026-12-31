#include "gamelogic/game_loop.h"
#include "assets/lect_loader.h"
#include "assets/menu_texture.h"
#include "graphics/com_mem_textures.h"
#include "render/gl_renderer.h"
#include <cstdio>
#include <cstdlib>

static unsigned char sprites[64][0x78];
static int allocations = 0;
static int failAllocation = -1;
static void* sprite(void*, void* tex, const void* reg) {
    ++allocations;
    if (allocations == failAllocation) return nullptr;
    for (auto& record : sprites) {
        if (dgf::gfx::spritedrain::recLoad(record, 4) == 0) {
            dgf::gfx::spritedrain::recStore(record, 4, 1);
            dgf::gfx::spritedrain::recStore(record, 0x0c, 0x8021);
            dgf::gfx::spritedrain::recStore(record, 0x20, 16);
            dgf::gfx::spritedrain::recStore(record, 0x24, 8);
            dgf::gfx::spritedrain::recStore(record, 0x50, 1);
            const auto* words = static_cast<const uint32_t*>(reg);
            dgf::gfx::spritedrain::recStore(record, 0x08, words[1]);
            dgf::gfx::spritedrain::recStore(record, 0x30, words[4]);
            dgf::gfx::spritedrain::recStore(record, 0x54, words[6]);
            dgf::gfx::spritedrain::recStore(record, 0x58, words[7]);
            dgf::gfx::spritedrain::recStore(record, 0x5c, words[8]);
            dgf::gfx::spritedrain::recStore(record, 0x60, words[9]);
            if (tex) dgf::gfx::spritedrain::recStore(record, 0x50, dgf::spRegisterHandle(tex));
            return record;
        }
    }
    return nullptr;
}
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

// The cursor key of the menu lists (MMenu_Main's move state): the TOP's arrow swing, the Options list's nomove / scrolling move, the parked credit panel.
// Split from menu_sprite_lifecycle_test.cpp, whose rotated projection check (line 216, "rotation = 16384") fails before it reaches the walks: the packet path ignores the quarter turn
// (leftX = -0.884, the unrotated scaled quad's left edge, against the expected -0.096; the same on the armhf lane and independent of the menu code).
int main() {
    using namespace dgf;
    unsetenv("DGF_MENU_SPRITE_PATH");
    GameState state{};
    nativeGameSession() = &state;
    initSprAttach(8, 8);
    initSprMove(8);
    auto* other = static_cast<gfx::SprAttachGroup*>(entrySprAttachID(-1, 17, 29, 1));
    int x = 3, y = 4;
    auto* otherMove = static_cast<SprMoveEntry*>(entrySprMoveSlowdown(&x, &y, 10, 20, .5f));
    CHECK(other && otherMove);
    GLRenderer renderer;
    renderer.bindMenuSpritePath();
    entry_detail::s_entrySprite = sprite;
    {   // The TOP: the cursor key starts the move gate, the arrows are retargeted on each of its nine calls (off = -0x80, then -(y * y / 0x32) with the previous call's static y)
        state.menuFlow.screen = GameScreen::TopMenu;
        state.menuFlow.topCursor = 0;
        CHECK(renderer.maybeBuildMenuSprites(state));
        renderer.advanceListOpen();
        while (dgf::listopen::st().active) renderer.advanceListOpen();
        const auto arrow = [](int k) { return static_cast<SprMoveEntry*>(menuAttachShadow((4 + k) * 0x94).move); };
        CHECK(arrow(0) && arrow(1));
        state.menuFlow.topCursor = 1;                                      // row 1: x 190, y 186
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuCursorMoveCnt_ == 1);
        CHECK(arrow(0)->tgtX == 190 - 128 && arrow(1)->tgtX == 190 + 128 && arrow(0)->tgtY == 186 && arrow(1)->tgtY == 186);
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(arrow(0)->tgtX == 190 - 103 && arrow(1)->tgtX == 190 + 103);   // y = -72: -(72 * 72 / 50)
        for (int call = 2; call < 9; ++call) CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuCursorMoveCnt_ == -1 && renderer.menuIdleCnt_ == -1);   // the gate returned 1 at field_28 > 8: the ready state's first call (idle count 0) is the next tick
        CHECK(renderer.menuSpriteSelRow_ == 1);                                    // its arrow loop reads the cursor row from here (the TOP used to keep the row of its build)
        CHECK(arrow(0)->tgtX == 190 - 5 && arrow(1)->tgtX == 190 + 5);       // the ninth call: y = -16 before its own increment
        state.menuFlow.screen = GameScreen::Playing;
        CHECK(!renderer.maybeBuildMenuSprites(state));
        for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
        std::puts("PASS: the TOP cursor key runs the nine-call move gate with the arrow swing");
    }
    {   // The Options list's cursor move: MMenu_Main's move state, _putmenunomove0 (0x21bffc, the window top stays) and _putmenumove0 (0x21c1e4, the window scrolls one row), nine calls each.
        // Ghidra and Binary Ninja agree on the row targets: a row above the cursor's slot leaves to x -600, a row below to x 750; the entering row starts at x 750 (Down) or -600 (Up).
        // (The older path cancelled and rebuilt every visible row at each key: every row slid in from the right again.)
        state.menuFlow.screen = GameScreen::Options;
        state.menuFlow.optSub = -1;
        state.menuFlow.optRow = 0;
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuSpriteScreen_ == 2);
        while (dgf::listopen::st().active) renderer.advanceListOpen();
        void* rowAttach[5] = {};
        for (int r = 0; r < 4; ++r) { rowAttach[r] = menuAttachShadow(r * 0x94).attach; CHECK(rowAttach[r]); }
        CHECK(menuAttachShadow(4 * 0x94).attach == nullptr);          // the fifth row is not built while the window shows rows 0 .. 3
        // 0 -> 1: the window top stays 0: _putmenunomove0, the rows stay where they are
        state.menuFlow.optRow = 1;
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuListKind_ == 1 && renderer.menuCursorMoveCnt_ == 1);
        for (int r = 0; r < 4; ++r) CHECK(menuAttachShadow(r * 0x94).attach == rowAttach[r]);
        for (int tick = 1; tick < 9; ++tick) CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuCursorMoveCnt_ == -1 && renderer.menuListKind_ == 0);
        for (int r = 0; r < 4; ++r) CHECK(menuAttachShadow(r * 0x94).attach == rowAttach[r]);
        // 1 -> 2: the window top 0 -> 1: _putmenumove0 with state_a = 2: row 4 is built (it starts on the right edge), row 0 leaves to the left
        state.menuFlow.optRow = 2;
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuListKind_ == 2 && renderer.menuMoveExit_ == 0);
        rowAttach[4] = menuAttachShadow(4 * 0x94).attach;
        CHECK(rowAttach[4]);
        for (int r = 0; r < 4; ++r) CHECK(menuAttachShadow(r * 0x94).attach == rowAttach[r]);   // row 0 is still alive: it leaves for nine ticks
        {
            const auto mv = [](int r) { return static_cast<SprMoveEntry*>(menuAttachShadow(r * 0x94).move); };
            CHECK(mv(0) && mv(0)->tgtX == -600 && mv(0)->tgtY == 120);
            CHECK(mv(1) && mv(1)->tgtX == 250 && mv(1)->tgtY == 120);                       // slot 0 of the new window
            CHECK(mv(2) && mv(2)->tgtX == 190 && mv(2)->tgtY == 186);
            CHECK(mv(3) && mv(3)->tgtX == 130 && mv(3)->tgtY == 252);
            CHECK(mv(4) && mv(4)->tgtX == 70 && mv(4)->tgtY == 318);
        }
        CHECK(renderer.menuOwnedRows_[0].attach == rowAttach[1] && renderer.menuOwnedRows_[3].attach == rowAttach[4]);
        for (int tick = 1; tick < 9; ++tick) CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuCursorMoveCnt_ == -1 && renderer.menuListKind_ == 0);
        CHECK(menuAttachShadow(0).attach == nullptr && menuAttachShadow(0).move == nullptr);     // the ninth call cancelled the leaving row
        for (int r = 1; r < 5; ++r) CHECK(menuAttachShadow(r * 0x94).attach == rowAttach[r]);
        // 2 -> 1: the window top 1 -> 0: state_a = 1: row 0 is built again, it starts on the left edge; row 4 leaves to the right
        state.menuFlow.optRow = 1;
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuListKind_ == 2 && renderer.menuMoveExit_ == 4);
        CHECK(menuAttachShadow(0).attach != nullptr);
        {
            const auto mv = [](int r) { return static_cast<SprMoveEntry*>(menuAttachShadow(r * 0x94).move); };
            CHECK(mv(0) && mv(0)->curX == -600.0f && mv(0)->curY == 120.0f && mv(0)->tgtX == 250 && mv(0)->tgtY == 120);
            CHECK(mv(4) && mv(4)->tgtX == 750 && mv(4)->tgtY == 318);
        }
        for (int tick = 1; tick < 9; ++tick) CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(menuAttachShadow(4 * 0x94).attach == nullptr);
        state.menuFlow.screen = GameScreen::Playing;
        CHECK(!renderer.maybeBuildMenuSprites(state));
        for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);   // nothing leaks: rows, shades and the entered rows are released
        CHECK(other->count == 1 && otherMove->active == 1);
        std::puts("PASS: the Options list's cursor move keeps the rows (no scroll), scrolls with one entering and one leaving row, releases the leaving row on the ninth call");
    }
    {   // The cursor wrap of the Options list (5 rows, window of 4): Up on row 0 -> row 4 (__MM_menuselready: sel_index = field_8 - 1, state_a = 2) takes _putmenumove0's last-row branch (0x21c1e4: the rows
        // sel - rimit + 1 .. sel that the pool does not hold are built at (750, last slot y), rows r <= sel - rimit leave to -600, the old rows the new window does not hold are cancelled by the ninth
        // call); Down on row 4 -> row 0 (state_a = 1) the first-row branch (rows 0 .. rimit - 1 built at (-600, slot 0 y), the old rows past the window leave to 750).
        state.menuFlow.screen = GameScreen::Options;
        state.menuFlow.optSub = -1;
        state.menuFlow.optRow = 0;
        CHECK(renderer.maybeBuildMenuSprites(state));
        while (dgf::listopen::st().active) renderer.advanceListOpen();
        const auto mv = [](int r) { return static_cast<SprMoveEntry*>(menuAttachShadow(r * 0x94).move); };
        void* rowAttach[5] = {};
        for (int r = 0; r < 4; ++r) { rowAttach[r] = menuAttachShadow(r * 0x94).attach; CHECK(rowAttach[r]); }
        state.menuFlow.optRow = 4;                                                         // Up on row 0: the wrap
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuListKind_ == 2 && renderer.menuMoveExit_ == -1 && renderer.menuMoveExitCnt_ == 1 && renderer.menuMoveExitList_[0] == 0);
        CHECK(menuAttachShadow(4 * 0x94).attach);
        {   // Command_Color_Open of the entering row ran before its plate's shade group copied the colour (the clones stayed black before: w hold wo2_)
            auto* group = static_cast<gfx::SprAttachGroup*>(menuAttachShadow(4 * 0x94).attach);
            auto* subs = group ? static_cast<gfx::SprAttachSub*>(group->sub_ptr) : nullptr;
            CHECK(subs && subs[0].obj && (gfx::spritedrain::recLoad(subs[0].obj, 0x30) & 0x00ffffffu) != 0);
        }
        CHECK(mv(4) && mv(4)->curX == 750.0f && mv(4)->curY == 318.0f && mv(4)->tgtX == 70 && mv(4)->tgtY == 318);   // enters at the right edge, slot 3
        CHECK(mv(0) && mv(0)->tgtX == -600 && mv(0)->tgtY == 120);                         // row 0 leaves to the left
        CHECK(mv(1)->tgtX == 250 && mv(1)->tgtY == 120 && mv(2)->tgtX == 190 && mv(2)->tgtY == 186 && mv(3)->tgtX == 130 && mv(3)->tgtY == 252);
        for (int tick = 1; tick < 9; ++tick) CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuCursorMoveCnt_ == -1 && menuAttachShadow(0).attach == nullptr && menuAttachShadow(4 * 0x94).attach);   // row 0 cancelled on the ninth call
        state.menuFlow.optRow = 0;                                                         // Down on row 4: the wrap back
        CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(renderer.menuListKind_ == 2 && renderer.menuMoveExitCnt_ == 1 && renderer.menuMoveExitList_[0] == 4);
        CHECK(menuAttachShadow(0).attach);
        CHECK(mv(0) && mv(0)->curX == -600.0f && mv(0)->curY == 120.0f && mv(0)->tgtX == 250 && mv(0)->tgtY == 120);   // enters at the left edge, slot 0
        CHECK(mv(1)->tgtX == 190 && mv(1)->tgtY == 186 && mv(2)->tgtX == 130 && mv(2)->tgtY == 252 && mv(3)->tgtX == 70 && mv(3)->tgtY == 318);
        CHECK(mv(4) && mv(4)->tgtX == 750 && mv(4)->tgtY == 318);                          // row 4 leaves to the right
        for (int tick = 1; tick < 9; ++tick) CHECK(renderer.maybeBuildMenuSprites(state));
        CHECK(menuAttachShadow(4 * 0x94).attach == nullptr);
        state.menuFlow.screen = GameScreen::Playing;
        CHECK(!renderer.maybeBuildMenuSprites(state));
        for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
        std::puts("PASS: the Options list's cursor wrap runs the last-row / first-row branches of the move gate");
    }
    {   // __MM_menuclose (0x218f14) commits when _putmenuclose0's gate returns 1 (the 20th call): a confirmed row whose next menu is -1 (Options row 4 = the Default dialog; a diagram row, a Museum row)
        // calls outCredit AGAIN (0x219130) with the credit panel parked in state 3 (the first call is _putmenuclose0's call 0): creditput 3 -> 4 once more. A cancel or an Options row 0 .. 3 (the next menu
        // is a page, not -1) does not (msa2 rs_ ev 3583 / msb3 mG_ ev 855: the coin's alpha dips a second time and its sticky rotation changes).
        constexpr int kLast = 1 + MenuFlowState::kLineDecideCalls + MenuFlowState::kLineCloseCalls;
        for (int row : {4, 0}) {                                  // row 4 = Default dialog (next -1), row 0 = the Display page (next 5)
            state.menuFlow.screen = GameScreen::Options;
            state.menuFlow.optSub = -1;
            state.menuFlow.optRow = row;
            CHECK(renderer.maybeBuildMenuSprites(state));
            while (dgf::listopen::st().active) renderer.advanceListOpen();
            state.creditput = 3;                                  // the panel is parked (state 3)
            renderer.setLineDecideFrame(0);                       // (advanceLineDecide resets its applied-call counter at frame 0)
            renderer.advanceLineDecide();
            renderer.setLineDecideFrame(kLast - 1, false);        // up to the 19th call: _putmenuclose0's call 0 ran outCredit (creditput 4)
            renderer.advanceLineDecide();
            CHECK(state.creditput == 4);
            state.creditput = 3;                                  // procCredit's one-tick fade-out returned to state 3
            renderer.setLineDecideFrame(kLast, false);            // the 20th call
            renderer.advanceLineDecide();
            CHECK(state.creditput == (row == 4 ? 4 : 3));
            renderer.setLineDecideFrame(0);
            renderer.advanceLineDecide();
            state.menuFlow.screen = GameScreen::Playing;
            CHECK(!renderer.maybeBuildMenuSprites(state));
        }
        for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
        state.creditput = 0;
        std::puts("PASS: the confirmed -1 handoff calls outCredit at the 20th close call, a page handoff does not");
    }
    {   // The flow side: Up on the first row and Down on the last row wrap (every menu type with a window of two or more rows), DGF_MENU_CURSOR_WRAP=0 clamps
        CHECK(menuCursorStep(0, 4, true) == 3 && menuCursorStep(3, 4, false) == 0 && menuCursorStep(1, 4, true) == 0 && menuCursorStep(1, 4, false) == 2);
        CHECK(menuCursorStep(0, 2, true) == 1 && menuCursorStep(1, 2, false) == 0 && menuCursorStep(0, 1, true) == 0 && menuCursorStep(0, 0, false) == 0);
        MenuFlowState f{};
        f.screen = GameScreen::TopMenu;
        f.topCursor = 0;
        MenuInput in{};
        in.up = true;
        stepMenuFlow(f, in);
        CHECK(f.topCursor == 3);
        in = MenuInput{};
        in.down = true;
        stepMenuFlow(f, in);
        CHECK(f.topCursor == 0);
        std::puts("PASS: the flow's cursor wraps (TOP)");
    }
    {   // The credit panel a list close sent away (outCredit) is parked, not freed: the screens that follow without an inCredit (Museum, Options, route select, Start Check) keep it, the ones that build their own
        // (TOP, line lists, Get Credit) and the screens outside the menu task free it (original records: 7 coin records at x 1373 on every tick of those screens).
        renderer.menuStateP_ = &state;
        for (auto screen : {GameScreen::Museum, GameScreen::Options, GameScreen::SubChoose, GameScreen::StartCheck}) {
            state.menuFlow.screen = screen;
            renderer.menuOwnsCredit_ = true;
            renderer.menuCreditParked_ = true;
            renderer.clearMenuCredit();
            CHECK(renderer.menuOwnsCredit_ && renderer.menuCreditParked_);
        }
        for (auto screen : {GameScreen::TopMenu, GameScreen::LineSelect, GameScreen::Result, GameScreen::Playing, GameScreen::Title}) {
            state.menuFlow.screen = screen;
            renderer.menuOwnsCredit_ = true;
            renderer.menuCreditParked_ = true;
            renderer.clearMenuCredit();
            CHECK(!renderer.menuOwnsCredit_ && !renderer.menuCreditParked_);
        }
        state.menuFlow.screen = GameScreen::Museum;                         // a panel that was not sent away is freed on any screen change
        renderer.menuOwnsCredit_ = true;
        renderer.menuCreditParked_ = false;
        renderer.clearMenuCredit();
        CHECK(!renderer.menuOwnsCredit_);
        renderer.menuOwnsCredit_ = true;                                    // the force of inCredit (buildMenuCredit)
        renderer.menuCreditParked_ = true;
        renderer.clearMenuCredit(true);
        CHECK(!renderer.menuOwnsCredit_ && !renderer.menuCreditParked_);
        std::puts("PASS: the parked credit panel survives the Museum / Options / route select / Start Check screens only");
    }
    {   // _putmenuclose0's 20th call (field_28 == 0x14) frees every row and both arrows (Free_Sprite): the rows do not stay parked until the next screen is built (the TOP's Escape to the title:
        // scenario d ct_ kept 24 offscreen plates and the arrow / label sets for 91 ticks)
        state.menuFlow.screen = GameScreen::Options;
        state.menuFlow.optSub = -1;
        state.menuFlow.optRow = 0;
        CHECK(renderer.maybeBuildMenuSprites(state));
        while (dgf::listopen::st().active) renderer.advanceListOpen();
        for (int r = 0; r < 4; ++r) CHECK(menuAttachShadow(r * 0x94).attach);
        CHECK(menuAttachShadow(5 * 0x94).attach && menuAttachShadow(6 * 0x94).attach);                 // the Options arrows (menu_entrytable base 5)
        constexpr int kLast = 1 + MenuFlowState::kLineDecideCalls + MenuFlowState::kLineCloseCalls;   // the confirm step, the decide calls, the close calls: the 20th close call
        renderer.setLineDecideFrame(kLast - 1, true);                                                  // the cancel key skips the decide calls
        renderer.advanceLineDecide();
        for (int r = 0; r < 4; ++r) CHECK(menuAttachShadow(r * 0x94).attach);                          // the 19th call still moves them off screen
        renderer.setLineDecideFrame(kLast, true);
        renderer.advanceLineDecide();
        for (int r = 0; r < 4; ++r) CHECK(menuAttachShadow(r * 0x94).attach == nullptr && menuAttachShadow(r * 0x94).move == nullptr);
        CHECK(menuAttachShadow(5 * 0x94).attach == nullptr && menuAttachShadow(6 * 0x94).attach == nullptr);
        renderer.setLineDecideFrame(0);
        state.menuFlow.screen = GameScreen::Playing;
        CHECK(!renderer.maybeBuildMenuSprites(state));
        for (auto& record : sprites) CHECK(gfx::spritedrain::recLoad(record, 4) == 0);
        std::puts("PASS: the list close frees its rows and arrows at the 20th call");
    }
    {   // exam_play(0) (0x1efe20) runs in the MenuTask frame after the one that reached ExamState 8 (orig hold mlx: exam page last drawn at P + 21 with the ticker at full alpha, the exit box's cnt 0
        // and the ticker's first fade step at P + 22): the host poll reports the pass one tick after the state-8 step
        renderer.examDone_ = true;
        renderer.examDoneWait_ = 1;
        CHECK(!renderer.takeExamDone());
        CHECK(renderer.takeExamDone());
        CHECK(!renderer.takeExamDone());
        std::puts("PASS: the exam pass is reported one tick late");
    }
    {   // exam_play(0)'s cancelExplainMsg belongs to the end of the tick that reached ExamState 8 (MenuTask runs before the chain's procExplainMsg): the free branch (every tick of the exit fade, the
        // state stays 8) leaves the ticker alone
        const int savedScreen = renderer.menuSpriteScreen_;
        renderer.menuSpriteScreen_ = -6;
        renderer.examM_.state = 8;
        renderer.examExitStarted_ = false;
        state.explmsg = 3;
        renderer.advanceExamMenu();
        renderer.advanceExamMenu();
        CHECK(state.explmsg == 3);
        renderer.examM_.state = 0;
        renderer.menuSpriteScreen_ = savedScreen;
        state.explmsg = 0;
        std::puts("PASS: the exam exit's free branch does not touch the ticker");
    }
    freeSprMove();
    freeSprAttach();
    nativeGameSession() = nullptr;
    std::puts("PASS: menu list move walks");
    return 0;
}
