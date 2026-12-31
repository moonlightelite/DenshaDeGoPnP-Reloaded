// src/graphics/oki_bake.h - the world bake of an oki object's .ams vertices, op for op in binary32.
//
// What the original does (Ghidra `dgf` and Binary Ninja, both read 2026-11-11; addresses are the original's):
//
//   trRilRendOki 0x206ff4            rel = record position - BaseVector (three float subtractions, local_e8); M = sceVu0UnitMatrix, sceVu0RotMatrixY(M, M, rotY) (0x199514:
//                                    rad -> 65536-step units, table sine / cosine); q = ALQuatImp::Assign(M) (0x29704c); DALModelAdd(pos = rel, quat = q)
//   DALModelExecCommand 0x19be54     node.position = rel, node.quat = q (ALNodeImp::SetQuat); node scale 1.0
//   node world matrix                A = [AssignQuat(q) | rel]   (ALMatrixImp::AssignQuat 0x286928, al_camera_chain.h alMatrixAssignQuat)
//   ALModelDrawGLES::ConvIndexBlock 0x3924c0
//                                    list->SetPosTransParam(mesh[+0x28] * 1/32767, mesh[+0x1c .. +0x24]) (0x2f6060): the list's 3x4 matrix L (this+0x64) = diag(s, s, s) with
//                                    the translation column (off x, y, z) (ALMatrixImp::SetScaling 0x287b08, SetTranslation 0x287f7c); the vertices stay the raw s16 k, l, m
//   ALVertexListImpShaderIndexGLES::DrawBind 0x38d7f0 (the merged world geometry of the frame, `this[0x1a] != 0` branch):
//        R = Binv * A       Binv = GetDrawBindInvMatrix (0x3889ec) = [I | BaseVector]; R(i, j) = ((b(i,0) A(0,j) + b(i,1) A(1,j)) + b(i,2) A(2,j)) + b(i,3) W(j), W = (0, 0, 0, 1)
//                          (NEON vmul, then vmla per source row: each product rounded, then the sum)
//        C = R * L          C(i, j) = ((L(0,j) R(i,0) + L(1,j) R(i,1)) + L(2,j) R(i,2)) + W(j) R(i,3)
//        world(i) = ((C(i,3) + C(i,0) * k) + C(i,1) * l) + C(i,2) * m        (vld4.32 columns of C, vmla by the converted integers: 0x38dc3e .. 0x38dcb4)
//   The merged vertices are absolute (|x|, |z| up to 2e4); the draw's uMVP carries the -BaseVector translation (al_camera_chain.h).
//
// Every `vmla.f32` is the chained multiply-accumulate of src/graphics/vmla.h (round(round(a * b) + c)).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "al_camera_chain.h"
#include "math.h"
#include "vmla.h"

