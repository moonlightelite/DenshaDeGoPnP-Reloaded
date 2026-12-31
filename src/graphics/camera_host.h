// src/graphics/camera_host.h — the host-side window/camera state the L5 camera
// port (camera.h) binds to.
//
// The original holds the main window group (HwgpMain @0x6f05a4); its first
// sub-window's camera block (H_WIN+0x14) is what GameViewProc (0x001dc358)
// drives every frame and the renderers consume. The clean room owns the
// equivalent host allocations here and registers them through camera.h's
// token seams (s_winResolveCamera / s_winResolveScreen).
//
// Ownership split (the seam contract):
//   - The game tick (gamelogic) OWNS the writes: it calls the ported
//     GameViewProc every frame, which fills Camera {up/forward/eye} via
//     winSetViewXYZ / winSetView, then materializes Camera.view + ScreenState
//     M1..M4 + Camera.proj + Camera.screen + the 3x4 clip matrix via
//     winUpdateView.
//   - The renderers (src/render) are READ-ONLY consumers: they read
//     camHost().cam (eye/forward/up/view) for the 3D scene pass and
//     camHost().clipMat34 where the original's clip matrix feeds the track
//     distance computation (track_render.h's `st.viewMatrix`).
//
// The GameViewProc port (this session) drives only the MAIN window — the
// HwgpHuman window (0x6f059c, the earlyLatelyChEk render-target switch) is
// not wired yet and its camera token stays unregistered (winResolveCamera
// returns null for it; the camera.h no-op fallback covers it).

#pragma once

#include "camera.h"

namespace dgf {
namespace gfx {

struct CameraHost;

// The token resolvers are plain function pointers (the camera.h seam type);
// they resolve through the active-host pointer installed by CameraHost::init.
inline CameraHost* s_camHostActive = nullptr;
inline Camera* camHostResolveCamera(uint32_t t);
inline ScreenState* camHostResolveScreen(uint32_t t);

struct CameraHost {
    H_WIN       mainWin{};    // the main window (xoff/yoff/width/height)
    Camera      cam{};        // the camera block (H_WIN+0x14)
    ScreenState screen{};     // the screen state block (H_WIN+0x18)
    ViewClip    clip{};       // the clip volume (original 0x4ceda4)
    ALMatrix44  baseProj{};   // the base projection (original *0x7337a4 —
                              // the stored 4x4 identity the M1/M2/M3/M4
                              // builds start from; verify per R-l5 spec)
    ALMatrix    clipMat34{};  // the global 3x4 clip matrix — the
                              // ttViewScreenMatrix dst (original 0x6cc960),
                              // rewritten by winUpdateView step 9

    void init() {
        // The WinAlloc image values (camera.h ScreenState doc; the
        // WinUpdateView decomp confirms the read offsets):
        screen.proj   = 480.0f;  // WinSetProjection
        screen.scaleX = 1.0f;    // WinAlloc
        screen.scaleY = 0.5f;    // WinAlloc
        // The WinInit SetWinClipXY args + the image-constant tail
        // (camera.h ViewClip doc, verified from the binary):
        clip.clipX = 250.0f;
        clip.clipY = 200.0f;
        clip.c10 = 0.0f;
        clip.c14 = 1000000.0f;
        clip.c18 = 0.1f;
        clip.c1c = 30000.0f;
        // The base projection is the stored identity (camera.h doc).
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++)
                baseProj.m[r][c] = (r == c) ? 1.0f : 0.0f;
        mainWin.camera = 0x1;
        mainWin.screen = 0x1;
        mainWin.xoff = 0;
        mainWin.yoff = 0;
        // Register the token seams (plain function pointers resolving
        // through s_camHostActive — the lambda form cannot satisfy the
        // `Camera* (*)(uint32_t)` seam type).
        s_camHostActive = this;
        s_winResolveCamera = &camHostResolveCamera;
        s_winResolveScreen = &camHostResolveScreen;
    }

    void resize(int w, int h) {
        mainWin.width = static_cast<int16_t>(w);
        mainWin.height = static_cast<int16_t>(h);
    }
};

// Resolver bodies (defined after the complete type).
inline Camera* camHostResolveCamera(uint32_t t) {
    CameraHost* h = s_camHostActive;
    return (h != nullptr && t == 0x1) ? &h->cam : nullptr;
}
inline ScreenState* camHostResolveScreen(uint32_t t) {
    CameraHost* h = s_camHostActive;
    return (h != nullptr && t == 0x1) ? &h->screen : nullptr;
}

// The process-wide host state. init() runs once on first use; the token
// resolvers are registered at that point, so any later winSetViewXYZ /
// winUpdateView call binds to these allocations.
inline CameraHost& camHost() {
    static CameraHost host;
    static bool inited = [] { host.init(); return true; }();
    (void)inited;
    return host;
}

}  // namespace gfx
}  // namespace dgf
