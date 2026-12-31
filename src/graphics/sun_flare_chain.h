// src/graphics/sun_flare_chain.h - the uMVPMatrix of a sun / moon flare object as the original submits it: a direct draw of the model's raw s16 positions with VP * A * L.
//
// The original's flare objects (InitSunFlare 0x210cd4 -> DALObjectAdd 0x19b0b8 -> DALObjectExecCommand 0x19a454 -> the object's ALNodeImp) are drawn like every DAL model:
// ALVertexListImpShaderIndexGLES::Draw 0x38df00 with the raw GL_SHORT positions and
//     uMVPMatrix = transpose(Mul44_34(Mul44_34(VP, A), L))
// (the sky / wire-strip chain of gfx/sky_chain.h and gfx/wall_strip_chain.h): VP = the cab camera chain's P * V (al_camera_chain.h), L = the mesh law diag(s) | offset (ConvIndexBlock 0x3924c0,
// ams_pos_law.h), A = [rr | uu | f | rel]: the billboard columns and rel = the object's position relative to the BaseVector (the run position + SunPos - BaseVector = SunPos while the camera
// stands at the base).
// What the decompiles say (Ghidra and Binary Ninja, objCalcCoord 0x200ff0): with attr bit 25 (0x2000000) set the object matrix is NOT built from the object's own angles; it is the window's
// view matrix (WgpGetWin0 -> +0x14 -> +0x30, sceVu0CopyMatrix), run through the per-object callback (+0xc0), sceVu0TransposeMatrix'ed, with the second element of each transposed row negated, the three
// rows normalised (ALVectorImp::Normalize), optionally scaled (ttScaleMatrix) and given the object translation (SetTranslation +0x30); a child of a parent object takes the parent's translation
// as its base and adds its own (the +0x8c / 0x9c / 0xac adds at the end). I.e. a flare is a camera-facing billboard whose position is relative to a base.
// What they do NOT say: the signs / order of the rr, uu, f columns that this port's camera produces. That part is fixed by measurement, not by the decompile: tests/sun_flare_chain_test.cpp (the
// direct draw against the world-space bake, < 0.02 px), and the lane A/B below. The first attempt, the AL view matrix transposed as it comes out of alCameraViewFromBlock, turned every flare
// around by 180 degrees (the test caught it); the renderer's rr / uu / f basis, the geometry the world-space bake has always used, reproduces the original's uv-matched vertices within 0.002 px.
// Evidence for the matrix SHAPE: the recorded Tokaido 44 start frame (orig_envgl44b / census t44_c1: draws 2, 3, 4 = sun_0, sun0_0, sun2_0) has a rotation block of V * A that is a (positive)
// diagonal, so the matrix is P (diagonal, scaled by s) plus a view-space translation of about 500 m (clip.w = D + z with D = 501.3 / 502.0 / 496.3). The port used to bake the billboard on the
// CPU into absolute world coordinates (15 216, 74, -14 028: float quantum 1e-3 m, 0.002 px at the sun's distance) under the absolute world matrix and left 1 421 one-level pixels (1 264 inside the sun
// box, the port brighter) in the start frame. Measured on the lane (same binary, the start frame of scl/starts/t44_x against the original's standstill shot census/orig/t44_c1 shot_2913):
// DGF_SUN_DIRECT=0 1 421 differing pixels, default 1 (the speedometer needle pixel (120,568)); sun box 1 264 -> 0. The mechanism (a few 1e-3 m of baked position moving vertices between
// llvmpipe's 1/256 pixel positions) is the likely one but was not isolated; the measurement is what the default rests on. This is the only original frame with a flare in the measured set
// (Tokaido 44 sun); the moon / lamp flares go through the same objects, but no recorded original frame decides them.
// DGF_SUN_DIRECT=0 restores the world-space soup.
// The same chain draws the cab-view ego headlight patch (InitTrainLight 0x1db6a8 -> DALObjectAdd, DispTrainLight 0x1db78c; asset 0x530120, train__front_flare_0.ams): the original's recorded draw on the Chuo 23
// night frames (cov/orig/c23_h4 ring frames, e.g. fz0 draw 67: raw s16 positions (-19013, -17649, 0) .. (2480, 22339, 0), uMVPMatrix with clip w 4.09 .. 4.11) is a direct draw with the patch's own matrix.
// A = [axisX | axisY | axisZ | placement origin] of trainLightPlacement formed on BASE-RELATIVE samples: DispTrainLight (Ghidra and Binary Ninja) runs trRilVec2BaseVec on both route samples
// before the subtraction, ZVectorToMatrix, the midpoint and the ypos translation. With that the port's draw equals the recorded one to 0.0002 px at 12 of the 13 Chuo 23 positions
// (local/research/coverage_sweep_2026-11-14.md section 3.3; the placement on absolute samples left a 0.3 mm miss at 8 of them). DGF_TRAINLIGHT_DIRECT=0 restores the world-space bake.
#pragma once

#include "al_camera_chain.h"
#include "wall_strip_chain.h"

namespace dgf {
namespace gfx {

// The node matrix of a flare object: the billboard basis (the renderer's rr, uu, f of the camera pose, the geometry the port's world-space bake has always used: the uv-matched vertices of the
// port's and the original's Tokaido 44 flare draws project to the same pixels within 0.002 px, orientation included) as the rotation columns, translation `rel` (relative to the BaseVector).
// The rotation is deliberately the SAME basis as the world-space path, not V^T of alCameraViewFromBlock: with the same camera vectors the AL view matrix' x / y rows are the negatives of
// the renderer's right / up (tests/sun_flare_chain_test.cpp found the half-turn), so the transposed view matrix would turn every flare around by 180 degrees.
inline void sunFlareNode(const float rr[3], const float uu[3], const float f[3], const float rel[3], ALMatrix& A) {
    sceVu0UnitMatrix(A);
    for (int r = 0; r < 3; ++r) {
        A.m[r][0] = rr[r];
        A.m[r][1] = uu[r];
        A.m[r][2] = f[r];
    }
    A.m[0][3] = rel[0];
    A.m[1][3] = rel[1];
    A.m[2][3] = rel[2];
}

// The uMVPMatrix (GL upload order) of one flare object: VP of the cab camera chain, the billboard basis, the object's position relative to the BaseVector, the mesh law (scale, offset).
inline void sunFlareMvp(const ALMatrix44& vp, const float rr[3], const float uu[3], const float f[3], const float rel[3], float lawS, const float lawOff[3], float out[16]) {
    ALMatrix A, L;
    sunFlareNode(rr, uu, f, rel, A);
    wallStripModelL(lawS, lawOff, L);
    wallStripMvp(vp, A, L, out);
}

}  // namespace gfx
}  // namespace dgf
