// gltie.c - micro test of the 1-level ties: the original's fragment shader (981cac1ae6e42086) and vertex shader (66410dd2d7e9da06) on llvmpipe, a flat texture of value v
// uploaded as RGBA8 / ETC1 (compressed) / RGBA4444 / RGB565 / RGB8, drawn with uColor = k/128 on every channel; prints the output byte for every (v, k).
// gcc -O1 -o gltie gltie.c -lEGL -lGLESv2 -lX11
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <X11/Xlib.h>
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

// an ETC1 block that decodes to the flat value v (all 16 texels), or 0 when none found: differential mode, base5 e = (b<<3)|(b>>2), pixel = e + table[cw][idx]
static const int ETC_TAB[8][4] = {{2, 8, -2, -8}, {5, 17, -5, -17}, {9, 29, -9, -29}, {13, 42, -13, -42}, {18, 60, -18, -60}, {24, 80, -24, -80}, {33, 106, -33, -106}, {47, 183, -47, -183}};
static int etcBlock(int v, unsigned char out[8]) {
    for (int cw = 0; cw < 8; ++cw)
        for (int idx = 0; idx < 4; ++idx)
            for (int b = 0; b < 32; ++b) {
                int e = (b << 3) | (b >> 2);
                int p = e + ETC_TAB[cw][idx];
                if (p < 0) p = 0;
                if (p > 255) p = 255;
                if (p != v) continue;
                out[0] = out[1] = out[2] = (unsigned char)(b << 3);   // base5, diff3 = 0
                out[3] = (unsigned char)((cw << 5) | (cw << 2) | (1 << 1));   // cw1, cw2, diff = 1, flip = 0
                // pixel index bits: idx = (msb << 1) | lsb, msb plane in bytes 4-5, lsb plane in bytes 6-7 (all 16 pixels the same)
                unsigned msb = (idx >> 1) & 1 ? 0xffff : 0, lsb = (idx & 1) ? 0xffff : 0;
                out[4] = (unsigned char)(msb >> 8); out[5] = (unsigned char)msb;
                out[6] = (unsigned char)(lsb >> 8); out[7] = (unsigned char)lsb;
                return 1;
            }
    return 0;
}

