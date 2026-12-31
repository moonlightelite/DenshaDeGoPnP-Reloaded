// direct_window.h - where the 3D scene and the HUD are drawn: the window's default framebuffer (the original) or the port's offscreen FBO.
//
// The original draws the main screen straight into the window surface. Ghidra and Binary Ninja agree on ALScreenImpGLES::BeginDraw 0x386eb8: only a screen that owns a render-target image
// (this+0xe0 != 0, an offscreen screen) emits the BindFramebuffer packet (opcode 0x1f, GL_FRAMEBUFFER 0x8d40, this+0x1fc); the main screen (this+0xe0 == 0) emits the viewport packet
// (opcode 0x25) and nothing else, and ALScreenImpGLES::EndDraw 0x387414 rebinds only for the offscreen case. The FBO the ALScreenImpGLES constructor 0x387a08 builds (RGBA colour texture +
// DEPTH24_STENCIL8 renderbuffer) serves those offscreen screens. Every draw of every GL trace of the original carries fbo 0 (menus included).
//
// The port rendered every frame into that FBO and blitted it to the window. Mesa llvmpipe renders a window surface with the viewport y axis inverted and a user FBO without, so the float
// arithmetic of the viewport transform and of the attribute setup differs between the two targets: the original's own recorded frame, replayed on the RPi5 lane (tools/lane/replay_frame.c,
// RPFBO=1) into an RGBA8 or RGB8 FBO instead of the window, differs from the window render in about 10 000 pixels of 921 600, 99 % of them by exactly one level, scattered over every textured
// surface; with the y axis of the clip space negated and the winding swapped (RPFBO=1 RPFLIP=1) the FBO render equals the window render in all but one pixel
// (local/research/world_pipeline_2026-11-12.md). That is the whole 13 415-pixel one-level residual of the Osaki start frame: its merged world draws are bit-identical to the original's
// in positions, UVs, vertex order, MVP and colour (tools/lane/wld_cmp.py).
//
// DGF_DIRECT_WINDOW=0 restores the offscreen FBO + blit (opt-out kept until the landing gate passed).
#pragma once

namespace dgf::render {

// default on; "0" opts out
inline bool directWindowWanted(const char* env) { return !(env && env[0] == '0'); }

// the framebuffer name the scene packets bind: 0 (the window) in direct mode
inline unsigned sceneTargetFbo(bool direct, unsigned offscreenFbo) { return direct ? 0u : offscreenFbo; }

// the original's EGL config has a stencil buffer; the window needs one when the scene is drawn into it (the FBO had DEPTH24_STENCIL8)
inline int windowStencilBits(bool direct, int configured) { return direct && configured < 8 ? 8 : configured; }

}  // namespace dgf::render
