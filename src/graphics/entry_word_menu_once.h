// src/graphics/entry_word_menu_once.h - the byte-exact port of
// entryWordMenuOnce (0x22481d), the one-shot wrapper over entryWordMenu.
//
// Source of truth: Ghidra program `dgf` - entryWordMenuOnce @ 0x22481d (Thumb;
// the disassembly lists the entry at 0x22481c, 7 instructions, body to
// 0x224832). Raw disassembly (GROUND TRUTH), verified:
//
//   0022481c: push {r3,lr}
//   0022481e: bl 0x224668                entryWordMenu(r0)
//   00224822: movw r3,#0x258             \
//   00224826: movw r2,#0x3e7              r2 = 0x3e7 = 999
//   0022482a: movt r3,#0x6f               r3 = 0x6fd258 (BASE)
//   0022482e: str.w r2,[r3,#0xfc0]        [BASE+0xfc0] = 999 -> W+0xac = 999
//   00224832: pop {r3,pc}
//
// 0x6fd258 + 0xfc0 = 0x6fe218 = W + 0xac (the _172 / tail-A field, which
// entryWordMenu's tail sets to 1). entryWordMenuOnce OVERWRITES it with 999
// after the call - the "once" marker distinguishing a one-shot entry from the
// normal 1.
//
// The port calls impl_entryWordMenu (the shared cluster seam lives there) and
// then stores 999 at W+0xac.
#pragma once

#include "entry_word_menu.h"

#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <cstdint>

namespace dgf {

// impl_entryWordMenuOnce - the one-shot wrapper (0x22481c, 7 instr).
inline void impl_entryWordMenuOnce(char* s) {
    using namespace gfx::wordmenu;
    impl_entryWordMenu(s);
    // 0022482e: [BASE+0xfc0] = 999 -> W + 0xac = 999.
    wr32(host().arena, K_TAILA, 999);
}

}  // namespace dgf
