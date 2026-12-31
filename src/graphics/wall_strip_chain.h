// src/graphics/wall_strip_chain.h - the overhead-wire strips (trRilRendWall2 0x206b0c) from the rail records down to the GL matrices and vertices, in binary32, op for op.
//
// The chain (Ghidra `dgf` + Binary Ninja, read 2026-11-11; verified bit for bit against the original's GL traces, tests/wall_strip_chain_test.cpp):
//
//   trRilRendWall2: for every record pair (CUR = record k, NEXT = record k + 1) of a sight run
//     p = CUR - BaseVector ; z = (ALMatrix44 view = camera block +0x30 of the main window, sceVu0CameraMatrix(eye, forward, up)) applied to p   (sceVu0ApplyMatrix44, the x,y,z,1 form)
//     z < -80 drops the strip; alpha = 128 while z < _WallDispLimit * 0.5, then (limit - z) * 1.8285714 clamped to 128, 0 or z >= limit drops it (render/wire_alpha.h stripAlpha8),
//       colour a = alpha * 0.0078125 (exact)
//     even wall id: Zdir = CUR - NEXT, origin = NEXT ; odd: Zdir = NEXT - CUR, origin = CUR
//     B = ZVectorToMatrix(Zdir) ; q = ALQuatImp::Assign(B) ; position = origin - BaseVector + ApplyMatrix(B, (0, 0, 5))
//     DALModelAdd(model, position, q, colour = _BaseColor * 1/128 with a = alpha / 128)
//   DALModelDraw -> ALNodeImp (position, quat, scale 1): the node's world matrix M = AssignQuat(q) with translation = position (alMatrixAssignQuat, al_camera_chain.h)
//   ALModelDrawGLES::ConvIndexBlock 0x3924c0: every static vertex list of the mesh (positions are raw int16) gets L = diag(s) | offset with
//     s = mesh.scale * 3.051851e-05 (the float literal 0x38000100 at 0x3925cc, = 1 / 32767; vmul at 0x392682), offset = mesh.bounds[0..2] (the ALMS header's four floats)
//   alpha < 1  (a direct draw): ALVertexListImpShaderIndexGLES::Draw 0x38df00, the first 0x37 record: uMVPMatrix = transpose(Mul44_34(Mul44_34(VP, M), L))   (VP = Mul44_34(P, V))
//   alpha == 1 (merged into the plane's batched draw): ALVertexListImpShaderIndexGLES::DrawBind 0x38d7f0 bakes the vertices on the CPU with
//     C = Mul34_34(Mul34_34(Binv, M), L) (Binv = [I | +BaseVector], screen+0x1b8) and x = C.t ; x = vmla(C.col0, k) ; x = vmla(C.col1, l) ; x = vmla(C.col2, m) for the raw (k, l, m),
//     drawn with the world uMVPMatrix = Mul44_34(VP, [I | -BaseVector]).
//
// Every product and sum is the chained VFP/NEON multiply-add of src/graphics/vmla.h. Measured on 40 frame-synchronous ring frames of the original (Tokaido 44 x 2, Yamanote 01,
// Chuo 13 x 2; tools/lane/dsd_wire_lab.cpp): direct strips' uMVPMatrix 16 / 16 entries and uColor.a bit-identical whenever the frame's BaseVector bits are right (the world matrix
// pins the BaseVector only to a few ulps of its y component; the strips pin it exactly), the merged strips' baked vertices bit-identical.
#pragma once
#include <cstdint>
#include <cstring>

#include "al_camera_chain.h"
#include "camera.h"
#include "math.h"

