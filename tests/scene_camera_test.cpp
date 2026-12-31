// scene_camera_test.cpp — locks the three authored per-cockpit camera tables
// and the GEOMETRIC consequences of using them (2026-08-12t).
//
// Provenance for every number asserted here (Ghidra, project `dgf`,
// ARM:LE:32:v8):
//
//   GameViewInit   @0x001dc2ac  — `_CockpitType = *(u32*)(getTrain_direct(
//                                 *getStationStatus()) + 0x1c)`, the single
//                                 write site (store @0x001dc34c).  +0x1c is
//                                 DGF_TrainDataRecord.train_se_selector_1c,
//                                 the SAME authored field InitTrainLight
//                                 @0x001db768 reads as TrainHType.
//   GameViewProc   @0x001dc358  — lines 194-203 pick the eye table by
//                                 ViewType and index it by _CockpitType*0x10;
//                                 line 388 adds _CockpitEyeRot[t].x/.y to
//                                 WinSetViewXYZ's pan/tilt args (ViewType 1
//                                 only; the ViewType 0/2 call at line 405
//                                 passes _MainViewRot alone).
//   _GLOBAL__sub_I_ViewType @0x00185208 — fills all three .bss tables.
//   WinSetViewXYZ  @0x00196724  — basis from normalize(lookat-eye), then
//                                 Rz(roll)*Ry(yaw)*Rx(pitch).
//   sceVu0RotMatrixX @0x001994b4 — angle * DAT_001994e0 (0x4622F983 =
//                                 10430.38 = 65536/2pi) => RADIANS.
//   ALMatrixImp::RotXAM @0x00286e1c — row1' = c*row1 - s*row2, so a positive
//                                 pitch bias tilts the forward axis DOWN.
//
// The value assertions are deliberately paired with geometric assertions:
// a bare `kCockpitEyeRot[0][0] == 0.07f` would pass even if the sign of the
// pitch were inverted in the pose math, which is exactly the tautology trap
// the 2026-08-12p session was burned by.

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "render/scene_camera.h"
#include "gamelogic/diagram_meta_data.h"
#include "gamelogic/game_loop.h"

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

// ── 1. the tables, as decoded from _GLOBAL__sub_I_ViewType's immediates ────
static void test_authored_tables() {
    // _DefaultEyePos @0x006d5620: 8 x (0, y, 1.30).
    const float wantY[8] = {2.38f, 2.48f, 2.64f, 2.80f,
                            3.10f, 3.32f, 3.50f, 2.20f};
    for (int t = 0; t < kCockpitTypeCount; t++) {
        CHECK(near(kDefaultEyePos[t][0], 0.0f), "_DefaultEyePos[%d].x", t);
        CHECK(near(kDefaultEyePos[t][1], wantY[t]),
              "_DefaultEyePos[%d].y = %.4f want %.4f", t, kDefaultEyePos[t][1],
              wantY[t]);
        CHECK(near(kDefaultEyePos[t][2], 1.30f),
              "_DefaultEyePos[%d].z = %.4f want 1.30", t, kDefaultEyePos[t][2]);
    }

    // _CockpitEyePos @0x006d56a0 / _CockpitEyeRot @0x006d56f4: only entries
    // 0..4 are written by the ctor.  The 5-vs-8 asymmetry against
    // _DefaultEyePos is a real constraint on the authored domain, not a
    // decode slip — and it is NOT zero padding: the next symbol after
    // _CockpitEyeRot's 5 entries is OldViewType @0x006d5744 (= 0x006d56f4 +
    // 5*0x10), a live int global.  Indices 5..7 are out of bounds in the
    // ORIGINAL; the clean room substitutes zero rather than emulating an
    // out-of-bounds read (unreachable today, trainHType is 0).
    for (int t = 0; t < kCockpitEyeAuthoredEntries; t++) {
        CHECK(near(kCockpitEyePos[t][0], 0.0f), "_CockpitEyePos[%d].x", t);
        CHECK(near(kCockpitEyePos[t][1], 2.25f),
              "_CockpitEyePos[%d].y = %.4f want 2.25", t, kCockpitEyePos[t][1]);
        CHECK(near(kCockpitEyePos[t][2], 2.00f),
              "_CockpitEyePos[%d].z = %.4f want 2.00", t, kCockpitEyePos[t][2]);
        CHECK(near(kCockpitEyeRot[t][0], 0.07f),
              "_CockpitEyeRot[%d].x = %.4f want 0.07", t, kCockpitEyeRot[t][0]);
        CHECK(near(kCockpitEyeRot[t][1], 0.0f), "_CockpitEyeRot[%d].y", t);
    }
    for (int t = kCockpitEyeAuthoredEntries; t < kCockpitTypeCount; t++) {
        CHECK(near(kCockpitEyePos[t][1], 0.0f) && near(kCockpitEyePos[t][2], 0.0f),
              "_CockpitEyePos[%d] must be the zero substitute", t);
        CHECK(near(kCockpitEyeRot[t][0], 0.0f),
              "_CockpitEyeRot[%d] must be the zero substitute", t);
    }

    // 0.07 rad, not 0.07 of anything else: sceVu0RotMatrixX's scale is
    // 65536/2pi, so the table value is radians.  4.0107 degrees.
    const float deg = 0.07f * 180.0f / 3.14159265f;
    CHECK(near(deg, 4.0107f, 1e-3f), "_CockpitEyeRot.x in degrees = %.4f", deg);

    // ViewType 0/2 -> default table, ViewType 1 -> cockpit table
    // (GameViewProc lines 194-200).
    CHECK(sceneViewKindForNativeViewType(1) == SceneViewKind::Cockpit,
          "native ViewType 1 must select the cockpit table");
    CHECK(sceneViewKindForNativeViewType(0) == SceneViewKind::DefaultEye,
          "native ViewType 0 must select the default table");
    CHECK(sceneViewKindForNativeViewType(2) == SceneViewKind::DefaultEye,
          "native ViewType 2 must select the default table");
}

