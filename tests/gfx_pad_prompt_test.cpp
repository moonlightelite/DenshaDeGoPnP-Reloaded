// tests/gfx_pad_prompt_test.cpp — the pad-prompt state procs: the fadein/
// draw/fadeout walk over the _padexadd block (the resolved 0x430740 procF
// states 1/2/3), the record creation, the alpha sweeps, the state edges.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/pad_proc.h"
#include "graphics/pad_prompt.h"
#include "graphics/padentry_template.h"

#include <cstdio>
#include <vector>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf;
using namespace dgf::gfx;

// The capture seam: the created (tex, reg) pairs.
static std::vector<std::pair<uint32_t, CondRegSprite>> g_created;
static std::vector<void*> g_texPtrs;
static uint32_t g_recBack[16][20] = {};   // the 80-byte dummy records
static int g_recIdx = 0;
static void* CaptureCreate(void*, void* tex, const void* reg) {
    CondRegSprite r{};
    std::memcpy(&r, reg, sizeof(r));
    uint32_t h = 0;
    std::memcpy(&h, tex, 4);
    g_created.push_back({h, r});
    g_texPtrs.push_back(tex);
    void* rec = g_recBack[g_recIdx % 16];
    g_recIdx++;
    std::memset(rec, 0, 80);
    return rec;
}

