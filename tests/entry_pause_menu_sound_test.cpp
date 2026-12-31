// Locks the entryPauseMenuSound (0x1ea45d) port against the disassembly.
//
// entryPauseMenuSound is the pause-menu Sound entry (204 instructions,
// 0x1ea45c-0x1ea71e): a cancel loop over 50 stale slots (M[0x6d79b4]..M[0x6d7a78],
// cancelSprite only when non-zero), two plate sprites (0x136 at x=0x1a8,y=0x78;
// 0x137 at x=0x19e,y=0x9e, both painted 0xc4ff), then a 2-iteration loop that
// builds a (label,value) pair from {0x138,0x139} at (0x180-10i, 0x110+0x26i),
// label painted 0x769047, value 0xc4ff (+0x08=0x28).
//
// Locked here: the exact cancel-slot set, the texId sequence, the per-sprite
// pos x/y, the handle stores (plate +0x2c/+0x30; loop pos+{0xc,0x28}), and the
// exact colour-word paint results (top byte kept, low 24 OR'd).
#include <cstdint>
#include <cstdio>
#include "graphics/entry_pause_menu_sound.h"

using namespace dgf;
using namespace pause_menu_sound_detail;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL: %s (line %d)\n", (msg), __LINE__); ++failures; } } while (0)

// -- Fixtures ----------------------------------------------------------------
static uint32_t g_pauseSpm[0xc8 / 4 + 2];   // 50+ slots (0x6d79b0 base).
static uint32_t g_pos[0x30 / 4];            // 0x605798 pos struct (x +8, y +0xc).
static uint32_t g_handleBase[0x34 / 4];     // 0x6d7988 (h1 +0x2c, h2 +0x30).
static void* g_gamespman = reinterpret_cast<void*>(0xdeadbeef);
static uint32_t g_texLoop[4] = { 0x138, 0x139, 0, 0 };   // 0x42c390.

// The fixture handles: 6 sprites, each a 0x58-byte record (22 words).
static uint32_t g_handles[6][22];
static int g_esCall = 0;

// -- Recording seams ---------------------------------------------------------
static int g_cancelCalls = 0;
static uint32_t* g_cancelSlot[64];
static void f_cancelSprite(void* slot) {
    g_cancelSlot[g_cancelCalls] = static_cast<uint32_t*>(slot);
    ++g_cancelCalls;
}
static int g_txmCalls = 0;
static int g_txmTexId[16];
static void* g_txmTxid = reinterpret_cast<void*>(0xfeedface);
static void* f_getTxmDatHead(void* gs, int texId) {
    (void)gs;
    g_txmTexId[g_txmCalls] = texId;
    ++g_txmCalls;
    return g_txmTxid;
}
static int g_esWin[16];
static void* g_esTxid[16];
static uint32_t* g_esPos[16];
static uint32_t g_esPosX[16];
static uint32_t g_esPosY[16];
static uint32_t* f_entrySprite(int win, void* txd, uint32_t* pos) {
    g_esWin[g_esCall] = win;
    g_esTxid[g_esCall] = txd;
    g_esPos[g_esCall] = pos;
    g_esPosX[g_esCall] = W(pos, 8);
    g_esPosY[g_esCall] = W(pos, 0xc);
    uint32_t* h = g_handles[g_esCall];
    ++g_esCall;
    return h;
}

// Seed one fixture handle with the original colour words + +0x20.
static void seedHandle(uint32_t* h, uint32_t w20) {
    for (int i = 0; i < 22; ++i) h[i] = 0;
    W(h, 0x20) = w20;
    W(h, 0x30) = 0x12345678; W(h, 0x34) = 0x9abcdef0;
    W(h, 0x38) = 0x23456789; W(h, 0x3c) = 0xabcdef01;
    W(h, 0x40) = 0x34567890; W(h, 0x44) = 0xcdef0123;
    W(h, 0x48) = 0x45678901; W(h, 0x4c) = 0xdef01234;
}

