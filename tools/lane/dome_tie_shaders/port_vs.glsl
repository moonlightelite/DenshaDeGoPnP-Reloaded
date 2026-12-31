#version 330 core
in vec3 aPosition;
in vec2 aTexCoord;
in vec3 aColor;
uniform mat4 uMvp;
uniform vec3 uGlCam;
uniform float uFogStart;
uniform float uFogEnd;
uniform float uZOffset;
out vec2 vTexCoord;
out vec3 vColor;
out float vFog;
void main() {
    gl_Position = uMvp * vec4(aPosition, 1.0);
    vTexCoord = aTexCoord;
    vColor = aColor;
    vFog = 0.0;
    if (uFogEnd > uFogStart) {
        float d = distance(aPosition, uGlCam);
        vFog = clamp((d - uFogStart) / (uFogEnd - uFogStart), 0.0, 1.0);
    }
    gl_Position.z += uZOffset;
}
