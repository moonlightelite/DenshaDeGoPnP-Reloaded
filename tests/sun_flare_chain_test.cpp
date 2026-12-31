// sun_flare_chain_test.cpp - the flare objects as direct draws (src/graphics/sun_flare_chain.h): the matrix VP * A * L applied to the raw s16 positions must put every vertex where the old
// world-space billboard (the renderer's CPU bake: so + rr x + uu y + f z of the law-applied model position, under the absolute world matrix) puts it, to a small fraction of a pixel, and
// the recorded shape of the original's matrices must hold: the rotation block of V * A is a diagonal (the entries of the matrix are P's diagonal scaled by the law, plus a translation).
// The geometry-agnostic part (the sign of the billboard's z, the law, the base-relative translation) is checked on constructed cameras; bit-exactness against the original's recorded uMVPMatrix
// is a lane measurement (the Tokaido 44 start frame's sun box, local/research/coverage_sweep_2026-11-14.md), not a unit test.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../src/graphics/sun_flare_chain.h"

using namespace dgf::gfx;

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

struct Cam { float eye[3], fwd[3], up[3], base[3]; };

// clip = M * (x y z 1), M column-major (GL upload order)
static void clip(const float m[16], double x, double y, double z, double out[4]) {
    for (int r = 0; r < 4; ++r) out[r] = m[0 * 4 + r] * x + m[1 * 4 + r] * y + m[2 * 4 + r] * z + m[3 * 4 + r];
}

