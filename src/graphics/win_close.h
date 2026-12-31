// win_close.h — WinClose (0x195b80), the window teardown, byte-exact port.
//
// WinClose(H_WIN* win):
//   1. Search the window list (0x96 entries at _WindowList, 0x6c7d10) for `win`
//      and null the matching entry.
//   2. Read win+0x334 (the window's mat block) and decrement _WindowNum
//      (0x6c8174).
//   3. If the mat block is non-zero, build a DALScreenCommand (opcode 1, the
//      destroy command) with the window's field pointers (0x338/0x33c/0x340/
//      0x344) + the mat block, and add it (DALScreenAdd).
//   4. Free the window (Xfree).
//
// The window list (_WindowList, 0x6c7d10, 0x96 entries) and the window count
// (_WindowNum, 0x6c8174) are module globals the clean-room does not carry —
// modelled as file-static mirrors (the original's zero-init state). The
// DALScreenCommand destroy (opcode 1) reuses the existing dal_screen.h
// infrastructure. The Xfree is the host's free (the window is a heap block).

#pragma once
#include <cstdint>
#include <cstdlib>
#include "graphics/dal_screen.h"  // DALScreenCommand, DALScreenAdd

namespace dgf {

namespace {

// ── The window list (0x6c7d10, 0x96 entries) and count (0x6c8174) mirrors ───
constexpr int kWindowListSize = 0x96;
inline uint32_t* windowListMirror() {
    static uint32_t list[kWindowListSize] = {};
    return list;
}
inline int32_t& windowNumMirror() {
    static int32_t n = 0;
    return n;
}
inline void bindWindowList(const uint32_t* list, int32_t num) {
    if (list) for (int i = 0; i < kWindowListSize; i++) windowListMirror()[i] = list[i];
    windowNumMirror() = num;
}

}  // namespace

// WinClose (0x195b80) — the byte-exact port.
inline void* winClose(uint32_t win) {
    // 1. Search the window list for `win` and null the matching entry.
    for (int i = 0; i < kWindowListSize; i++) {
        if (windowListMirror()[i] == win) {
            windowListMirror()[i] = 0;
            break;
        }
    }
    // 2. Read win+0x334 (the mat block) and decrement _WindowNum.
    const uint8_t* h = reinterpret_cast<const uint8_t*>(win);
    const uint32_t matBlock = *reinterpret_cast<const uint32_t*>(h + 0x334);
    windowNumMirror() -= 1;
    // 3. If the mat block is non-zero, build the destroy DALScreenCommand
    //    (opcode 1) + add it.
    if (matBlock != 0) {
        DALScreenCommand cmd = {};
        cmd.opcode = 1;  // the destroy case
        cmd.screen2Id = matBlock;  // the screen ID to destroy
        cmd.lightSlots[0] = reinterpret_cast<uintptr_t>(const_cast<uint8_t*>(h) + 0x338);
        cmd.lightSlots[1] = reinterpret_cast<uintptr_t>(const_cast<uint8_t*>(h) + 0x33c);
        cmd.lightSlots[2] = reinterpret_cast<uintptr_t>(const_cast<uint8_t*>(h) + 0x340);
        cmd.lightSlots[3] = reinterpret_cast<uintptr_t>(const_cast<uint8_t*>(h) + 0x344);
        cmd.updaters[0] = matBlock;  // the mat block (the var_e0_1 store)
        DALScreenAdd(cmd);
    }
    // 4. Free the window (Xfree).
    void* freed = reinterpret_cast<void*>(win);
    std::free(freed);
    return freed;
}

}  // namespace dgf
