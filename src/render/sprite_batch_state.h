// sprite_batch_state.h - the GL state a 2D sprite batch is drawn with (the packet-stream prologue of GLRenderer::writeSpriteBatchPackets).
//
// The original applies a sprite's material state in ALMaterialImpGLES::UseAll 0x386680 -> ApplyEtc 0x386620 (Ghidra and Binary Ninja agree): the
// material's cull bits (flags + 0xc & 0x180000) are 0 for every sprite, so ApplyEtc emits glDisable(0xb44 = GL_CULL_FACE); SetBlend 0x386724 mode 0 is
// (SRC_ALPHA, ONE_MINUS_SRC_ALPHA) with GL_BLEND on, and the 2D pass has depth test off. The GL recorder of the original (tools/gldraw_trace.c, the
// 2D draw-stream diff tools/lane/draw_stream_diff_2d.py) shows `cull` 0 on every sprite draw of the HUD, the pause menu and the game-over screen.
// The port's 3D scene job leaves GL_CULL_FACE enabled in the same packet stream, so a frame with no earlier culling-disabling draw (the pause menu: no
// prim quad before the batch) drew all its sprites with the inherited enabled state.
#pragma once

#include <cstdint>

#include "draw_packet.h"

namespace dgf {

// GL enums (numeric: this header must stay free of the GL headers so tests can replay the stream without a context)
constexpr uint32_t kGlCullFace = 0x0B44u, kGlDepthTest = 0x0B71u, kGlBlend = 0x0BE2u, kGlSrcAlpha = 0x0302u, kGlOneMinusSrcAlpha = 0x0303u;

// cullOff = false reproduces the pre-2026-11-11 behaviour (cull state inherited from the preceding scene job): DGF_SPRITE_CULL_LEGACY=1.
inline void writeSpriteBatchGlState(DrawPacketWriter& w, bool cullOff) {
    w.addEnable(kGlBlend);
    w.addBlendFunc(kGlSrcAlpha, kGlOneMinusSrcAlpha);
    w.addDisable(kGlDepthTest);
    if (cullOff) w.addDisable(kGlCullFace);
}

}  // namespace dgf
