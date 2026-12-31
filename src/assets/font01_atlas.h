// font01_atlas.h — the shipped HUD digit font (cddata/font/font01.txm).
// The TXM decodes to a 512x57 strip of 32 glyph cells at a strict 16-px
// pitch (font01AtlasDecode segments them); cells 0-9 ARE the digits 0-9
// in order — shape-confirmed by the raster art (cell 1..5 render the
// classic 8-bar "1".."5" faces, cell 0 is the ring "0" with the lightest
// ink count of the ten, and the ink-count census 177/361/397/453/511/471
// marks the ascending layout). The strip is the D5 "gamespman digit
// table" family: the twin-readout + diatime glyph source.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include "texture_mesh.h"

namespace dgf {

struct Font01Glyph {
    int inkMinX = 0;      // ink bounding box within the 16-px cell
    int inkMaxX = 0;
    int inkMinY = 0;
    int inkMaxY = 0;
    int inkCount = 0;     // alpha>40 pixel census
};

struct Font01Atlas {
    int width = 0;                       // 512
    int height = 0;                      // 57
    std::vector<uint8_t> rgba;           // RGBA8, atlas raster
    Font01Glyph glyphs[32] = {};         // the 32 cells, cell k at x=k*16
    bool valid = false;

    bool hasDigit(int d) const { return valid && d >= 0 && d <= 9; }
    // The strip pitch: glyph cell k starts at x = k * kCellPitch.
    static constexpr int kCellPitch = 16;
};

// Decode a font01.txm (ALLZ-wrapped or raw TXM) and segment the glyph
// strip. Returns false on a TXM/decode failure.
inline bool decodeFont01Atlas(const uint8_t* data, size_t size,
                              Font01Atlas& out) {
    out = Font01Atlas{};
    try {
        auto [w, h, rgba] = decodeTxmToRgba(data, size);
        if (w != 512 || h != 57) return false;   // the shipped strip size
        out.width = w;
        out.height = h;
        out.rgba = std::move(rgba);
        const int pitch = Font01Atlas::kCellPitch;
        for (int c = 0; c < 32; ++c) {
            Font01Glyph& g = out.glyphs[c];
            g.inkMinX = 16; g.inkMaxX = -1;
            g.inkMinY = 57; g.inkMaxY = -1;
            for (int y = 0; y < 57; ++y) {
                for (int x = 0; x < 16; ++x) {
                    const size_t pi = (static_cast<size_t>(y) * w +
                                       c * pitch + x) * 4;
                    if (out.rgba[pi + 3] > 40) {
                        g.inkCount++;
                        if (x < g.inkMinX) g.inkMinX = x;
                        if (x > g.inkMaxX) g.inkMaxX = x;
                        if (y < g.inkMinY) g.inkMinY = y;
                        if (y > g.inkMaxY) g.inkMaxY = y;
                    }
                }
            }
        }
        out.valid = out.glyphs[0].inkCount > 0 &&
                    out.glyphs[9].inkCount > 0 &&
                    out.glyphs[1].inkCount > 0;
    } catch (...) {
        out = Font01Atlas{};
        return false;
    }
    return out.valid;
}

}  // namespace dgf
