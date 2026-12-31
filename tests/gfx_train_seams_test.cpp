// tests/gfx_train_seams_test.cpp
//
// Verifies the RUNTIME seam definitions (src/graphics/train_seams.h):
//   * the documented fallbacks (unbound slots return the documented values),
//   * the Bind* accessors (binding a slot changes the dispatch).
// This test INCLUDES train_seams.h (so it gets the runtime definitions) and
// does NOT provide its own seam fixtures — that is the opposite of
// gfx_train_objcalc_test.cpp (which provides fixtures and skips this header).
// The two are separate binaries, so there is no symbol clash.
//
// The C++17 inline variables (the bindable slots) are shared across every
// translation unit by the language, so a Bind* in any TU reaches the inline
// seam callers in all TUs — no per-TU stale binding.

#include "../src/graphics/train_seams.h"

#include <cmath>
#include <cstdio>

namespace {
int g_checks = 0;
int g_fails = 0;
void closef(float got, float want, const char* what) {
  g_checks++;
  if (std::fabs(got - want) > 1e-5f) {
    std::printf("[FAIL] %s: got %f want %f\n", what, got, want);
    g_fails++;
  }
}
void eq(int got, int want, const char* what) {
  g_checks++;
  if (got != want) {
    std::printf("[FAIL] %s: got %d want %d\n", what, got, want);
    g_fails++;
  }
}
void ok(bool cond, const char* what) {
  g_checks++;
  if (!cond) {
    std::printf("[FAIL] %s\n", what);
    g_fails++;
  }
}

using namespace dgf::gfx;

// ── Bound implementations (used to verify the Bind* dispatch) ──────────────
CameraMatrices g_boundCam{};
const CameraMatrices* boundCamFn(uint32_t) { return &g_boundCam; }
int g_boundCull = 42;
int boundCullFn(uint32_t, const ALMatrix&, uint32_t) { return g_boundCull; }
TrainObjCtl g_boundObj;
TrainObjCtl* boundObjFn(uint32_t h) { return h ? &g_boundObj : nullptr; }
uint32_t g_boundSub[8] = {0, 1, 2, 3, 4, 5, 6, 7};
uint32_t* boundSubFn(uint32_t h) { return h ? g_boundSub : nullptr; }
}  // namespace

int main() {
  // ── 1. Fallbacks (all slots unbound) ─────────────────────────────────────
  {
    // wgpGetCamera: identity view (diag 1) + identity proj (diag 1).
    const CameraMatrices& cam = wgpGetCamera(0x1234);
    closef(cam.view.m[0][0], 1.0f, "fb.view.r00");
    closef(cam.view.m[1][1], 1.0f, "fb.view.r11");
    closef(cam.view.m[2][2], 1.0f, "fb.view.r22");
    closef(cam.view.m[0][1], 0.0f, "fb.view.r01");
    closef(cam.proj.m[0][0], 1.0f, "fb.proj.m00");
    closef(cam.proj.m[1][1], 1.0f, "fb.proj.m11");
    closef(cam.proj.m[2][2], 1.0f, "fb.proj.m22");
    closef(cam.proj.m[3][3], 1.0f, "fb.proj.m33");
    closef(cam.proj.m[0][1], 0.0f, "fb.proj.m01");

    // pdbCheckBound: 0 (documented in-bounds default — renders, not culls).
    ALMatrix wm{};
    eq(pdbCheckBound(0x1234, wm, 0x5678), 0, "fb.cull");
    ok(resolveObj(0) == nullptr, "fb.resolveObj0");
    ok(resolveSubArray(0x9999) == nullptr, "fb.resolveSubArray");
    ok(resolveSubArray(0) == nullptr, "fb.resolveSubArray0");
  }

  // ── 2. Bind* dispatch (binding changes the behaviour) ────────────────────
  {
    // Bind the camera (a sentinel distinct from the identity fallback).
    g_boundCam = CameraMatrices{};
    g_boundCam.view.m[0][0] = 2.0f;
    BindWgpGetCamera(boundCamFn);
    const CameraMatrices& cam = wgpGetCamera(0x1234);
    closef(cam.view.m[0][0], 2.0f, "bind.view.r00");

    // Bind the cull.
    BindPdbCheckBound(boundCullFn);
    ALMatrix wm{};
    eq(pdbCheckBound(0x1234, wm, 0x5678), 42, "bind.cull");

    // Bind the resolvers.
    BindResolveObj(boundObjFn);
    ok(resolveObj(0x9999) == &g_boundObj, "bind.resolveObj");
    ok(resolveObj(0) == nullptr, "bind.resolveObj0");
    BindResolveSubArray(boundSubFn);
    ok(resolveSubArray(0x9999) == g_boundSub, "bind.resolveSubArray");
    ok(resolveSubArray(0) == nullptr, "bind.resolveSubArray0");
  }

  if (g_fails == 0)
    std::printf("ALL OK (train_seams: %d checks)\n", g_checks);
  return g_fails == 0 ? 0 : 1;
}