// ── 2. the eye offset is applied in the PATH frame, and its z runs BACKWARD ─
// GameViewProc line 189-191 feeds (eye - lookat) to ZVectorToMatrix, so the
// basis Z is the backward direction.  The 2026-08-12s survey called this a
// "forward offset"; it is not.  This test fails if someone flips it back.
static void test_eye_offset_is_backward_and_up() {
    // Dead-flat track running along +Z, matching the Yamanote rail table the
    // 4000/4500 m captures use (rail y = -4.00, flat).
    const float pos[3]   = {0.0f, -4.0f,  0.0f};
    const float ahead[3] = {0.0f, -4.0f, 10.0f};

    const SceneCameraPose cab =
        sceneCameraPose(SceneViewKind::Cockpit, /*cockpitType=*/0, pos, ahead);

    // y: rail + 2.25 (_CockpitEyePos[0].y), NOT the old 3.0 stand-in.
    CHECK(near(cab.eye[1], -4.0f + 2.25f),
          "cab eye y = %.4f want %.4f", cab.eye[1], -4.0f + 2.25f);
    CHECK(!near(cab.eye[1], -4.0f + 3.0f),
          "cab eye y must no longer be the 3.0 stand-in");
    // z: 2.00 m BACKWARD along the path (train runs +Z, so eye z = -2.00).
    CHECK(near(cab.eye[2], -2.00f),
          "cab eye z = %.4f want -2.00 (backward, not +2.00)", cab.eye[2]);
    CHECK(near(cab.eye[0], 0.0f), "cab eye x = %.4f want 0", cab.eye[0]);

    // Default eye (native ViewType 0/2), type 0 = (0, 2.38, 1.30).
    const SceneCameraPose def =
        sceneCameraPose(SceneViewKind::DefaultEye, /*cockpitType=*/0, pos, ahead);
    CHECK(near(def.eye[1], -4.0f + 2.38f), "default eye y = %.4f", def.eye[1]);
    CHECK(near(def.eye[2], -1.30f), "default eye z = %.4f want -1.30", def.eye[2]);

    // The band across the 8 default types, high type 6 vs low type 7.
    const SceneCameraPose hi =
        sceneCameraPose(SceneViewKind::DefaultEye, 6, pos, ahead);
    const SceneCameraPose lo =
        sceneCameraPose(SceneViewKind::DefaultEye, 7, pos, ahead);
    CHECK(near(hi.eye[1] - lo.eye[1], 3.50f - 2.20f),
          "default eye band 6-vs-7 = %.4f want 1.30", hi.eye[1] - lo.eye[1]);

    // Types 5..7 in the COCKPIT table are unwritten .bss: zero offset.
    const SceneCameraPose bss =
        sceneCameraPose(SceneViewKind::Cockpit, 6, pos, ahead);
    CHECK(near(bss.eye[0], pos[0]) && near(bss.eye[1], pos[1]) &&
          near(bss.eye[2], pos[2]),
          "cockpit type 6 (past the authored 0..4 domain) must use the zero substitute: eye == run pos");

    // Reverse running: the offset must follow the path, not world Z.
    const float back[3] = {0.0f, -4.0f, -10.0f};
    const SceneCameraPose rev =
        sceneCameraPose(SceneViewKind::Cockpit, 0, pos, back);
    CHECK(near(rev.eye[2], +2.00f),
          "reverse-running cab eye z = %.4f want +2.00", rev.eye[2]);
}

// ── 3. the look bias tilts DOWN, and only in the cockpit view ─────────────
// Asserted geometrically: on level track the look-at point must sit
// tan(0.07) * horizontal_distance BELOW the eye's height.  A sign flip in
// the pose math fails this; echoing the constant would not.
static void test_look_bias_pitches_down() {
    const float pos[3]   = {0.0f, -4.0f,  0.0f};
    const float ahead[3] = {0.0f, -4.0f, 10.0f};

    const SceneCameraPose cab =
        sceneCameraPose(SceneViewKind::Cockpit, 0, pos, ahead);

    const float dx = cab.center[0] - cab.eye[0];
    const float dy = cab.center[1] - cab.eye[1];
    const float dz = cab.center[2] - cab.eye[2];
    const float horiz = std::sqrt(dx * dx + dz * dz);

    CHECK(dy < 0.0f, "cab look must pitch DOWN (dy = %.4f, must be < 0)", dy);
    const float wantDy = -std::tan(0.07f) * horiz;
    CHECK(near(dy, wantDy, 1e-3f),
          "cab look drop = %.4f want %.4f (tan(0.07) * %.4f)", dy, wantDy, horiz);

    // The Cockpit kind carries the authored 0.07 rad bias and nothing else.
    // (2026-10-17: commit 459cacb5 removed the +2.0 deg horizon fit from the
    // default -- it is not an original constant -- but this test still
    // asserted the baked 0.07 + 2 deg and so failed.  DGF_PITCH_DEG remains
    // an A/B offset; this test must run with it unset.)
    const float kAuthoredPitch = 0.07f;
    const float pitchRad = std::atan2(-dy, horiz);
    CHECK(near(pitchRad, kAuthoredPitch, 1e-4f),
          "recovered pitch = %.5f rad want %.5f (authored 0.07)", pitchRad, kAuthoredPitch);

    // The eye itself must not have moved when the bias was applied — the
    // original tilts the look direction only (WinSetViewXYZ leaves param_2
    // alone), and the segment length is preserved.
    CHECK(near(cab.eye[1], -4.0f + 2.25f), "look bias must not move the eye");
    // Because the SAME offset lands on eye and center (GameViewProc lines
    // 202-203), center-eye reduces to ahead-pos exactly — 10 m here — and the
    // bias only rotates that segment, never rescales it.
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    CHECK(near(len, 10.0f, 1e-3f),
          "look bias must preserve the look-at distance (%.4f, want 10.0)", len);

    // ViewType 0/2 gets NO bias (GameViewProc line 405 passes _MainViewRot
    // alone) — the look-at stays exactly the offset ahead point.
    const SceneCameraPose def =
        sceneCameraPose(SceneViewKind::DefaultEye, 0, pos, ahead);
    CHECK(near(def.center[1] - def.eye[1], 0.0f, 1e-5f),
          "default view must have NO pitch bias (dy = %.5f)",
          def.center[1] - def.eye[1]);
}

