// scene_camera.h — GL-free scene camera math shared by the renderer and the
// headless tests.
//
// These helpers used to live inside gl_renderer.h, which is entirely wrapped
// in `#ifdef DGF_HAS_SDL2` and pulls in SDL + GL headers, so nothing could
// reason about the driving camera without a GL build. The visibility test
// (tests/area_object_visibility_test.cpp) needs exactly the pose and
// projection the scene pass uses; keeping a copy in the test would let the
// two drift apart silently, so the single definition lives here and
// gl_renderer.h consumes it.

#pragma once
#include <cmath>
#include <vector>

namespace dgf {

// ── minimal 4x4 matrix helpers (column-major, GL convention) ──
struct Mat4 { float m[16]; };

inline Mat4 mat4Identity() {
    Mat4 r{};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

inline Mat4 mat4Multiply(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            float sum = 0.0f;
            for (int k = 0; k < 4; k++) sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}

inline Mat4 mat4Perspective(float fovYRadians, float aspect, float zNear, float zFar) {
    Mat4 r{};
    float f = 1.0f / std::tan(fovYRadians * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zFar + zNear) / (zNear - zFar);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * zFar * zNear) / (zNear - zFar);
    return r;
}

inline void vec3Normalize(float v[3]) {
    float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-6f) { v[0] /= len; v[1] /= len; v[2] /= len; }
}

