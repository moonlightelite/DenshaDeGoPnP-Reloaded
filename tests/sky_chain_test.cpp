// sky_chain_test.cpp - the sky dome / BG ring chain (src/graphics/sky_chain.h, BgRend 0x1a53b4) against 40 recorded frames of the original.
//
// Data: tests/sky_chain_data.h (tools/lane/mk_sky_chain_data.py) = the recorded uMVPMatrix of the dome and of the ring draw of the camera audit's frame-synchronous ring frames;
// tests/al_camera_chain_data.h = the registers of the same frames (the cab camera chain gives VP bit for bit, tests/al_camera_chain_test.cpp).
// Pinned: (1) the ring matrix (euler 0xc000, no free parameter) reproduces all 16 recorded entries of every frame; (2) for every frame an euler index N exists whose dome matrix
// reproduces all 16 recorded entries (N = round(roty * 10430.378) is not recorded; a random hit of 16 bit patterns does not exist), and the N's of one ring of frames advance by the
// BgRend step (one fixed step per BgRend call: -0.00015707963 rad = -1.638 index units, or -0.00020943952 = -2.184).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../src/graphics/sky_chain.h"
#include "al_camera_chain_data.h"
#include "sky_chain_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

// The shipped meshes' law (BG.aar bace_0.ams, BG0.aar zyama00_0.ams = BG1.aar zyama01_0.ams; tools: /code/lane_wt/skyd/bgmesh.cpp over assets/ams_oki.h): bits of posScale, posOff.
static const uint32_t kDomeScale = 0x3c480190u, kDomeOff[3] = {0xb74eb421u, 0x380483ebu, 0xb7e47444u};
static const uint32_t kRingScale = 0x3c3a514fu, kRingOff[3] = {0xbd2a6c7eu, 0x4214f1f2u, 0xbf42376au};

int main() {
    int ringOk = 0, domeOk = 0, n = 0;
    int prevN = 0;
    bool havePrev = false;
    for (int i = 0; i < kSkyChainFrameCount; ++i) {
        const SkyChainFrame& S = kSkyChainFrames[i];
        const AlCamChainFrame* F = nullptr;
        for (int k = 0; k < kAlCamChainFrameCount; ++k)
            if (kAlCamChainFrames[k].swap == S.swap) F = &kAlCamChainFrames[k];
        if (F == nullptr) { CHECK(false, "swap %d: no camera registers", S.swap); continue; }
        ++n;
        const float cv0[3] = {fb(F->cv0[0]), fb(F->cv0[1]), fb(F->cv0[2])};
        const float cv1[3] = {fb(F->cv1[0]), fb(F->cv1[1]), fb(F->cv1[2])};
        const float rz = fb(F->vcant) + fb(F->acomp);
        const float zero[3] = {0.0f, 0.0f, 0.0f};
        float world[16];
        CabCameraChainDetail det;
        alCameraMvpFromVecs(cv0, cv1, fb(F->mrx), fb(F->mry), rz, zero, 1280, 720, world, &det);
        const float rOff[3] = {fb(kRingOff[0]), fb(kRingOff[1]), fb(kRingOff[2])};
        float ring[16];
        skyMvp(det.vp, kSkyRingEuler, fb(kRingScale), rOff, ring);
        int ro = 0;
        for (int k = 0; k < 16; ++k) ro += bb(ring[k]) == S.ring[k];
        CHECK(ro == 16, "swap %d: ring matrix %d/16", S.swap, ro);
        ringOk += ro == 16;
        const float dOff[3] = {fb(kDomeOff[0]), fb(kDomeOff[1]), fb(kDomeOff[2])};
        int bestN = 0, best = -1;
        for (int N = -34000; N <= 34000; ++N) {
            float m[16];
            skyMvp(det.vp, N, fb(kDomeScale), dOff, m);
            int ok = 0;
            for (int k = 0; k < 16; ++k) ok += bb(m[k]) == S.dome[k];
            if (ok > best) { best = ok; bestN = N; }
            if (ok == 16) break;
        }
        CHECK(best == 16, "swap %d: dome matrix best %d/16 (N %d)", S.swap, best, bestN);
        domeOk += best == 16;
        if (best == 16) {
            if (havePrev && S.swap == kSkyChainFrames[i - 1].swap + 1)
                CHECK(bestN - prevN <= 0 && bestN - prevN >= -30, "swap %d: N %d after %d (a BgRend step is 1.6 .. 2.2 index units per call)", S.swap, bestN, prevN);
            prevN = bestN;
            havePrev = true;
        } else {
            havePrev = false;
        }
    }
    std::printf("[%s] sky chain: ring matrix %d/%d, dome matrix %d/%d frames bit-exact\n", g_fail ? "FAIL" : "PASS", ringOk, n, domeOk, n);
    return g_fail ? 1 : 0;
}
