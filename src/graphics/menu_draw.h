// src/graphics/menu_draw.h — the original MMenu's MISSING sprite-layer seams,
// ported byte-exact from the `dgf` (PSP ARM32) decompiles, for the reimpl.
//
// The reimpl already has (in native_ports.h / sprite_system.h):
//   setSprAttach  (0x20d920), resetSprAttach (0x20d97d), the sprite-attach
//   pool allocation, procSprMove/procSprAttach/procSprShade.
//
// This file provides only the seams the reimpl lacks, so the host can bind
// the entry_detail function pointers in entry_menu_sprites.h:
//   entrySprAttachID     @ 0x0020d89c (4 params) — the group claim
//   entrySprMoveSlowdown @ 0x0020da18 (5 params) — the lerp record
//   getTxmDatHead        @ 0x00213ffc (2 params) — the texture lookup
//   entrySprite          @ 0x001b1724 (3 params) — the sort-pool sprite
//   entrySprShade        @ 0x0020dd14 (2 params) — the shade
//   shadeAlpha           @ 0x0020e364 (3 params) — the shade alpha

#pragma once

#include "gamelogic/core_types.h"
#include "gamelogic/native_ports.h"
#include <cstring>
#include <cstdint>

namespace dgf {
namespace gfx {

// ── The sort pool (spBuff) — a fixed array of sprite records ──────────────
// The original's _sortsprite is 0x58 bytes (32-bit); on the 64-bit reimpl the
// pointer fields widen. The drain (sortSprite @ 0x1b1350) reads: +0x00 active,
// +0x04 flags, +0x08 tex, +0x0c depthRaw, +0x18 posX, +0x1c posY, +0x5c scaleX,
// +0x60 scaleY. The host drains the pool per frame -> drawLectPlane.
struct MenuSpriteRec {
    int      active;      // +0x00
    int      flags;       // +0x04
    void*    tex;         // +0x08 (the US DAT page pointer)
    int      depthRaw;    // +0x10 (depth*256)
    int      posX;        // +0x18
    int      posY;        // +0x1c
    int      width;       // +0x20
    int      height;      // +0x24
    int      glyph;       // the US DAT index (texture lookup)
    int      pad;
};
static constexpr int kMenuSpritePoolMax = 128;
inline MenuSpriteRec* menuSpritePoolArr() {
    static MenuSpriteRec pool[kMenuSpritePoolMax];
    return pool;
}

// ── Seam: entrySprite @ 0x001b1724 ─────────────────────────────────────────
// Claim a free sort-pool sprite. Returns the sprite ptr or 0.
inline MenuSpriteRec* menuEntrySprite(void* tex, int depthRaw, int width,
                                       int height, int glyph) {
    auto* pool = menuSpritePoolArr();
    for (int i = 0; i < kMenuSpritePoolMax; ++i) {
        if (pool[i].active == 0) {
            auto* r = &pool[i];
            r->active = 1;
            r->flags = 0x21;
            r->tex = tex;
            r->depthRaw = depthRaw;
            r->width = width;
            r->height = height;
            r->glyph = glyph;
            return r;
        }
    }
    return nullptr;
}
inline void menuResetSpritePool() {
    auto* pool = menuSpritePoolArr();
    for (int i = 0; i < kMenuSpritePoolMax; ++i) pool[i].active = 0;
}

// ── Seam: getTxmDatHead @ 0x00213ffc ───────────────────────────────────────
// Look up a texture by glyph index. The host binds the US-pack table.
using MenuTextureTableFn = const void* (*)(int glyph);
inline MenuTextureTableFn s_menuTextureTable = nullptr;
inline void bindMenuTextureTable(MenuTextureTableFn f) { s_menuTextureTable = f; }
inline void* menuGetTxmDatHead(void* dat, int glyph) {
    (void)dat;
    if (!s_menuTextureTable) return nullptr;
    return const_cast<void*>(s_menuTextureTable(glyph));
}

// ── Seam: entrySprShade @ 0x0020dd14 ───────────────────────────────────────
// 2026-10-17 (menus_b): the REAL entrySprShade (native_ports.h shade system
// block). It returns the claimed _sprshade GROUP (0 when the pool is not
// initialised / exhausted), released through cancelSprShade. (Until
// 2026-10-17 this stub handed back the sprite itself: no clones, so none of the
// original's menu trails existed, and cancelSprShade wrote into the next pool
// record.) The full-width pointer is kept (LP64).
inline uintptr_t menuEntrySprShade(void* sprite, int index) {
    return dgf::entrySprShade(sprite, index);
}

// ── Seam: shadeAlpha @ 0x0020e364 ──────────────────────────────────────────
// 2026-10-17 (menus_b): the real alpha ramp over the shade's clone sprites.
inline void menuShadeAlpha(void* shade, int alpha, int mode) {
    dgf::shadeAlpha(shade, alpha, mode);
}

// ── Seam: entrySprMoveSlowdown @ 0x0020da18 ────────────────────────────────
// Register the coordinates with the live movement pool; procSprMove only
// advances registered entries. Ghidra + BN 0x20da18 take TWO pointers.
inline void* menuEntrySprMoveSlowdown(void* x, void* y, int targetX,
                                       int targetY, float factor) {
    return dgf::entrySprMoveSlowdown(x, y, targetX, targetY, factor);
}

}  // namespace gfx
}  // namespace dgf
