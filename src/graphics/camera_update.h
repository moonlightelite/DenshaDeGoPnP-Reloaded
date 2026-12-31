// src/graphics/camera_update.h — the SetAfterUpdateFunc camera-update prologue.
//
// Source of truth: Ghidra program `dgf` (ARM / little / 32 / v8, image base
// 0x8000) — `SetAfterUpdateFunc` @ 0x19e74c, the per-frame before-hierarchy-
// calc dispatcher (installed by DALInit, see al_system.h). The dispatcher is
//   [camera-update prologue: walk the CameraList, update each camera]
//   + [the 6 DAL exec commands].
// The 6 DAL exec commands (0x19e8ae-0x19e8c2: DALUpdater/Prim/Sprite/Model/
// Object/ScreenExecCommand) are the consumer dispatch al_system.h's
// `dalBeforeHierarchyCalc` already ports, so they are NOT repeated here. This
// file ports the CAMERA-UPDATE PROLOGUE (113 instructions, 0x19e74c-0x19e8aa):
// the while-loop that walks the camera list (count-1 down to 0) and, per
// camera, the SetProj + the Z-axis/quat rebuild + the vecObj position copy +
// the flags + the movement-driven hide/show decision, plus the post-loop
// hideCnt decrement.
//
// -- The globals the prologue reads/writes (32-bit addresses) ---------------
//   CameraList (r7 = 0x6c008b60 global; the array fields live at):
//     +0xc8 (0x6c008c28) base           -> array of camera-node pointers
//     +0xcc (0x6c008c2c) stride         -> byte offset between entries
//     +0xd0 (0x6c008c30) count          -> loop runs i = count-1 .. 0
//     +0xd8 (0x6c008c38) setProjIntArg  -> the SetProj int arg (r1)
//   DrawFrame   0x6100e4f4  current frame counter (read; written to hideFrame
//                           in the moved path)
//   hideFrame   0x6c00bdf8  = *(0x6c00be48 - 0x50); the last frame a camera
//                           moved (set in the moved path). The stationary path
//                           tests hideFrame+1 < DrawFrame.
//   hideCnt     0x6c00bdc4  = *(0x6c00be48 - 0x54); decremented once per frame
//                           (the post-loop, clamped at 0).
//   counter     0x6d0055dc  the SetProj-arg selector: >1 -> 0.9f, else 5.0f.
//   ConvTextureUse16 0x73005954  the moved-path nodeDraw gate (0 -> no hide).
//
// -- The per-camera object graph (a camera node) ----------------------------
//   node (r5) = *(base + stride*i); imp = node+0x04.
//   imp+0x00  vtable        SetProj@0x21c, nodeDraw(ShowHide)@0x140
//   imp+0x0c  block         CameraBlock: up@+0x00, forward@+0x10, position@+0x20
//                           (each a 3-float vector, 16-byte stride in the
//                           32-bit layout)
//   imp+0x54  vec           al::ALVector (the position vecObj): data@+0xc,
//                           linked@+0x24, flags@+0x30, vtable@+0x0
//   imp+0x70  modelMat      the draw-gate owner; the prologue reads the ushort
//                           at +0x10 (bit 15 clear = show).
//
// -- The per-camera behaviour (instruction order) ----------------------------
//   1. SetProj (imp vtable[0x21c]): args (imp, setProjIntArg, 1.0f,
//      (counter>1 ? 0.9f : 5.0f), 600.0f). [seam]
//   2. Negate (0x282468): Zvec = -(block->forward). [real]
//   3. ZVectorToMatrix3 (0x199894): col2 = normalize(Zvec);
//      col0 = normalize(crossProduct(Zvec, block->up)); col1 = crossProduct(
//      col2, col0). [real]
//   4. QuatAssign (0x29704c): quat = the rotation quaternion of the matrix.
//      [real]
//   5. Read OLD position = vec->data (BEFORE the copy; used by step 10).
//   6. VectorAssign (0x281c3c): vec->data = block->position. [real]
//   7. If !(vec->flags & 0x1): vecObj->Invalidate() (vtable[0x10]); then
//      re-read vec->flags (Invalidate may modify them). [seam + real]
//   8. vec->flags |= 0x21; vec->linked->flags: set bit 0x40. [real]
//   9. SetQuat (0x2554bc): imp's quat = the computed quat. [seam]
//   10. moved = any(|oldPos - newPos| >= 1.0). [real]
//   11. If moved: hideFrame = DrawFrame; if ConvTextureUse16 != 0 and
//       GetScreen(node)+4+0x88 != 1 -> nodeDraw(0) (hide). [seams + real]
//   12. Else (stationary): if hideFrame+1 < DrawFrame and the modelMat
//       draw-gate ushort's bit 15 is clear -> nodeDraw(1) (show). hideFrame is
//       NOT updated here. [seams + real]
//   Post-loop: hideCnt = max(0, hideCnt-1). [real]
//
// 64-bit re-implementation: the camera list, the frame counters, and the deep
// engine calls (SetProj / Invalidate / GetScreen / nodeDraw / SetQuat) are
// bindable seams; the math (Negate / ZVectorToMatrix3 / QuatAssign /
// VectorAssign / the movement comparison) is real. Preserve BEHAVIOUR, not the
// 32-bit layout.
#pragma once

