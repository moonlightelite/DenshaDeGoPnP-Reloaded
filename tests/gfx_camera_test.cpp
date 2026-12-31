// gfx_camera_test.cpp — Tests for the L5 camera / window-view port
// (src/graphics/camera.h): the Camera/H_WIN layouts, the WinSetViewXYZ basis
// build (0x196724) against an INDEPENDENT expected flat-track view matrix,
// the pitch/yaw/cant rotation wiring, the view materializer's argument order,
// the d==a alias safety (fresh-temp witness), and the unbound-seam fallback.
//
// Expected-value sources (each independent of the L5 port itself):
//   * The flat-track view matrix is derived by hand from the camera
//     semantics (right/forward/up + inverse), not from the port.
//   * The single-axis (pitch/yaw/cant) cases use the L0 sine table
//     (sinUnits/cosUnits — L0-verified) and the exact 0/+-1 identity
//     products, so the expected basis vectors are bit-exact.
//   * The general case pins the port to a fresh-temp reference of the
//     original's exact op sequence (the d==a alias witness).
//
// NOTE: as with the L0 tests, BIT-EXACT verification against the original ARM
// binary requires the pinned-input test rig (see docs/GFX_PORT_PLAN.md §5);
// these prove layout + op order + wiring semantics.

#include "../src/graphics/camera.h"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;

// ── Check helpers ───────────────────────────────────────────────────────────
// samef: bit-exact (IEEE ==, so ±0 compare equal) — for values whose exact
// float result is known or computed by the identical op sequence.
static void samef(float a, float b, const char* what) {
    if (a != b) {
        uint32_t ua, ub;
        std::memcpy(&ua, &a, 4);
        std::memcpy(&ub, &b, 4);
        char buf[1024];
        std::snprintf(buf, sizeof(buf), "%s: got 0x%08x (%f) want 0x%08x (%f)",
                      what, ua, a, ub, b);
        throw std::runtime_error(buf);
    }
}
static void closef(float a, float b, float eps, const char* what) {
    if (std::fabs(a - b) > eps) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s: got %f want %f (eps %g)", what, a, b, eps);
        throw std::runtime_error(buf);
    }
}
static void vecSame3(const ALVector& a, const ALVector& b, const char* what) {
    char buf[192];
    std::snprintf(buf, sizeof(buf), "%s.x", what); samef(a.x, b.x, buf);
    std::snprintf(buf, sizeof(buf), "%s.y", what); samef(a.y, b.y, buf);
    std::snprintf(buf, sizeof(buf), "%s.z", what); samef(a.z, b.z, buf);
}
static void matSame44(const ALMatrix44& a, const ALMatrix44& b, const char* what) {
    char buf[192];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            std::snprintf(buf, sizeof(buf), "%s.m[%d][%d]", what, r, c);
            samef(a.m[r][c], b.m[r][c], buf);
        }
}

// ── Fixture (the host-side window state) ────────────────────────────────────
static Camera s_cam;
static ScreenState s_scr;
static H_WIN s_win;
static const uint32_t kCamToken = 0x1234u;
static const uint32_t kScrToken = 0x5678u;

static Camera* resolveFixture(uint32_t token) {
    return (token == kCamToken) ? &s_cam : nullptr;
}
static ScreenState* resolveScreenFixture(uint32_t token) {
    return (token == kScrToken) ? &s_scr : nullptr;
}

static void resetFixture() {
    s_cam = Camera{};
    s_scr = ScreenState{};
    s_win = H_WIN{};
    s_win.camera = kCamToken;
    s_win.screen = kScrToken;
    s_win.xoff = 3; s_win.yoff = -2; s_win.width = 240; s_win.height = 208;
    s_winResolveCamera = resolveFixture;
    s_winResolveScreen = resolveScreenFixture;
}

