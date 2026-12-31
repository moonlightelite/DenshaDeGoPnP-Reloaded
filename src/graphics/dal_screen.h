// src/graphics/dal_screen.h — DALScreenAdd + DALScreenExecCommand (the screen
// command queue + its consumer), the 64-bit re-implementation of the
// original's screen-management command path.
//
// Source of truth: Ghidra program `dgf` — `DALScreenAdd` @ 0x19a5c0 (the
// `std::vector<DALScreenCommand>::emplace_back` append; the command is 204
// bytes = 0xcc in the original's 32-bit layout) and `DALScreenExecCommand` @
// 0x198b34 (the 8-case consumer that drives the screen lifecycle).
//
// 64-bit re-implementation: the command's pointer fields are widened to
// uintptr_t (the reimplementation's width; draw_family.h precedent) because
// the consumer DEREFERENCES them (it stores the created screen/camera/light
// IDs through them and reads the screens they name). The field SET and the
// state transitions are byte-exact (the observable output); the internal 32-bit
// layout is not preserved (the reimplementation's width).
//
// THE 8 CASES (opcode), per the decompile:
//   0 = create:   new screen (Factory) -> *outScreenSlot; new camera ->
//                  *cameraSlot (SetReleaseCamera + add to CameraList +
//                  projection + update); 4 new lights -> *lightSlots[k];
//                  zoom/flags via seams; camera matrix Assign34.
//   1 = destroy:  remove the screen's camera from CameraList; destroy the 4
//                  updaters (if use-count 0); clear ALDMapScreen if it is this
//                  screen; screen->destroy.
//   2 = euler:    set the camera's euler + update + matrix Assign34.
//   3 = bind on:  SetUseDrawBind(screen, true); ALDMapScreen = screen.
//   4 = light:    compute the min light colour (weighted x*0.2+y*0.4+z*0.1)
//                  over the 3 lights -> LightColor; conditionally
//                  SetDrawBindColor(ALDMapScreen, min).
//   5 = translate: SetDrawBindTranslation(ALDMapScreen, translation).
//   6 = node on:  ALDMapScreen->attachedNode Draw(flag=1).
//   7 = node off: ALDMapScreen->attachedNode Draw(flag=0).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

 #include "al_screen.h"
 #include "al_updater.h"
 #include "al_system.h"
#include "train_seams.h"  // s_convTextureUse16 + BindConvTextureUse16 (the shared train seam)