// ── 4. the pose actually changed vs the retired eyeH = 3.0 stand-in ────────
static void test_regression_vs_standin() {
    const float pos[3]   = {0.0f, -4.0f,  0.0f};
    const float ahead[3] = {0.0f, -4.0f, 10.0f};
    const SceneCameraPose cab =
        sceneCameraPose(SceneViewKind::Cockpit, 0, pos, ahead);

    // Old stand-in: eye = (pos.x, pos.y+3.0, pos.z), center = ahead + 3.0 y.
    CHECK(std::fabs(cab.eye[1] - (pos[1] + 3.0f)) > 0.7f,
          "eye height must have dropped ~0.75 m from the 3.0 stand-in");
    CHECK(std::fabs(cab.eye[2] - pos[2]) > 1.9f,
          "eye must have gained the ~2 m along-path offset the stand-in lacked");

    // Sanity: still a forward-looking camera on a sane scale.
    CHECK(cab.center[2] > cab.eye[2], "camera must still look forward");
    CHECK(cab.fovDegrees > 30.0f && cab.fovDegrees < 120.0f, "sane fov");
    CHECK(cab.up[1] > 0.0f, "up must stay +Y");
}


// ── 5. _ViewCant: the low-pass filter and the RunDir asymmetry ─────────────
// GameViewProc @0x001dc358 lines 380-385 / CompViewCant2 @0x001dd038 line 26.
// Value assertions (the 7/8 pole, the pi/180 scale) are paired with the
// behavioural one a "just flip the sign" port would fail: reverse running is
// HALVED as well as negated, so its fixed point is -0.5x the forward one.
static void test_view_cant_filter() {
    // pi/180 scale: one step from rest with input 1 degree must be
    // (0 + 0 + 1*pi/180) * 0.125.
    // 0.017453294f compiles to exactly the original's DAT_001dc720 bits
    // (0x3c8efa36 = 0.01745329424738884).
    const float oneDeg = 0.017453294f;
    CHECK(near(viewCantStep(0.0f, 1.0f, 1), oneDeg * 0.125f, 1e-9f),
          "first step from rest = %.9f want %.9f",
          viewCantStep(0.0f, 1.0f, 1), oneDeg * 0.125f);

    // The pole is 7/8 exactly: (prev + prev*6)*0.125 == prev*0.875.
    CHECK(near(viewCantStep(1.0f, 0.0f, 1), 0.875f, 1e-6f),
          "zero-input decay must be exactly 7/8 (%.6f)",
          viewCantStep(1.0f, 0.0f, 1));

    // Step response to the authored corpus maximum, +3.000 deg, driven to
    // steady state. The fixed point of x -> 0.875x + 0.125*u is u.
    const float maxCant = 3.0f;
    float fwd = 0.0f;
    for (int i = 0; i < 400; i++) fwd = viewCantStep(fwd, maxCant, 1);
    CHECK(near(fwd, maxCant * oneDeg, 1e-5f),
          "forward steady state = %.6f rad want %.6f (3.000 deg)",
          fwd, maxCant * oneDeg);

    // ... and it must actually take a while to get there: the ramp is real,
    // so a single frame reaches only 1/8 of the target, not all of it.
    float one = viewCantStep(0.0f, maxCant, 1);
    CHECK(one < fwd * 0.2f,
          "the filter must RAMP (frame 1 = %.6f vs steady %.6f)", one, fwd);

    // RunDir < 0: halved AND negated, not merely negated.
    float rev = 0.0f;
    for (int i = 0; i < 400; i++) rev = viewCantStep(rev, maxCant, -1);
    CHECK(near(rev, -0.5f * fwd, 1e-5f),
          "reverse steady state = %.6f want %.6f (= -0.5 * forward)",
          rev, -0.5f * fwd);
    CHECK(!near(rev, -fwd, 1e-4f),
          "reverse must NOT be a plain sign flip of the forward value");
}

