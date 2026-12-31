// src/graphics/dal_model_getlast.h — DALModelGetLast, the byte-exact getter for
// the last-drawn model.
//
// Source of truth: Ghidra program `dgf` — `DALModelGetLast` @ 0x19ae68
// (decompiled in docs/GFX_PORT_SCOPE.md):
//
//     undefined4 DALModelGetLast(void) {
//         return LastModel;   // an ALNode* (written by DALModelDraw)
//     }
//
// 64-bit re-implementation: LastModel is the process-global the original
// DALModelDraw writes after every model draw (0x6c8c60, an ALNode*). It is
// re-abstracted here as a uintptr_t token (the 64-bit ALNode* width), kept in a
// function-local-static (no real global symbol). `setLastModel` is the
// test/host seam that models DALModelDraw's assignment; DALModelGetLast is the
// byte-exact getter (returns the last model). In the host, DALModelDraw's last
// assignment wires this token; in the byte-exact test, setLastModel stands in
// for it.
#pragma once

#include <cstdint>

namespace dgf {
namespace gfx {

// The last model (the original's LastModel / 0x6c8c60 static, an ALNode*).
// Re-abstracted as a uintptr_t token (the 64-bit ALNode* width).
inline uintptr_t& lastModel() {
    static uintptr_t m = 0;
    return m;
}
// Test/host seam: set the last model (models DALModelDraw's `LastModel = node`).
inline void setLastModel(uintptr_t node) { lastModel() = node; }

// DALModelGetLast (0x19ae68): returns the last model (the byte-exact getter).
inline uintptr_t DALModelGetLast() { return lastModel(); }

}  // namespace gfx
}  // namespace dgf