// The view-space invariants of any correctly-wired camera: the eye -> origin,
// a point 10 units along camera.forward -> (0,0,10), camera.up -> (0,1,0).
// `exact` uses bit-exact compares (the flat-track cases, where every op is an
// exact 0/+-1/eye value); otherwise a ULP-scale tolerance (the Gauss-Jordan
// inverse of a general rotation rounds).
static void checkViewInvariants(const Camera& cam, bool exact) {
    ALVector p{}, d{};
    sceVu0ApplyMatrix44(d, cam.view, cam.eye);
    if (exact) vecSame3(d, ALVector{0.0f, 0.0f, 0.0f}, "eye->origin");
    else { closef(d.x, 0.0f, 1e-5f, "eye->origin.x");
           closef(d.y, 0.0f, 1e-5f, "eye->origin.y");
           closef(d.z, 0.0f, 1e-5f, "eye->origin.z"); }

    p = ALVector{ cam.eye.x + 10.0f * cam.forward.x,
                  cam.eye.y + 10.0f * cam.forward.y,
                  cam.eye.z + 10.0f * cam.forward.z };
    sceVu0ApplyMatrix44(d, cam.view, p);
    if (exact) vecSame3(d, ALVector{0.0f, 0.0f, 10.0f}, "forward->(0,0,10)");
    else { closef(d.x, 0.0f, 1e-4f, "forward.x");
           closef(d.y, 0.0f, 1e-4f, "forward.y");
           closef(d.z, 10.0f, 1e-4f, "forward.z"); }

    p = ALVector{ cam.eye.x + cam.up.x, cam.eye.y + cam.up.y, cam.eye.z + cam.up.z };
    sceVu0ApplyMatrix44(d, cam.view, p);
    if (exact) vecSame3(d, ALVector{0.0f, 1.0f, 0.0f}, "up->(0,1,0)");
    else { closef(d.x, 0.0f, 1e-4f, "up.x");
           closef(d.y, 1.0f, 1e-4f, "up.y");
           closef(d.z, 0.0f, 1e-4f, "up.z"); }
}

// ── 1. Layout ───────────────────────────────────────────────────────────────
static void test_layout() {
    if (sizeof(ALVector) != 12) throw std::runtime_error("ALVector != 12");
    if (sizeof(ALMatrix) != 48) throw std::runtime_error("ALMatrix != 48");
    if (sizeof(ALMatrix44) != 64) throw std::runtime_error("ALMatrix44 != 64");
    if (sizeof(Camera) != 0xf0) throw std::runtime_error("Camera != 0xf0");
    if (offsetof(Camera, up) != 0x00) throw std::runtime_error("Camera.up");
    if (offsetof(Camera, forward) != 0x10) throw std::runtime_error("Camera.forward");
    if (offsetof(Camera, eye) != 0x20) throw std::runtime_error("Camera.eye");
    if (offsetof(Camera, view) != 0x30) throw std::runtime_error("Camera.view");
    if (offsetof(Camera, proj) != 0x70) throw std::runtime_error("Camera.proj");
    if (offsetof(Camera, screen) != 0xb0) throw std::runtime_error("Camera.screen");
    if (sizeof(H_WIN) != 0x24) throw std::runtime_error("H_WIN != 0x24");
    if (offsetof(H_WIN, camera) != 0x14) throw std::runtime_error("H_WIN.camera");
    if (offsetof(H_WIN, screen) != 0x18) throw std::runtime_error("H_WIN.screen");
    if (offsetof(H_WIN, xoff) != 0x1c) throw std::runtime_error("H_WIN.xoff");
    if (offsetof(H_WIN, yoff) != 0x1e) throw std::runtime_error("H_WIN.yoff");
    if (offsetof(H_WIN, width) != 0x20) throw std::runtime_error("H_WIN.width");
    if (offsetof(H_WIN, height) != 0x22) throw std::runtime_error("H_WIN.height");
    if (sizeof(ScreenState) != 0xe4) throw std::runtime_error("ScreenState != 0xe4");
    if (offsetof(ScreenState, screenProj) != 0x24) throw std::runtime_error("ScreenState.screenProj");
    if (offsetof(ScreenState, viewToClip) != 0x64) throw std::runtime_error("ScreenState.viewToClip");
    if (offsetof(ScreenState, windowMat) != 0xa4) throw std::runtime_error("ScreenState.windowMat");
    if (sizeof(ViewClip) != 0x20) throw std::runtime_error("ViewClip != 0x20");
    if (offsetof(ViewClip, clipX) != 0x8) throw std::runtime_error("ViewClip.clipX");
    if (offsetof(ViewClip, clipY) != 0xc) throw std::runtime_error("ViewClip.clipY");
    printf("[PASS] layout: Camera=0xf0 (up+0x00 f+0x10 eye+0x20 view+0x30 "
           "proj+0x70 screen+0xb0), H_WIN=0x24 (cam+0x14 scr+0x18 geom shorts), "
           "ScreenState=0xe4 (M1+0x24 M3+0x64 M4+0xa4), ViewClip=0x20 (xy+0x8/+0xc)\n");
}