// ── 6. the cant actually ROLLS the camera, and banks INTO the curve ────────
// WinSetViewXYZ @0x00196724 stores column 1 of B*Rz*Ry*Rx as the view
// vertical, so param_6 (= _ViewCant) rotates `up` about the forward axis.
//
// The geometric half of this pairing is independent of the pose code: the
// shipped Yamanote RailTable's cant sign is NEGATIVE through right-hand
// curves (measured, tools/cant_probe.cpp + the corpus assertion in
// map_data_test.cpp), and a train on a right-hand curve must lean RIGHT.
// So a negative cant must tilt `up` toward +X for a train running +Z.
static void test_cant_rolls_the_camera() {
    const float pos[3]   = {0.0f, -4.0f,  0.0f};
    const float ahead[3] = {0.0f, -4.0f, 10.0f};

    // (a) zero-cant regression guard: the pose must be UNCHANGED from the
    // pre-cant camera. `up` is now B's own Y axis rather than a literal
    // world +Y, but on this basis those are the same vector, and in general
    // mat4LookAt only consumes up through cross(forward, up).
    const SceneCameraPose zero =
        sceneCameraPose(SceneViewKind::Cockpit, 0, pos, ahead, 0.0f);
    // At zero cant `up` is B's Y axis tilted by the 0.07 rad cockpit PITCH
    // (up must stay perpendicular to the pitched forward) -- it is NOT world
    // +Y.  What must be unchanged is the view matrix: up only enters
    // mat4LookAt through cross(forward, up), and B's Y lies in the plane
    // spanned by forward and world +Y, so both choices orthogonalise to the
    // same basis.  That equivalence is the actual regression guard.
    CHECK(near(zero.up[0], 0.0f, 1e-6f),
          "zero cant must have no sideways lean (up.x = %.6f)", zero.up[0]);
    const Mat4 vpZero = sceneViewProj(zero, 16.0f / 9.0f);
    SceneCameraPose forced = zero;
    forced.up[0] = 0.0f; forced.up[1] = 1.0f; forced.up[2] = 0.0f;
    const Mat4 vpOld = sceneViewProj(forced, 16.0f / 9.0f);
    for (int i = 0; i < 16; i++) {
        CHECK(near(vpZero.m[i], vpOld.m[i], 1e-6f),
              "zero-cant view-proj must match the pre-cant matrix at m[%d] "
              "(%.7f vs %.7f)", i, vpZero.m[i], vpOld.m[i]);
    }

    // (b) the corpus maximum, on a RIGHT-hand curve (cant = -3.000 deg).
    const float cant = -3.0f * 0.017453294f;
    const SceneCameraPose rolled =
        sceneCameraPose(SceneViewKind::Cockpit, 0, pos, ahead, cant);

    CHECK(rolled.up[0] > 0.0f,
          "negative cant (right-hand curve) must lean up toward +X = right "
          "(up.x = %.6f)", rolled.up[0]);

    // Magnitude: the angle between up and world +Y is the cant, exactly.
    // Magnitude: the SIGNED angle from the level `up` to the rolled `up`,
    // measured about the camera's own forward axis, is exactly the cant.
    float fwd[3] = { rolled.center[0] - rolled.eye[0],
                     rolled.center[1] - rolled.eye[1],
                     rolled.center[2] - rolled.eye[2] };
    vec3Normalize(fwd);
    float axis[3];
    vec3Cross(zero.up, rolled.up, axis);
    const float sinPart = axis[0] * fwd[0] + axis[1] * fwd[1] + axis[2] * fwd[2];
    const float cosPart = zero.up[0] * rolled.up[0] + zero.up[1] * rolled.up[1] +
                          zero.up[2] * rolled.up[2];
    const float recovered = std::atan2(sinPart, cosPart);
    CHECK(near(recovered, cant, 2e-3f),
          "recovered roll about the forward axis = %.5f rad want %.5f",
          recovered, cant);
    CHECK(near(rolled.up[0], std::sin(3.0f * 0.017453294f) * std::cos(0.07f),
               2e-3f),
          "up.x = %.6f want sin(3 deg)*cos(pitch) = %.6f", rolled.up[0],
          std::sin(3.0f * 0.017453294f) * std::cos(0.07f));

    // (c) roll must not move the EYE at all, and must leave the look
    // direction essentially alone (WinSetViewXYZ's Rz touches columns 0/1;
    // it reaches column 2 only through the 0.07 rad pitch cross-term).
    CHECK(near(rolled.eye[0], zero.eye[0], 1e-6f) &&
          near(rolled.eye[1], zero.eye[1], 1e-6f) &&
          near(rolled.eye[2], zero.eye[2], 1e-6f),
          "roll must not translate the eye");
    const float dz = rolled.center[2] - rolled.eye[2];
    CHECK(dz > 0.0f, "camera must still look forward under roll");
    const float dyaw =
        std::fabs(rolled.center[0] - zero.center[0]);
    CHECK(dyaw < 0.06f,
          "roll must barely move the look-at (%.5f m over 10 m)", dyaw);

    // (d) the opposite sign leans the opposite way — a LEFT-hand curve.
    const SceneCameraPose left =
        sceneCameraPose(SceneViewKind::Cockpit, 0, pos, ahead, -cant);
    CHECK(left.up[0] < 0.0f,
          "positive cant (left-hand curve) must lean up toward -X = left "
          "(up.x = %.6f)", left.up[0]);
    CHECK(near(left.up[0], -rolled.up[0], 1e-6f),
          "the two lean directions must be mirror images");
}

