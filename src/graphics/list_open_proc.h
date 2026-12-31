// list_open_proc.h - the open state of the menu lists (_putmenuopen0 0x21ed78, MMenu_Main's gate 1 of the subtype-0 menus: TOP, Museum, Options
// list and the line lists), ported from the original binary (Ghidra and Binary Ninja read side by side). The host's list builder (gl_renderer.h,
// buildMenuSpriteScreen) creates the rows, arrows and the title; this header is what _putmenuopen0 does besides that.
//
// _putmenuopen0 (called once per menu tick while the menu's state is 1, "open"):
//   field_28 == 0 (the first call): Tablemenu_Create, the rows (Entry_MenuCommandSprite_0 + the entry move retargeted onto the grid + Command_Color_Open),
//       entrySprShade(row plate, 5) + shadeAlpha(shade, 0x60, 0x13) for every visible row (coma_shade[row]), the two cursor arrows
//       (Entry_MenuArrowSprite: spawn at x 0x2ee, the move towards the row, entrySprShade(arrow, 10) + shadeAlpha(shade, 0x80, 0xc) = Arrow_shade[k]),
//       then for k = 0, 1:  r = rand();  the arrow's target y = row y - 0x14 + (r % 2) * 0x28;  rand_cursor[k] = (r % 2) * 100 + rand() % 8 + 6
//   every call (also the first, after the above): Allmenu_Arrow_Stmove(wk): when field_28 == rand_cursor[k] % 100 the arrow k is retargeted to
//       row y + (rand_cursor[k] < 100 ? 0x14 : -0x14) (the opposite side of the first target);  field_28 += 1;
//       if (field_28 <= 0x14) Command_Color_0(wk, field_28) (the colours fade in from 5 % to 100 % over 20 ticks);  returns field_28 > 0x14 (0x15 calls)
//   0x21f2a0 .. the rand() calls are libc's: the original binary links glibc's TYPE_3 generator and never calls srand, so the sequence is the default
//       seed-1 one (1804289383, 846930886, 1681692777, ...); one list open consumes four draws, whatever the menu type.
//
// Not here: the colours (Command_Color_0 needs the host's row groups: gl_renderer.h listColors), the rows themselves, the title (inTitPut(4) with the
// same title glyph makes procTitPut jump to counter 0x11: the host re-runs only the labels).
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "../gamelogic/libc_rand.h"
#include "../gamelogic/native_ports.h"

