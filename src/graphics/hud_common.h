// hud_common.h - shared helpers for the original in-game HUD (procGameSp
// family) ports. See hud_gamesp.h for the driver and local/research/
// area_hud_render_2026-10-17.md for the architecture notes.
//
// The HUD sprites are the original's raw 0x78-byte `__sortsprite` records
// (entrySprite 0x1b1724 / entryFastSprite 0x1b15f8, pool spBuff). Every widget
// writes record words directly by offset, exactly like the original:
//   +0x04 active   +0x08 depth   +0x0c flags     +0x10 window handle
//   +0x18 x  +0x1c y   +0x20 width  +0x24 height  +0x28/+0x2c source u/v offset
//   +0x30/+0x38/+0x40/+0x48 the four quad colour words (RGB | alpha<<24;
//   only +0x30 is consumed by sortSprite 0x1b1350)   +0x50 texture handle
//   +0x54/+0x58 crop (pivot)  +0x5c/+0x60 scale (0x1000 = 1.0)  +0x64 rotation.
// A widget's sprites are attached to a group (entrySprAttachID/setSprAttach)
// whose base position is eased by a slowdown move (entrySprMoveSlowdown), and
// their alpha is rewritten every frame by the widget's proc.
#pragma once

#include "../gamelogic/game_loop.h"
#include "../gamelogic/native_ports.h"
#include "game2d_pkg.h"
#include "hud_feed.h"

#include <cstdint>
#include <cstring>

#include "hud_recops.h"
namespace dgf {
namespace hudsp {

namespace sd = dgf::gfx::spritedrain;
using SprGroup = dgf::gfx::SprAttachGroup;
using SprSub = dgf::gfx::SprAttachSub;

// (2026-10-23) The raw record accessors moved to hud_recops.h (the
// cycle-free header; this header includes it and keeps the same names
// visible — the definitions are NOT repeated here to avoid the clash).
// (The `using` declarations below re-export the recops definitions into
// this namespace unconditionally; the recops header's own definitions
// already live in dgf::hudsp, so a plain include suffices.)

// The four quad colour words of a record (+0x30/+0x38/+0x40/+0x48; each is
// followed by a high word at +0x34/+0x3c/+0x44/+0x4c that the HUD zeroes).
inline void colorWords(void* r, uint32_t w30, uint32_t w38, uint32_t w40, uint32_t w48) {
    WU(r, 0x30, w30); WU(r, 0x34, 0);
    WU(r, 0x38, w38); WU(r, 0x3c, 0);
    WU(r, 0x40, w40); WU(r, 0x44, 0);
    WU(r, 0x48, w48); WU(r, 0x4c, 0);
}
// "rec[w] = (rec[w] & 0xffffff) | a" for the four colour words (the common
// alpha write of every proc epilogue; `a` is already shifted into bits 24..31).
inline void setAlphaWords(void* r, uint32_t a) {
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    for (uint32_t off : kOff) WU(r, off, (RU(r, off) & 0xffffffu) | a);
}
// The original's "round half away /128" idiom for a non-negative or negative
// product: `v + 0x7f` when negative, then arithmetic >> 7.
inline int r128(int v) { return (v < 0 ? v + 0x7f : v) >> 7; }

// -- package handles --------------------------------------------------------
inline void* gamespmanPkg() {
    auto* s = nativeGameSession();
    return s ? s->gameSpMan : nullptr;
}
inline void* bigTxmPkg() {
    auto* s = nativeGameSession();
    return s ? s->spManTxmBig : nullptr;
}
inline void* headMem(int id) { return getTxmDatHead(gamespmanPkg(), id); }   // getTxmDatHead(gamespman, id)
inline void* headBig(int id) { return getTxmDatHead(bigTxmPkg(), id); }      // getTxmDatHead(DAT_006d4b98, id)

// The TXM head behind a record's +0x50 handle.
inline const uint16_t* recHead(const void* rec) {
    return static_cast<const uint16_t*>(spResolveHandle(static_cast<uint32_t>(RU(rec, 0x50))));
}

// -- the shared fade clock ----------------------------------------------------
// gameSpAnim (0x6d4ba0): 0..0x80, +4 per frame while gameSpFlg (0x6d4ba4) == 1.
inline int gameSpAnim() {
    auto* s = nativeGameSession();
    return s ? s->gameSpAnim : 0;
}

// -- attach / move group helpers ---------------------------------------------
inline SprGroup* grp(void* g) { return static_cast<SprGroup*>(g); }
inline SprSub* grpSubs(void* g) { return g ? static_cast<SprSub*>(grp(g)->sub_ptr) : nullptr; }
// `*(int*)(sprmove + 0x34) == 1` of the originals (SprMoveEntry::done, the
// slowdown move reached its target).
inline bool moveDone(void* mv) {
    return mv && static_cast<dgf::SprMoveEntry*>(mv)->done == 1;
}

}  // namespace hudsp
}  // namespace dgf
