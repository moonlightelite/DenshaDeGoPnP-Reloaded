#version 330 core
in vec3 aPosition;
in vec2 aTexCoord;
uniform mat4 uMvp;
uniform vec4 uColor;
out vec2 vTexCoord;
out vec4 vColor;
void main() {
    gl_Position = uMvp * vec4(aPosition, 1.0);
    vTexCoord = aTexCoord;
    vColor = uColor;
}