int main() {
    // -- Bind the seams + globals -------------------------------------------
    bindCancelSprite(f_cancelSprite);
    bindGetTxmDatHead(f_getTxmDatHead);
    bindEntrySprite(f_entrySprite);
    p_pauseSpm = g_pauseSpm;
    p_pos = g_pos;
    p_handleBase = g_handleBase;
    p_gamespman = &g_gamespman;
    p_texLoop = g_texLoop;

    // -- Seed the fixtures ---------------------------------------------------
    // 3 non-zero pause slots to exercise the cancel loop (+8, +0x40, +0xc8).
    for (int i = 0; i < (int)sizeof(g_pauseSpm) / 4; ++i) g_pauseSpm[i] = 0;
    g_pauseSpm[8 / 4] = 0x1111;    // slot at +8.
    g_pauseSpm[0x40 / 4] = 0x2222; // slot at +0x40.
    g_pauseSpm[0xc8 / 4] = 0x3333; // slot at +0xc8.
    for (int i = 0; i < 6; ++i) seedHandle(g_handles[i], 0x00001234 + i);

    impl_entryPauseMenuSound();

    // -- 1. Cancel loop: exactly the 3 non-zero slots, in address order ------
    CHECK(g_cancelCalls == 3, "cancel count == 3");
    if (g_cancelCalls == 3) {
        CHECK(g_cancelSlot[0] == g_pauseSpm + 8 / 4, "cancel slot 0 = +8");
        CHECK(g_cancelSlot[1] == g_pauseSpm + 0x40 / 4, "cancel slot 1 = +0x40");
        CHECK(g_cancelSlot[2] == g_pauseSpm + 0xc8 / 4, "cancel slot 2 = +0xc8");
    }

    // -- 2. texId sequence: 0x136, 0x137, then {0x138,0x138,0x139,0x139} ----
    CHECK(g_txmCalls == 6, "txm count == 6");
    const int expTex[] = { 0x136, 0x137, 0x138, 0x138, 0x139, 0x139 };
    for (int i = 0; i < 6; ++i) CHECK(g_txmTexId[i] == expTex[i], "texId seq");

    // -- 3. entrySprite: win=0, txd=fixture, pos=0x605798 base --------------
    CHECK(g_esCall == 6, "entrySprite count == 6");
    for (int i = 0; i < 6; ++i) {
        CHECK(g_esWin[i] == 0, "entrySprite win == 0");
        CHECK(g_esTxid[i] == g_txmTxid, "entrySprite txd");
        CHECK(g_esPos[i] == g_pos, "entrySprite pos base");
    }
    // pos x/y per sprite: plate(0x1a8,0x78), text(0x19e,0x9e),
    // loop label/value (0x180,0x110) then (0x176,0x136).
    CHECK(g_esPosX[0] == 0x1a8 && g_esPosY[0] == 0x78, "plate pos");
    CHECK(g_esPosX[1] == 0x19e && g_esPosY[1] == 0x9e, "text pos");
    CHECK(g_esPosX[2] == 0x180 && g_esPosY[2] == 0x110, "loop0 pos");
    CHECK(g_esPosX[3] == 0x180 && g_esPosY[3] == 0x110, "loop0 val pos");
    CHECK(g_esPosX[4] == 0x176 && g_esPosY[4] == 0x136, "loop1 pos");
    CHECK(g_esPosX[5] == 0x176 && g_esPosY[5] == 0x136, "loop1 val pos");

    // -- 4. Handle stores -----------------------------------------------------
    CHECK(W(g_handleBase, 0x2c) == (uint32_t)(uintptr_t)g_handles[0], "h1 store +0x2c");
    CHECK(W(g_handleBase, 0x30) == (uint32_t)(uintptr_t)g_handles[1], "h2 store +0x30");
    // loop handle stores (in the pauseSpm region): label +{0xc,0x10}, value +{0x28,0x2c}.
    CHECK(W(g_pauseSpm, 0xc) == (uint32_t)(uintptr_t)g_handles[2], "loop0 label store +0xc");
    CHECK(W(g_pauseSpm, 0x28) == (uint32_t)(uintptr_t)g_handles[3], "loop0 value store +0x28");
    CHECK(W(g_pauseSpm, 0x10) == (uint32_t)(uintptr_t)g_handles[4], "loop1 label store +0x10");
    CHECK(W(g_pauseSpm, 0x2c) == (uint32_t)(uintptr_t)g_handles[5], "loop1 value store +0x2c");

    // -- 5. Paint results -----------------------------------------------------
    // Plate (h0) + text (h1) painted 0xc4ff (top byte kept, low24 OR'd).
    const uint32_t c4 = 0xc4ff;
    { static const int ks[] = {0, 1};
    for (int k : ks) {
        uint32_t* h = g_handles[k];
        CHECK(W(h, 0x30) == ((0x12345678 & 0xff000000u) | c4), "plate30");
        CHECK(W(h, 0x34) == 0x9abcdef0, "plate34 hi kept");
        CHECK(W(h, 0x38) == ((0x23456789 & 0xff000000u) | c4), "plate38");
        CHECK(W(h, 0x40) == ((0x34567890 & 0xff000000u) | c4), "plate40");
        CHECK(W(h, 0x48) == ((0x45678901 & 0xff000000u) | c4), "plate48");
        CHECK(W(h, 0x54) == (uint32_t)(0x00001234 + k), "copy20");
    }
    }
    // Loop label (h2, h4) painted 0x769047.
    const uint32_t lc = 0x769047;
    { static const int ks[] = {2, 4};
    for (int k : ks) {
        uint32_t* h = g_handles[k];
        CHECK(W(h, 0x30) == ((0x12345678 & 0xff000000u) | lc), "label30");
        CHECK(W(h, 0x38) == ((0x23456789 & 0xff000000u) | lc), "label38");
        CHECK(W(h, 0x40) == ((0x34567890 & 0xff000000u) | lc), "label40");
        CHECK(W(h, 0x48) == ((0x45678901 & 0xff000000u) | lc), "label48");
        CHECK(W(h, 0x34) == 0x9abcdef0, "label34 hi kept");
        CHECK(W(h, 0x54) == (uint32_t)(0x00001234 + k), "label copy20");
    }
    }
    // Loop value (h3, h5) painted 0xc4ff + +0x08 = 0x28.
    { static const int ks[] = {3, 5};
    for (int k : ks) {
        uint32_t* h = g_handles[k];
        CHECK(W(h, 0x30) == ((0x12345678 & 0xff000000u) | c4), "value30");
        CHECK(W(h, 0x38) == ((0x23456789 & 0xff000000u) | c4), "value38");
        CHECK(W(h, 0x40) == ((0x34567890 & 0xff000000u) | c4), "value40");
        CHECK(W(h, 0x48) == ((0x45678901 & 0xff000000u) | c4), "value48");
        CHECK(W(h, 8) == 0x28, "value +0x08 == 0x28");
        CHECK(W(h, 0x54) == (uint32_t)(0x00001234 + k), "value copy20");
    }
    }

    if (failures == 0) std::printf("entry_pause_menu_sound: PASS\n");
    return failures;
}
