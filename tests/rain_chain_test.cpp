// rain_chain_test.cpp - the rain / fog particle objects of DispFallRain (src/graphics/rain_chain.h, src/render/weather.h) against the nine draws of the original's Osaka 32 start frame.
//
// Data: tests/rain_chain_data.h (tools/lane/mk_rain_chain_data.py): the original's recorded uMVPMatrix of the six fog and three rain draws of ring frame 1852 (draws 264 .. 272), the camera chain's VP and
// BaseVector of that frame, the ALMS header floats of Effect.aar 0x44530000. Each object's BaseVector-relative position is recovered from the recorded matrix (VP^-1 * U * L^-1), so the matrices are checked
// to float rounding of that recovery (not bit for bit: the integers of the original's rand() stream are not in the capture); what is verified exactly is the structure:
//   * the rain objects' node is the identity rotation (objRotAbsF(lean * 1.5 = 0, streakAngle = 0, 0)), unscaled;
//   * the fog objects' node (attr bit 25: transposed window view matrix with the Y column negated, Decompose scale (-1, -1, -1), flagged) is [right, up, forward] of the camera, which is what the trace shows;
//   * VP * M * L reproduces every recorded uMVPMatrix to 2e-5 relative;
//   * the spawn handlers (DispRain_init 0x1ca9dc / DispFog_init 0x1cac54): the spawn matrix C * (R * (0, 0, d)) with C = the window view matrix + the camera eye puts each object where the trace has it for
//     one integer pair (rand(0x17) * sign, rand(300)) / (rand(0x26) * sign, rand(1000)) each (searched over the whole integer range by tools/lane: all nine objects have a pair within 4e-3 m), and the RNG draws of
//     both handlers come in the decompiled order (getRand(5), [getRand(2)], getRand(0x17), getRand(300), getRandom(500) = value + sign draw, getRand(500)).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/gamelogic/game_loop.h"   // first: it includes event_system.h, which needs render/weather.h's declarations in its own order
#include "../src/render/weather.h"
#include "../src/graphics/rain_chain.h"
#include "rain_chain_data.h"

using namespace dgf::gfx;

static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<int> g_bounds;
static int (*g_next)(int) = nullptr;
static int recordingRng(int bound) {
    g_bounds.push_back(bound);
    return g_next ? g_next(bound) : 0;
}