int main() {
    const int W = 1280, H = 720;
    const Cam cams[3] = {
        {{0.0f, 2.64f, 1.3f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {-2005.5f, 5.2f, 6900.25f}},
        {{0.4f, 2.7f, 1.3f}, {0.31f, 0.08f, 0.945f}, {0.0f, 1.0f, 0.0f}, {321.28f, 123.12f, -4510.75f}},
        {{-0.2f, 2.6f, 1.2f}, {-0.6f, 0.15f, 0.78f}, {0.01f, 0.999f, 0.0f}, {15216.7f, 74.8f, -14028.4f}},
    };
    // the Tokaido 44 flare meshes: sun_0 (raw +-23323 / +-23016, extent 40.07 over 32767), sun0_0 (+-23090, +-23249, z 0.7125), sun2_0 (the glow)
    struct Mesh { float s; float off[3]; float raw[4][3]; } meshes[3] = {
        {40.07f / 23016.0f * 0.7f, {0.0f, 0.0f, 0.0f}, {{23323, -23016, 0}, {23323, 23016, 0}, {-23323, 23016, 0}, {-23323, -23016, 0}}},
        {39.80f / 23090.0f, {0.0f, 0.0f, 0.7125f}, {{23090, 23249, 0}, {-23090, 23249, 0}, {-23090, -23249, 0}, {23090, -23249, 0}}},
        {0.0043f, {0.0f, 0.0f, -5.0f}, {{2194, 18051, 0}, {-18537, 18051, 0}, {-18537, -2680, 0}, {22926, -23411, 0}}},
    };
    const float sunDir[3] = {-210.0f, 140.0f, 430.0f};
    double worst = 0.0;
    int checked = 0;
    for (const Cam& c : cams) {
        const ALVector up{c.up[0], c.up[1], c.up[2]}, fwd{c.fwd[0], c.fwd[1], c.fwd[2]}, eye{c.eye[0], c.eye[1], c.eye[2]};
        float worldMvp[16];
        CabCameraChainDetail det;
        alCameraMvpFromBlock(up, fwd, eye, c.base, W, H, kAlCameraNear, kAlCameraFar, worldMvp, &det);
        // the old CPU bake's basis: f = normalised forward, rr = f x up (normalised), uu = rr x f (renderer writeBgModelPackets, cam.center - cam.eye = forward)
        double f[3] = {c.fwd[0], c.fwd[1], c.fwd[2]};
        const double fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        for (double& q : f) q /= fl;
        double rr[3] = {f[1] * c.up[2] - f[2] * c.up[1], f[2] * c.up[0] - f[0] * c.up[2], f[0] * c.up[1] - f[1] * c.up[0]};
        const double rl = std::sqrt(rr[0] * rr[0] + rr[1] * rr[1] + rr[2] * rr[2]);
        for (double& q : rr) q /= rl;
        const double uu[3] = {rr[1] * f[2] - rr[2] * f[1], rr[2] * f[0] - rr[0] * f[2], rr[0] * f[1] - rr[1] * f[0]};
        const float rel[3] = {sunDir[0], sunDir[1], sunDir[2]};   // so == the BaseVector: the position relative to the base is SunPos
        const float rrf[3] = {float(rr[0]), float(rr[1]), float(rr[2])}, uuf[3] = {float(uu[0]), float(uu[1]), float(uu[2])}, ff[3] = {float(f[0]), float(f[1]), float(f[2])};
        for (const Mesh& m : meshes) {
            float M[16];
            sunFlareMvp(det.vp, rrf, uuf, ff, rel, m.s, m.off, M);
            // the rotation block of V * A is a diagonal: the matrix' xy entries are the projection diagonal scaled by the law (no cross terms beyond the float noise of the unit basis)
            CHECK(std::fabs(M[1]) < 1e-5f * std::fabs(M[0]) + 1e-9f && std::fabs(M[4]) < 1e-5f * std::fabs(M[5]) + 1e-9f, "no cross terms in the flare matrix (%g %g)", M[1], M[4]);
            for (int v = 0; v < 4; ++v) {
                const double mx = m.raw[v][0] * double(m.s) + m.off[0], my = m.raw[v][1] * double(m.s) + m.off[1], mz = m.raw[v][2] * double(m.s) + m.off[2];
                // old path: the absolute world position (so = base) under the absolute world matrix
                const double wx = double(c.base[0]) + sunDir[0] + rr[0] * mx + uu[0] * my + f[0] * mz;
                const double wy = double(c.base[1]) + sunDir[1] + rr[1] * mx + uu[1] * my + f[1] * mz;
                const double wz = double(c.base[2]) + sunDir[2] + rr[2] * mx + uu[2] * my + f[2] * mz;
                double a[4], b[4];
                clip(worldMvp, wx, wy, wz, a);
                clip(M, m.raw[v][0], m.raw[v][1], m.raw[v][2], b);
                const double axn = a[0] / a[3] * (W * 0.5), ayn = a[1] / a[3] * (H * 0.5);
                const double bxn = b[0] / b[3] * (W * 0.5), byn = b[1] / b[3] * (H * 0.5);
                const double d = std::hypot(axn - bxn, ayn - byn);
                worst = std::max(worst, d);
                ++checked;
                CHECK(d < 0.02, "vertex (%g, %g, %g): direct path %.4f, %.4f px, world path %.4f, %.4f px (%.4f px apart)", double(m.raw[v][0]), double(m.raw[v][1]), double(m.raw[v][2]), bxn, byn, axn, ayn, d);
                CHECK(b[3] > 0.0, "the flare is in front of the camera (clip w %g)", b[3]);
            }
        }
    }
    std::printf("[%s] sun flare chain: %d vertices of 3 cameras x 3 meshes, direct path against the world-space billboard: worst %.5f px\n", g_fail ? "FAIL" : "PASS", checked, worst);

    // The same node chain with a ROUTE basis instead of the billboard: the cab headlight patch (train__front_flare_0.ams, InitTrainLight 0x1db6a8; the renderer's trainLightPlacement
    // gives origin + axisX / axisY / axisZ) about 4 m in front of the camera. Camera base at the world origin so that the float world matrix of the reference path is not itself the
    // limit (far from the origin it is, which is the point of the direct path).
    {
        const Cam c = {{0.0f, 2.64f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
        const ALVector up{c.up[0], c.up[1], c.up[2]}, fwd{c.fwd[0], c.fwd[1], c.fwd[2]}, eye{c.eye[0], c.eye[1], c.eye[2]};
        float worldMvp[16];
        CabCameraChainDetail det;
        alCameraMvpFromBlock(up, fwd, eye, c.base, W, H, kAlCameraNear, kAlCameraFar, worldMvp, &det);
        const double yaw = 0.35, pitch = 0.05;   // a curve and a grade: a basis that is not axis aligned
        const double ax[3] = {std::cos(yaw), 0.0, -std::sin(yaw)};
        const double az[3] = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
        const double ay[3] = {az[1] * ax[2] - az[2] * ax[1], az[2] * ax[0] - az[0] * ax[2], az[0] * ax[1] - az[1] * ax[0]};
        const float axf[3] = {float(ax[0]), float(ax[1]), float(ax[2])}, ayf[3] = {float(ay[0]), float(ay[1]), float(ay[2])}, azf[3] = {float(az[0]), float(az[1]), float(az[2])};
        const double origin[3] = {0.31, 0.02, 2.8};   // 2.8 m ahead on the route, at rail level
        const float rel[3] = {float(origin[0] - c.base[0]), float(origin[1] - c.base[1]), float(origin[2] - c.base[2])};
        const float s = 3.0f / 22339.0f, off[3] = {0.0f, 0.0f, 0.0f};
        const float raw[4][3] = {{-19013, -17649, 0}, {2480, -17649, 0}, {2480, 22339, 0}, {-19013, 22339, 0}};
        float M[16];
        sunFlareMvp(det.vp, axf, ayf, azf, rel, s, off, M);
        double worstLight = 0.0;
        for (int v = 0; v < 4; ++v) {
            const double mx = raw[v][0] * double(s), my = raw[v][1] * double(s), mz = raw[v][2] * double(s);
            const double wx = origin[0] + ax[0] * mx + ay[0] * my + az[0] * mz;
            const double wy = origin[1] + ax[1] * mx + ay[1] * my + az[1] * mz;
            const double wz = origin[2] + ax[2] * mx + ay[2] * my + az[2] * mz;
            double a[4], b[4];
            clip(worldMvp, wx, wy, wz, a);
            clip(M, raw[v][0], raw[v][1], raw[v][2], b);
            const double d = std::hypot(a[0] / a[3] * (W * 0.5) - b[0] / b[3] * (W * 0.5), a[1] / a[3] * (H * 0.5) - b[1] / b[3] * (H * 0.5));
            worstLight = std::max(worstLight, d);
            CHECK(d < 0.02, "headlight vertex %d: direct path against the world path %.4f px apart", v, d);
            CHECK(b[3] > 0.0 && b[3] < 20.0, "the headlight patch is a few metres in front of the camera (clip w %g)", b[3]);
        }
        std::printf("[%s] headlight patch node (route basis, 4 vertices), direct path against the world path: worst %.5f px\n", g_fail ? "FAIL" : "PASS", worstLight);
    }
    return g_fail ? 1 : 0;
}
