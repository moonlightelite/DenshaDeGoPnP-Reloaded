// oki_direct_test.cpp - the distance-faded oki objects (src/graphics/oki_direct.h) against recorded draws of the original.
//
// Data: tests/oki_direct_data.h, cut by tools/lane/mk_oki_direct_data.py from the original's GL captures of the Tokaido 44 / Osaka 32 / Yamanote 01 start frames (tools/gldraw_trace.c rings)
// and the implementation's DGF_OKID_LOG of the same frames. For every faded object (state alpha < 1: the original's unbaked direct draw, ALVertexListImpShaderIndexGLES::Draw 0x38df00):
// the camera chain's VP and window view matrix, the record's position / authored angle, the model's ALMS position law and the distance class go in; the uMVPMatrix (16 entries, GL upload
// order) and uColor.a of the original's draw must come out bit for bit (trRilRendOki 0x206ff4 -> DALModelAdd -> ConvIndexBlock 0x3924c0 -> Draw 0x38df00: VP * A * L).
// Also checked: the fade law's structure (the gate, the ramp, the clamp at 128 = merged / DrawBind) on constructed views.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/graphics/oki_direct.h"
#include "oki_direct_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

static bool sameBits(uint32_t a, uint32_t b) { return a == b || (((a | b) & 0x7fffffffu) == 0); }   // +0 == -0

int main() {
    const int nFrames = (int)(sizeof(kOkiDirectFrames) / sizeof(kOkiDirectFrames[0]));
    const int nCases = (int)(sizeof(kOkiDirectCases) / sizeof(kOkiDirectCases[0]));
    int mvpOk = 0, alphaOk = 0, directOk = 0;
    for (int fi = 0; fi < nFrames; ++fi) {
        const OkiDirectFrame& F = kOkiDirectFrames[fi];
        CabCameraChainDetail cam;
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) cam.vp.m[r][c] = fb(F.vp[r * 4 + c]);
        cam.eye = ALVector{fb(F.eye[0]), fb(F.eye[1]), fb(F.eye[2])};
        cam.up = ALVector{fb(F.up[0]), fb(F.up[1]), fb(F.up[2])};
        cam.forward = ALVector{fb(F.fwd[0]), fb(F.fwd[1]), fb(F.fwd[2])};
        for (int k = 0; k < 3; ++k) cam.baseVector[k] = fb(F.bv[k]);
        ALMatrix44 view;
        wallStripViewMatrix(cam, view);
        for (int ci = 0; ci < nCases; ++ci) {
            const OkiDirectCase& C = kOkiDirectCases[ci];
            if (C.frame != F.swap) continue;
            const float pos[3] = {fb(C.pos[0]), fb(C.pos[1]), fb(C.pos[2])};
            const float off[3] = {fb(C.off[0]), fb(C.off[1]), fb(C.off[2])};
            float mvp[16];
            okiDirectMvp(cam.vp, pos, fb(C.rotY), cam.baseVector, fb(C.scale), off, mvp);
            int n = 0;
            for (int i = 0; i < 16; ++i) n += sameBits(bb(mvp[i]), C.mvp[i]);
            CHECK(n == 16, "swap %d case %d (ams 0x%08x): uMVPMatrix %d/16 entries bit-exact", F.swap, ci, C.amsId, n);
            mvpOk += n == 16;
            const OkiFade fade = okiFade(view, pos, cam.baseVector, static_cast<uint16_t>(C.dsc));
            const bool ok = fade.draw && bb(fade.alpha) == C.alpha;
            CHECK(ok, "swap %d case %d (ams 0x%08x): uColor.a %.9g (bits %08x) against the recorded %.9g (bits %08x)", F.swap, ci, C.amsId, fade.draw ? fade.alpha : -1.0f,
                  fade.draw ? bb(fade.alpha) : 0u, fb(C.alpha), C.alpha);
            alphaOk += ok;
            CHECK(!fade.merged, "swap %d case %d: a direct draw must not be a merged (alpha 1) object", F.swap, ci);
            directOk += !fade.merged;
        }
    }
    // The fade law on constructed views: identity view (camera at the BaseVector looking down +z), objects straight ahead at distance d.
    {
        const ALMatrix44 view = unitMatrix44();
        const float bv[3] = {0.0f, 0.0f, 0.0f};
        auto at = [&](float d, uint16_t dsc) { const float p[3] = {0.0f, 7.0f, d}; return okiFade(view, p, bv, dsc); };   // y does not enter the distance
        CHECK(at(100.0f, 0).draw && at(100.0f, 0).merged && at(100.0f, 0).alpha8 == 128.0f, "inside the full-alpha radius the record is merged (a8 128)");
        CHECK(!at(210.5f, 0).draw, "beyond 210 m (scale class 0) the record is dropped");
        CHECK(at(210.5f, 1001).draw && at(210.5f, 1001).merged, "the 1000 scale class still draws it, merged (full alpha up to 287 m)");
        CHECK(!at(300.5f, 1001).draw, "beyond 300 m (scale class >= 1001) the record is dropped");
        const OkiFade mid = at(205.0f, 0);   // inside the 197 .. 210 m ramp
        CHECK(mid.draw && !mid.merged && mid.alpha8 > 0.0f && mid.alpha8 < 128.0f && mid.alpha == mid.alpha8 * 0.0078125f, "the ramp gives a direct draw with a = a8 / 128 (%.6f)", mid.alpha8);
        CHECK(at(0.0f, 1500).draw && (at(0.0f, 1500).alpha == 1.0f), "alpha 1 exactly at the camera");
        const float yv[3] = {0.0f, 1.0e4f, 0.0f};
        CHECK(okiFade(view, yv, bv, 0).draw && okiFade(view, yv, bv, 0).merged, "a record straight above the camera (view y only) has distance 0 and is drawn merged");
    }
    std::printf("[%s] oki direct: %d/%d uMVPMatrix, %d/%d uColor.a, %d/%d direct (alpha < 1) bit-exact over %d frames\n", g_fail ? "FAIL" : "PASS", mvpOk, nCases, alphaOk, nCases, directOk, nCases,
                nFrames);
    return g_fail ? 1 : 0;
}
