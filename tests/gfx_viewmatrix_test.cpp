// gfx_viewmatrix_test.cpp — viewFinalToMatrix44 builder tests.
//
// The helper (graphics/track_render.h) builds the BASE-SPACE world->view
// matrix from the world-space viewFinal (eye/look) + the camera Euler rot +
// the baseVector. track_render.h applies the result to (rail - baseVector),
// so the matrix must be base-space: the base-space eye (eye - base) maps to
// the origin in view space.
//
// Invariants verified:
//   1. The base-space eye maps to (0,0,0) in view space (view * bEye = 0).
//   2. The top 3x3 is orthonormal (rows are unit, mutually orthogonal).
//   3. A base offset that equals the eye cancels (bEye = 0).
//   4. A nonzero base (bEye != 0) still maps bEye to the origin.
//   5. A nonzero rot changes the matrix (the rot is NOT dropped).
//
// Pure math — no GL/audio device, no state touched.

#define DGF_NO_RENDER
#include "../src/graphics/track_render.h"
#include <cmath>
#include <cstdio>

using namespace dgf;
using namespace dgf::gfx;

static int g_checks = 0;
static int g_fails  = 0;
static void check(bool cond, const char* what) {
    g_checks++;
    if (cond) std::printf("[PASS] %s\n", what);
    else { g_fails++; std::printf("[FAIL] %s\n", what); }
}
static bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

// Apply a 4x4 matrix to a homogeneous point (x,y,z,1) -> (x',y',z').
static void apply44(const ALMatrix44& m, const float p[3], float out[3]) {
    out[0] = m.m[0][0]*p[0] + m.m[0][1]*p[1] + m.m[0][2]*p[2] + m.m[0][3];
    out[1] = m.m[1][0]*p[0] + m.m[1][1]*p[1] + m.m[1][2]*p[2] + m.m[1][3];
    out[2] = m.m[2][0]*p[0] + m.m[2][1]*p[1] + m.m[2][2]*p[2] + m.m[2][3];
}

static bool top3x3Orthonormal(const ALMatrix44& m, float eps = 1e-3f) {
    for (int i = 0; i < 3; ++i) {
        float norm2 = m.m[i][0]*m.m[i][0] + m.m[i][1]*m.m[i][1] + m.m[i][2]*m.m[i][2];
        if (std::fabs(norm2 - 1.0f) > eps) return false;
    }
    for (int i = 0; i < 3; ++i)
        for (int j = i+1; j < 3; ++j) {
            float dot = m.m[i][0]*m.m[j][0] + m.m[i][1]*m.m[j][1] + m.m[i][2]*m.m[j][2];
            if (std::fabs(dot) > eps) return false;
        }
    return true;
}

