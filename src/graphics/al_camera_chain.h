// src/graphics/al_camera_chain.h - the original's cab camera chain down to the uMVPMatrix of the world draws, in binary32, op for op.
//
// The chain (Ghidra `dgf` + Binary Ninja, both read 2026-11-11):
//
//   GameViewProc 0x1dc358 (ViewType 0/2)
//     BaseVector := P0 = trRilRoutePosToVector(_RunRoutePos)        (trRilSetBaseVector 0x205c54, also DALScreenExecCommand case 5:
//                                                                    SetDrawBindTranslation(-BaseVector))
//     CameraVec0 = P0 - BaseVector (= 0), CameraVec1 = look - BaseVector              (trRilVec2BaseVec 0x20...: ALVectorImp::Sub)
//     local_120 = (P0 + sway) - look ; B = ZVectorToMatrix(local_120) ; off = sceVu0ApplyMatrix(B, _DefaultEyePos[_CockpitType])
//     CameraVec0 += off ; CameraVec1 += off
//     WinSetViewXYZ 0x196724 (Win0, CameraVec0, CameraVec1, _MainViewRot.x, _MainViewRot.y, _ViewCant + _addviewcant)
//       -> the camera block of H_WIN+0x14: eye = CameraVec0, forward = M.column2, up = -M.column1      (camera.h winViewBasis)
//   SetAfterUpdateFunc 0x19e74c (camera-update prologue, camera_update.h), per camera, per frame
//       Zvec = -forward ; N = ZVectorToMatrix3(Zvec, up) ; quat = ALQuatImp::Assign(N) ; node.position = eye ; node.quat = quat
//   ALCameraImpGLES::Use 0x38fa80 (node without target)
//       M = ALMatrixImp::AssignQuat(quat) (0x286928, VFP plain ops) ; eye = M.translation (= node position)
//       back = ALVectorImp::Rot2((0,0,-1), M) ; upv = ALVectorImp::Rot2((0,1,0), M) ; at = back + eye
//       V = ALMatrixImp::LookAt(eye, at, upv) (0x288aac)
//       VP = ALMatrix44Imp::Mul44_34(P, V) with P = ALCameraImp::CalcProjection 0x328790 -> ALMatrix44Imp::Frustum 0x28bcc0
//   ALVertexListImpShaderIndexGLES::DrawBind 0x38d7f0 / DrawBindDraw 0x387e10: the merged static geometry (the oki objects, the ground) is baked in the world
//   frame (the vertices carry absolute coordinates up to ~2e4) and the draw's uMVP = Mul44_34(VP, [I | -BaseVector]).
//
// Every product and sum is the chained VFP/NEON multiply-add (vmla.f32 = round(round(a*b) + c), src/graphics/vmla.h), the ops of math.h. Verified bit for bit
// against 40 frame-synchronous ring frames of the original (tests/al_camera_chain_test.cpp: the 12 rotation-block entries of every frame, and the translation
// column of the frames whose BaseVector the test pins).
//
// What is NOT exact here (documented, measured):
//   * P11/P00 depend on tanf(7282 * pi/65536), which the original takes from its libm: kAlTanHalfFovBits is the correctly rounded value (= glibc 2.41's on the lane), a libm-independent
//     constant for the port; it reproduces every recorded frame (the start frames' [1][1] = 2.74738646 is P11 * V[1][1] with V[1][1] a hair above 1 from the quaternion round trip).
//   * The (PlatformZMin, PlatformZMax) of the GL matrix are solved from the recorded P22 / P23 (n = 5, f = 600): (1.0, 0.0); the globals 0x74c2d8+8 / 0x61e794+4
//     are runtime-initialised and were not read.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "camera.h"
#include "camera_update.h"
#include "view_chain_types.h"
#include "math.h"