// ── 7. the projection constants, read out of the original ─────────────────
// SetAfterUpdateFunc @0x0019e74c calls ALCameraImp::SetPerspectiveFov(fov =
// CAMERA_FOV, aspect 1.0, near, far) on every camera every frame:
//   CAMERA_FOV @0x006c8c38 = 0x1c72 = 7282 units of 1/65536 turn = 40.0012 deg
//   near = 5.0 if ViewType <= 1 (`vmov.le s1,#5.0` @0x0019e7bc) else 0.9
//          (literal 0x3f666666 @0x0019e934)
//   far  = 600.0 for every ViewType (literal 0x44160000 @0x0019e930)
// The pre-2026-10-17 60 deg came from reading 1.7320508 @0x3f6720 (sqrt(3)
// inside an audio FFT routine) as 1/tan(30 deg).  The original's traced GL
// matrix maps depth [5, 600] to z_ndc [0, 1], so GL clips at [2.5105, 600]:
// kSceneNearPlane is that GL-equivalent near (section 10 locks the matrix).
static void test_projection_constants() {
    CHECK(near(kSceneFovDegrees, 40.0f, 0.01f),
          "scene FOV = %.4f deg, want 40.0 (CAMERA_FOV 7282 units)",
          kSceneFovDegrees);
    CHECK(near(kSceneFovDegrees, 7282.0f * 360.0f / 65536.0f, 1e-4f),
          "scene FOV must be exactly 7282 * 360 / 65536 deg, got %.6f",
          kSceneFovDegrees);
    CHECK(near(kOriginalNearPlane, 5.0f) && near(kOriginalNearPlaneSpecial, 0.9f),
          "the binary's near literals are 5.0 (ViewType <= 1) / 0.9 (> 1)");
    // The GL near is where the [0,1]-depth (5, 600) projection reaches z_ndc =
    // -1: w = n*f/(2f - n) = 2.5105 m.
    CHECK(near(kSceneNearPlane, 3000.0f / 1195.0f, 1e-4f),
          "kSceneNearPlane = %.5f, want n*f/(2f-n) = 2.51046", kSceneNearPlane);

    const float pos[3]   = {0.0f, -4.0f,  0.0f};
    const float ahead[3] = {0.0f, -4.0f, 10.0f};
    const SceneViewKind kinds[2] = {SceneViewKind::Cockpit,
                                    SceneViewKind::DefaultEye};
    for (SceneViewKind k : kinds) {
        const SceneCameraPose p = sceneCameraPose(k, 2, pos, ahead);
        CHECK(near(p.fovDegrees, kSceneFovDegrees, 1e-4f),
              "driving pose FOV = %.4f", p.fovDegrees);
        CHECK(near(p.nearPlane, 2.5105f, 1e-3f) && near(p.farPlane, 600.0f),
              "driving pose planes = %.4f / %.1f, want 2.5105 / 600",
              p.nearPlane, p.farPlane);
    }

    // Special views (native ViewType 4/5/6/8): same FOV, planes unchanged.
    const float eye[3] = {0.0f, 0.0f, 0.0f};
    const float look[3] = {10.0f, 0.0f, 0.0f};
    const SceneCameraPose sp = sceneCameraPoseFromView(eye, look, 0, 0, 0);
    CHECK(near(sp.fovDegrees, kSceneFovDegrees, 1e-4f), "special FOV %.4f",
          sp.fovDegrees);
    CHECK(near(sp.nearPlane, 0.5f) && near(sp.farPlane, 1000.0f),
          "special-view planes = %.2f / %.1f, want 0.5 / 1000", sp.nearPlane,
          sp.farPlane);

    // The clean room's invented overview keeps its own planes.
    const SceneCameraPose ov =
        sceneCameraPose(SceneViewKind::OverviewStandIn, 0, pos, ahead);
    CHECK(near(ov.nearPlane, 0.5f) && near(ov.farPlane, 1000.0f),
          "overview stand-in planes must stay 0.5 / 1000");

    // The planes reach the projection.
    const SceneCameraPose dp =
        sceneCameraPose(SceneViewKind::DefaultEye, 2, pos, ahead);
    const Mat4 vp = sceneViewProj(dp, 16.0f / 9.0f);
    // 4.2 m ahead of the eye, 1.5 m below it: the platform lip at the
    // original's bottom row.  A 5 m GL near plane clips it (the 2026-10-17
    // black hole); the original's effective 2.51 m must keep it, and clip a
    // point 2 m ahead.
    CHECK(pointInFrustum(vp, 0.0f, dp.eye[1] - 1.5f, dp.eye[2] + 4.2f),
          "a point 4.2 m ahead of the default eye must NOT be near-clipped");
    CHECK(!pointInFrustum(vp, 0.0f, dp.eye[1] - 1.0f, dp.eye[2] + 2.0f),
          "a point 2 m ahead of the default eye must be near-clipped");
    CHECK(pointInFrustum(vp, 0.0f, dp.eye[1] - 1.0f, dp.eye[2] + 20.0f),
          "a point 20 m ahead must be visible");
    CHECK(!pointInFrustum(vp, 0.0f, dp.eye[1], dp.eye[2] + 650.0f),
          "a point 650 m ahead must be beyond the 600 m far clip");
}

// ── 8. the per-diagram _CockpitType table ──────────────────────────────────
// kDiagramTrainHType = gameDataAll[i] -> +0x08 train record -> +0x1c, the
// field GameViewInit @0x001dc2ac stores as _CockpitType.  The Yamanote E231
// formation (23: diagrams 0/1/4/6/7) must be type 2 = _DefaultEyePos[2].y
// 2.64 m, the eye height measured on the original's Osaki standstill frame.
static void test_train_htype_table() {
    int e231 = 0;
    for (int i = 0; i < kDiagramCount; i++) {
        CHECK(kDiagramTrainHType[i] < kCockpitTypeCount,
              "diagram %d: trainHType %d outside _DefaultEyePos' 8 entries", i,
              (int)kDiagramTrainHType[i]);
        if (kDiagramTrainFormation[i] == 23) {
            e231++;
            CHECK(kDiagramTrainHType[i] == 2,
                  "diagram %d (E231 formation 23) trainHType = %d, want 2", i,
                  (int)kDiagramTrainHType[i]);
        }
    }
    CHECK(e231 == 5, "expected 5 E231 diagrams, saw %d", e231);
    CHECK(near(kDefaultEyePos[kDiagramTrainHType[1]][1], 2.64f),
          "Osaki departure diagram 01 must resolve to the 2.64 m eye");
}

