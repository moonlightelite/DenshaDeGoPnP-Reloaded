precision lowp float;
varying lowp vec4 vColor;
uniform lowp float uAlphaRef;
uniform highp sampler2D s_texture[4];
varying highp vec2 vTexCoord;
void main()
{
vec4 col;
highp vec2 uv;
uv = vTexCoord;
col = texture2D( s_texture[0], uv );
col = col*vColor;
gl_FragColor = col;
}
