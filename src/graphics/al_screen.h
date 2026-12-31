// src/graphics/al_screen.h — ALScreenImp (the AL framework screen object) + the
// screen process-globals, the 64-bit re-implementation of the original's screen
// management state.
//
// Source of truth: Ghidra program `dgf` — `DALScreenExecCommand` @ 0x198b34
// (the consumer that drives every state transition here) and the AL facts it
// confirms:
//   * a screen's ID is its +0x4a word (lazy-init via vtable[0] when 0);
//   * `ALScreenImp::_Factory` vtable[3] (+0xc) creates a screen;
//   * `ALCameraImp::Create` / `ALLightImp::Create` allocate camera/light IDs
//     (their +0x8 word, lazy-init);
//   * `ALScreenImp::SetReleaseCamera(screen, camera)` attaches a camera;
//   * `ALScreenImp::SetUseDrawBind(screen, bool)` / `SetDrawBindColor` /
//     `SetDrawBindTranslation` set the screen's draw-bind state;
//   * process-globals: `_DefaultScreen`, `_Factory`, `CameraList` (an
//     ALArrayBaseImp of camera IDs), `ALDMapScreen`, `LightColor` (4 floats),
//     `CAMERA_FOV`, and the function-local static translation vector
//     (`DALScreenExecCommand()::v`, 4 floats).
//
// 64-bit re-implementation: the screens/cameras/lights are real objects in a
// process-global registry (the original's imp indirection is re-abstracted);
// the deep engine calls (attach camera, camera setup/projection/update,
// matrix Assign34, euler, node Draw, screen destroy, camera list find/remove,
// light position read) are seams the host binds (the test records them).
#pragma once

#include <cstdint>
#include <vector>

namespace dgf {
namespace gfx {
namespace al {

// The screen object (the original's ALScreenImp / ALScreenImpGLES).
struct ALScreenImp {
    uint32_t  id = 0;                    // the +0x4a screen ID
    bool      useDrawBind = false;       // SetUseDrawBind
    float     drawBindColor[4] = {0, 0, 0, 0};       // SetDrawBindColor
    float     drawBindTranslation[4] = {0, 0, 0, 0}; // SetDrawBindTranslation
    uint32_t  attachedNode = 0;          // the +0x84 node (draw on/off)
    uint32_t  cameraId = 0;              // the attached camera
    uint32_t  lightIds[4] = {0, 0, 0, 0}; // the 4 lights
    uint32_t  updaterIds[4] = {0, 0, 0, 0}; // the 4 updaters

    void setUseDrawBind(bool b) { useDrawBind = b; }
    void setDrawBindColor(const float c[4]) { for (int i = 0; i < 4; ++i) drawBindColor[i] = c[i]; }
    void setDrawBindTranslation(const float t[4]) { for (int i = 0; i < 4; ++i) drawBindTranslation[i] = t[i]; }
};

// ── The registry + process-globals ──────────────────────────────────────────
// Screens, cameras, and lights are real objects/IDs in a process-global
// registry (the original's imp indirection, re-abstracted 64-bit).
inline std::vector<ALScreenImp>& screenRegistry() {
    static std::vector<ALScreenImp> r;
    return r;
}
inline ALScreenImp* screenById(uint32_t id) {
    for (auto& s : screenRegistry())
        if (s.id == id) return &s;
    return nullptr;
}
// Allocate a new screen (the original's _Factory vtable[3]); returns its ID.
inline uint32_t createScreen(uint32_t arg) {
    (void)arg;
    ALScreenImp s;
    s.id = (uint32_t)screenRegistry().size() + 1000;
    screenRegistry().push_back(s);
    return s.id;
}
// Allocate a new camera / light ID (the original's Create; the +0x8 word).
inline uint32_t nextCameraId() { static uint32_t n = 5000; return ++n; }
inline uint32_t nextLightId() { static uint32_t n = 9000; return ++n; }

// Process-globals.
inline ALScreenImp* defaultScreen() {
    static ALScreenImp s;
    if (s.id == 0) s.id = 1;
    return &s;
}
inline std::vector<uint32_t>& cameraList() { static std::vector<uint32_t> l; return l; }
inline float& cameraFOV() { static float f = 0.0f; return f; }
inline float& lightColor(int i) { static float c[4] = {0, 0, 0, 0}; return c[i]; }
inline ALScreenImp*& dMapScreen() { static ALScreenImp* s = nullptr; return s; }
// The function-local static translation vector (DALScreenExecCommand()::v).
inline float& staticTranslation(int i) {
    static float v[4] = {0, 0, 0, 0};
    return v[i];
}
// The per-frame "before hierarchy calc" is ALSystemImp (al_system.h).

// Test/host seam: reset every screen/camera/light global (between cases).
inline void resetScreenGlobals() {
    screenRegistry().clear();
    cameraList().clear();
    dMapScreen() = nullptr;
    for (int i = 0; i < 4; ++i) lightColor(i) = 0.0f;
    for (int i = 0; i < 4; ++i) staticTranslation(i) = 0.0f;
}

// ── Deep engine-call seams (the host binds; the test records) ───────────────
inline void (*s_setReleaseCamera)(uint32_t screenId, uint32_t cameraId) = nullptr;
inline void (*s_cameraSetup)(uint32_t cameraId, uint32_t arg) = nullptr;   // vtable+0x40
inline void (*s_nodeSetScreen)(uint32_t node, uint32_t screenId) = nullptr;
inline void (*s_cameraAddToList)(uint32_t cameraId) = nullptr;
inline void (*s_cameraSetProj)(uint32_t cameraId) = nullptr;              // vtable+0x21c
inline void (*s_cameraUpdate)(uint32_t cameraId, int arg) = nullptr;      // vtable+0x214
inline void (*s_matrixAssign34)(uint32_t dst, uint32_t src) = nullptr;    // ALMatrixImp::Assign34
inline void (*s_cameraSetEuler)(uint32_t cameraId, float x, float y, float z) = nullptr;
inline void (*s_screenSetZoom)(uint32_t screenId, float zoom) = nullptr;  // vtable+0x2c
inline void (*s_screenSetFlag)(uint32_t screenId, uint32_t flag, int which) = nullptr; // +0x8c/+0x90
inline int  (*s_cameraFind)(uint32_t cameraId) = nullptr;                 // ALPointerArrayBaseImp::Find
inline void (*s_cameraRemoveAt)(int index) = nullptr;                     // ALArrayBaseImp::Remove
inline void (*s_screenDestroy)(uint32_t screenId) = nullptr;              // vtable+8
inline void (*s_nodeDraw)(uint32_t node, int flag) = nullptr;             // vtable+0x140
inline void (*s_lightReadPos)(uint32_t lightId, float out[4]) = nullptr;  // vtable+0x1ac

}  // namespace al
}  // namespace gfx
}  // namespace dgf
