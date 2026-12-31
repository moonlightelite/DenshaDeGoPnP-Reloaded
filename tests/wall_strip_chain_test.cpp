// wall_strip_chain_test.cpp - the overhead-wire strip chain (src/graphics/wall_strip_chain.h) against recorded draws of the original.
//
// Data: tests/wall_strip_chain_data.h, cut by tools/lane/dsd_wire_lab.cpp from the frame-synchronous ring frames of the original (tools/lane/orig_cam_sync.sh, the GL ring with every draw's
// uniforms) and the rail records of the shipped area packs: Tokaido 44 (swaps 2755, 2756, 2759), Yamanote 01 (4548, 4551, 4552), Chuo 13 (3637, 4960, 4961). For every strip: the CUR / NEXT rail
// records, the wall id parity and the ALMS bounds go in; the uMVPMatrix of the direct draw (16 entries, GL upload order) and its uColor.a must come out bit for bit
// (trRilRendWall2 0x206b0c -> DALModelAdd -> ALModelDrawGLES / ALVertexListImpShaderIndexGLES::Draw, VP = the AL camera chain of al_camera_chain.h). For the merged strips (alpha 1):
// DrawBind 0x38d7f0's baked absolute vertices of the model's raw int16 positions.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/graphics/wall_strip_chain.h"
#include "../src/render/wire_alpha.h"
#include "wall_strip_chain_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

static bool sameBits(uint32_t a, uint32_t b) { return a == b || (((a | b) & 0x7fffffffu) == 0); }   // +0 == -0 (the entries the matrix zeroes)

int main() {
    const int nFrames = (int)(sizeof(kWallStripFrames) / sizeof(kWallStripFrames[0]));
    const int nCases = (int)(sizeof(kWallStripCases) / sizeof(kWallStripCases[0]));
    const int nBake = (int)(sizeof(kWallBakeCases) / sizeof(kWallBakeCases[0]));
    const float limit = 135.0f * 0.75f;   // _WallDispLimit = 135 * _RendPow (assets/rail_select.h)
    int mvpOk = 0, alphaOk = 0, bakeOk = 0;
    for (int fi = 0; fi < nFrames; ++fi) {
        const WallStripFrame& F = kWallStripFrames[fi];
        const float cv0[3] = {fb(F.cv0[0]), fb(F.cv0[1]), fb(F.cv0[2])};
        const float cv1[3] = {fb(F.cv1[0]), fb(F.cv1[1]), fb(F.cv1[2])};
        const float bv[3] = {fb(F.bv[0]), fb(F.bv[1]), fb(F.bv[2])};
        float world[16];
        CabCameraChainDetail cam;
        alCameraMvpFromVecs(cv0, cv1, fb(F.mrx), fb(F.mry), fb(F.vcant) + fb(F.acomp), bv, 1280, 720, world, &cam);
        ALMatrix44 view;
        wallStripViewMatrix(cam, view);
        for (int ci = 0; ci < nCases; ++ci) {
            const WallStripCase& C = kWallStripCases[ci];
            if (C.frame != F.swap) continue;
            const float cur[3] = {fb(C.cur[0]), fb(C.cur[1]), fb(C.cur[2])}, nxt[3] = {fb(C.nxt[0]), fb(C.nxt[1]), fb(C.nxt[2])};
            const float bounds[4] = {fb(C.bounds[0]), fb(C.bounds[1]), fb(C.bounds[2]), fb(C.bounds[3])};
            ALMatrix M, L;
            wallStripNode(cur, nxt, C.odd != 0, bv, M);
            wallStripModelL(bounds, L);
            float mvp[16];
            wallStripMvp(cam.vp, M, L, mvp);
            int n = 0;
            for (int i = 0; i < 16; ++i) n += sameBits(bb(mvp[i]), C.mvp[i]);
            CHECK(n == 16, "swap %d strip %d: uMVPMatrix %d/16 entries bit-exact", F.swap, ci, n);
            mvpOk += n == 16;
            float a128 = 0.0f;
            const float z = wallStripViewZ(view, cur, bv);
            const bool live = dgf::wirealpha::stripAlpha8(z, limit, &a128);
            const bool ok = live && bb(a128 * 0.0078125f) == C.alpha;
            CHECK(ok, "swap %d strip %d: uColor.a %.9g (bits %08x) against the recorded %.9g (bits %08x), z %.6f", F.swap, ci, live ? a128 * 0.0078125f : -1.0f, live ? bb(a128 * 0.0078125f) : 0u,
                  fb(C.alpha), C.alpha, z);
            alphaOk += ok;
        }
        for (int bi = 0; bi < nBake; ++bi) {
            const WallBakeCase& C = kWallBakeCases[bi];
            if (C.frame != F.swap) continue;
            const float cur[3] = {fb(C.cur[0]), fb(C.cur[1]), fb(C.cur[2])}, nxt[3] = {fb(C.nxt[0]), fb(C.nxt[1]), fb(C.nxt[2])};
            const float bounds[4] = {fb(C.bounds[0]), fb(C.bounds[1]), fb(C.bounds[2]), fb(C.bounds[3])};
            ALMatrix M, L, Cm;
            wallStripNode(cur, nxt, C.odd != 0, bv, M);
            wallStripModelL(bounds, L);
            wallStripBakeMatrix(bv, M, L, Cm);
            const float raw[3] = {(float)C.raw[0], (float)C.raw[1], (float)C.raw[2]};
            float out[3];
            wallStripBakeVertex(Cm, raw, out);
            const bool ok = bb(out[0]) == C.out[0] && bb(out[1]) == C.out[1] && bb(out[2]) == C.out[2];
            CHECK(ok, "swap %d bake %d: (%08x %08x %08x) against the recorded (%08x %08x %08x)", F.swap, bi, bb(out[0]), bb(out[1]), bb(out[2]), C.out[0], C.out[1], C.out[2]);
            bakeOk += ok;
        }
    }
    // a strip beyond the display limit, behind the camera, and the alpha ramp's ends
    {
        float a = 0.0f;
        CHECK(!dgf::wirealpha::stripAlpha8(-81.0f, limit, &a), "z < -80 drops the strip");
        CHECK(dgf::wirealpha::stripAlpha8(10.0f, limit, &a) && a == 128.0f, "near strips carry alpha 128");
        CHECK(!dgf::wirealpha::stripAlpha8(limit, limit, &a), "z >= limit drops the strip");
    }
    std::printf("[%s] wall strip chain: %d/%d uMVPMatrix, %d/%d uColor.a, %d/%d baked vertices bit-exact over %d frames\n", g_fail ? "FAIL" : "PASS", mvpOk, nCases, alphaOk, nCases, bakeOk, nBake, nFrames);
    return g_fail ? 1 : 0;
}