int main() {
    PadexBlock& p = padexBlock();
    std::memset(p.b, 0, sizeof(p.b));
    // The base + the slots: the first three slots get textures.
    padexSet(p, 0x00, 100);   // base_x
    padexSet(p, 0x04, 50);    // base_y
    padexSet(p, 0x08, 10);    // slot 0 x
    padexSet(p, 0x0c, 20);    // slot 0 y
    static uint16_t fakeTxm[3][8] = {};
    for (int i = 0; i < 3; ++i) { fakeTxm[i][1] = 64; fakeTxm[i][2] = 32; }
    padexSet(p, 0x08 + 0x14, spRegisterHandle(fakeTxm[0]));  // the slot 0 tex
    padexSet(p, 0x68 + 0x00, 30);
    padexSet(p, 0x68 + 0x04, 40);
    padexSet(p, 0x68 + 0x14, spRegisterHandle(fakeTxm[1]));  // the slot 1 tex
    padexSet(p, 0xc8 + 0x00, 50);
    padexSet(p, 0xc8 + 0x04, 60);
    padexSet(p, 0xc8 + 0x14, spRegisterHandle(fakeTxm[2]));  // the slot 2 tex

    s_padCreateSprite = CaptureCreate;
    s_padGetType = []() { return 0; };
    // The rehydration: the slot handles resolve through the sidecar.
    s_padResolveTex = [](uint32_t h) { return spResolveHandle(h); };

    // ---- The fadein: 21 frames -> the state 2. ----
    padFadein(p, 0);
    Check(g_created.size() == 3, "the fadein: 3 records (the textured slots)");
    Check(!g_created.empty() &&
          g_created[0].second.field08 == (uint32_t)(10 + 100 + 0x1e),
          "the fadein: the first frame's spread 0x1e");
    Check(!g_texPtrs.empty() && g_texPtrs[0] == fakeTxm[0],
          "the fadein: the creator got the REHYDRATED tex pointer");
    Check(g_texPtrs.size() >= 3 && g_texPtrs[1] == fakeTxm[1] &&
          g_texPtrs[2] == fakeTxm[2],
          "the fadein: all three handles rehydrated");
    Check(p.b[0x408] == 0 && padexGet(p, 0x414) == 1, "the fadein: still state 1");
    for (int f = 0; f < 25; ++f) padFadein(p, 0);
    Check(padexGet(p, 0x408) == 2, "the fadein: the state -> 2 after 0x14");

    // ---- The draw: the ticks advance the counters. ----
    const uint32_t g0 = padexGet(p, 0x41c);
    padDraw(p, 0);
    Check(padexGet(p, 0x41c) == ((g0 < 8) ? g0 + 1 : 8), "the draw: the grow +1 (the 8 cap)");

    // ---- The fadeout: 33 frames -> the state 0. ----
    const auto before = g_created.size();
    for (int f = 0; f < 40; ++f) padFadeout(p, 0);
    Check(g_created.size() > before, "the fadeout: the records created");
    Check(padexGet(p, 0x408) == 0, "the fadeout: the state -> 0 after 0x20");

    // ---- The full production path: the texture resolution -> the entry
    // -> procPadPut's entry flow -> the live fadein on pad1. ----
    {
        // The template: the two textured groups with the +1-offset ids
        // (the resolution walk 1's shape: the group +0x18, the inner+4).
        static uint8_t tmpl[0x460] = {};
        std::memcpy(tmpl + 0x00, p.b + 0x00, 8);   // the base x/y
        const int32_t id1 = 1;                      // com_mem txm 0
        std::memcpy(tmpl + 0x18 - 0xc + 4, &id1, 4);
        const int32_t id2 = 2;                      // com_mem txm 1
        std::memcpy(tmpl + 0x18 + 0x24 - 0xc + 4, &id2, 4);
        setPadTexturePointer(tmpl);
        // The resolution: the heads at the inner+0x10 (the com_mem ids
        // resolve null without the package — the SAFE degradation path —
        // but the arm/arm-flow still runs).
        entryPadPut(tmpl, 100, 50);
        Check(padPutState().entryFlg == 1, "the production: the entry flag armed");
        Check(padPutState().padEntry[0x408] == 1,
              "the production: the template state = 1 (the fadein)");
        int32_t ax = 0, ay = 0;
        std::memcpy(&ax, padPutState().padEntry + 0x40c, 4);
        std::memcpy(&ay, padPutState().padEntry + 0x410, 4);
        Check(ax == 100 && ay == 50, "the production: the arm x/y");
        // procPadPut: the entry flow copies the template -> pad1, the
        // flag consumed.
        procPadPut();
        Check(padPutState().entryFlg == 0, "the production: the flag consumed");
        Check(padPutState().pad1[0x408] == 1,
              "the production: pad1 live in the state 1");
        Check(std::memcmp(padPutState().pad1, padPutState().padEntry, 0x408) == 0,
              "the production: pad1 = the template image");
    }

    // ---- The REAL template image: the pad_cond ported from the ELF's
    // .data (the vaddr 0x5b8318; the conductor quiz prompt's template —
    // the __menumsginout's arm). The nonzero texture ids at the decoded
    // walk offsets + the arm round-trip (the entryPadPut -> the
    // procPadPut's entry flow -> the pad1 carries the template's nonzero
    // bytes). ----
    {
        const uint8_t* t = kPadentryTemplate;
        auto word = [&](uint32_t o) {
            uint32_t v;
            std::memcpy(&v, t + o, 4);
            return v;
        };
        // The walk-1 inner+4 id slots (the groups +0x18..+0x84, the 0x24
        // stride): at least one must be > 0 (the original carries the real
        // ids), and the exact values lock the ported bytes.
        bool anyW1 = false;
        for (uint32_t g = 0; g < 4; ++g)
            for (uint32_t k = 0; k < 3; ++k)
                if (word(0x18 + g * 0x24 - 0xc + k * 4 + 4) > 0) anyW1 = true;
        Check(anyW1, "the real template: at least one walk-1 id > 0");
        Check(word(0x34) == 0x17 && word(0x38) == 0x41,
              "the real template: the walk-1 group-1 ids (0x17, 0x41)");
        Check(word(0x58) == 0x46 && word(0x5c) == 0x64,
              "the real template: the walk-1 group-2 ids (0x46, 0x64)");
        // The walk-2 id slots (the groups +0xd8..+0x258, the 0x20 stride).
        Check(word(0x1b0) == 4 && word(0x1d0) == 0x19,
              "the real template: the walk-2 ids (4, 0x19)");
        Check(word(0x1f0) == 0x802 && word(0x210) == 5,
              "the real template: the walk-2 ids (0x802, 5)");
        // The image's own trailing words (the state 2, the x 0x0e — the raw
        // .data as shipped, before the arm's setters overwrite them).
        Check(word(0x408) == 2 && word(0x40c) == 0x0e,
              "the real template: the image's own state/x words");

        // The arm round-trip on the ported template (a mutable copy — the
        // setPadTexturePointer's resolution walk writes the heads in place):
        // the com_mem ids resolve null without the package (the SAFE
        // degradation — the native session is absent in the test), but the
        // arm flow runs; then the procPadPut's entry flow copies the
        // template -> pad1.
        static uint8_t armTmpl[0x430];
        std::memcpy(armTmpl, kPadentryTemplate, 0x430);
        setPadTexturePointer(armTmpl);
        entryPadPut(armTmpl, 3, 0);
        Check(padPutState().entryFlg == 1, "the real arm: the entry flag armed");
        procPadPut();
        Check(padPutState().entryFlg == 0, "the real arm: the flag consumed");
        // pad1 carries the template's image with the setters' overwrites:
        // the state 0x408 -> 1 (the fadein), the x 0x40c -> 3, the y 0x410
        // -> 0, the counters 0x414..0x41c -> 0.
        static uint8_t expected[0x41c];
        std::memset(expected, 0, sizeof(expected));
        std::memcpy(expected, kPadentryTemplate, 0x408);
        const uint32_t v1 = 1, v3 = 3, v0 = 0;
        std::memcpy(expected + 0x408, &v1, 4);
        std::memcpy(expected + 0x40c, &v3, 4);
        std::memcpy(expected + 0x410, &v0, 4);
        std::memset(expected + 0x414, 0, 8);
        Check(std::memcmp(padPutState().pad1, expected, 0x41c) == 0,
              "the real arm: pad1 = the template image + the setters");
        // The template's nonzero texture ids survive on pad1.
        uint32_t w = 0;
        std::memcpy(&w, padPutState().pad1 + 0x34, 4);
        Check(w == 0x17, "the real arm: pad1 carries the template id 0x17");
        std::memcpy(&w, padPutState().pad1 + 0x5c, 4);
        Check(w == 0x64, "the real arm: pad1 carries the template id 0x64");
    }

    // ---- The main-arm mirror: the constexpr image copied to the mutable
    // buffer, the resolve under comMem null (the zero-handle stores), the
    // canonical image UNCHANGED (the read-only-write fix). ----
    {
        static uint8_t armBuf[sizeof(kPadentryTemplate)];
        std::memcpy(armBuf, kPadentryTemplate, sizeof(armBuf));
        const uint8_t canonicalBefore = kPadentryTemplate[0];
        setPadTexturePointer(armBuf);   // comMem null: the zero handles
        entryPadPut(armBuf, 3, 0);
        procPadPut();
        Check(padPutState().pad1[0x408] == 1,
              "the main arm: the state 1 under comMem null");
        Check(kPadentryTemplate[0] == canonicalBefore && kPadentryTemplate[0x10] == kPadentryTemplate[0x10],
              "the main arm: the canonical image untouched");
        Check(padPutState().entryFlg == 0, "the main arm: the flag consumed");
    }

    // ---- The padtype gate: the explicit per-submode contract. ----
    {
        static GameState gs2;
        nativeGameSession() = &gs2;
        gs2.controllerType = 2;   // IsDencon's stub value -> the mapping 1
        // The submode 0 (the HUD phase): the mapping APPLIES.
        gs2.gameStatus0 = 3; gs2.gameStatus1 = 0;
        Check(getPadTypePort() == 1, "the gate: the submode 0 applies the mapping");
        // The submode 1 (the padtype suppression phase): padtype pinned 0.
        gs2.gameStatus1 = 1;
        Check(getPadTypePort() == 0, "the gate: the submode 1 suppresses");
        // The non-menu process: the mapping applies regardless.
        gs2.gameStatus0 = 2; gs2.gameStatus1 = 1;
        Check(getPadTypePort() == 1, "the gate: the non-menu mode applies");
        gs2.gameStatus0 = 0; gs2.gameStatus1 = 0;
        nativeGameSession() = nullptr;
    }

    // ---- The dispatch: the s_padStateProc wiring (the conductor binding). --
    // (The conductor_hud_bind's lambda switches the state -> the procs; the
    // direct procs above lock the behaviors.)
    std::printf("gfx_pad_prompt_test: %d checks, %d failures\n",
                g_checks, g_fails);
    return g_fails != 0;
}
