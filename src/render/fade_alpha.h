// fade_alpha.h - the fade alpha a faded oki / rain draw hands to its fragment shader.
//
// The original draws a faded object as a direct draw with uColor.a = the fade alpha itself (local/research/direct_draws_depth_2026-11-11.md). The port's producers hold that alpha and used to
// hand over uFadeOut = 1 - alpha, which the fragment shader turned back into 1 - uFadeOut: 1 - alpha is a multiple of 2^-24 in float32 (it lies in [0.5, 1) for alpha < 0.5), so the shader's
// alpha was only as exact as that, up to 21 ulp off (alpha 0.0085). tools/lane/wld_fade_cmp.py measured 25 of 32 distinct fade alphas of the matched Osaki frame as bit-exact members of the original's
// set (sqa p2_252, same camera), the other 7 1 .. 21 ulp off. The shaders now take `uFadeAlpha` whenever `uFadeOut != 0` (uFadeOut = 0: opaque, alpha 1).
#pragma once

namespace dgf::render {

// legacy = DGF_FADE_LEGACY=1 (opt-out kept until the landing gate passed): the alpha the former convention delivered
inline float fadeAlphaOut(float alpha, bool legacy) { return legacy ? 1.0f - (1.0f - alpha) : alpha; }

}  // namespace dgf::render
