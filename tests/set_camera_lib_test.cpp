// set_camera_lib_test.cpp - locks the setCameraLib port (0x1de1c4) and its
// shared route-position camera builder (0x1de05c setRouteposToCamera), plus
// the renderer-consumer sceneCameraPoseFromView (2026-08-26).
//
// Provenance (Ghidra project `dgf`, ARM:LE:32:v8):
//   * setRouteposToCamera @0x1de05c - A/B from the eye-side ROUTE_POS,
//     C/D from the look-side (each +0x10*RunDir through the route binder);
//     M = ZVectorToMatrix(D - C), C' = C + M*ofsB (trRilVec2BaseVec);
//     M1 = ZVectorToMatrix(B - A), A' = A + M1*ofsA (trRilSetBaseVector
//     + overwrite @0x199231).  ZVectorToMatrix @0x199914 verified 2026-08-26.
//   * setCameraLib @0x1de1c4 - ViewType 4/5/6/8 decode, per-case (native_ports.h).
//   * CompViewCant2 @0x1dd038 - (prev + prev*6 + f) * 0.125, f =
//     cantDegrees*pi/180, halved-and-negated for reverse (viewCantStep).
//   * WinSetViewXYZ rotation core @0x196724 lines 41-53 - the shared
//     winSetViewRotation algebra.
//
// Geometry fixture: a straight rail line with 8 points (1.25 m pitch) along
// +X (slope variant: y = 0.4*x).  samplePosition extrapolates linearly past
// the last rail, so the +10 m B/D probes succeed at any non-negative dist;
// negative dist refuses (the port propagates that as "no commit").
//
// Hand-computed expectations use the flat-route basis Z=(1,0,0),
// X=(0,0,-1), Y=(0,1,0), so M*v = (v.z, v.y, -v.x).

#include <cmath>
#include <cstdio>
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, ...)                                                    \
    do {                                                                    \
        if (!(cond)) {                                                      \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__);                \
            std::printf(__VA_ARGS__);                                       \
            std::printf("\n");                                              \
            g_fail++;                                                       \
        }                                                                   \
    } while (0)

static bool near(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}
static bool vecNear(const float v[3], float x, float y, float z, float eps = 1e-4f) {
    return near(v[0], x, eps) && near(v[1], y, eps) && near(v[2], z, eps);
}

// The original ROUTE_POS: word0 = routeId, word1 = dist.
struct RoutePos {
    int rid;
    float dist;
};

// ── fixtures ────────────────────────────────────────────────────────────────
// A straight rail line, N = 8 points at 1.25 m pitch: point i at
// (i*1.25, i*1.25*slope, 0).  Route 0 spans the whole window; samplePosition
// extrapolates linearly past the end (verified in the ported body) and
// refuses negative dist.
static AreaRouteBinding makeFlatBinding(float slope) {
    static MapData map;
    static AreaPackData area;
    map.hasRouteTable = true;
    area.railStart = 0;
    area.hasSceneryTables = true;
    area.routeTable.count = 1;
    area.routeTable.entries.assign(1, RouteTableEntry{});
    auto& r = area.routeTable.entries[0];
    r.railStartIdx = 0;
    r.railEndIdx = 7;
    r.pointCount = 8;
    r.railTagStartIdx = 0;
    r.railTagEndIdx = 7;
    area.railTable.count = 8;
    area.railTable.entries.assign(8, RailTableEntry{});
    for (int i = 0; i < 8; i++) {
        area.railTable.entries[i].x = static_cast<float>(i) * 1.25f;
        area.railTable.entries[i].y = static_cast<float>(i) * 1.25f * slope;
        area.railTable.entries[i].z = 0.0f;
    }
    AreaRouteBinding b;
    b.lineMap = &map;
    b.activeArea = &area;
    return b;
}

static GameState makeState(const AreaRouteBinding& b) {
    GameState s;
    s.route.binding = &b;
    s.trainrouteAddr0 = nullptr;
    s.trainrouteAddr1 = nullptr;
    s.train.runDir = 1;
    s.train.distStop = 0.0f;
    s.trainLen = 5;
    s.trainHType = 0;
    s.trainDir = 1;
    s.activeStation = 0;
    s.schedPtr14 = nullptr;
    s.oldViewType = 0;
    s.specialCamActive = false;
    return s;
}

