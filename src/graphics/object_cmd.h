// src/graphics/object_cmd.h — the deferred object-draw command queue (L4/L2 seam).
//
// The original's per-object render path (procTrainModel -> __settrainobjlink ->
// objLinkPdb -> __procobjectall -> __rendobj) does NOT emit GL packets directly.
// The producer `__rendobj` (0x201478) builds a 112-byte `DALObjectCommand`
// (object/assembly handle + position + scale + orientation quaternion + base
// colour + screen + draw priority + texture/light/UV flags + a sub-object
// handle) and appends it to a process-global `std::vector<DALObjectCommand>`
// (`ObjectCommandList`) via `DALObjectAdd` (0x19b0b8). The draw thread later
// consumes that list (`DALObjectExecCommand`, 0x19a454) and drives each command
// through the retained-mode scene graph (ALAssemble/ALNode/ALModel/ALMaterial ->
// GLES2). This header is the PRODUCER-side seam: the byte-exact command struct +
// the append queue the L4 object producers feed.
//
// Source of truth: Ghidra program `dgf` — `DALObjectAdd` @ 0x19b0b8 (the
// field-by-field in-place copy that fixed the exact 0x70-byte size) and the
// producer `__rendobj` @ 0x201478 (which fixed the field semantics) cross-checked
// against the consumer `DALObjectExecCommand` @ 0x19a454.
//
// DALObjectAdd decompiled (0x19b0b8) is libstdc++ `vector<DALObjectCommand>::
// emplace_back` inlined: if `end != capacity` it copies the 0x70-byte command
// field-by-field into the storage at `end` and advances `end` by 0x1c uints
// (0x70 bytes); otherwise it falls through to `_M_emplace_back_aux` (reallocate
// + construct). The DATA + submission ORDER are what matter for byte-exactness;
// a plain `push_back` reproduces both.
//
// FIELD SEMANTICS (from the __rendobj producer @ 0x201478, cross-checked with the
// DALObjectExecCommand consumer @ 0x19a454):
//   +0x00 objectId   : `*(_objctl+0x11c)` — the resolved object/assembly handle the
//                      consumer passes to ALAssemble::AssembleTry. 0 == a cull
//                      command (the object is removed this frame).
//   +0x04..+0x0F pos  : the object world position, taken directly from the object
//                      matrix's translation column (m[0][3], m[1][3], m[2][3] at
//                      _objctl+0x8c/+0x9c/+0xAC).
//   +0x14..+0x1F scale: per-axis scale from ALMatrixImp::Decompose of the object
//                      matrix. (The +0x10 word is a reserved gap.)
//   +0x24..+0x33 quat : orientation quaternion (ALQuatImp::Assign from the
//                      Decompose rotation matrix). (The +0x20 word is a reserved
//                      gap.)
//   +0x34 subObjPtr  : `_objctl+0x118` — the per-object sub-handle the consumer
//                      uses as its ALUpdater/ALNode slot (destroyed on a cull).
//   +0x38..+0x47 color: base colour = _objctl[0xE8,0xEC,0xF0,0xF4] * 0.0078125
//                       (1/128) — the 4 colour components (the consumer scales it
//                       by the current light colour).
//   +0x48 screenPtr  : the destination ALScreen* (from the H_WINGROUP +0x334);
//                      the consumer SetScreens the object node to it.
//   +0x4C drawPrio   : draw priority (float) — 0.0 or -1.0 (a 0x8030000 flag on
//                      the object picks the sign).
//   +0x50 flag50     : 1 iff (flags & 0x8030000) != 0, else 0 — the object
//                      flag word after the bit 21/20/19 clear.
//   +0x54 visible    : with objectId==0, 1 = SHOW the node (ShowHide(1)),
//                      0 = HIDE the node (ShowHide(0)). __rendobj "culls" an
//                      out-of-frustum object with visible=0 -> a HIDE (cheap,
//                      re-showable), NOT a remove/destroy.
//   +0x55 useScale   : 1 iff (flags & 0x8030000) == 0 — "apply the command
//                      scale" vs "use the node's unit scale".
//   +0x56 texFlag    : 1 = run the texture/alpha material pass, 0 = skip.
//   +0x57 active     : 0 = process (show/hide/update via objectId/visible),
//                      1 = REMOVE (consumer detaches the slot and Destroy's the
//                      node if its updater ctx+0x824==0). __rendobj NEVER sets
//                      1 — its cull is a HIDE, so it never triggers REMOVE.
//   +0x58 flag58     : 1 iff the Decompose scale differs from the identity by
//                      more than 1e-4 (the IsEquals at 0x20157e), else 0; the
//                      producer writes only the low byte.
//   +0x5C reserved   : 0 (CONFIRM-PENDING general meaning).
//   +0x60 light      : float = `_objctl+0x120` — a per-object light intensity the
//                      consumer gates a light-material update on (== 0.0 skips).
//   +0x64..+0x6B uv   : 2-float UV offset = `_objctl+0x110`, set only when
//                      (flags & 0x30000) != 0, else 0.
//   +0x6C modeIndex  : u32 = `_objctl+0x124` — a material/UV-mode index the
//                      consumer selects on (`!= 3` gates a second material pass);
//                      the cull command sets 3.
//
// The +0x10 and +0x20 words are never read or written by __rendobj — they are
// honest reserved gaps (left zero by the producer).

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dgf {
namespace gfx {

// The 112-byte (0x70) deferred object-draw command. Field order + sizes are
// byte-exact against the original (see the field map above). The two reserved
// words are uint32_t so the gaps stay 4 bytes each and the layout is guaranteed
// on any host.
struct DALObjectCommand {
    uint32_t objectId = 0;       // +0x00 (0 == cull)
    float    posX = 0.0f;        // +0x04
    float    posY = 0.0f;        // +0x08
    float    posZ = 0.0f;        // +0x0C
    uint32_t _reserved0x10 = 0;  // +0x10 (untouched by the producer)
    float    scaleX = 0.0f;      // +0x14
    float    scaleY = 0.0f;      // +0x18
    float    scaleZ = 0.0f;      // +0x1C
    uint32_t _reserved0x20 = 0;  // +0x20 (untouched by the producer)
    float    quatX = 0.0f;       // +0x24
    float    quatY = 0.0f;       // +0x28
    float    quatZ = 0.0f;       // +0x2C
    float    quatW = 0.0f;       // +0x30
    uint32_t subObjPtr = 0;      // +0x34
    float    color0 = 0.0f;      // +0x38 (base colour * 1/128)
    float    color1 = 0.0f;      // +0x3C
    float    color2 = 0.0f;      // +0x40
    float    color3 = 0.0f;      // +0x44
    uint32_t screenPtr = 0;      // +0x48
    float    drawPrio = 0.0f;    // +0x4C
    uint32_t flag50 = 0;         // +0x50
    uint8_t  visible = 0;        // +0x54
    uint8_t  useScale = 0;       // +0x55
    uint8_t  texFlag = 0;        // +0x56
    uint8_t  active = 0;         // +0x57
    uint32_t flag58 = 0;         // +0x58
    uint32_t _reserved0x5C = 0;  // +0x5C
    float    light = 0.0f;       // +0x60
    float    uvOffsetX = 0.0f;   // +0x64
    float    uvOffsetY = 0.0f;   // +0x68
    uint32_t modeIndex = 0;      // +0x6C
};

// Byte-exact layout locks: the command is 0x70 (112) bytes and the key fields sit
// at their original offsets. These fail the build if a future edit reorders or
// resizes a field.
static_assert(sizeof(DALObjectCommand) == 112,
              "DALObjectCommand must be 112 bytes (0x70)");
static_assert(offsetof(DALObjectCommand, objectId) == 0x00, "");
static_assert(offsetof(DALObjectCommand, posX) == 0x04, "");
static_assert(offsetof(DALObjectCommand, scaleZ) == 0x1C, "");
static_assert(offsetof(DALObjectCommand, quatX) == 0x24, "");
static_assert(offsetof(DALObjectCommand, subObjPtr) == 0x34, "");
static_assert(offsetof(DALObjectCommand, color0) == 0x38, "");
static_assert(offsetof(DALObjectCommand, screenPtr) == 0x48, "");
static_assert(offsetof(DALObjectCommand, drawPrio) == 0x4C, "");
static_assert(offsetof(DALObjectCommand, flag50) == 0x50, "");
static_assert(offsetof(DALObjectCommand, visible) == 0x54, "");
static_assert(offsetof(DALObjectCommand, active) == 0x57, "");
static_assert(offsetof(DALObjectCommand, light) == 0x60, "");
static_assert(offsetof(DALObjectCommand, uvOffsetX) == 0x64, "");
static_assert(offsetof(DALObjectCommand, modeIndex) == 0x6C, "");

// ObjectCommandList: the process-global deferred object-draw queue. The original
// is a std::vector<DALObjectCommand>; a function-local static is the same
// process-global object without a real global symbol.
inline std::vector<DALObjectCommand>& objectCommandList() {
    static std::vector<DALObjectCommand> list;
    return list;
}

// DALObjectAdd (0x19b0b8): append a command to the queue in submission order.
// The original is the inlined emplace_back fast path (field-by-field copy when
// there is headroom, reallocation fallback otherwise); push_back reproduces the
// data + order exactly.
inline void DALObjectAdd(const DALObjectCommand& cmd) {
    objectCommandList().push_back(cmd);
}

// Test / frame-boundary helper: drop the queued commands. The original resets
// the list at the end of the draw (DALObjectExecCommand consumes + clears it);
// this is the seam that does the clear.
inline void clearObjectCommands() {
    objectCommandList().clear();
}

inline size_t objectCommandCount() {
    return objectCommandList().size();
}

}  // namespace gfx
}  // namespace dgf
