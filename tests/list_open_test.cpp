// list_open_test.cpp - the open state of the menu lists (graphics/list_open_proc.h, _putmenuopen0 0x21ed78) against the original as read from the
// decompiles: libc's rand() sequence (glibc, seed 1, never reseeded), the four draws of one open (the arrow's first target side and the rand_cursor delay),
// Allmenu_Arrow_Stmove's retarget at field_28 == rand_cursor % 100 with the opposite side, the 0x15 calls of the state and Command_Color_0's 20 steps.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/list_open_proc.h"
using namespace dgf;
namespace lo = dgf::listopen;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x200);
    initSprAttach(0x20, 0x20);
    initSprMove(0x40);
    initSprShade(0x20);

    // ── 1. glibc rand(), seed 1 ──
    {
        lo::GlibcRand g;
        const int expect[10] = {1804289383, 846930886, 1681692777, 1714636915, 1957747793, 424238335, 719885386, 1649760492, 596516649, 1189641421};
        bool ok = true;
        for (int i = 0; i < 10; ++i) ok = ok && g.next() == expect[i];
        CHECK(ok, "the seed-1 sequence of glibc's rand()");
        for (int i = 10; i < 20; ++i) (void)g.next();
        CHECK(g.next() == 35005211 && g.next() == 521595368 && g.next() == 294702567 && g.next() == 1726956429, "draws 20 .. 23: 35005211, 521595368, 294702567, 1726956429");
    }

    // ── 1b. the process stream (gamelogic/libc_rand.h): it starts after the 32 draws a library of the original's process made before the first logic tick
    //        (run rl1 of tools/lane/orig_randlog.sh); the title phase takes three (initTitle's getRand(2), the two _com_autobgpic_title getRand(1)) and the menu
    //        photograph __tm_tomenu requests, getRand(4), is draw 35: 1125898167 % 4 = 3 = menu_bg3 (the photograph of mg_tt / mg_mu / rl1); the second visit's
    //        photograph of the mg_tt run is draw 58 (982906996 % 4 = 0 = menu_bg0) ──
    {
        auto& st = dgf::libcrand::stream();
        CHECK(st.drawn == dgf::libcrand::kLibraryDraws, "the stream starts after the library's 32 draws");
        st.advanceTo(dgf::libcrand::kLibraryDraws + dgf::libcrand::kTitlePhaseDraws);
        CHECK(st.drawn == 35, "the title phase's three draws");
        CHECK(dgf::libcrand::getRand(4) == 3, "the menu photograph of the first title -> TOP is menu_bg3 (draw 35)");
        CHECK(st.drawn == 36, "the first list open follows at draw 36");
        for (int i = 36; i < 58; ++i) (void)st.next();
        CHECK(dgf::libcrand::getRand(4) == 0, "draw 58 (the second visit's photograph in mg_tt) is menu_bg0");
        // the stream is shared with the list opens: rewind by a fresh object for the sections below
        st = dgf::libcrand::GlibcRand{};
        st.advanceTo(dgf::libcrand::kLibraryDraws);
    }

    // ── 2. the draws of the opens: 36 draws before the first open (the mg_tt run of the original), four per open (the page opens' Allmenu_Arrow_Inmove
    //       take four as well). The expected values are the rand_cursor words (0x6f59f0) that the original's poll dumped after each open of that run:
    //       the TOP open, the Museum, the TOP re-open, the Yamanote line, the TOP re-open (draws 36 .. 55), see list_open_proc.h ──
    {
        const int expect[5][2] = {{106, 108}, {111, 113}, {7, 10}, {108, 112}, {110, 7}};
        for (int i = 0; i < 5; ++i) {
            lo::Open o;
            lo::drawCursors(o);
            CHECK(o.cur[0].value == expect[i][0] && o.cur[1].value == expect[i][1], "rand_cursor after the open: the measured words of the mg_tt run");
            CHECK(o.cur[0].sign == (expect[i][0] >= 100 ? 1 : 0), "the sign is the hundreds of rand_cursor");
        }
        // a harness that boots into a later menu skips the draws the original made before it (the Options list open of the mg_tt run is the group of draws
        // 63 .. 66: rand_cursor (106, 112); the Display page's Allmenu_Arrow_Inmove 67 .. 70 (107, 110); the list re-open 71 .. 74 (112, 112))
        lo::GlibcRand g;
        for (int i = 0; i < 71; ++i) (void)g.next();
        const int s0 = g.next(), d0 = g.next(), s1 = g.next(), d1 = g.next();
        CHECK((s0 % 2) * 100 + d0 % 8 + 6 == 112 && (s1 % 2) * 100 + d1 % 8 + 6 == 112, "draws 71 .. 74: the list re-open after the Display page (112, 112)");
    }

    // ── 3. begin + step on the Options grid {250, 120, 60, 10}: the cursor on row 0 ──
    {
        alignas(8) SprMoveEntry mv[2];
        std::memset(mv, 0, sizeof(mv));
        void* moves[2] = {&mv[0], &mv[1]};
        const int grid[4] = {250, 120, 60, 10};
        lo::Open o;
        o.cur[0] = {1, 106};
        o.cur[1] = {1, 111};
        // begin() draws its own cursors: use the pieces directly for the fixed values
        o.active = true;
        const int rowX = grid[0], rowY = grid[1];
        for (int k = 0; k < 2; ++k) setSprMoveTo(moves[k], rowX, rowY - 0x14 + o.cur[k].sign * 0x28);
        CHECK(mv[0].tgtX == 250 && mv[0].tgtY == 120 + 0x14 && mv[1].tgtY == 120 + 0x14, "the first target: row y - 0x14 + sign * 0x28 = row y + 20");
        int colorFrame = -2;
        bool done = false;
        int retargetA = -1, retargetB = -1;
        int colors[0x16];
        int nColors = 0;
        for (int call = 0; call < lo::kOpenTicks; ++call) {
            const int beforeA = mv[0].tgtY, beforeB = mv[1].tgtY;
            done = lo::step(o, grid, 0, 0, moves, colorFrame);
            if (mv[0].tgtY != beforeA) retargetA = call;
            if (mv[1].tgtY != beforeB) retargetB = call;
            if (colorFrame >= 0) colors[nColors++] = colorFrame;
            if (call < lo::kOpenTicks - 1) CHECK(!done, "the open state runs for 0x15 calls");
        }
        CHECK(done && !o.active && o.f28 == 0x15, "the 0x15th call ends the open state");
        CHECK(retargetA == 6 && retargetB == 11, "Stmove retargets arrow 0 at field_28 == 106 % 100 = 6 and arrow 1 at 111 % 100 = 11");
        CHECK(mv[0].tgtY == 120 - 0x14 && mv[1].tgtY == 120 - 0x14, "the second target is the opposite side (rand_cursor >= 100: row y - 0x14)");
        CHECK(nColors == 0x14 && colors[0] == 1 && colors[0x13] == 0x14, "Command_Color_0 runs for field_28 1 .. 0x14 (after the increment)");
        // a row below the window top moves the target with the grid: sel - top = 2
        lo::Open o2;
        o2.active = true;
        o2.cur[0] = {0, 7};
        o2.cur[1] = {0, 9};
        o2.f28 = 7;
        int cf = -2;
        lo::step(o2, grid, 0, 2, moves, cf);
        CHECK(mv[0].tgtX == 250 - 60 * 2 && mv[0].tgtY == (10 + 0x38) * 2 + 120 + 0x14, "arrow 0 at sel - top = 2: x 250 - 120, y (dy + 0x38) * 2 + 120 + 0x14 (sign 0: rand_cursor < 100 -> +0x14)");
    }

    std::printf(failures ? "FAILED: %d\n" : "ALL PASSED\n", failures);
    return failures ? 1 : 0;
}
