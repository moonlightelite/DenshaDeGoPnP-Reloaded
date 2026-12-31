// view_chain_test.cpp - the two-point camera chain of the exterior and the special views (src/graphics/al_camera_chain.h twoPointCameraVecs / twoPointCameraMvp).
//
//   (1) the near plane follows the live ViewType (SetAfterUpdateFunc 0x19e74c: ViewType > 1 -> 0.9f, else 5.0f);
//   (2) the seam-free WinSetView basis (camera.h winViewBasisTwoPoint) equals the WinSetViewXYZ basis with rx = ry = 0 (winViewBasis), the identity the window code relies on;
//   (3) the uMVPMatrix of a baked world draw projects a world point to the same clip coordinates as a double-precision evaluation of the original's chain
//       (BaseVector = A, CameraVec0 = R_A * ofsA, CameraVec1 = B + R_B * ofsB - A, roll about the view axis, P = Frustum(n = 0.9, f = 600));
//   (4) the recorded frames of the original (tests/view_chain_data.h, cut by tools/lane/mk_view_chain_data.py from tools/lane/orig_view_sync.sh captures), when present.
#include <cmath>
#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../src/graphics/al_camera_chain.h"
#if __has_include("view_chain_data.h")
#include "view_chain_data.h"
#define HAVE_VIEW_CHAIN_DATA 1
#endif

