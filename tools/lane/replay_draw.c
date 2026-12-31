// replay.c - replay ONE recorded draw of the original (blob from replay_extract.py) on llvmpipe with the original's shaders and state; writes the 1280x720 colour buffer as PPM.
// gcc -O1 -o replay replay.c -lEGL -lGLESv2 -lX11 -lm ; ./replay blob.bin out.ppm [blend=1] [fmt=etc1|rgba8]
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <X11/Xlib.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef GL_ETC1_RGB8_OES
#define GL_ETC1_RGB8_OES 0x8D64
#endif

static const char* VS =
    "uniform mat4 uMVPMatrix; uniform vec4 uColor; attribute vec4 aColor; varying vec4 vColor;\n"
    "uniform mat2 uTextureMatrix; uniform vec2 uTextureTrans; uniform vec2 uUVOffset; attribute vec2 aTexCoord; varying vec2 vTexCoord;\n"
    "uniform float uZOffset; attribute vec4 aPosition;\n"
    "void main(){ gl_Position = uMVPMatrix * aPosition; vTexCoord = uTextureMatrix * aTexCoord; vTexCoord = vTexCoord + uUVOffset + uTextureTrans;\n"
    "vColor = aColor * uColor; gl_Position.z += uZOffset; }\n";
static const char* FS =
    "precision lowp float; varying lowp vec4 vColor; uniform lowp float uAlphaRef; uniform highp sampler2D s_texture[4]; varying highp vec2 vTexCoord;\n"
    "void main(){ vec4 col; highp vec2 uv; uv = vTexCoord; col = texture2D( s_texture[0], uv ); col = col*vColor; gl_FragColor = col; }\n";

static GLuint mk(GLenum t, const char* s) {
    GLuint h = glCreateShader(t);
    glShaderSource(h, 1, &s, 0);
    glCompileShader(h);
    GLint ok = 0;
    glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
    if (!ok) { char b[2048]; glGetShaderInfoLog(h, 2048, 0, b); fprintf(stderr, "shader: %s\n", b); exit(2); }
    return h;
}

// plain ETC1 decode (spec) used only for the "rgba8" variant
static const int TAB[8][4] = {{2, 8, -2, -8}, {5, 17, -5, -17}, {9, 29, -9, -29}, {13, 42, -13, -42}, {18, 60, -18, -60}, {24, 80, -24, -80}, {33, 106, -33, -106}, {47, 183, -47, -183}};
static int cl(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static void etc1(const unsigned char* b, unsigned char out[4][4][3]) {
    int flip = b[3] & 1, diff = (b[3] >> 1) & 1, base[2][3];
    for (int c = 0; c < 3; ++c) {
        if (diff) { int b1 = b[c] >> 3, d = b[c] & 7; if (d & 4) d -= 8; int b2 = b1 + d; if (b2 < 0) b2 = 0; if (b2 > 31) b2 = 31; base[0][c] = (b1 << 3) | (b1 >> 2); base[1][c] = (b2 << 3) | (b2 >> 2); }
        else { base[0][c] = (b[c] >> 4) * 17; base[1][c] = (b[c] & 15) * 17; }
    }
    int tbl[2] = {(b[3] >> 5) & 7, (b[3] >> 2) & 7};
    unsigned msb = (b[4] << 8) | b[5], lsb = (b[6] << 8) | b[7];
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
        int bit = x * 4 + y, code = (((msb >> bit) & 1) << 1) | ((lsb >> bit) & 1);
        int half = flip ? (y >= 2) : (x >= 2), m = TAB[tbl[half]][code];
        for (int c = 0; c < 3; ++c) out[y][x][c] = (unsigned char)cl(base[half][c] + m);
    }
}

