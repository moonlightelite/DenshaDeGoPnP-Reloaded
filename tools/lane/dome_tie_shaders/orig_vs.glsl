uniform mat4 uMVPMatrix;
uniform vec4 uColor;
attribute vec4 aColor;
varying vec4 vColor;
uniform highp sampler2D s_texture[4];
uniform mat2 uTextureMatrix;
uniform vec2 uTextureTrans;
uniform vec2 uUVOffset;
attribute vec2 aTexCoord;
varying vec2 vTexCoord;
uniform float uZOffset;
attribute vec4 aPosition;
vec3 p_eye;
vec3 n;
vec4 trpos;
const float c_zero = 0.0;
const float c_one = 1.0;
const int index_zero = 0;
const int index_one = 1;
const int index_two = 2;
const int index_three= 3;
void main()
{
vec4 postmp,postmp2;
vec3 nortmp,nortmp2;
int ibidx,ibidx2;
float w2;
trpos = aPosition;
gl_Position = uMVPMatrix * aPosition;
vTexCoord = uTextureMatrix * aTexCoord;
vTexCoord = vTexCoord + uUVOffset+ uTextureTrans;
vColor = aColor * uColor;
gl_Position.z += uZOffset;
}
