// src/graphics/train_objctl.h — the _objctl per-object render-control struct.
//
// The original's L4 train-object producer chain (procTrainModel ->
// __settrainobjlink -> objLinkPdb -> __procobjectall -> __rendobj) fills a
// process-global array of 0x130-byte `_objctl` structs; the per-object producer
// `__rendobj` (0x201478) reads one, computes its world matrix + frustum cull
// (`objCalcCoord`, 0x200ff0), and emits a DALObjectCommand (object_cmd.h).
// This header is the byte-exact `_objctl` layout the chain operates on.
//
// Source of truth: Ghidra program `dgf`. The stride (0x130 = 288 B) is fixed by
// `__procobjectall` (0x20174c) stepping `objctl..obj_end` by `p + 0x130` in both
// loops. The field offsets are the union of accesses across objCalcCoord,
// __rendobj, objLinkPdb, __procobjectall, procTrainModel, and __settrainobjlink
// — see local/research/dumps/train_object_pipeline.md for the full
// field-by-field derivation.
//
// The unmapped regions (the 0x3c/0xf8/0x128 gaps) are RESERVED, not guessed —
// they are written by the car-array setup / __settrainattr / PDB load, to be
// traced when the driver chain is ported.

#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {
namespace gfx {

// The original's _objctl (288 bytes). Every mapped field is pinned to its source
// offset below; the reserved words keep the exact stride on any host.
struct TrainObjCtl {
    // +0x00 — the flag word. bit31 (0x80000000) = active/linked (rendered);
    // bit30 (0x40000000) = culled/hidden (skipped); bit29 = cull-gate. The other
    // bits (0,1,2,6,8,24,25,27,28) are set/checked by objCalcCoord/__rendobj —
    // see train_object_pipeline.md.
    uint32_t flags = 0;
    // +0x04 — H_WINGROUP* (the destination window group).
    uint32_t hWinGroup = 0;
    uint32_t pad08[2] = {0, 0};   // +0x08..0x0f reserved (8 B)
    // +0x10 — euler/rotation source (the (flags+0xc0) vtable call's 2nd arg).
    float v[3] = {0, 0, 0};
    uint32_t pad1c = 0;           // +0x1c..0x1f reserved (4 B)
    // +0x20 — per-axis scale (ttScaleMatrix source).
    float scale[3] = {0, 0, 0};
    uint32_t pad2c = 0;           // +0x2c..0x2f reserved (4 B)
    // +0x30 — translation (SetTranslation source).
    float trans[3] = {0, 0, 0};
    uint32_t pad3c[5] = {0,0,0,0,0};        // +0x3c..0x4f reserved (20 B)
    // +0x50..0x7f — the LOCAL matrix (objCalcCoord builds it; 3x4 = 12 float).
    float localMatrix[12] = {0,0,0,0, 0,0,0,0, 0,0,0,0};
    // +0x80..0xaf — the WORLD matrix (local, optionally * parent; the command
    // translation is read from +0x8c/+0x9c/+0xac).
    float worldMatrix[12] = {0,0,0,0, 0,0,0,0, 0,0,0,0};
    // +0xb0..0xbf — the screen-bbox (sceVu0RotTransPers out, clamped).
    uint32_t bboxX = 0;           // +0xb0 (clamped ±0x3ff, |0x400 flag)
    uint32_t bboxY = 0;           // +0xb4 (same)
    uint32_t bboxDepth = 0;       // +0xb8 (clamped [0,0xffffff])
    uint32_t outOfBounds = 0;     // +0xbc (set when any bbox clamped)
    // +0xc0 — vtable fn (computes the local matrix from the view matrix + v).
    uint32_t vtableFn = 0;        // +0xc0 (code*)
    uint32_t computedFlag = 0;    // +0xc4 (bit3 = skip-recompute; bit2 view; bit3 world)
    uint32_t padC8[2] = {0, 0};   // +0xc8..0xcf reserved (8 B)
    // +0xd0 — PDB data index (objLinkPdb param_3).
    uint32_t dataIdx = 0;         // +0xd0
    uint32_t modelPtr = 0;        // +0xd4 _pdbctl* (the model; non-null to render)
    uint32_t datPtr = 0;          // +0xd8 DAT_HEAD* (the DAT; non-null to render)
    uint32_t bound = 0;           // +0xdc bound result (0xfffffffe unchecked; <0 out; ==1 cull; >=0 in)
    uint32_t parent = 0;          // +0xe0 _objctl* parent (0 = root)
    uint32_t subObjArray = 0;     // +0xe4 u32* sub-object array (alternate bound path)
    // +0xe8..0xf7 — base colour (stored 0..~255; the command * 1/128).
    float color[4] = {0, 0, 0, 0};
    uint32_t padF8[6] = {0,0,0,0,0,0};      // +0xf8..0x10f reserved (24 B)
    // +0x110..0x117 — UV offset (set when (flags & 0x30000)!=0).
    float uvOffset[2] = {0, 0};
    uint32_t subHandle = 0;       // +0x118 per-object ALUpdater/ALNode slot (command subObjPtr)
    uint32_t objectId = 0;        // +0x11c object/assembly ID (0 = cull command)
    float light = 0.0f;           // +0x120 light intensity (command light)
    uint32_t modeIndex = 0;       // +0x124 mode index (3 = cull command)
    uint32_t pad128[2] = {0, 0};  // +0x128..0x12f reserved (8 B)
};

// The stride is 0x130 — the single most important invariant (it is what
// __procobjectall steps the array by).
static_assert(sizeof(TrainObjCtl) == 0x130,
              "_objctl is 288 bytes (the __procobjectall stride 0x130)");
static_assert(offsetof(TrainObjCtl, flags) == 0x00, "flags @ +0x00");
static_assert(offsetof(TrainObjCtl, hWinGroup) == 0x04, "hWinGroup @ +0x04");
static_assert(offsetof(TrainObjCtl, v) == 0x10, "v @ +0x10");
static_assert(offsetof(TrainObjCtl, scale) == 0x20, "scale @ +0x20");
static_assert(offsetof(TrainObjCtl, trans) == 0x30, "trans @ +0x30");
static_assert(offsetof(TrainObjCtl, localMatrix) == 0x50, "localMatrix @ +0x50");
static_assert(offsetof(TrainObjCtl, worldMatrix) == 0x80, "worldMatrix @ +0x80");
static_assert(offsetof(TrainObjCtl, bboxX) == 0xb0, "bboxX @ +0xb0");
static_assert(offsetof(TrainObjCtl, vtableFn) == 0xc0, "vtableFn @ +0xc0");
static_assert(offsetof(TrainObjCtl, computedFlag) == 0xc4, "computedFlag @ +0xc4");
static_assert(offsetof(TrainObjCtl, dataIdx) == 0xd0, "dataIdx @ +0xd0");
static_assert(offsetof(TrainObjCtl, modelPtr) == 0xd4, "modelPtr @ +0xd4");
static_assert(offsetof(TrainObjCtl, datPtr) == 0xd8, "datPtr @ +0xd8");

static_assert(offsetof(TrainObjCtl, datPtr) == 0xd8, "datPtr @ +0xd8");

// ── objLinkPdb (0x200fc4) — the sub-object linker ───────────────────────────
// Links record `obj` to sub-object `subIdx` of the parent model block:
// gates on the record ACTIVE (flags bit 31 = negative) and the index within
// the parent's count at +0x1c; stores the index (+0xd0), the parent
// (+0xd4), and the sub-entry pointer (+0xd8) from the parent's +0xc array
// (8-byte entries). The +0xc slot holds a HOST pointer (the mdgroup
// host-pointer-array convention) and the stored pointers take the port's
// u32 token convention. Disassembly-verified 0x200fc4-0x200fec.
static_assert(offsetof(TrainObjCtl, bound) == 0xdc, "bound @ +0xdc");
static_assert(offsetof(TrainObjCtl, parent) == 0xe0, "parent @ +0xe0");
static_assert(offsetof(TrainObjCtl, color) == 0xe8, "color @ +0xe8");
static_assert(offsetof(TrainObjCtl, uvOffset) == 0x110, "uvOffset @ +0x110");
static_assert(offsetof(TrainObjCtl, subHandle) == 0x118, "subHandle @ +0x118");
static_assert(offsetof(TrainObjCtl, objectId) == 0x11c, "objectId @ +0x11c");
static_assert(offsetof(TrainObjCtl, light) == 0x120, "light @ +0x120");
static_assert(offsetof(TrainObjCtl, modeIndex) == 0x124, "modeIndex @ +0x124");

}  // namespace gfx
}  // namespace dgf
