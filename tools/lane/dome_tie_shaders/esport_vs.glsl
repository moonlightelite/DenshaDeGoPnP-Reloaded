attribute vec3 aPosition;
attribute vec2 aTexCoord;
uniform mat4 uMvp;
uniform vec4 uColor;
varying vec2 vTexCoord;
varying vec4 vColor;
void main() {
    gl_Position = uMvp * vec4(aPosition, 1.0);
    vTexCoord = aTexCoord;
    vColor = uColor;
}
