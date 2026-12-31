// src/graphics/sprattach_entry.h — the attach-group (_sprattach) and attach-sub
// record layouts, shared by sprite_system.h and by the isolated menu ports
// (cursor2_move.h) that must not pull native_ports.h.
//
// The original (32-bit) group is 16 bytes {base_x, base_y, count, sub_ptr@+0xc}
// and its sub-entry array has 16-byte entries {sprite, dx, dy, flag}
// (entrySprAttachID 0x20d89d / setSprAttach 0x20d921, Ghidra decompiles). On a
// 64-bit host the pointer fields widen to a full pointer, so the raw ARM offsets
// (+0xc for the sub array; +0x44 = sub[4].dx) do not address the same words;
// every host access goes through these structs.
#pragma once

#include <cstddef>
#include <cstdint>

#include "ptr_width.h"

namespace dgf {
namespace gfx {

// 0x20d988 procSprAttach() attach records. The original is 32-bit (each record
// 16 bytes, pointer fields 4 bytes); on the x86-64 reimplementation the
// pointer fields widen to a full pointer, so the record structs are used to
// keep the layout aligned and correct on both widths.
struct SprAttachGroup {
    int base_x;    // +0x00
    int base_y;    // +0x04
    int count;     // +0x08 — number of sub-entries
    void* sub_ptr; // +0x0c — pointer to the sub-entry array
};
struct SprAttachSub {
    void* obj;  // +0x00 — the attached object
    int dx;     // +0x04 — X offset from the group base
    int dy;     // +0x08 — Y offset from the group base
    int flag;   // +0x0c — 0 = skip
};
// The 32-bit build IS the original layout (16-byte group / sub entries).
static_assert(dgf::kPtr != 4 || (sizeof(SprAttachGroup) == 0x10 && offsetof(SprAttachGroup, sub_ptr) == 0x0c),
              "32-bit SprAttachGroup = the original 16-byte group, sub array at +0xc");
static_assert(dgf::kPtr != 4 || (sizeof(SprAttachSub) == 0x10 && offsetof(SprAttachSub, dx) == 0x04),
              "32-bit SprAttachSub = the original 16-byte entry {sprite, dx, dy, flag}");

}  // namespace gfx
}  // namespace dgf