namespace dgf {
namespace listopen {

constexpr int kOpenTicks = 0x15;         // the open state returns 1 at field_28 == 0x15
constexpr int kColorTicks = 0x14;        // Command_Color_0 runs for field_28 1 .. 0x14

// -- libc rand() of glibc (TYPE_3, seed 1) ---------------------------------------------------------------------------------------------------------------
using GlibcRand = libcrand::GlibcRand;                 // gamelogic/libc_rand.h: glibc's seed-1 rand() stream, one per process like libc's
inline GlibcRand& rng() { return libcrand::stream(); }
// the rand() draws the original's process made before the first menu open of a run (title, effects: other callers of rand are initTitle's getRand(2),
// entryCar, ScreenEffectInitMirage, getRand ...). The mg_tt capture dumped the arrows' rand_cursor words (0x6f59f0: sign * 100 + delay + 6 per arrow)
// at every stop: its opens are the consecutive groups of four draws 36, 40, 44, 48, 52 (TOP, Museum, TOP re-open, Yamanote line, TOP re-open:
// rand_cursor (106,108), (111,113), (7,10), (108,112), (110,7)); the title's second visit took three more draws, so the next TOP open is 59, the
// Options list 63 (106,112), the Display page's Allmenu_Arrow_Inmove 67 (107,110) and the list re-open 71 (112,112); then the Default dialog's list
// re-opens after Esc, No and Yes, 75 (108,9), 79 (13,10), 83 (10,9): the same launch, one group of four per open. The options0 capture was another
// launch: its first open took the draws 114 .. 117 (the page walk's re-open 126 .. 129), so the count before the first open differs from launch to
// launch (36 and 114) and is a harness knob (DGF_LIST_OPEN_DRAWS) when a capture is compared.
constexpr int kDrawsBeforeFirstOpen = 36;
inline int draw() {
    static bool skipped = false;
    if (!skipped) {
        skipped = true;
        int n = kDrawsBeforeFirstOpen;
        if (const char* e = std::getenv("DGF_LIST_OPEN_DRAWS")) n = std::atoi(e);   // diagnostic (default off): a harness that boots into a later menu
        rng().advanceTo(static_cast<uint32_t>(n));   // draws the title phase already took (the menu photograph's) count: the stream is shared
    }
    return rng().next();
}

// -- the state of one open ---------------------------------------------------------------------------------------------------------------------------
struct Cursor {
    int sign = 0;      // rand() % 2
    int value = 0;     // rand_cursor[k] = sign * 100 + rand() % 8 + 6
};
struct Open {
    bool active = false;
    int f28 = 0;       // the menu work's frame counter (+0x1c)
    Cursor cur[2];
    void* rowShade[4] = {};   // coma_shade[] of the visible rows (entrySprShade(plate, 5))
};
inline Open& st() {
    static Open o;
    return o;
}

// the four rand() draws of one _putmenuopen0 first call: (sign, delay) per arrow
inline void drawCursors(Open& o) {
    int s[2], d[2];
    for (int k = 0; k < 2; ++k) {
        s[k] = draw();
        d[k] = draw();
    }
    // diagnostic (default off): DGF_LIST_OPEN_FORCE=s0,d0,s1,d1 replaces the draws of every open (harness fits of the arrows' random start)
    if (const char* e = std::getenv("DGF_LIST_OPEN_FORCE")) {
        int f[4] = {0, 0, 0, 0};
        std::sscanf(e, "%d,%d,%d,%d", &f[0], &f[1], &f[2], &f[3]);
        s[0] = f[0]; d[0] = f[1]; s[1] = f[2]; d[1] = f[3];
    }
    for (int k = 0; k < 2; ++k) {
        o.cur[k].sign = s[k] % 2;
        o.cur[k].value = (s[k] % 2) * 100 + d[k] % 8 + 6;
    }
}
// the open of a list that is not driven by this module (the TOP menu, the Museum, the line lists keep the host's older build): the draws are still taken
inline void burnDraws() {
    Open scratch;
    drawCursors(scratch);
}

// Entry_MenuArrowSprite's tail for list arrows: Arrow_shade[k] = entrySprShade(sprite, 10); shadeAlpha(shade, 0x80, 0xc)
inline void* arrowTrail(void* arrowSprite) {
    if (!arrowSprite) return nullptr;
    void* sh = reinterpret_cast<void*>(entrySprShade(arrowSprite, 10));
    shadeAlpha(sh, 0x80, 0xc);
    return sh;
}

// the first call: the shades of the rows' plates and the random start of the arrows. `grid` = pmenufunc0 {x, y, dx, dy}; the arrows' moves were
// created by Entry_MenuArrowSprite with the target (row x, row y).
inline void begin(Open& o, void* const plates[4], int visible, const int grid[4], int top, int sel, void* const arrowMove[2]) {
    o = Open{};
    o.active = true;
    for (int i = 0; i < visible && i < 4; ++i) {
        if (!plates[i]) continue;
        void* sh = reinterpret_cast<void*>(entrySprShade(plates[i], 5));
        shadeAlpha(sh, 0x60, 0x13);
        o.rowShade[i] = sh;
    }
    drawCursors(o);
    const int rowX = grid[0] - grid[2] * (sel - top);
    const int rowY = (grid[3] + 0x38) * (sel - top) + grid[1];
    for (int k = 0; k < 2; ++k)
        if (arrowMove[k]) setSprMoveTo(arrowMove[k], rowX, rowY - 0x14 + o.cur[k].sign * 0x28);
}

// Allmenu_Arrow_Stmove (0x21ec19) + the counter of the tail of _putmenuopen0. Returns true when the open state is over (field_28 > 0x14 after the
// increment); `colorFrame` receives field_28 after the increment when Command_Color_0 is due (1 .. 0x14), else -1.
inline bool step(Open& o, const int grid[4], int top, int sel, void* const arrowMove[2], int& colorFrame) {
    const int rowX = grid[0] - grid[2] * (sel - top);
    const int rowY = (grid[3] + 0x38) * (sel - top) + grid[1];
    for (int k = 0; k < 2; ++k)
        if (o.f28 == o.cur[k].value % 100 && arrowMove[k])
            setSprMoveTo(arrowMove[k], rowX, rowY + (o.cur[k].value < 100 ? 0x14 : -0x14));
    ++o.f28;
    colorFrame = o.f28 <= kColorTicks ? o.f28 : -1;
    if (o.f28 > kColorTicks) {
        o.active = o.f28 < kOpenTicks;
        return o.f28 >= kOpenTicks;
    }
    return false;
}

// Free_Sprite(0) of the list: the row shades and the arrow trails (clones before the parents)
inline void cancelShades(Open& o) {
    for (void*& sh : o.rowShade)
        if (sh) cancelSprShade(&sh);
    for (auto& sh : menu_arrow_detail::arrow_shade)
        if (sh) cancelSprShade(&sh);
    menu_arrow_detail::arrow_shade[0] = menu_arrow_detail::arrow_shade[1] = nullptr;
}

}  // namespace listopen
}  // namespace dgf