namespace dgf {
namespace gfx {

// tanf(7282 * 4.79369e-05f) of ALCameraImp::CalcProjection 0x328790 (CAMERA_FOV 7282 units; the literal at 0x328b64 is 0x38490fdb = pi/65536).
constexpr uint32_t kAlTanHalfFovBits = 0x3eba5be4u;
constexpr int kAlCameraFovUnits = 7282;
constexpr float kAlCameraNear = 5.0f;     // SetProj arg (ViewType <= 1), camera_update.h
constexpr float kAlCameraFar = 600.0f;
// SetAfterUpdateFunc 0x19e74c, Binary Ninja pseudo-C: `if (ViewType > 1) near = 0x3f666666 (0.9f) else near = 0x40a00000 (5.0f)`, far = 0x44160000 (600.0f), aspect 0x3f800000 (1.0f), read
// per frame from the live ViewType (0x6d55dc). So the near plane of the exterior view (3), the default eye resolved from a macro with no command (2) and every special view (4..8) is 0.9, the
// cab's (0) and the legacy overview's (1) 5.0. The recorded exterior frame (orig_wheel0): P22 = -1.0015022 = f / (n - f) for n = 0.9.
constexpr float kAlCameraNearViewType2 = 0.9f;
inline float alCameraNearForViewType(int nativeViewType) { return nativeViewType > 1 ? kAlCameraNearViewType2 : kAlCameraNear; }
// Solved from the recorded P22 = -1.0084034 and P23 = -5.0420170 of the GL matrix (this+0xbc): (zmin * f - n * zmax) / (n - f) and ((zmin - zmax) * f * n) / (n - f).
constexpr float kAlPlatformZMin = 1.0f;
constexpr float kAlPlatformZMax = 0.0f;

// ALMatrixImp::AssignQuat 0x286928 (VFP: vmul / vadd / vsub only, no accumulate).
inline void alMatrixAssignQuat(ALMatrix& m, const ALQuat& q) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float yy = y * y, zz = z * z, xx = x * x;
    const float xz = x * z, wz = w * z, xy = x * y, zy = z * y, wx = w * x, wy = w * y;
    const float s7 = yy + zz, s9 = xx + zz, s11 = xx + yy;
    const float s4 = s7 + s7, s5 = s9 + s9, s11b = s11 + s11;
    const float m01 = xy - wz, m10 = wz + xy, m02 = wy + xz, m20 = xz - wy, m12 = zy - wx, m21 = wx + zy;
    m.m[0][0] = 1.0f - s4;   m.m[0][1] = m01 + m01;  m.m[0][2] = m02 + m02;  m.m[0][3] = 0.0f;
    m.m[1][0] = m10 + m10;   m.m[1][1] = 1.0f - s5;  m.m[1][2] = m12 + m12;  m.m[1][3] = 0.0f;
    m.m[2][0] = m20 + m20;   m.m[2][1] = m21 + m21;  m.m[2][2] = 1.0f - s11b; m.m[2][3] = 0.0f;
}

// ALVectorImp::Rot2 0x2821a0: v = R * v (rows: vmul, vmla, vmla; the translation column is not read).
inline void alVectorRot2(ALVector& v, const ALMatrix& M) {
    const float vx = v.x, vy = v.y, vz = v.z;
    float x = vx * M.m[0][0], y = vx * M.m[1][0], z = vx * M.m[2][0];
    x = dgf::vmlaf(vy, M.m[0][1], x); y = dgf::vmlaf(vy, M.m[1][1], y); z = dgf::vmlaf(vy, M.m[2][1], z);
    x = dgf::vmlaf(vz, M.m[0][2], x); y = dgf::vmlaf(vz, M.m[1][2], y); z = dgf::vmlaf(vz, M.m[2][2], z);
    v.x = x; v.y = y; v.z = z;
}

// ALMatrixImp::LookAt 0x288aac: z = normalize(eye - at), x = normalize(up x z), y = z x x; rows x / y / z with translation -dot(eye, row).
inline void alMatrixLookAt(ALMatrix& V, const ALVector& eye, const ALVector& at, const ALVector& up) {
    ALVector z;
    sceVu0SubVector(z, eye, at);
    sceVu0Normalize(z, z);
    ALVector x;
    crossProduct(x, up, z);
    sceVu0Normalize(x, x);
    ALVector y;
    crossProduct(y, z, x);
    V.m[0][0] = x.x; V.m[0][1] = x.y; V.m[0][2] = x.z;
    V.m[0][3] = -sceVu0InnerProduct(eye, x);
    V.m[1][0] = y.x; V.m[1][1] = y.y; V.m[1][2] = y.z;
    V.m[1][3] = -sceVu0InnerProduct(eye, y);
    V.m[2][0] = z.x; V.m[2][1] = z.y; V.m[2][2] = z.z;
    V.m[2][3] = -sceVu0InnerProduct(eye, z);
}

// ALMatrix44Imp::Frustum 0x28bcc0 (VFP: vmul / vsub / vnmls / vdiv; rect = {left, bottom, right, top}).
inline void alFrustum(ALMatrix44& m, const float rect[4], float n, float f, float zmin, float zmax) {
    const float left = rect[0], bottom = rect[1], right = rect[2], top = rect[3];
    float s15 = n * zmax;
    float s3 = zmin - zmax;
    const float zf = zmin * f;
    s15 = zf - s15;                  // vnmls: (s2 * s1) - s15, chained
    s3 = s3 * f;
    const float s1 = n - f;
    const float s0 = s3 * n;
    const float w = right - left;
    const float h = top - bottom;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) m.m[i][j] = 0.0f;
    m.m[3][2] = -1.0f;
    m.m[0][2] = (left + right) / w;
    m.m[2][2] = s15 / s1;
    m.m[0][0] = (n + n) / w;
    m.m[2][3] = s0 / s1;
    m.m[1][1] = (n + n) / h;
    m.m[1][2] = (bottom + top) / h;
}

