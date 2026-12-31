// tests/gfx_conductor_ui_test.cpp — the conductor_ui.h logic locks.
#include "../src/graphics/conductor_ui.h"

#include <cstdio>
#include <vector>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf::gfx;

static int g_teardowns = 0;
static int g_seCalls = 0;
static std::vector<std::pair<uint32_t, uint32_t>> g_pads;

static void ResetSeams() {
    g_teardowns = 0; g_seCalls = 0; g_pads.clear();
    s_condTeardown = []() { ++g_teardowns; };
    s_condMenuSe = [](uint32_t) { ++g_seCalls; };
    s_condPadInit = [](uint32_t) {};
    s_condPadPut = [](uint32_t a, uint32_t b) { g_pads.push_back({a, b}); };
    s_condFetch = nullptr; s_condDraw = nullptr; s_condRect = nullptr;
    s_condObjectDispatch = nullptr;
}

int main() {
    // ---- Case 1: the setter + the reader contracts. ----
    {
        ResetSeams();
        DispCond d;
        changeStatusDispConductor(d, 3);
        Check(d.state == 3 && d.counter == 0, "case 1: the setter");
        d.cursor = 2;
        Check(getAnswerDispConductor(d) == -1, "case 1: the reader -1 on 3");
        changeStatusDispConductor(d, 4);
        Check(getAnswerDispConductor(d) == 2, "case 1: the reader on 4");
        changeStatusDispConductor(d, 5);
        Check(getAnswerDispConductor(d) == 2, "case 1: the reader on 5");
    }

    // ---- Case 2: the arming. ----
    {
        ResetSeams();
        DispCond d;
        entryDispConductor(d, 8);
        Check(d.state == 2 && d.bound == 8, "case 2: the arming");
    }

    // ---- Case 3: the cancel matrix. ----
    {
        ResetSeams();
        DispCond d;
        d.state = 2; d.cursor = 7;
        cancelDispConductor(d);
        Check(d.state == 0 && d.cursor == 0 && g_teardowns == 1,
              "case 3: 2 -> the teardown + 0");
        d.state = 9; cancelDispConductor(d);
        Check(d.state == 0 && g_teardowns == 2, "case 3: 9 -> the teardown");
        d.state = 3; cancelDispConductor(d);
        Check(d.state == 4, "case 3: 3 -> 4");
        d.state = 10; cancelDispConductor(d);
        Check(d.state == 4, "case 3: 10 -> 4");
        d.state = 5; cancelDispConductor(d);
        Check(d.state == 5, "case 3: 5 -> no-op");
    }

    // ---- Case 4: Chain A — 2 -> 3 -> 5 -> 4 -> 6 -> 0. ----
    {
        ResetSeams();
        DispCond d;
        entryDispConductor(d, 8);
        AttensionPalette pA{}, pB{};
        MenuMsgPalette objs[3][2] = {};
        uint32_t screen[2] = {};
        for (int i = 0; i < 0x1e; ++i)
            procDispConductor(d, 0, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 3, "case 4: 2 -> 3");
        procDispConductor(d, 0, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 3, "case 4: 3 holds without the confirm");
        d.cursor = 3;
        procDispConductor(d, 0x20, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 5, "case 4: the confirm -> 5");
        for (int i = 0; i < 0x3c; ++i)
            procDispConductor(d, 0, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 4, "case 4: 5 -> 4");
        for (int i = 0; i < 0x1e; ++i)
            procDispConductor(d, 0, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 6, "case 4: 4 -> 6");
        for (int i = 0; i < 0x1e; ++i)
            procDispConductor(d, 0, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 0, "case 4: 6 -> 0");
        Check(g_teardowns == 1, "case 4: the teardown once");
    }

    // ---- Case 5: Chain B — 8 -> 10. ----
    {
        ResetSeams();
        DispCond d; d.state = 8;
        AttensionPalette pA{}, pB{};
        MenuMsgPalette objs[3][2] = {};
        uint32_t screen[2] = {};
        for (int i = 0; i < 0x1e; ++i)
            procDispConductor(d, 0, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 10, "case 5: 8 -> 10");
        procDispConductor(d, 0, 8, SelectTable{}, true, pA, pB, objs, screen);
        Check(d.state == 10, "case 5: 10 holds");
    }

    // ---- Case 6: __select. ----
    {
        ResetSeams();
        DispCond d; d.cursor = 0; d.bound = 8;
        SelectTable tbl;
        for (int i = 0; i < 8; ++i) tbl.w[i] = i + 1;
        Check(__select(d, 0x1000, 8, tbl, true) == 0, "case 6: no confirm");
        Check(g_seCalls == 1 && d.cursor == 1, "case 6: the move + menuSe");
        Check(__select(d, 0x20, 8, tbl, true) == 1, "case 6: the confirm");
        DispCond d2; d2.cursor = 0;
        SelectTable t0{};
        Check(__select(d2, 0x1000, 0, t0, false) == 0, "case 6: the count-0 guard");
    }

    // ---- Case 7: __attension — the alpha-band flash. ----
    {
        ResetSeams();
        DispCond d;
        AttensionPalette pA{}, pB{};
        pA.w[0] = 0x00112233u;
        d.counter18 = 1;
        __attension(d, 1, pA, pB);
        Check((pA.w[0] >> 24) != 0, "case 7: the low band phase in the alpha");
        Check((pA.w[0] & 0x00ffffffu) == 0x00112233u, "case 7: the RGB preserved");
        pA.w[0] = 0x00112233u;
        d.counter18 = 0x2e;
        __attension(d, 0x2e + 1, pA, pB);
        Check((pA.w[0] >> 24) == 0, "case 7: the high band rests");
    }

    // ---- Case 8: __menumsginout — the completion + the position. ----
    {
        ResetSeams();
        DispCond d; d.counter18 = 0;
        MenuMsgPalette objs[3][2] = {};
        uint32_t screen[2] = {};
        int32_t stage = 0x3c0;                  // the near-saturation stage
        Check(__menumsginout(d, 0, 0, objs, screen, stage) == 1,
              "case 8: the countdown 0 -> completed");
        Check(screen[0] == 300u && screen[1] == 205u, "case 8: the base (300,205)");
    }

    // ---- Case 9: __menumsginout — the negative stage wrap. ----
    {
        ResetSeams();
        DispCond d; d.counter18 = 0;
        MenuMsgPalette objs[3][2] = {};
        uint32_t screen[2] = {};
        d.counter18 = 0;
        int32_t stage = -0x400 - 0x40;           // the past-wrap stage
        __menumsginout(d, 4, 0, objs, screen, stage);
        Check(stage == -0x400, "case 9: the -0x400 wrap holds");
    }

    std::printf("gfx_conductor_ui_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