// ── 9. the original's measured rail geometry ───────────────────────────────
// orig_p0.png (the original's Osaki standstill frame, 1280x720) was fitted
// with the two rail heads: vanishing row 359.5 (the frame centre, i.e. ZERO
// pitch against the rails) and head-centre separation 56.5 / 96.7 / 136.9 px
// at rows 500 / 600 / 700.  On level, straight track with a pitch-free camera
// and square pixels,
//     separation(row) = (gauge / eyeHeight) * (row - vanishingRow),
// so the focal length (the FOV) CANCELS: the vanishing row pins the pitch and
// the separation slope pins the eye height.  The FOV itself rests only on the
// CAMERA_FOV constant (section 7).
struct Px { float x, row; bool ok; };
static Px projectToPixels(const Mat4& mvp, float W, float H, const float p[3]) {
    const float* m = mvp.m;
    const float cx = m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12];
    const float cy = m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13];
    const float cw = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
    Px r{0.0f, 0.0f, false};
    if (!(cw > 0.0f)) return r;
    r.x = (cx / cw * 0.5f + 0.5f) * W;
    // Row INDEX of the pixel containing this point (index 0 = top row; the
    // frame centre is index 359.5).
    r.row = (1.0f - (cy / cw * 0.5f + 0.5f)) * H - 0.5f;
    r.ok = true;
    return r;
}

// Separation (px) of the two rail heads at the row `targetRow`, found by
// bisecting the along-track distance through the real projection.
static float railSeparationAtRow(const Mat4& mvp, float W, float H,
                                 float railY, float halfGauge, float targetRow) {
    float lo = 2.0f, hi = 1000.0f;
    for (int i = 0; i < 80; i++) {
        const float mid = 0.5f * (lo + hi);
        const float c[3] = {0.0f, railY, mid};
        const Px p = projectToPixels(mvp, W, H, c);
        if (p.ok && p.row > targetRow) lo = mid; else hi = mid;
    }
    const float z = 0.5f * (lo + hi);
    const float l[3] = {-halfGauge, railY, z};
    const float r[3] = {+halfGauge, railY, z};
    const Px pl = projectToPixels(mvp, W, H, l);
    const Px pr = projectToPixels(mvp, W, H, r);
    return std::fabs(pr.x - pl.x);
}

static void test_original_rail_geometry() {
    const float W = 1280.0f, H = 720.0f;
    const float railY = -4.0f;
    const float pos[3]   = {0.0f, railY, 0.0f};
    const float ahead[3] = {0.0f, railY, 10.0f};
    const float kGauge = 1.067f;     // JR narrow gauge, rail-head centres
    const float kOrigVpRow = 359.5f;
    const float kOrigSep[3] = {56.5f, 96.7f, 136.9f};
    const float kRows[3] = {500.0f, 600.0f, 700.0f};
    const float kTolPx = 1.5f;

    // The renderer's cab for the Yamanote E231 train: DefaultEye, type 2.
    const SceneCameraPose cab =
        sceneCameraPose(SceneViewKind::DefaultEye, 2, pos, ahead);
    const Mat4 mvp = sceneViewProj(cab, W / H);

    const float farPt[3] = {0.0f, railY, 100000.0f};
    const Px vp = projectToPixels(mvp, W, H, farPt);
    CHECK(vp.ok && near(vp.row, kOrigVpRow, 0.5f),
          "rail vanishing row = %.2f, original 359.5", vp.row);
    for (int i = 0; i < 3; i++) {
        const float s =
            railSeparationAtRow(mvp, W, H, railY, kGauge * 0.5f, kRows[i]);
        CHECK(near(s, kOrigSep[i], kTolPx),
              "rail separation at row %.0f = %.2f px, original %.1f (+-%.1f)",
              kRows[i], s, kOrigSep[i], kTolPx);
    }

    // Discrimination: the retired cockpit pose (type 0, 2.25 m eye, 0.07 rad
    // pitch) and the neighbouring default-eye types must FAIL these checks,
    // or the test proves nothing about the pose that was chosen.
    const SceneCameraPose old =
        sceneCameraPose(SceneViewKind::Cockpit, 0, pos, ahead);
    const Px vpOld = projectToPixels(sceneViewProj(old, W / H), W, H, farPt);
    CHECK(!vpOld.ok || std::fabs(vpOld.row - kOrigVpRow) > 20.0f,
          "the cockpit pose's vanishing row (%.1f) must sit far from 359.5",
          vpOld.row);
    for (int t : {1, 3}) {
        const SceneCameraPose other =
            sceneCameraPose(SceneViewKind::DefaultEye, t, pos, ahead);
        const float s = railSeparationAtRow(
            sceneViewProj(other, W / H), W, H, railY, kGauge * 0.5f, 500.0f);
        CHECK(std::fabs(s - kOrigSep[0]) > kTolPx,
              "default-eye type %d must NOT match the original at row 500 "
              "(%.2f px)", t, s);
    }
}