// ALCameraImp::CalcProjection 0x328790, perspective branch, GL matrix (this+0xbc): viewport vpW x vpH, aspect scale 1.0, no centre offset (this+0x1cc/0x1d0 = 0),
// screen scale fields [r5+0x2c] = [r5+0x38] = 1.0, [r5+0x3c] = [r5+0x40] = 0. The half-height of the near rectangle is tan * near; the half-width is
// (vpW * 1.0 / vpH) times it.
inline void alCameraProjectionGL(ALMatrix44& P, int vpW, int vpH, float nearP = kAlCameraNear, float farP = kAlCameraFar) {
    float t;
    const uint32_t tb = kAlTanHalfFovBits;
    std::memcpy(&t, &tb, 4);
    const float H = t * nearP;
    float a = (static_cast<float>(vpW) * 1.0f) / static_cast<float>(vpH);
    a = a * H;
    const float rect[4] = {-a, -H, a, H};
    alFrustum(P, rect, nearP, farP, kAlPlatformZMin, kAlPlatformZMax);
}

// SetAfterUpdateFunc + ALCameraImpGLES::Use: the view matrix (3x4) of the camera whose H_WIN block holds (up, forward, eye).
inline void alCameraViewFromBlock(ALMatrix& V, const ALVector& up, const ALVector& forward, const ALVector& eye) {
    const ALVector zvec{-forward.x, -forward.y, -forward.z};   // Negate 0x282468
    ALMatrix N;
    zVectorToMatrix3(zvec, N, up);                              // 0x199894
    ALQuat q;
    quatAssign(q, N);                                           // ALQuatImp::Assign 0x29704c
    ALMatrix Nq;
    alMatrixAssignQuat(Nq, q);                                  // node world matrix (rotation); the translation is the node position = eye
    ALVector back{0.0f, 0.0f, -1.0f}, upv{0.0f, 1.0f, 0.0f};
    alVectorRot2(back, Nq);
    alVectorRot2(upv, Nq);
    ALVector at;
    sceVu0AddVector(at, back, eye);                             // FloatVectorAdd(back, eye)
    alMatrixLookAt(V, eye, at, upv);
}

// The inputs of the cab camera, as the original's GameViewProc has them.
struct CabCameraChainIn {
    float p0[3];         // trRilRoutePosToVector(_RunRoutePos): local_120, also the BaseVector
    float look[3];       // the look point local_110 (world)
    const float* sway;   // GameViewProc's sway oscillator sum added to local_120 (world axes), or nullptr
    float eyeOffset[3];  // _DefaultEyePos[_CockpitType]
    float rx, ry, rz;    // WinSetViewXYZ's _MainViewRot.x / .y and _ViewCant + _addviewcant
    int vpW, vpH;
};

// GameViewProc's look point (0x1dc358, ViewType < 3): T = (P(+10) + P0) * 0.5; B = ZVectorToMatrix(P0 - P(-10)); look = ApplyMatrix([B | T], (0, 0, 10)).
// (The original subtracts the previous frame's BaseVector from both vectors first: with the BaseVector within a few metres of P0 both subtractions and their
// difference are exact in binary32, so P0 - P(-10) is formed directly.)
inline void cabLookExact(const float p0[3], const float pBack10[3], const float pFwd10[3], float out[3]) {
    const ALVector P0{p0[0], p0[1], p0[2]};
    const ALVector Pb{pBack10[0], pBack10[1], pBack10[2]};
    const ALVector Pf{pFwd10[0], pFwd10[1], pFwd10[2]};
    ALVector d;
    sceVu0SubVector(d, P0, Pb);
    ALMatrix B;
    zVectorToMatrix(d, B);
    B.m[0][3] = (Pf.x + P0.x) * 0.5f;
    B.m[1][3] = (Pf.y + P0.y) * 0.5f;
    B.m[2][3] = (Pf.z + P0.z) * 0.5f;
    ALVector r;
    sceVu0ApplyMatrix(r, B, ALVector{0.0f, 0.0f, 10.0f});
    out[0] = r.x; out[1] = r.y; out[2] = r.z;
}