int main() {
    ALMatrix44 vp;
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) vp.m[r][c] = fb(raintest::kVP[r * 4 + c]);
    float bounds[4];
    for (int k = 0; k < 4; ++k) bounds[k] = fb(raintest::kHdr[k]);
    ALMatrix L;
    wallStripModelL(bounds, L);
    // the camera of the frame: forward from the w row of VP, up = the camera block's up (0, -1, 0): camera.h "-M.column1"
    ALVector fwd{vp.m[3][0], vp.m[3][1], vp.m[3][2]};
    const float fl = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
    fwd.x /= fl; fwd.y /= fl; fwd.z /= fl;
    CabCameraChainDetail cam;
    cam.vp = vp;
    cam.eye = ALVector{-1.17568824f, 2.64000006f, -0.55475884f};   // the relative-frame eye (solved from VP: clip x = y = w = 0 there)
    cam.forward = fwd;
    cam.up = ALVector{0.0f, -1.0f, 0.0f};
    ALMatrix44 view;
    wallStripViewMatrix(cam, view);

    int mvpOk = 0;
    for (const raintest::Draw& D : raintest::kDraws) {
        RainObjectIn in;
        for (int k = 0; k < 3; ++k) in.trans[k] = fb(D.rel[k]);
        in.billboard = D.fog;
        RainNode node;
        rainObjectNode(view, in, node);
        if (!D.fog) {
            CHECK(!node.scaled, "draw %d: a rain node is unscaled", D.idx);
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c) CHECK(node.M.m[r][c] == (r == c ? 1.0f : 0.0f), "draw %d: rain rotation (%d,%d) = %g, identity expected", D.idx, r, c, node.M.m[r][c]);
        } else {
            CHECK(node.scaled && std::fabs(node.scale.x + 1.0f) < 1e-5f && std::fabs(node.scale.y + 1.0f) < 1e-5f && std::fabs(node.scale.z + 1.0f) < 1e-5f,
                  "draw %d: a fog node carries the Decompose scale (-1, -1, -1): got (%g %g %g) scaled %d", D.idx, node.scale.x, node.scale.y, node.scale.z, node.scaled ? 1 : 0);
            // [right, up, forward] as columns: column 1 = (0, 1, 0), column 2 = the camera forward, column 0 = forward x up... (-0.4267, 0, 0.9044) at this frame
            CHECK(std::fabs(node.M.m[1][1] - 1.0f) < 1e-6f, "draw %d: fog column 1 y = %g", D.idx, node.M.m[1][1]);
            CHECK(std::fabs(node.M.m[0][2] - fwd.x) < 1e-5f && std::fabs(node.M.m[2][2] - fwd.z) < 1e-5f, "draw %d: fog column 2 = (%g, ., %g), camera forward (%g, ., %g)", D.idx, node.M.m[0][2], node.M.m[2][2],
                  fwd.x, fwd.z);
            CHECK(std::fabs(node.M.m[0][0] + fwd.z) < 1e-5f && std::fabs(node.M.m[2][0] - fwd.x) < 1e-5f, "draw %d: fog column 0 = (%g, ., %g), expected (%g, ., %g)", D.idx, node.M.m[0][0], node.M.m[2][0], -fwd.z,
                  fwd.x);
        }
        float mvp[16];
        rainObjectMvp(vp, node, L, mvp);
        bool ok = true;
        for (int k = 0; k < 16; ++k) {
            const float want = fb(D.u[k]);
            if (!(std::fabs(mvp[k] - want) <= 1e-6f + 2e-5f * std::fabs(want))) {
                ok = false;
                std::printf("  draw %d entry %d: %.9g, recorded %.9g\n", D.idx, k, static_cast<double>(mvp[k]), static_cast<double>(want));
            }
        }
        CHECK(ok, "draw %d: uMVPMatrix differs from the recorded one beyond 2e-5", D.idx);
        if (ok) ++mvpOk;
    }

    // the spawn matrix: the integer pairs that reproduce the nine recorded objects (tools/lane/mk_rain_chain_data.py spawn search: rain {-15, 37}, {13, 209}, {-6, 129}; fog {34, 799}, {-27, 717}, {20, 301}, {-19, 63}, {5, 567},
    // {-33, 533} = (rand(0x17 / 0x26) * sign, rand(300) / rand(1000) as the integer of `rand * 0.01 + 5.5 / 10.0`))
    dgf::wea::CamSeam cs;
    for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) cs.view[r * 4 + c] = view.m[r][c];
    cs.eye[0] = cam.eye.x; cs.eye[1] = cam.eye.y; cs.eye[2] = cam.eye.z;
    cs.valid = true;
    struct Pair { int rot, di; bool fog; };
    const Pair pairs[9] = {{34, 799, true}, {-27, 717, true}, {20, 301, true}, {-19, 63, true}, {5, 567, true}, {-33, 533, true}, {-15, 37, false}, {13, 209, false}, {-6, 129, false}};
    int placed = 0;
    for (int i = 0; i < 9; ++i) {
        const raintest::Draw& D = raintest::kDraws[i];
        const Pair& P = pairs[i];
        const float dist = dgf::vmlaf(static_cast<float>(P.di), 0.01f, P.fog ? 10.0f : 5.5f);
        float xz[2];
        dgf::wea::spawnMatrix(cs, P.rot < 0 ? -P.rot : P.rot, P.rot < 0 ? -1 : 1, dist, xz);
        const float ex = fb(D.rel[0]), ez = fb(D.rel[2]);
        const bool ok = std::fabs(xz[0] - ex) < 0.012f && std::fabs(xz[1] - ez) < 0.012f;
        CHECK(ok, "draw %d: spawn (%g, %g) against the recorded (%g, %g)", D.idx, static_cast<double>(xz[0]), static_cast<double>(xz[1]), static_cast<double>(ex), static_cast<double>(ez));
        if (ok) ++placed;
    }

    // the RNG draw order of the two spawn handlers (Ghidra DispRain_init / DispFog_init, Binary Ninja agrees)
    dgf::wea::g_cam = cs;
    dgf::wea::setActive(1);
    dgf::wea::setRainMeta(2);
    dgf::wea::initImpl();
    dgf::wea::intensity = 0x14;
    dgf::wea::rainOn = 1;
    dgf::wea::zoneOn = 1;
    dgf::wea::setRng(recordingRng);
    g_next = [](int bound) { return bound == 20 ? 11 : 0; };   // getRandom's sign draw 11 > 10: negative
    g_bounds.clear();
    dgf::wea::spawnRain(&dgf::wea::raininf[0]);
    const std::vector<int> wantRain = {5, 2, 0x17, 300, 500, 0x14, 500};
    CHECK(g_bounds == wantRain, "rain spawn RNG draws: got %zu bounds, expected getRand(5), getRand(2), getRand(0x17), getRand(300), getRandom(500), getRand(500)", g_bounds.size());
    CHECK(dgf::wea::raininf[0].state == 2 && dgf::wea::rainLive == 1, "rain slot spawned");
    // the rain object's rotation: objRotAbsF(obj, 0 (no run motion), streakAngle, 0); position = (baseX, baseY, baseZ)
    CHECK(dgf::wea::raininf[0].obj->rot[0] == 0.0f && dgf::wea::raininf[0].obj->rot[2] == 0.0f, "rain rotation x / z");
    g_bounds.clear();
    dgf::wea::spawnFog(&dgf::wea::foginf[0]);
    const std::vector<int> wantFog = {8, 2, 0x26, 1000, 500, 0x14, 100};
    CHECK(g_bounds == wantFog, "fog spawn RNG draws: got %zu bounds, expected getRand(8), getRand(2), getRand(0x26), getRand(1000), getRandom(500), getRand(100)", g_bounds.size());
    CHECK(dgf::wea::foginf[0].state == 2 && dgf::wea::fogLive == 1, "fog slot spawned");
    // the fog fall speed is -0.2 - getRand(100) * 0.001 (the bound-100 draw returned 0 here), the rain's -0.4 - getRand(500) * 0.001
    CHECK(dgf::wea::foginf[0].fallSpeed == -0.2f, "fog fallSpeed -0.2 - 0 * 0.001 = %g", static_cast<double>(dgf::wea::foginf[0].fallSpeed));
    CHECK(dgf::wea::raininf[0].fallSpeed == -0.4f, "rain fallSpeed -0.4 - 0 * 0.001 = %g", static_cast<double>(dgf::wea::raininf[0].fallSpeed));
    // eye y = 2.64: rain targetExtent = eye y - 10, fog targetExtent = eye y - 20, baseY = eye y + 5 / 10 + getRandom * 0.01 (the draw is 0 here, sign draw 11 negates 0)
    CHECK(std::fabs(dgf::wea::raininf[0].targetExtent - (cs.eye[1] - 10.0f)) < 1e-6f, "rain targetExtent");
    CHECK(std::fabs(dgf::wea::foginf[0].targetExtent - (cs.eye[1] - 20.0f)) < 1e-6f, "fog targetExtent");
    CHECK(std::fabs(dgf::wea::raininf[0].baseY - (cs.eye[1] + 5.0f)) < 1e-6f, "rain baseY");
    CHECK(std::fabs(dgf::wea::foginf[0].baseY - (cs.eye[1] + 10.0f)) < 1e-6f, "fog baseY");
    // the fog spawn gate is the tunnel-driven flag alone (0x6d43e8): zoneOn = 0 does not stop it
    dgf::wea::zoneOn = 0;
    g_bounds.clear();
    dgf::wea::spawnFog(&dgf::wea::foginf[1]);
    CHECK(!g_bounds.empty() && g_bounds[0] == 8, "fog gate reads rainOn, not the view-selected flag");

    std::printf("rain_chain_test: uMVPMatrix %d / 9, spawn %d / 9, %d failure(s)\n", mvpOk, placed, g_fail);
    return g_fail == 0 ? 0 : 1;
}
