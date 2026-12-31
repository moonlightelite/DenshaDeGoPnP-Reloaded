// jt22_loader.h — the shipped 22-px Japanese font (cddata/font/jt22.pak).
// Source: jt22.pak — ALLZ -> DAT with 4 objects:
//
//   obj0   13,144 B   the Shift-JIS code deck, 16-byte tag header then
//                     6,564 two-byte codes strictly ascending from 0x8140
//                     (the JIS X 0208 subset the font ships; the deck
//                     position IS the glyph index — the runtime glyph
//                     lookup for a code is a binary search over the deck)
//   obj1   56,848 B   glyph cells 0..208        (209 x 272 B)
//   obj2  806,480 B   glyph cells 209..3,173    (2,965 x 272 B)
//   obj3  922,080 B   glyph cells 3,174..6,563  (3,390 x 272 B)
//
// Each cell = a 272-byte 2-bpp bitmap: 17 rows x 16 bytes (the glyph grid
// ~16 px wide with a 22-px line height; the cell pitch 272 B = 17 x 16
// and the object sizes divide exactly). The 2-bpp values map to the four
// gray steps 0/85/170/255 (the 0x55/0x99/0xee/0xff nibble runs observed
// in the cells). The palette/width detail stays documented; the lookup
// contract (code -> cell) and the cell pitch are locked by the tests.
//
// This is clean-room code written against the shipped files.

#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include "allz.h"
#include "dat_loader.h"

namespace dgf {

struct Jt22Font {
    std::vector<uint16_t> codes;  // ascending SJIS codes (deck order)
    std::vector<uint8_t> cells;   // glyphCount x 272-byte 2-bpp cells
    static constexpr int kCellBytes = 272;
    int glyphCount() const { return static_cast<int>(codes.size()); }

    // The glyph index for a Shift-JIS code: binary search over the
    // ascending deck; -1 when the font does not ship the code.
    int glyphIndex(uint16_t sjis) const {
        int lo = 0, hi = static_cast<int>(codes.size()) - 1;
        while (lo <= hi) {
            const int mid = (lo + hi) / 2;
            if (codes[static_cast<size_t>(mid)] == sjis) return mid;
            if (codes[static_cast<size_t>(mid)] < sjis) lo = mid + 1;
            else hi = mid - 1;
        }
        return -1;
    }

    // Expand a glyph cell into 16x17 RGBA (2-bpp gray: 0/85/170/255,
    // the shipped nibble steps). Returns false when the code is absent.
    bool glyphRgba(uint16_t sjis, uint8_t rgba[16 * 17 * 4]) const {
        const int idx = glyphIndex(sjis);
        if (idx < 0 || static_cast<size_t>(idx) * kCellBytes + kCellBytes >
                           cells.size()) {
            return false;
        }
        const uint8_t* cell = cells.data() + static_cast<size_t>(idx) * kCellBytes;
        static const uint8_t gray[16] = {0, 85, 170, 255, 0, 85, 170, 255,
                                         0, 85, 170, 255, 0, 85, 170, 255};
        for (int r = 0; r < 17; ++r) {
            for (int x = 0; x < 16; ++x) {
                const uint8_t v = cell[r * 16 + x / 2];
                const uint8_t g = gray[(x % 2 == 0) ? (v >> 4) : (v & 0xf)];
                uint8_t* px = rgba + (r * 16 + x) * 4;
                px[0] = px[1] = px[2] = g;
                px[3] = g == 0 ? 0x00 : 0x80;  // the alpha flag convention
            }
        }
        return true;
    }
};

// Decode the jt22.pak (raw ALLZ bytes) into the code deck + cells.
// Returns false on any structure violation (the object counts must sum
// to the deck's code count and every cell pitch must divide exactly).
inline bool decodeJt22Pak(const uint8_t* raw, size_t rawSize, Jt22Font& out) {
    out = Jt22Font{};
    auto body = allzDecompress(raw, rawSize);
    auto dt = parseDat(body.data(), body.size());
    if (dt.entryCount != 4) return false;
    auto d0 = dt.getEntryData(0);
    if (d0.size() < 18) return false;
    const size_t codeCount = (d0.size() - 16) / 2;
    if (codeCount < 256) return false;
    out.codes.reserve(codeCount);
    for (size_t i = 0; i < codeCount; ++i) {
        uint16_t c;
        std::memcpy(&c, d0.data() + 16 + i * 2, 2);
        out.codes.push_back(c);
    }
    // The archive pads the deck tail with zero words; trim them, then the
    // deck must be strictly ascending (the render order).
    while (!out.codes.empty() && out.codes.back() == 0) {
        out.codes.pop_back();
    }
    if (out.codes.size() < 256) return false;
    for (size_t i = 1; i < out.codes.size(); ++i) {
        if (out.codes[i] <= out.codes[i - 1]) return false;
    }
    // Glyph data: objects 1..3, each a whole-cell multiple; the object
    // order obj1 + obj2 + obj3 is the deck's render order.
    for (uint32_t i = 1; i < 4; ++i) {
        auto d = dt.getEntryData(i);
        if (d.size() % Jt22Font::kCellBytes != 0) return false;
        const size_t before = out.cells.size();
        out.cells.resize(before + d.size());
        std::memcpy(out.cells.data() + before, d.data(), d.size());
    }
    if (out.cells.size() / Jt22Font::kCellBytes != out.codes.size()) {
        return false;
    }
    return true;
}

}  // namespace dgf

