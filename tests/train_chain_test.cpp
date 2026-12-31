// train_chain_test.cpp - the car chain of src/graphics/train_chain.h (__disptrain's route points -> objMatrix / objRotAbsI / __maptrain's flip -> objCalcCoord -> __rendobj's Decompose -> the DAL
// node -> uMVPMatrix = Mul44_34(Mul44_34(VP, M), L)) against the recorded draws of the original.
//
// Data: tests/train_chain_data.h, cut by tools/lane/mk_train_chain_data.py from a DGF_TKCHAIN_DUMP of the port (Osaka 32 start, the other train aligned to the original's game time with
// DGF_TAIKOU_AHEAD) and the original's GL ring frame 1852 of the same start (/code/lane_wt/dsd/orig/o32, tools/lane/orig_route_multi.sh GLDT=1): the car-part draws (2048-wide atlas, GL_SHORT
// positions, one uMVPMatrix per vertex list) whose 16 matrix entries the chain reproduces bit for bit. Inputs: VP, BaseVector, the car's two route points (before trRilVec2BaseVec), the roll integer,
// the model flag and the part's ALMS law; the uMVPMatrix of the original must come out bit for bit.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/graphics/train_chain.h"
#include "train_chain_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

static bool sameBits(uint32_t a, uint32_t b) { return a == b || (((a | b) & 0x7fffffffu) == 0); }   // +0 == -0

int main() {
    // one2pi 0x1b1ba4 and the roll integer (0x1b50e0 .. 0x1b5116)
    CHECK(bb(trainOne2Pi(0)) == 0u, "one2pi(0)");
    CHECK(sameBits(bb(trainOne2Pi(1024)), bb(1024.0f * fb(0x3ac90fdbu))), "one2pi(1024) = %08x", bb(trainOne2Pi(1024)));
    CHECK(sameBits(bb(trainOne2Pi(3072)), bb(3072.0f * fb(0x3ac90fdbu) - fb(0x40c90fdbu))), "one2pi(3072) wraps by 2 pi");
    CHECK(sameBits(bb(trainOne2Pi(0x1000 + 5)), bb(trainOne2Pi(5))), "one2pi masks to 12 bits");
    CHECK(trainRollInt(1.0f, true) == 11 && trainRollInt(1.0f, false) == 0x1000 - 11, "roll integer: flag 1 keeps the sign, flag 0 negates and wraps (%d, %d)", trainRollInt(1.0f, true), trainRollInt(1.0f, false));
    CHECK(trainRollInt(-1.0f, true) == 0x1000 - 11 && trainRollInt(-1.0f, false) == 11, "roll integer of a negative cant");

    const int n = static_cast<int>(sizeof(kTrainChainCases) / sizeof(kTrainChainCases[0]));
    int ok = 0;
    for (int i = 0; i < n; ++i) {
        const TrainChainCase& c = kTrainChainCases[i];
        ALMatrix44 vp;
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 4; ++k) vp.m[r][k] = fb(c.vp[r * 4 + k]);
        float fr[3], re[3];
        for (int k = 0; k < 3; ++k) {
            fr[k] = fb(c.a[k]) - fb(c.bv[k]);   // trRilVec2BaseVec 0x205cb0: p - BaseVector
            re[k] = fb(c.b[k]) - fb(c.bv[k]);
        }
        TrainCarNode node;
        trainCarNode(fr, re, c.roll, c.flipped != 0, node);
        CHECK(!node.scaled, "case %d: the Decompose scale is within 1e-4 of 1", i);
        ALMatrix L;
        const float off[3] = {fb(c.law[1]), fb(c.law[2]), fb(c.law[3])};
        wallStripModelL(fb(c.law[0]), off, L);
        float mvp[16];
        wallStripMvp(vp, node.M, L, mvp);
        int same = 0;
        for (int k = 0; k < 16; ++k) same += sameBits(bb(mvp[k]), c.expect[k]) ? 1 : 0;
        CHECK(same == 16, "case %d (index count %d, roll %d, flipped %d): %d / 16 uMVPMatrix entries bit-identical to the original's", i, c.count, c.roll, c.flipped, same);
        ok += same == 16 ? 1 : 0;
    }
    std::printf("train chain: %d / %d recorded car-part matrices bit-identical\n", ok, n);
    if (g_fail != 0) { std::printf("%d failure(s)\n", g_fail); return 1; }
    std::printf("PASS\n");
    return 0;
}
