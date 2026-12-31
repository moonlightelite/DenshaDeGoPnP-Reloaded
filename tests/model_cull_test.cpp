// model_cull_test.cpp - the original's per-model frustum test (src/graphics/model_cull.h: ALCameraImp::CheckVisibilityState 0x329478 and the plane constants of
// CalcProjection 0x328790).
//
//   (1) the plane constants are unit-length side planes through the camera origin whose half angles are the camera's (tan(fov / 2) = kAlTanHalfFovBits, aspect = vpW / vpH);
//   (2) the six-plane state of a sphere against a double-precision evaluation of the same geometry (outside = 2, partial = 1, inside = 0), on a grid of centres and radii in
//       three poses (the identity, a yawed / pitched one, an eye away from the origin); the cases within float error of a plane are skipped;
//   (3) the near / far rule of the listing (zv - r <= -near, zv + r >= -far): a sphere whose far edge reaches 4.85 m ahead is outside the 5.0 near plane, one reaching 6.10 m is not, the far
//       plane is 600 m. (The recorded frames agree for the Yamanote 01 start - tools/lane/rail_cull_state.py - but the Osaka 32 / Tokaido 44 starts draw one instance at 4.55 m / 3.41 m: the
//       stale nodes of the pipeline, local/research/rail_lod_lag_2026-11-12.md; this test pins the implementation of the listing, not that data);
//   (4) the byte order of the listed instruction sequence: a sphere on a side plane's boundary is `outside` iff centre distance < -r (strict), partial at equality.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "../src/graphics/model_cull.h"

using namespace dgf::gfx;

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

// Reference: view-space point from the 3x4 matrix, planes in double.
struct Ref {
    double near_, far_, tanx, tany;
    double V[3][4];
};
static int refState(const Ref& R, const double c[3], double r, double* margin) {
    double v[3];
    for (int i = 0; i < 3; ++i) v[i] = R.V[i][0] * c[0] + R.V[i][1] * c[1] + R.V[i][2] * c[2] + R.V[i][3];
    // AL view space: the camera looks along -z; distance in front d = -z
    const double d = -v[2];
    double m = 1e30;
    auto upd = [&](double x) { if (x < m) m = x; };
    // near / far: the sphere must overlap [near, far]
    upd(d + r - R.near_);
    upd(R.far_ - (d - r));
    // side planes: n = (1, 0, -tanx)/|.| for the left edge etc. (inside = positive)
    const double nx = 1.0 / std::sqrt(1.0 + R.tanx * R.tanx);
    upd((v[0] * 1.0 - v[2] * R.tanx) * nx + r);
    upd((-v[0] * 1.0 - v[2] * R.tanx) * nx + r);
    const double ny = 1.0 / std::sqrt(1.0 + R.tany * R.tany);
    upd((-v[1] * 1.0 - v[2] * R.tany) * ny + r);
    upd((v[1] * 1.0 - v[2] * R.tany) * ny + r);
    *margin = m;
    if (m < 0) return 2;
    // fully inside every plane?
    double mi = 1e30;
    auto upi = [&](double x) { if (x < mi) mi = x; };
    upi(d - r - R.near_);
    upi(R.far_ - (d + r));
    upi((v[0] * 1.0 - v[2] * R.tanx) * nx - r);
    upi((-v[0] * 1.0 - v[2] * R.tanx) * nx - r);
    upi((-v[1] * 1.0 - v[2] * R.tany) * ny - r);
    upi((v[1] * 1.0 - v[2] * R.tany) * ny - r);
    return mi >= 0 ? 0 : 1;
}

static void pose(const ALVector& eye, const ALVector& fwd, const ALVector& up, int vpW, int vpH, ModelCullCamera& c, Ref& R) {
    buildModelCullCamera(c, up, fwd, eye, vpW, vpH, 5.0f, 600.0f);
    R.near_ = 5.0;
    R.far_ = 600.0;
    float t;
    const uint32_t tb = kAlTanHalfFovBits;
    std::memcpy(&t, &tb, 4);
    R.tany = t;
    R.tanx = static_cast<double>(t) * vpW / vpH;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) R.V[i][j] = c.V.m[i][j];
}

