// gfx_sunflare_test.cpp — SunFlare family port tests: readSunFlare /
// FreeSunFlare / InitSunFlare / EndSunFlare + DispSunFlare's per-frame driver
// (SunflgDispInf zone walk, fixed-point alpha ramp, low-pass trace,
// sun-polygon colour update, sprite hide/show). Pure state-machine work — no
// GL/audio device involved, so the tests run in any build (DGF_NO_RENDER
// included).

#include "../src/gamelogic/game_loop.h"
#include "../src/render/sun_flare.h"
#include "../src/gamelogic/native_ports.h"  // the original-named entry points
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace dgf;

static int g_checks = 0;
static void check(bool cond, const char* what) {
    g_checks++;
    if (!cond) {
        std::printf("[FAIL] %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}

static void resetFlare() {
    for (auto& o : fla::g_objPool) o = fla::FObj{};
    std::fill(std::begin(fla::g_objArr), std::end(fla::g_objArr), nullptr);
    fla::g_objCount = 0;
    fla::g_flareObjMax = 0;
    fla::g_flarePdb = nullptr;
    fla::g_sunFlareTbl = nullptr;
    fla::g_flareMax = 0;
    std::fill(std::begin(fla::g_sunPos), std::end(fla::g_sunPos), 0);
    fla::g_flareTrig = 0;
    fla::g_flareAlpha = 0;
    fla::g_flareAlphaTrace = 0;
    fla::g_flarDispFlg = 0;
    fla::g_flareFlg = 0;
    fla::g_saveViewType = 0xffffffff;
    fla::g_sunflgDispInf = nullptr;
    fla::g_topSunflgAddr = nullptr;
    fla::g_initFlareTexture = 0;
    fla::g_viewIdxOffset = 0;
    std::fill(std::begin(fla::g_sunPolyColor), std::end(fla::g_sunPolyColor), 0);
    fla::g_sunPolyToken = 0;
    fla::g_flareTexList = nullptr;
    fla::g_flareTexCount = 0;
    fla::g_flareZoneHeadSel = 0;
    fla::g_flareZoneHead = nullptr;
    std::fill(std::begin(fla::g_flareGameScale), std::end(fla::g_flareGameScale), 0);
    std::fill(std::begin(fla::g_flareDalTex), std::end(fla::g_flareDalTex), 0);
    fla::g_flareWin = 0;
    for (auto& row : fla::g_flareSpriteAttr)
        std::fill(std::begin(row), std::end(row), 0);
    if (auto* gs = nativeGameSession()) {
        gs->flarePdbctl = nullptr;
        gs->flareOn = 0;
        gs->lightAlpha = 0;
        gs->gameCondition = 0;
        gs->userViewType = 0;
        gs->mainRailTagID = 0;
        gs->train.runDir = 1;
        gs->diagramIndex = 0;
    }
}

// ── DAL model-command capture (the g_flareDalSubmit seam) ──────────────────
static int            g_capturedCmds = 0;
static fla::FlareDalCmd g_lastCmd{};
static void captureDalCmd(const fla::FlareDalCmd& c) {
    g_capturedCmds++;
    g_lastCmd = c;
}
// ── Quad-word emission capture (the g_flareQuadSubmit seam) ───────────────
static int             g_capturedQuads = 0;
static fla::FlareQuadCmd g_capturedQuad[4]{};
static void captureQuadCmd(const fla::FlareQuadCmd& c) {
    g_capturedQuads++;
    if (c.slotIdx < 4) g_capturedQuad[c.slotIdx] = c;
}

int main() {
    GameState state;
    GameLoop loop(state);   // registers nativeGameSession
    auto* gs = nativeGameSession();
    if (!gs) { std::printf("no game session\n"); return 1; }

    // ── Fixed-point alpha ramp invariants ──────────────────────────────────
    // The ramp's else-branch (B - 0x10 < 0x1a4, i.e. B < 0x1b4) always yields
    // 0x80 regardless of A/C — a formula-independent anchor.
    check(fla::flareAlphaRamp(0, 0, 0) == 0x80, "alpha ramp: B<0x1b4 -> 0x80");
    check(fla::flareAlphaRamp(100, 0, 0) == 0x80, "alpha ramp: A=100,B=0 -> 0x80");
    check(fla::flareAlphaRamp(0, 0x100, 0) == 0x80, "alpha ramp: A=0,B=0x100 -> 0x80");
    // The output is always clamped to [0, 0x80] over a wide input sweep.
    bool inRange = true;
    for (int a = -0x100; a <= 0x300; ++a)
        for (int b = -0x100; b <= 0x300; ++b) {
            int v = fla::flareAlphaRamp(a, b, 0);
            if (v < 0 || v > 0x80) { inRange = false; break; }
        }
    check(inRange, "alpha ramp: output always in [0, 0x80]");
    // Determinism: the same inputs always give the same output.
    check(fla::flareAlphaRamp(0x1f0, 0x240, 0) == fla::flareAlphaRamp(0x1f0, 0x240, 0),
          "alpha ramp: deterministic");

    // ── State machine: no-data (headless) path ─────────────────────────────
    resetFlare();
    readSunFlare();
    check(gs->flarePdbctl == nullptr,
          "readSunFlare: PDB seam null -> flarePdbctl mirror null");
    InitSunFlare();
    check(fla::g_flareFlg == 1, "InitSunFlare: FlareFlg latched 1");
    check(gs->flareOn == 1, "InitSunFlare: flareOn mirror 1");
    check(gs->lightAlpha == 0, "InitSunFlare: lightAlpha 0");
    check(fla::g_flareObjMax == 0, "InitSunFlare: no descriptors -> 0 objects");
    check(fla::g_flareMax == 0, "InitSunFlare: no table -> 0 entries");
    check(fla::g_flareAlphaTrace == 0, "InitSunFlare: alpha trace 0");
    check(fla::g_saveViewType == 0xffffffff, "InitSunFlare: saveViewType sentinel");

    // Per-frame driver: runs, keeps alpha 0 (no objects/zone), hides sprites.
    gs->gameCondition = 0;        // bit-16 clear -> gate pass
    gs->userViewType = 0;
    gs->mainRailTagID = 0;
    DispSunFlare();
    check(fla::g_flareAlpha == 0, "DispSunFlare: no trigger -> alpha 0");
    check(fla::g_flareAlphaTrace == 0, "DispSunFlare: trace stays 0");

    EndSunFlare();
    check(fla::g_flareFlg == 0, "EndSunFlare: FlareFlg cleared 0");
    check(gs->flareOn == 0, "EndSunFlare: flareOn mirror 0");
    FreeSunFlare();
    check(gs->flarePdbctl == nullptr, "FreeSunFlare: flarePdbctl mirror null");

    // ── Zone walk: a crafted SunflgDispInf list ────────────────────────────
    resetFlare();
    // 2-word nodes {trigger, railTag}; a node whose trigger == -1 terminates.
    const int kZone[] = { 1, 0x100, 0, 0x200, -1, 0 };
    fla::g_flarePdb = reinterpret_cast<void*>(0xdead0001u);   // non-null PDB seam
    fla::g_flareZoneHead = kZone;
    fla::g_flareFlg = 1;
    fla::g_saveViewType = 0xffffffff;   // force the view-change branch
    gs->userViewType = 1;               // non-sentinel -> view-change branch
    gs->mainRailTagID = 0x100;          // matches node 0's railTag
    gs->train.runDir = 1;               // forward
    gs->gameCondition = 0;              // gate pass
    gs->diagramIndex = 0;
    DispSunFlare();
    check(fla::g_flareTrig == 1, "zone walk: railTag 0x100 -> FlareTrig 1");
    check(fla::g_sunflgDispInf == kZone, "zone walk: cursor latched to head node");

    // ── 16.16 fixed-point packing (the sprite quad words) ──────────────────
    check(fla::floatTo1616(0.0f) == 0,       "16.16: 0.0 -> 0");
    check(fla::floatTo1616(1.0f) == 65536,   "16.16: 1.0 -> 65536");
    check(fla::floatTo1616(0.5f) == 32768,   "16.16: 0.5 -> 32768");
    check(fla::floatTo1616(-1.0f) == -65536, "16.16: -1.0 -> -65536");
    check(fla::floatTo1616(2.5f) == 163840,  "16.16: 2.5 -> 163840");

    // ── Entry-count rule: 0x30-byte entries while entry[0] >= 0 ────────────
    resetFlare();
    {
        int tbl[0x28] = {};
        tbl[0]    = 0;    // entry 0 count (>= 0)
        tbl[0xc]  = 0;    // entry 1 count (>= 0)
        tbl[0x18] = 0;    // entry 2 count (>= 0)
        tbl[0x24] = -1;   // terminator (< 0)
        fla::g_sunFlareTbl = tbl;
        InitSunFlare();
        check(fla::g_flareMax == 3, "entry count: 3 valid entries -> FlareMax 3");
    }
    resetFlare();

    // ── Callback capture: the DAL model-command emission ────────────────────
    resetFlare();
    {
        int tbl[0x18] = {};
        tbl[0]   = 1;    // entry 0 count (>= 0)
        tbl[6]   = 2;    // desc 0 pdb model idx (type 2)
        tbl[7]   = 0;    // desc 1 (zero -> break)
        tbl[0xc] = -1;   // terminator
        fla::g_sunFlareTbl = tbl;
        fla::g_flarePdb = reinterpret_cast<void*>(0xdead0002u);  // non-null PDB
        fla::g_flareDalTex[2] = 0xabc;   // the texture token for type 2
        fla::g_flareWin = 0x77;
        g_capturedCmds = 0;
        fla::g_flareDalSubmit = captureDalCmd;
        InitSunFlare();
        check(g_capturedCmds == 1,         "callback: one DAL cmd for one object");
        check(g_lastCmd.texnum == 0xabc,   "callback: texnum = per-type token");
        check(g_lastCmd.win == 0x77,       "callback: win = flare source win");
        check(g_lastCmd.pos[0] == 0.0f,    "callback: pos 0 (pre trans-abs)");
        check(g_lastCmd.color[3] == 0.0f,  "callback: alpha 0 (desc alpha 0)");
        fla::g_flareDalSubmit = nullptr;   // reset the seam
    }
    resetFlare();

    // ── Init→Disp: the zero-handle path ────────────────────────────────────
    // Init creates the sprites and stores the handles in the entry (words
    // 8..11). Disp reads the handles and emits the quad words (4 slots).
    // This verifies that the Init→Disp path is consistent (the rec[1]
    // selector and the handle storage agree).
    resetFlare();
    {
        int tbl[0x18] = {};
        tbl[0]   = 0;    // entry 0 count (>= 0)
        tbl[1]   = 0;    // entry[1] selector: 0 = 4 sprites
        tbl[6]   = 2;    // desc 0 pdb model idx (type 2)
        tbl[7]   = 0;    // desc 1 (zero -> break)
        // words 8..11 start zero; Init should fill them.
        tbl[0xc] = -1;   // terminator
        fla::g_sunFlareTbl = tbl;
        fla::g_flarePdb = reinterpret_cast<void*>(0xdead0003u);  // non-null PDB
        fla::g_flareDalTex[2] = 0xabc;   // the texture token for type 2
        fla::g_flareWin = 0x77;
        g_capturedCmds = 0;
        fla::g_flareDalSubmit = captureDalCmd;
        InitSunFlare();
        check(fla::g_flareMax == 1,        "init->disp: FlareMax 1");
        check(tbl[8] != 0,                 "init->disp: handle 0 stored (nonzero)");
        check(tbl[9] != 0,                 "init->disp: handle 1 stored (nonzero)");
        check(tbl[10] != 0,                "init->disp: handle 2 stored (nonzero)");
        check(tbl[11] != 0,                "init->disp: handle 3 stored (nonzero)");
        // Set up the flare state (A, B, etc.) and run the per-frame driver.
        fla::g_objArr[0] = &fla::g_objPool[0];
        fla::g_objPool[0].b0 = 0x268;
        fla::g_objPool[0].b4 = 0x1b4;
        fla::g_objPool[0].b8 = 0;
        fla::g_flareObjMax = 1;
        fla::g_flareFlg = 1;
        fla::g_flarDispFlg = 1;
        fla::g_flareTrig = 1;
        fla::g_saveViewType = 0;        // no view change
        gs->userViewType = 0;
        gs->gameCondition = 0;          // gate pass
        g_capturedQuads = 0;
        fla::g_flareQuadSubmit = captureQuadCmd;
        DispSunFlare();
        check(g_capturedQuads == 4,      "init->disp: 4 slots emitted");
        fla::g_flareDalSubmit = nullptr;   // reset the seams
        fla::g_flareQuadSubmit = nullptr;
    }
    resetFlare();

    // ── One full sunFlareStep on a pinned state -> expected quad words ─────
    // A=0x268,B=0x1b4: ramp=0x80, trace=(0x80*4)/10=51.
    // SunPoly: r8_5=|0x268-0x13c|=300, r3_14=|0x1b4-0xe2|=210, r9_3=(300*210)/210=300,
    // r8_6=300^2+300^2=180000 (<0x32000=204800),
    // r8_10=51*(204800-180000)*0x18/0x32000=148, r8s=(148+0x7f)>>7=2,
    // r8_13=2<<24=0x02000000 -> the four SunPoly colour words all = 0x02000000.
    // Quad words: fVar19=51*0.8=40.8, scaledZ=(int)(40.8*1)=40, vZ=40<<0x18=0x28000000;
    // slot 0/2 (even): lo=0x28000000|0x30000|0x200=0x28030200 (sy<<0x10|sx<<8),
    // slot 1/3 (odd): lo=0x28000000|0x300|0x20000=0x28020300 (sy<<8|sx<<0x10); hi=0.
    // posOffX=(-600*50)/100+600=300, posOffY=(50*-420)/100+420=210.
    resetFlare();
    {
        int tbl[0x18] = {};
        tbl[0]   = 0;    // record 0: [0] entry-count (>= 0)
        tbl[1]   = 0;    // record 0: [1] selector: 0 = 4 sprites
        tbl[2]   = 50;   // record 0: the size factor
        tbl[4]   = 1;    // record 0: the z
        tbl[5]   = 0;    // record 0: the flag
        tbl[6]   = 2;    // record 0: the x
        tbl[7]   = 3;    // record 0: the y
        tbl[8]   = 1;    // record 0: 1st sprite handle (nonzero)
        tbl[9]   = 1;    // record 0: 2nd sprite handle (nonzero)
        tbl[10]  = 1;    // record 0: 3rd sprite handle (nonzero)
        tbl[11]  = 1;    // record 0: 4th sprite handle (nonzero)
        tbl[0xc] = -1;   // record 1: terminator (< 0)
        fla::g_sunFlareTbl = tbl;
        fla::g_flareMax = 1;   // one valid record

        fla::g_objArr[0] = &fla::g_objPool[0];
        fla::g_objPool[0].b0 = 0x268;
        fla::g_objPool[0].b4 = 0x1b4;
        fla::g_objPool[0].b8 = 0;
        fla::g_flareObjMax = 1;
        fla::g_flareFlg = 1;
        fla::g_flarDispFlg = 1;
        fla::g_flareTrig = 1;
        fla::g_saveViewType = 0;        // no view change
        gs->userViewType = 0;
        gs->gameCondition = 0;          // gate pass
        g_capturedQuads = 0;
        fla::g_flareQuadSubmit = captureQuadCmd;
        DispSunFlare();
        check(g_capturedQuads == 4,                       "quad: 4 slots emitted");
        check(g_capturedQuad[0].w[0] == 0x28030200u,      "quad: slot 0 lo (sy<<0x10|sx<<8)");
        check(g_capturedQuad[0].w[1] == 0u,               "quad: slot 0 hi = 0");
        check(g_capturedQuad[1].w[0] == 0x28020300u,      "quad: slot 1 lo (sy<<8|sx<<0x10)");
        check(g_capturedQuad[1].w[1] == 0u,               "quad: slot 1 hi = 0");
        check(g_capturedQuad[2].w[0] == 0x28030200u,      "quad: slot 2 lo (= slot 0)");
        check(g_capturedQuad[3].w[0] == 0x28020300u,      "quad: slot 3 lo (= slot 1)");
        check(g_capturedQuad[0].posOffX == 300,           "quad: posOffX = 300");
        check(g_capturedQuad[0].posOffY == 210,           "quad: posOffY = 210");
        check(fla::g_flareAlpha == 0x80,                  "quad: alpha 0x80");
        check(fla::g_flareAlphaTrace == 51,               "quad: low-pass trace 51");
        check(fla::g_sunPolyColor[0x1c/4] == 0x02000000u, "quad: pc1c = 0x02000000");
        check(fla::g_sunPolyColor[0x28/4] == 0x02000000u, "quad: pc28 = 0x02000000");
        check(fla::g_sunPolyColor[0x34/4] == 0x02000000u, "quad: pc34 = 0x02000000");
        check(fla::g_sunPolyColor[0x40/4] == 0x02000000u, "quad: pc40 = 0x02000000");
        fla::g_flareQuadSubmit = nullptr;   // reset the seam
    }

    std::printf("gfx_sunflare_test: %d checks passed\n", g_checks);
    return 0;
}
