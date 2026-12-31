// backdrop_reduce.h — box-filtered reduction of a decoded RGB8 atlas.
//
// Why this exists (2026-08-12m): the station-result panel (shortReplayMapFunc
// modes 0-6) draws a real-art backdrop stretched across the whole framebuffer.
// Sampling the 4096x4096 scene atlas at that size is an extreme minification
// with no mip chain: on the test machine's Broadcom V3D every fragment missed
// the texture cache and the frame cost 2.3 SECONDS, so the ~600-frame walk
// after every station stop took minutes of wall clock and looked like a freeze
// (the run never appeared to leave the first platform).
//
// The renderer therefore uploads a reduced copy for the backdrop. Keeping the
// reduction here — free function, no GL, no SDL — is what makes it testable.

#pragma once
#include <cstdint>
#include <vector>

namespace dgf {

// Integer block-average reduction of an RGB8 image down to <= maxDim on both
// axes (power-of-two block steps, so the result is a plain mip level of the
// source). Returns the pixels; outW/outH receive the reduced dimensions.
// An empty result means the input was empty/degenerate.
inline std::vector<uint8_t> reduceRgb8(const uint8_t* rgb8, int w, int h,
                                       int maxDim, int& outW, int& outH) {
    outW = 0;
    outH = 0;
    if (!rgb8 || w <= 0 || h <= 0 || maxDim <= 0) return {};
    int step = 1;
    while ((w / step > maxDim || h / step > maxDim) && step < w && step < h) {
        step *= 2;
    }
    const int dw = (w / step > 0) ? w / step : 1;
    const int dh = (h / step > 0) ? h / step : 1;
    std::vector<uint8_t> out(static_cast<size_t>(dw) * dh * 3, 0);
    for (int y = 0; y < dh; ++y) {
        for (int x = 0; x < dw; ++x) {
            uint32_t acc[3] = {0, 0, 0};
            uint32_t n = 0;
            for (int by = 0; by < step; ++by) {
                const int sy = y * step + by;
                if (sy >= h) break;
                for (int bx = 0; bx < step; ++bx) {
                    const int sx = x * step + bx;
                    if (sx >= w) break;
                    const size_t si = (static_cast<size_t>(sy) * w + sx) * 3;
                    acc[0] += rgb8[si + 0];
                    acc[1] += rgb8[si + 1];
                    acc[2] += rgb8[si + 2];
                    ++n;
                }
            }
            if (n == 0) n = 1;
            const size_t di = (static_cast<size_t>(y) * dw + x) * 3;
            out[di + 0] = static_cast<uint8_t>(acc[0] / n);
            out[di + 1] = static_cast<uint8_t>(acc[1] / n);
            out[di + 2] = static_cast<uint8_t>(acc[2] / n);
        }
    }
    outW = dw;
    outH = dh;
    return out;
}

}  // namespace dgf
