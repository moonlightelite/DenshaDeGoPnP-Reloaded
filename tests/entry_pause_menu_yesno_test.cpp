// Locks the entryPauseMenuYesNo (0x1ea739) port against the disassembly.
//
// entryPauseMenuYesNo is the pause-menu Yes/No confirmation dialog (224
// instructions, 0x1ea738-0x1eaa06): a cancel loop over 50 stale slots, a
// menu-table lookup (0x42c378 + index*4 -> y/+0x50, plateIdx/+0x20,
// textIdx/+0x38; texId = M[0x42c378 + idx*4 + 0x68]), two plate sprites
// (x=y,y=0x78 and x=y-10,y=0x9e, both 0xc4ff), then a 2-iteration (label,value)
// loop from the loop texId table (0x42c3e0 + r11 + 0x14).
//
// Locked here: the cancel-slot set, the texId sequence, the per-sprite pos
// x/y, the handle stores (plate +0x2c/+0x30; loop pauseSpm+{0xc,0x28}), the
// exact colour-word paint results, and the index>4 fallback (y=0x1c3, idx=0).
#include <cstdint>
#include <cstdio>
#include "graphics/entry_pause_menu_yesno.h"

using namespace dgf;
using namespace pause_menu_yesno_detail;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL: %s (line %d)\n", (msg), __LINE__); ++failures; } } while (0)
// (W comes from pause_menu_yesno_detail via the using-directive above.)

// -- Fixtures ----------------------------------------------------------------
static uint32_t g_pauseSpm[0xd0 / 4];          // 0x6d79b0 (cancel + loop handles).
static uint32_t g_menuNum[0x40 / 4];           // 0x6d7988 (menu number + handles).
static uint32_t g_menuTbl[0x100 / 4];          // 0x42c378 (the menu table).
static uint32_t g_pos[0x20 / 4];               // 0x6057c8 (pos; x +8, y +0xc).
static void* g_gamespman = reinterpret_cast<void*>(0xdeadbeef);
static uint32_t g_loopTexTbl[0x40 / 4];        // 0x42c3e0 (loop texId table).

static uint32_t g_handles[6][22];
static int g_esCall = 0;
static int g_cancelCalls = 0;
static uint32_t* g_cancelSlot[64];
static int g_txmCalls = 0;
static int g_txmTexId[16];
static void* g_txmTxid = reinterpret_cast<void*>(0xfeedface);
static int g_esWin[16];
static uint32_t g_esPosX[16];
static uint32_t g_esPosY[16];

static void f_cancelSprite(void* slot) { g_cancelSlot[g_cancelCalls] = static_cast<uint32_t*>(slot); ++g_cancelCalls; }
static void* f_getTxmDatHead(void* gs, int texId) { (void)gs; g_txmTexId[g_txmCalls] = texId; ++g_txmCalls; return g_txmTxid; }
static uint32_t* f_entrySprite(int win, void* txd, uint32_t* pos) {
    (void)txd;
    g_esWin[g_esCall] = win;
    g_esPosX[g_esCall] = W(pos, 8);
    g_esPosY[g_esCall] = W(pos, 0xc);
    uint32_t* h = g_handles[g_esCall];
    ++g_esCall;
    return h;
}

static void seedHandle(uint32_t* h, uint32_t w20) {
    for (int i = 0; i < 22; ++i) h[i] = 0;
    W(h, 0x20) = w20;
    W(h, 0x30) = 0x12345678; W(h, 0x34) = 0x9abcdef0;
    W(h, 0x38) = 0x23456789; W(h, 0x3c) = 0xabcdef01;
    W(h, 0x40) = 0x34567890; W(h, 0x44) = 0xcdef0123;
    W(h, 0x48) = 0x45678901; W(h, 0x4c) = 0xdef01234;
}

// Reset all fixtures to a clean state.
static void resetFixtures() {
    for (int i = 0; i < (int)(sizeof(g_pauseSpm) / 4); ++i) g_pauseSpm[i] = 0;
    for (int i = 0; i < (int)(sizeof(g_menuNum) / 4); ++i) g_menuNum[i] = 0;
    for (int i = 0; i < (int)(sizeof(g_menuTbl) / 4); ++i) g_menuTbl[i] = 0;
    for (int i = 0; i < (int)(sizeof(g_pos) / 4); ++i) g_pos[i] = 0;
    for (int i = 0; i < (int)(sizeof(g_loopTexTbl) / 4); ++i) g_loopTexTbl[i] = 0;
    g_esCall = g_cancelCalls = g_txmCalls = 0;
    for (int i = 0; i < 6; ++i) seedHandle(g_handles[i], 0x0000abcd + i);
}