// ── 10. the original's traced uMVPMatrix ───────────────────────────────────
// The original's GL matrix at the Osaki standstill frame, identical for all
// seven world draws (world X/Y/Z = this implementation's absolute frame),
// rows clip.r = a X + b Y + c Z + d:
static void test_original_traced_matrix() {
    const double rows[4][4] = {
        {-1.355368, 0.0,      0.742464, -7794.455},   // clip.x
        { 0.0,      2.747386, 0.0,          0.989058}, // clip.y
        { 0.484471, 0.0,      0.884401, -5090.808},   // clip.z
        { 0.480434, 0.0,      0.877031, -5043.384},   // clip.w
    };
    // The eye is where clip.x = clip.y = clip.w = 0; the view axis is the
    // gradient of clip.w.
    const double det = rows[0][0] * rows[3][2] - rows[0][2] * rows[3][0];
    const double b1 = -rows[0][3], b2 = -rows[3][3];
    const double ex = (b1 * rows[3][2] - rows[0][2] * b2) / det;
    const double ez = (rows[0][0] * b2 - rows[3][0] * b1) / det;
    const double ey = -rows[1][3] / rows[1][1];
    const double fl = std::sqrt(rows[3][0] * rows[3][0] + rows[3][2] * rows[3][2]);
    const double fx = rows[3][0] / fl, fz = rows[3][2] / fl;
    CHECK(near((float)ey, -0.36f, 1e-4f), "traced eye y = %.5f, want -0.36", ey);
    CHECK(near((float)(ey - (-3.0)), kDefaultEyePos[2][1], 1e-3f),
          "traced eye is %.4f m above the rails (y -3.00), want _DefaultEyePos[2].y",
          ey + 3.0);
    CHECK(near((float)(rows[1][1] / (16.0 / 9.0)), (float)std::sqrt(
              rows[0][0] * rows[0][0] + rows[0][2] * rows[0][2]), 1e-4f),
          "traced x scale must be the y scale / (16/9)");
    CHECK(near((float)rows[1][1],
               1.0f / std::tan(kSceneFovDegrees * 3.14159265f / 360.0f), 2e-5f),
          "traced y scale %.6f must be 1/tan(kSceneFovDegrees/2) = %.6f",
          rows[1][1], 1.0 / std::tan(kSceneFovDegrees * 3.14159265 / 360.0));

    // (a) the projection: a pose with that eye and axis gives the traced rows.
    SceneCameraPose c{};
    c.eye[0] = (float)ex; c.eye[1] = (float)ey; c.eye[2] = (float)ez;
    c.center[0] = c.eye[0] + 10.0f * (float)fx;
    c.center[1] = c.eye[1];
    c.center[2] = c.eye[2] + 10.0f * (float)fz;
    c.fovDegrees = kSceneFovDegrees;
    c.nearPlane = kSceneNearPlane;
    c.farPlane = kSceneFarPlane;
    const Mat4 vp = sceneViewProj(c, 16.0f / 9.0f);
    const char* rn[4] = {"x", "y", "z", "w"};
    for (int r = 0; r < 4; r++) {
        const float got[4] = {vp.m[r], vp.m[4 + r], vp.m[8 + r], vp.m[12 + r]};
        for (int k = 0; k < 4; k++) {
            // float32 at ~7000 m: positions carry ~5e-4 m of rounding, so the
            // 10 m look vector has ~5e-5 rad of direction error, which the ~7800 m
            // constants amplify to ~0.1.  The coefficients stay within 2e-5.
            const float tol = (k == 3) ? 0.15f : 2e-5f;
            CHECK(near(got[k], (float)rows[r][k], tol),
                  "clip.%s coefficient %d = %.6f, traced %.6f", rn[r], k, got[k],
                  rows[r][k]);
        }
    }

    // (b) the pose construction: a straight, level track with the traced
    // heading, the cab (run position) where the traced eye plus 1.30 m along
    // the heading lies, must reproduce the same matrix through
    // sceneCameraPose(DefaultEye, type 2): y 2.64 up, z 1.30 BACKWARD.
    const float pos[3] = {(float)(ex + 1.30 * fx), -3.0f, (float)(ez + 1.30 * fz)};
    const float ahead[3] = {pos[0] + 5.0f * (float)fx, -3.0f, pos[2] + 5.0f * (float)fz};
    const SceneCameraPose p =
        sceneCameraPose(SceneViewKind::DefaultEye, 2, pos, ahead);
    CHECK(near(p.eye[0], (float)ex, 2e-3f) && near(p.eye[1], (float)ey, 1e-4f) &&
          near(p.eye[2], (float)ez, 2e-3f),
          "pose eye (%.4f, %.4f, %.4f) must equal the traced eye (%.4f, %.4f, %.4f)",
          p.eye[0], p.eye[1], p.eye[2], ex, ey, ez);
    const Mat4 vp2 = sceneViewProj(p, 16.0f / 9.0f);
    for (int r = 0; r < 4; r++) {
        const float got[4] = {vp2.m[r], vp2.m[4 + r], vp2.m[8 + r], vp2.m[12 + r]};
        for (int k = 0; k < 4; k++) {
            const float tol = (k == 3) ? 0.15f : 5e-5f;   // float32 at ~7000 m, see (a)
            CHECK(near(got[k], (float)rows[r][k], tol),
                  "pose clip.%s coefficient %d = %.6f, traced %.6f", rn[r], k,
                  got[k], rows[r][k]);
        }
    }

    // The traced depth row is the binary's (n, f) = (5, 600) mapped to [0, 1]:
    // z_ndc = a - b/w with a = f/(f-n), b = n*f/(f-n).
    const double a = 600.0 / 595.0, b = 3000.0 / 595.0;
    CHECK(near((float)(rows[2][0] / rows[3][0]), (float)a, 2e-5f) &&
          near((float)(rows[2][2] / rows[3][2]), (float)a, 2e-5f),
          "traced clip.z / clip.w slope must be f/(f-n) = %.6f", a);
    CHECK(near((float)(a * rows[3][3] - rows[2][3]), (float)b, 0.02f),
          "traced clip.z offset must be -n*f/(f-n) = -%.4f (got %.4f)", b,
          a * rows[3][3] - rows[2][3]);
}