namespace dgf {
namespace gfx {

// ConvIndexBlock 0x3925cc: the float literal that scales the mesh's scale field (3.051851e-05, the binary32 nearest 1 / 32767).
constexpr uint32_t kWallRawScaleBits = 0x38000100u;

inline float wallStripBitsToFloat(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }

// The model matrix of the DAL model command: M = AssignQuat(quat) with the translation = the command position.
inline void wallStripNode(const float cur[3], const float nxt[3], bool odd, const float bv[3], ALMatrix& M) {
    const ALVector c{cur[0], cur[1], cur[2]}, n{nxt[0], nxt[1], nxt[2]};
    ALVector zdir, org;
    if (!odd) { sceVu0SubVector(zdir, c, n); org = n; }
    else      { sceVu0SubVector(zdir, n, c); org = c; }
    ALMatrix B;
    zVectorToMatrix(zdir, B);                                          // ZVectorToMatrix_start / _wait 0x1999b0 / 0x199a64
    const ALVector orgRel{org.x - bv[0], org.y - bv[1], org.z - bv[2]};
    const ALVector r5{0.0f, 0.0f, 5.0f};                               // local_e0.z = 5.0 (movt r2,#0x40a0 at 0x206cbc of trRilRendWall2: the model centre 5 m along Z)
    ALVector rr;
    sceVu0ApplyMatrix(rr, B, r5);
    const ALVector pos{rr.x + orgRel.x, rr.y + orgRel.y, rr.z + orgRel.z};
    ALQuat q;
    quatAssign(q, B);                                                  // ALQuatImp::Assign 0x29704c
    alMatrixAssignQuat(M, q);                                          // ALMatrixImp::AssignQuat 0x286928
    M.m[0][3] = pos.x; M.m[1][3] = pos.y; M.m[2][3] = pos.z;
}

// The main window's view matrix (camera block +0x30): winMaterializeView(eye, forward, up) with the camera block of the frame's WinSetViewXYZ.
inline void wallStripViewMatrix(const CabCameraChainDetail& cam, ALMatrix44& view) {
    sceVu0CameraMatrix(view, cam.eye, cam.forward, cam.up);            // the raw-ordered call of winMaterializeView
}

// z of the CUR record in view space: sceVu0ApplyMatrix(&p, viewPtr + 0x30, &p) with p = CUR - BaseVector.
inline float wallStripViewZ(const ALMatrix44& view, const float cur[3], const float bv[3]) {
    const ALVector d{cur[0] - bv[0], cur[1] - bv[1], cur[2] - bv[2]};
    ALVector z;
    sceVu0ApplyMatrix44(z, view, d);
    return z.z;
}

// L of the mesh (the vertex list's 3x4 matrix, this+0x64): bounds = the ALMS header's four floats (offset x, y, z, scale).
inline void wallStripModelL(const float bounds[4], ALMatrix& L) {
    sceVu0UnitMatrix(L);
    const float s = bounds[3] * wallStripBitsToFloat(kWallRawScaleBits);
    L.m[0][0] = s; L.m[1][1] = s; L.m[2][2] = s;
    L.m[0][3] = bounds[0]; L.m[1][3] = bounds[1]; L.m[2][3] = bounds[2];
}

// The same from the mesh's position law as the loader hands it out (ams_pos_law.h: scale = boundsF[3] * 0x38000100 in one binary32 multiplication, offset = boundsF[0..2]).
inline void wallStripModelL(float posScale, const float posOff[3], ALMatrix& L) {
    sceVu0UnitMatrix(L);
    L.m[0][0] = posScale; L.m[1][1] = posScale; L.m[2][2] = posScale;
    L.m[0][3] = posOff[0]; L.m[1][3] = posOff[1]; L.m[2][3] = posOff[2];
}

// The direct draw's uMVPMatrix in GL upload order (column-major: element (row r, col c) = out[c * 4 + r]).
inline void wallStripMvp(const ALMatrix44& vp, const ALMatrix& M, const ALMatrix& L, float out[16]) {
    ALMatrix44 A, F;
    mulMatrix44_34(A, vp, M);
    mulMatrix44_34(F, A, L);
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[c * 4 + r] = F.m[r][c];
}

// DrawBind's vertex bake: C = (Binv * M) * L with Binv = [I | +BaseVector].
inline void wallStripBakeMatrix(const float bv[3], const ALMatrix& M, const ALMatrix& L, ALMatrix& C) {
    ALMatrix Binv;
    sceVu0UnitMatrix(Binv);
    Binv.m[0][3] = bv[0]; Binv.m[1][3] = bv[1]; Binv.m[2][3] = bv[2];
    ALMatrix44 t1, t2;
    mulMatrix34_34(t1, Binv, M);
    ALMatrix a;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) a.m[i][j] = t1.m[i][j];
    mulMatrix34_34(t2, a, L);
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) C.m[i][j] = t2.m[i][j];
}

// One baked absolute vertex of the raw int16 position (k, l, m).
inline void wallStripBakeVertex(const ALMatrix& C, const float raw[3], float out[3]) {
    for (int r = 0; r < 3; ++r) {
        float a = C.m[r][3];
        a = dgf::vmlaf(C.m[r][0], raw[0], a);
        a = dgf::vmlaf(C.m[r][1], raw[1], a);
        a = dgf::vmlaf(C.m[r][2], raw[2], a);
        out[r] = a;
    }
}

}  // namespace gfx
}  // namespace dgf
