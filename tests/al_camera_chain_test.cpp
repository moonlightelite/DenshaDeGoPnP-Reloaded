// al_camera_chain_test.cpp - the original's cab camera chain (src/graphics/al_camera_chain.h) against 40 recorded frames of the original.
//
// Data: tests/al_camera_chain_data.h, cut by tools/lane/mk_al_camera_chain_data.py from the frame-synchronous captures of the camera audit (tools/lane/orig_cam_sync.sh:
// stop_gate registers of the presented frame + the GL ring's uMVPMatrix of that swap): Tokaido 44 (two freezes), Yamanote 01, Chuo 13 (two freezes), 8 frames each.
// Pinned: (1) the 12 rotation-block entries of the recorded uMVPMatrix, bit for bit, in every frame (WinSetViewXYZ -> SetAfterUpdateFunc -> ALCameraImpGLES::Use ->
// Mul44_34, chained multiply-adds); (2) the translation column in the frames whose BaseVector reproduces it (Mul44_34 with [I | -BaseVector]); (3) the multiply-add
// semantics themselves; (4) the single-rounding variant (DGF_VMLA_FUSED=1) is NOT the original's: it misses entries of the same frames.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../src/graphics/al_camera_chain.h"
#include "al_camera_chain_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
    const bool fusedEnv = dgf::vmlaFusedLegacy();
    // (3) the multiply-add: round(round(a * b) + c)
    {
        const float a = fb(0x3f800001u);                 // 1 + 2^-23
        const float c = -fb(0x3f800002u);                // -(1 + 2^-22)
        const float r = dgf::vmlaf(a, a, c);             // a*a = 1 + 2^-22 + 2^-46: chained -> the product rounds to 1 + 2^-22 -> 0; fused -> 2^-46
        if (!fusedEnv) CHECK(r == 0.0f, "vmlaf is the chained multiply-add (got %g)", r);
        else CHECK(r == std::fmaf(a, a, c), "DGF_VMLA_FUSED=1 restores fmaf");
    }
    // (5) cabLookExact is the same look point as the plain-float formula (T + 10 m along the trailing chord) up to the rounding of coordinates of size 1.5e4 (ulp 1 mm)
    {
        const float p0[3] = {15016.7f, -2.7f, -14004.8f}, pb[3] = {15026.6f, -2.65f, -14004.9f}, pf[3] = {15006.7f, -2.75f, -14004.7f};
        float exact[3], plain[3];
        cabLookExact(p0, pb, pf, exact);
        float d[3] = {p0[0] - pb[0], p0[1] - pb[1], p0[2] - pb[2]};
        const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        for (int k = 0; k < 3; ++k) plain[k] = 0.5f * (p0[k] + pf[k]) + 10.0f * (d[k] / len);
        for (int k = 0; k < 3; ++k) CHECK(std::fabs(exact[k] - plain[k]) < 3e-3f, "cabLookExact[%d] = %.4f vs plain %.4f", k, exact[k], plain[k]);
    }
    if (fusedEnv) { std::printf("[SKIP] frame pins (DGF_VMLA_FUSED=1)\n"); return g_fail ? 1 : 0; }
    int rotOk = 0, rotAll = 0, trOk = 0, trAll = 0;
    for (int i = 0; i < kAlCamChainFrameCount; ++i) {
        const AlCamChainFrame& F = kAlCamChainFrames[i];
        const float cv0[3] = {fb(F.cv0[0]), fb(F.cv0[1]), fb(F.cv0[2])};
        const float cv1[3] = {fb(F.cv1[0]), fb(F.cv1[1]), fb(F.cv1[2])};
        const float rz = fb(F.vcant) + fb(F.acomp);      // GameViewProc: _ViewCant + _addviewcant()
        const float bv[3] = {fb(F.bv[0]), fb(F.bv[1]), fb(F.bv[2])};
        const float zero[3] = {0.0f, 0.0f, 0.0f};
        float out[16];
        alCameraMvpFromVecs(cv0, cv1, fb(F.mrx), fb(F.mry), rz, F.bvPinned ? bv : zero, 1280, 720, out);
        int ro = 0;
        for (int c = 0; c < 3; ++c)
            for (int r = 0; r < 4; ++r) {
                ++rotAll;
                if (bb(out[c * 4 + r]) == F.mvp[c * 4 + r]) { ++rotOk; ++ro; }
            }
        CHECK(ro == 12, "swap %d: rotation block %d/12", F.swap, ro);
        if (F.bvPinned) {
            int to = 0;
            for (int r = 0; r < 4; ++r) {
                ++trAll;
                if (bb(out[12 + r]) == F.mvp[12 + r]) { ++trOk; ++to; }
            }
            CHECK(to == 4, "swap %d: translation column %d/4", F.swap, to);
        }
    }
    std::printf("[%s] al camera chain: rotation block %d/%d, translation column %d/%d entries bit-exact over %d frames\n", g_fail ? "FAIL" : "PASS", rotOk, rotAll, trOk, trAll,
                kAlCamChainFrameCount);
    return g_fail ? 1 : 0;
}
