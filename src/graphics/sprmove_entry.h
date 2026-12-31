// src/graphics/sprmove_entry.h — the per-sprite-move entry (_sprmove) layout,
// shared by native_ports.h and by the isolated allmenu_* / menu_texmap /
// cursor2 ports (which must not pull native_ports.h).
//
// The original (dgf, 32-bit) entry is 0x38 bytes (14 words f00..f34). The port
// widens the two output pointers (f14 pX, f18 pY) to the host width (8 bytes
// each), so the entry is 0x40 and every field after f18 shifts +8. Packed so
// the offsets are explicit and the pointers are never truncated. procSprMove
// (sprite_system.h) is the per-frame consumer; the entrySprMove* /
// setSprMove* / initSprMove / freeSprMove functions construct and re-target
// entries.
//
// The original code stores the target x, target y and the done latch at the
// raw ARM offsets f24 / f28 / f34 (+0x24 / +0x28 / +0x34). On a 64-bit host
// those raw offsets land on curIX / curIY / mode, so every writer / reader of a
// move record goes through the named fields below (tgtX / tgtY / done / factor),
// which sit at the ARM offsets on a 32-bit build and at +8 on a 64-bit host.
#pragma once

#include <cstddef>
#include <cstdint>

#include "ptr_width.h"

namespace dgf {

struct SprMoveEntry {
    float     curX;       // +0x00 (f00) — current X (float)
    float     curY;       // +0x04 (f04) — current Y (float)
    float     factor;     // +0x08 (f08) — mode 0 exponential-lerp factor
    int32_t   step;       // +0x0c (f0c) — mode 1 step counter
    int32_t   totalSteps; // +0x10 (f10) — mode 1 total steps (divisor)
    int*      pX;         // +0x14 (f14) — output X (widened 4→8)
    int*      pY;         // +0x1c (f18) — output Y (widened 4→8)
    int32_t   curIX;      // +0x24 (f1c) — mode 1 current int X
    int32_t   curIY;      // +0x28 (f20) — mode 1 current int Y
    int32_t   tgtX;       // +0x2c (f24) — target X
    int32_t   tgtY;       // +0x30 (f28) — target Y
    int32_t   mode;       // +0x34 (f2c) — 0 = exp lerp, 1 = linear lerp
    int32_t   active;     // +0x38 (f30) — active gate (skip when 0)
    int32_t   done;       // +0x3c (f34) — done latch (skip when 1)
} __attribute__((packed));
static_assert(sizeof(SprMoveEntry) == 0x14 + 2*dgf::kPtr + 28,
              "SprMoveEntry = 5x4B + {pX,pY}(2 ptrs) + 7x4B (packed); 0x40 64-bit / 0x38 32-bit");
static_assert(offsetof(SprMoveEntry, pX)     == 0x14,                "pX @ 0x14");
static_assert(offsetof(SprMoveEntry, pY)     == 0x14 + dgf::kPtr,     "pY @ 0x14+kPtr");
static_assert(offsetof(SprMoveEntry, tgtX)   == 0x14 + 2*dgf::kPtr + 8,  "tgtX @ 0x14+2kPtr+8");
static_assert(offsetof(SprMoveEntry, active) == 0x14 + 2*dgf::kPtr + 20, "active @ 0x14+2kPtr+20");
static_assert(offsetof(SprMoveEntry, done)   == 0x14 + 2*dgf::kPtr + 24, "done @ 0x14+2kPtr+24");
// The 32-bit build IS the original layout: the raw ARM offsets the original
// stores to (f00 curX, f08 factor, f24 tgtX, f28 tgtY, f34 done) must be the
// named fields' offsets there, so converting a raw-offset access to a named
// field is byte-identical on armhf.
static_assert(dgf::kPtr != 4 || sizeof(SprMoveEntry) == 0x38,  "32-bit SprMoveEntry = the original 0x38-byte entry");
static_assert(dgf::kPtr != 4 || offsetof(SprMoveEntry, curX)   == 0x00, "32-bit curX = f00");
static_assert(dgf::kPtr != 4 || offsetof(SprMoveEntry, factor) == 0x08, "32-bit factor = f08");
static_assert(dgf::kPtr != 4 || offsetof(SprMoveEntry, tgtX)   == 0x24, "32-bit tgtX = f24");
static_assert(dgf::kPtr != 4 || offsetof(SprMoveEntry, tgtY)   == 0x28, "32-bit tgtY = f28");
static_assert(dgf::kPtr != 4 || offsetof(SprMoveEntry, done)   == 0x34, "32-bit done = f34");
// The same words on every host, as the original's raw offsets (f08 is before the
// widened pointers, so it is the same byte offset on both widths).
static_assert(offsetof(SprMoveEntry, factor) == 0x08, "factor = f08 (before the widened pointers)");

// `*(int*)(move + 0x34) == 1` of the originals (f34 done latch: the slowdown move reached its target), by the
// named field. A null move reads as not done.
inline bool sprMoveDone(const void* move) {
    return move && static_cast<const SprMoveEntry*>(move)->done == 1;
}

}  // namespace dgf