namespace dgf {
namespace gfx {

// ── The screen command (64-bit re-implementation of the original's 204-byte) ─
// Pointer fields widened to uintptr_t (the consumer dereferences them).
struct DALScreenCommand {
    uintptr_t outScreenSlot;  // case 0: ptr to the uint32_t screen-ID storage
    uintptr_t cameraSlot;     // case 0/2: ptr to the uint32_t camera-ID storage
    uint32_t  screen2Id;      // case 1: the screen ID to destroy
    uint32_t  cameraArg;      // case 0: the camera setup arg
    uintptr_t matrixPtr;      // case 0/2: the Assign34 dst
    uint32_t  opcode;         // the case (0..7)
    float     translation[4]; // case 5: the draw-bind translation
    float     euler[3];       // case 2: the camera euler angles
    float     zoom;           // case 0: (0x80 - it) -> the zoom
    uint8_t   flag1;          // case 0 (vtable+0x8c)
    uint8_t   flag2;          // case 0 (vtable+0x90)
    uint8_t   _pad[2];
    uintptr_t lightSlots[4];  // case 0: ptrs to the uint32_t light-ID storage
    uintptr_t updaters[4];    // case 1: ptrs to an al::ALUpdaterImp*
    float     light4Pos[4];   // case 4: the 4th light position
    float     lightPos[12];   // case 4: the 3 light positions (3x4)
};
static_assert(offsetof(DALScreenCommand, opcode) % 4 == 0, "opcode 4-aligned");

// ── The command queue (the original's ScreenCommandList) ────────────────────
inline std::vector<DALScreenCommand>& screenCommandList() {
    static std::vector<DALScreenCommand> l;
    return l;
}
inline void DALScreenAdd(const DALScreenCommand& cmd) { screenCommandList().push_back(cmd); }
inline void clearScreenCommands() { screenCommandList().clear(); }
inline size_t screenCommandCount() { return screenCommandList().size(); }

// ── The case-4 gate seams ────────────────────────────────────────────────────
// ALTextureImp::ConvTextureUse16 (the original's global flag) is the shared train
// seam s_convTextureUse16 (train_seams.h) — referenced here, NOT redefined. The
// game status (whose +0x354 word is the render mode) is s_getGameStatus in
// al_system.h (shared with dal_sound). The host binds the real ones; the test
// binds fixtures.


// ── DALScreenExecCommand (0x198b34) — the byte-exact port ───────────────────
// Walks the command list in submission order, dispatching each case, then
// clears the list (the original's frame-boundary reset).
inline void DALScreenExecCommand() {
    auto& list = screenCommandList();
    for (auto& c : list) {
        switch (c.opcode) {
        case 0: {
            // New screen (the original's _Factory vtable[3]).
            const uint32_t screenId = al::createScreen(c.cameraArg);
            if (c.outScreenSlot) *(uint32_t*)c.outScreenSlot = screenId;
            if (auto* s = al::screenById(screenId)) s->cameraId = 0;
            // Zoom (vtable+0x2c) = (0x80 - zoom) * 0x1000.
            const float zoom = (float)((0x80 - (int32_t)c.zoom) * 0x1000);
            if (al::s_screenSetZoom) al::s_screenSetZoom(screenId, zoom);
            if (al::s_screenSetFlag) {
                al::s_screenSetFlag(screenId, c.flag1, 0);
                al::s_screenSetFlag(screenId, c.flag2, 1);
            }
            // New camera -> *cameraSlot; attach + add to the list.
            const uint32_t camId = al::nextCameraId();
            if (c.cameraSlot) *(uint32_t*)c.cameraSlot = camId;
            if (al::s_setReleaseCamera) al::s_setReleaseCamera(screenId, camId);
            if (auto* s = al::screenById(screenId)) s->cameraId = camId;
            if (al::s_cameraSetup) al::s_cameraSetup(camId, c.cameraArg);
            if (al::s_nodeSetScreen) al::s_nodeSetScreen(camId, screenId);
            if (al::s_cameraAddToList) al::s_cameraAddToList(camId);
            al::cameraList().push_back(camId);
            if (al::s_cameraSetProj) al::s_cameraSetProj(camId);
            if (al::s_cameraUpdate) al::s_cameraUpdate(camId, 1);
            // 4 new lights -> *lightSlots[k].
            if (auto* s = al::screenById(screenId)) {
                for (int k = 0; k < 4; ++k) {
                    const uint32_t lightId = al::nextLightId();
                    if (c.lightSlots[k]) *(uint32_t*)c.lightSlots[k] = lightId;
                    s->lightIds[k] = lightId;
                }
            }
            // Camera matrix -> c.matrixPtr (Assign34).
            if (al::s_matrixAssign34)
                al::s_matrixAssign34(c.matrixPtr, camId + 0xfc);
            break;
        }
        case 1: {
            // Remove the screen's camera from the list.
            if (auto* s = al::screenById(c.screen2Id)) {
                if (s->cameraId && al::s_cameraFind) {
                    const int idx = al::s_cameraFind(s->cameraId);
                    if (idx != -1 && al::s_cameraRemoveAt) al::s_cameraRemoveAt(idx);
                }
            }
            // Destroy the 4 updaters (if their use-count is 0). The original's
            // node+4 indirection is re-abstracted: an imp pointer is stored at
            // c.updaters[k].
            for (int k = 0; k < 4; ++k) {
                if (c.updaters[k]) {
                    al::ALUpdaterImp* imp = *(al::ALUpdaterImp**)c.updaters[k];
                    if (imp && imp->canDestroy()) imp->destroy();
                }
            }
            // Clear ALDMapScreen if it is this screen.
            if (c.screen2Id && al::dMapScreen() == al::screenById(c.screen2Id))
                al::dMapScreen() = nullptr;
            // screen->destroy (vtable+8).
            if (c.screen2Id && al::s_screenDestroy) al::s_screenDestroy(c.screen2Id);
            break;
        }
        case 2: {
            // Set the camera's euler + update + matrix Assign34.
            if (c.cameraSlot) {
                const uint32_t camId = *(uint32_t*)c.cameraSlot;
                if (al::s_cameraSetEuler)
                    al::s_cameraSetEuler(camId, c.euler[0], c.euler[1], c.euler[2]);
                if (al::s_cameraUpdate) al::s_cameraUpdate(camId, 1);
            }
            if (al::s_matrixAssign34 && c.cameraSlot)
                al::s_matrixAssign34(c.matrixPtr, *(uint32_t*)c.cameraSlot + 0xfc);
            break;
        }
        case 3: {
            // SetUseDrawBind(screen, true); ALDMapScreen = screen.
            if (c.outScreenSlot) {
                const uint32_t screenId = *(uint32_t*)c.outScreenSlot;
                if (auto* s = al::screenById(screenId)) s->setUseDrawBind(true);
                al::dMapScreen() = al::screenById(screenId);
            }
            break;
        }
        case 4: {
            // Compute the min light colour (weighted) over the 3 lights.
            float min[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            float best = 0.0f;  // the original's local_48 (starts 0.0)
            for (int k = 0; k < 3; ++k) {
                float pos[4] = {c.lightPos[k * 4 + 0], c.lightPos[k * 4 + 1],
                                c.lightPos[k * 4 + 2], c.lightPos[k * 4 + 3]};
                if (c.lightSlots[k] && al::s_lightReadPos) {
                    const uint32_t lightId = *(uint32_t*)c.lightSlots[k];
                    al::s_lightReadPos(lightId, pos);
                }
                const float w = pos[0] * 0.2f + pos[1] * 0.4f + pos[2] * 0.1f;
                if (best < w) {
                    best = w;
                    for (int i = 0; i < 4; ++i) min[i] = pos[i];
                }
            }
            // The 4th light (vtable+0x1ac reads light4Pos).
            if (c.lightSlots[3] && al::s_lightReadPos)
                al::s_lightReadPos(*(uint32_t*)c.lightSlots[3], c.light4Pos);
            // Store the min in LightColor.
            for (int i = 0; i < 4; ++i) al::lightColor(i) = min[i];
            // Conditionally SetDrawBindColor(ALDMapScreen, min).
            const bool gate =
                (s_convTextureUse16 ? s_convTextureUse16() : false) &&
                (s_getGameStatus ? s_getGameStatus() : nullptr) &&
                (s_getGameStatus && *(int*)((char*)s_getGameStatus() + 0x354) != 3) &&
                (al::dMapScreen() != nullptr);
            if (gate) al::dMapScreen()->setDrawBindColor(min);
            break;
        }
        case 5: {
            // SetDrawBindTranslation(ALDMapScreen, translation).
            if (al::dMapScreen() != nullptr) al::dMapScreen()->setDrawBindTranslation(c.translation);
            break;
        }
        case 6: {
            // ALDMapScreen->attachedNode Draw(flag=1).
            if (al::dMapScreen() != nullptr) {
                const uint32_t node = al::dMapScreen()->attachedNode;
                if (al::s_nodeDraw) al::s_nodeDraw(node, 1);
            }
            break;
        }
        case 7: {
            // ALDMapScreen->attachedNode Draw(flag=0).
            if (al::dMapScreen() != nullptr) {
                const uint32_t node = al::dMapScreen()->attachedNode;
                if (al::s_nodeDraw) al::s_nodeDraw(node, 0);
            }
            break;
        }
        }
    }
    list.clear();  // the frame-boundary reset
}

}  // namespace gfx
}  // namespace dgf