using namespace dgf::gfx;

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)
static float fb(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t bb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

int main() {
    // (1) the near plane of SetProj
    CHECK(alCameraNearForViewType(0) == 5.0f && alCameraNearForViewType(1) == 5.0f, "ViewType 0 / 1 keep the 5.0 near plane");
    CHECK(bb(alCameraNearForViewType(2)) == 0x3f666666u && bb(alCameraNearForViewType(3)) == 0x3f666666u && bb(alCameraNearForViewType(8)) == 0x3f666666u,
          "ViewType 2 .. 8 use 0.9f (0x3f666666)");

    // (2) WinSetView basis == WinSetViewXYZ basis with rx = ry = 0
    {
        const float eyes[4][3] = {{0.0f, 0.0f, 0.0f}, {-7.28f, 2.52f, 3.2f}, {12.5f, -1.25f, 80.0f}, {-0.3f, 4.1f, -6.6f}};
        const float looks[4][3] = {{50.0f, 2.0f, 30.0f}, {-1.4f, -0.2f, 56.1f}, {-20.0f, 3.0f, 10.0f}, {-90.0f, 40.0f, 0.5f}};
        const float rolls[4] = {0.0f, -0.0872665f, 0.1047198f, 0.5f};
        int same = 0;
        for (int i = 0; i < 4; ++i) {
            ALVector u1, f1, u2, f2;
            const ALVector e{eyes[i][0], eyes[i][1], eyes[i][2]}, l{looks[i][0], looks[i][1], looks[i][2]};
            winViewBasisTwoPoint(e, l, rolls[i], u1, f1);
            winViewBasis(e, l, 0.0f, 0.0f, rolls[i], u2, f2);
            const bool eq = bb(u1.x) == bb(u2.x) && bb(u1.y) == bb(u2.y) && bb(u1.z) == bb(u2.z) && bb(f1.x) == bb(f2.x) && bb(f1.y) == bb(f2.y) && bb(f1.z) == bb(f2.z);
            const bool near = std::fabs(u1.x - u2.x) < 1e-6f && std::fabs(u1.y - u2.y) < 1e-6f && std::fabs(u1.z - u2.z) < 1e-6f && std::fabs(f1.x - f2.x) < 1e-6f &&
                              std::fabs(f1.y - f2.y) < 1e-6f && std::fabs(f1.z - f2.z) < 1e-6f;
            if (eq) ++same;
            CHECK(near, "basis %d: WinSetView and WinSetViewXYZ(0, 0, roll) agree to 1e-6", i);
        }
        std::printf("[info] winViewBasisTwoPoint is bit-identical to winViewBasis(rx = ry = 0) in %d of 4 cases\n", same);
    }

    // (3) a baked world draw of a synthetic two-point camera: the camera looks at the look point (CameraVec1 + A), the eye is A + CameraVec0, and the roll turns the picture about the view axis
    {
        TwoPointCameraIn in;
        in.valid = true;
        const float A[3] = {-1994.0f, -3.0f, 6865.0f}, Ad[3] = {-0.55f, 0.0f, 0.83f}, Bp[3] = {-2010.0f, -3.0f, 6900.0f}, Bd[3] = {-0.40f, 0.0f, 0.92f};
        for (int k = 0; k < 3; ++k) { in.a[k] = A[k]; in.aDir[k] = Ad[k]; in.b[k] = Bp[k]; in.bDir[k] = Bd[k]; }
        in.ofsA[0] = -1.52f; in.ofsA[1] = 5.18f; in.ofsA[2] = -5.40f;
        in.ofsB[0] = 2.91f; in.ofsB[1] = 0.90f; in.ofsB[2] = 0.0f;
        const float rolls[3] = {0.0f, -0.0872665f, 0.1047198f};
        double rollMeasured[3] = {0, 0, 0};
        for (int ri = 0; ri < 3; ++ri) {
            in.roll = rolls[ri];
            float cv0[3], cv1[3];
            twoPointCameraVecs(in, cv0, cv1);
            float mvp[16];
            twoPointCameraMvp(in, 3, 1280, 720, mvp);
            const double eye[3] = {A[0] + cv0[0], A[1] + cv0[1], A[2] + cv0[2]};
            double f[3] = {A[0] + cv1[0] - eye[0], A[1] + cv1[1] - eye[1], A[2] + cv1[2] - eye[2]};
            const double fn = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
            for (double& c : f) c /= fn;
            auto clip = [&](const double p[3], double c[4]) {
                for (int r = 0; r < 4; ++r) c[r] = mvp[0 * 4 + r] * p[0] + mvp[1 * 4 + r] * p[1] + mvp[2 * 4 + r] * p[2] + mvp[3 * 4 + r];
            };
            for (double t : {10.0, 40.0}) {
                const double p[3] = {eye[0] + f[0] * t, eye[1] + f[1] * t, eye[2] + f[2] * t};
                double c[4];
                clip(p, c);
                CHECK(std::fabs(c[0] / c[3]) < 2e-3 && std::fabs(c[1] / c[3]) < 2e-3 && std::fabs(c[3] - t) < 2e-2, "roll %.4f: the look direction projects to the screen centre at w = %.0f (ndc %.5f %.5f, w %.4f)", rolls[ri], t, c[0] / c[3], c[1] / c[3], c[3]);
            }
            // the world vertical 5 m above a point 30 m ahead: its screen direction is turned by the roll
            const double p0[3] = {eye[0] + f[0] * 30.0, eye[1] + f[1] * 30.0, eye[2] + f[2] * 30.0};
            const double p1[3] = {p0[0], p0[1] + 5.0, p0[2]};
            double c0[4], c1[4];
            clip(p0, c0);
            clip(p1, c1);
            const double dx = (c1[0] / c1[3] - c0[0] / c0[3]) * (1280.0 / 720.0), dy = c1[1] / c1[3] - c0[1] / c0[3];   // aspect-corrected screen direction (x right, y up)
            rollMeasured[ri] = std::atan2(dx, dy);
        }
        // the roll of the camera turns the picture by |roll| against the unrolled one (the sign is the sceVu0RotMatrixZ convention of the original)
        CHECK(std::fabs(std::fabs(rollMeasured[1] - rollMeasured[0]) - 0.0872665) < 2e-3, "roll -0.0873 turns the picture by 0.0873 rad (measured %.5f)", std::fabs(rollMeasured[1] - rollMeasured[0]));
        CHECK(std::fabs(std::fabs(rollMeasured[2] - rollMeasured[0]) - 0.1047198) < 2e-3, "roll +0.1047 turns the picture by 0.1047 rad (measured %.5f)", std::fabs(rollMeasured[2] - rollMeasured[0]));
        CHECK((rollMeasured[1] - rollMeasured[0]) * (rollMeasured[2] - rollMeasured[0]) < 0.0, "opposite rolls turn the picture in opposite directions");
        float cv0[3], cv1[3];
        in.roll = 0.0f;
        twoPointCameraVecs(in, cv0, cv1);
        // CameraVec0 is relative to A: |cv0| is the offset length, not a world coordinate
        CHECK(std::fabs(cv0[0]) < 20.0f && std::fabs(cv0[2]) < 20.0f, "CameraVec0 is base-relative (%.3f %.3f %.3f)", cv0[0], cv0[1], cv0[2]);
        // setCameraLib's y offsets land on the base-space vectors
        TwoPointCameraIn in2 = in;
        in2.yAdd0 = 4.8f; in2.yAdd1 = 2.0f;
        float e0[3], e1[3];
        twoPointCameraVecs(in2, e0, e1);
        CHECK(e0[1] == cv0[1] + 4.8f && e1[1] == cv1[1] + 2.0f && e0[0] == cv0[0] && e1[2] == cv1[2], "yAdd0 / yAdd1 add to CameraVec0.y / CameraVec1.y only");
    }

#ifdef HAVE_VIEW_CHAIN_DATA
    {
        int tOk = 0, tAll = 0;
        for (int i = 0; i < kViewChainFrameCount; ++i) {
            const ViewChainFrame& F = kViewChainFrames[i];
            const float cv0[3] = {fb(F.cv0[0]), fb(F.cv0[1]), fb(F.cv0[2])};
            const float cv1[3] = {fb(F.cv1[0]), fb(F.cv1[1]), fb(F.cv1[2])};
            const float bv[3] = {fb(F.bv[0]), fb(F.bv[1]), fb(F.bv[2])};
            float out[16];
            const ALVector eye{cv0[0], cv0[1], cv0[2]}, lookV{cv1[0], cv1[1], cv1[2]};
            ALVector up, fwd;
            if (F.xyz) winViewBasis(eye, lookV, fb(F.rx), fb(F.ry), fb(F.roll), up, fwd);
            else winViewBasisTwoPoint(eye, lookV, fb(F.roll), up, fwd);
            alCameraMvpFromBlock(up, fwd, eye, bv, 1280, 720, alCameraNearForViewType(F.vt), kAlCameraFar, out);
            int ok = 0;
            for (int k = 0; k < 16; ++k) {
                ++tAll;
                if (bb(out[k]) == F.mvp[k]) { ++tOk; ++ok; }
            }
            CHECK(ok == 16, "frame %d (swap %d, ViewType %d): uMVPMatrix %d/16 bit-exact from the recorded CameraVec0 / CameraVec1 / roll / BaseVector", i, F.swap, F.vt, ok);
        }
        std::printf("[info] recorded frames: %d of %d matrix entries bit-exact\n", tOk, tAll);
    }
#endif
    std::printf("[%s] view chain\n", g_fail ? "FAIL" : "PASS");
    return g_fail ? 1 : 0;
}
