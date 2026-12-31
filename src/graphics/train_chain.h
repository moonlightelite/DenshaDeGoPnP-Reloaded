// src/graphics/train_chain.h - the matrices of one train car, from __disptrain's route points down to the GL uMVPMatrix, in binary32, op for op.
//
// The chain (Ghidra `dgf` + Binary Ninja, read 2026-11-11):
//
//   __disptrain 0x1b4ee8, per car i of the train (car list order of queueTrainModelTime 0x1b3a64):
//     B = trRilRoutePosToVector(route0, s_i + (dist0 - m_i)) , A = trRilRoutePosToVector(route0, s_i + m_i + dist0)       (the rear and the front bogie point)
//     B = trRilVec2BaseVec(B), A = trRilVec2BaseVec(A)                                                                 (0x205cb0: p - BaseVector, ALVectorImp::Sub)
//     v = sceVu0SubVector(B, A)      (= B - A: `sceVu0SubVector(&AStack_80, &local_b0, &local_a0)`)
//     R = ZVectorToMatrix(v)         (0x199804: column 2 = normalize(v), column 0 = normalize(v x (0,-1,0)), column 1 = column 2 x column 0)
//     R.t = ((A.x + B.x) * 0.5, (A.y + B.y) * 0.5, (A.z + B.z) * 0.5)       (local_64 / local_54 / local_44)
//     objMatrix(obj0, R)             (0x200f98: the 3x4 into the root object's +0x50, computedFlag |= 4; obj0 flags |= 0x800000)
//   trRilGetRouteCantAngle (route0, c_i + dist0) [degrees]: n = (int)(deg * 11.377778) (the model flag 0 negates), n < 0 -> n + 0x1000; objRotAbsI(obj[1 + 1], 0, 0, n)
//     (the second object of the car's pair, trainobj + 8: angles (0, 0, one2pi(n)), computedFlag |= 1)
//   __maptrain 0x1b2790 (once, when the car's model has been read): obj[1].parent = obj0 (renderObjPtr[0]), body.parent = obj[1], every other part object's parent = body; the cars
//     whose model flag (trainobj +0x48a) is 1 get objRotF(obj[1], 0, -3.14, 0) (angles (0, -3.14, 0), computedFlag |= 1)
//   objCalcCoord 0x200ff0 / __calccoord 0x200878 of every part object (computedFlag bit 0: local = Unit, __rotmatrix_XYZ 0x200828 (X, then Y, then Z, each only when non-zero), scale (1,1,1) skipped,
//     SetTranslation(+0x30 = 0); no bit: the stored local (Unit)); world = sceVu0MulMatrix(parent.world, local)
//   __rendobj 0x201478 (per part object): ALMatrixImp::Decompose(scale, rot, world) 0x288c74 (math.h matrixDecompose), position = world.t, q = ALQuatImp::Assign(rot) 0x29704c,
//     scale flag when !IsEquals(scale, One, 0.0001); DALObjectAdd -> DALObjectExecCommand 0x19a454: node.position = position, SetQuat(q) (SetScale only when flagged)
//   DAL node world matrix M = AssignQuat(q) with translation = position (the same node -> L -> MVP chain as the wire strips, wall_strip_chain.h); ConvIndexBlock 0x3924c0 gives every vertex
//   list L = diag(s) | offset (ALMS header); the car's parts are direct draws whatever their alpha (the state alpha test of ALVertexListImpShaderIndexGLES::Draw 0x38df00 sees DrawBind off for the car
//   screen: the Chuo 13 and Osaka 32 captures draw every train part with its own uMVPMatrix).
//
// one2pi 0x1b1ba4: n >= 0x1000: n &= 0xfff, else n < 0: n += 0x1000; f = (float)n * 0x3ac90fdb (2 pi / 4096); f >= 0x40490fdb (pi) -> f -= 0x40c90fdb (2 pi).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "al_camera_chain.h"
#include "math.h"
#include "wall_strip_chain.h"

