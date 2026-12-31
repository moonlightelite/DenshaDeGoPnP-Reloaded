// src/graphics/model_cull.h - the original's per-model frustum cull: ALModelDrawGLES::Draw 0x392240 -> ALCameraImp::CheckVisibilityState 0x329478.
//
// What the original does (Ghidra `dgf` pseudo-C + ARM listing, Binary Ninja read side by side, 2026-11-12):
//
//   ALModelDrawGLES::Draw(screen) runs for every model node that reaches the draw pass (the rails, the oki objects, the wall strips, the trains). Before it queues the mesh's blocks
//   (ALModelDraw::Draw_ 0x32c178, which tests nothing per block: ALModelDraw::DrawSub 0x32dba4 with its per-strip-group CheckVisibility is NOT reachable, its only callers are itself
//   and the exported symbol), it tests the MESH's bounding sphere once:
//
//     centre = node matrix translation (the world matrix of the node's posture, BaseVector space) + mesh[+0x1c .. +0x24]  (plain vector add, the offset is NOT rotated / scaled)
//     radius = mesh[+0x28]                    (times max(|scale.x|, |scale.y|, |scale.z|) when the posture carries a scale, byte +0x30 bit 2: not ported, see modelCullApplies)
//     state  = ALCameraImp::CheckVisibilityState(screen->camera, centre, radius)
//     state == 2 (entirely outside one of the six planes): the node draws nothing.
//
//   mesh[+0x1c .. +0x28] are the ALMS header floats at +0x0c (ALMeshLoaderAms::LoadAms 0x333b08): offset x, y, z and the extent b3 that also is the position law of the s16 vertices
//   (SetPosTransParam(b3 * 0x38000100, offset): src/assets/ams_pos_law.h). The test is skipped when the extent is zero, when the draw's flag word (ALDraw +0x10, bit 6; the constructor sets
//   0x207e) has the bit clear, or when the node's posture and its parent's both have posture byte +0x31 bit 2 set.
//
//   The camera: ALCameraImp::Use 0x328e74 stores the camera's LookAt matrix at +0xfc .. +0x128 (rows x / y / z, 12 floats: the view matrix in BaseVector space, al_camera_chain.h
//   alCameraViewFromBlock), CalcProjection 0x328790 the near / far at +0x22c / +0x230 (SetProj) and the four side planes at +0x1ec / +0x1fc / +0x20c / +0x21c from tanf(fov / 2),
//   the viewport aspect and the screen scale fields (1.0 / 1.0 / 0 / 0 at the shipped window).
//
// This header is the byte-exact CheckVisibilityState (the instruction sequence of 0x329478: vmul / chained vmla / vadd in the listed order) and the plane constants.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "al_camera_chain.h"
#include "vmla.h"