#include "al_node.h"  // al::ALVector (the vecObj)
#include "math.h"     // ALVector/ALMatrix/ALQuat + the L4 math (math namespace)

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dgf {
namespace gfx {
// The math L4 types (ALVector {x,y,z}, ALMatrix, ALQuat) live in dgf::gfx.
// al::ALVector (the vecObj, data/linked/flags/vtable) is a DIFFERENT type.

// The camera's 16-byte-stride vector (the original's layout: 3 floats + a
// 4-byte pad). The camera block (imp+0xc) is three of these: up@+0x00,
// forward@+0x10, position@+0x20 (each 16 bytes, so the block is 48 bytes).
struct CamVec {
    float data[3];
    float _pad;
};
static_assert(sizeof(CamVec) == 16, "CamVec is 3 floats + a 4-byte pad (16 bytes)");

// The camera's up/forward/position block (imp+0xc; 48 bytes in the 32-bit
// layout: up@+0x00, forward@+0x10, position@+0x20). The prologue negates
// forward -> the Z axis, uses up as the ZVectorToMatrix ref, and copies
// position into the vecObj.
struct CameraBlock {
    CamVec up;       // +0x00 (the ref for the column-0 cross)
    CamVec forward;  // +0x10 (negated -> the Z vector)
    CamVec position; // +0x20 (copied into vec->data)
};
static_assert(offsetof(CameraBlock, up) == 0x00, "up @+0x00");
static_assert(offsetof(CameraBlock, forward) == 0x10, "forward @+0x10");
static_assert(offsetof(CameraBlock, position) == 0x20, "position @+0x20");

// The camera imp's model-mat object (imp+0x70). The prologue reads the ushort
// at +0x10 as the show-gate (bit 15 clear = show).
struct CameraModelMat {
    uint16_t drawGate;  // the original's *(modelMat+0x10)
};

// The camera imp (a camera node imp; shares the +0x54 vecObj and +0x70
// modelMat with the model-node imp, but has the camera block at +0xc and the
// camera vtable slots SetProj@0x21c / nodeDraw@0x140).
struct CameraImp {
    const void*     vtable;     // @0x00 (SetProj@0x21c, nodeDraw@0x140)
    CameraBlock*    block;      // @0xc
    al::ALVector*   vec;        // @0x54 (the position vecObj)
    CameraModelMat* modelMat;   // @0x70 (the draw-gate owner)
};

// The camera node (a camera list entry; imp @+0x04).
struct CameraNode {
    CameraImp* imp;  // @0x04
};

// The camera list (the original's ALArrayBaseImp of camera IDs; the array
// fields are at +0xc8/+0xcc/+0xd0/+0xd8 in the 0x6c8b60 global -> absolute
// base@0x6c8c28, stride@0x6c8c2c, count@0x6c8c30, setProjIntArg@0x6c8c38; the
// port models them by field name, not the 32-bit offsets). `base` points at
// the array of camera-node pointers; `stride` is the BYTE offset between
// entries (a plain pointer array -> stride = sizeof(CameraNode*)).
struct CameraList {
    const CameraNode** base;         // the array base pointer
    int32_t            stride;       // bytes between entries
    int32_t            count;        // the loop count
    int32_t            setProjIntArg;// the SetProj int arg
};

// The screen object the prologue's GetScreen (0x251ec4) returns; the prologue
// reads the +0x88 word on the screen imp (screen+4) as the "skip the hide"
// gate (== 1 -> skip nodeDraw(0)).
struct CamScreen {
    int32_t impFlag0x88;  // the original's *(screen+4+0x88)
};

// ── Deep engine-call seams (the host binds; the test records) ───────────────
// imp->vtable[0x21c](imp, setProjIntArg, 1.0f, (counter>1 ? 0.9f : 5.0f),
// 600.0f).
inline void (*s_camSetProj)(const CameraNode* node, int intArg,
                            float f0, float f1, float f2) = nullptr;
// vecObj->vtable[0x10]() (Invalidate; called when the vecObj flags bit 0 is
// CLEAR before the |0x21 update).
inline void (*s_camInvalidate)(const CameraNode* node) = nullptr;
// ALNode::GetScreen(node) 0x251ec4 -> the screen (its +0x88 gate is read).
inline CamScreen* (*s_camGetScreen)(const CameraNode* node) = nullptr;
// imp->vtable[0x140](imp, flag): flag 0 = hide (moved path), 1 = show
// (stationary path).
inline void (*s_camNodeDraw)(const CameraNode* node, int flag) = nullptr;
// ALNodeImp::SetQuat(imp, quat) 0x2554bc (the computed quaternion, 4 floats).
inline void (*s_camSetQuat)(const CameraNode* node, const float* quat) = nullptr;

// ── The process-globals the prologue reads/writes ───────────────────────────
inline CameraList& camList() { static CameraList l{}; return l; }
// DrawFrame (0x6100e4f4): the current frame counter.
inline int32_t& camDrawFrame() { static int32_t f = 0; return f; }
// hideFrame (0x6c00bdf8): the last frame a camera moved (set in the moved
// path). The stationary path compares hideFrame+1 < DrawFrame.
inline int32_t& camHideFrame() { static int32_t f = 0; return f; }
// hideCnt (0x6c00bdc4): decremented once per frame (the post-loop).
inline int32_t& camHideCnt() { static int32_t c = 0; return c; }
// counter (0x6d0055dc): >1 selects the 0.9f SetProj arg, else 5.0f.
inline int32_t& camCounter() { static int32_t c = 0; return c; }
// ConvTextureUse16 (0x73005954): the moved-path nodeDraw gate.
inline uint8_t& camConvTextureUse16() { static uint8_t c = 0; return c; }

// Test/host seam: reset every camera-prologue global + seam (between cases).
inline void resetCameraPrologue() {
    camList() = CameraList{};
    camDrawFrame() = 0;
    camHideFrame() = 0;
    camHideCnt() = 0;
    camCounter() = 0;
    camConvTextureUse16() = 0;
    s_camSetProj = nullptr;
    s_camInvalidate = nullptr;
    s_camGetScreen = nullptr;
    s_camNodeDraw = nullptr;
    s_camSetQuat = nullptr;
}

// ZVectorToMatrix 0x199894 (3-arg: z, out, ref). Identical algorithm to
// math.h's zVectorToMatrix (0x199804) but with an EXPLICIT ref (the camera's
// up vector) instead of the hardcoded (0,-1,0): col2 = normalize(z);
// col0 = normalize(crossProduct(z, ref)); col1 = crossProduct(col2, col0).
// Verified against the 0x199894 disassembly (the same store set as 0x199804).
inline void zVectorToMatrix3(const ALVector& z, ALMatrix& out,
                             const ALVector& ref) {
    sceVu0UnitMatrix(out);
    ALVector zn;
    sceVu0Normalize(zn, z);               // column 2
    out.m[0][2] = zn.x; out.m[1][2] = zn.y; out.m[2][2] = zn.z;
    ALVector x;
    crossProduct(x, z, ref);              // column 0 = z x ref
    sceVu0Normalize(x, x);
    out.m[0][0] = x.x; out.m[1][0] = x.y; out.m[2][0] = x.z;
    ALVector y;
    crossProduct(y, zn, x);               // column 1 = column2 x column0
    out.m[0][1] = y.x; out.m[1][1] = y.y; out.m[2][1] = y.z;
}

// ── The camera-update prologue (SetAfterUpdateFunc 0x19e74c: the while-loop
//     + the post-loop hideCnt decrement) ────────────────────────────────────
// (The 6 DAL exec commands at 0x19e8ae-0x19e8c2 are the consumer dispatch
// al_system.h's dalBeforeHierarchyCalc already ports; not repeated here.)
inline void cameraUpdatePrologue() {
    CameraList& list = camList();
    if (list.count <= 0) {
        if (camHideCnt() > 0) camHideCnt()--;
        return;
    }
    const float kMoveThreshold = 1.0f;  // the s17 literal
    for (int i = list.count - 1; i >= 0; --i) {
        // Read the camera-node POINTER at byte offset stride*i from base
        // (the original's `ldr r5,[r3,r1]` dereferences the entry).
        const CameraNode* node = *reinterpret_cast<const CameraNode* const*>(
            reinterpret_cast<const uint8_t*>(list.base) +
            static_cast<std::size_t>(list.stride) * i);
        CameraImp* imp = node->imp;
        const CameraBlock* block = imp->block;
        al::ALVector* vec = imp->vec;
        CameraModelMat* modelMat = imp->modelMat;

        // 1. SetProj (imp vtable[0x21c]).
        const float f1 = (camCounter() > 1) ? 0.9f : 5.0f;
        if (s_camSetProj)
            s_camSetProj(node, list.setProjIntArg, 1.0f, f1, 600.0f);

        // 2. Negate (0x282468): Zvec = -(block->forward).
        const ALVector zvec{-block->forward.data[0], -block->forward.data[1],
                            -block->forward.data[2]};

        // 3. ZVectorToMatrix3 (0x199894).
        ALMatrix matrix;
        zVectorToMatrix3(zvec, matrix,
                         ALVector{block->up.data[0], block->up.data[1],
                                  block->up.data[2]});

        // 4. QuatAssign (0x29704c).
        ALQuat quat;
        quatAssign(quat, matrix);

        // 5. OLD position (read BEFORE the copy; step 10 compares it).
        const float oldX = vec->data[0];
        const float oldY = vec->data[1];
        const float oldZ = vec->data[2];

        // 6. VectorAssign (0x281c3c): vec->data = block->position.
        vec->data[0] = block->position.data[0];
        vec->data[1] = block->position.data[1];
        vec->data[2] = block->position.data[2];

        // 7. Invalidate (vecObj vtable[0x10]) when flags bit 0 is CLEAR, then
        //    re-read the flags (Invalidate may modify them).
        uint8_t flags = vec->flags;
        if ((flags & 0x1) == 0) {
            if (s_camInvalidate) s_camInvalidate(node);
            flags = vec->flags;  // re-read after Invalidate
        }
        vec->flags = flags | 0x21;

        // 8. linked->flags: set bit 0x40 (the original's bic 0x40 / orr 0x40).
        if (vec->linked != nullptr)
            vec->linked->flags = (vec->linked->flags & ~0x40u) | 0x40u;

        // 9. SetQuat (0x2554bc).
        if (s_camSetQuat) s_camSetQuat(node, &quat.x);

        // 10. Movement comparison: any(|oldPos - newPos| >= 1.0) = moved.
        const bool moved =
            (std::abs(oldX - block->position.data[0]) >= kMoveThreshold) ||
            (std::abs(oldY - block->position.data[1]) >= kMoveThreshold) ||
            (std::abs(oldZ - block->position.data[2]) >= kMoveThreshold);

        if (moved) {
            // 11. Moved path: if ConvTextureUse16 != 0: GetScreen(node), and
            //     if screen->impFlag0x88 != 1 -> nodeDraw(0) (hide); then
            //     hideFrame = DrawFrame. The beq at 0x19e868 skips this whole
            //     block when ConvTextureUse16 == 0, so hideFrame is NOT
            //     updated in that case; and the hideFrame write (0x19e88e)
            //     comes AFTER the nodeDraw.
            if (camConvTextureUse16() != 0) {
                CamScreen* screen =
                    s_camGetScreen ? s_camGetScreen(node) : nullptr;
                if (screen != nullptr && screen->impFlag0x88 != 1)
                    if (s_camNodeDraw) s_camNodeDraw(node, 0);
                camHideFrame() = camDrawFrame();
            }
        } else {
            // 12. Stationary path: if hideFrame+1 < DrawFrame and the modelMat
            //     draw-gate ushort's bit 15 is clear -> nodeDraw(1) (show).
            //     hideFrame is NOT updated here.
            if (static_cast<int32_t>(camHideFrame()) + 1 < camDrawFrame()) {
                const int16_t gate = static_cast<int16_t>(modelMat->drawGate);
                if (gate >= 0)
                    if (s_camNodeDraw) s_camNodeDraw(node, 1);
            }
        }
    }
    // Post-loop: hideCnt = max(0, hideCnt - 1).
    if (camHideCnt() > 0) camHideCnt()--;
}

}  // namespace gfx
}  // namespace dgf
