// gltie3.c - dump N random valid ETC1 blocks and llvmpipe's decoded texels (NEAREST 1:1 readback) to etc1_dump.bin: 32 x 32 blocks = 128 x 128 texels per texture, 8 textures.
// layout: per texture: 1024 blocks * 8 bytes, then 128*128*4 RGBA bytes (row 0 = bottom of the readback, i.e. texel row 0 first as drawn with v=0 at y=0).
// gcc -O1 -o gltie3 gltie3.c -lEGL -lGLESv2 -lX11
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

int main(int argc, char** argv) {
    const int FW = 256, FH = 256;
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
    GLuint pr = glCreateProgram();
    glAttachShader(pr, mk(GL_VERTEX_SHADER, VS));
    glAttachShader(pr, mk(GL_FRAGMENT_SHADER, FS));
    glBindAttribLocation(pr, 0, "aColor"); glBindAttribLocation(pr, 1, "aTexCoord"); glBindAttribLocation(pr, 2, "aPosition");
    glLinkProgram(pr); glUseProgram(pr);
    const float I4[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, I2[4] = {1, 0, 0, 1};
    glUniformMatrix4fv(glGetUniformLocation(pr, "uMVPMatrix"), 1, 0, I4);
    glUniformMatrix2fv(glGetUniformLocation(pr, "uTextureMatrix"), 1, 0, I2);
    glUniform2f(glGetUniformLocation(pr, "uTextureTrans"), 0, 0); glUniform2f(glGetUniformLocation(pr, "uUVOffset"), 0, 0);
    glUniform1f(glGetUniformLocation(pr, "uZOffset"), 0); glUniform1i(glGetUniformLocation(pr, "s_texture[0]"), 0);
    glUniform4f(glGetUniformLocation(pr, "uColor"), 1, 1, 1, 1);
    glDisable(GL_DEPTH_TEST);
    glVertexAttrib4f(0, 1, 1, 1, 1);
    glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    const int TW = 128, TH = 128;
    FILE* f = fopen("etc1_dump.bin", "wb");
    srand(argc > 1 ? atoi(argv[1]) : 7);
    for (int t = 0; t < 8; ++t) {
        static unsigned char blocks[1024 * 8];
        for (int i = 0; i < 1024 * 8; ++i) blocks[i] = (unsigned char)(rand() & 255);
        for (int b = 0; b < 1024; ++b) {
            unsigned char* p = blocks + 8 * b;
            if (p[3] & 2) {   // diff bit set: keep base5 + delta3 inside 0..31 (an ETC1 stream never leaves it)
                for (int c = 0; c < 3; ++c) {
                    int base = p[c] >> 3, dl = p[c] & 7; if (dl >= 4) dl -= 8;
                    if (base + dl < 0 || base + dl > 31) p[c] = (unsigned char)(p[c] & 0xf8);
                }
            }
        }
        GLuint tex; glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_ETC1_RGB8_OES, TW, TH, 0, sizeof blocks, blocks);
        glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
        const float X0 = -1.0f, X1 = -1.0f + 2.0f * TW / FW, Y0 = -1.0f, Y1 = -1.0f + 2.0f * TH / FH;
        const float qv[] = {X0, Y0, X1, Y0, X1, Y1, X0, Y0, X1, Y1, X0, Y1};
        const float tc[] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
        glVertexAttribPointer(2, 2, GL_FLOAT, 0, 0, qv);
        glVertexAttribPointer(1, 2, GL_FLOAT, 0, 0, tc);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glFinish();
        static unsigned char px[128 * 128 * 4];
        glReadPixels(0, 0, TW, TH, GL_RGBA, GL_UNSIGNED_BYTE, px);
        fwrite(blocks, 1, sizeof blocks, f);
        fwrite(px, 1, sizeof px, f);
        glDeleteTextures(1, &tex);
    }
    fclose(f);
    printf("wrote etc1_dump.bin\n");
    return 0;
}