namespace dgf {
namespace gfx {

// ALCameraImp's frustum fields as CheckVisibilityState reads them.
struct ModelCullCamera {
    ALMatrix V;                    // +0xfc .. +0x128: LookAt rows x (m[0][*]), y (m[1][*]), z (m[2][*]); translation in column 3
    float nearP = 5.0f;            // +0x22c
    float farP = 600.0f;           // +0x230
    float aX = 0, aZ = 0;          // +0x20c / +0x214: the left side plane (x, z of the normal)
    float bX = 0, bZ = 0;          // +0x21c / +0x224: the right side plane
    float cY = 0, cZ = 0;          // +0x1f0 / +0x1f4: the lower side plane (y, z)
    float dY = 0, dZ = 0;          // +0x200 / +0x204: the upper side plane
    bool valid = false;
};

// CalcProjection 0x328790 (perspective branch), the plane block at its end:
//   f13 = 1 / tanf(fov / 2);  f16 = 1 / s[0x38] (+ |2 * s[0x40]| * f16);  f9 = (vpW / vpH * aspect[0x23c]) / s[0x2c] (+ |2 * s[0x3c]| * f9)
//   f10 = 1 / sqrt(f13^2 + f9^2);  f12 = 1 / sqrt(f13^2 + f16^2)
//   ALPlane::Assign(+0x20c, f10 * f13, 0, -(f9 * f10), 0)      ALPlane::Assign(+0x21c, -f13 * f10, 0, -(f9 * f10), 0)
//   ALPlane::Assign(+0x1ec, 0, -f13 * f12, -(f16 * f12), 0)    ALPlane::Assign(+0x1fc, 0, f12 * f13, -(f16 * f12), 0)
// The screen scale fields of the shipped window are s[0x2c] = s[0x38] = 1.0, s[0x3c] = s[0x40] = 0 and the camera's aspect field +0x23c is 1.0 (al_camera_chain.h alCameraProjectionGL).
inline void modelCullPlanes(int vpW, int vpH, ModelCullCamera& c) {
    float t;
    const uint32_t tb = kAlTanHalfFovBits;
    std::memcpy(&t, &tb, 4);
    const float f13 = 1.0f / t;
    float f16 = 1.0f / 1.0f;
    f16 = f16 + std::fabs(0.0f + 0.0f) * f16;
    float f9 = ((static_cast<float>(vpW) / static_cast<float>(vpH)) * 1.0f) / 1.0f;
    f9 = f9 + std::fabs(0.0f + 0.0f) * f9;
    const float f10 = 1.0f / std::sqrt(f13 * f13 + f9 * f9);
    const float f12 = 1.0f / std::sqrt(f13 * f13 + f16 * f16);
    c.aX = f10 * f13;      c.aZ = -(f9 * f10);
    c.bX = -f13 * f10;     c.bZ = -(f9 * f10);
    c.cY = -f13 * f12;     c.cZ = -(f16 * f12);
    c.dY = f12 * f13;      c.dZ = -(f16 * f12);
}

// The camera of a frame: the view matrix of ALCameraImp::Use from the H_WIN camera block (up, forward, eye), the SetProj near / far, the plane constants of the viewport.
inline void buildModelCullCamera(ModelCullCamera& c, const ALVector& up, const ALVector& forward, const ALVector& eye, int vpW, int vpH, float nearP, float farP) {
    alCameraViewFromBlock(c.V, up, forward, eye);
    c.nearP = nearP;
    c.farP = farP;
    modelCullPlanes(vpW, vpH, c);
    c.valid = vpW > 0 && vpH > 0;
}

// ALCameraImp::CheckVisibilityState 0x329478. `p` = the sphere centre (BaseVector space), `r` the radius. Returns 2 = outside, 1 = intersecting a plane, 0 = entirely inside.
// Every product / sum is the listed VFP instruction: vmul seeds the accumulator, vmla is chained (dgf::vmlaf), the translation is a plain vadd.
inline int checkVisibilityState(const ModelCullCamera& c, const float p[3], float r) {
    const float y = p[1], x = p[0], z = p[2];
    const ALMatrix& V = c.V;
    // z of the view (the row at +0x11c): vmul y, vmla x, vadd t, vmla z      (0x32947c .. 0x3294a8)
    float zv = y * V.m[2][1];
    zv = dgf::vmlaf(x, V.m[2][0], zv);
    zv = zv + V.m[2][3];
    zv = dgf::vmlaf(z, V.m[2][2], zv);
    const float negNear = -c.nearP;                              // vneg of +0x22c
    const float zNearEdge = zv - r;                              // vsub s11 = s15 - s0
    if (!(zNearEdge <= negNear)) return 2;                       // ble 0x3294be falls through to `movs r0,#2` when the compare is not LE
    const float negFar = -c.farP;
    const float zFarEdge = zv + r;                               // vadd s8 = s15 + s0
    if (zFarEdge < negFar) return 2;                             // bmi
    uint32_t m = 0;
    if (negNear > zFarEdge) m |= 1;                              // vcmpe s10, s8 ; it gt ; mov.gt r3, #1
    if (zNearEdge > negFar) m |= 2;                              // vcmpe s11, s9 ; it gt ; orr.gt r3, #2
    // x of the view (row +0xfc): vmul y, vmla x, vadd t, vmla z               (0x3294f8 .. 0x32951a)
    float xv = y * V.m[0][1];
    xv = dgf::vmlaf(x, V.m[0][0], xv);
    xv = xv + V.m[0][3];
    xv = dgf::vmlaf(z, V.m[0][2], xv);
    const float negR = -r;                                       // vneg s9, s0
    float sA = xv * c.aX;                                        // vmul s10 = s11 * [0x20c]
    sA = dgf::vmlaf(zv, c.aZ, sA);                               // vmla s10 += s15 * [0x214]
    if (sA < negR) return 2;                                     // vcmpe s10, s9 ; bmi
    if (r < sA) m |= 4;                                          // vcmpe s0, s10 ; it mi ; orr.mi r3, #4
    float sB = xv * c.bX;                                        // vmul s11 = s11 * [0x21c]
    sB = dgf::vmlaf(zv, c.bZ, sB);                               // vmla s11 += s15 * [0x224]
    if (negR > sB) return 2;                                     // vcmpe s9, s11 ; bgt
    if (r < sB) m |= 8;                                          // vcmpe s0, s11 ; it mi ; orr.mi r3, #8
    // y of the view (row +0x10c): vmul y, vmla x, vadd t, vmla z               (0x32956c .. 0x32958a)
    float yv = y * V.m[1][1];
    yv = dgf::vmlaf(x, V.m[1][0], yv);
    yv = yv + V.m[1][3];
    yv = dgf::vmlaf(z, V.m[1][2], yv);
    float sC = yv * c.cY;                                        // vmul s14 = s13 * [0x1f0]
    sC = dgf::vmlaf(zv, c.cZ, sC);                               // vmla s14 += s15 * [0x1f4]
    if (negR > sC) return 2;                                     // vcmpe s9, s14 ; bgt
    if (r < sC) m |= 0x10;                                       // vcmpe s0, s14 ; it mi ; orr.mi r3, #0x10
    float sD = yv * c.dY;                                        // vmul s13 = s13 * [0x200]
    sD = dgf::vmlaf(zv, c.dZ, sD);                               // vmla s13 += s15 * [0x204]
    if (negR > sD) return 2;                                     // vcmpe s9, s13 ; bgt
    if (!(r < sD)) return 1;                                     // vcmpe s0, s13 ; bpl -> r0 = 1
    m |= 0x20;
    return m != 0x3f ? 1 : 0;                                    // subs r0, r3, #0x3f ; it ne ; mov.ne r0, #1
}

}  // namespace gfx
}  // namespace dgf