int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb");
    if (!f) return 1;
    int hdr[7];
    fread(hdr, 4, 7, f);
    const int nv = hdr[0], pd = hdr[1], ud = hdr[2], ni = hdr[3], tw = hdr[4], th = hdr[5], tb = hdr[6];
    float* pos = malloc(4 * nv * pd); float* uv = malloc(4 * nv * ud); uint16_t* idx = malloc(2 * (ni + 2));
    fread(pos, 4, nv * pd, f); fread(uv, 4, nv * ud, f); fread(idx, 2, ni, f);
    if ((ni * 2) % 4) { uint16_t pad; fread(&pad, 2, 1, f); }
    float mvp[16], col[4], tm[4], tt[2], uo[2], zo;
    fread(mvp, 4, 16, f); fread(col, 4, 4, f); fread(tm, 4, 4, f); fread(tt, 4, 2, f); fread(uo, 4, 2, f); fread(&zo, 4, 1, f);
    unsigned char* tex = malloc(tb); fread(tex, 1, tb, f); fclose(f);
    const int blend = argc > 3 ? atoi(argv[3]) : 1;
    const char* fmt = argc > 4 ? argv[4] : "etc1";

    const int FW = 1280, FH = 720;
    Display* dpy = XOpenDisplay(0);
    Window win = XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, FW, FH, 0, 0, 0);
    XMapWindow(dpy, win); XSync(dpy, 0);
    EGLDisplay ed = eglGetDisplay((EGLNativeDisplayType)dpy);
    eglInitialize(ed, 0, 0); eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfgAttr[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig cfg; EGLint nc = 0;
    eglChooseConfig(ed, cfgAttr, &cfg, 1, &nc);
    EGLSurface es = eglCreateWindowSurface(ed, cfg, win, 0);
    EGLint ctxAttr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ec = eglCreateContext(ed, cfg, EGL_NO_CONTEXT, ctxAttr);
    eglMakeCurrent(ed, es, es, ec);
    GLuint pr = glCreateProgram();
    glAttachShader(pr, mk(GL_VERTEX_SHADER, VS));
    glAttachShader(pr, mk(GL_FRAGMENT_SHADER, FS));
    glBindAttribLocation(pr, 0, "aColor"); glBindAttribLocation(pr, 1, "aTexCoord"); glBindAttribLocation(pr, 2, "aPosition");
    glLinkProgram(pr); glUseProgram(pr);
    glUniformMatrix4fv(glGetUniformLocation(pr, "uMVPMatrix"), 1, 0, mvp);
    glUniform4fv(glGetUniformLocation(pr, "uColor"), 1, col);
    glUniformMatrix2fv(glGetUniformLocation(pr, "uTextureMatrix"), 1, 0, tm);
    glUniform2fv(glGetUniformLocation(pr, "uTextureTrans"), 1, tt);
    glUniform2fv(glGetUniformLocation(pr, "uUVOffset"), 1, uo);
    glUniform1f(glGetUniformLocation(pr, "uZOffset"), zo);
    glUniform1i(glGetUniformLocation(pr, "s_texture[0]"), 0);
    GLuint t; glGenTextures(1, &t); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (!strcmp(fmt, "etc1")) {
        glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_ETC1_RGB8_OES, tw, th, 0, tb, tex);
    } else {
        unsigned char* rgb = malloc(tw * th * 3);
        for (int by = 0; by < th / 4; ++by) for (int bx = 0; bx < tw / 4; ++bx) {
            unsigned char o[4][4][3]; etc1(tex + 8 * (by * (tw / 4) + bx), o);
            for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) memcpy(rgb + 3 * ((by * 4 + y) * tw + bx * 4 + x), o[y][x], 3);
        }
        if (!strcmp(fmt, "rgba8")) {
            unsigned char* rgba = malloc(tw * th * 4);
            for (int i = 0; i < tw * th; ++i) { memcpy(rgba + 4 * i, rgb + 3 * i, 3); rgba[4 * i + 3] = 255; }
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        } else {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
        }
    }
    glViewport(0, 0, FW, FH);
    glClearColor(0, 0, 0, 0); glClearDepthf(1.0f); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
    if (blend) { glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); } else glDisable(GL_BLEND);
    glVertexAttrib4f(0, 1, 1, 1, 1);
    glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    glVertexAttribPointer(1, ud, GL_FLOAT, 0, 0, uv);
    glVertexAttribPointer(2, pd, GL_FLOAT, 0, 0, pos);
    glDrawElements(GL_TRIANGLES, ni, GL_UNSIGNED_SHORT, idx);
    glFinish();
    unsigned char* px = malloc(FW * FH * 4);
    glReadPixels(0, 0, FW, FH, GL_RGBA, GL_UNSIGNED_BYTE, px);
    FILE* o = fopen(argv[2], "wb");
    fprintf(o, "P6\n%d %d\n255\n", FW, FH);
    for (int y = FH - 1; y >= 0; --y) for (int x = 0; x < FW; ++x) fwrite(px + 4 * (y * FW + x), 1, 3, o);
    fclose(o);
    printf("wrote %s (nv %d pd %d ni %d tex %dx%d %s blend %d)\n", argv[2], nv, pd, ni, tw, th, fmt, blend);
    return 0;
}
