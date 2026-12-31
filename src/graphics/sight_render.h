// src/graphics/sight_render.h — the sight/marker render dispatcher (L4),
// ported byte-exact from the original's trRilRendSight (0x206f3c).
//
// trRilRendSight walks a `SIGHT_TAG` array (8 bytes: {railTag, subIndex,
// flags}) and, per entry, dispatches to the sub-rail or the wall renderer
// based on the flags:
//   * bit 14 (0x4000) CLEAR -> the sub-rail path:
//         WinSetDBBaseColorF(128,128,128,128);
//         trRilRendRailSub(railTag, subIndex, 0);
//   * bit 14 (0x4000) SET   -> the wall path (gated on the _WallRendFlag global):
//         if (_WallRendFlag != 0) {
//             WinSetDBBaseColorF(128,128,128,128);
//             trRilRendWall2(railTag, subIndex, flags & 0x3fff);
//         }
//   * bit 15 (0x8000) SET   -> terminate the walk (the array terminator).
//
// Confirmed against the ARM disassembly: the walk starts at index 0 (r4 =
// param_1 + 0x1e, the SIGHT_TAG base = r4 - 0x1e = param_1), advances by 8
// bytes (one SIGHT_TAG) per entry, and BOTH branches read the same
// {railTag, subIndex, flags} (the rail branch's `r4 += 8` before the reads
// offsets the field accesses by the same 8 bytes, so both resolve to
// base+0 / base+4 / base+6).
//
// The L4 sink is the SightDispatch queue (the trRilRendRailSub /
// trRilRendWall2 seam): the dispatcher emits one record per rendered entry
// (the white base colour is implied by the record). The two target emitters
// (trRilRendRailSub @ 0x2063dc, trRilRendWall2 @ 0x206b0c) are separate L4
// pieces. No GL.

#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dgf {
namespace gfx {

// The 8-byte sight tag (original field offsets, confirmed by disassembly):
//   +0x00 railTag  : RAIL_TAG* (the rail run the sight spans).
//   +0x04 subIndex : signed int16 rail count (trRilRendRailSub param_2).
//   +0x06 flags    : bit 15 = array terminator; bit 14 = wall path;
//                    bits 0-13 = wall_type (passed to trRilRendWall2).
struct SIGHT_TAG {
    uint32_t railTag;
    int16_t subIndex;
    uint16_t flags;
};
static_assert(sizeof(SIGHT_TAG) == 8, "SIGHT_TAG is 8 bytes");

// One sight dispatch: the exact inputs the dispatcher passes to the target
// emitter. `railTag`/`subIndex` are the SIGHT_TAG fields (the railTag is a
// 32-bit pointer, NOT dereferenced here); `wallType` is set for the wall path.
struct SightDispatch {
    enum Kind : uint32_t {
        RAIL_SUB = 0,  // trRilRendRailSub(railTag, subIndex, 0)
        WALL2 = 1,     // trRilRendWall2(railTag, subIndex, wallType)
    };
    uint32_t kind;
    uint32_t railTag;
    int16_t subIndex;
    uint16_t wallType;   // flags & 0x3fff (wall path only)
    uint16_t _pad;
};

// trRilRendRailSub / trRilRendWall2 seam: the deferred sight dispatches.
inline std::vector<SightDispatch>& sightDispatchList() {
    static std::vector<SightDispatch> list;
    return list;
}
inline void sightDispatchAdd(const SightDispatch& d) { sightDispatchList().push_back(d); }
inline void clearSightDispatch() { sightDispatchList().clear(); }
inline size_t sightDispatchCount() { return sightDispatchList().size(); }

// The original's _WallRendFlag global (0x6f041c): 1 enables the wall path
// (bit 14 set), 0 suppresses it. Set by the RendMap driver before each
// sight dispatch. The 1-arg trRilRendSight reads this; the 2-arg version
// takes it as a parameter (the test seam).
inline int g_wallRendFlag = 0;


// trRilRendSight (0x206f3c): walk the SIGHT_TAG array, dispatching each entry
// to the sub-rail (bit 14 clear) or wall (bit 14 set, _WallRendFlag) renderer,
// terminating on bit 15. `wallRendFlag` is the original's _WallRendFlag global.
inline void trRilRendSight(const SIGHT_TAG* tags, int wallRendFlag) {
    int i = 0;
    while (true) {
        const uint16_t flags = tags[i].flags;
        if ((flags & 0x4000u) == 0u) {
            SightDispatch d{};
            d.kind = SightDispatch::RAIL_SUB;
            d.railTag = tags[i].railTag;
            d.subIndex = tags[i].subIndex;
            sightDispatchAdd(d);
        } else if (wallRendFlag != 0) {
            SightDispatch d{};
            d.kind = SightDispatch::WALL2;
            d.railTag = tags[i].railTag;
            d.subIndex = tags[i].subIndex;
            d.wallType = static_cast<uint16_t>(flags & 0x3fffu);
            sightDispatchAdd(d);
        }
        ++i;
        if (flags & 0x8000u) return;  // bit 15: terminator
    }
}

}  // namespace gfx

// The 1-arg global version (the original trRilRendSight at 0x206f3c): reads the
// _WallRendFlag global (gfx::g_wallRendFlag) internally and delegates to the
// 2-arg gfx::trRilRendSight. This is the byte-exact original signature — the
// original reads _WallRendFlag from the global, not from a caller argument.
inline void trRilRendSight(gfx::SIGHT_TAG* tags) {
    gfx::trRilRendSight(tags, gfx::g_wallRendFlag);
}
}  // namespace dgf