// ── 2. Flat track, unit look direction ─────────────────────────────────────
// eye + (0,0,10), no angles. Independent expected: Z = (0,0,1) -> B = I,
// R = I, so up = -I.column1 = (0,-1,0), forward = I.column2 = (0,0,1). The
// view matrix (sceVu0CameraMatrix with the raw arg order: 3rd = forward,
// 4th = up) pre-inverse is diag(-1,-1,1) + eye, and its Gauss-Jordan inverse
// is exact (all 0/+-1/eye ops) — the expected matrix below is derived by hand.
static void test_flat_track_unit() {
    resetFixture();
    const ALVector eye{1.5f, -2.25f, 100.0f};
    const ALVector lookAt{eye.x, eye.y, eye.z + 10.0f};
    winSetViewXYZ(s_win, eye, lookAt, 0.0f, 0.0f, 0.0f);

    vecSame3(s_cam.eye, eye, "eye");
    vecSame3(s_cam.up, ALVector{0.0f, -1.0f, 0.0f}, "up");
    vecSame3(s_cam.forward, ALVector{0.0f, 0.0f, 1.0f}, "forward");

    ALMatrix44 expected{};
    expected.m[0][0] = -1.0f; expected.m[0][3] = 1.5f;
    expected.m[1][1] = -1.0f; expected.m[1][3] = -2.25f;
    expected.m[2][2] = 1.0f;  expected.m[2][3] = -100.0f;
    expected.m[3][3] = 1.0f;
    matSame44(s_cam.view, expected, "view");

    checkViewInvariants(s_cam, /*exact=*/true);
    printf("[PASS] flat track: basis (0,-1,0)/(0,0,1) + the hand-derived "
           "view matrix (diag(-1,-1,1), t=(ex,ey,-ez)) bit-exact\n");
}

// ── 3. Flat track, non-unit look direction ─────────────────────────────────
// lookAt - eye = (3,4,12), |v| = 13 exact. The expected forward is the
// documented reciprocal-multiply normalize (inv = 1/13; Z = inv * v — the
// y,z,x FMA partial sums 16+144+9 are exact here); the expected up = -B.col1
// with B.col0 = normalize(Z x (0,-1,0)), B.col1 = B.col2 x B.col0 (the L0
// ZVectorToMatrix column construction, applied to the expected Z).
static void test_flat_track_nonunit() {
    resetFixture();
    const ALVector eye{0.0f, 0.0f, 0.0f};
    const ALVector lookAt{3.0f, 4.0f, 12.0f};
    winSetViewXYZ(s_win, eye, lookAt, 0.0f, 0.0f, 0.0f);

    const float inv = 1.0f / 13.0f;
    const ALVector Z{inv * 3.0f, inv * 4.0f, inv * 12.0f};
    vecSame3(s_cam.forward, Z, "forward == normalized look dir");

    ALVector col0;
    crossProduct(col0, Z, ALVector{0.0f, -1.0f, 0.0f});
    sceVu0Normalize(col0, col0);
    ALVector col1;
    crossProduct(col1, Z, col0);
    ALVector upExpected{-col1.x, -col1.y, -col1.z};
    vecSame3(s_cam.up, upExpected, "up == -B.col1");

    // The lookAt point itself (13 units along the look direction) lands on
    // view +Z at distance 13 (|lookAt-eye| = 13 exact).
    ALVector d{};
    sceVu0ApplyMatrix44(d, s_cam.view, lookAt);
    closef(d.x, 0.0f, 1e-5f, "lookAt.x");
    closef(d.y, 0.0f, 1e-5f, "lookAt.y");
    closef(d.z, 13.0f, 1e-5f, "lookAt.z");

    // Full view invariants for the non-unit basis (Gauss-Jordan rounding:
    // tolerance) — eye -> origin, eye+up -> (0,1,0), eye+10f*forward -> (0,0,10).
    checkViewInvariants(s_cam, /*exact=*/false);
    printf("[PASS] flat track (3,4,12): reciprocal-multiply normalize + "
           "column construction; lookAt -> (0,0,13)\n");
}

