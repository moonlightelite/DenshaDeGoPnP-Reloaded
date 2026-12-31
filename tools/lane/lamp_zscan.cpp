// lamp_zscan.cpp - which projected-Z integer (objctl +0xb8 of the car root) the ORIGINAL's _lightscale 0x1b4868 used for a recorded lamp draw.
//
// Reads cases (text, one per line, hex bit patterns) from stdin:  VP[16] body[12] trans[3] law[4] expect[16]   (the fields of tests/train_lamp_chain_data.h, before the scale)
// and for every integer z in 0 .. 0xffffff / 16 scans trainLightGlowScale(z, bright) -> trainLampNode -> the uMVPMatrix; prints the z range with the most bit-identical entries and the largest ulp
// distance of the best candidates. Build: g++ -O2 -std=gnu++17 -ffp-contract=off -fno-fast-math -I src tools/lane/lamp_zscan.cpp -o lamp_zscan.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../../src/assets/train_model.h"
#include "../../src/graphics/train_chain.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int64_t ulpKey(uint32_t u) { return (u & 0x80000000u) ? -(int64_t)(u & 0x7fffffffu) : (int64_t)u; }

int main(int argc, char** argv) {
    const bool bright = argc < 2 || std::strcmp(argv[1], "dim") != 0;
    char line[4096];
    int caseNo = 0;
    while (std::fgets(line, sizeof line, stdin)) {
        std::vector<uint32_t> v;
        char* p = line;
        while (*p) {
            char* e;
            const unsigned long x = std::strtoul(p, &e, 16);
            if (e == p) break;
            v.push_back(static_cast<uint32_t>(x));
            p = e;
        }
        if (v.size() != 16 + 12 + 3 + 4 + 16) continue;
        ALMatrix44 vp;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) vp.m[r][c] = fb(v[r * 4 + c]);
        ALMatrix body;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) body.m[r][c] = fb(v[16 + r * 4 + c]);
        const float trans[3] = {fb(v[28]), fb(v[29]), fb(v[30])};
        const float off[3] = {fb(v[32]), fb(v[33]), fb(v[34])};
        ALMatrix L;
        wallStripModelL(fb(v[31]), off, L);
        int best = -1;
        int64_t bestZ = -1, bestUlp = 0;
        int zFirst = -1, zLast = -1;
        for (int z = 0; z <= 0xffffff / 16 + 1000; ++z) {
            const float s = dgf::trainLightGlowScale(z, bright);
            TrainCarNode node;
            trainLampNode(body, trans, s, node);
            float mvp[16];
            wallStripMvp(vp, node.M, L, mvp);
            int same = 0;
            int64_t maxUlp = 0;
            for (int k = 0; k < 16; ++k) {
                const uint32_t e = v[35 + k];
                if (bb(mvp[k]) == e || (((bb(mvp[k]) | e) & 0x7fffffffu) == 0)) ++same;
                const int64_t d = std::llabs(ulpKey(bb(mvp[k])) - ulpKey(e));
                if (d > maxUlp) maxUlp = d;
            }
            if (same > best || (same == best && maxUlp < bestUlp)) {
                best = same;
                bestZ = z;
                bestUlp = maxUlp;
                zFirst = zLast = z;
            } else if (same == best && maxUlp == bestUlp) {
                zLast = z;
            }
        }
        std::printf("case %d: best %d / 16 bit-identical at z = %lld (equal for z %d .. %d), max ulp %lld, scale %.9g\n", caseNo++, best, (long long)bestZ, zFirst, zLast, (long long)bestUlp,
                    dgf::trainLightGlowScale(static_cast<int32_t>(bestZ), bright));
    }
    return 0;
}
