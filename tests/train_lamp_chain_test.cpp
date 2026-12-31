// train_lamp_chain_test.cpp - the light-slot (lamp glare) node of src/graphics/train_chain.h, trainLampNode: __settrainattr 0x1b259c objTransAbs + _lightscale 0x1b4868 objScaleAbs on the lamp object, its
// parent = the car's body object (__maptrain 0x1b2790), objCalcCoord 0x200ff0, __rendobj's Decompose, DALObjectExecCommand 0x19a454's scaled node, then uMVPMatrix = Mul44_34(Mul44_34(VP, M), L) with the
// lamp list's own L, against the recorded additive draws of the original.
//
// Data: tests/train_lamp_chain_data.h, cut by tools/lane/mk_lamp_chain_data.py from a DGF_TKCHAIN_DUMP of the port (Osaka 32 start, matched phase) and the original's GL ring frame of the same start
// (/code/lane_wt/dsd/orig/o32 frame 1851): the lamp draws (2048-wide atlas, GL_SHORT positions) whose 16 matrix entries the chain reproduces bit for bit. Inputs: VP, the body object's world (3x4), the
// three words objTransAbs gets (lateral, up, along), the _lightscale value, the lamp list law.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/assets/train_model.h"
#include "../src/graphics/train_chain.h"
#include "train_lamp_chain_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

static bool sameBits(uint32_t a, uint32_t b) { return a == b || (((a | b) & 0x7fffffffu) == 0); }   // +0 == -0

#ifdef DGF_SOURCE_DIR
// The additive objects of a car (lamp glare, bre cones: blend SRC_ALPHA / ONE) write no depth in the original (the trace of the Osaka 32 start frame, draws 260 .. 263: depth func 513, mask 0;
// Chuo 13 5070 the same): the renderer's drawCarMesh switches the mask off for the `bre` look and back on after the draw. A source pin, because the pass cannot run headless.
static void sourcePins() {
    std::FILE* f = std::fopen(DGF_SOURCE_DIR "/src/render/gl_renderer.h", "rb");
    CHECK(f != nullptr, "cannot open gl_renderer.h");
    if (!f) return;
    std::string src;
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) src.append(buf, n);
    std::fclose(f);
    const size_t on = src.find("if (lookDraw && look->bre && addDepthMaskOff) { w.addDepthMask(false); additiveMaskOff = true; }");
    const size_t off = src.find("if (additiveMaskOff) w.addDepthMask(true);");
    CHECK(on != std::string::npos && off != std::string::npos && on < off, "drawCarMesh: the additive (bre / lamp) draw switches the depth mask off and restores it");
    CHECK(on == std::string::npos || src.find("if (lookDraw && look->bre && addDepthMaskOff)", on + 1) == std::string::npos, "the depth mask switch exists once");
}
#endif

int main() {
#ifdef DGF_SOURCE_DIR
    sourcePins();
#endif
    // _lightscale 0x1b4868 (literals 0x381408c5 = 3.5294117e-05, 0x37456107 = 1.1764706e-05 read from the binary): 4.0 -> 1.0 over z 15000 .. 99999, the dim lamps 2.0 -> 1.0
    CHECK(dgf::trainLightGlowScale(0, true) == 4.0f && dgf::trainLightGlowScale(14999, true) == 4.0f, "bright lamp scale below z 15000 is 4.0");
    CHECK(dgf::trainLightGlowScale(100000, true) == 1.0f && dgf::trainLightGlowScale(0xffffff, false) == 1.0f, "scale from z 100000 is 1.0");
    CHECK(dgf::trainLightGlowScale(0, false) == 2.0f, "dim lamp scale below z 15000 is 2.0");

    // an axis-aligned body world: the node is diag(s) | body translation + trans (the scale decomposes back to s within float rounding)
    {
        ALMatrix body;
        sceVu0UnitMatrix(body);
        body.m[0][3] = 10.0f; body.m[1][3] = 2.0f; body.m[2][3] = -30.0f;
        const float trans[3] = {0.5f, 1.25f, 9.0f};
        TrainCarNode n;
        trainLampNode(body, trans, 2.5f, n);
        CHECK(n.scaled, "a lamp scaled by 2.5 carries a node scale");
        CHECK(std::fabs(n.M.m[0][0] - 2.5f) < 1e-5f && std::fabs(n.M.m[1][1] - 2.5f) < 1e-5f && std::fabs(n.M.m[2][2] - 2.5f) < 1e-5f, "node columns carry the scale");
        CHECK(n.M.m[0][3] == 10.5f && n.M.m[1][3] == 3.25f && n.M.m[2][3] == -21.0f, "node translation = body translation + trans (%g %g %g)", n.M.m[0][3], n.M.m[1][3], n.M.m[2][3]);
        TrainCarNode u;
        trainLampNode(body, trans, 1.0f, u);
        CHECK(!u.scaled, "a lamp at scale 1.0 is a plain node (objCalcCoord skips ttScaleMatrix)");
    }

    const int n = static_cast<int>(sizeof(kTrainLampChainCases) / sizeof(kTrainLampChainCases[0]));
    int ok = 0;
    for (int i = 0; i < n; ++i) {
        const TrainLampChainCase& c = kTrainLampChainCases[i];
        ALMatrix44 vp;
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 4; ++k) vp.m[r][k] = fb(c.vp[r * 4 + k]);
        ALMatrix body;
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 4; ++k) body.m[r][k] = fb(c.body[r * 4 + k]);
        const float trans[3] = {fb(c.trans[0]), fb(c.trans[1]), fb(c.trans[2])};
        TrainCarNode node;
        trainLampNode(body, trans, fb(c.scale), node);
        ALMatrix L;
        const float off[3] = {fb(c.law[1]), fb(c.law[2]), fb(c.law[3])};
        wallStripModelL(fb(c.law[0]), off, L);
        float mvp[16];
        wallStripMvp(vp, node.M, L, mvp);
        int same = 0;
        for (int k = 0; k < 16; ++k) same += sameBits(bb(mvp[k]), c.expect[k]) ? 1 : 0;
        CHECK(same == 16, "case %d (index count %d, scale %g): %d / 16 uMVPMatrix entries bit-identical to the original's", i, c.count, static_cast<double>(fb(c.scale)), same);
        ok += same == 16 ? 1 : 0;
    }
    std::printf("train lamp chain: %d / %d recorded lamp-glare matrices bit-identical\n", ok, n);
    if (g_fail != 0) { std::printf("%d failure(s)\n", g_fail); return 1; }
    return 0;
}