// ── 4. Single-axis rotations (the pitch/yaw/cant wiring) ───────────────────
// R = Rz*Ry*Rx applied to B=I (flat track). Expected from the L0 rotation
// forms (exact 0/+-1 identity products): yaw -> forward = (sn,0,cs), up
// unchanged; pitch -> forward = (0,-sn,cs), up = (0,-cs,-sn); cant -> forward
// unchanged, up = (sn,-cs,0).
static void test_single_axis() {
    const ALVector eye{0.0f, 0.0f, 0.0f};
    const ALVector lookAt{0.0f, 0.0f, 10.0f};

    struct AxisCase { float rx, ry, rz; const char* name; };
    const AxisCase cases[3] = {
        {0.0f, 0.0f, 0.61f, "cant (rz)"},
        {0.0f, 0.79f, 0.0f, "yaw (ry)"},
        {-0.37f, 0.0f, 0.0f, "pitch (rx)"},
    };
    for (const AxisCase& ac : cases) {
        resetFixture();
        winSetViewXYZ(s_win, eye, lookAt, ac.rx, ac.ry, ac.rz);

        const int units = radiansToUnits(ac.rx != 0.0f ? ac.rx
                               : ac.ry != 0.0f ? ac.ry : ac.rz);
        const float sn = sinUnits(units);
        const float cs = cosUnits(units);
        ALVector fwdExpected{}, upExpected{};
        if (ac.rz != 0.0f) { fwdExpected = {0.0f, 0.0f, 1.0f}; upExpected = {sn, -cs, 0.0f}; }
        else if (ac.ry != 0.0f) { fwdExpected = {sn, 0.0f, cs}; upExpected = {0.0f, -1.0f, 0.0f}; }
        else { fwdExpected = {0.0f, -sn, cs}; upExpected = {0.0f, -cs, -sn}; }

        char name[64];
        std::snprintf(name, sizeof(name), "%s forward", ac.name);
        vecSame3(s_cam.forward, fwdExpected, name);
        std::snprintf(name, sizeof(name), "%s up", ac.name);
        vecSame3(s_cam.up, upExpected, name);
        checkViewInvariants(s_cam, /*exact=*/false);
        printf("[PASS] %s: forward/up bit-exact vs the L0 rotation forms\n", ac.name);
    }
}

// ── 5. General angles: the d==a alias witness + basis invariants ───────────
// The port computes M = B*R into a fresh temp (the original is d==a in
// place). This pins the port to a fresh-temp reference of the original's
// exact op sequence: a "simplification" to sceVu0MulMatrix(B, B, R) (d==a)
// re-reads the clobbered a.m[r][0] in the c=1..3 terms and diverges here.
static void test_general_alias() {
    resetFixture();
    const ALVector eye{2.5f, 1.75f, -31.25f};
    const ALVector lookAt{eye.x + 1.75f, eye.y + 3.25f, eye.z + 11.5f};
    const float rx = 0.31f, ry = -0.52f, rz = 0.87f;
    winSetViewXYZ(s_win, eye, lookAt, rx, ry, rz);

    // Reference: the original's exact op sequence (fresh temp, no aliasing).
    const float dx = lookAt.x - eye.x, dy = lookAt.y - eye.y, dz = lookAt.z - eye.z;
    float len2 = dy * dy;
    len2 = dgf::vmlaf(dz, dz, len2);
    len2 = dgf::vmlaf(dx, dx, len2);
    const float inv = 1.0f / std::sqrt(len2);
    ALVector Z{inv * dx, inv * dy, inv * dz};
    ALMatrix R;
    sceVu0UnitMatrix(R);
    sceVu0RotMatrixX(rx, R, R);
    sceVu0RotMatrixY(ry, R, R);
    sceVu0RotMatrixZ(rz, R, R);
    ALMatrix B;
    zVectorToMatrix(Z, B);
    ALMatrix M;
    sceVu0MulMatrix(M, B, R);
    const ALVector upExpected{-M.m[0][1], -M.m[1][1], -M.m[2][1]};
    const ALVector fwdExpected{M.m[0][2], M.m[1][2], M.m[2][2]};

    vecSame3(s_cam.up, upExpected, "general up");
    vecSame3(s_cam.forward, fwdExpected, "general forward");
    vecSame3(s_cam.eye, eye, "general eye");

    // Basis invariants (the Gauss-Jordan view inverse rounds: tolerance).
    const float lenUp = vectorLength(s_cam.up);
    const float lenFwd = vectorLength(s_cam.forward);
    closef(lenUp, 1.0f, 1e-5f, "|up|");
    closef(lenFwd, 1.0f, 1e-5f, "|forward|");
    closef(sceVu0InnerProduct(s_cam.up, s_cam.forward), 0.0f, 1e-5f, "up.forward");
    checkViewInvariants(s_cam, /*exact=*/false);
    printf("[PASS] general (0.31,-0.52,0.87): bit-exact vs the fresh-temp "
           "reference (alias witness) + orthonormal basis\n");
}

