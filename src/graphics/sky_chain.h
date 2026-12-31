// src/graphics/sky_chain.h - the sky dome and the far-background rings (BgRend 0x1a53b4) from the DAL commands down to the GL matrices, in binary32, op for op.
//
// The chain (Ghidra `dgf` + Binary Ninja, read 2026-11-11; verified bit for bit against 40 frame-synchronous ring frames of the original, tests/sky_chain_test.cpp):
//
//   BgRend 0x1a53b4 submits three DALModelAdd commands per call: the sky hemisphere (model 0x500000, window HwinSKY), BG0 (0x500001, HwinBG0) and BG1 (0x500002, HwinBG1), all at
//   position (0, -15, 0) (the literal -15.0 = 0xc1700000 of local_70._4_4_ / local_134, relative to the BaseVector frame like every DAL node), with
//     dome  : quaternion = ALQuatImp::AssignEulerZXY(0, N, 0), N = (int)(roty * 10430.378 +- 0.5) (sign of the product picks the half, 0x1a53f0)
//     rings : quaternion = ALQuatImp::AssignEulerZXY(0, 0xc000, 0) (the float literal 6.88766e-41 is the int bits 0xc000)
//   DAL node (DALModelExecCommand 0x19be54, the same node path as the wire strips): world matrix M = ALMatrixImp::AssignQuat(quat) with the translation = the command position.
//   The sky windows carry NO camera of their own: the matrices recorded for the dome, BG0 and BG1 decode (V = P^-1 * uMVP * L^-1 * A^-1, float64) to the main window's view matrix
//   (the cab camera's rotation and eye, relative to the BaseVector: translation (0, -2.64, -1.3) at the Osaka 32 start for the cab eye offset), with the main projection (near 5, far 600).
//   ALModelDrawGLES::ConvIndexBlock 0x3924c0: every static vertex list of the mesh gets L = diag(s) | offset, s = ALMS bounds[3] * 0x38000100, offset = bounds[0..2] (ams_pos_law.h).
//   Both are drawn as DIRECT draws (alpha is the draw-bind colour, but the sky node is not merged: its ALScreen is not in DrawBind mode): uMVPMatrix = transpose(Mul44_34(Mul44_34(VP, M), L)),
//   VP = Mul44_34(P, V) of the cab camera chain (al_camera_chain.h), raw s16 positions (stride 13), the dome as two DrawElements (48 + 480 indices), each ring once.
#pragma once
#include <cstdint>
#include <cstring>

#include "al_camera_chain.h"
#include "wall_strip_chain.h"

namespace dgf {
namespace gfx {

// BgRend 0x1a53b4: the command position y (local_70._4_4_ = -15.0, 0xc1700000).
constexpr float kSkyNodeY = -15.0f;
// BgRend 0x1a53b4: the rings' euler component (the float literal 6.88766e-41 = the int bits 0xc000).
constexpr int32_t kSkyRingEuler = 0xc000;

// The DAL node matrix of the sky / ring commands: AssignQuat(AssignEulerZXY(0, N, 0)) with the translation (0, -15, 0).
inline void skyNodeMatrix(int32_t eulerY, ALMatrix& M) {
    ALQuat q;
    quatAssignEulerZXY(q, 0, eulerY, 0);
    alMatrixAssignQuat(M, q);
    M.m[0][3] = 0.0f;
    M.m[1][3] = kSkyNodeY;
    M.m[2][3] = 0.0f;
}

// The uMVPMatrix (GL upload order) of one sky / ring draw: VP of the cab camera chain, the node matrix of eulerY, the mesh law (posScale, posOff).
inline void skyMvp(const ALMatrix44& vp, int32_t eulerY, float posScale, const float posOff[3], float out[16]) {
    ALMatrix M, L;
    skyNodeMatrix(eulerY, M);
    wallStripModelL(posScale, posOff, L);
    wallStripMvp(vp, M, L, out);
}

}  // namespace gfx
}  // namespace dgf
