// src/graphics/camera.h — the byte-exact L5 camera / window-view port.
//
// Ports the original's window camera block (H_WIN+0x14) and the view-basis
// builder WinSetViewXYZ (0x00196724, 79 insns, 0x196724-0x196820), plus the
// view materializer (the sceVu0CameraMatrix call of WinUpdateView 0x00196420,
// 148 insns, 0x196420-0x19663a). Source of truth: Ghidra program `dgf`.
//
// ── The camera block layout (H_WIN+0x14) ────────────────────────────────────
//
//   +0x00  up        ALVector   -M.column1 (the view vertical)
//   +0x0c  (pad)     float
//   +0x10  forward   ALVector    M.column2 (the look direction)
//   +0x1c  (pad)     float
//   +0x20  eye       ALVector   the camera position
//   +0x2c  (pad)     float
//   +0x30  view      ALMatrix44 (the view matrix; top 3x4 is the view, 4th
//                    row = [0,0,0,1])
//   +0x70  proj      ALMatrix44 (the projection matrix — WinUpdateView)
//   +0xb0  screen    ALMatrix44 (the screen matrix — WinUpdateView)
//
// The 0x10 (16-byte) stride between up/forward/eye is real: each ALVector slot
// is 12 bytes + a 4-byte pad. view (64 B) spans +0x30..+0x6f, proj +0x70..+0xaf,
// screen +0xb0..+0xdf — the verified write span is 0xe0 (the largest store is
// screen.m[2][3] at +0xdc); the host struct is 0xf0 (three contiguous
// ALMatrix44 after the pads).
//
// Offsets confirmed from the WinSetViewXYZ stores (00196736/00196740/0019674e:
// eye @ +0x20/+0x24/+0x28; 00196796-0019679e: Z @ +0x10/+0x14/+0x18;
// 00196804-00196808: M.m[0][2]/M.m[1][2]/M.m[2][2] @ +0x10/+0x14/+0x18;
// 0019680a-00196812: -M.m[0][1]/-M.m[1][1]/-M.m[2][1] @ +0x00/+0x04/+0x08)
// and the WinUpdateView matrix writes (view @ +0x30, proj @ +0x70, screen @
// +0xb0 — 0019652c/00196610/0019661a).
//
// ── WinSetViewXYZ (0x00196724) — the view-basis builder ─────────────────────
//
//   args: r0 = hWin, r1 = eye*, r2 = lookAt*, s0 = rx, s1 = ry, s2 = rz
//   (the euler angles arrive in the VFP registers, radians).
//
//     r4 = hWin+0x14 (the camera)                              00196728
//     1. camera.eye = eye (x @ +0x20, y @ +0x24, z @ +0x28)    00196736-0019674e
//     2. Z = normalize(lookAt - eye):                          0019674a-00196792
//          len2 = dy*dy (vmul)                                  00196758
//          len2 = fma(dz, dz, len2) (vmla)                      00196768
//          len2 = fma(dx, dx, len2) (vmla)                      00196774/78
//          len = sqrt(len2) (bl 0x199ac0)                       0019677c
//          inv = 1.0 / len (vdiv — one rounding)                00196786
//          Z = (inv*dx, inv*dy, inv*dz) (vmul each — reciprocal
//              multiply, NOT a divide)                          0019678a-92
//        (the y,z,x FMA order + the reciprocal-multiply is UNIQUE to this
//        function — NOT the L0 normalizeLength (z,y,x) or sceVu0Normalize
//        (x,z,y) accumulate orders.)
//     3. camera.forward = Z                                    00196796-0019679e
//        (overwritten in step 6; ZVectorToMatrix re-reads it from +0x10)
//     4. R = UnitMatrix (sp+0x00); R = Rx(rx)*R; R = Ry(ry)*R;
//        R = Rz(rz)*R  (in place, d == s)  =>  R = Rz*Ry*Rx     001967a2-001967c6
//     5. B = ZVectorToMatrix(camera+0x10, sp+0x30)             001967ca-001967d6
//        (the UnitMatrix(sp+0x30) at 001967ca is redundant — B is fully
//        overwritten; the port omits it, as zVectorToMatrix writes all 12
//        rotation elements.)
//     6. M = B * R: sceVu0MulMatrix(dst=sp+0x30, a=sp+0x30, b=sp) —
//        d == a (in place at B's location)                      001967da-001967e0
//     7. camera.up      = -M.column1 = -M.m[0][1],-M.m[1][1],-M.m[2][1]
//           (loaded from sp+0x34/0x44/0x54, vneg, stored +0x00/0x04/0x08)
//        camera.forward =  M.column2 =  M.m[0][2], M.m[1][2], M.m[2][2]
//           (loaded from sp+0x38/0x48/0x58, stored +0x10/0x14/0x18)
//                                                                  001967e4-00196812
//     8. WinUpdateView(hWin)  (r0 = r5, 001967e8)               00196816
//
// So: forward = B * (R * e2), up = -B * (R * e1). With rx = pitch, ry = yaw,
// rz = cant, rz (cant) is the track roll (GameViewProc passes _ViewCant).
//
// ── The view materializer (the sceVu0CameraMatrix call of WinUpdateView) ────
//
//   WinUpdateView (0x00196420) sets up the projection matrix (the screen state
//   block, screen = H_WIN+0x18: projection @ +0x24, view-to-clip @ +0x64, and
//   the per-window state fields @ +0x8c..+0xe0 — built from the global blocks
//   0x4ceda4 + the base projection 0x7337a4, with the screen-centering ints
//   from 0x6c7c74/0x6c7c78), then writes the three camera matrices:
//
//     view   (camera+0x30) = sceVu0CameraMatrix(               001965d6-00196608
//                                dst=camera+0x30,               r0 (001965d6)
//                                eye=camera+0x20,               r1 (001965dc)
//                                up  =camera+0x10,              r2 (001965e0)
//                                forward=camera+0x00 )          r3 (001965d0)
//     proj   (camera+0x70) = projection * view   (0x19936c)     0019660c-00196614
//     screen (camera+0xb0) = viewToClip * view   (0x19936c)     00196618-00196620
//     ttViewScreenMatrix(0x6cc960, projection, view) (0x1994ac) 00196624-00196630
//
//   The view call is the core. Its argument order is the trap: math.h's 3rd
//   param (`up`) is camera.forward (camera+0x10, M.column2, the look
//   direction), and its 4th param (`forward`) is camera.up (camera+0x00,
//   -M.column1, the vertical). The parameter NAMES in sceVu0CameraMatrix are
//   counterintuitive (its `up` is the look direction and its `forward` is the
//   vertical) — the raw Ghidra argument order (r2=camera+0x10, r3=camera+0x00)
//   is what matters, and it is reproduced verbatim as winMaterializeView.
//   Result: a point at eye + 10*camera.forward lands at (0,0,10) in view
//   space, camera.up lands on view +Y, and the eye maps to the origin.
//
//   Now fully ported below: winUpdateView (0x00196420, 148 insns) — the
//   ScreenState/ViewClip layouts, SetWinClipXY, the window centering + the
//   clip-constant matrix build (M1/M2/M3/M4), and the three view products
//   (proj, screen, the global 3x4 clip matrix).

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "math.h"

