// Locks the entryPauseMenuMain (0x1eaba9) port against the disassembly.
//
// entryPauseMenuMain (195 instructions, 0x1eaba8-0x1eae54) is the pause "Main"
// menu entry. Locked (decompile + disassembly verified):
//   - the 50-slot cancel loop (pauseSpm + 4*i, i = 1..50);
//   - the item loop: EXACTLY 6 iterations (r9 = 0..5) in every count path ->
//     12 sprites: label i and value i both at handle base + 4 + i*4 /
//     + 0x20 + i*4, both using texId table word 1 + i;
//   - the position (vmla.i32 lanes, 32-bit wrap): posLo = 38 - 10*r9,
//     posHi = 406 + 38*r9, stored at posBase + 0x68 / + 0x6c (last store r9=5);
//   - the label paint (the loop colour 0x00769047 over the masked low 24 bits
//     of +0x30/0x38/0x40/0x48; the high words untouched; +0x54 = +0x20) and
//     the value paint (0xc4ff the same way; +0x08 = 0x28);
//   - special paint A (count == 3 -> labels 3,5; count in {1,2} -> labels
//     3,4,5): low words = (orig & 0xff000000) | 0x00404080, high words = orig;
//   - special paint B (count > 2, != 3, r9 == 5, and the 0x201814 result at
//     +0x48 == 1, label 5): ALL eight colour words = orig & 0xff000000, the
//     four low words additionally | 0x00404080.

#include "graphics/entry_pause_menu_main.h"
#include <cstdint>
#include <cstdio>

using namespace dgf;

namespace {

static int failures = 0;
#define CHECK(cond, msg) \
    do { if (!(cond)) { std::printf("FAIL: %s (line %d)\n", (msg), __LINE__); ++failures; } } while (0)

// One fixture sprite buffer per entrySprite call (0x60 bytes = 24 words; the
// paints touch up to +0x58).
static uint32_t spriteBuf[24][24];
static int g_entryCount = 0;
static int g_entryWin[24];
static int g_entryTex[24];
static uint32_t g_lastTexId = 0;
static uint32_t g_txdCell = 0;

void* fakeGetHead(void*, int texId) { g_lastTexId = static_cast<uint32_t>(texId); return &g_txdCell; }

uint32_t* fakeEntrySprite(int win, void*, uint32_t* pos) {
    (void)pos;
    if (g_entryCount < 24) {
        g_entryWin[g_entryCount] = win;
        g_entryTex[g_entryCount] = static_cast<int>(g_lastTexId);
    }
    const int idx = g_entryCount < 24 ? g_entryCount : 23;
    ++g_entryCount;
    return &spriteBuf[idx][0];
}

// Pre-set every sprite buffer word so the mask/OR behaviour is observable.
static void presetSprites(uint32_t val) {
    for (int s = 0; s < 24; ++s) for (int w = 0; w < 24; ++w) spriteBuf[s][w] = val;
}

// The cancel loop fixture: 51 slot headers.
static uint32_t slotBuf[51];
static int g_cancelCalls = 0;
void fakeCancel(void*) { ++g_cancelCalls; }

static uint32_t g_count = 0;  // the 0x1c3d50 result: the item count.
uint32_t* fakeResult() { return &g_count; }

static uint32_t g_option[16]; // the 0x201814 result fixture.
static int g_optionCalls = 0;
uint32_t* fakeOptionCounted() { ++g_optionCalls; return g_option; }

static uint32_t texTbl[8];
static uint32_t posBuf[32];
static uint32_t esPosBuf[8];
static uint32_t gamespmanCell = 0;
static uint32_t handleBuf[32];

void bindAll() {
    using namespace pause_menu_main_detail;
    bindCancelSprite(fakeCancel);
    bindGetTxmDatHead(fakeGetHead);
    bindEntrySprite(fakeEntrySprite);
    bindResult(fakeResult);
    bindOptionData(fakeOptionCounted);
    p_pauseSpm = slotBuf;
    p_texTbl = texTbl;
    p_posBase = posBuf;
    p_esPos = esPosBuf;
    p_gamespman = reinterpret_cast<void**>(&gamespmanCell);
    p_handleBase = handleBuf;
    loopColorLo = 0x00769047u;
    loopColorHi = 0;
    posBaseLo = 0x196u; posBaseHi = 0x78u;
    posStepLo = 0xfffffff6u; posStepHi = 0x26u;
    paintColorLo = 0x00404080u;
    paintColorHi = 0;
}

// The standard label paint of fixture word `orig`: (orig & 0xff000000) | 0x769047.
static uint32_t labelLow(uint32_t orig) { return (orig & 0xff000000u) | 0x00769047u; }
// The standard value paint: (orig & 0xff000000) | 0xc4ff.
static uint32_t valueLow(uint32_t orig) { return (orig & 0xff000000u) | 0x0000c4ffu; }
// Paint A net: (orig & 0xff000000) | 0x404080.
static uint32_t paintALow(uint32_t orig) { return (orig & 0xff000000u) | 0x00404080u; }
// Paint B net: low = (orig & 0xff000000) | 0x404080; high = orig & 0xff000000.
static uint32_t paintBLow(uint32_t orig) { return (orig & 0xff000000u) | 0x00404080u; }
static uint32_t paintBHi(uint32_t orig) { return orig & 0xff000000u; }

} // namespace