// ── 6. winMaterializeView: the raw argument order ──────────────────────────
static void test_materialize_direct() {
    resetFixture();
    s_cam.eye = ALVector{1.0f, 2.0f, 3.0f};
    s_cam.up = ALVector{0.0f, -1.0f, 0.0f};
    s_cam.forward = ALVector{0.0f, 0.0f, 1.0f};
    winMaterializeView(s_cam);

    // The raw-order reference: math.h's 3rd param = camera.forward (r2 =
    // camera+0x10), 4th param = camera.up (r3 = camera+0x00).
    ALMatrix44 ref{};
    sceVu0CameraMatrix(ref, s_cam.eye, s_cam.forward, s_cam.up);
    matSame44(s_cam.view, ref, "materialize");
    checkViewInvariants(s_cam, /*exact=*/true);
    printf("[PASS] winMaterializeView: raw arg order (forward, up) bit-exact "
           "+ the view invariants\n");
}

// ── 7. The unbound-seam fallback ───────────────────────────────────────────
static void test_unbound() {
    s_winResolveCamera = nullptr;
    s_win = H_WIN{};
    s_win.camera = kCamToken;
    s_cam = Camera{};
    const ALVector eye{1.0f, 2.0f, 3.0f};
    const ALVector lookAt{1.0f, 2.0f, 13.0f};
    winSetViewXYZ(s_win, eye, lookAt, 0.1f, 0.2f, 0.3f);  // must no-op, not fault
    for (size_t i = 0; i < sizeof(s_cam) / sizeof(float); ++i)
        if (((const float*)&s_cam)[i] != 0.0f)
            throw std::runtime_error("unbound winSetViewXYZ wrote the camera");
    printf("[PASS] unbound camera token: winSetViewXYZ no-ops (documented fallback)\n");
}

// ── 8. WgpGetWin0 / WgpGetWin ──────────────────────────────────────────────
static void test_wgp() {
    const uint32_t winArray[4] = {0x11u, 0x22u, 0x33u, 0x44u};
    if (wgpGetWin0(winArray) != 0x11u) throw std::runtime_error("wgpGetWin0");
    if (wgpGetWin(winArray, 1) != 0x22u) throw std::runtime_error("wgpGetWin 1");
    if (wgpGetWin(winArray, 3) != 0x44u) throw std::runtime_error("wgpGetWin 3");
    printf("[PASS] wgpGetWin0/wgpGetWin: winArray[0]/[i] accessors\n");
}

// ── 9. mulMatrix44 (0x19936c): the full 4x4x4x4 product ─────────────────────
// Fresh-temp reference of the original's exact op sequence (the L5 pattern):
// k=0..3 FMA chains per element, all 16 computed before any store.
static void refMul44(ALMatrix44& d, const ALMatrix44& a, const ALMatrix44& b) {
    ALMatrix44 t;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float acc = a.m[i][0] * b.m[0][j];
            acc = dgf::vmlaf(a.m[i][1], b.m[1][j], acc);
            acc = dgf::vmlaf(a.m[i][2], b.m[2][j], acc);
            acc = dgf::vmlaf(a.m[i][3], b.m[3][j], acc);
            t.m[i][j] = acc;
        }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            d.m[i][j] = t.m[i][j];
}

// Dense exact-binary fixture (odd/2, odd/4, 1/8, 3): every product is a
// multiple of 1/64 and every k=0..3 partial sum stays < 45 — all exactly
// representable in float32, so the double-precision product IS the ground
// truth (no FMA-vs-separate distinction possible on these values).
static void fillExact(ALMatrix44& A, ALMatrix44& B) {
    const float av[16] = {1.5f, 0.75f, 2.25f, 3.25f,
                          0.125f, 2.5f, 0.5f, 3.0f,
                          2.25f, 0.5f, 3.25f, 1.5f,
                          3.0f, 2.5f, 0.75f, 0.125f};
    const float bv[16] = {0.75f, 2.5f, 0.125f, 1.5f,
                          3.25f, 0.5f, 2.25f, 3.0f,
                          2.5f, 1.5f, 3.0f, 0.75f,
                          0.5f, 3.25f, 2.25f, 0.125f};
    for (int i = 0; i < 16; ++i) {
        A.m[i / 4][i % 4] = av[i];
        B.m[i / 4][i % 4] = bv[i];
    }
}

