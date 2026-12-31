// hud_camerasp.h - the "camera view" popup icon of the original HUD (a video camera on a dark disc that slides in from the right edge above the badge
// row), ported from the original binary (Ghidra + BinaryNinja agree on every function; route audit 2026-10-21: the original shows it in every stop
// approach of the cab, the port never drew it).
//
//   0x1cbf20 initCameraSp   0x1cc06d inCameraSp   0x1cc0b9 outCameraSp   0x1cc128 procCameraSp   (freeCameraSp: native_ports.h)
//
// State block (.bss 0x6d45e8..0x6d460f): +0x00 `camerasp` (the mode: 1 idle, 2 sliding in, 3 held, 4 sliding out; GameState::camerasp is the same cell)
// +0x04 fade (0..0x80)  +0x08 frame counter (0..0x27, no reader)  +0x10 attach  +0x14 move  +0x18 shade  +0x1c disc  +0x20 camera  +0x24 count (2).
// The group sits at (0x319, 0x104) (off the right edge) and is eased by a slowdown move (factor 0.2) to x = 0x1ed (the navi strip is on: the icon
// stays clear of it) or 0x251 (no strip), y = 0x104. The disc is texture 0x13e of gamespman (depth 0x57, drawn at alpha master * 0x60 / 128) at
// (0, 0), the camera texture 0x13f (depth 0x50, alpha master * 0x40 / 128, corner colours 0x808080 / 0x6a6a6a / 0x6a6a6a / 0x555555, a six-clone
// shade trail) at (0x20, 0x30); master = fade * gameSpAnim / 128. The static RegSprite is .data 0x5bc5c8: flags 0x8000, colour 0x808080, scale
// 0x1000 (bytes read from the image); initCameraSp writes depth 0x57 for the disc, then depth 0x50, crop x = -999 (0xfffffc19, 0x5bc5e0) and crop
// y = 0x28 (0x5bc5e4) for the camera.
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

// The widget is default ON (DGF_CAMERASP=0 opts out: the icon is then never drawn, as on the old master).
inline bool cameraSpKnob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_CAMERASP");
        return !(v != nullptr && v[0] == '0');   // default on; DGF_CAMERASP=0 opts out
    }();
    return on;
}

struct CameraSpHud {
    int fade = 0;                  // 0x6d45ec
    int frame = 0;                 // 0x6d45f0
    void* attach = nullptr;        // 0x6d45f8
    void* move = nullptr;          // 0x6d45fc
    void* shade = nullptr;         // 0x6d4600
    void* disc = nullptr;          // 0x6d4604
    void* cam = nullptr;           // 0x6d4608
    int count = 0;                 // 0x6d460c
};
inline CameraSpHud& csh() {
    static CameraSpHud m;
    return m;
}

inline void csCancelAll(CameraSpHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    cancelSprShade(&m.shade);
    if (m.disc) cancelSprite(&m.disc);
    if (m.cam) cancelSprite(&m.cam);
}

// 0x1cbf20 initCameraSp
inline void csInit(CameraSpHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    static RegSprite sp = {0x8000, 0, 0, 0, 0x808080, 0, 0, 0, 0x1000, 0x1000, 0};   // .data 0x5bc5c8
    csCancelAll(m);
    m.count = 2;
    m.fade = 0;
    m.frame = 0;
    s->camerasp = 1;
    m.attach = entrySprAttachID(-1, 0x319, 0x104, 2);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;
    sp.field04 = 0x57;
    m.disc = entryFastSprite(nullptr, headMem(0x13e), &sp);
    setSprAttach(m.attach, 0, m.disc, 0, 0);
    sp.cropWidth = -999;      // 0x5bc5e0
    sp.field04 = 0x50;        // 0x5bc5cc
    sp.cropHeight = 0x28;     // 0x5bc5e4
    m.cam = entrySprite(nullptr, headMem(0x13f), &sp);
    setSprAttach(m.attach, 1, m.cam, 0x20, 0x30);
    if (m.cam) {
        WU(m.cam, 0x30, 0x808080);
        WU(m.cam, 0x34, 0);
        WU(m.cam, 0x48, 0x555555);
        WU(m.cam, 0x4c, 0);
        WU(m.cam, 0x38, 0x6a6a6a);
        WU(m.cam, 0x3c, 0);
        WU(m.cam, 0x40, 0x6a6a6a);
        WU(m.cam, 0x44, 0);
        m.shade = reinterpret_cast<void*>(entrySprShade(m.cam, 6));
    }
}

// 0x1cc06d inCameraSp: slide in (from idle or sliding out)
inline void csIn() {
    auto* s = nativeGameSession();
    auto& m = csh();
    if (!s || (s->camerasp != 1 && s->camerasp != 4)) return;
    s->camerasp = 2;
    m.frame = 0;
    if (m.move) setSprMoveTo(m.move, checkDisp_navi() ? 0x1ed : 0x251, 0x104);
}

// 0x1cc0b9 outCameraSp: slide out to the right edge
inline void csOut() {
    auto* s = nativeGameSession();
    auto& m = csh();
    if (!s || static_cast<unsigned>(s->camerasp - 2) >= 2u) return;
    if (m.move) setSprMoveTo(m.move, 0x319, 0x104);
    s->camerasp = 4;
}

// freeCameraSp: the widget is gone, the mode word is cleared
inline void csFree(CameraSpHud& m) {
    csCancelAll(m);
    if (auto* s = nativeGameSession()) s->camerasp = 0;
}

// 0x1cc128 procCameraSp
inline void csProc(CameraSpHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    if (s->camerasp == 3) {
        if (m.move) WI(m.move, 0x24, checkDisp_navi() ? 0x1ed : 0x251);   // the held icon re-targets x every frame (the strip may come and go)
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
    } else if (s->camerasp == 4) {
        if (moveDone(m.move)) {
            s->camerasp = 1;
            m.fade = 0;
        } else {
            m.fade -= 8;
            if (m.fade < 0) m.fade = 0;
        }
    } else if (s->camerasp == 2) {
        m.fade += 8;
        if (moveDone(m.move)) s->camerasp = 3;
        if (m.fade > 0x80) m.fade = 0x80;
    }
    m.frame += 1;
    if (m.frame > 0x27) m.frame = 0;
    if (m.count <= 0 || !m.disc) return;
    const int master = r128(m.fade * s->gameSpAnim);
    setAlphaWords(m.disc, static_cast<uint32_t>(r128(master * 0x60)) << 24);
    if (m.count <= 1 || !m.cam) return;
    const int ca = r128(master * 0x40);
    setAlphaWords(m.cam, static_cast<uint32_t>(ca) << 24);
    shadeAlpha(m.shade, ca, 1);
}

}  // namespace hudsp
}  // namespace dgf