namespace dgf {
namespace gfx {

// The float literal ConvIndexBlock multiplies mesh[+0x28] with (0x3925cc): 1 / 32767 as binary32 (assets/ams_oki.h kAmsPosScaleLitBits).
constexpr uint32_t kOkiPosScaleLitBits = 0x38000100u;

// The baked world transform of one object: C of DrawBind, 3 rows of 4 floats (columns 0..2 multiply the integers, column 3 is the translation).
struct OkiBake {
    float c[3][4] = {};
};

// The node world matrix A of an oki object: rotation = AssignQuat(Assign(RotMatrixY(rotY))), translation = rel (= position - BaseVector).
inline void okiNodeMatrix(float rotY, const float rel[3], ALMatrix& A) {
    ALMatrix M;
    sceVu0UnitMatrix(M);
    sceVu0RotMatrixY(rotY, M, M);
    ALQuat q;
    quatAssign(q, M);
    alMatrixAssignQuat(A, q);
    for (int i = 0; i < 3; ++i) A.m[i][3] = rel[i];
}

// The node world matrix A of a model instance queued by trRilRendRail (0x205de4) / trRilRendRailSub (0x2063dc): DALModelAdd {pos = rel, quat, scale, flag +0x50}; DALModelExecCommand 0x19be54
// puts rel into the node (ALVectorImp::Assign), SetQuat(q) and SetScale(scale) only when the command's flag +0x50 is set; AL3DQuatPosture::CalcLocalMatrix 0x2cca38 then forms
// AssignQuat(q) (0x286928), ALMatrixImp::ScalingMV 0x287974 when the scale flag is set (every column j of the rotation block multiplied by scale_j: vmul / vmla against the unit
// column vectors, i.e. one product per entry) and SetTranslation(rel). The parent is the identity (bit-identical).
inline void railNodeMatrix(const ALQuat& q, bool scaled, const float scale[3], const float rel[3], ALMatrix& A) {
    alMatrixAssignQuat(A, q);
    if (scaled) {
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) A.m[i][j] = scale[j] * A.m[i][j];
    }
    for (int i = 0; i < 3; ++i) A.m[i][3] = rel[i];
}

// DrawBind's C = (Binv * A) * L for the list transform (scale s, offset off). bv = BaseVector (Binv = [I | bv], exact).
inline void okiBakeMatrix(const ALMatrix& A, const float bv[3], float s, const float off[3], OkiBake& out) {
    // R = Binv * A (Binv rows: (1,0,0,bv.x), (0,1,0,bv.y), (0,0,1,bv.z)); W = (0, 0, 0, 1)
    float R[3][4];
    for (int i = 0; i < 3; ++i) {
        const float b[4] = {i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f, bv[i]};
        for (int j = 0; j < 4; ++j) {
            float acc;
            { volatile float p = A.m[0][j] * b[0]; acc = p; }
            acc = dgf::vmlaf(A.m[1][j], b[1], acc);
            acc = dgf::vmlaf(A.m[2][j], b[2], acc);
            acc = dgf::vmlaf(j == 3 ? 1.0f : 0.0f, b[3], acc);
            R[i][j] = acc;
        }
    }
    // L rows: (s, 0, 0, off.x), (0, s, 0, off.y), (0, 0, s, off.z)
    const float L[3][4] = {{s, 0.0f, 0.0f, off[0]}, {0.0f, s, 0.0f, off[1]}, {0.0f, 0.0f, s, off[2]}};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 4; ++j) {
            float acc;
            { volatile float p = L[0][j] * R[i][0]; acc = p; }
            acc = dgf::vmlaf(L[1][j], R[i][1], acc);
            acc = dgf::vmlaf(L[2][j], R[i][2], acc);
            acc = dgf::vmlaf(j == 3 ? 1.0f : 0.0f, R[i][3], acc);
            out.c[i][j] = acc;
        }
    }
}

// DrawBind's per-vertex bake: T + C0 * k, then + C1 * l, then + C2 * m (k, l, m = the s16 integers as floats).
inline void okiBakeVertex(const OkiBake& C, const int16_t raw[3], float out[3]) {
    const float k = static_cast<float>(raw[0]), l = static_cast<float>(raw[1]), m = static_cast<float>(raw[2]);
    for (int i = 0; i < 3; ++i) {
        float acc = C.c[i][3];
        acc = dgf::vmlaf(C.c[i][0], k, acc);
        acc = dgf::vmlaf(C.c[i][1], l, acc);
        acc = dgf::vmlaf(C.c[i][2], m, acc);
        out[i] = acc;
    }
}

// The object's world transform for the position law of an .ams model: scale = boundsF[3] * 1/32767 (the caller's posScale), off = boundsF[0..2].
inline void okiBakeObject(const float pos[3], float rotY, const float bv[3], float posScale, const float posOff[3], OkiBake& out) {
    float rel[3];
    for (int i = 0; i < 3; ++i) rel[i] = pos[i] - bv[i];
    ALMatrix A;
    okiNodeMatrix(rotY, rel, A);
    okiBakeMatrix(A, bv, posScale, posOff, out);
}

}  // namespace gfx
}  // namespace dgf