// The uMVPMatrix (column-major, GL upload order: element (row r, col c) = out[c * 4 + r]) of a draw whose vertices are in the absolute world frame (the DrawBind
// geometry), from the two camera vectors the game hands WinSetViewXYZ: Mul44_34(P * V, [I | -BaseVector]).
// What the object-local (direct) draws need besides the world MVP: the AL camera's VP (= Mul44_34(P, V)) and the H_WIN camera block (eye / up / forward) the window's
// view matrix (camera+0x30, sceVu0CameraMatrix) is built from, plus the BaseVector of the frame. Filled by alCameraMvpFromVecs / cabCameraChainMvp when asked.
struct CabCameraChainDetail {
    ALMatrix44 vp;
    ALVector eye, up, forward;
    float baseVector[3] = {0.0f, 0.0f, 0.0f};
};

// The camera block (up, forward, eye of the H_WIN camera, written by WinSetViewXYZ or WinSetView) to the uMVPMatrix of a world draw: SetAfterUpdateFunc / ALCameraImpGLES::Use (the view),
// CalcProjection (near / far from SetProj), Mul44_34(P * V, [I | -BaseVector]).
inline void alCameraMvpFromBlock(const ALVector& up, const ALVector& fwd, const ALVector& eye, const float baseVector[3], int vpW, int vpH, float nearP, float farP,
                                 float out[16], CabCameraChainDetail* detail = nullptr) {
    ALMatrix V;
    alCameraViewFromBlock(V, up, fwd, eye);
    ALMatrix44 P;
    alCameraProjectionGL(P, vpW, vpH, nearP, farP);
    ALMatrix44 VP;
    mulMatrix44_34(VP, P, V);                                       // ALMatrix44Imp::Mul44_34
    if (detail != nullptr) {
        detail->vp = VP;
        detail->eye = eye; detail->up = up; detail->forward = fwd;
        for (int k = 0; k < 3; ++k) detail->baseVector[k] = baseVector[k];
    }
    ALMatrix W;
    sceVu0UnitMatrix(W);
    W.m[0][3] = -baseVector[0]; W.m[1][3] = -baseVector[1]; W.m[2][3] = -baseVector[2];   // SetDrawBindTranslation(-BaseVector)
    ALMatrix44 MVP;
    mulMatrix44_34(MVP, VP, W);
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[c * 4 + r] = MVP.m[r][c];
}

inline void alCameraMvpFromVecs(const float cv0[3], const float cv1[3], float rx, float ry, float rz, const float baseVector[3], int vpW, int vpH,
                                float out[16], CabCameraChainDetail* detail = nullptr, float nearP = kAlCameraNear) {
    const ALVector eye{cv0[0], cv0[1], cv0[2]}, lookV{cv1[0], cv1[1], cv1[2]};
    ALVector up, fwd;
    winViewBasis(eye, lookV, rx, ry, rz, up, fwd);                  // WinSetViewXYZ 0x196724
    ALMatrix V;
    alCameraViewFromBlock(V, up, fwd, eye);
    ALMatrix44 P;
    alCameraProjectionGL(P, vpW, vpH, nearP, kAlCameraFar);
    ALMatrix44 VP;
    mulMatrix44_34(VP, P, V);                                       // ALMatrix44Imp::Mul44_34
    if (detail != nullptr) {
        detail->vp = VP;
        detail->eye = eye; detail->up = up; detail->forward = fwd;
        for (int k = 0; k < 3; ++k) detail->baseVector[k] = baseVector[k];
    }
    ALMatrix W;
    sceVu0UnitMatrix(W);
    W.m[0][3] = -baseVector[0]; W.m[1][3] = -baseVector[1]; W.m[2][3] = -baseVector[2];   // SetDrawBindTranslation(-BaseVector)
    ALMatrix44 MVP;
    mulMatrix44_34(MVP, VP, W);
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[c * 4 + r] = MVP.m[r][c];
}