int main() {
    bindAll();
    for (int i = 0; i < 8; ++i) texTbl[i] = 0x10u + i;

    const uint32_t ORIG = 0x12345678u;

    // --- Scenario 1: count = 5 (> 2, != 3), option gate OFF. ---------------
    for (int i = 1; i <= 50; ++i) slotBuf[i] = 0xdeadbeefu;
    slotBuf[3] = 0;
    slotBuf[7] = 0;
    for (int w = 0; w < 32; ++w) handleBuf[w] = 0;
    for (int w = 0; w < 32; ++w) posBuf[w] = 0;
    presetSprites(ORIG);
    g_cancelCalls = 0;
    g_entryCount = 0;
    g_optionCalls = 0;
    g_option[0x48 >> 2] = 2; // the gate is OFF.
    g_count = 5;
    impl_entryPauseMenuMain();

    CHECK(g_entryCount == 12, "12 sprites (6 labels + 6 values)");
    for (int i = 0; i < 12; ++i) CHECK(g_entryWin[i] == 0, "entrySprite win 0");
    for (int i = 0; i < 6; ++i) {
        CHECK(g_entryTex[2 * i] == 0x11 + i, "label texId = 0x11 + i");
        CHECK(g_entryTex[2 * i + 1] == 0x11 + i, "value texId = the label's texId");
    }
    for (int i = 0; i < 6; ++i) {
        CHECK(handleBuf[1 + i] == static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&spriteBuf[2 * i][0])),
              "label handle at base+4+i*4");
        CHECK(handleBuf[8 + i] == static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&spriteBuf[2 * i + 1][0])),
              "value handle at base+0x20+i*4");
    }
    // The position: the last store (r9 = 5).
    CHECK(posBuf[0x68 >> 2] == 0x164u, "posLo = 406 - 10*5 (last store)");
    CHECK(posBuf[0x6c >> 2] == 0x136u, "posHi = 120 + 38*5 (last store)");
    // The option gate is consulted once (r9 == 5) but OFF: no paint B.
    CHECK(g_optionCalls == 1, "the option gate is checked once (r9==5)");
    // The standard label paint.
    for (int i = 0; i < 6; ++i) {
        const uint32_t* h = &spriteBuf[2 * i][0];
        CHECK(h[0x30 >> 2] == labelLow(ORIG), "label +0x30 painted loop colour");
        CHECK(h[0x38 >> 2] == labelLow(ORIG), "label +0x38 painted loop colour");
        CHECK(h[0x40 >> 2] == labelLow(ORIG), "label +0x40 painted loop colour");
        CHECK(h[0x48 >> 2] == labelLow(ORIG), "label +0x48 painted loop colour");
        CHECK(h[0x34 >> 2] == ORIG, "label +0x34 untouched");
        CHECK(h[0x54 >> 2] == h[0x20 >> 2], "label +0x54 = +0x20");
        CHECK(h[0x08 >> 2] == ORIG, "label +0x08 untouched");
    }
    // The standard value paint.
    for (int i = 0; i < 6; ++i) {
        const uint32_t* h = &spriteBuf[2 * i + 1][0];
        CHECK(h[0x30 >> 2] == valueLow(ORIG), "value +0x30 painted 0xc4ff");
        CHECK(h[0x38 >> 2] == valueLow(ORIG), "value +0x38 painted 0xc4ff");
        CHECK(h[0x40 >> 2] == valueLow(ORIG), "value +0x40 painted 0xc4ff");
        CHECK(h[0x48 >> 2] == valueLow(ORIG), "value +0x48 painted 0xc4ff");
        CHECK(h[0x3c >> 2] == ORIG, "value +0x3c untouched");
        CHECK(h[0x54 >> 2] == h[0x20 >> 2], "value +0x54 = +0x20");
        CHECK(h[0x08 >> 2] == 0x28, "value +0x08 = 0x28");
    }

    // --- Scenario 2: count = 3 -> paint A on labels 3 and 5. ---------------
    for (int w = 0; w < 32; ++w) handleBuf[w] = 0;
    presetSprites(ORIG);
    g_entryCount = 0;
    g_optionCalls = 0;
    g_count = 3;
    impl_entryPauseMenuMain();
    CHECK(g_entryCount == 12, "count=3 -> 12 sprites");
    CHECK(g_optionCalls == 0, "count=3 never checks the option gate");
    for (int i = 0; i < 6; ++i) {
        const uint32_t* h = &spriteBuf[2 * i][0];
        const bool paintedA = (i == 3 || i == 5);
        const uint32_t expect = paintedA ? paintALow(ORIG) : labelLow(ORIG);
        CHECK(h[0x30 >> 2] == expect, "label +0x30 (paint A on 3,5)");
        CHECK(h[0x48 >> 2] == expect, "label +0x48 (paint A on 3,5)");
        CHECK(h[0x34 >> 2] == ORIG, "label +0x34 untouched (paint A high word)");
    }

    // --- Scenario 3: count = 2 (<= 2) -> paint A on labels 3,4,5. ----------
    presetSprites(ORIG);
    g_entryCount = 0;
    g_count = 2;
    impl_entryPauseMenuMain();
    CHECK(g_entryCount == 12, "count=2 -> 12 sprites");
    for (int i = 0; i < 6; ++i) {
        const uint32_t* h = &spriteBuf[2 * i][0];
        const bool paintedA = (i >= 3);
        const uint32_t expect = paintedA ? paintALow(ORIG) : labelLow(ORIG);
        CHECK(h[0x30 >> 2] == expect, "label +0x30 (paint A on 3,4,5)");
    }

    // --- Scenario 4: count = 1 (<= 2) -> paint A on labels 3,4,5 too. ------
    presetSprites(ORIG);
    g_entryCount = 0;
    g_count = 1;
    impl_entryPauseMenuMain();
    CHECK(g_entryCount == 12, "count=1 -> 12 sprites");
    for (int i = 0; i < 6; ++i) {
        const uint32_t* h = &spriteBuf[2 * i][0];
        const bool paintedA = (i >= 3);
        const uint32_t expect = paintedA ? paintALow(ORIG) : labelLow(ORIG);
        CHECK(h[0x30 >> 2] == expect, "label +0x30 (count=1, paint A on 3,4,5)");
    }

    // --- Scenario 5: count = 0 (wraps to the count>2 branch). --------------
    presetSprites(ORIG);
    g_entryCount = 0;
    g_optionCalls = 0;
    g_option[0x48 >> 2] = 1; // the gate is ON.
    g_count = 0;
    impl_entryPauseMenuMain();
    CHECK(g_entryCount == 12, "count=0 -> 12 sprites");
    CHECK(g_optionCalls == 1, "count=0 goes through the count>2 branch (gate checked)");
    // Paint B on label 5 (the gate is ON).
    {
        const uint32_t* h = &spriteBuf[10][0];
        CHECK(h[0x30 >> 2] == paintBLow(ORIG), "label5 +0x30 paint B");
        CHECK(h[0x34 >> 2] == paintBHi(ORIG), "label5 +0x34 paint B (high masked)");
        CHECK(h[0x38 >> 2] == paintBLow(ORIG), "label5 +0x38 paint B");
        CHECK(h[0x3c >> 2] == paintBHi(ORIG), "label5 +0x3c paint B");
        CHECK(h[0x40 >> 2] == paintBLow(ORIG), "label5 +0x40 paint B");
        CHECK(h[0x44 >> 2] == paintBHi(ORIG), "label5 +0x44 paint B");
        CHECK(h[0x48 >> 2] == paintBLow(ORIG), "label5 +0x48 paint B");
        CHECK(h[0x4c >> 2] == paintBHi(ORIG), "label5 +0x4c paint B");
        // The other labels are the standard paint.
        const uint32_t* h0 = &spriteBuf[0][0];
        CHECK(h0[0x30 >> 2] == labelLow(ORIG), "label0 standard paint");
        CHECK(h0[0x34 >> 2] == ORIG, "label0 high word untouched");
    }

    // --- Scenario 6: count = 5 with the gate ON -> paint B on label 5. -----
    presetSprites(ORIG);
    g_entryCount = 0;
    g_option[0x48 >> 2] = 1;
    g_count = 5;
    impl_entryPauseMenuMain();
    {
        const uint32_t* h = &spriteBuf[10][0];
        CHECK(h[0x30 >> 2] == paintBLow(ORIG), "label5 +0x30 paint B (count=5)");
        CHECK(h[0x4c >> 2] == paintBHi(ORIG), "label5 +0x4c paint B (count=5)");
        const uint32_t* h3 = &spriteBuf[6][0];
        CHECK(h3[0x30 >> 2] == labelLow(ORIG), "label3 standard (no paint A for count=5)");
    }

    std::printf("entryPauseMenuMain test: %s (%d failures)\n", failures ? "FAILED" : "PASS", failures);
    return failures;
}
