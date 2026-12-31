// hud_recops.h — the raw HUD sprite-record accessors, split out of
// hud_common.h (2026-10-23) to break an include cycle: hud_common.h
// includes game_loop.h, whose include chain reaches hud_gamesp.h ->
// hud_speedmeter.h -> hud_common.h — with the pragma-once guard the
// cyclic re-include skipped the RI/WI definitions and every widget
// header failed with "'RI' was not declared". This header has NO heavy
// includes (only the spritedrain seam) so the widgets can include it
// directly and independently of the cycle.
#pragma once

#include "sprite_drain.h"

#include <cstdint>

namespace dgf {
namespace hudsp {

namespace sd = dgf::gfx::spritedrain;

// -- raw record access ------------------------------------------------------
inline uint32_t RU(const void* r, uint32_t off) { return sd::recLoad(r, off); }
inline int32_t RI(const void* r, uint32_t off) { return static_cast<int32_t>(sd::recLoad(r, off)); }
inline void WU(void* r, uint32_t off, uint32_t v) { sd::recStore(r, off, v); }
inline void WI(void* r, uint32_t off, int32_t v) { sd::recStore(r, off, static_cast<uint32_t>(v)); }

}  // namespace hudsp
}  // namespace dgf
