#pragma once

namespace dgf {
// Shared by the renderer and the GPU framebuffer regression. The caller
// supplies the GLSL version, as the renderer supports several GL contexts.
inline constexpr const char* kTexturedFragmentShader = R"GLSL(
uniform sampler2D uTex;
uniform sampler2D uMask;
uniform vec4 uColor;
// uAlphaRef: the discard threshold (the renderer sets 0.5 for every draw
// except the oki mask draws, which use the original's 128/255). GLSL ES has
// no uniform initialisers, so the renderer sets it after link.
// uMaskAlpha: 1 = output the mask as alpha (the original's col.a = s1.r),
// 0 = the texture's own alpha.
uniform float uAlphaRef;
uniform float uMaskAlpha;
// uAlphaForce: 1 = the fragment alpha is uColor.a alone (the ORIG's
// no-discard train pass, col.a = uColor.a), independent of the base
// texture's alpha AND of the unit-1 mask. The under-frame band (the
// bogie/wheel cells) needs this: its atlas cells are masked out, the atlas
// carries alpha 0 there, and tex.a * uColor.a blends the whole band to
// nothing on every driver (the wheels missing above the rails). Default 0
// = the masked/unmasked alpha law above.
uniform float uAlphaForce;
in vec2 vTexCoord;
out vec4 fragColor;
void main() {
    // Byte-exact to the original's world FS (measured 2026-09-19, .134):
    //   col = texture2D(s0,uv); col.a = texture2D(s1,uv).r; col *= vColor;
    //   if (a <= uAlphaRef) discard;
    // s1 = the EC1A secondary alpha mask (unit 1); masked-out atlas cells
    // decode to black ETC1 and are discarded -> continuous textured ground
    // instead of solid black triangles. NO fog, NO gamma in this pass.
    vec4 tex = texture(uTex, vTexCoord);
    float m = texture(uMask, vTexCoord).r;
    // Masked draws (uMaskAlpha = 1, the original's prog 7): col.a = mask * vColor.a and
    // the alpha test compares THAT product, so a faded object dissolves instead of
    // blending once mask * fade <= uAlphaRef (GL trace of the original: prog 7 FS
    // `col.a = tex1.r; col *= vColor; if (col.a <= uAlphaRef) discard`).
    // Unmasked draws keep the plain mask test (the white mask never discards).
    if (mix(m, m * uColor.a, uMaskAlpha) <= uAlphaRef) discard;
    float a = tex.a * uColor.a;
    fragColor = vec4(tex.rgb * uColor.rgb,
                     mix(mix(a, m * uColor.a, uMaskAlpha), uColor.a, uAlphaForce));
}
)GLSL";

// The 2D menu-sprite fragment shader — the original's prog 1 FS
// (measured 2026-09-27 via a glShaderSource LD_PRELOAD capture on .134):
//   col = texture2D(s_texture[0], uv); col *= vColor;
// No second sampler, NO mask, NO discard. The mask/discard in
// kTexturedFragmentShader belongs to the WORLD pass only (original
// progs 7/16/17, the EC1A secondary alpha mask). Reusing it for the menu
// sprite batch made the backdrop photo (and any sprite whose unit-1 mask
// sampled dark) discard to nothing — the missing-menu-photo bug.
inline constexpr const char* kSpriteFragmentShader = R"GLSL(
uniform sampler2D uTex;
uniform vec4 uColor;
in vec2 vTexCoord;
out vec4 fragColor;
void main() {
    vec4 tex = texture(uTex, vTexCoord);
    fragColor = vec4(tex.rgb * uColor.rgb, tex.a * uColor.a);
}
)GLSL";
}
