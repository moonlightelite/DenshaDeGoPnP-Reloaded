// src/graphics/model_cmd.h — the deferred model-draw command queue (L4/L2 seam).
//
// The original's scene render functions (trRilRend*, BgRend, TdbRend*, PdbRend*)
// do NOT emit GL packets directly. They build an 84-byte `DALModelCommand`
// (model handle + position + scale + orientation quaternion + base colour +
// flags) and append it to a process-global `std::vector<DALModelCommand>`
// (`ModelCommandList`, 0x6c8b60) via `DALModelAdd` (0x19b35c). The draw thread
// later consumes that list (DALModelDrawStart) and turns each command into the
// per-model GL packet sequence. This header is the PRODUCER-side seam: the
// byte-exact command struct + the append queue the L4 emitters feed.
//
// Source of truth: Ghidra program `dgf` — `DALModelAdd` @ 0x19b35c (the field-
// by-field in-place copy that revealed the exact 84-byte layout) and the track
// producer `trRilRendRail` @ 0x205de4 (which fixed the semantics of the fields
// that DALModelAdd's type-driven names mislabeled).
//
// DALModelAdd decompiled (0x19b35c) is libstdc++ `vector<DALModelCommand>::
// emplace_back` inlined: if `end != capacity` it copies the 0x54-byte command
// field-by-field into the storage at `end` and advances `end` by 0x15 uints
// (0x54 bytes); otherwise it falls through to `_M_emplace_back_aux` (reallocate
// + construct). The DATA + submission ORDER are what matter for byte-exactness;
// a plain `push_back` reproduces both.
//
// FIELD SEMANTICS (from the trRilRendRail producer @ 0x205de4):
//   +0x00 winGroupPtr : `*(int*)(HwgpMain+8) + 0x334` — the destination window
//                       group the model draws into.
//   +0x04 modelDataPtr: `_AssembleRailModelTable[idx]` — the resolved model
//                       (a TDB/PDB model handle).
//   +0x08..+0x13 pos   : the model origin, camera-anchored (run-start anchor).
//   +0x18..+0x24 scale : per-axis scale; identity (1,1,1) for a single-tag run,
//                       stretched by the run length for a multi-tag run.
//   +0x28..+0x34 quat  : orientation quaternion (ALQuatImp::Assign from the run's
//                       Z-vector matrix). NOTE: DALModelAdd's type-driven name
//                       for +0x28..+0x34 is "colorR/G/B/A" — that is WRONG; the
//                       producer writes the quaternion there.
//   +0x38..+0x44 color : base colour tint = _BaseColor[i] * 0.0078125 (1/128).
//   +0x48 flag48      : 0 in the track producer (CONFIRM-PENDING general meaning).
//   +0x4C flag4C      : 0 in the track producer (CONFIRM-PENDING general meaning).
//   +0x50 flag50      : 1 iff scale != (1,1,1) (ALVectorImp::IsEquals vs One),
//                       else 0. The "has non-trivial scale" flag.
//   +0x51 flag51      : 1 in the track producer (CONFIRM-PENDING general meaning).
//   +0x52 flag52      : 0 in the track producer (CONFIRM-PENDING general meaning).
//
// The +0x14 and +0x24 words are never read or written by DALModelAdd — they are
// honest reserved gaps (left zero by the producers).

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dgf {
namespace gfx {

// The 84-byte (0x54) deferred model-draw command. Field order + sizes are
// byte-exact against the original (see the field map above). The two reserved
// words are uint32_t so the gaps stay 4 bytes each and the layout is
// guaranteed on any host.
struct DALModelCommand {
    uint32_t winGroupPtr;    // +0x00
    uint32_t modelDataPtr;   // +0x04
    float    posX;           // +0x08
    float    posY;           // +0x0C
    float    posZ;           // +0x10
    uint32_t _reserved0x14;  // +0x14 (untouched by DALModelAdd)
    float    scaleX;         // +0x18
    float    scaleY;         // +0x1C
    float    scaleZ;         // +0x20
    uint32_t _reserved0x24;  // +0x24 (untouched by DALModelAdd)
    float    quatX;          // +0x28
    float    quatY;          // +0x2C
    float    quatZ;          // +0x30
    float    quatW;          // +0x34
    float    colorR;         // +0x38
    float    colorG;         // +0x3C
    float    colorB;         // +0x40
    float    colorA;         // +0x44
    uint32_t flag48;         // +0x48
    uint32_t flag4C;         // +0x4C
    uint8_t  flag50;         // +0x50 (scale != identity)
    uint8_t  flag51;         // +0x51
    uint8_t  flag52;         // +0x52
    uint8_t  _pad0x53;       // +0x53

    DALModelCommand() { _reserved0x14 = 0; _reserved0x24 = 0; flag48 = 0;
                        flag4C = 0; flag50 = 0; flag51 = 0; flag52 = 0;
                        _pad0x53 = 0; }
};

// Byte-exact layout locks: the command is 0x54 (84) bytes and the key fields sit
// at their original offsets. These fail the build if a future edit reorders or
// resizes a field.
static_assert(sizeof(DALModelCommand) == 84,
              "DALModelCommand must be 84 bytes (0x54)");
static_assert(offsetof(DALModelCommand, winGroupPtr) == 0x00, "");
static_assert(offsetof(DALModelCommand, modelDataPtr) == 0x04, "");
static_assert(offsetof(DALModelCommand, posX) == 0x08, "");
static_assert(offsetof(DALModelCommand, posZ) == 0x10, "");
static_assert(offsetof(DALModelCommand, scaleX) == 0x18, "");
static_assert(offsetof(DALModelCommand, quatX) == 0x28, "");
static_assert(offsetof(DALModelCommand, colorR) == 0x38, "");
static_assert(offsetof(DALModelCommand, colorA) == 0x44, "");
static_assert(offsetof(DALModelCommand, flag50) == 0x50, "");
static_assert(offsetof(DALModelCommand, flag52) == 0x52, "");

// ModelCommandList (0x6c8b60): the process-global deferred model-draw queue.
// The original is a std::vector<DALModelCommand>; a function-local static is the
// same process-global object without a real global symbol.
inline std::vector<DALModelCommand>& modelCommandList() {
    static std::vector<DALModelCommand> list;
    return list;
}

// DALModelAdd (0x19b35c): append a command to the queue in submission order.
// The original is the inlined emplace_back fast path (field-by-field copy when
// there is headroom, reallocation fallback otherwise); push_back reproduces the
// data + order exactly.
inline void DALModelAdd(const DALModelCommand& cmd) {
    modelCommandList().push_back(cmd);
}

// Test / frame-boundary helper: drop the queued commands. The original resets
// the list at the start of each frame's draw (DALModelDrawStart consumes +
// clears it); this is the seam that does the clear.
inline void clearModelCommands() {
    modelCommandList().clear();
}


inline size_t modelCommandCount() {
    return modelCommandList().size();
}

}  // namespace gfx
}  // namespace dgf
