// font_trans_image.h — FontTransImage (0x1e2224), the kanji-glyph image
// transform, byte-exact port.
//
// FontTransImage(H_WIN* win, int x, int y, int w, int h, uint32_t, uint32_t,
//                uint32_t* image, ALTexture* altx):
//   Renders the kanji glyph (the `image` buffer of glyph-index nibble pairs)
//   into the target texture (`altx`) at (x, y, w, h). Each source byte holds
//   two glyph indices (high nibble = first half of the row pair, low nibble =
//   second); each is looked up in the kanjiSys CLUT table (r9[1]+0x28, the
//   glyph->colour map) and drawn as a 1-px sprite (the vtable+0x38 draw call).
//
// The ALTexture's vtable methods (the rect getters at +0x60/+0x80, the
// per-pixel draw at +0x38, the flush at +0x6c) and the kanjiSys CLUT table are
// the original's texture-engine internals — host-bindable seams (the clean-room
// does not carry the ALTexture vtable). The pixel-draw loop is ported
// byte-exact (the nibble iteration, the CLUT lookup, the y-advance, the early
// exit at y+h).

#pragma once
#include <cstdint>

namespace dgf {

namespace {

// ── The ALTexture vtable-method seams (host-bound; the clean-room's ALTexture
//    is a minimal wrapper without the original's texture-engine vtable). ─────
// The target texture's rect getter (vtable+0x60, called as (img, 0, &Zero)):
// returns the target image's rect (the dst bounds).
using RectFn = void* (*)(void* img, int, void* outRect);
inline RectFn s_altxDstRect = nullptr;
// The source image's rect getter (the kanji glyph image's GetRect at vtable+0x80):
using SrcRectFn = void* (*)(void* img);
inline SrcRectFn s_altxSrcRect = nullptr;
// The per-pixel draw (the vtable+0x38 call): draws a 1-px sprite into the
// target at (px, py) with the CLUT colour.
using DrawPxFn = void (*)(void* dstRec, int px, int py, int colour, int w, int yEnd, int x0, void* altx);
inline DrawPxFn s_altxDrawPx = nullptr;
// The source-pixel half draw (the vtable+0x38 call with the low nibble):
using DrawPxHalfFn = void (*)(void* dstRec, int px, int py, int colour);
inline DrawPxHalfFn s_altxDrawPxHalf = nullptr;
// The target flush (the vtable+0x6c call after the pixel loop):
using FlushFn = void (*)(void* altx);
inline FlushFn s_altxFlush = nullptr;
// The kanjiSys CLUT table (the glyph->colour map at r9[1]+0x28): indexed by
// the glyph nibble << 2.
inline int* kanjiClutTable() { static int t[64] = {}; return t; }
inline void bindKanjiClutTable(const int* t) {
    for (int i = 0; i < 64; i++) kanjiClutTable()[i] = t[i];
}
inline void bindFontTransImageSeams(RectFn dst, SrcRectFn src, DrawPxFn draw,
                                    DrawPxHalfFn drawHalf, FlushFn flush) {
    s_altxDstRect = dst;
    s_altxSrcRect = src;
    s_altxDrawPx = draw;
    s_altxDrawPxHalf = drawHalf;
    s_altxFlush = flush;
}

}  // namespace

// FontTransImage (0x1e2224) — the byte-exact port.
inline void fontTransImage(void* /*win*/, int x0, int y0, int w, int h,
                           uint32_t /*arg6*/, uint32_t /*arg7*/,
                           const uint8_t* image, void* altx) {
    // The target image's rect (vtable+0x60) + the source glyph image's rect
    // (vtable+0x80) — both host-bound (the clean-room's ALTexture has no
    // texture-engine vtable). The rect values feed the dst-record setup.
    void* dstRect = s_altxDstRect ? s_altxDstRect(const_cast<void*>(static_cast<const void*>(image)), 0, nullptr) : nullptr;
    void* srcRect = s_altxSrcRect ? s_altxSrcRect(const_cast<void*>(static_cast<const void*>(image))) : nullptr;
    (void)dstRect;
    (void)srcRect;
    if (h == 0) {
        // The y-loop is skipped; just flush.
        if (s_altxFlush) s_altxFlush(altx);
        return;
    }
    const int yEnd = y0 + h;
    const int halfW = (w + (w >> 31)) >> 1;  // (w + (w u>> 31)) s>> 1 (rounded)
    int y = y0;
    const uint8_t* row = image;
    for (int i = halfW; i != 0; --i) {
        const uint8_t* rowEnd = row + i;  // i + r6 (the row's end)
        int px = x0 + 1;
        do {
            const uint8_t pixel = *row++;
            // The high nibble (the first half of the row pair):
            const int colourHi = kanjiClutTable()[(pixel >> 4) << 2];
            if (s_altxDrawPx) {
                s_altxDrawPx(altx, px, y, colourHi, halfW, yEnd, x0, altx);
            }
            // The low nibble (the second half):
            const int colourLo = kanjiClutTable()[(pixel & 0xf) << 2];
            if (s_altxDrawPxHalf) {
                s_altxDrawPxHalf(altx, px - 1, y, colourLo);
            }
            px += 2;
        } while (row != rowEnd);
        ++y;
        if (y == yEnd) break;
    }
    // The target flush (vtable+0x6c):
    if (s_altxFlush) s_altxFlush(altx);
}

}  // namespace dgf