int main() {
    bindCancelSprite(f_cancelSprite);
    bindGetTxmDatHead(f_getTxmDatHead);
    bindEntrySprite(f_entrySprite);
    p_menuNum = g_menuNum;
    p_menuTbl = g_menuTbl;
    p_pos = g_pos;
    p_gamespman = &g_gamespman;
    p_pauseSpm = g_pauseSpm;
    p_loopTexTbl = g_loopTexTbl;

    // -- Scenario 1: normal path (menu number 3 -> index 2) ------------------
    resetFixtures();
    // 3 non-zero pause slots (+8, +0x40, +0xc8) to exercise the cancel loop.
    g_pauseSpm[8 / 4] = 0x1111;
    g_pauseSpm[0x40 / 4] = 0x2222;
    g_pauseSpm[0xc8 / 4] = 0x3333;
    // Menu number = 3 -> index = 2.
    W(g_menuNum, 0) = 3;
    // Menu table at index*4 = 8: y = +0x50, plateIdx = +0x20, textIdx = +0x38.
    W(g_menuTbl + 2, 0x50) = 0x200;   // y.
    W(g_menuTbl + 2, 0x20) = 1;       // plateIdx.
    W(g_menuTbl + 2, 0x38) = 2;       // textIdx.
    // texId lookups: M[0x42c378 + idx*4 + 0x68].
    W(g_menuTbl + 1, 0x68) = 0x5a5;   // plate texId.
    W(g_menuTbl + 2, 0x68) = 0x5a6;   // text texId.
    // Loop texId table: M[0x42c3e0 + r11 + 0x14].
    W(g_loopTexTbl, 0x14) = 0x138;    // r11 = 0.
    W(g_loopTexTbl, 0x18) = 0x139;    // r11 = 4.

    impl_entryPauseMenuYesNo();

    CHECK(g_cancelCalls == 3, "s1 cancel count == 3");
    if (g_cancelCalls == 3) {
        CHECK(g_cancelSlot[0] == g_pauseSpm + 2, "s1 cancel 0 = +8");
        CHECK(g_cancelSlot[1] == g_pauseSpm + 0x10, "s1 cancel 1 = +0x40");
        CHECK(g_cancelSlot[2] == g_pauseSpm + 0x32, "s1 cancel 2 = +0xc8");
    }
    // texId sequence: plate, text, then {loop0,loop0,loop1,loop1}.
    CHECK(g_txmCalls == 6, "s1 txm count == 6");
    const int expTex[] = { 0x5a5, 0x5a6, 0x138, 0x138, 0x139, 0x139 };
    for (int i = 0; i < 6; ++i) CHECK(g_txmTexId[i] == expTex[i], "s1 texId seq");
    // pos x/y per sprite.
    CHECK(g_esCall == 6, "s1 entrySprite count == 6");
    CHECK(g_esPosX[0] == 0x200 && g_esPosY[0] == 0x78, "s1 plate pos (x=y, y=0x78)");
    CHECK(g_esPosX[1] == 0x1f6 && g_esPosY[1] == 0x9e, "s1 text pos (x=y-10, y=0x9e)");
    CHECK(g_esPosX[2] == 0x1d8 && g_esPosY[2] == 0x110, "s1 loop0 pos (x=y-0x28, y=0x110)");
    CHECK(g_esPosX[3] == 0x1d8 && g_esPosY[3] == 0x110, "s1 loop0 val pos");
    CHECK(g_esPosX[4] == 0x1ce && g_esPosY[4] == 0x136, "s1 loop1 pos");
    CHECK(g_esPosX[5] == 0x1ce && g_esPosY[5] == 0x136, "s1 loop1 val pos");
    // Handle stores.
    CHECK(W(g_menuNum, 0x2c) == (uint32_t)(uintptr_t)g_handles[0], "s1 h1 store +0x2c");
    CHECK(W(g_menuNum, 0x30) == (uint32_t)(uintptr_t)g_handles[1], "s1 h2 store +0x30");
    CHECK(W(g_pauseSpm, 0xc) == (uint32_t)(uintptr_t)g_handles[2], "s1 loop0 label +0xc");
    CHECK(W(g_pauseSpm, 0x28) == (uint32_t)(uintptr_t)g_handles[3], "s1 loop0 value +0x28");
    CHECK(W(g_pauseSpm, 0x10) == (uint32_t)(uintptr_t)g_handles[4], "s1 loop1 label +0x10");
    CHECK(W(g_pauseSpm, 0x2c) == (uint32_t)(uintptr_t)g_handles[5], "s1 loop1 value +0x2c");
    // Paint results.
    const uint32_t c4 = 0xc4ff, lc = 0x769047;
    { static const int ks[] = {0, 1};
      for (int k : ks) {
        uint32_t* h = g_handles[k];
        CHECK(W(h, 0x30) == ((0x12345678u & 0xff000000u) | c4), "s1 plate30");
        CHECK(W(h, 0x38) == ((0x23456789u & 0xff000000u) | c4), "s1 plate38");
        CHECK(W(h, 0x40) == ((0x34567890u & 0xff000000u) | c4), "s1 plate40");
        CHECK(W(h, 0x48) == ((0x45678901u & 0xff000000u) | c4), "s1 plate48");
        CHECK(W(h, 0x54) == (uint32_t)(0x0000abcd + k), "s1 copy20");
      }
    }
    { static const int ks[] = {2, 4};
      for (int k : ks) {
        uint32_t* h = g_handles[k];
        CHECK(W(h, 0x30) == ((0x12345678u & 0xff000000u) | lc), "s1 label30");
        CHECK(W(h, 0x48) == ((0x45678901u & 0xff000000u) | lc), "s1 label48");
        CHECK(W(h, 0x34) == 0x9abcdef0, "s1 label34 hi kept");
        CHECK(W(h, 0x54) == (uint32_t)(0x0000abcd + k), "s1 label copy20");
      }
    }
    { static const int ks[] = {3, 5};
      for (int k : ks) {
        uint32_t* h = g_handles[k];
        CHECK(W(h, 0x30) == ((0x12345678u & 0xff000000u) | c4), "s1 value30");
        CHECK(W(h, 0x48) == ((0x45678901u & 0xff000000u) | c4), "s1 value48");
        CHECK(W(h, 8) == 0x28, "s1 value +0x08 == 0x28");
        CHECK(W(h, 0x54) == (uint32_t)(0x0000abcd + k), "s1 value copy20");
      }
    }

    // -- Scenario 2: fallback (menu number 10 -> index 9 > 4) ----------------
    resetFixtures();
    W(g_menuNum, 0) = 10; // index = 9 > 4 -> fallback (y=0x1c3, idx=0).
    W(g_menuTbl + 0, 0x68) = 0x777; // the fallback texId (idx 0).
    W(g_loopTexTbl, 0x14) = 0x1a1;
    W(g_loopTexTbl, 0x18) = 0x1a2;

    impl_entryPauseMenuYesNo();

    CHECK(g_txmCalls == 6, "s2 txm count == 6");
    // Fallback: plate/text texId = M[tbl+0*4+0x68] = 0x777 (both).
    const int expTex2[] = { 0x777, 0x777, 0x1a1, 0x1a1, 0x1a2, 0x1a2 };
    for (int i = 0; i < 6; ++i) CHECK(g_txmTexId[i] == expTex2[i], "s2 texId seq");
    CHECK(g_esPosX[0] == 0x1c3 && g_esPosY[0] == 0x78, "s2 plate pos (y=0x1c3)");
    CHECK(g_esPosX[1] == 0x1b9 && g_esPosY[1] == 0x9e, "s2 text pos (y-10=0x1b9)");
    CHECK(g_esPosX[2] == 0x19b && g_esPosY[2] == 0x110, "s2 loop0 pos (y-0x28=0x19b)");
    CHECK(g_esPosX[4] == 0x191 && g_esPosY[4] == 0x136, "s2 loop1 pos");

    if (failures == 0) std::printf("entry_pause_menu_yesno: PASS\n");
    return failures;
}