inline void vec3Cross(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

inline Mat4 mat4LookAt(const float eye[3], const float center[3], const float up[3]) {
    float f[3] = { center[0] - eye[0], center[1] - eye[1], center[2] - eye[2] };
    vec3Normalize(f);
    float s[3]; vec3Cross(f, up, s); vec3Normalize(s);
    float u[3]; vec3Cross(s, f, u);
    Mat4 r = mat4Identity();
    r.m[0] = s[0]; r.m[4] = s[1]; r.m[8] = s[2];
    r.m[1] = u[0]; r.m[5] = u[1]; r.m[9] = u[2];
    r.m[2] = -f[0]; r.m[6] = -f[1]; r.m[10] = -f[2];
    r.m[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
    r.m[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    r.m[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
    return r;
}

// ── driving-view camera pose ──
// `pos` is the train's world position; `ahead` is the point the camera looks at:
// the original's look-at (sceneCameraLookOriginal) for the cab, samples[1] for the
// forward-chord A/B.
//
// ── the original's projection constants (read out of the binary, not fitted) ─
// `SetAfterUpdateFunc` @0x0019e74c walks the CameraList EVERY frame and calls
// ALCameraImp::SetPerspectiveFov (vtable +0x21c) on each camera as
//     SetPerspectiveFov(fov = CAMERA_FOV, aspect = 1.0, near, far)
// with
//   * fov: CAMERA_FOV @0x006c8c38, written once by _GLOBAL__sub_I__gp
//     @0x0017db7a as 0x1c72 = 7282 units.  The unit is 1/65536 of a turn, so
//     the vertical FOV is 7282 * 360 / 65536 = 40.0012 deg and
//     ALCameraImp::CalcProjection @0x00328790 takes tan(7282*pi/65536) =
//     tan(20.0006 deg) of the half angle.  (The old 60 deg came from reading
//     1.7320508 @0x3f6720 as 1/tan(30 deg); that constant is sqrt(3) inside
//     an audio FFT routine and has nothing to do with the camera.)
//   * near: 5.0 when the native ViewType <= 1 (`vmov.le s1,#5.0` @0x0019e7bc)
//     and 0.9 otherwise (literal 0x3f666666 @0x0019e934);
//   * far: 600.0 for every ViewType (literal 0x44160000 @0x0019e930).
//
// WHAT THE ORIGINAL'S GL MATRIX REALLY IS (2026-10-17, its traced uMVPMatrix at
// the Osaki standstill frame, identical for every world draw; world X/Y/Z =
// this implementation's absolute frame):
//     clip.x = -1.355368 X               + 0.742464 Z - 7794.455
//     clip.y =             2.747386 Y                 +    0.989058
//     clip.z =  0.484471 X               + 0.884401 Z - 5090.808
//     clip.w =  0.480434 X               + 0.877031 Z - 5043.384
//   * clip.y's scale 2.747386 = 1/tan(7282*pi/65536) = 2.747388 to six digits
//     (so the FOV above is confirmed, not just read); clip.x = that / (16/9);
//   * clip.w = 0 at (-2000.413, -0.360, 6846.338): the eye, 2.64 m above the
//     rails (y -3.00), looking along (0.480434, 0, 0.877031) (heading 28.714
//     deg), level;
//   * clip.z = a*clip.w - b with a = 1.008403 and b = 5.044 (+-0.003 from the
//     six-digit coefficients).  z_ndc = a - b/w is the binary's (n, f) = (5, 600)
//     with the depth range mapped to [0, 1]: a = f/(f-n) = 1.0084034, b =
//     n*f/(f-n) = 5.04202, inside the coefficients' rounding.  GL still clips at
//     z_ndc = -1 and +1, i.e. at w = b/(a+1) = 2.5105 m and w = b/(a-1) = 600 m:
//     nothing nearer than 2.51 m is drawn, but everything between 2.51 and 5 m is
//     (the platform at ~4.2 m in the bottom row of orig_p0.png).  The standard
//     [-1, 1] projection with (n, f) = (2.5105, 600) has the same a and b, so that
//     is what kSceneNearPlane / kSceneFarPlane hand to mat4Perspective.
// (History: feeding the literal 5.0 to the GL projection cut the platform top
// at row 657, MAE 55.43; the old 0.5 drew everything from 0.5 m, MAE 54.92.)
// DGF_NEAR_M / DGF_FAR_M override the planes for A/B runs.  The special views
// (native ViewType > 1) would map 0.9 / 600 the same way (n_eff 0.4503) but
// were not traced, so they keep their old planes.
constexpr float kSceneFovUnits = 7282.0f;                                  // CAMERA_FOV
constexpr float kSceneFovDegrees = kSceneFovUnits * 360.0f / 65536.0f;     // 40.0012
constexpr float kOriginalNearPlane = 5.0f;         // the binary's literal, ViewType <= 1
constexpr float kOriginalNearPlaneSpecial = 0.9f;  // the binary's literal, ViewType > 1
constexpr float kSceneFarPlane = 600.0f;           // the binary's literal, every ViewType
// The GL-equivalent near plane of the [0, 1]-depth (5.0, 600) projection.
constexpr float kSceneNearPlane =
    kOriginalNearPlane * kSceneFarPlane / (2.0f * kSceneFarPlane - kOriginalNearPlane);  // 2.5105
// The same for ViewType > 1 (SetProj near 0.9, 0x19e934): TRACED on the original's exterior frame (ViewType 3, Osaki standstill,
// lane run ext2, frame 2518, uMVPMatrix of the world draws): rowz.xyz / roww.xyz = 1.0015 = f/(f-n) -> n = 0.9, f = 600 (the
// constant column agrees: 6086.4927 = 1.0015024 * 6078.2632 - 0.9014 with b = n f/(f-n) = 0.9014); GL clips at w = 0.4503.
constexpr float kExteriorNearPlane =
    kOriginalNearPlaneSpecial * kSceneFarPlane / (2.0f * kSceneFarPlane - kOriginalNearPlaneSpecial);  // 0.4503

struct SceneCameraPose {
    float eye[3];
    float center[3];
    float up[3] = {0.0f, 1.0f, 0.0f};
    float fovDegrees;
    // Clip planes handed to the projection; sceneViewProj reads these.
    float nearPlane = kSceneNearPlane;
    float farPlane = kSceneFarPlane;
};

// ── the three authored per-cockpit camera tables (2026-08-12t) ─────────────
//
// `GameViewProc` @0x001dc358 indexes all three by `_CockpitType * 0x10`
// (one ALVector stride).  The tables live in .bss (a 160-byte read at
// 0x006d5610 is all zeroes in the image) and are filled at static-ctor time
// by `_GLOBAL__sub_I_ViewType` @0x00185208 — so the values below are that
// function's own immediates, decoded, not a memory dump:
//
//   _DefaultEyePos @0x006d5620 — 8 entries, (0, y, 1.30)
//       y = 0x401851ec 2.38 / 0x401eb852 2.48 / 0x4028f5c3 2.64 /
//           0x40333333 2.80 / 0x40466666 3.10 / 0x40547ae1 3.32 /
//           0x40600000 3.50 / 0x400ccccd 2.20      (z = 0x3fa66666 = 1.30)
//   _CockpitEyePos @0x006d56a0 — only 5 entries written,
//       all (0, 0x40100000 = 2.25, 0x40000000 = 2.00)
//   _CockpitEyeRot @0x006d56f4 — only 5 entries written,
//       all (0x3d8f5c29 = 0.07, 0, 0)
//
// The 5-vs-8 asymmetry is real and it is NOT benign padding: the symbol
// immediately after `_CockpitEyeRot`'s 5 entries is `OldViewType`
// @0x006d5744 (= 0x006d56f4 + 5*0x10), a live int global written by
// `GameTask` @0x001e718c and `MapInit` @0x001ed218.  So a `_CockpitType` of
// 5/6/7 would make the ORIGINAL read past the end of the cockpit tables into
// neighbouring globals — an out-of-bounds read, not a zero vector.  The
// clean room substitutes a ZERO offset/bias for those indices instead of
// emulating that; emulating undefined reads would be inventing behaviour.
// The authored cockpit domain is therefore 0..4, even though TrainHType's
// domain is 0..7 (kDiagramTrainHType hits all of 0..7) and `_DefaultEyePos`
// does carry all 8.  (2026-10-17: the live cab now draws the DefaultEye
// table, which has all 8 entries, so the cockpit-table gap is no longer
// reachable from the renderer even for the types 5..7 trains.)
constexpr int kCockpitTypeCount = 8;          // authored domain 0..7
constexpr int kCockpitEyeAuthoredEntries = 5; // cockpit tables stop at 4

// _DefaultEyePos @0x006d5620
constexpr float kDefaultEyePos[kCockpitTypeCount][3] = {
    {0.0f, 2.38f, 1.30f}, {0.0f, 2.48f, 1.30f}, {0.0f, 2.64f, 1.30f},
    {0.0f, 2.80f, 1.30f}, {0.0f, 3.10f, 1.30f}, {0.0f, 3.32f, 1.30f},
    {0.0f, 3.50f, 1.30f}, {0.0f, 2.20f, 1.30f},
};
// _CockpitEyePos @0x006d56a0 (entries 5..7 are unwritten .bss = zero)
constexpr float kCockpitEyePos[kCockpitTypeCount][3] = {
    {0.0f, 2.25f, 2.00f}, {0.0f, 2.25f, 2.00f}, {0.0f, 2.25f, 2.00f},
    {0.0f, 2.25f, 2.00f}, {0.0f, 2.25f, 2.00f},
    {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
};
// _CockpitEyeRot @0x006d56f4 (entries 5..7 are unwritten .bss = zero).
// UNITS ARE RADIANS: `WinSetViewXYZ` @0x00196724 feeds x/y straight into
// sceVu0RotMatrixX/Y @0x001994b4, which scales by DAT_001994e0 =
// 0x4622F983 = 10430.38 = 65536/(2*pi) to index a 65536-step sine table.
// So 0.07 = 4.0107 degrees.
constexpr float kCockpitEyeRot[kCockpitTypeCount][3] = {
    {0.07f, 0.0f, 0.0f}, {0.07f, 0.0f, 0.0f}, {0.07f, 0.0f, 0.0f},
    {0.07f, 0.0f, 0.0f}, {0.07f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
};

// Which of the three tables a frame uses.  These names exist because the
// clean room's `state.viewType` is INVERTED relative to the native ViewType
// in the renderer only (see ENGINE_DIVERGENCE.md, 2026-08-12t): the game
// logic agrees with the original (`native_ports.h` 0x1dc231: viewType 1 =>
// inCameraSp), but `gl_renderer.h` draws viewType 0 as the cab and viewType 1
// as an INVENTED 26 m overhead camera that has no native counterpart at all.
// Rather than bury that inversion inside this function, the mapping is made
// explicit at the call site by naming the kind.
//
// 2026-10-17: the live cab is drawn as DefaultEye (native ViewType 0), NOT
// Cockpit.  Measured on the original's Osaki standstill frame: the rails'
// vanishing point sits on the frame centre row (zero pitch against the rails,
// which ViewType 1's 0.07 rad bias would lift by ~4 deg) and the rail
// separation fits an eye 2.65 m above the rails (= _DefaultEyePos[2].y 2.64,
// not _CockpitEyePos' 2.25).  The clean room's cab used to be mapped to
// native ViewType 1 (the older assumption that measurement contradicted);
// since 2026-10-27 it is ViewType 0 like the original's, and the live
// renderer takes the roll from viewFinal (GameState::viewRoll: _ViewCant +
// _addviewcant's rocking).
enum class SceneViewKind {
    Cockpit,          // native ViewType 1  — _CockpitEyePos + _CockpitEyeRot
    DefaultEye,       // native ViewType 0/2 — _DefaultEyePos, no look bias
    OverviewStandIn,  // clean-room invention, no native counterpart
};

// Direct transcription of GameViewProc lines 194-200.
inline SceneViewKind sceneViewKindForNativeViewType(int nativeViewType) {
    return nativeViewType == 1 ? SceneViewKind::Cockpit : SceneViewKind::DefaultEye;
}

// The authored eye offset for a view kind + cockpit type, in the PATH FRAME.
// Out-of-domain types read the same zeroes the original's .bss would.
inline void sceneCameraEyeOffsetVec(SceneViewKind kind, int cockpitType,
                                    float out[3]) {
    const bool valid = cockpitType >= 0 && cockpitType < kCockpitTypeCount;
    const float* v = !valid ? nullptr
                   : (kind == SceneViewKind::Cockpit ? kCockpitEyePos[cockpitType]
                                                     : kDefaultEyePos[cockpitType]);
    out[0] = v ? v[0] : 0.0f;
    out[1] = v ? v[1] : 0.0f;
    out[2] = v ? v[2] : 0.0f;
}

// The authored look bias (radians).  Only ViewType 1 applies it —
// GameViewProc line 388 adds _CockpitEyeRot[t].x/.y to WinSetViewXYZ's
// param_4/param_5; the ViewType 0/2 call at line 405 passes _MainViewRot
// alone.
inline void sceneCameraLookBiasVec(SceneViewKind kind, int cockpitType,
                                   float out[3]) {
    const bool valid = kind == SceneViewKind::Cockpit && cockpitType >= 0 &&
                       cockpitType < kCockpitTypeCount;
    out[0] = valid ? kCockpitEyeRot[cockpitType][0] : 0.0f;
    out[1] = valid ? kCockpitEyeRot[cockpitType][1] : 0.0f;
    out[2] = 0.0f;
    // DGF_PITCH_DEG: ± offset to the cockpit pitch (degrees, positive = the
    // same direction as the authored pitch), for A/B sweeps. The default is
    // 0: the authored cockpit pitch with no bias. The old +2.0 (a cycle-439
    // horizon fit on another frame) is not an original constant; on the
    // matched Osaki standstill frame it raised the MAE from 55.05 to 57.03
    // (the original frame is orig_p0.png).
    if (valid) {
        static const char* defPitch = "0.0";
        const char* e = std::getenv("DGF_PITCH_DEG");
        if (!e || !*e) e = defPitch;
        out[0] += static_cast<float>(std::atof(e)) * 0.0174532925f;
    }
}
// WinSetView/WinSetViewXYZ rotation algebra (WinSetViewXYZ @0x196724 lines
// 41-53, the shared core of the cab block below and
// sceneCameraPoseFromView). `fwd` must be unit: B is the ZVectorToMatrix
// basis of fwd (Z = fwd, X = normalize(cross(fwd, (0,-1,0))), Y =
// cross(Z, X); columns), R = Rz(rz)*Ry(ry)*Rx(rx) (sceVu0Rot*Matrix
// left-multiplies each), M = B*R. Returns the normalized M*(R*e2) (the
// rotated forward) and the normalized M*(R*e1) (the camera vertical,
// which WinSetView stores as -column 1).
inline void winSetViewRotation(const float fwd[3], float rx, float ry, float rz,
                               float outFwd[3], float outUp[3]) {
    const float down[3] = {0.0f, -1.0f, 0.0f};
    float xv[3]; vec3Cross(fwd, down, xv); vec3Normalize(xv);
    float yv[3]; vec3Cross(fwd, xv, yv);
    const float cx = std::cos(rx), sx = std::sin(rx);
    const float cy = std::cos(ry), sy = std::sin(ry);
    const float ct = std::cos(rz), st = std::sin(rz);
    const float fx0 = sy * cx, fy0 = -sx, fz0 = cy * cx;   // Ry*Rx*e2
    const float ux0 = sy * sx, uy0 =  cx, uz0 = cy * sx;   // Ry*Rx*e1
    const float fx = ct * fx0 - st * fy0, fy = st * fx0 + ct * fy0;
    const float ux = ct * ux0 - st * uy0, uy = st * ux0 + ct * uy0;
    for (int i = 0; i < 3; i++) {
        outFwd[i] = xv[i] * fx + yv[i] * fy + fwd[i] * fz0;
        outUp[i]  = xv[i] * ux + yv[i] * uy + fwd[i] * uz0;
    }
    vec3Normalize(outFwd);
    vec3Normalize(outUp);
}


// The original's look-at point for the driving views (GameViewProc @0x001dc358,
// traced 2026-10-17).  With P(0) the run position and P(+10), P(-10) the track
// points 10 m ahead and behind along the run direction:
//   T    = (P(0) + P(+10)) / 2
//   R    = ZVectorToMatrix(P(0) - P(-10))     (Z = the trailing chord, unit)
//   look = T + R * (0, 0, 10)  =  T + 10 m * unit(P(0) - P(-10))
// The eye offset (sceneCameraPose) uses the same basis (eye - look), so the view
// direction is the trailing chord blended with the forward half-chord.  On the
// Osaki start this gives a camera heading of 28.7143 deg; the traced heading is
// 28.7137 deg, while the forward 5 m chord (P(+5) - P(0)) gives 28.7635 deg.
inline void sceneCameraLookOriginal(const float p0[3], const float pBack10[3],
                                    const float pFwd10[3], float out[3]) {
    float back[3] = {p0[0] - pBack10[0], p0[1] - pBack10[1], p0[2] - pBack10[2]};
    vec3Normalize(back);
    for (int k = 0; k < 3; ++k)
        out[k] = 0.5f * (p0[k] + pFwd10[k]) + 10.0f * back[k];
}

// Real camera pose (2026-08-12t).  Replaces the eyeH = 3.0f stand-in.
//
// ── how the original places the eye ────────────────────────────────────────
// GameViewProc @0x001dc358:
//   * CameraVec0 = the run position (plus a small sway term, lines 145/166/187
//     — not ported, it is a sub-decimetre idle wobble);
//     CameraVec1 = that position pushed 10 m along the path (lines 104-113,
//     local_c0 = (0, 0, 10.0) through the path matrix).
//   * line 189-191: `local_120 = local_120 - local_110`, i.e. EYE MINUS
//     LOOK-AT.  That is the BACKWARD direction, and it is what
//     `ZVectorToMatrix` @0x00199804 receives — whose Z axis is the supplied
//     vector (axes are the matrix COLUMNS, see train_light.h).
//     >>> CORRECTION to the 2026-08-12s survey, which called the table's z
//     >>> a "forward offset": the basis Z is BACKWARD, so _CockpitEyePos's
//     >>> z = 2.00 puts the eye 2 m BEHIND the run position, not ahead.
//   * line 201-203: the rotated vector is added to BOTH CameraVec0 and
//     CameraVec1 — so the offset TRANSLATES the whole camera and leaves the
//     look direction untouched.  Only _CockpitEyeRot tilts it.
//   * every table entry has x == 0, so the basis X axis never contributes and
//     its handedness (normalize(cross(Z, (0,-1,0))), = -worldX for a train
//     running +Z) is moot.  Do not re-derive it.
//
// ── how the original tilts the look ───────────────────────────────────────
// `WinSetViewXYZ` @0x00196724 rebuilds its own basis from
// normalize(lookat - eye) = FORWARD, then multiplies it by
// Rz(param_6)*Ry(param_5)*Rx(param_4) (each sceVu0Rot*Matrix left-multiplies:
// ALMatrixImp::RotXAM @0x00286e1c computes row1' = c*row1 - s*row2,
// row2' = s*row1 + c*row2).  The new forward is column 2 of the product:
//     forward' = cos(t)*Z_view - sin(t)*Y_view
// with Y_view = cross(Z_view, X_view) = world up on level track.  So a
// POSITIVE _CockpitEyeRot.x pitches the view DOWN — 0.07 rad = 4.0107 deg.
// `cantRadians` is `_ViewCant` @0x006d5614 = GameState::cantAngle: the
// already-smoothed, already-RunDir-signed track roll GameViewProc hands to
// WinSetViewXYZ as param_6.  Defaulted so the existing call sites that have
// no run state (visibility/wall-span tests) keep the level camera.
// `swayOffset` (GameState::swayOffset, world axes) is the sum of GameViewProc's three sway oscillators (0x1dca2c..0x1dce1e): the
// original adds it to the world run position (local_120) BEFORE `local_120 - local_110` (eye minus look) becomes the basis of
// ZVectorToMatrix, so it tilts the basis the eye offset is rotated by and nothing else - eye and look move together, the view
// direction (look - eye) is unchanged. nullptr = no sway.
inline SceneCameraPose sceneCameraPose(SceneViewKind kind, int cockpitType,
                                       const float pos[3], const float ahead[3],
                                       float cantRadians = 0.0f,
                                       const float* swayOffset = nullptr) {
    SceneCameraPose c{};
    c.up[0] = 0.0f; c.up[1] = 1.0f; c.up[2] = 0.0f;

    if (kind == SceneViewKind::OverviewStandIn) {
        // Clean-room invention (no native counterpart) — left exactly as it
        // was so the V-key overview stays usable as a debug view.
        c.eye[0] = pos[0] - 18.0f;
        c.eye[1] = pos[1] + 26.0f;
        c.eye[2] = pos[2];
        c.center[0] = ahead[0];
        c.center[1] = ahead[1] + 1.0f;
        c.center[2] = ahead[2];
        c.fovDegrees = 75.0f;
        // The invented debug view keeps its own planes (the 600 m far plane
        // belongs to the original's driving cameras).
        c.nearPlane = 0.5f;
        c.farPlane = 1000.0f;
        return c;
    }

    // Path frame, exactly as ZVectorToMatrix builds it from (eye - lookat).
    float zb[3] = { pos[0] - ahead[0], pos[1] - ahead[1], pos[2] - ahead[2] };
    if (swayOffset != nullptr)   // local_120 += (outA, outB + outC, 0) first (float adds of the world coordinates, as the original)
        for (int i = 0; i < 3; i++) zb[i] = (pos[i] + swayOffset[i]) - ahead[i];
    vec3Normalize(zb);
    const float down[3] = {0.0f, -1.0f, 0.0f};
    float xb[3]; vec3Cross(zb, down, xb); vec3Normalize(xb);
    float yb[3]; vec3Cross(zb, xb, yb);

    float v[3]; sceneCameraEyeOffsetVec(kind, cockpitType, v);
    const float off[3] = {
        xb[0] * v[0] + yb[0] * v[1] + zb[0] * v[2],
        xb[1] * v[0] + yb[1] * v[1] + zb[1] * v[2],
        xb[2] * v[0] + yb[2] * v[1] + zb[2] * v[2],
    };
    for (int i = 0; i < 3; i++) {
        c.eye[i] = pos[i] + off[i];
        c.center[i] = ahead[i] + off[i];   // same offset on BOTH (lines 202-203)
    }

    // ── authored look bias + track cant roll, in WinSetViewXYZ's own basis ──
    //
    // `WinSetViewXYZ` @0x00196724 lines 41-53 builds
    //     R = Rz(param_6) * Ry(param_5) * Rx(param_4)      (identity, then
    //         sceVu0RotMatrixX/Y/Z each LEFT-multiply -- ALMatrixImp::RotZAM
    //         @0x00287150 lines 93-105 do row0' = c*row0 - s*row1,
    //         row1' = s*row0 + c*row1, which is exactly A*M with A the
    //         STANDARD Rz; RotXAM is the same shape one axis over)
    //     M = B * R                                        (sceVu0MulMatrix
    //         of the ZVectorToMatrix basis B with R)
    // and then stores COLUMN 2 of M as the view forward (pfVar3[4..6] =
    // local_50/local_40/local_30 = M[0][2]/M[1][2]/M[2][2]) and -COLUMN 1 as
    // the view vertical (pfVar3[0..2] = -M[0][1]/-M[1][1]/-M[2][1]).  So:
    //     forward = B * (R * e2)      up = B * (R * e1)
    // param_6 is the ROLL and it is the cant: GameViewProc line 390 passes
    // `_ViewCant` there.
    //
    // With bx = bias.x (pitch), by = bias.y (yaw), t = cant:
    //     R*e2 = Rz * (sy*cx, -sx, cy*cx)
    //     R*e1 = Rz * (sy*sx,  cx, cy*sx)
    //     Rz*(a,b,c) = (ct*a - st*b, st*a + ct*b, c)
    // Note the roll DOES perturb the forward axis once pitch is non-zero --
    // building the product rather than folding roll out keeps that exact.
    //
    // At t == 0 the up returned is B's own Y axis, which lies in the plane
    // spanned by forward and world +Y; mat4LookAt only uses up through
    // cross(forward, up), so that is numerically the SAME view matrix the
    // pre-cant code produced by passing world +Y.  (Locked by
    // tests/scene_camera_test.cpp's zero-cant regression guard.)
    float bias[3]; sceneCameraLookBiasVec(kind, cockpitType, bias);
    {
        float fwd[3] = { c.center[0] - c.eye[0], c.center[1] - c.eye[1],
                         c.center[2] - c.eye[2] };
        const float dist = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] +
                                     fwd[2] * fwd[2]);
        if (dist > 1e-6f) {
            fwd[0] /= dist; fwd[1] /= dist; fwd[2] /= dist;
            float f2[3], u2[3];
            winSetViewRotation(fwd, bias[0], bias[1], cantRadians, f2, u2);
            for (int i = 0; i < 3; i++) {
                c.center[i] = c.eye[i] + f2[i] * dist;
                c.up[i] = u2[i];
            }
        }
    }
    // The original's vertical FOV: CAMERA_FOV = 7282 units = 40.0012 deg
    // (kSceneFovDegrees above carries the decode and the addresses).  The
    // 60 deg this used to carry was a misread: 1.7320508 @0x3f6720 is
    // sqrt(3) inside an audio FFT routine, not 1/tan(30 deg), and the
    // 70 / 60 / 46.8 deg experiments that followed were all tuned against a
    // camera that was ALSO 4 deg too low (the cockpit pitch) and 0.4 m too
    // near the rails.  The clip planes keep the pose defaults, 2.5105 / 600
    // (the original's traced projection, see kSceneNearPlane).
    // DGF_FOV_DEG: A/B override of the vertical FOV, kept for sweeps.
    c.fovDegrees = kSceneFovDegrees;
    c.nearPlane = kSceneNearPlane;
    c.farPlane = kSceneFarPlane;
    {
        // A/B overrides of the driving-view clip planes, in metres
        // (DGF_NEAR_M=0.5 and DGF_FAR_M=1000 reproduce the pre-trace planes).
        const char* n = std::getenv("DGF_NEAR_M");
        if (n && *n) {
            const float v = static_cast<float>(std::atof(n));
            if (v >= 0.05f && v <= 20.0f) c.nearPlane = v;
        }
        const char* f = std::getenv("DGF_FAR_M");
        if (f && *f) {
            const float v = static_cast<float>(std::atof(f));
            if (v >= 50.0f && v <= 5000.0f) c.farPlane = v;
        }
    }
    {
        const char* e = std::getenv("DGF_FOV_DEG");
        if (e && *e) {
            const float f = static_cast<float>(std::atof(e));
            if (f >= 30.0f && f <= 120.0f) c.fovDegrees = f;
        }
    }
    return c;
}
// Special-view (native ViewType 4/5/6/8) camera pose: WinSetView @0x196645 /
// WinSetViewXYZ @0x196725 as an (eye, center, up) triple. The original
// builds the view basis from normalize(look - eye) (ZVectorToMatrix),
// left-multiplies Rz(rz)*Ry(ry)*Rx(rx) (WinSetView passes rx = ry = 0,
// roll only) and stores column 2 as the forward and -column 1 as the
// vertical; it never touches the projection, so the scene FOV
// (CAMERA_FOV = 40.0012 deg, shared by every ViewType) stands. The clip planes
// of these views stay as they were (0.5 / 1000): the binary's 0.9 near /
// 600 far for ViewType > 1 were not verified against a frame. The renderer's
// mat4LookAt consumes the triple exactly like the cab pose. (The BaseVector conversion the original does inside the view
// pipeline -- trRilSetBaseVector / trRilVec2BaseVec -- is applied at the
// setCameraLib boundary, so `eye`/`look` arrive in world coordinates.)
inline SceneCameraPose sceneCameraPoseFromView(const float eye[3],
                                               const float look[3],
                                               float rx, float ry, float rz) {
    SceneCameraPose c{};
    c.eye[0] = eye[0]; c.eye[1] = eye[1]; c.eye[2] = eye[2];
    c.fovDegrees = kSceneFovDegrees;
    c.nearPlane = 0.5f;
    c.farPlane = 1000.0f;
    float fwd[3] = { look[0] - eye[0], look[1] - eye[1], look[2] - eye[2] };
    const float dist = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] +
                                 fwd[2] * fwd[2]);
    if (dist <= 1e-6f) {
        // Degenerate eye == look: a defined fallback instead of a
        // zero-vector normalization (WinSetView divides unguarded;
        // setCameraLib never feeds it a zero delta).
        c.center[0] = eye[0]; c.center[1] = eye[1] + 1.0f; c.center[2] = eye[2];
        c.up[0] = 0.0f; c.up[1] = 1.0f; c.up[2] = 0.0f;
        return c;
    }
    fwd[0] /= dist; fwd[1] /= dist; fwd[2] /= dist;
    float f2[3], u2[3];
    winSetViewRotation(fwd, rx, ry, rz, f2, u2);
    for (int i = 0; i < 3; i++) {
        c.center[i] = c.eye[i] + f2[i] * dist;
        c.up[i] = u2[i];
    }
    return c;
}


inline Mat4 sceneViewProj(const SceneCameraPose& c, float aspect) {
    Mat4 view = mat4LookAt(c.eye, c.center, c.up);
    Mat4 proj = mat4Perspective(c.fovDegrees * 3.14159265f / 180.0f, aspect,
                                c.nearPlane, c.farPlane);
    return mat4Multiply(proj, view);
}

// True when a world-space point lands inside the clip volume.
inline bool pointInFrustum(const Mat4& mvp, float x, float y, float z) {
    const float* m = mvp.m;
    const float cx = m[0] * x + m[4] * y + m[8] * z + m[12];
    const float cy = m[1] * x + m[5] * y + m[9] * z + m[13];
    const float cz = m[2] * x + m[6] * y + m[10] * z + m[14];
    const float cw = m[3] * x + m[7] * y + m[11] * z + m[15];
    if (cw <= 0.0f) return false;
    return cx >= -cw && cx <= cw && cy >= -cw && cy <= cw &&
           cz >= -cw && cz <= cw;
}

// ── Sight-wall barrier geometry (trRilRendWall2 stand-in) ──
//
// Extracted from gl_renderer.h's scene pass so the emitted GEOMETRY can be
// asserted headlessly instead of only eyeballed (2026-08-12p). The shape is
// dictated by Ghidra, not chosen:
//   * `trRilRendWall2` @0x00206b0c emits ONE placement per segment — the old
//     code mirrored every segment to both flanks, doubling the wall count.
//   * its only offset is `(0,0,5.0)` put through the matrix built by
//     `ZVectorToMatrix_start` @0x001999b0, which writes the supplied
//     direction into the matrix's COLUMN 2 (work offsets 8/24/40) — so the
//     offset runs ALONG the path. The old code applied a LATERAL offset of
//     ±(kTrackHalfWidth + 3.0), i.e. on the wrong axis entirely.
// Hence: the barrier rides the authored span path with zero lateral
// displacement, two triangles (18 floats) per segment. The extrusion hangs
// BELOW the span point: the resolved curb box (resolveWallModel) spans
// local y [-0.48, +0.02] — the wall hangs from the deck edge at the span
// record, so the flat fallback matches that (2026-09-23; the 2026-08-12p
// upward 2.0 m stand-in sat 2 m above the original's curb).
inline void buildWallStripQuads(const std::vector<float>& pts, float height,
                                std::vector<float>* out) {
    for (size_t i = 0; i + 3 < pts.size(); i += 3) {
        const float dx = pts[i + 3] - pts[i];
        const float dz = pts[i + 5] - pts[i + 2];
        if (std::sqrt(dx * dx + dz * dz) < 1e-4f) continue;
        const float ax = pts[i], ay = pts[i + 1], az = pts[i + 2];
        const float bx = pts[i + 3], by = pts[i + 4], bz = pts[i + 5];
        const float q[18] = {
            ax, ay,            az,
            bx, by,            bz,
            bx, by - height,   bz,
            ax, ay,            az,
            bx, by - height,   bz,
            ax, ay - height,   az,
        };
        for (float v : q) out->push_back(v);
    }
}

}  // namespace dgf