static void test_mul44() {
    ALMatrix44 A{}, B{}, R;
    fillExact(A, B);

    // 1. Identity (bit-exact for any matrix): I*A == A == A*I.
    mulMatrix44(R, A, unitMatrix44());
    matSame44(R, A, "I*A");
    mulMatrix44(R, unitMatrix44(), A);
    matSame44(R, A, "A*I");

    // 2. Exact-rational ground truth (double is exact on these values).
    ALMatrix44 exact{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double e = 0.0;
            for (int k = 0; k < 4; ++k)
                e += (double)A.m[i][k] * (double)B.m[k][j];
            exact.m[i][j] = (float)e;
        }
    mulMatrix44(R, A, B);
    matSame44(R, exact, "A*B exact");

    // 3. The multiply-accumulate witness: element (0,0) reduces to dgf::vmlaf(0.1, 0.3, 0.1) —
    // chained (the original's vmla, round(round(0.1*0.3) + 0.1)) = 0x3e051eb8, single-rounding fmaf = 0x3e051eb9. The port must hold the chained value
    // (2026-11-11: the recorded uMVPMatrix of the original, tests/al_camera_chain_test.cpp).
    ALMatrix44 A2{}, B2{};
    A2.m[0][0] = 0.1f; A2.m[0][1] = 0.1f;
    B2.m[0][0] = 1.0f; B2.m[1][0] = 0.3f;
    mulMatrix44(R, A2, B2);
    uint32_t got;
    std::memcpy(&got, &R.m[0][0], 4);
    if (got != 0x3e051eb8u) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "FMA witness: got 0x%08x want 0x3e051eb9", got);
        throw std::runtime_error(buf);
    }

    // 4. General (rounding) case vs the fresh-temp reference of the original's
    //    exact op sequence — pins the k order + the FMA structure on values
    //    where reassociation shifts bits.
    ALMatrix44 G1{}, G2{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            G1.m[i][j] = sinUnits((i * 4 + j) * 7 % 2048);
            G2.m[i][j] = cosUnits((i * 4 + j) * 11 % 2048);
        }
    ALMatrix44 ref;
    refMul44(ref, G1, G2);
    mulMatrix44(R, G1, G2);
    matSame44(R, ref, "general seq");

    // 5. Alias safety: the original computes all 16 into NEON regs before any
    //    store; WinUpdateView calls it with dst == b (M1 = M2*M1).
    mulMatrix44(R, A, B);
    matSame44(R, exact, "fresh");
    A2 = A; B2 = B;
    mulMatrix44(A2, A2, B2);   // dst == a
    matSame44(A2, exact, "dst==a");
    A2 = A; B2 = B;
    mulMatrix44(B2, A2, B2);   // dst == b (the WinUpdateView M1 = M2*M1 shape)
    matSame44(B2, exact, "dst==b");
    printf("[PASS] mulMatrix44 (0x19936c): identity, exact-rational ground truth, "
           "the dgf::vmlaf(0.1,0.3,0.1) FMA witness, the general op sequence, "
           "alias-safe (dst==a, dst==b)\n");
}

// ── 10. mulMatrix34of44 (0x2866f8): the top-3-rows 4x4 product ──────────────
static void test_mul34of44() {
    ALMatrix44 A{}, B{};
    fillExact(A, B);
    ALMatrix d34;

    // 1. Exact-rational ground truth (the top 3 rows, 12 elements).
    mulMatrix34of44(d34, A, B);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) {
            double e = 0.0;
            for (int k = 0; k < 4; ++k)
                e += (double)A.m[i][k] * (double)B.m[k][j];
            samef(d34.m[i][j], (float)e, "34of44 exact");
        }

    // 2. Same product family as 0x19936c: the top 3 rows of the full product
    //    on a general (rounding) case — pins the uniform k=0..3 FMA order
    //    (unlike the Mul44_34/Mul34_34 family's special column-3 order).
    ALMatrix44 G1{}, G2{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            G1.m[i][j] = sinUnits((i * 4 + j) * 13 % 2048);
            G2.m[i][j] = cosUnits((i * 4 + j) * 17 % 2048);
        }
    ALMatrix44 full;
    refMul44(full, G1, G2);
    mulMatrix34of44(d34, G1, G2);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            samef(d34.m[i][j], full.m[i][j], "34of44 vs full");

    // 3. Identity: B = I -> d34 = the top 3 rows of A.
    mulMatrix34of44(d34, A, unitMatrix44());
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            samef(d34.m[i][j], A.m[i][j], "A*I top3");
    printf("[PASS] mulMatrix34of44 (0x2866f8): exact ground truth, same product "
           "family as 0x19936c (top 3 rows), identity\n");
}