// ── 11. the original's look-at point, at the Osaki start ─────────────────────
// Fixture: the implementation's track points around the cab at route 2336 d20.79
// (the run position the placement fix gives; its eye agrees with the original's
// traced eye to 2 mm). The traced camera forward is (0.480434, 0, 0.877031),
// heading atan2(x, z) = 28.7137 deg, level.  GameViewProc's look-at is the
// trailing chord blended with the forward half-chord (sceneCameraLookOriginal);
// the forward 5 m chord, the pre-2026-10-17 default, is 0.05 deg off.
static void test_original_look_at() {
    const float p0[3]   = {-1999.7881f, -3.0f, 6847.4756f};
    const float pb10[3] = {-2004.5851f, -3.0f, 6838.7017f};
    const float pf10[3] = {-1994.9690f, -3.0f, 6856.2383f};
    const float pf5[3]  = {-1997.3820f, -3.0f, 6851.8589f};
    const double kRad2Deg = 180.0 / 3.14159265358979;
    const double kTracedHeading = std::atan2(0.480434, 0.877031) * kRad2Deg;
    auto headingOf = [&](const float a[3], const float b[3]) {
        return std::atan2((double)b[0] - a[0], (double)b[2] - a[2]) * kRad2Deg;
    };

    float look[3];
    sceneCameraLookOriginal(p0, pb10, pf10, look);
    const double hOrig = headingOf(p0, look);
    CHECK(std::fabs(hOrig - kTracedHeading) < 0.005,
          "original look-at heading %.4f deg, traced %.4f (diff %+.4f)", hOrig,
          kTracedHeading, hOrig - kTracedHeading);
    const double hFwd5 = headingOf(p0, pf5);
    CHECK(std::fabs(hFwd5 - kTracedHeading) > 0.03,
          "the forward 5 m chord (%.4f deg) must NOT match the traced heading", hFwd5);

    // The cab pose: eye = P(0) + 2.64 up and 1.30 back along the look basis.
    const SceneCameraPose cab =
        sceneCameraPose(SceneViewKind::DefaultEye, 2, p0, look);
    const float teye[3] = {-2000.4130f, -0.3600f, 6846.3377f};
    CHECK(near(cab.eye[0], teye[0], 0.01f) && near(cab.eye[1], teye[1], 0.01f) &&
          near(cab.eye[2], teye[2], 0.01f),
          "cab eye (%.4f, %.4f, %.4f) must match the traced eye (%.4f, %.4f, %.4f) "
          "to 1 cm", cab.eye[0], cab.eye[1], cab.eye[2], teye[0], teye[1], teye[2]);

    // The full matrix against the traced uMVPMatrix rows.
    const double rows[4][4] = {
        {-1.355368, 0.0, 0.742464, -7794.455},
        {0.0, 2.747386, 0.0, 0.989058},
        {0.484471, 0.0, 0.884401, -5090.808},
        {0.480434, 0.0, 0.877031, -5043.384},
    };
    const Mat4 vp = sceneViewProj(cab, 16.0f / 9.0f);
    const char* rn[4] = {"x", "y", "z", "w"};
    for (int r = 0; r < 4; r++) {
        for (int k = 0; k < 4; k++) {
            const float got = (k == 0) ? vp.m[r]
                            : (k == 1) ? vp.m[4 + r]
                            : (k == 2) ? vp.m[8 + r] : vp.m[12 + r];
            const float tol = (k == 3) ? 0.15f : 2e-4f;   // float32 at ~7000 m, see (a)
            CHECK(near(got, (float)rows[r][k], tol),
                  "cab clip.%s coefficient %d = %.6f, traced %.6f", rn[r], k, got,
                  rows[r][k]);
        }
    }
}

int main() {
    test_authored_tables();
    test_eye_offset_is_backward_and_up();
    test_look_bias_pitches_down();
    test_regression_vs_standin();
    test_view_cant_filter();
    test_cant_rolls_the_camera();
    test_projection_constants();
    test_train_htype_table();
    test_original_rail_geometry();
    test_original_traced_matrix();
    test_original_look_at();
    if (g_fail) {
        std::printf("scene_camera_test: %d failure(s)\n", g_fail);
        return 1;
    }
    std::printf(
        "PASS scene_camera_test — _CockpitType resolved to GameViewInit "
        "@0x001dc2ac's train record +0x1c (== TrainHType); _DefaultEyePos "
        "@0x006d5620 (8), _CockpitEyePos @0x006d56a0 (5), _CockpitEyeRot "
        "@0x006d56f4 (5, 0.07 rad = 4.0107 deg) locked; the Cockpit kind "
        "is rail+2.25 m, 2.00 m BACKWARD, 4.01 deg down; the live cab is the "
        "DefaultEye kind (type 2: rail+2.64 m, 1.30 m backward, no pitch) with "
        "CAMERA_FOV 40.0012 deg and 2.5105 m / 600 m planes, matching the original "
        "Osaki frame's traced uMVPMatrix and rail separations\n");
    return 0;
}
