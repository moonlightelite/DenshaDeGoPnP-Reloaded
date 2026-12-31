// wire_alpha.h - the per-strip alpha and alpha-test constants of the overhead wire pass (trRilRendWall2 0x206b0c, called from trRilRendSight 0x206f3c).
//
// trRilRendWall2 (Ghidra and Binary Ninja agree) drops a strip whose view depth z (the CUR record transformed by the view matrix) is below -80, gives it
// base alpha 128 while z < _WallDispLimit * 0.5, then (limit - z) * 1.8285714 clamped to 128 up to z = limit, and drops it at 0: the alpha goes into the
// model command's colour (WinSetDBBaseAlphaF, colour = _BaseColor * 1/128), i.e. into uColor.a of the draw. The material's alpha-reference byte is not
// touched: every program-7 draw of the original's GL trace carries uAlphaRef 0.50196 = 128/255 whatever its uColor.a (0.177 .. 0.642 in the strips of the
// Osaki / Tokaido start frames), and the world fragment shader is `col.a = mask; col *= vColor; if (col.a <= uAlphaRef) discard`, i.e. a texel survives
// when mask * uColor.a > 128/255.
#pragma once

namespace dgf {
namespace wirealpha {

// the traced uAlphaRef of the masked world programs (material alpha-reference byte 128)
constexpr float kRef = 128.0f / 255.0f;

// trRilRendWall2's strip alpha (0..128) for the view depth `vz`; false = the strip is not drawn.
inline bool stripAlpha8(float vz, float wallDispLimit, float* a8) {
    if (vz < -80.0f) return false;
    float v = 128.0f;
    if (vz >= wallDispLimit * 0.5f) {
        if (vz >= wallDispLimit) return false;
        v = (wallDispLimit - vz) * 1.8285714f;
        if (v > 128.0f) v = 128.0f;
        if (v == 0.0f) return false;
    }
    *a8 = v;
    return true;
}

// the renderer's texlit fragment test (uMaskAlpha = 1): the texel is discarded when mask * alpha <= uAlphaRef
inline bool discards(float mask, float alpha, float uAlphaRef) { return mask * alpha <= uAlphaRef; }

// a strip whose alpha is at or below the reference can discard nothing but everything (mask <= 1): the CPU drops the strip
inline bool stripInvisible(float alpha) { return alpha <= kRef; }

// the uAlphaRef the pass sends for a strip of alpha `a`: the constant. (Dividing it by `a` applied the fade twice; legacy = the old behaviour, A/B only.)
inline float uAlphaRefFor(float a, bool legacy) { return legacy ? kRef / a : kRef; }

}  // namespace wirealpha
}  // namespace dgf
