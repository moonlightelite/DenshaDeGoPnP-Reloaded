// gltie2.c - ETC1 (compressed) versus RGBA8 (decoded) sampling with LINEAR filtering on llvmpipe, the original's shaders.
// Random ETC1 blocks -> (1) read the decoded texels back with a NEAREST 1:1 pass, (2) upload the same texels as RGBA8, (3) draw both magnified 8x with LINEAR and uColor = L, compare.
// gcc -O1 -o gltie2 gltie2.c -lEGL -lGLESv2 -lX11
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

static GLint uCol;
static void quad(int x0, int y0, int x1, int y1, int fw, int fh) {   // pixel rectangle [x0,x1) x [y0,y1) of a fw x fh framebuffer, texcoords 0..1
    const float X0 = -1.0f + 2.0f * x0 / fw, X1 = -1.0f + 2.0f * x1 / fw, Y0 = -1.0f + 2.0f * y0 / fh, Y1 = -1.0f + 2.0f * y1 / fh;
    const float qv[] = {X0, Y0, X1, Y0, X1, Y1, X0, Y0, X1, Y1, X0, Y1};
    const float tc[] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
    glVertexAttribPointer(2, 2, GL_FLOAT, 0, 0, qv);
    glVertexAttribPointer(1, 2, GL_FLOAT, 0, 0, tc);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

int main(int argc, char** argv) {
    const int FW = 1024, FH = 256;
    Display* dpy = XOpenDisplay(0);
    Window win = XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, FW, FH, 0, 0, 0);
    XMapWindow(dpy, win);
    XSync(dpy, 0);
    EGLDisplay ed = eglGetDisplay((EGLNativeDisplayType)dpy);
    eglInitialize(ed, 0, 0);
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfgAttr[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_NONE};
    EGLConfig cfg; EGLint nc = 0;
    eglChooseConfig(ed, cfgAttr, &cfg, 1, &nc);
    EGLSurface es = eglCreateWindowSurface(ed, cfg, win, 0);
    EGLint ctxAttr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ec = eglCreateContext(ed, cfg, EGL_NO_CONTEXT, ctxAttr);
    eglMakeCurrent(ed, es, es, ec);
    printf("GL_RENDERER %s\n", glGetString(GL_RENDERER));
    GLuint pr = glCreateProgram();
    glAttachShader(pr, mk(GL_VERTEX_SHADER, VS));
    glAttachShader(pr, mk(GL_FRAGMENT_SHADER, FS));
    glBindAttribLocation(pr, 0, "aColor"); glBindAttribLocation(pr, 1, "aTexCoord"); glBindAttribLocation(pr, 2, "aPosition");
    glLinkProgram(pr); glUseProgram(pr);
    uCol = glGetUniformLocation(pr, "uColor");
    const float I4[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, I2[4] = {1, 0, 0, 1};
    glUniformMatrix4fv(glGetUniformLocation(pr, "uMVPMatrix"), 1, 0, I4);
    glUniformMatrix2fv(glGetUniformLocation(pr, "uTextureMatrix"), 1, 0, I2);
    glUniform2f(glGetUniformLocation(pr, "uTextureTrans"), 0, 0); glUniform2f(glGetUniformLocation(pr, "uUVOffset"), 0, 0);
    glUniform1f(glGetUniformLocation(pr, "uZOffset"), 0); glUniform1i(glGetUniformLocation(pr, "s_texture[0]"), 0);
    glDisable(GL_DEPTH_TEST);
    glVertexAttrib4f(0, 1, 1, 1, 1);
    glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    const int TW = 16, TH = 16;   // 4 x 4 blocks
    srand(argc > 1 ? atoi(argv[1]) : 1);
    unsigned char blocks[16 * 8];
    for (int i = 0; i < 16 * 8; ++i) blocks[i] = (unsigned char)(rand() & 255);
    // keep the differential-mode blocks legal (base5 + signed delta3 inside 0..31): fix the delta bits to 0..3 when it would overflow
    for (int b = 0; b < 16; ++b) {
        unsigned char* p = blocks + 8 * b;
        if (p[3] & 2) {   // diff bit
            for (int c = 0; c < 3; ++c) {
                int base = p[c] >> 3, dl = p[c] & 7; if (dl >= 4) dl -= 8;
                if (base + dl < 0 || base + dl > 31) p[c] = (unsigned char)(p[c] & 0xf8);
            }
        }
    }
    GLuint t1, t2;
    glGenTextures(1, &t1);
    glBindTexture(GL_TEXTURE_2D, t1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_ETC1_RGB8_OES, TW, TH, 0, sizeof blocks, blocks);
    // (1) the decoded texels: 1:1 NEAREST pass at (0..15, 0..15), uColor 1
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    glUniform4f(uCol, 1, 1, 1, 1);
    quad(0, 0, TW, TH, FW, FH);
    unsigned char dec[16 * 16 * 4];
    glFinish();
    glReadPixels(0, 0, TW, TH, GL_RGBA, GL_UNSIGNED_BYTE, dec);
    unsigned char rgba[16 * 16 * 4];
    for (int i = 0; i < 16 * 16; ++i) { rgba[4 * i] = dec[4 * i]; rgba[4 * i + 1] = dec[4 * i + 1]; rgba[4 * i + 2] = dec[4 * i + 2]; rgba[4 * i + 3] = 255; }
    glGenTextures(1, &t2);
    glBindTexture(GL_TEXTURE_2D, t2);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TW, TH, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glBindTexture(GL_TEXTURE_2D, t1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // (3) magnify 7.9x (non power of two steps give all sorts of fractions) with L from a short list
    static const float Ls[] = {1.0f, 0.9140625f, 0.9453125f, 0.6484375f, 0.5f, 0.3515625f, 0.201502f};
    int totalPx = 0, diffPx = 0, diffOne = 0, diffMore = 0;
    for (size_t li = 0; li < sizeof Ls / sizeof Ls[0]; ++li) {
        unsigned char out[2][128 * 128 * 4];
        for (int which = 0; which < 2; ++which) {
            glBindTexture(GL_TEXTURE_2D, which == 0 ? t1 : t2);
            glClear(GL_COLOR_BUFFER_BIT);
            glUniform4f(uCol, Ls[li], Ls[li], Ls[li], 1.0f);
            quad(0, 0, 127, 127, FW, FH);   // 127 px for 16 texels: 7.9375 px per texel
            glFinish();
            glReadPixels(0, 0, 128, 128, GL_RGBA, GL_UNSIGNED_BYTE, out[which]);
        }
        int d1 = 0, dm = 0;
        for (int i = 0; i < 128 * 128; ++i) {
            for (int c = 0; c < 3; ++c) {
                int a = out[0][4 * i + c], b = out[1][4 * i + c];
                if (a != b) { if (abs(a - b) == 1) ++d1; else ++dm; break; }
            }
        }
        printf("L=%.6f: ETC1 vs decoded RGBA8, pixels differing by 1 level: %d, by more: %d (of %d)\n", Ls[li], d1, dm, 127 * 127);
        diffOne += d1; diffMore += dm; totalPx += 127 * 127; diffPx += d1 + dm;
    }
    printf("total %d px, differing %d (one level %d, more %d)\n", totalPx, diffPx, diffOne, diffMore);
    return 0;
}
