// src/graphics/rain_chain.h - the rain and fog particle objects of DispFallRain (0x1cb395) as the original draws them: from the object's translation / rotation down to the
// GL uMVPMatrix of its single draw, in binary32.
//
// What the original does (Ghidra `dgf` and Binary Ninja, both read 2026-11-11; the addresses are the original's):
//
//   InitFallRain 0x1cb1c1: ten objects of the window group HwgpRain (WgpEntry(-1, 1, 0x14)): four rain slots (objLinkPdb index 1, attr 0x28000000) and six fog slots (objLinkPdb index 0,
//     attr 0x2a000000), each objRGBA(0x80, 0x80, 0x80, 2) and each queued as a DAL object `DALObjectAdd(cmd)` with cmd[0] = 0x530000 and cmd[+0x4c / 4] = the model's +0x334 word. The asset id
//     0x530000 of ALAssemble::AssembleTry is Effect.aar's ALMS 0x44530000 (rain3D050_0.ams: 600 vertices, 200 triangles, the s16 positions and uvs of the original's draws bit for bit) with the ALTX
//     0x40530000 (a 128 x 128 ETC1 image, uploaded as the ctex of the trace) as its texture.
//   __rendobj 0x201478, per object each frame: objCalcCoord 0x200ff0 (no parent), then ALMatrixImp::Decompose 0x288c74 of the world matrix, ALQuatImp::Assign 0x29704c, the DAL command with the
//     position = the world translation, the quaternion, the scale (flagged when the Decompose scale is not 1 +- 1e-4) and the colour (objRGBA / 128: alpha = the object's alpha / 128; attr bit 27
//     0x08000000 sets the command's blend word to 1 = additive and its alpha-test word to -1.0). DALObjectExecCommand 0x19a454 puts position / quaternion / scale on the DAL node.
//   objCalcCoord 0x200ff0 local matrix: attr bit 25 (0x02000000, the fog slots): m = camera+0x30 (the window's view matrix, sceVu0CameraMatrix of the camera block), rotMatrixXYZ(m, rot),
//     t = sceVu0TransposeMatrix(m), local = t with its Y COLUMN negated, every column normalized, SetTranslation(trans); no bit 25, no bit 23 (the rain slots): local = Unit, rotMatrixXYZ(rot),
//     SetTranslation(trans).
//   The camera block of the cab (GameViewProc) holds up = (0, -1, 0)-pointing "-M.column1" (camera.h), so a billboard's local matrix is [right, +up, forward]: a reflection, whose Decompose scale is
//     (-1, -1, -1) (ALMatrixImp::GetScaling negates the three scales of a left-handed matrix; math.h getScaling), flagged, and the DAL node matrix = AssignQuat(q) with its columns scaled = the reflection
//     itself. (Osaka 32 ring frame 1852: the six fog draws' node matrices recovered from the trace, tests/rain_chain_test.cpp.)
//   ALVertexListImpShaderIndexGLES::Draw 0x38df00: the DAL objects are direct draws (a state alpha < 1.0f never goes through DrawBind): uMVPMatrix = transpose(Mul44_34(Mul44_34(VP, M), L)),
//     L = the ALMS header's position law of the list (ConvIndexBlock 0x3924c0), the attributes the raw s16 records. Nodes are BaseVector-relative like the cars' (the camera block's eye is).
#pragma once
#include <cstdint>
#include <cstring>

#include "al_camera_chain.h"
#include "math.h"
#include "train_chain.h"
#include "wall_strip_chain.h"

namespace dgf {
namespace gfx {

// The asset id InitFallRain 0x1cb1c1 hands DALObjectAdd for every rain and fog object (`sp_1[2] = 0x530000`, Binary Ninja; `local_98[0] = 0x530000`, Ghidra).
constexpr uint32_t kRainAssetId = 0x530000u;

struct RainObjectIn {
    float trans[3] = {0.0f, 0.0f, 0.0f};   // objTransAbs (+0x30)
    float rot[3] = {0.0f, 0.0f, 0.0f};     // objRotAbsF (+0x10)
    bool billboard = false;                // attr bit 25 (0x02000000): the fog slots' view-matrix path of objCalcCoord
};

struct RainNode {
    ALMatrix world;               // objCalcCoord's world matrix (+0x80)
    ALMatrix M;                   // the DAL node: AssignQuat(q) with the scale applied to its columns when flagged, translation = the world translation
    ALVector scale{1.0f, 1.0f, 1.0f};
    bool scaled = false;
};

// view = the window's view matrix (camera+0x30; wallStripViewMatrix of the frame's camera block).
inline void rainObjectNode(const ALMatrix44& view, const RainObjectIn& in, RainNode& out) {
    ALMatrix local;
    sceVu0UnitMatrix(local);
    const ALVector rot{in.rot[0], in.rot[1], in.rot[2]};
    if (in.billboard) {
        ALMatrix m;
        sceVu0UnitMatrix(m);
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) m.m[r][c] = view.m[r][c];
        trainRotMatrixXYZ(m, rot);
        ALMatrix t;
        sceVu0TransposeMatrix(t, m);
        for (int r = 0; r < 3; ++r) {
            local.m[r][0] = t.m[r][0];
            local.m[r][1] = -t.m[r][1];
            local.m[r][2] = t.m[r][2];
        }
        for (int c = 0; c < 3; ++c) {
            const ALVector col{local.m[0][c], local.m[1][c], local.m[2][c]};
            ALVector n;
            sceVu0Normalize(n, col);
            local.m[0][c] = n.x;
            local.m[1][c] = n.y;
            local.m[2][c] = n.z;
        }
    } else {
        trainRotMatrixXYZ(local, rot);
    }
    local.m[0][3] = in.trans[0];
    local.m[1][3] = in.trans[1];
    local.m[2][3] = in.trans[2];
    out.world = local;
    // __rendobj: Decompose, Assign, the DAL command's node
    ALMatrix rotM;
    matrixDecompose(out.scale, rotM, out.world);
    out.scaled = !vectorIsEquals(out.scale, vectorOne(), 0.0001f);
    ALQuat q;
    quatAssign(q, rotM);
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

// The uMVPMatrix (GL upload order) of one object: VP = the cab camera chain's Mul44_34(P, V), L = the list's position law (wallStripModelL).
inline void rainObjectMvp(const ALMatrix44& vp, const RainNode& node, const ALMatrix& L, float out[16]) { wallStripMvp(vp, node.M, L, out); }

}  // namespace gfx
}  // namespace dgf
