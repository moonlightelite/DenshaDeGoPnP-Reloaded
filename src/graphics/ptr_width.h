// src/graphics/ptr_width.h — the host pointer width for the ABI layout
// asserts, shared by every src/graphics/ layout header.
//
// Host pointer width in bytes: 4 on 32-bit (x86-32 / armhf — matching the
// original N-Gage ABI), 8 on 64-bit. Every pointer-sensitive ABI assert in
// the layout headers is expressed in terms of kPtr so the same source builds
// for both the 32-bit target and a 64-bit host.
//
// One definition at namespace dgf level (NOT per-file): a per-file kPtr at
// dgf:: (map_init.h / map_set.h) and one at dgf::gfx:: (sprite_system.h) are
// both redefinitions / ambiguous references once game_view.h's
// `namespace dgf { using namespace gfx; }` bridges the two levels.
#pragma once

#include <cstddef>

namespace dgf {

inline constexpr size_t kPtr = sizeof(void*);

}  // namespace dgf