namespace dgf {
namespace gfx {

inline float trainBitsToFloat(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }

// DGF_TKCHAIN_DUMP=<file> (audit tooling, default off): where the renderer writes the car chain's inputs / node / per-part matrices (bit patterns) of every drawn car.
inline std::FILE* trainChainDumpFile() {
    static std::FILE* f = [] {
        const char* e = std::getenv("DGF_TKCHAIN_DUMP");
        return (e != nullptr && *e != '\0') ? std::fopen(e, "w") : static_cast<std::FILE*>(nullptr);
    }();
    return f;
}

// one2pi 0x1b1ba4.
inline float trainOne2Pi(int32_t n) {
    if (n >= 0x1000) n &= 0xfff;
    else if (n < 0) n += 0x1000;
    float f = static_cast<float>(n) * trainBitsToFloat(0x3ac90fdbu);
    if (f >= trainBitsToFloat(0x40490fdbu)) f -= trainBitsToFloat(0x40c90fdbu);
    return f;
}

// The roll integer __disptrain hands objRotAbsI: (int)(cant degrees * 11.377778), negated for a car whose model flag is 0, + 0x1000 when negative (0x1b50e0..0x1b514e).
inline int32_t trainRollInt(float cantDegrees, bool modelFlag) {
    int32_t n = static_cast<int32_t>(cantDegrees * trainBitsToFloat(0x41360b61u));   // 11.377778: `vldr s18, [pc, #0x220]` at 0x1b50dc (literal 0x1b5300), vmul 0x1b50f4, vcvt.s32.f32 0x1b5102
    if (!modelFlag) n = -n;
    if (n < 0) n += 0x1000;
    return n;
}

// __rotmatrix_XYZ 0x200828 (train_objcalc.h rotMatrixXYZ, repeated here so that this header needs none of that file's seams).
inline void trainRotMatrixXYZ(ALMatrix& m, const ALVector& v) {
    if (v.x != 0.0f) sceVu0RotMatrixX(v.x, m, m);
    if (v.y != 0.0f) sceVu0RotMatrixY(v.y, m, m);
    if (v.z != 0.0f) sceVu0RotMatrixZ(v.z, m, m);
}

struct TrainCarNode {
    ALMatrix world;        // the part objects' world matrix (+0x80, 3x4) as objCalcCoord leaves it
    ALMatrix M;            // the DAL node matrix (AssignQuat(q) | position, the columns times the scale when `scaled`)
    ALMatrix body;         // the body object's world matrix (+0x80): the parent of every part object, the light-slot objects included (__maptrain 0x1b2790 `*(iVar18 + 0xe0) = body`)
    ALVector scale{1.0f, 1.0f, 1.0f};
    bool scaled = false;   // the Decompose scale differs from (1, 1, 1) by more than 0.0001: the node carries a scale (a body part never does; the light-slot objects do, trainLampNode)
};

// frontRel / rearRel: the base-relative route points A (s + m + dist0) and B (s + dist0 - m) of the car, rollInt the objRotAbsI integer, flipped the car's model flag.
inline void trainCarNode(const float frontRel[3], const float rearRel[3], int32_t rollInt, bool flipped, TrainCarNode& out) {
    const ALVector A{frontRel[0], frontRel[1], frontRel[2]}, B{rearRel[0], rearRel[1], rearRel[2]};
    ALVector v;
    sceVu0SubVector(v, B, A);
    ALMatrix root;
    zVectorToMatrix(v, root);
    root.m[0][3] = (A.x + B.x) * 0.5f;
    root.m[1][3] = (A.y + B.y) * 0.5f;
    root.m[2][3] = (A.z + B.z) * 0.5f;
    // the second object (renderObjPtr[1]): Unit, or Unit * rotXYZ(0, -3.14, 0) for a flagged car
    ALMatrix l1;
    sceVu0UnitMatrix(l1);
    if (flipped) trainRotMatrixXYZ(l1, ALVector{0.0f, -3.14f, 0.0f});
    ALMatrix w1;
    sceVu0MulMatrix(w1, root, l1);
    // the body object: objRotAbsI(0, 0, roll)
    ALMatrix lb;
    sceVu0UnitMatrix(lb);
    trainRotMatrixXYZ(lb, ALVector{0.0f, 0.0f, trainOne2Pi(rollInt)});
    ALMatrix wb;
    sceVu0MulMatrix(wb, w1, lb);
    out.body = wb;
    // a part object (parent = the body object, local Unit, no flag)
    ALMatrix lp;
    sceVu0UnitMatrix(lp);
    sceVu0MulMatrix(out.world, wb, lp);
    // __rendobj: Decompose, Assign, the node
    ALMatrix rot;
    matrixDecompose(out.scale, rot, out.world);
    out.scaled = !vectorIsEquals(out.scale, vectorOne(), 0.0001f);
    ALQuat q;
    quatAssign(q, rot);
    alMatrixAssignQuat(out.M, q);
    out.M.m[0][3] = out.world.m[0][3];
    out.M.m[1][3] = out.world.m[1][3];
    out.M.m[2][3] = out.world.m[2][3];
}

// The node of a LIGHT-SLOT object (ff0 / ff1 / fb0 / fb1: the glow groups of the end cars; brightLights[] / dimLight1 / dimLight2 of the _trainobj, __maptrain 0x1b2790).
//   __settrainattr 0x1b259c: objAttrSet(lamp, 0x8000000); objTransAbs(lamp, rec[+0x30], rec[+0x38], rec[+0x3c]) (0x200f48: +0x30..+0x38 = the three floats, computedFlag |= 2), rec = carTypeDef + slot * 0x10
//   _lightscale 0x1b4868: objScaleAbs(lamp, s, s, s) (0x200ef8: +0x20..+0x28, computedFlag |= 1), s = 4.0 / 2.0 -> 1.0 of the car root's +0xb8 (train_model.h trainLightGlowScale)
//   objCalcCoord 0x200ff0 (parent = the body object, __maptrain `*(iVar18 + 0xe0) = body`): computedFlag bit 0 -> local = Unit (the rotation callback adds nothing: angles 0), ttScaleMatrix(local, scale)
//   when one of the three scale words is not 1.0, SetTranslation(local, +0x30); world = sceVu0MulMatrix(parent.world, local)
//   __rendobj 0x201478: ALMatrixImp::Decompose(scale, rot, world), position = world.t, ALQuatImp::Assign(rot); DALObjectExecCommand 0x19a454: ALNodeImp::SetScale(scale) when the command's scale flag is set
//   (!IsEquals(scale, One, 0.0001)), position, SetQuat; the node matrix is AssignQuat(q) with the columns times the scale (AL3DQuatPosture::CalcLocalMatrix 0x2cca38 / ALMatrixImp::ScalingMV 0x287974,
//   the same node as the rain objects, rain_chain.h) | position.
// bodyWorld: TrainCarNode::body of the car; trans: the three floats objTransAbs gets, in the part objects' own axes (lateral, up, along); s: the _lightscale value.
inline void trainLampNode(const ALMatrix& bodyWorld, const float trans[3], float s, TrainCarNode& out) {
    ALMatrix local;
    sceVu0UnitMatrix(local);
    if (s != 1.0f) ttScaleMatrix(local, ALVector{s, s, s});   // objCalcCoord: `scale != 1.0` per word (the three words are equal)
    local.m[0][3] = trans[0];
    local.m[1][3] = trans[1];
    local.m[2][3] = trans[2];
    out.body = bodyWorld;
    sceVu0MulMatrix(out.world, bodyWorld, local);
    ALMatrix rot;
    matrixDecompose(out.scale, rot, out.world);
    out.scaled = !vectorIsEquals(out.scale, vectorOne(), 0.0001f);
    ALQuat q;
    quatAssign(q, rot);
    alMatrixAssignQuat(out.M, q);
    if (out.scaled) {
        for (int r = 0; r < 3; ++r) {
            out.M.m[r][0] *= out.scale.x;
            out.M.m[r][1] *= out.scale.y;
            out.M.m[r][2] *= out.scale.z;
        }
    }
    out.M.m[0][3] = out.world.m[0][3];
    out.M.m[1][3] = out.world.m[1][3];
    out.M.m[2][3] = out.world.m[2][3];
}

}  // namespace gfx
}  // namespace dgf
