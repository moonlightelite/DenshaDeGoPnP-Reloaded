// src/graphics/oki_direct.h - the distance-faded oki objects (state alpha < 1) as the original draws them: unbaked, one direct draw per vertex list, from the placement down to
// uColor.a and uMVPMatrix, op for op in binary32.
//
// What the original does (Ghidra `dgf` and Binary Ninja, both read 2026-11-11; addresses are the original's):
//
//   trRilRendOki 0x206ff4 (per OKI_TAG record)
//     rel   = record position - BaseVector                                         (three float subtractions, local_e8)
//     view  = sceVu0ApplyMatrix(_MapHwinDef->viewPtr + 0x30, rel)                  (the window's view matrix, the x,y,z,1 form of sceVu0ApplyMatrix44 as in trRilRendWall2)
//     scale = distanceScaleClass & 0x1fff < 1001 ? 700.0 : 1000.0
//     f14   = _RendPow * scale ;  d2 = view.x * view.x + view.z * view.z           (NO y: the horizontal distance in the camera frame)
//     f15   = f14 * _OkiDistArg * f14 * _OkiDistArg                                (left to right)
//     the record is dropped when f15 < d2 (scale 700) / d2 > f15 (scale 1000: the same test);   a8 = ((f15 - d2) * 128.0) / (f14 * 10.0), clamped to 128
//     a8 <= 0 drops the record;   WinSetDBBaseColorF(128, 128, 128, a8)  ->  the model command's colour (_BaseColor * 0.0078125) = uColor (LightColor, a8 * 0.0078125)
//     M = sceVu0UnitMatrix, sceVu0RotMatrixY(rotY), q = ALQuatImp::Assign(M), DALModelAdd(pos = rel, quat = q)       (oki_bake.h okiNodeMatrix)
//   ALVertexListImpShaderIndexGLES::Draw 0x38df00: a list whose state alpha is exactly 1.0f (a8 == 128) is merged (DrawBind: oki_bake.h); every other list is a DIRECT draw:
//     uMVPMatrix = transpose(Mul44_34(Mul44_34(VP, A), L)),  VP = Mul44_34(P, V) (al_camera_chain.h),  A = [AssignQuat(q) | rel],  L = diag(s) | offset of the list's ALMS header
//     (ConvIndexBlock 0x3924c0 -> SetPosTransParam 0x2f6060), the attributes are the raw s16 records (GL_SHORT, stride 13).
//   The faded objects of a frame are therefore drawn AFTER every merged batch (the colour-only plane draws and the EC1A masked draw: orig frames of Tokaido 44 / Osaka 32 / Yamanote 01 list
//   them right behind the DrawBind draws and before the overhead wire strips), in the order of the render list.
//
// Verified against the original's GL traces: tests/oki_direct_test.cpp (tests/oki_direct_data.h, cut by tools/lane/dsd_okid_pair.py).
#pragma once
#include <cstdint>
#include <cstring>

#include "al_camera_chain.h"
#include "math.h"
#include "oki_bake.h"
#include "vmla.h"
#include "wall_strip_chain.h"

namespace dgf {
namespace gfx {

// _RendPow (SetRendPow 0x209d5c hardcodes 0.75) and _OkiDistArg (SetOkiDistArg 0.4), the two runtime floats of the fade law (the port's earlier gate used the same values).
constexpr float kOkiRendPow = 0.75f;
constexpr float kOkiDistArg = 0.4f;

struct OkiFade {
    bool draw = false;     // false: the record is dropped (beyond the distance gate, or fully faded: a8 <= 0)
    float alpha8 = 0.0f;   // 0 < a8 <= 128 (WinSetDBBaseColorF's alpha), valid when draw
    float alpha = 1.0f;    // a8 * 0.0078125 = uColor.a of the lists
    bool merged = true;    // state alpha == 1.0f: DrawBind's merged batch (oki_bake.h), otherwise a direct draw
};

// trRilRendOki's distance gate and fade for one record: `view` = the window's view matrix (wall_strip_chain.h wallStripViewMatrix), pos = the record position, bv = BaseVector.
inline OkiFade okiFade(const ALMatrix44& view, const float pos[3], const float bv[3], uint16_t distanceScaleClass) {
    OkiFade r;
    const ALVector rel{pos[0] - bv[0], pos[1] - bv[1], pos[2] - bv[2]};
    ALVector d;
    sceVu0ApplyMatrix44(d, view, rel);
    const bool small = (distanceScaleClass & 0x1fff) < 0x3e9;
    const float f14 = kOkiRendPow * (small ? 700.0f : 1000.0f);
    float d2;
    {   // x * x + z * z (z * z + x * x for the 1000 scale: the same sum), the VFP chained multiply-add
        volatile float p = d.x * d.x;
        d2 = dgf::vmlaf(d.z, d.z, p);
    }
    float f15;
    {
        volatile float t = f14 * kOkiDistArg;
        volatile float u = t * f14;
        f15 = u * kOkiDistArg;
    }
    if (f15 < d2) return r;
    float a8;
    {
        volatile float num = (f15 - d2) * 128.0f;
        volatile float den = f14 * 10.0f;
        a8 = num / den;
    }
    if (128.0f < a8) a8 = 128.0f;
    if (!(0.0f < a8)) return r;
    r.draw = true;
    r.alpha8 = a8;
    r.alpha = a8 * 0.0078125f;
    r.merged = (r.alpha == 1.0f);
    return r;
}

// The direct draw's uMVPMatrix of one object (GL upload order, out[c * 4 + r]) for the list transform (scale s, offset off) of its model; rotY = the authored angle.
inline void okiDirectMvp(const ALMatrix44& vp, const float pos[3], float rotY, const float bv[3], float posScale, const float posOff[3], float out[16]) {
    float rel[3];
    for (int i = 0; i < 3; ++i) rel[i] = pos[i] - bv[i];
    ALMatrix A, L;
    okiNodeMatrix(rotY, rel, A);
    wallStripModelL(posScale, posOff, L);
    wallStripMvp(vp, A, L, out);
}

}  // namespace gfx
}  // namespace dgf