int main() {
    const int vpW = 1280, vpH = 720;
    // (1) plane constants
    {
        ModelCullCamera c;
        modelCullPlanes(vpW, vpH, c);
        const double na = std::sqrt(double(c.aX) * c.aX + double(c.aZ) * c.aZ), nb = std::sqrt(double(c.bX) * c.bX + double(c.bZ) * c.bZ);
        const double nc = std::sqrt(double(c.cY) * c.cY + double(c.cZ) * c.cZ), nd = std::sqrt(double(c.dY) * c.dY + double(c.dZ) * c.dZ);
        CHECK(std::fabs(na - 1.0) < 1e-6 && std::fabs(nb - 1.0) < 1e-6 && std::fabs(nc - 1.0) < 1e-6 && std::fabs(nd - 1.0) < 1e-6, "side plane normals have unit length (%g %g %g %g)", na, nb, nc, nd);
        float t;
        const uint32_t tb = kAlTanHalfFovBits;
        std::memcpy(&t, &tb, 4);
        // the left plane passes through x = -tanx * d at z = -d: n . p = aX * x + aZ * z = 0
        const double tanx = double(t) * vpW / vpH;
        CHECK(std::fabs(double(c.aX) * (-tanx) * 10.0 + double(c.aZ) * -10.0) < 1e-4, "left plane contains the edge ray (x = -tanx * d)");
        CHECK(std::fabs(double(c.bX) * (tanx) * 10.0 + double(c.bZ) * -10.0) < 1e-4, "right plane contains the edge ray (x = +tanx * d)");
        CHECK(std::fabs(double(c.cY) * (double(t)) * 10.0 + double(c.cZ) * -10.0) < 1e-4, "the +0x1ec plane (cY < 0) contains the upper edge ray (y = +tany * d)");
        CHECK(std::fabs(double(c.dY) * (-double(t)) * 10.0 + double(c.dZ) * -10.0) < 1e-4, "the +0x1fc plane (dY > 0) contains the lower edge ray (y = -tany * d)");
    }
    // (2) the grid against the reference
    struct Pose { ALVector eye, fwd, up; };
    Pose poses[3] = {
        {{0, 0, 0}, {0, 0, -1}, {0, 1, 0}},
        {{0, 0, 0}, {0.6f, -0.1f, -0.79f}, {0, 1, 0}},
        {{3.5f, 2.0f, -1.5f}, {-0.3f, 0.05f, -0.95f}, {0, 1, 0}},
    };
    int checked = 0, skipped = 0, byState[3] = {0, 0, 0};
    for (int pi = 0; pi < 3; ++pi) {
        ModelCullCamera c;
        Ref R;
        ALVector f = poses[pi].fwd;
        const float n = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        f = {f.x / n, f.y / n, f.z / n};
        pose(poses[pi].eye, f, poses[pi].up, vpW, vpH, c, R);
        for (int ix = -12; ix <= 12; ++ix)
            for (int iy = -5; iy <= 5; ++iy)
                for (int iz = -30; iz <= 4; ++iz)
                    for (float r : {0.0f, 0.5f, 2.95f, 12.6f, 40.0f}) {
                        const float p[3] = {ix * 7.3f, iy * 3.1f, iz * 17.0f};
                        double pd[3] = {p[0], p[1], p[2]}, margin;
                        const int want = refState(R, pd, r, &margin);
                        if (std::fabs(margin) < 1e-2) { ++skipped; continue; }   // within float error of a plane: the double and float orders may differ
                        // the inside / partial split needs the second margin: skip the cases within 1e-2 of fully-inside too
                        const int got = checkVisibilityState(c, p, r);
                        if (want != 2 && got != 2) {
                            // 0 / 1 split: re-evaluate with a shrunk radius to find boundary cases
                            double m2;
                            const int w2 = refState(R, pd, r + 1e-2, &m2), w3 = refState(R, pd, r > 1e-2 ? r - 1e-2 : 0.0, &m2);
                            if (w2 != w3) { ++skipped; continue; }
                        }
                        ++checked;
                        ++byState[want];
                        CHECK(got == want, "pose %d centre (%g %g %g) r %g: state %d, reference %d (margin %g)", pi, p[0], p[1], p[2], r, got, want, margin);
                    }
    }
    CHECK(checked > 3000 && byState[0] > 50 && byState[1] > 200 && byState[2] > 500, "the grid covers all three states (checked %d, skipped %d, inside %d partial %d outside %d)", checked, skipped,
          byState[0], byState[1], byState[2]);
    // (3) the near plane of the cab, as the listing reads it: a rail sphere (r 2.95) whose front edge is 4.85 m ahead is outside, one reaching 6.10 m is not
    {
        ModelCullCamera c;
        Ref R;
        pose({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, vpW, vpH, c, R);
        const float a[3] = {0.0f, 0.0f, -(4.85f - 2.95f)};   // centre 1.9 m ahead: zv - r = -1.9 + ... : the sphere's far edge reaches 4.85 m
        const float b[3] = {0.0f, 0.0f, -(6.10f - 2.95f)};
        CHECK(checkVisibilityState(c, a, 2.95f) == 2, "sphere reaching 4.85 m ahead is outside the 5.0 near plane");
        CHECK(checkVisibilityState(c, b, 2.95f) != 2, "sphere reaching 6.10 m ahead is not outside");
        const float far[3] = {0.0f, 0.0f, -700.0f};
        CHECK(checkVisibilityState(c, far, 50.0f) == 2 && checkVisibilityState(c, far, 150.0f) != 2, "far plane at 600 m");
    }
    // (4) equality on a plane: a centre exactly r outside the near plane is partial (the compare is `<=` for the near edge)
    {
        ModelCullCamera c;
        Ref R;
        pose({0, 0, 0}, {0, 0, -1}, {0, 1, 0}, vpW, vpH, c, R);
        const float p[3] = {0.0f, 0.0f, -2.0f};
        CHECK(checkVisibilityState(c, p, 3.0f) != 2, "zv - r = -5 equals -near: not outside");
    }
    if (g_fail) { std::printf("model_cull_test: %d failure(s)\n", g_fail); return 1; }
    std::printf("model_cull_test: OK (%d grid cases, %d skipped near a plane)\n", checked, skipped);
    return 0;
}