// ── 11. winSetClipXY (0x196e24) ─────────────────────────────────────────────
static void test_setClipXY() {
    ViewClip clip{};
    winSetClipXY(clip, 1024.0f, 1024.0f);   // the dispatcher's init call
    samef(clip.clipX, 1024.0f, "clipX init");
    samef(clip.clipY, 1024.0f, "clipY init");
    winSetClipXY(clip, 3.5f, -2.25f);       // the GameViewProc per-frame shape
    samef(clip.clipX, 3.5f, "clipX");
    samef(clip.clipY, -2.25f, "clipY");
    printf("[PASS] winSetClipXY (0x196e24): +0x8/+0xc stores\n");
}

// ── 12. winUpdateView (0x196420): the full window update ────────────────────
// The real flow: WinSetViewXYZ (basis + view), then WinUpdateView (the
// original's tail call). Pins: the centering ints (1921.0/1950.0 for this
// fixture), the clip-math op order, the M1/M2/M3/M4 store patterns (incl.
// the RAW scaleX/scaleY before their *s0 multiplies and the -2.0 literal of
// M3.m[2][3]), and the three product wirings (M1*view, M3*view,
// top3(M1*view)). Expected values = the original's exact op sequence
// recomputed here (the fresh-temp reference, the L5 pattern).
static void test_winUpdateView() {
    resetFixture();
    s_scr.proj = 480.0f; s_scr.scaleX = 1.0f; s_scr.scaleY = 0.5f;  // image defaults
    ViewClip clip{};
    clip.pad0 = -1.0f; clip.pad1 = -1.0f;
    clip.clipX = 250.0f; clip.clipY = 200.0f;
    clip.c10 = 0.0f; clip.c14 = 1000000.0f; clip.c18 = 0.1f; clip.c1c = 30000.0f;

    const int dispW = 500, dispH = 400;
    ALMatrix clipMat;
    for (int i = 0; i < 12; ++i) clipMat.m[i / 4][i % 4] = 9.5f;  // poison

    // The real flow: basis + view first (the original's WinSetViewXYZ, which
    // tail-calls WinUpdateView).
    const ALVector eye{1.5f, -2.25f, 100.0f};
    const ALVector lookAt{eye.x + 2.5f, eye.y - 1.5f, eye.z + 11.5f};
    winSetViewXYZ(s_win, eye, lookAt, 0.11f, -0.23f, 0.07f);
    Camera refCam = s_cam;   // view already materialized by winSetViewXYZ

    // Expected values (the original's exact op sequence):
    const float s0 = 480.0f, sX = 1.0f, sY = 0.5f;
    const int finalX = s_win.xoff + s_win.width / 2 - dispW / 2;   // 3 + 120 - 250 = -127
    const int finalY = s_win.yoff + s_win.height / 2 - dispH / 2;  // -2 + 104 - 200 = -98
    const float offX = (float)finalX + 2048.0f;   // 1921.0
    const float offY = (float)finalY + 2048.0f;   // 1950.0

    const float c10 = clip.c10, c14 = clip.c14, c18 = clip.c18, c1c = clip.c1c;
    const float inv = 1.0f / (c1c - c18);
    const float cx1 = c18 * clip.clipX, cy1 = c18 * clip.clipY;
    const float cx2 = cx1 / s0, cy2 = cy1 / s0;
    const float m22 = ((c14 - c10) * inv) * (c1c * c18);
    const float m23 = dgf::vmlaf(-c14, c18, c1c * c10) * inv;

    ALMatrix44 M1 = unitMatrix44();
    M1.m[0][0] = s0; M1.m[1][1] = s0;
    M1.m[2][3] = 1.0f; M1.m[3][2] = 1.0f;
    M1.m[2][2] = 0.0f; M1.m[3][3] = 0.0f;
    ALMatrix44 M2 = unitMatrix44();
    M2.m[0][0] = sX; M2.m[1][1] = sY;
    M2.m[0][3] = offX; M2.m[1][3] = offY;
    M2.m[2][2] = m22; M2.m[2][3] = m23;
    refMul44(M1, M2, M1);   // step 5: M1 = M2 * M1 (0x19936c)

    ALMatrix44 M3 = unitMatrix44();
    M3.m[0][0] = (c18 + c18) / (cx2 + cx2);
    M3.m[1][1] = (c18 + c18) / (cy2 + cy2);
    M3.m[2][2] = inv * (c1c + c18);
    M3.m[2][3] = ((c1c * c18) * -2.0f) * inv;   // the 0xC0000000 = -2.0 literal
    M3.m[3][2] = 1.0f; M3.m[3][3] = 0.0f;

    ALMatrix44 M4 = unitMatrix44();
    M4.m[0][0] = ((sX * s0) * cx2) / c18;
    M4.m[1][1] = ((sY * s0) * cy2) / c18;
    M4.m[2][2] = (c10 - c14) * 0.5f;
    M4.m[2][3] = (c10 + c14) * 0.5f;
    M4.m[0][3] = offX; M4.m[1][3] = offY; M4.m[3][3] = 1.0f;

    ALMatrix44 expProj;
    refMul44(expProj, M1, refCam.view);
    ALMatrix44 expScreen;
    refMul44(expScreen, M3, refCam.view);
    ALMatrix44 mv;
    refMul44(mv, M1, refCam.view);
    ALMatrix expClip;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            expClip.m[i][j] = mv.m[i][j];

    winUpdateView(s_win, clip, unitMatrix44(), clipMat, dispW, dispH);

    // The centering (independent ints + the 2048 offset).
    samef(s_scr.windowMat.m[0][3], 1921.0f, "offX = 1921.0");
    samef(s_scr.windowMat.m[1][3], 1950.0f, "offY = 1950.0");
    // The screen block matrices.
    matSame44(s_scr.screenProj, M1, "M1 screenProj");
    matSame44(s_scr.viewToClip, M3, "M3 viewToClip");
    matSame44(s_scr.windowMat, M4, "M4 windowMat");
    // The camera matrices (the product wirings: M1*view, M3*view).
    matSame44(s_cam.view, refCam.view, "view");
    matSame44(s_cam.proj, expProj, "proj = M1*view");
    matSame44(s_cam.screen, expScreen, "screen = M3*view");
    // The global 3x4 clip matrix (top 3 rows of M1*view).
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            samef(clipMat.m[i][j], expClip.m[i][j], "clipMat");
    printf("[PASS] winUpdateView (0x196420): centering 1921.0/1950.0, M1/M2/M3/M4 "
           "store patterns (raw scaleX/scaleY, the -2.0 literal), the three "
           "product wirings bit-exact\n");
}