namespace dgf {
namespace gfx {

// ── The camera block (H_WIN+0x14) ───────────────────────────────────────────
struct Camera {
    ALVector   up;      // +0x00  -M.column1 (the view vertical)
    float      pad0;    // +0x0c
    ALVector   forward; // +0x10  M.column2  (the look direction)
    float      pad1;    // +0x1c
    ALVector   eye;     // +0x20  the camera position
    float      pad2;    // +0x2c
    ALMatrix44 view;    // +0x30  the view matrix (top 3x4 = the view)
    ALMatrix44 proj;    // +0x70  the projection matrix (WinUpdateView)
    ALMatrix44 screen;  // +0xb0  the screen matrix (WinUpdateView)
};
// Host size: 3x4 pads (48 B) + three ALMatrix44 (192 B) = 0xf0. The original
// write span is 0xe0; the trailing 16 B are host padding past the last written
// field (screen.m[2][3] @ +0xdc) — no original store touches them.
static_assert(sizeof(Camera) == 0xf0, "camera block host layout is 0xf0");
static_assert(offsetof(Camera, up) == 0x00, "up @ +0x00");
static_assert(offsetof(Camera, forward) == 0x10, "forward @ +0x10");
static_assert(offsetof(Camera, eye) == 0x20, "eye @ +0x20");
static_assert(offsetof(Camera, view) == 0x30, "view @ +0x30");
static_assert(offsetof(Camera, proj) == 0x70, "proj @ +0x70");
static_assert(offsetof(Camera, screen) == 0xb0, "screen @ +0xb0");

// ── The window (H_WIN) — the packed raw 32-bit layout ───────────────────────
// The original's +0x14/+0x18 slots are 32-bit ARM pointers into the camera and
// screen-state blocks. On a 64-bit host they are kept as 32-bit tokens
// (byte-identical layout, never dereferenced here) and resolved to host
// allocations via the bindable seam below — the same pattern as the
// train_rendobj.h slot tokens. The host owns the H_WIN, the Camera, and the
// screen-state block; it registers the token -> Camera* map at startup.
struct H_WIN {
    float     pad0[5];  // +0x00 (20 bytes) — reserved window state
    uint32_t  camera;   // +0x14 the 32-bit camera-block token
    uint32_t  screen;   // +0x18 the 32-bit screen-state-block token
    int16_t   xoff;     // +0x1c
    int16_t   yoff;     // +0x1e
    int16_t   width;    // +0x20
    int16_t   height;   // +0x22
};
static_assert(sizeof(H_WIN) == 0x24, "H_WIN raw layout is 0x24");
static_assert(offsetof(H_WIN, camera) == 0x14, "camera @ +0x14");
static_assert(offsetof(H_WIN, screen) == 0x18, "screen @ +0x18");
static_assert(offsetof(H_WIN, xoff) == 0x1c, "xoff @ +0x1c");
static_assert(offsetof(H_WIN, yoff) == 0x1e, "yoff @ +0x1e");
static_assert(offsetof(H_WIN, width) == 0x20, "width @ +0x20");
static_assert(offsetof(H_WIN, height) == 0x22, "height @ +0x22");

// ── The screen state block (H_WIN+0x18) ─────────────────────────────────────
// The original's H_WIN+0x18 slot points at this 0xe4-byte block (WinAlloc
// image "WinDefaultScreen": proj = 480.0f, scaleX = 1.0f, scaleY = 0.5f; the
// WinUpdateView decomp confirms the matrices at float 9/0x19/0x29 =
// +0x24/+0x64/+0xa4). WinUpdateView rewrites the three matrices each frame:
struct ScreenState {
    float      proj;       // +0x00  WinSetProjection (image 480.0)
    float      scaleX;     // +0x04  WinAlloc (1.0)
    float      scaleY;     // +0x08  WinAlloc (0.5)
    float      pad[6];     // +0x0c  untouched by the view path
    ALMatrix44 screenProj; // +0x24  M1: WinUpdateView 0x196518-0x19655e
    ALMatrix44 viewToClip; // +0x64  M3: WinUpdateView 0x196566-0x1965c4
    ALMatrix44 windowMat;  // +0xa4  M4: WinUpdateView 0x1965c8-0x196604
};
static_assert(sizeof(ScreenState) == 0xe4, "screen state block layout is 0xe4");
static_assert(offsetof(ScreenState, screenProj) == 0x24, "M1 @ +0x24");
static_assert(offsetof(ScreenState, viewToClip) == 0x64, "M3 @ +0x64");
static_assert(offsetof(ScreenState, windowMat) == 0xa4, "M4 @ +0xa4");

// ── The clip-volume block (original global 0x4ceda4) ────────────────────────
// WinUpdateView reads +0x8..+0x1c (SetWinClipXY 0x196e24 stores +0x8/+0xc —
// its 5-instruction body: vstr s0,[r3,#8], vstr s1,[r3,#0xc], r3 = 0x4ceda4;
// Ghidra's WinDefaultClipVolume symbol sits at 0x4cedac, so its decomp
// offsets _0_/_4_/_8_/_12_/_16_/_20_ are this block's +0x8..+0x1c).
// +0x10..+0x1c are image constants (verified from the binary; no runtime
// writer between reset and this path); +0x8/+0xc image values 250.0/200.0
// are WinInit's SetWinClipXY args:
struct ViewClip {
    float pad0;  // +0x00  WinExitSystem resets to -1.0; never read here
    float pad1;  // +0x04  same
    float clipX; // +0x08  SetWinClipXY arg 0 (image 250.0)
    float clipY; // +0x0c  SetWinClipXY arg 1 (image 200.0)
    float c10;   // +0x10  image constant 0.0
    float c14;   // +0x14  image constant 1000000.0
    float c18;   // +0x18  image constant 0.1
    float c1c;   // +0x1c  image constant 30000.0
};
static_assert(sizeof(ViewClip) == 0x20, "clip block layout is 0x20");
static_assert(offsetof(ViewClip, clipX) == 0x8, "clipX @ +0x8");
static_assert(offsetof(ViewClip, clipY) == 0xc, "clipY @ +0xc");

// ── Seam: the camera-block token -> host Camera* ────────────────────────────
// The host binds the original's 32-bit camera pointer (H_WIN+0x14) to its host
// Camera allocation. A null slot means "unbound"; winSetViewXYZ then no-ops
// (the documented fallback — the window facility is not wired yet).
inline Camera* (*s_winResolveCamera)(uint32_t) = nullptr;
inline Camera* winResolveCamera(uint32_t cameraToken) {
    return s_winResolveCamera ? s_winResolveCamera(cameraToken) : nullptr;
}

// ── Seam: the screen-state-block token -> host ScreenState* ─────────────────
inline ScreenState* (*s_winResolveScreen)(uint32_t) = nullptr;
inline ScreenState* winResolveScreen(uint32_t screenToken) {
    return s_winResolveScreen ? s_winResolveScreen(screenToken) : nullptr;
}

// ── WgpGetWin0 / WgpGetWin (the window-group accessors) ─────────────────────
// The window group (H_WINGROUP, the WinGroup in tdb_render.h) is an array of
// 32-bit sub-window tokens (winArray @ +0x08 — verified by WgpGetWin/WgpGetWin0
// disassembly: `ldr r3, [r0, #0x8]`). WgpGetWin0 returns the first token;
// WgpGetWin returns the i-th. (The original takes the H_WINGROUP*
// token; the port takes the resolved winArray pointer — the L4 emitters
// already hold the resolved WinGroup.)
inline uint32_t wgpGetWin0(const uint32_t* winArray) { return winArray[0]; }
inline uint32_t wgpGetWin(const uint32_t* winArray, int i) { return winArray[i]; }

// ── winMaterializeView (the sceVu0CameraMatrix call of WinUpdateView) ───────
// The RAW-ordered call: math.h's 3rd param (`up`) gets camera.forward
// (camera+0x10, the look direction), and its 4th param (`forward`) gets
// camera.up (camera+0x00, the vertical). This matches the Ghidra argument
// order (r2=camera+0x10, r3=camera+0x00, 001965dc-00196608) — do NOT reorder
// from the semantic labels.
inline void winMaterializeView(Camera& cam) {
    sceVu0CameraMatrix(cam.view, cam.eye, cam.forward, cam.up);
}

// ── winSetClipXY (0x00196e24, 5 insns) ──────────────────────────────────────
// clip[+0x8] = x, clip[+0xc] = y. The dispatcher's init calls it with
// (1024.0, 1024.0); GameViewProc calls it with (fVar14, fVar14) per frame.
inline void winSetClipXY(ViewClip& clip, float x, float y) {
    clip.clipX = x;
    clip.clipY = y;
}

// ── winUpdateView (0x00196420, 148 insns) — the view/projection materializer ─
// The original reads its inputs from globals (the clip block 0x4ceda4, the
// base projection *0x7337a4 — the stored 4x4 identity, the display size
// 0x6c7c74/0x6c7c78); the port takes them as arguments: the host owns that
// state.  `win` is the H_WIN whose +0x14 is the camera token and +0x18 the
// screen block token.
//
// 1. Centering (0x19644e-0x196504): the display and window halves use the
//    x + (x lsr 31) then asr 1 sequence — exactly C++ int division by 2
//    (truncate toward zero) for every int32:
//      finalX = xoff + width/2  - dispW/2
//      finalY = yoff + height/2 - dispH/2
//    offX = (float)finalX + 2048.0, offY = (float)finalY + 2048.0
//    (vcvt to float, then vadd of the 0x45000000 = 2048.0 literal @ 0x196640).
// 2. The clip math (0x19645e-0x1965ec), EXACT op order:
//      inv  = 1.0 / (c1c - c18)                   (vsub, vdiv)
//      cx1  = c18*clipX, cy1 = c18*clipY          (vmul)
//      cx2  = cx1/s0,    cy2 = cy1/s0             (vdiv; s0 = scr.proj)
//      m22  = ((c14 - c10) * inv) * (c1c*c18)     (vsub,vmul,vmul,vmul)
//      m23  = (c1c*c10 fused-vmls c14*c18) * inv  (vmul, vmls, vmul)
// 3. M1 (screen+0x24) = baseProj; M1[0][0] = M1[1][1] = s0; M1[2][3] =
//    M1[3][2] = 1.0; M1[2][2] = M1[3][3] = 0  (0x196518-0x196542).
// 4. M2 (stack sp+0x00) = baseProj; M2[0][0] = scaleX, M2[1][1] = scaleY —
//    the RAW screen values, before their *s0 multiplies (the stores at
//    0x196546/0x19655a precede the multiplies at 0x19657c/0x196580);
//    M2[0][3] = offX, M2[1][3] = offY, M2[2][2] = m22, M2[2][3] = m23.
// 5. M1 = M2 * M1 (sceVu0MulMatrix 4x4, 0x19936c at 0x19655e — dst == b;
//    alias-safe in the port).
// 6. M3 (screen+0x64) = baseProj; M3[0][0] = (c18+c18)/(cx2+cx2);
//    M3[1][1] = (c18+c18)/(cy2+cy2); M3[2][2] = inv*(c1c+c18);
//    M3[2][3] = ((c1c*c18) * -2.0) * inv  (the 0xC0000000 literal is -2.0,
//    vmul @ 0x196598 then vmul inv @ 0x1965b0); M3[3][2] = 1.0; M3[3][3] = 0.
// 7. M4 (screen+0xa4) = baseProj; M4[0][0] = ((sX*s0)*cx2)/c18;
//    M4[1][1] = ((sY*s0)*cy2)/c18; M4[2][2] = (c10-c14)*0.5;
//    M4[2][3] = (c10+c14)*0.5; M4[0][3] = offX; M4[1][3] = offY; M4[3][3] = 1.
// 8. view (camera+0x30) = sceVu0CameraMatrix — winMaterializeView.
// 9. proj   (camera+0x70) = M1 * view   (0x19936c @ 0x196614);
//    screen (camera+0xb0) = M3 * view   (0x19936c @ 0x196618);
//    clip   3x4 (global)   = top 3 rows of M1 * view (0x1994ac @ 0x196624).
inline void winUpdateView(H_WIN& win, const ViewClip& clip,
                          const ALMatrix44& baseProj, ALMatrix& clipMat,
                          int dispW, int dispH) {
    Camera* cam = winResolveCamera(win.camera);
    ScreenState* scr = winResolveScreen(win.screen);
    if (cam == nullptr || scr == nullptr) return;  // unbound seam: no-op

    const float s0 = scr->proj;    // +0x00 (WinSetProjection; image 480.0)
    const float sX = scr->scaleX;  // +0x04 (WinAlloc: 1.0)
    const float sY = scr->scaleY;  // +0x08 (WinAlloc: 0.5)

    // 1. Centering (0x19644e-0x196504).
    const int finalX = win.xoff + win.width / 2 - dispW / 2;
    const int finalY = win.yoff + win.height / 2 - dispH / 2;
    const float offX = (float)finalX + 2048.0f;    // vcvt, then vadd
    const float offY = (float)finalY + 2048.0f;

    // 2. The clip math (0x19645e-0x1965ec) — exact op order.
    const float c10 = clip.c10, c14 = clip.c14, c18 = clip.c18, c1c = clip.c1c;
    const float inv = 1.0f / (c1c - c18);                 // vsub, vdiv
    const float cx1 = c18 * clip.clipX;                   // vmul
    const float cy1 = c18 * clip.clipY;                   // vmul
    const float cx2 = cx1 / s0;                           // vdiv
    const float cy2 = cy1 / s0;                           // vdiv
    const float m22 = ((c14 - c10) * inv) * (c1c * c18);  // vsub,vmul,vmul,vmul
    const float m23 = dgf::vmlaf(-c14, c18, c1c * c10) * inv;   // vmul, vmls, vmul

    // 3. M1 (screen+0x24), built in place as in the original.
    ALMatrix44& M1 = scr->screenProj;
    copyMatrix44(M1, baseProj);
    M1.m[0][0] = s0;
    M1.m[1][1] = s0;
    M1.m[2][3] = 1.0f;
    M1.m[3][2] = 1.0f;
    M1.m[2][2] = 0.0f;
    M1.m[3][3] = 0.0f;

    // 4. M2 (the original's sp+0x00 scratch).
    ALMatrix44 M2;
    copyMatrix44(M2, baseProj);
    M2.m[0][0] = sX;   // raw (before its *s0 — 0x196546 < 0x19657c)
    M2.m[1][1] = sY;   // raw (0x19655a < 0x196580)
    M2.m[0][3] = offX;
    M2.m[1][3] = offY;
    M2.m[2][2] = m22;
    M2.m[2][3] = m23;

    // 5. M1 = M2 * M1 (0x19936c; dst == b — alias-safe).
    mulMatrix44(M1, M2, M1);

    // 6. M3 (screen+0x64).
    ALMatrix44& M3 = scr->viewToClip;
    copyMatrix44(M3, baseProj);
    M3.m[0][0] = (c18 + c18) / (cx2 + cx2);
    M3.m[1][1] = (c18 + c18) / (cy2 + cy2);
    M3.m[2][2] = inv * (c1c + c18);
    M3.m[2][3] = ((c1c * c18) * -2.0f) * inv;   // 0xC0000000 = -2.0 (not -1.0)
    M3.m[3][2] = 1.0f;
    M3.m[3][3] = 0.0f;

    // 7. M4 (screen+0xa4).
    ALMatrix44& M4 = scr->windowMat;
    copyMatrix44(M4, baseProj);
    M4.m[0][0] = ((sX * s0) * cx2) / c18;
    M4.m[1][1] = ((sY * s0) * cy2) / c18;
    M4.m[2][2] = (c10 - c14) * 0.5f;
    M4.m[2][3] = (c10 + c14) * 0.5f;
    M4.m[0][3] = offX;
    M4.m[1][3] = offY;
    M4.m[3][3] = 1.0f;

    // 8-9. view, then the three products.
    winMaterializeView(*cam);
    mulMatrix44(cam->proj, M1, cam->view);
    mulMatrix44(cam->screen, M3, cam->view);
    mulMatrix34of44(clipMat, M1, cam->view);
}

// ── winSetViewXYZ (0x00196724) — the view-basis builder ─────────────────────
// Builds the camera basis (up/forward/eye) from eye/lookAt + the euler angles
// (rx = pitch, ry = yaw, rz = cant), then materializes the view (the
// sceVu0CameraMatrix part of the WinUpdateView the original tail-calls with
// hWin, 001967e8/00196816).
//
// ALIASING: the original's matrix product is d == a (M = B * R stored in
// place at B's location, 001967da-001967e0). math.h's sceVu0MulMatrix
// snapshots b (for d == b) but re-reads a.m[r][0..3] PER COLUMN, so d == a
// would clobber a.m[r][0] before the c=1..3 terms read it. The port computes
// M into a FRESH temp (d != a, d != b) — the per-element FMA order is
// unchanged (same values, same sequence), so the result is byte-exact and
// alias-safe.
// The basis part of WinSetViewXYZ (steps 2-6 of the walk above), seam-free: (up, forward) = (-M.column1, M.column2) of M = B * Rz * Ry * Rx for
// Z = normalize(lookAt - eye). The camera chain of al_camera_chain.h (the AL camera's SetAfterUpdateFunc reads these two vectors and the eye from the H_WIN
// camera block) uses it without the window seams.
inline void winViewBasis(const ALVector& eye, const ALVector& lookAt, float rx, float ry, float rz,
                         ALVector& up, ALVector& forward) {
    // 2. Z = normalize(lookAt - eye) — the y,z,x chained multiply-add order + the reciprocal
    //    multiply (1/len * component), reproduced EXACTLY (00196758-00196792).
    const float dx = lookAt.x - eye.x;
    const float dy = lookAt.y - eye.y;
    const float dz = lookAt.z - eye.z;
    float len2 = dy * dy;                     // vmul seed (y)
    len2 = dgf::vmlaf(dz, dz, len2);                // vmla (z)
    len2 = dgf::vmlaf(dx, dx, len2);                // vmla (x)
    const float inv = 1.0f / std::sqrt(len2); // sqrt (0x199ac0) + vdiv
    ALVector Z{ inv * dx, inv * dy, inv * dz };  // vmul each
    // 3. R = Rz(rz) * Ry(ry) * Rx(rx) (each sceVu0RotMatrix* left-multiplies,
    //    in place, 001967a2-001967c6).
    ALMatrix R;
    sceVu0UnitMatrix(R);
    sceVu0RotMatrixX(rx, R, R);
    sceVu0RotMatrixY(ry, R, R);
    sceVu0RotMatrixZ(rz, R, R);
    // 4. B = ZVectorToMatrix(Z)  (col2 = Z, col0 = normalize(Z x (0,-1,0)),
    //    col1 = col2 x col0 — 001967d6, the original re-reads Z from
    //    camera+0x10; the value is the Z just stored).
    ALMatrix B;
    zVectorToMatrix(Z, B);
    // 5. M = B * R (into a fresh temp — alias-safe, op order unchanged).
    ALMatrix M;
    sceVu0MulMatrix(M, B, R);
    // 6. The basis: up (camera+0x00) = -M.column1, forward (camera+0x10) =
    //    M.column2 (001967e4-00196812).
    up.x = -M.m[0][1]; up.y = -M.m[1][1]; up.z = -M.m[2][1];
    forward.x = M.m[0][2]; forward.y = M.m[1][2]; forward.z = M.m[2][2];
}

// The basis part of WinSetView 0x196644 (the two-point view of the exterior and the special views), seam-free: forward = Z = normalize(lookAt - eye) stored raw
// (camera+0x10, the reciprocal-multiply form under the `len > 0` guard), up = -M.column1 of M = ZVectorToMatrix(Z) * RotZ(roll) (camera+0x00). Same steps as winSetView below
// (which keeps the window seams); the camera chain of al_camera_chain.h uses this one.
inline void winViewBasisTwoPoint(const ALVector& eye, const ALVector& lookAt, float roll, ALVector& up, ALVector& forward) {
    const float dx = lookAt.x - eye.x;
    const float dy = lookAt.y - eye.y;
    const float dz = lookAt.z - eye.z;
    float len2 = dy * dy;                     // vmul seed (y)
    len2 = dgf::vmlaf(dz, dz, len2);          // vmla (z)
    len2 = dgf::vmlaf(dx, dx, len2);          // vmla (x)
    const float len = std::sqrt(len2);        // sqrt (0x199ac0)
    float inv = 0.0f;
    if (len > 0.0f) inv = 1.0f / len;         // the vdiv under the gt guard
    forward = ALVector{inv * dx, inv * dy, inv * dz};
    ALMatrix R;
    sceVu0UnitMatrix(R);
    sceVu0RotMatrixZ(roll, R, R);
    ALMatrix B;
    zVectorToMatrix(forward, B);
    ALMatrix M;
    sceVu0MulMatrix(M, B, R);
    up.x = -M.m[0][1]; up.y = -M.m[1][1]; up.z = -M.m[2][1];
}

inline void winSetViewXYZ(H_WIN& win, const ALVector& eye, const ALVector& lookAt,
                          float rx, float ry, float rz) {
    Camera* cam = winResolveCamera(win.camera);
    if (cam == nullptr) return;  // unbound camera token: documented no-op
    // 1. The eye (camera+0x20).
    cam->eye = eye;
    // 2-6. The basis (winViewBasis above): up (camera+0x00), forward (camera+0x10).
    winViewBasis(eye, lookAt, rx, ry, rz, cam->up, cam->forward);
    // 7. The original tail-calls WinUpdateView(hWin) (00196816). The view
    //    materializer is inlined here; the host follows with winUpdateView
    //    (this file) for the proj (camera+0x70) + screen (camera+0xb0)
    //    matrices + the clip matrix.
    winMaterializeView(*cam);
}

// ── winSetView (0x00196644) — the two-point view-basis builder ─────────────
// args: r0 = hWin, r1 = eye*, r2 = lookAt*, s0 = roll (radians).
// The WinSetViewXYZ variant with rx = ry = 0 — the roll is the ONLY rotation
// (R = RotZ(roll), in place, d == s), and the stored forward is the raw
// normalized look direction (NOT overwritten by M.column2 — provably
// identical: RotZ leaves e2 fixed, so M.column2 == Z exactly).
//
//     r4 = hWin+0x14 (the camera)                              00196648
//     1. camera.eye = eye (x @ +0x20, y @ +0x24, z @ +0x28)    00196656-6e
//     2. Z = normalize(lookAt - eye):                          00196678-001966b6
//          len2 = dy*dy (vmul seed, y)                         00196678
//          len2 = fma(dz, dz, len2) (vmla, z)                  00196684
//          len2 = fma(dx, dx, len2) (vmla, x)                  00196690
//          len = sqrt(len2) (bl 0x199ac0)                      00196694
//          IF len > 0.0 (vcmpe/vmrs/ittt gt):                  00196698-001966b6
//              inv = 1.0 / len (0x3F800000 literal, vdiv)      001966a4-a8
//              Z = (inv*dx, inv*dy, inv*dz) (vmul each)        001966ac-b6
//          (the guard is VALUE-irrelevant: len == 0 implies dx = dy =
//          dz = 0, so the unconditional stores at 001966ba-c2 write the same
//          zeros either way — the port keeps the guard to mirror the vdiv)
//     3. camera.forward = Z                                    001966ba-001966c2
//     4. M1 = RotZ(roll) in place at sp+0x00                   0019669c/001966d2
//          (UnitMatrix 0x199254, then RotZ 0x199574 with s0 = roll)
//     5. M2 = ZVectorToMatrix(camera+0x10, sp+0x30)            001966d8-001966e2
//          (the UnitMatrix(sp+0x30) at 001966d8 is redundant — M2 is fully
//          overwritten; the original re-reads Z from camera+0x10)
//     6. M2 = M2 * M1: sceVu0MulMatrix(dst=sp+0x30, a=sp+0x30,
//        b=sp+0x00) — d == a (in place)                        001966e8-001966ec
//        (the original is d==a-safe — it pre-loads each a-row before the
//        row's store; the port computes into a FRESH temp, byte-exact, as
//        in winSetViewXYZ above)
//     7. camera.up = -M2.column1 = -M2.m[0][1], -M2.m[1][1],
//          -M2.m[2][1] (loaded sp+0x34/0x44/0x54, vneg, stored
//          +0x00/+0x04/+0x08)                                  001966f0-00196712
//          camera.forward is NOT rewritten (the raw Z stands)
//     8. WinUpdateView(hWin)  (r0 = r5, 00196716)              tail-call
//
// The host follows with winUpdateView (this file) for the proj/screen/clip
// matrices, as with winSetViewXYZ.
inline void winSetView(H_WIN& win, const ALVector& eye, const ALVector& lookAt,
                       float roll) {
    Camera* cam = winResolveCamera(win.camera);
    if (cam == nullptr) return;  // unbound camera token: documented no-op
    // 1. The eye (camera+0x20).
    cam->eye = eye;
    // 2. Z = normalize(lookAt - eye) — the y,z,x FMA order + the reciprocal
    //    multiply (1/len * component), reproduced EXACTLY (00196678-001966b6).
    const float dx = lookAt.x - eye.x;
    const float dy = lookAt.y - eye.y;
    const float dz = lookAt.z - eye.z;
    float len2 = dy * dy;                     // vmul seed (y)
    len2 = dgf::vmlaf(dz, dz, len2);                // vmla (z)
    len2 = dgf::vmlaf(dx, dx, len2);                // vmla (x)
    const float len = std::sqrt(len2);        // sqrt (0x199ac0)
    float inv = 0.0f;
    if (len > 0.0f) inv = 1.0f / len;         // the vdiv under the gt guard
    ALVector Z{ inv * dx, inv * dy, inv * dz };  // vmul each
    cam->forward = Z;                         // camera+0x10
    // 3. R = RotZ(roll) (in place, 0019669c/001966d2).
    ALMatrix R;
    sceVu0UnitMatrix(R);
    sceVu0RotMatrixZ(roll, R, R);
    // 4. B = ZVectorToMatrix(camera+0x10) — the original re-reads Z from
    //    the camera (the value is the Z just stored).
    ALMatrix B;
    zVectorToMatrix(cam->forward, B);
    // 5. M = B * R (into a fresh temp — d==a in the original, alias-safe
    //    there via per-row pre-loads; the fresh temp is byte-exact here).
    ALMatrix M;
    sceVu0MulMatrix(M, B, R);
    // 6. camera.up = -M.column1 (001966f0-00196712); forward stands.
    cam->up.x = -M.m[0][1]; cam->up.y = -M.m[1][1]; cam->up.z = -M.m[2][1];
    // 7. The original tail-calls WinUpdateView(hWin) (00196716); the view
    //    materializer is inlined here, the host follows with winUpdateView.
    winMaterializeView(*cam);
}

// ── winSetAspect (0x00195d04, 4 insns) — the screen-scale setter ───────────
//   r3 = hWin+0x18 (the screen state block)                        00195d04
//   screen[+4] = s0 (scaleX), screen[+8] = s1 (scaleY)             00195d06-0a
// Nothing else — the RAW screen values winUpdateView step 4 applies to
// M2[0][0]/M2[1][1] (before their *s0 multiplies).
inline void winSetAspect(H_WIN& win, float scaleX, float scaleY) {
    ScreenState* scr = winResolveScreen(win.screen);
    if (scr == nullptr) return;  // unbound screen token: documented no-op
    scr->scaleX = scaleX;
    scr->scaleY = scaleY;
}

}  // namespace gfx
}  // namespace dgf
