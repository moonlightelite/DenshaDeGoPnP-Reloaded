#version 330 core
uniform sampler2D uTex;
uniform sampler2D uMask;
uniform float uFadeOut;
uniform float uAlphaRef;
uniform float uMaskAlpha;
uniform float uFixed8;
in vec2 vTexCoord;
in vec3 vColor;
out vec4 fragColor;
void main() {
    vec4 tex = texture(uTex, vTexCoord);
    float m = texture(uMask, vTexCoord).r;
    float a = 1.0 - uFadeOut;
    if (mix(m, m * a, uMaskAlpha) <= uAlphaRef) discard;
    vec3 c = (tex * vec4(vColor, 1.0)).rgb;
    if (uFixed8 > 0.5 && uMaskAlpha < 0.5) {
        vec3 tb = floor(tex.rgb * 255.0 + 0.5);
        vec3 cb = floor(vColor * 255.0 + 0.5);
        vec3 ab = tb * cb + 128.0;
        c = floor((ab + floor(ab / 256.0)) / 256.0) / 255.0;
    }
    fragColor = vec4(c, mix(a, m * a, uMaskAlpha));
}
