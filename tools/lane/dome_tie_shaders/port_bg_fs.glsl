#version 330 core
uniform sampler2D uTex;
uniform sampler2D uMask;
in vec2 vTexCoord;
in vec4 vColor;
out vec4 fragColor;
void main() {
    vec4 col = texture(uTex, vTexCoord);
    col.a = texture(uMask, vTexCoord).r;
    fragColor = col * vColor;
}