// ── 1. setRouteposToCamera: the basis algebra on a flat +X route ───────────
static void test_flat_basis() {
    auto b = makeFlatBinding(0.0f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    const int rid = 0;
    const float dA = 1.0f, dC = 2.0f;
    const float ofsA[3] = {1.0f, 2.0f, 3.0f};
    const float ofsB[3] = {-1.0f, 0.0f, 0.5f};
    float eye[3] = {0, 0, 0}, look[3] = {0, 0, 0};

    CHECK(setRouteposToCamera(&rid, &dA, &rid, &dC, ofsA, ofsB, eye, look),
          "flat: builder should succeed");
    // M*v = (v.z, v.y, -v.x):  eye = A + (3, 2, -1); look = C + (0.5, 0, 1).
    CHECK(vecNear(eye, 1.0f + 3.0f, 2.0f, -1.0f),
          "flat eye = (3.0, 2.0, -1.0), got (%f, %f, %f)",
          eye[0], eye[1], eye[2]);
    CHECK(vecNear(look, 2.0f + 0.5f, 0.0f, 1.0f),
          "flat look = (2.5, 0.0, 1.0), got (%f, %f, %f)",
          look[0], look[1], look[2]);
    nativeGameSession() = nullptr;
}

// A 4:3 climbing route: Z = (10, 4, 0)/|(10,4,0)|, X = (0,0,-1),
// Y = (-4/√116, 10/√116, 0).  Locks the off-axis basis (the flat route
// degenerates Y to world-up and cannot catch a swapped X/Y).
static void test_slope_basis() {
    auto b = makeFlatBinding(0.4f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    const int rid = 0;
    const float dA = 1.25f, dC = 1.25f;
    const float ofsA[3] = {1.0f, 2.0f, 3.0f};
    const float ofsB[3] = {0.0f, 0.0f, 0.0f};
    float eye[3] = {0, 0, 0}, look[3] = {0, 0, 0};

    CHECK(setRouteposToCamera(&rid, &dA, &rid, &dC, ofsA, ofsB, eye, look),
          "slope: builder should succeed");
    const float invLen = 1.0f / std::sqrt(116.0f);
    const float zy = 4.0f * invLen, zx = 10.0f * invLen;
    const float yx = -4.0f * invLen, yy = 10.0f * invLen;
    // M*ofsA = X*1 + Y*2 + Z*3 = (3zx - 2*|y|...  computed per component:
    //   x = 0*1 + yx*2 + zx*3
    //   y = 0*1 + yy*2 + zy*3
    //   z = -1*1
    const float ex = 1.25f + yx * 2.0f + zx * 3.0f;
    const float ey = 0.5f + yy * 2.0f + zy * 3.0f;
    CHECK(vecNear(eye, ex, ey, -1.0f),
          "slope eye = (%f, %f, -1.0), got (%f, %f, %f)",
          ex, ey, eye[0], eye[1], eye[2]);
    // A == C, ofsB = 0: look = C exactly (the rail point at d = 1.25).
    CHECK(vecNear(look, 1.25f, 0.5f, 0.0f),
          "slope look = (1.25, 0.5, 0), got (%f, %f, %f)",
          look[0], look[1], look[2]);
    nativeGameSession() = nullptr;
}

// ── 2. guard contract: no binding / null session => no commit ──────────────
static void test_guards() {
    auto b = makeFlatBinding(0.0f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    // Unbound: the advisory fallback fills positionXYZ and reports failure,
    // so the case math runs on nothing and NOTHING is committed.
    s.route.binding = nullptr;
    RoutePos a0{0, 25.0f}, a1{0, 20.0f};
    s.trainrouteAddr0 = &a0;
    s.trainrouteAddr1 = &a1;
    s.viewType = 8;
    stepSetCameraLib(s);
    CHECK(!s.specialCamActive, "unbound: must not commit");

    // Out-of-range view type: untouched.
    s.route.binding = &b;
    s.viewType = 3;
    stepSetCameraLib(s);
    CHECK(!s.specialCamActive, "vt 3: must not commit");
    s.viewType = 9;
    stepSetCameraLib(s);
    CHECK(!s.specialCamActive, "vt 9: must not commit");

    // vt 8 with a missing addr: early return, no commit.
    s.viewType = 8;
    s.trainrouteAddr1 = nullptr;
    stepSetCameraLib(s);
    CHECK(!s.specialCamActive, "vt 8 null addr1: must not commit");

    // No session: the builder refuses.
    nativeGameSession() = nullptr;
    const int rid = 0;
    const float d = 1.0f, kZero[3] = {0, 0, 0};
    float eye[3], look[3];
    CHECK(!setRouteposToCamera(&rid, &d, &rid, &d, kZero, kZero, eye, look),
          "null session: builder must refuse");
}

// ── 3. ViewType 8: the conductor/cab special view ──────────────────────────
static void test_view8() {
    auto b = makeFlatBinding(0.0f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    RoutePos a0{0, 25.0f}, a1{0, 20.0f};
    s.trainrouteAddr0 = &a0;
    s.trainrouteAddr1 = &a1;
    s.viewType = 8;
    s.mainViewRotX = 0.05f;
    s.mainViewRotY = -0.02f;
    s.trainCant = 0.1f;
    s.cantDegrees = 4.0f;

    stepSetCameraLib(s);

    CHECK(s.specialCamActive, "vt8: committed");
    // dA = 20 - 1*(5+10) = 5 -> A = (5,0,0); dB = 25 - 5 = 20 -> C = (20,0,0).
    // ofs 0 => eye = A, look = C; then y += _DefaultEyePos[0].y = 2.38.
    CHECK(vecNear(s.specialCamEye, 5.0f, 2.38f, 0.0f),
          "vt8 eye = (5, 2.38, 0), got (%f, %f, %f)",
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    CHECK(vecNear(s.specialCamLook, 20.0f, 2.38f, 0.0f),
          "vt8 look = (20, 2.38, 0), got (%f, %f, %f)",
          s.specialCamLook[0], s.specialCamLook[1], s.specialCamLook[2]);
    CHECK(near(s.specialCamRx, 0.05f), "vt8 Rx = _MainViewRot.x");
    CHECK(near(s.specialCamRy, -0.02f), "vt8 Ry = _MainViewRot.y");
    // CompViewCant2: (0.1 + 6*0.1 + 4*pi/180) * 0.125.
    const float wantCant = (0.1f + 0.6f + 4.0f * 0.017453294f) * 0.125f;
    CHECK(near(s.specialCamRz, wantCant),
          "vt8 Rz = CompViewCant2 = %f, got %f", wantCant, s.specialCamRz);
    CHECK(near(s.trainCant, wantCant), "vt8: trainCant updated in place");

    // Reverse: the cant step halves AND negates (the asymmetric mirror a
    // naive port loses).
    s.train.runDir = -1;
    s.trainDir = -1;
    s.trainCant = 0.2f;
    s.cantDegrees = 4.0f;
    stepSetCameraLib(s);
    const float fR = -(4.0f * 0.017453294f * 0.5f);
    const float wantCantR = (0.2f + 0.2f * 6.0f + fR) * 0.125f;
    CHECK(near(s.specialCamRz, wantCantR),
          "vt8 reverse Rz = %f, got %f", wantCantR, s.specialCamRz);
    // Reverse: dA = 20 + 15 = 35 -> eye at x = 35; dB = 25 + 5 = 30 -> look x = 30.
    CHECK(near(s.specialCamEye[0], 35.0f), "vt8 reverse eye.x = 35, got %f",
          s.specialCamEye[0]);
    CHECK(near(s.specialCamLook[0], 30.0f), "vt8 reverse look.x = 30, got %f",
          s.specialCamLook[0]);
    nativeGameSession() = nullptr;
}

// ── 4. ViewType 4: the replay record camera ────────────────────────────────
static void test_view4() {
    auto b = makeFlatBinding(0.0f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    // Two schedule rows (stride 0x28 = 10 words); W at row + 0x1c = word 7.
    int sched[2][10] = {};
    s.schedPtr14 = sched;
    sched[1][7] = 0x100 | 5;  // row activeStation+1: idx 5, 0x100 set
    // Six replay records; record 5 is the one the row selects.
    ReplayCamRecord recs[6] = {};
    recs[5] = {0, 2.0f, 0.5f, 3.0f, 0, 7.0f, 1.0f, 4.0f, 0};
    s.replayCamRecords = recs;
    s.replayCamRecordCount = 6;

    RoutePos a1{0, 10.0f};
    s.trainrouteAddr1 = &a1;
    s.viewType = 4;
    s.oldViewType = 0;  // first VT4 frame: re-init over-run
    s.nextRoutePosRid = 2;
    s.nextRoutePosDist = 30.0f;
    s.train.distStop = 0.0f;  // >= -5: base = addr1's raw dist

    stepSetCameraLib(s);

    CHECK(s.specialCamActive, "vt4: committed");
    // Re-init: overRun = {rid 2, 30 + 5}; searchPer = 0 (both paths here).
    CHECK(s.replayCamOverRunRid == 2, "vt4 re-init overRun rid = 2, got %d",
          s.replayCamOverRunRid);
    CHECK(near(s.replayCamOverRunDist, 35.0f), "vt4 re-init overRun dist = 35, got %f",
          s.replayCamOverRunDist);
    CHECK(s.replayCamSearchPer == 0, "vt4 searchPer = 0, got %d",
          s.replayCamSearchPer);
    // sign = -1 (flag 0, 0x100 set): ofsA = (-2, .5, 0), ofsB = (-7, 1, 0).
    // dA = 10 + 4 = 14 -> A = (14,0,0); dC = 10 + 3 = 13 -> C = (13,0,0).
    // M*(-2, .5, 0) = (0, .5, 2)  ->  eye = (14, 5.3, 2);
    // M*(-7, 1, 0) = (0, 1, 7)    ->  look = (13, 3, 7).
    CHECK(vecNear(s.specialCamEye, 13.0f, 5.3f, 2.0f),
          "vt4 eye = (13, 5.3, 2), got (%f, %f, %f)",
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    CHECK(vecNear(s.specialCamLook, 14.0f, 3.0f, 7.0f),
          "vt4 look = (14, 3, 7), got (%f, %f, %f)",
          s.specialCamLook[0], s.specialCamLook[1], s.specialCamLook[2]);

    // Over-run branch: distStop = -10 (in (-25, -5)): NOT re-inited (oldViewType
    // already 4), base = the stored over-run, searchPer latches UNCHANGED.
    s.oldViewType = 4;
    s.train.distStop = -10.0f;
    s.replayCamOverRunRid = 0;
    s.replayCamOverRunDist = 6.0f;
    s.replayCamSearchPer = 7;
    stepSetCameraLib(s);
    CHECK(s.replayCamOverRunDist == 6.0f, "vt4 over-run NOT re-inited, got %f",
          s.replayCamOverRunDist);
    CHECK(s.replayCamSearchPer == 7, "vt4 searchPer latched, got %d",
          s.replayCamSearchPer);
    // dA = 6 + 3 = 9 -> A = (9,0,0); dC = 6 + 4 = 10 -> C = (10,0,0).
    CHECK(vecNear(s.specialCamEye, 9.0f, 5.3f, 2.0f),
          "vt4 over-run eye = (9, 5.3, 2), got (%f, %f, %f)",
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    CHECK(vecNear(s.specialCamLook, 10.0f, 3.0f, 7.0f),
          "vt4 over-run look = (10, 3, 7), got (%f, %f, %f)",
          s.specialCamLook[0], s.specialCamLook[1], s.specialCamLook[2]);

    // Deep over-run (<= -25) clears the latch.
    s.train.distStop = -30.0f;
    s.replayCamSearchPer = 7;
    stepSetCameraLib(s);
    CHECK(s.replayCamSearchPer == 0, "vt4 deep over-run clears searchPer, got %d",
          s.replayCamSearchPer);

    // Unsigned record (flag 1): sign = +1 flips the x offsets.
    recs[5].flag = 1;
    s.oldViewType = 0;
    s.train.distStop = 0.0f;
    s.replayCamOverRunRid = 2;
    s.replayCamOverRunDist = 35.0f;
    stepSetCameraLib(s);
    // sign +1: M*(2, .5, 0) = (0, .5, -2)  ->  eye = (13, 5.3, -2);
    // M*(7, 1, 0) = (0, 1, -7)             ->  look = (14, 3, -7).
    CHECK(vecNear(s.specialCamEye, 13.0f, 5.3f, -2.0f),
          "vt4 unsigned eye = (13, 5.3, -2), got (%f, %f, %f)",
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    CHECK(vecNear(s.specialCamLook, 14.0f, 3.0f, -7.0f),
          "vt4 unsigned look = (14, 3, -7), got (%f, %f, %f)",
          s.specialCamLook[0], s.specialCamLook[1], s.specialCamLook[2]);
    nativeGameSession() = nullptr;
}

// ── 5. ViewType 5: the lateral offset view ─────────────────────────────────
static void test_view5() {
    auto b = makeFlatBinding(0.0f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    int sched[2][10] = {};
    s.schedPtr14 = sched;
    sched[0][7] = 0;  // the activeStation's OWN row: no 0x100 -> lat = +6

    RoutePos a0{0, 20.0f}, a1{0, 12.0f};
    s.trainrouteAddr0 = &a0;
    s.trainrouteAddr1 = &a1;
    s.viewType = 5;

    stepSetCameraLib(s);
    CHECK(s.specialCamActive, "vt5: committed");
    // dA = 12 -> A = (12,0,0); dB = 20 - 5 = 15 -> C = (15,0,0).
    // ofsA = (6,0,0) -> eye = A + (0,0,-6) + 2y; look = C + 2y.
    CHECK(vecNear(s.specialCamEye, 12.0f, 2.0f, -6.0f),
          "vt5 eye = (12, 2, -6), got (%f, %f, %f)",
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    CHECK(vecNear(s.specialCamLook, 15.0f, 2.0f, 0.0f),
          "vt5 look = (15, 2, 0), got (%f, %f, %f)",
          s.specialCamLook[0], s.specialCamLook[1], s.specialCamLook[2]);

    // 0x100 set in the row -> lat = -6 (the other side).
    sched[0][7] = 0x100;
    stepSetCameraLib(s);
    CHECK(vecNear(s.specialCamEye, 12.0f, 2.0f, 6.0f),
          "vt5 signed eye = (12, 2, 6), got (%f, %f, %f)",
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    nativeGameSession() = nullptr;
}

// ── 6. ViewType 6: the debug free camera ───────────────────────────────────
static void test_view6() {
    auto b = makeFlatBinding(0.0f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    int sched[2][10] = {};
    s.schedPtr14 = sched;
    sched[1][7] = 0;  // no 0x100 -> sign +1

    float rotX = 0.5f, rotY = 1.0f, len = 5.0f;
    s.camRotX = &rotX;
    s.camRotY = &rotY;
    s.camLen = &len;

    RoutePos a0{0, 20.0f}, a1{0, 12.0f};
    s.trainrouteAddr0 = &a0;
    s.trainrouteAddr1 = &a1;
    s.viewType = 6;

    stepSetCameraLib(s);
    CHECK(s.specialCamActive, "vt6: committed");
    // x1 = cos(.5)*5; x2 = cos(1)*5; z = -sin(1)*5 (the rotY call wins the
    // shared z out).  ofsA = (x2, x1, z).  M*(x2, x1, z) = (z, x1, -x2).
    const float x1 = std::cos(0.5f) * 5.0f;
    const float x2 = std::cos(1.0f) * 5.0f;
    const float z = -std::sin(1.0f) * 5.0f;
    CHECK(vecNear(s.specialCamEye, 12.0f + z, x1 + 2.0f, -x2, 1e-5f),
          "vt6 eye = (%f, %f, %f), got (%f, %f, %f)",
          12.0f + z, x1 + 2.0f, -x2,
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    CHECK(vecNear(s.specialCamLook, 20.0f, 2.0f, 0.0f, 1e-5f),
          "vt6 look = (20, 2, 0), got (%f, %f, %f)",
          s.specialCamLook[0], s.specialCamLook[1], s.specialCamLook[2]);

    // 0x100 set -> sign -1 flips the x2 (M's z) term.
    sched[1][7] = 0x100;
    stepSetCameraLib(s);
    CHECK(vecNear(s.specialCamEye, 12.0f + z, x1 + 2.0f, x2, 1e-5f),
          "vt6 signed eye = (%f, %f, %f), got (%f, %f, %f)",
          12.0f + z, x1 + 2.0f, x2,
          s.specialCamEye[0], s.specialCamEye[1], s.specialCamEye[2]);
    nativeGameSession() = nullptr;
}

// ── 7. sceneCameraPoseFromView: the renderer consumer ──────────────────────
static void test_pose_from_view() {
    const float eye[3] = {0.0f, 0.0f, 0.0f};
    const float look[3] = {10.0f, 0.0f, 0.0f};

    // Roll 0: center lands exactly on look; up = the path Y = world up.
    auto c0 = sceneCameraPoseFromView(eye, look, 0.0f, 0.0f, 0.0f);
    CHECK(vecNear(c0.center, 10.0f, 0.0f, 0.0f, 1e-5f),
          "roll0 center = look, got (%f, %f, %f)",
          c0.center[0], c0.center[1], c0.center[2]);
    CHECK(vecNear(c0.up, 0.0f, 1.0f, 0.0f, 1e-5f),
          "roll0 up = (0,1,0), got (%f, %f, %f)",
          c0.up[0], c0.up[1], c0.up[2]);
    // The scene FOV is CAMERA_FOV @0x006c8c38 = 0x1c72 = 7282 units of
    // 1/65536 turn = 40.0012 deg (SetAfterUpdateFunc @0x0019e74c hands it to
    // ALCameraImp::SetPerspectiveFov for every camera every frame). It was
    // asserted as 60 on the strength of 1.7320508 @0x3f6720, which is sqrt(3)
    // inside an audio FFT routine, not a camera constant.
    CHECK(near(c0.fovDegrees, 40.0f, 0.01f), "fov is 40 (CAMERA_FOV = 7282 units)");
    // The special views (native ViewType 4/5/6/8) keep their clip planes:
    // the binary's 0.9 near / 600 far for ViewType > 1 were not checked
    // against a frame, so the old 0.5 / 1000 stand.
    CHECK(near(c0.nearPlane, 0.5f) && near(c0.farPlane, 1000.0f),
          "special-view planes = 0.5 / 1000, got %f / %f",
          c0.nearPlane, c0.farPlane);
    // Roll-only (rx = ry = 0, as setCameraLib feeds it): forward is untouched,
    // up tilts in the path plane. For fwd = +X the basis is X = (0,0,-1),
    // Y = (0,1,0), so up = (-st)*X + ct*Y = (0, cos r, sin r).
    const float r = 0.5f;
    auto c1 = sceneCameraPoseFromView(eye, look, 0.0f, 0.0f, r);
    CHECK(vecNear(c1.center, 10.0f, 0.0f, 0.0f, 1e-5f),
          "roll center unchanged, got (%f, %f, %f)",
          c1.center[0], c1.center[1], c1.center[2]);
    CHECK(vecNear(c1.up, 0.0f, std::cos(r), std::sin(r), 1e-5f),
          "roll up = (0, cos, sin), got (%f, %f, %f)",
          c1.up[0], c1.up[1], c1.up[2]);

    // Degenerate eye == look: the defined fallback (no zero-vector divide).
    auto c2 = sceneCameraPoseFromView(eye, eye, 0.0f, 0.0f, 0.0f);
    CHECK(vecNear(c2.center, 0.0f, 1.0f, 0.0f),
          "degenerate center = eye + (0,1,0), got (%f, %f, %f)",
          c2.center[0], c2.center[1], c2.center[2]);
    CHECK(vecNear(c2.up, 0.0f, 1.0f, 0.0f),
          "degenerate up = (0,1,0), got (%f, %f, %f)",
          c2.up[0], c2.up[1], c2.up[2]);
}

// ── The end of a special view: clearCameraLib = changeGameViewType(getUserGameViewType()) (0x1de738) ──
// Regression (the Windows pass of master e7b2fd73): setReplayCamera set ViewType 4 for the station-result walk and nothing put it back, so
// every later leg ran in the aerial replay stand-in with the cab HUD hidden.
static void test_clear_camera_lib_restores_view() {
    auto b = makeFlatBinding(0.0f);
    auto s = makeState(b);
    nativeGameSession() = &s;

    RoutePos here{0, 3.0f};
    s.userViewType = 0;                 // the cab
    s.viewType = 0;
    s.viewTypeNative = 0;
    setReplayCamera(&here);
    CHECK(s.viewType == 4, "setReplayCamera: ViewType 4, got %d", s.viewType);
    CHECK(s.viewTypeNative == 4, "setReplayCamera: the native mirror follows (the renderer's rail / object selection), got %d", s.viewTypeNative);
    CHECK(s.trainrouteAddr0 == nullptr && s.trainrouteAddr1 == &here, "setReplayCamera: trainrouteAddr = {0, &pos}");
    CHECK(s.userViewType == 0, "setReplayCamera leaves userViewType alone, got %d", s.userViewType);
    s.specialCamActive = true;
    s.trainDir = 1;
    s.trainLen = 5;

    clearCameraLib();
    CHECK(s.viewType == 0, "clearCameraLib: ViewType = userViewType (cab), got %d", s.viewType);
    CHECK(s.viewTypeNative == 0, "clearCameraLib: the cab's native mirror (ViewType 0), got %d", s.viewTypeNative);
    CHECK(!s.specialCamActive, "clearCameraLib: the special-view pose is dropped");
    CHECK(s.trainrouteAddr0 == nullptr && s.trainrouteAddr1 == nullptr, "clearCameraLib: trainrouteAddr cleared");
    CHECK(s.trainDir == 0 && s.trainLen == 0, "clearCameraLib: trainDir / trainLen cleared");
    CHECK(s.userViewType == 0, "clearCameraLib keeps userViewType, got %d", s.userViewType);

    // The user was in the exterior view before the stop: that is the view the walk returns to.
    s.userViewType = 3;
    s.viewType = 3;
    s.viewTypeNative = 3;
    setReplayCamera(&here);
    CHECK(s.viewType == 4, "exterior user: setReplayCamera ViewType 4");
    clearCameraLib();
    CHECK(s.viewType == 3 && s.viewTypeNative == 3 && s.userViewType == 3,
          "exterior user: clearCameraLib returns to ViewType 3 (got %d / native %d / user %d)", s.viewType, s.viewTypeNative, s.userViewType);
    nativeGameSession() = nullptr;
}

// ── 4b. The replayData table (36 rigs, the initializer 0x1856f0) against the cameras the ORIGINAL showed ──────────────────────────────────
// tools/lane/rig_cam_final.py over the rig-lane captures of the original (Yamanote 01 / 06 / 07 / 02 first stops): the walk's _CameraVec, relative to BaseVector,
// gave rig 0 {4.9, -2.1, 3.6 | 0, 0, 0}, rig 1 {2.4, -3.4, 4.6 | 1.9, -0.8, -0.4}, rig 5 {-2.8, -1.9, 5.0 | 1.0, -0.2, 0}, rig 6 {3.2, -1.4, 4.1 | 0, -0.7, 0},
// rig 11 {3.4, -2.6, 6.0 | 0.3, -1.2, 0}, rig 12 {3.8, -1.2, 6.3 | 1.2, 0, 1.3} (eye: lateral, height - 4.8, along | look: lateral, height - 2.0, along).
// The table of the first port had rigs 6..35 wrong (a hand transcription); tools/replay_init_table.py regenerates it from the initializer's stores.
static void test_rig_table() {
    const ReplayCamRecord* r = replayCamRigs();
    struct Want { int rig, flag; float ax, ay, da, bx, by, dc; } want[] = {
        {0, 0, 4.9f, -2.1f, 3.6f, 0.0f, 0.0f, 0.0f},   {1, 1, 2.4f, -3.4f, 4.6f, 1.9f, -0.8f, -0.4f}, {5, 1, -2.8f, -1.9f, 5.0f, 1.0f, -0.2f, 0.0f},
        {6, 1, 3.2f, -1.4f, 4.1f, 0.0f, -0.7f, 0.0f},  {11, 1, 3.4f, -2.6f, 6.0f, 0.3f, -1.2f, 0.0f},  {12, 1, 3.8f, -1.2f, 6.3f, 1.2f, 0.0f, 1.3f}};
    for (const Want& w : want) {
        const ReplayCamRecord& c = r[w.rig];
        CHECK(c.flag == w.flag && near(c.ofsAx, w.ax) && near(c.ofsAy, w.ay) && near(c.distA, w.da) && near(c.ofsBx, w.bx) && near(c.ofsBy, w.by) && near(c.distC, w.dc),
              "rig %d: {%d | %f %f %f | %f %f %f}", w.rig, c.flag, static_cast<double>(c.ofsAx), static_cast<double>(c.ofsAy), static_cast<double>(c.distA),
              static_cast<double>(c.ofsBx), static_cast<double>(c.ofsBy), static_cast<double>(c.distC));
    }
    // only rig 0 has flag 0 (the mirror bit flips the lateral sign of that rig alone)
    int flags0 = 0;
    for (int i = 0; i < kReplayCamRigCount; ++i) flags0 += r[i].flag == 0 ? 1 : 0;
    CHECK(flags0 == 1 && r[0].flag == 0, "only rig 0 has flag 0, got %d", flags0);
}

int main() {
    test_clear_camera_lib_restores_view();
    test_flat_basis();
    test_slope_basis();
    test_guards();
    test_view8();
    test_view4();
    test_rig_table();
    test_view5();
    test_view6();
    test_pose_from_view();
    if (g_fail == 0) std::printf("set_camera_lib_test: all checks passed\n");
    return g_fail == 0 ? 0 : 1;
}
