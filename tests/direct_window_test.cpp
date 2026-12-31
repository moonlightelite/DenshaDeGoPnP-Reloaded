// direct_window_test - the scene render target policy (src/render/direct_window.h).
//
// The original draws the main screen into the window surface (ALScreenImpGLES::BeginDraw 0x386eb8: no BindFramebuffer packet unless the screen owns a render-target image; fbo 0 on every draw
// of every GL trace). Rendering the same data into an FBO instead changes ~10 k pixels by one level on llvmpipe (local/research/world_pipeline_2026-11-12.md), so the port draws into the
// default framebuffer unless DGF_DIRECT_WINDOW=0. This test pins the policy: default on, "0" opts out, the packets bind framebuffer 0 in direct mode and the FBO otherwise, the window asks
// for a stencil buffer (the FBO had DEPTH24_STENCIL8) in direct mode only.
#include <cstdio>

#include "render/direct_window.h"

using namespace dgf::render;

static int g_fail = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++g_fail;                                                         \
        }                                                                     \
    } while (0)

int main() {
    CHECK(directWindowWanted(nullptr));      // unset: on
    CHECK(directWindowWanted(""));           // empty: on
    CHECK(directWindowWanted("1"));
    CHECK(!directWindowWanted("0"));         // the opt-out
    CHECK(!directWindowWanted("0x"));        // first character decides, like every DGF_* switch

    CHECK(sceneTargetFbo(true, 7u) == 0u);   // direct: the window
    CHECK(sceneTargetFbo(false, 7u) == 7u);  // opt-out: the offscreen FBO
    CHECK(sceneTargetFbo(false, 0u) == 0u);  // no FBO built: the window as before

    CHECK(windowStencilBits(true, 0) == 8);
    CHECK(windowStencilBits(true, 8) == 8);
    CHECK(windowStencilBits(false, 0) == 0);
    CHECK(windowStencilBits(false, 8) == 8);

    if (g_fail) {
        std::fprintf(stderr, "direct_window_test: %d failure(s)\n", g_fail);
        return 1;
    }
    std::printf("direct_window_test: ALL PASS\n");
    return 0;
}