// ── 13. The unbound screen seam ─────────────────────────────────────────────
static void test_winUnbound() {
    resetFixture();
    s_winResolveScreen = nullptr;   // the screen block is not wired
    ViewClip clip{};
    ALMatrix clipMat{};
    winUpdateView(s_win, clip, unitMatrix44(), clipMat, 500, 400);  // must no-op
    for (size_t i = 0; i < sizeof(s_cam) / sizeof(float); ++i)
        if (((const float*)&s_cam)[i] != 0.0f)
            throw std::runtime_error("unbound winUpdateView wrote the camera");
    for (size_t i = 0; i < sizeof(s_scr) / sizeof(float); ++i)
        if (((const float*)&s_scr)[i] != 0.0f)
            throw std::runtime_error("unbound winUpdateView wrote the screen block");
    for (int i = 0; i < 12; ++i)
        if (clipMat.m[i / 4][i % 4] != 0.0f)
            throw std::runtime_error("unbound winUpdateView wrote the clip matrix");
    printf("[PASS] unbound screen token: winUpdateView no-ops (documented fallback)\n");
}

int main() {
    test_layout();
    test_flat_track_unit();
    test_flat_track_nonunit();
    test_single_axis();
    test_general_alias();
    test_materialize_direct();
    test_unbound();
    test_wgp();
    test_mul44();
    test_mul34of44();
    test_setClipXY();
    test_winUpdateView();
    test_winUnbound();
    printf("ALL CAMERA TESTS PASSED\n");
    return 0;
}
