// src/graphics/al_node.h — the ALNode / ALNodeImp scene-graph objects for the
// model draw chain (the 4 DALModel* functions).
//
// The original is a 32-bit ARM binary. The structs are re-implemented 64-bit;
// the 32-bit field offsets are kept in comments. The BEHAVIOUR of the methods
// the 4 DALModel* functions call is what is preserved byte-exactly (see
// dal_model.h + tests/gfx_dal_model_*_test.cpp).
//
// ── Namespacing ──────────────────────────────────────────────────────────────
// All types live in dgf::gfx::al, isolated from the pre-existing object_exec.h
// (dgf::gfx: NodeImpl, ALVector, ALMaterial, ...) and scene.h (dgf::gfx::scene:
// ALNode) types. dal_model.h references these as al::ALNode, al::ALNodeImp,
// al::ALVector, etc.
//
// Source of truth: Ghidra program `dgf` (verified against the disassembly of
// DALModelExecCommand @ 0x19be54):
//   ALNode::SetScreen @ 0x251ee4
//     // imp->vtable[98](imp, screen+4);  -> stores the screen (imp) on the node
//   ALNode::GetScreen @ 0x251ec4
//     // tm = *(imp+0x70) + 0x18;         // the screen-holder object
//     // if (tm[0x4a]) return tm[0x4a];   // the screen ID (word @+0x128)
//     // (*tm->vtable[0])();              // lazy init
//     // return tm[0x4a];
//   ALNodeImp::GetBaseDrawPrio @ 0x256cc8 (const)   (a DIRECT call, returns prio)
//   ALNodeImp::SetQuat        @ 0x2554bc            (a DIRECT call)
//   ALNodeImp::SetScale       @ 0x252cd0            (a DIRECT call, (imp, f*))
//   ALNodeImp::SetScaleF      @ 0x252ae8            (a DIRECT call, (imp, f))
//   ALVectorImp::IsEquals     @ 0x281c88            (a DIRECT call, (a, b) -> 0/1)
//
// Node-imp (a model node) vtable slots (verified; the node imp is a model node):
//   0x114/4=69  GetMeshCount()   0x128/4=74  GetMesh(i)
//   0x140/4=80  ShowHide(i)      0x194/4=101 SetDrawPrio(int*)
//   0x1ac/4=107 SetBaseColor(f*) 0x1bc/4=111 SetObjFlag0(i)
//   0x1c0/4=112 SetUseScale(u8)  0x1d8/4=118 InvalidateMaterial()
//
// Quiescent gate (DALModelExecCommand's destroy phase): the original checks
// `*(imp+0x38+0x824) == 0` before ALUpdaterImp::Destroy. The port models it as
// the named field ALNodeImp::quiescent (the test sets it).
//
// ALVector (vecObj, node-imp+0x54) vtable slots (verified):
//   0x10/4=4  Invalidate          0x3c/4=15  GetScale()
#pragma once

#include "al_texture.h"

#include <cstdint>
#include <cstddef>

namespace dgf {
namespace gfx {
namespace al {

// ALVector — the position / scale vector (node-imp+0x54).
struct ALVector {
    const void* vtable;   // @0x00 (Invalidate 4, GetScale 15)
    float       data[3];  // @0x0c (the 3-float position/scale)
    ALVector*   linked;   // @0x24 (2nd vecObj)
    uint8_t     flags;    // @0x30
};

// TexHolder (the current-texture holder, at MatStateS+0x10 in the 32-bit
// layout). The current texture (T0) is the word @+0x40; lazy init is
// vtable[0]. The port names the current texture directly.
struct TexHolder {
    const void* vtable;   // @0x00 (lazy init at slot 0)
    ALTexture*  currentTex;  // the current texture T0 (32-bit @+0x40)
};

// MatStateS (the node-imp's material-state word, at ModelMat+0x14).
// customColor (S+0x20) points at an object whose 4 floats sit at +0x10
// (4 floats); the colour comparison reads them at customColor+4.
struct MatStateS {
    int32_t      w;            // @0x0c (top nibble = flag10)
    TexHolder*   texHolder;    // @0x10 (the current texture holder)
    uint8_t      flags;        // @0x1c (bit 4 (0x10): customColour gate)
    const float* customColor;  // @0x20 (colour ref; the 4 floats at +0x10)
};

// ModelMat (the node-imp+0x70 object, "A"): owns the material-state word (S)
// and the screen-holder (tm). SetTexture (the model texture slot) is vtable[20].
struct ModelMat {
    const void*  vtable;       // @0x00 (SetTexture at slot 20)
    MatStateS*   S;            // @0x14 (the material-state word)
    void*        screenHolder; // @0x18 (tm; the screen ID is @+0x128)
};

// ALNodeImp — the node's implementation (a model node).
struct ALNodeImp {
    const void* vtable;    // @0x00 (the node-imp vtable, slots above)
    ALVector*   vec;       // @0x54 (the position/scale vector)
    ModelMat*   modelMat;  // @0x70 (the material-state / screen-holder owner)
    int32_t     quiescent; // the destroy gate (32-bit *(imp+0x38+0x824)); 0 = quiescent
};

// ALNode — the scene-graph node (the model node). imp @+0x04.
struct ALNode {
    ALNodeImp* imp;   // @0x04
};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALNode::SetScreen(node, screen) — attach `screen` to the node. 0x251ee4.
inline void ALNode_SetScreen(ALNode* node, void* screen);
// ALNode::GetScreen(node) — return the node's screen ID (lazily initialising
// the holder). 0x251ec4.
inline uint32_t ALNode_GetScreen(const ALNode* node);
// ALNodeImp::GetBaseDrawPrio(imp) — return the node's base draw priority
// (reads the model's depth range + index). 0x256cc8 (const; a direct call).
inline int32_t ALNodeImp_GetBaseDrawPrio(const ALNodeImp* imp);
// ALNodeImp::SetQuat(imp, quat) — set the node's orientation quaternion
// (direct call 0x2554bc, not a virtual call in ExecCommand).
inline void ALNodeImp_SetQuat(ALNodeImp* imp, const float* quat);
// ALNodeImp::SetScale(imp, scale) — set the scale from a 3-float pointer
// (direct call 0x252cd0, NOT a vtable call).
inline void ALNodeImp_SetScale(ALNodeImp* imp, const float* scale);
// ALNodeImp::SetScaleF(imp, scale) — set a uniform scale from a scalar
// (direct call 0x252ae8, NOT a vtable call).
inline void ALNodeImp_SetScaleF(ALNodeImp* imp, float scale);
// ALVectorImp::IsEquals(a, b) — 1 iff the 3-float vectors are equal
// (direct call 0x281c88; the port's original compares against the One vector).
inline int32_t ALVectorImp_IsEquals(const float* a, const float* b);

}}}  // namespace dgf::gfx::al
