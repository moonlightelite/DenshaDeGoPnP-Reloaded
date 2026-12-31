// sprite_corner_quad.h - the per-vertex colour record of the 2D sprite batch (the packet-stream part of GLRenderer::writeSpriteBatchPackets for a
// gfx::spritebatch::SpriteDrawRec with `corner` set; hudsp::polyDrain makes them from sortPoly's bit-13 records).
//
// The original draws such a record as ONE 2D draw of two triangles with a colour per vertex: sortPoly 0x1ae0d0 (Ghidra and Binary Ninja agree) turns a
// poly record with flags bit 13 set and bit 12 clear into a DALPrimCommand of primType 2 (local_9c = 2) with the four colours rec[0x1c] / [0x28] / [0x34] /
// [0x40] (each byte * 2/255, 0x3c008081, clamped to 1.0) in the command's colour block +0x30 .. +0x6c, and DALPrimAdd 0x19b814 appends the 0x78 byte command to
// PrimCommandList unchanged. DALPrimDraw 0x19da24, primType 2 (Ghidra and Binary Ninja agree): Begin, ALPrimDraw::AddTriangle(V0 = (p0, p1), V1 = (p2, p3),
// V3 = (p6, p7), colours {c0 = color[0], c1 = color[0x10], c3 = color[0x30]}), AddTriangle(V0, V2 = (p4, p5), V3, colours {c0, c2 = color[0x20], c3}), End;
// the UVs are ALVector2::Zero and the vertex colour is the ALColor itself. The recorded draw of the station-result panel's grade bars (original frame gs3_f039,
// draws 127 and 128 of 162: prog 4 `flat`, blend (770, 771), cull / depth / stencil off, uColor (1, 1, 1, 1), 6 vertices, the triangles (0,285) (295,285)
// (295,308) | (0,285) (0,308) (295,308) of the 600 x 420 canvas, one colour per vertex) is exactly this.
//
// The port's sprite program has one colour per draw (uColor), so the batch used to fill such a quad with ~900 small cells of the bilinear colour. The
// per-vertex colour program (GLRenderer programSpriteVtx_: aPosition xyz, aTexCoord uv, aColor rgba, the 9-float layout of writePrimPackets) draws the two
// triangles in one draw; this header writes that draw into the packet stream at the record's place in the batch and puts the sprite batch's vertex layout
// back for the records that follow.
#pragma once

#include <cstdint>

#include "draw_packet.h"

namespace dgf {
namespace cornerquad {

// GL enums (numeric: this header must stay free of the GL headers so tests can replay the stream without a context)
constexpr uint32_t kTriangles = 4u, kFloat = 0x1406u, kArrayBuffer = 0x8892u, kDynamicDraw = 0x88E8u, kTexture2D = 0x0DE1u, kTexture0 = 0x84C0u, kCullFace = 0x0B44u;
constexpr int kVtxFloats = 9;        // aPosition xyz (3) + aTexCoord uv (2) + aColor rgba (4): the layout writePrimPackets uses with programSpriteVtx_
constexpr int kSpriteFloats = 5;     // aPosition xyz (3) + aTexCoord uv (2): the sprite batch's own layout (programSprite_)

// The six vertices of the quad (x0, y0)-(x0 + hw, y0 + hh), top-left origin, in the order DALPrimDraw 0x19da24 primType 2 submits them: T1 = (V0, V1, V3) with
// the colours {c0, c1, c3}, T2 = (V0, V2, V3) with {c0, c2, c3}; V0 = top-left, V1 = top-right, V2 = bottom-left, V3 = bottom-right, c[k] = RGBA of corner k.
inline void vertices(float x0, float y0, float hw, float hh, const float c[4][4], float out[6 * kVtxFloats]) {
    const float vx[4] = {x0, x0 + hw, x0, x0 + hw};
    const float vy[4] = {y0, y0, y0 + hh, y0 + hh};
    static const int tri[6] = {0, 1, 3, 0, 2, 3};   // DALPrimDraw 0x19da24: (p0,p1)(p2,p3)(p6,p7) then (p0,p1)(p4,p5)(p6,p7)
    for (int i = 0; i < 6; ++i) {
        const int k = tri[i];
        float* o = out + i * kVtxFloats;
        o[0] = vx[k]; o[1] = vy[k]; o[2] = 0.0f;   // z 0, the UVs ALVector2::Zero (AddTriangle's last three arguments)
        o[3] = 0.0f;  o[4] = 0.0f;
        o[5] = c[k][0]; o[6] = c[k][1]; o[7] = c[k][2]; o[8] = c[k][3];
    }
}

struct Handles {
    uint32_t programVtx = 0;      // programSpriteVtx_ (per-vertex colour)
    int32_t uMvpVtx = -1;         // its uMvp
    uint32_t programSprite = 0;   // programSprite_ (the batch's own program, put back after the draw)
    uint32_t whiteTex = 0;        // the 1 x 1 white texel the per-vertex colour program multiplies (whiteTex_)
    uint32_t vbo = 0;             // vboTex3d_
};

// Writes the draw. `ortho` is the batch's own projection (the same matrix every sprite of the batch sets), x0 / y0 / hw / hh the placement the batch computes for
// the record's box. The batch's state stays: blend (SRC_ALPHA, ONE_MINUS_SRC_ALPHA), depth test off. Cull is switched off here as writePrimPackets does: the two
// triangles have opposite windings (the original's draws are unculled), and with DGF_SPRITE_CULL_LEGACY=1 the batch leaves the scene's cull state on.
inline void write(DrawPacketWriter& w, const Handles& h, float x0, float y0, float hw, float hh, const float c[4][4], const float ortho[16]) {
    float vtx[6 * kVtxFloats];
    vertices(x0, y0, hw, hh, c, vtx);
    w.addUseProgram(h.programVtx);
    w.addUniformMatrix4fv(h.uMvpVtx, ortho);
    w.addDisable(kCullFace);
    w.addBindBuffer(kArrayBuffer, h.vbo);
    w.addEnableVertexAttribArray(0);
    w.addVertexAttribPointer(0, 3, kFloat, kVtxFloats * 4, 0);
    w.addEnableVertexAttribArray(1);
    w.addVertexAttribPointer(1, 2, kFloat, kVtxFloats * 4, 12);
    w.addEnableVertexAttribArray(2);
    w.addVertexAttribPointer(2, 4, kFloat, kVtxFloats * 4, 20);
    w.addActiveTexture(kTexture0);
    w.addBindTexture(kTexture2D, h.whiteTex);
    w.addBufferData(kArrayBuffer, sizeof(vtx), vtx, kDynamicDraw);
    w.addDrawArrays(kTriangles, 0, 6);
    // the records that follow draw with the sprite program and its 5-float layout, set once at the top of the batch
    w.addDisableVertexAttribArray(2);
    w.addVertexAttribPointer(0, 3, kFloat, kSpriteFloats * 4, 0);
    w.addVertexAttribPointer(1, 2, kFloat, kSpriteFloats * 4, 12);
    w.addUseProgram(h.programSprite);
}

}  // namespace cornerquad
}  // namespace dgf