int main() {
    const float zero[3] = {0.0f, 0.0f, 0.0f};

    // ── Case 1: no rot, +Z look, no base. eye at origin, looking +Z. ──────
    {
        const float eye[3]  = {0.0f, 0.0f, 0.0f};
        const float look[3] = {0.0f, 0.0f, 10.0f};
        const float rot[3]  = {0.0f, 0.0f, 0.0f};
        const ALMatrix44 v = viewFinalToMatrix44(eye, look, rot, zero);
        float o[3];
        apply44(v, zero, o);
        check(approx(o[0],0,1e-3f) && approx(o[1],0,1e-3f) && approx(o[2],0,1e-3f),
              "case1: base-space eye maps to view origin");
        check(top3x3Orthonormal(v), "case1: top 3x3 orthonormal");
    }

    // ── Case 2: base offset == eye (bEye = 0). Same view as case 1. ───────
    {
        const float eye[3]  = {100.0f, 0.0f, 50.0f};
        const float look[3] = {100.0f, 0.0f, 60.0f};
        const float rot[3]  = {0.0f, 0.0f, 0.0f};
        const float base[3] = {100.0f, 0.0f, 50.0f};
        const ALMatrix44 v = viewFinalToMatrix44(eye, look, rot, base);
        float o[3];
        apply44(v, zero, o);   // bEye = eye - base = 0
        check(approx(o[0],0,1e-3f) && approx(o[1],0,1e-3f) && approx(o[2],0,1e-3f),
              "case2: base==eye cancels, bEye maps to view origin");
        check(top3x3Orthonormal(v), "case2: top 3x3 orthonormal");
    }

    // ── Case 3: nonzero base (bEye != 0). bEye must still map to origin. ──
    {
        const float eye[3]  = {5.0f, 2.0f, -7.0f};
        const float look[3] = {5.0f, 2.0f, 3.0f};   // +Z look from eye
        const float rot[3]  = {0.0f, 0.0f, 0.0f};
        const float base[3] = {1.0f, 0.5f, 2.0f};
        const ALMatrix44 v = viewFinalToMatrix44(eye, look, rot, base);
        float bEye[3] = { eye[0]-base[0], eye[1]-base[1], eye[2]-base[2] };
        float o[3];
        apply44(v, bEye, o);
        check(approx(o[0],0,1e-3f) && approx(o[1],0,1e-3f) && approx(o[2],0,1e-3f),
              "case3: nonzero bEye maps to view origin");
        check(top3x3Orthonormal(v), "case3: top 3x3 orthonormal");
    }

    // ── Case 4: 90-degree yaw rot. Eye still maps to origin; view rotates. ─
    {
        const float eye[3]  = {0.0f, 0.0f, 0.0f};
        const float look[3] = {0.0f, 0.0f, 10.0f};
        const float rot[3]  = {0.0f, 3.14159265f/2.0f, 0.0f};  // ry = 90 deg
        const ALMatrix44 v  = viewFinalToMatrix44(eye, look, rot, zero);
        float o[3];
        apply44(v, zero, o);
        check(approx(o[0],0,1e-3f) && approx(o[1],0,1e-3f) && approx(o[2],0,1e-3f),
              "case4: eye maps to origin under yaw rot");
        check(top3x3Orthonormal(v), "case4: top 3x3 orthonormal under yaw rot");
    }

    // ── Case 5: rot distinguishes from no-rot (the rot is NOT dropped). ───
    {
        const float eye[3]  = {0.0f, 0.0f, 0.0f};
        const float look[3] = {0.0f, 0.0f, 10.0f};
        const float rot0[3] = {0.0f, 0.0f, 0.0f};
        const float rot1[3] = {0.0f, 0.0f, 3.14159265f/2.0f};  // rz = 90 deg
        const ALMatrix44 v0 = viewFinalToMatrix44(eye, look, rot0, zero);
        const ALMatrix44 v1 = viewFinalToMatrix44(eye, look, rot1, zero);
        bool differ = false;
        for (int i = 0; i < 3 && !differ; ++i)
            for (int j = 0; j < 3; ++j)
                if (std::fabs(v0.m[i][j] - v1.m[i][j]) > 1e-3f) { differ = true; break; }
        check(differ, "case5: nonzero rz changes the view matrix (rot not dropped)");
    }

    // ── Case 6: the buildTrackRenderState builder (calls the helper). ────
    {
        GameState s;
        s.viewFinal.eye[0]=0; s.viewFinal.eye[1]=0; s.viewFinal.eye[2]=0;
        s.viewFinal.look[0]=0; s.viewFinal.look[1]=0; s.viewFinal.look[2]=10;
        s.viewFinal.rot[0]=0; s.viewFinal.rot[1]=0; s.viewFinal.rot[2]=0;
        s.viewFinal.set = true;
        s.baseVector[0]=0; s.baseVector[1]=0; s.baseVector[2]=0;
        s.viewTypeNative = 1;
        // Set the raw base color (the builder copies it raw, NOT /255).
        for (int i = 0; i < 4; ++i) bgstate::g_bgBaseColor[i] = 128;
        RAIL_TAG rail[2] = {};
        rail[0].x=0; rail[0].y=0; rail[0].z=0; rail[0].rail_type_flags=0x0001;
        rail[1].x=1; rail[1].y=0; rail[1].z=1; rail[1].rail_type_flags=0x8001;
        const TrackRenderState st = buildTrackRenderState(s, rail, 2);
        check(st.viewType == 1, "builder: viewType = viewTypeNative");
        check(approx(st.basePos.x,0,1e-5f) && approx(st.basePos.y,0,1e-5f)
              && approx(st.basePos.z,0,1e-5f), "builder: basePos = baseVector");
        // baseColor: the RAW g_bgBaseColor (default 128), NOT /255.
        check(approx(st.baseColor[0], 128.0f, 1e-3f),
              "builder: baseColor raw 128 (not /255)");
        // viewMatrix: the base-space eye maps to the origin, orthonormal.
        float o[3];
        apply44(st.viewMatrix, zero, o);
        check(approx(o[0],0,1e-3f) && approx(o[1],0,1e-3f) && approx(o[2],0,1e-3f),
              "builder: viewMatrix maps base-space eye to origin");
        check(top3x3Orthonormal(st.viewMatrix), "builder: viewMatrix top 3x3 orthonormal");
    }

    // ── Case 7: degenerate eye==look -> identity view, no NaN. ───────────
    {
        GameState s;
        s.viewFinal.eye[0]=0; s.viewFinal.eye[1]=0; s.viewFinal.eye[2]=0;
        s.viewFinal.look[0]=0; s.viewFinal.look[1]=0; s.viewFinal.look[2]=0; // degenerate
        s.viewFinal.rot[0]=0; s.viewFinal.rot[1]=0; s.viewFinal.rot[2]=0;
        s.viewFinal.set = true;
        s.baseVector[0]=0; s.baseVector[1]=0; s.baseVector[2]=0;
        s.viewTypeNative = 1;
        RAIL_TAG rail[1] = {};
        rail[0].rail_type_flags = 0x8001;
        const TrackRenderState st = buildTrackRenderState(s, rail, 1);
        bool identity = true;
        for (int i = 0; i < 3 && identity; ++i)
            for (int j = 0; j < 3; ++j)
                if (std::fabs(st.viewMatrix.m[i][j] - (i==j ? 1.0f : 0.0f)) > 1e-6f)
                    { identity = false; break; }
        check(identity, "builder: degenerate eye==look -> identity view");
        bool noNaN = true;
        for (int i = 0; i < 4 && noNaN; ++i)
            for (int j = 0; j < 4; ++j)
                if (std::isnan(st.viewMatrix.m[i][j])) { noNaN = false; break; }
        check(noNaN, "builder: degenerate eye==look -> no NaN in the matrix");
    }

    std::printf("\n%d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
