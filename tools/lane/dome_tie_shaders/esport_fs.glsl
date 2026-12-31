precision highp float;
uniform sampler2D uTex;
uniform sampler2D uMask;
varying vec2 vTexCoord;
varying vec4 vColor;
void main() {
    vec4 col = texture2D(uTex, vTexCoord);
    col.a = texture2D(uMask, vTexCoord).r;
    gl_FragColor = col * vColor;
}