int main(int argc, char** argv) {
    const int W = 8, H = 8;
    Display* dpy = XOpenDisplay(0);
    if (!dpy) { fprintf(stderr, "no X\n"); return 1; }
    Window win = XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, 1024, 16, 0, 0, 0);
    XMapWindow(dpy, win);
    XSync(dpy, 0);
    EGLDisplay ed = eglGetDisplay((EGLNativeDisplayType)dpy);
    eglInitialize(ed, 0, 0);
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfgAttr[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_NONE};
    EGLConfig cfg; EGLint nc = 0;
    eglChooseConfig(ed, cfgAttr, &cfg, 1, &nc);
    EGLint r, g, b, a, d;
    eglGetConfigAttrib(ed, cfg, EGL_RED_SIZE, &r); eglGetConfigAttrib(ed, cfg, EGL_GREEN_SIZE, &g); eglGetConfigAttrib(ed, cfg, EGL_BLUE_SIZE, &b);
    eglGetConfigAttrib(ed, cfg, EGL_ALPHA_SIZE, &a); eglGetConfigAttrib(ed, cfg, EGL_DEPTH_SIZE, &d);
    printf("config RGBA %d%d%d%d depth %d\n", r, g, b, a, d);
    EGLSurface es = eglCreateWindowSurface(ed, cfg, win, 0);
    EGLint ctxAttr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ec = eglCreateContext(ed, cfg, EGL_NO_CONTEXT, ctxAttr);
    eglMakeCurrent(ed, es, es, ec);
    printf("GL_VERSION %s\nGL_RENDERER %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    const char* ext = (const char*)glGetString(GL_EXTENSIONS);
    printf("ETC1 ext: %d  dither enabled: %d\n", strstr(ext, "OES_compressed_ETC1_RGB8_texture") != 0, glIsEnabled(GL_DITHER));
    GLint rb = 0, gb = 0, bb = 0;
    glGetIntegerv(GL_RED_BITS, &rb); glGetIntegerv(GL_GREEN_BITS, &gb); glGetIntegerv(GL_BLUE_BITS, &bb);
    printf("RED/GREEN/BLUE_BITS %d %d %d\n", rb, gb, bb);

    GLuint pr = glCreateProgram();
    glAttachShader(pr, mk(GL_VERTEX_SHADER, VS));
    glAttachShader(pr, mk(GL_FRAGMENT_SHADER, FS));
    glBindAttribLocation(pr, 0, "aColor");
    glBindAttribLocation(pr, 1, "aTexCoord");
    glBindAttribLocation(pr, 2, "aPosition");
    glLinkProgram(pr);
    glUseProgram(pr);
    GLint uMvp = glGetUniformLocation(pr, "uMVPMatrix"), uCol = glGetUniformLocation(pr, "uColor"), uTM = glGetUniformLocation(pr, "uTextureMatrix");
    GLint uTT = glGetUniformLocation(pr, "uTextureTrans"), uUO = glGetUniformLocation(pr, "uUVOffset"), uZ = glGetUniformLocation(pr, "uZOffset");
    GLint uS = glGetUniformLocation(pr, "s_texture[0]");
    const float I4[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float I2[4] = {1, 0, 0, 1};
    glUniformMatrix4fv(uMvp, 1, 0, I4);
    glUniformMatrix2fv(uTM, 1, 0, I2);
    glUniform2f(uTT, 0, 0); glUniform2f(uUO, 0, 0); glUniform1f(uZ, 0); glUniform1i(uS, 0);
    glDisable(GL_DEPTH_TEST);
    if (argc > 1 && argv[1][0] == 'b') {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        printf("BLEND on\n");
    }
    glVertexAttrib4f(0, 1, 1, 1, 1);
    glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);

    const int NK = 129;   // uColor = k / 128
    const int mode_count = 5;
    const char* mname[] = {"RGBA8", "ETC1", "RGBA4444", "RGB565", "RGB8"};
    static unsigned char res[5][256][129][3];
    int ok_[5][256];
    memset(ok_, 0, sizeof ok_);
    for (int mode = 0; mode < mode_count; ++mode) {
        for (int v = 0; v < 256; ++v) {
            GLuint tex; glGenTextures(1, &tex);
            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            int have = 1;
            if (mode == 0) {
                unsigned char px[8 * 8 * 4]; for (int i = 0; i < 64; ++i) { px[4 * i] = px[4 * i + 1] = px[4 * i + 2] = (unsigned char)v; px[4 * i + 3] = 255; }
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
            } else if (mode == 1) {
                unsigned char blk[8];
                if (!etcBlock(v, blk)) have = 0;
                else { unsigned char data[32]; for (int i = 0; i < 4; ++i) memcpy(data + 8 * i, blk, 8);
                       glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_ETC1_RGB8_OES, W, H, 0, 32, data); }
            } else if (mode == 2) {   // only values the 4-bit channel can hold: v = 17 * n
                if (v % 17) have = 0;
                else { unsigned n = v / 17; unsigned short px[64]; for (int i = 0; i < 64; ++i) px[i] = (unsigned short)((n << 12) | (n << 8) | (n << 4) | 15);
                       glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, px); }
            } else if (mode == 3) {   // RGB565 (r, b 5 bit; g 6 bit): only values it expands to exactly: use v5 = v>>3 expanded, matches when v is a 565 expansion of all three equal channels
                unsigned r5 = v >> 3, g6 = v >> 2; if ((((r5 << 3) | (r5 >> 2)) != (unsigned)v) || (((g6 << 2) | (g6 >> 4)) != (unsigned)v)) have = 0;
                else { unsigned short px[64]; for (int i = 0; i < 64; ++i) px[i] = (unsigned short)((r5 << 11) | (g6 << 5) | r5);
                       glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, W, H, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, px); }
            } else {
                unsigned char px[8 * 8 * 3]; for (int i = 0; i < 192; ++i) px[i] = (unsigned char)v;
                glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, W, H, 0, GL_RGB, GL_UNSIGNED_BYTE, px);
            }
            if (!have) { glDeleteTextures(1, &tex); continue; }
            ok_[mode][v] = 1;
            glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
            for (int k = 0; k < NK; ++k) {
                const float L = (float)k / 128.0f;
                glUniform4f(uCol, L, L, L, 1.0f);
                // a 4 x 4 pixel quad at x = 4k .. 4k+4 (window 1024 x 16)
                const float x0 = -1.0f + 2.0f * (4 * k) / 1024.0f, x1 = -1.0f + 2.0f * (4 * k + 4) / 1024.0f;
                const float y0 = -1.0f, y1 = -1.0f + 2.0f * 4 / 16.0f;
                const float qv[] = {x0, y0, x1, y0, x1, y1, x0, y0, x1, y1, x0, y1};
                const float tc[] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
                glVertexAttribPointer(2, 2, GL_FLOAT, 0, 0, qv);
                glVertexAttribPointer(1, 2, GL_FLOAT, 0, 0, tc);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
            glFinish();
            static unsigned char row[1024 * 4];
            glReadPixels(0, 1, 1024, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
            for (int k = 0; k < NK; ++k) { unsigned char* p = row + 4 * (4 * k + 2); res[mode][v][k][0] = p[0]; res[mode][v][k][1] = p[1]; res[mode][v][k][2] = p[2]; }
            glDeleteTextures(1, &tex);
        }
    }
    // report: for each pair of modes, the number of (v, k) cells that differ, and the first few differing cells
    for (int m = 0; m < mode_count; ++m) {
        int cells = 0; for (int v = 0; v < 256; ++v) if (ok_[m][v]) cells += NK;
        printf("mode %-9s: %d textures, %d cells\n", mname[m], 0, cells);
    }
    for (int m = 1; m < mode_count; ++m) {
        int diff = 0, tot = 0;
        for (int v = 0; v < 256; ++v) {
            if (!ok_[0][v] || !ok_[m][v]) continue;
            for (int k = 0; k < NK; ++k) {
                ++tot;
                if (res[0][v][k][0] != res[m][v][k][0] || res[0][v][k][1] != res[m][v][k][1]) { if (diff < 12) printf("  %s v=%d k=%d: RGBA8 %d, %s %d\n", mname[m], v, k, res[0][v][k][0], mname[m], res[m][v][k][0]); ++diff; }
            }
        }
        printf("RGBA8 vs %s: %d of %d cells differ\n", mname[m], diff, tot);
    }
    // the tie of the Osaki roof: texel 64, light 117/128
    for (int m = 0; m < mode_count; ++m)
        if (ok_[m][64]) printf("texel 64 x 117/128 (exact 58.5): %s -> %d\n", mname[m], res[m][64][117][0]);
    // the exact-tie census: cells where v * k / 128 has a .5 fraction (v * k odd multiple of 64 .. i.e. (v*k) % 128 == 64) and what each mode returns (rounded down / up)
    for (int m = 0; m < mode_count; ++m) {
        int down = 0, up = 0, n = 0;
        for (int v = 0; v < 256; ++v) {
            if (!ok_[m][v]) continue;
            for (int k = 0; k < NK; ++k) {
                if ((v * k) % 128 != 64) continue;
                const int lo = (v * k) / 128;
                ++n;
                if (res[m][v][k][0] == lo) ++down; else if (res[m][v][k][0] == lo + 1) ++up;
            }
        }
        printf("exact .5 ties, %-9s: %d cells, rounded down %d, up %d\n", mname[m], n, down, up);
    }
    return 0;
}
