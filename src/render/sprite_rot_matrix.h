// sprite_rot_matrix.h - the uMVPMatrix and the object-local quad of a ROTATED 2D sprite, as the original's ALSpriteDrawGLES::Draw 0x389010 submits it.
//
// Original (decompiled in Ghidra and Binary Ninja, both agree on the structure):
//   ALSpriteDrawGLES::Draw 0x389010          builds the LOCAL rectangle (0 - cx, 0 - cy) .. (w - cx, h - cy) (cx / cy = the texture's centre point + the node's offset), takes the
//                                            node posture's 2D world matrix (vtable +0x74 -> ALMatrix2DImp::Assign2D), hands that matrix to the vertex list (vtable +0x7c) and
//                                            ALVertexList::AddRect's the UNTRANSFORMED rectangle (the two ALVector2Imp::Transform calls only touch copies); the GPU does the transform
//   AL2DPosture::GetWorldMatrix2D 0x2cc244   Unit, ALMatrix2D::SetRot(angle), then the rotation block is scaled by the posture scale (elements 0 / 4 by scaleX, 2 / 6 by the second
//                                            scale), the translation is the posture position
//   ALVertexListImp2DGLES::Draw 0x38c714     uMVPMatrix = Transpose(Assign2D(ALMatrix2D::Mul(screenScaling(2 / W, -2 / H), world 2D matrix))), 0x40 bytes into packet type 0x37
// i.e. a sprite is one DrawArrays of six vertices in the sprite's LOCAL coordinates with a per-sprite uMVPMatrix = ortho x world matrix. What the decompiles do not fix is the float
// operation order inside the products (the chained multiply-add, vmlaf) and the sin / cos source: those come from the measurement below. The recorded needle of the speedometer (original frame y01dead 3298, draw 191: 8 x 53 RGBA4444, vertices (-3,-48) (5,-48) (5,5)
// (5,5) (-3,5) (-3,-48), uMVPMatrix -0.00197639153, 0.0032141034, 0, 0, 0.00180793309, 0.00351358484, 0, 0, 0, 0, 1, 0, -0.779464245, -0.509523869, 0, 1) fixes the chain:
//   world rotation block  R * S           S = the SpBase scale (the canvas scale H * 0x3b1c09c1, 600-unit canvas, DALSpriteExecCommand 0x19d244),
//                                         R = [cos -sin; sin cos] with sin / cos of the quarter-folded ALSinTable (gfx/sin_table.h; the angle in table units =
//                                         the 12-bit sprite angle << 4)
//   world translation     S * pos + (canvasOffset, 0)    canvasOffset = (W - 600 * S) * 0.5
//   uMVPMatrix            the pixel ortho (2 / W, -2 / H) x the world matrix, y flipped:
//                         m0 = ow * (S * cos), m1 = -oh * (S * sin), m4 = ow * (S * -sin), m5 = -oh * (S * cos), m12 = ow * tx + -1, m13 = -oh * ty + 1.
// 128 recorded matrices (the speedometer needle and the ATC marker of three in-play captures, and the rotated HUD / menu sprites of the original's 2D captures: of the 1 719 distinct rotated matrices of those 2D captures 790 reproduce in the rotation block (417 with a half-integer canvas position too), the other 929 are scaled sprites) are reproduced bit for bit with this chain (tests/sprite_rot_matrix_test.cpp, tools/lane/mk_sprite_rot_data.py cuts the data); the port used to rotate the four corners on the CPU in window pixels and draw them under the plain pixel ortho, whose
// float evaluation differs from the GPU's in the last bits (the 3.5 / 255 alpha of the needle texture at pixel (120,568) of the matched-phase frame turned one blend level).
// Only the scale 1 / scale 1 case is covered (the evidence has no other scale). The renderer uses it for the in-game HUD sprites (the needle, the ATC marker); the menu screens keep the
// CPU-rotated quad (DGF_SPRITE_ROT_MATRIX=menu adds them, =0 turns the whole path off): on the LineSelect gate frame the same chain moves 15 pixels by one level and no original frame of that menu
// phase decides the direction (coverage_sweep_2026-11-14.md section 1).
#pragma once

#include <cstdint>

#include "../graphics/sin_table.h"
#include "../graphics/vmla.h"

namespace dgf {
namespace sprotm {

// out = the 16 uMVPMatrix floats (column-major, as uploaded). ow = 2 / width, oh = 2 / height, scale / offsetX = the SpBase canvas scale and the 600-unit canvas offset
// (GLRenderer::writeSpriteBatchPackets nativeScale / nativeOffsetX), rotUnits = the sprite angle in table units (0x10000 = a turn), (posX, posY) = the node position
// in canvas units (the pivot, i.e. the sprite's centre point).
inline void matrix(float ow, float oh, float scale, float offsetX, int32_t rotUnits, float posX, float posY, float out[16]) {
    const float sn = gfx::sinUnits(static_cast<int>(rotUnits));
    const float cs = gfx::cosUnits(static_cast<int>(rotUnits));
    for (int i = 0; i < 16; ++i) out[i] = 0.0f;
    out[0] = ow * (scale * cs);
    out[1] = -oh * (scale * sn);
    out[4] = ow * (scale * -sn);
    out[5] = -oh * (scale * cs);
    out[10] = 1.0f;
    out[15] = 1.0f;
    const float tx = vmlaf(scale, posX, offsetX);    // S * x + canvas offset
    const float ty = scale * posY;
    out[12] = vmlaf(ow, tx, -1.0f);
    out[13] = vmlaf(-oh, ty, 1.0f);
}

// The six vertices (x y z u v), local coordinates (the rectangle minus the centre point (cropW, cropH) of the unscaled sprite), z 0. u0 / u1 / v0 / v1 as the batch computes them.
// The order is the ORIGINAL's (ALVertexList::AddRect, every recorded sprite draw): TL TR BR | BR BL TL. It is not cosmetic: llvmpipe builds its plane equations from the first vertex of a
// triangle, so the interpolated uv of a borderline pixel depends on the order; with the port's own sprite order TL BR TR | TL BL BR the needle pixel (120,568) of the matched-phase frame stays
// one level off (lane A/B, coverage_sweep_2026-11-14.md section 1). The sprite state has the cull off, so the reversed winding against the port's other sprites is harmless
// (DGF_SPRITE_CULL_LEGACY=1 would cull these quads; DGF_SPRITE_ROT_MATRIX=0 is the answer there).
inline void localQuad(float width, float height, float centerX, float centerY, float u0, float u1, float v0, float v1, float out[30]) {
    const float x0 = -centerX, y0 = -centerY, x1 = width - centerX, y1 = height - centerY;
    const float v[6][5] = {
        {x0, y0, 0.0f, u0, v0}, {x1, y0, 0.0f, u1, v0}, {x1, y1, 0.0f, u1, v1},
        {x1, y1, 0.0f, u1, v1}, {x0, y1, 0.0f, u0, v1}, {x0, y0, 0.0f, u0, v0},
    };
    for (int i = 0; i < 6; ++i)
        for (int k = 0; k < 5; ++k) out[i * 5 + k] = v[i][k];
}

}  // namespace sprotm
}  // namespace dgf