// GameViewProc's own part: CameraVec0 / CameraVec1 from the run position, the look point, the sway and the eye offset, then alCameraMvpFromVecs.
inline void cabCameraChainMvp(const CabCameraChainIn& in, float out[16], CabCameraChainDetail* detail = nullptr, float nearP = kAlCameraNear) {
    const ALVector P0{in.p0[0], in.p0[1], in.p0[2]};
    const ALVector BV = P0;                                         // trRilSetBaseVector(&local_120)
    ALVector cv0, cv1;
    const ALVector look{in.look[0], in.look[1], in.look[2]};
    sceVu0SubVector(cv0, P0, BV);                                   // trRilVec2BaseVec(CameraVec0, &local_120)
    sceVu0SubVector(cv1, look, BV);                                 // trRilVec2BaseVec(CameraVec1, &local_110)
    ALVector e = P0;
    if (in.sway != nullptr) {                                       // local_120 += the sway oscillators (world axes)
        e.x = e.x + in.sway[0];
        e.y = e.y + in.sway[1];
        e.z = e.z + in.sway[2];
    }
    ALVector zb;
    sceVu0SubVector(zb, e, look);                                   // local_120 = local_120 - local_110
    ALMatrix B;
    zVectorToMatrix(zb, B);                                         // ZVectorToMatrix(&local_120, local_70)
    ALVector off;
    sceVu0ApplyMatrix(off, B, ALVector{in.eyeOffset[0], in.eyeOffset[1], in.eyeOffset[2]});
    sceVu0AddVector(cv0, cv0, off);
    sceVu0AddVector(cv1, cv1, off);
    const float c0[3] = {cv0.x, cv0.y, cv0.z}, c1[3] = {cv1.x, cv1.y, cv1.z}, bv[3] = {BV.x, BV.y, BV.z};
    alCameraMvpFromVecs(c0, c1, in.rx, in.ry, in.rz, bv, in.vpW, in.vpH, out, detail, nearP);
}

// ---- the two-point camera (exterior view ViewType 3, special views 4 / 5 / 6 / 8): view_chain_types.h --------------------------------------------------------------------------------------------
// GameViewUpdate 0x1ddaa4 / setRouteposToCamera 0x1de05c: BaseVector := A, CameraVec0 = ApplyMatrix(M1, ofsA) (base space), CameraVec1 = (B + ApplyMatrix(M2, ofsB)) - A, M = UnitMatrix then
// ZVectorToMatrix(point' - point); setCameraLib then adds its y offsets to both vectors. WinSetView(Win0, CameraVec0, CameraVec1, roll) -> the AL camera exactly like the cab's.
inline void twoPointCameraVecs(const TwoPointCameraIn& in, float cv0[3], float cv1[3]) {
    ALMatrix M1;
    sceVu0UnitMatrix(M1);
    zVectorToMatrix(ALVector{in.aDir[0], in.aDir[1], in.aDir[2]}, M1);
    ALVector e;
    sceVu0ApplyMatrix(e, M1, ALVector{in.ofsA[0], in.ofsA[1], in.ofsA[2]});
    ALMatrix M2;
    sceVu0UnitMatrix(M2);
    zVectorToMatrix(ALVector{in.bDir[0], in.bDir[1], in.bDir[2]}, M2);
    ALVector r;
    sceVu0ApplyMatrix(r, M2, ALVector{in.ofsB[0], in.ofsB[1], in.ofsB[2]});
    ALVector look;                                                  // B + R * ofsB
    look.x = in.b[0] + r.x;
    look.y = in.b[1] + r.y;
    look.z = in.b[2] + r.z;
    ALVector l;
    sceVu0SubVector(l, look, ALVector{in.a[0], in.a[1], in.a[2]});  // trRilVec2BaseVec
    cv0[0] = e.x; cv0[1] = e.y + in.yAdd0; cv0[2] = e.z;
    cv1[0] = l.x; cv1[1] = l.y + in.yAdd1; cv1[2] = l.z;
}

// The uMVPMatrix of a baked world draw of the two-point camera (BaseVector = A), with the near plane of the live ViewType.
inline void twoPointCameraMvp(const TwoPointCameraIn& in, int nativeViewType, int vpW, int vpH, float out[16], CabCameraChainDetail* detail = nullptr) {
    float cv0[3], cv1[3];
    twoPointCameraVecs(in, cv0, cv1);
    const float nearP = alCameraNearForViewType(nativeViewType);
    if (in.xyz) {                                                    // ViewType 8: the WinSetViewXYZ that follows the WinSetView replaces the camera block
        alCameraMvpFromVecs(cv0, cv1, in.rx, in.ry, in.rz, in.a, vpW, vpH, out, detail, nearP);
        return;
    }
    const ALVector eye{cv0[0], cv0[1], cv0[2]}, lookV{cv1[0], cv1[1], cv1[2]};
    ALVector up, fwd;
    winViewBasisTwoPoint(eye, lookV, in.roll, up, fwd);              // WinSetView 0x196644
    alCameraMvpFromBlock(up, fwd, eye, in.a, vpW, vpH, nearP, kAlCameraFar, out, detail);
}

}  // namespace gfx
}  // namespace dgf
