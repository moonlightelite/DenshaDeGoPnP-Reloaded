// pipe_tie.c - flat-texel x light-colour grid through (a) the original's GLES2 world pipeline (verbatim shaders 66410dd2 / 981cac1a, DrawElements, uniform colour, blend on, LESS)
// and (b) the port's GL 3.3 core world pipeline (verbatim shaders, DrawArrays, per-vertex colour, blend off, LEQUAL), both on llvmpipe under EGL.
// Every cell = one draw of a slanted quad (perspective w) textured with a flat RGB8 texel v and coloured with (k/128 .. ) ; prints the cells where the two pipelines differ.
// gcc -O1 -o pipe_tie pipe_tie.c -lEGL -lGLESv2 -lGL -lX11 -lm   (both GL libs: the GLES entry points and desktop GL ones are resolved via eglGetProcAddress)
#include <EGL/egl.h>
#include <X11/Xlib.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef unsigned int GLuint; typedef int GLint; typedef unsigned int GLenum; typedef float GLfloat; typedef int GLsizei; typedef unsigned char GLboolean; typedef char GLchar; typedef ptrdiff_t GLsizeiptr;
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_FLOAT 0x1406
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_LINEAR 0x2601
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TRIANGLES 4
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_CULL_FACE 0x0B44
#define GL_DITHER 0x0BD0
#define GL_LESS 0x0201
#define GL_LEQUAL 0x0203
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x0100
#define GL_ARRAY_BUFFER 0x8892
#define GL_STATIC_DRAW 0x88E4
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_R8 0x8229
#define GL_RED 0x1903

#define F(ret, name, args) typedef ret (*PFN_##name) args; static PFN_##name name;
F(GLuint, glCreateShader, (GLenum)) F(void, glShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) F(void, glCompileShader, (GLuint))
F(void, glGetShaderiv, (GLuint, GLenum, GLint*)) F(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))
F(GLuint, glCreateProgram, (void)) F(void, glAttachShader, (GLuint, GLuint)) F(void, glLinkProgram, (GLuint)) F(void, glUseProgram, (GLuint))
F(void, glGetProgramiv, (GLuint, GLenum, GLint*)) F(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))
F(void, glBindAttribLocation, (GLuint, GLuint, const GLchar*)) F(GLint, glGetUniformLocation, (GLuint, const GLchar*))
F(void, glUniform1f, (GLint, GLfloat)) F(void, glUniform1i, (GLint, GLint)) F(void, glUniform2f, (GLint, GLfloat, GLfloat)) F(void, glUniform3f, (GLint, GLfloat, GLfloat, GLfloat))
F(void, glUniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) F(void, glUniform4fv, (GLint, GLsizei, const GLfloat*)) F(void, glUniform1iv, (GLint, GLsizei, const GLint*))
F(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*)) F(void, glUniformMatrix2fv, (GLint, GLsizei, GLboolean, const GLfloat*))
F(void, glGenTextures, (GLsizei, GLuint*)) F(void, glBindTexture, (GLenum, GLuint)) F(void, glActiveTexture, (GLenum))
F(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) F(void, glTexParameteri, (GLenum, GLenum, GLint))
F(void, glEnable, (GLenum)) F(void, glDisable, (GLenum)) F(void, glDepthFunc, (GLenum)) F(void, glBlendFunc, (GLenum, GLenum)) F(void, glViewport, (GLint, GLint, GLsizei, GLsizei))
F(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) F(void, glClear, (GLuint)) F(void, glFinish, (void)) F(void, glPixelStorei, (GLenum, GLint))
F(void, glEnableVertexAttribArray, (GLuint)) F(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) F(void, glVertexAttrib4f, (GLuint, GLfloat, GLfloat, GLfloat, GLfloat))
F(void, glDrawArrays, (GLenum, GLint, GLsizei)) F(void, glDrawElements, (GLenum, GLsizei, GLenum, const void*)) F(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))
F(void, glGenVertexArrays, (GLsizei, GLuint*)) F(void, glBindVertexArray, (GLuint)) F(void, glGenBuffers, (GLsizei, GLuint*)) F(void, glBindBuffer, (GLenum, GLuint)) F(void, glBufferData, (GLenum, GLsizeiptr, const void*, GLenum))

static char* slurp(const char* p) { FILE* f = fopen(p, "rb"); if (!f) { fprintf(stderr, "open %s\n", p); exit(2); } fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); char* b = malloc(n + 1); fread(b, 1, n, f); b[n] = 0; fclose(f); return b; }
static GLuint mk(GLenum t, const char* s) { GLuint h = glCreateShader(t); glShaderSource(h, 1, &s, 0); glCompileShader(h); GLint ok = 0; glGetShaderiv(h, GL_COMPILE_STATUS, &ok); if (!ok) { char b[2048]; glGetShaderInfoLog(h, 2048, 0, b); fprintf(stderr, "shader: %s\n", b); exit(2); } return h; }

#define CW 4
#define CH 4
#define NV 256       // flat texel values
#define NK 129       // colour = k/128
#define W (NV * CW)
#define H (NK * CH)

static void mat_mul(const float* a, const float* b, float* o) {   // column-major o = a * b
    for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) { float s = 0; for (int k = 0; k < 4; ++k) s += a[k * 4 + r] * b[c * 4 + k]; o[c * 4 + r] = s; }
}

int main(int argc, char** argv) {
    const char* mode = argv[1];      // es | core
    const char* out = argv[2];
    const char* vs_path = argv[3]; const char* fs_path = argv[4];
    int core = !strcmp(mode, "core");
    Display* dpy = XOpenDisplay(0);
    Window win = XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, 1280, 720, 0, 0, 0);
    XMapWindow(dpy, win); XSync(dpy, 0);
    EGLDisplay ed = eglGetDisplay((EGLNativeDisplayType)dpy);
    eglInitialize(ed, 0, 0);
    eglBindAPI(core ? EGL_OPENGL_API : EGL_OPENGL_ES_API);
    EGLint cfgAttr[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, core ? EGL_OPENGL_BIT : EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig cfg; EGLint nc = 0;
    eglChooseConfig(ed, cfgAttr, &cfg, 1, &nc);
    EGLSurface es = eglCreateWindowSurface(ed, cfg, win, 0);
    EGLint ctxES[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLint ctxGL[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext ec = eglCreateContext(ed, cfg, EGL_NO_CONTEXT, core ? ctxGL : ctxES);
    if (ec == EGL_NO_CONTEXT) { fprintf(stderr, "no context\n"); return 3; }
    eglMakeCurrent(ed, es, es, ec);
#define L(n) n = (PFN_##n)eglGetProcAddress(#n)
    L(glCreateShader); L(glShaderSource); L(glCompileShader); L(glGetShaderiv); L(glGetShaderInfoLog); L(glCreateProgram); L(glAttachShader); L(glLinkProgram); L(glUseProgram);
    L(glGetProgramiv); L(glGetProgramInfoLog); L(glBindAttribLocation); L(glGetUniformLocation); L(glUniform1f); L(glUniform1i); L(glUniform2f); L(glUniform3f); L(glUniform4f); L(glUniform4fv);
    L(glUniform1iv); L(glUniformMatrix4fv); L(glUniformMatrix2fv); L(glGenTextures); L(glBindTexture); L(glActiveTexture); L(glTexImage2D); L(glTexParameteri); L(glEnable); L(glDisable);
    L(glDepthFunc); L(glBlendFunc); L(glViewport); L(glClearColor); L(glClear); L(glFinish); L(glPixelStorei); L(glEnableVertexAttribArray); L(glVertexAttribPointer); L(glVertexAttrib4f);
    L(glDrawArrays); L(glDrawElements); L(glReadPixels); L(glGenVertexArrays); L(glBindVertexArray); L(glGenBuffers); L(glBindBuffer); L(glBufferData);

    GLuint prog = glCreateProgram();
    glAttachShader(prog, mk(GL_VERTEX_SHADER, slurp(vs_path)));
    glAttachShader(prog, mk(GL_FRAGMENT_SHADER, slurp(fs_path)));
    if (!core) { glBindAttribLocation(prog, 0, "aColor"); glBindAttribLocation(prog, 1, "aTexCoord"); glBindAttribLocation(prog, 2, "aPosition"); }
    else { glBindAttribLocation(prog, 0, "aPosition"); glBindAttribLocation(prog, 1, "aTexCoord"); glBindAttribLocation(prog, 2, "aColor"); }
    glLinkProgram(prog);
    GLint ok = 0; glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) { char b[2048]; glGetProgramInfoLog(prog, 2048, 0, b); fprintf(stderr, "link: %s\n", b); return 4; }
    glUseProgram(prog);
    glViewport(0, 0, 1280, 720);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    GLuint vao = 0, vbo = 0;
    if (core) { glGenVertexArrays(1, &vao); glBindVertexArray(vao); glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo); }

    // projection like the original's: n = 5, f = 600, 1280x720 frustum with tan(7282*pi/65536) half-height (P11 = 2.74738646), P00 = P11 * 720 / 1280
    float P[16] = {0}; float n = 5, f = 600;
    P[5] = 2.74738646f; P[0] = P[5] * 720.0f / 1280.0f; P[10] = -(f + n) / (f - n); P[11] = -1; P[14] = -2 * f * n / (f - n);
    // original-like: clip z = a*w - b, a = f/(f-n): use that form (matches the recorded P22 = -1.0084034, P23 = -5.0420170)
    P[10] = -1.0084034f; P[14] = -5.0420170f;
    float M[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float MVP[16]; mat_mul(P, M, MVP);
    GLint uMVP = glGetUniformLocation(prog, core ? "uMvp" : "uMVPMatrix");
    glUniformMatrix4fv(uMVP, 1, 0, MVP);
    if (!core) {
        glUniformMatrix2fv(glGetUniformLocation(prog, "uTextureMatrix"), 1, 0, (float[]){0.000244140625f, 0, 0, 0.000244140625f});
        glUniform2f(glGetUniformLocation(prog, "uTextureTrans"), 0, 0);
        glUniform2f(glGetUniformLocation(prog, "uUVOffset"), 0, 0);
        glUniform1f(glGetUniformLocation(prog, "uZOffset"), 0);
        glUniform1iv(glGetUniformLocation(prog, "s_texture"), 4, (GLint[]){0, 1, 2, 3});
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthFunc(GL_LESS);
    } else {
        glUniform1i(glGetUniformLocation(prog, "uTex"), 0); glUniform1i(glGetUniformLocation(prog, "uMask"), 1);
        glUniform1f(glGetUniformLocation(prog, "uFadeOut"), 0); glUniform1f(glGetUniformLocation(prog, "uAlphaRef"), 0.5f); glUniform1f(glGetUniformLocation(prog, "uMaskAlpha"), 0);
        GLint u = glGetUniformLocation(prog, "uFixed8"); if (u >= 0) glUniform1f(u, 0);
        u = glGetUniformLocation(prog, "uFogEnd"); if (u >= 0) glUniform1f(u, 0);
        u = glGetUniformLocation(prog, "uFogStart"); if (u >= 0) glUniform1f(u, 0);
        glDisable(GL_BLEND); glDepthFunc(GL_LEQUAL);
        // mask texture: 1x1 white R8 on unit 1
        glActiveTexture(GL_TEXTURE0 + 1); GLuint mt; glGenTextures(1, &mt); glBindTexture(GL_TEXTURE_2D, mt);
        unsigned char w = 255; glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &w);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    glEnable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_DITHER);
    glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    GLuint tex = 0; glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    unsigned char texdata[8 * 8 * 3];

    // screen -> world: a cell [x0,x1) x [y0,y1) of the W x H grid area (placed at the window's lower-left); the quad is a plane tilted around x so that clip w varies from 12 to 18 m across the cell
    for (int v = 0; v < NV; ++v) {
        memset(texdata, v, sizeof texdata);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 8, 8, 0, GL_RGB, GL_UNSIGNED_BYTE, texdata);
        for (int k = 0; k < NK; ++k) {
            // NDC rectangle of the cell
            float nx0 = (2.0f * (v * CW) / 1280.0f) - 1.0f, nx1 = (2.0f * (v * CW + CW) / 1280.0f) - 1.0f;
            float ny0 = (2.0f * (k * CH) / 720.0f) - 1.0f, ny1 = (2.0f * (k * CH + CH) / 720.0f) - 1.0f;
            float wa = 12.0f + 0.01f * k + 0.003f * v, wb = wa + 6.0f;      // w at the bottom / top edge
            // world position x = nx*w/P00, y = ny*w/P11, z = -w  (so that clip.w = w)
            float quad[4][3];
            float xs[2] = {nx0, nx1}, ys[2] = {ny0, ny1}, ws[2] = {wa, wb};
            for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
                quad[j * 2 + i][0] = xs[i] * ws[j] / P[0]; quad[j * 2 + i][1] = ys[j] * ws[j] / P[5]; quad[j * 2 + i][2] = -ws[j];
            }
            int tri[6] = {0, 1, 2, 2, 1, 3};
            float uvs[4][2] = {{0.25f, 0.25f}, {0.75f, 0.25f}, {0.25f, 0.75f}, {0.75f, 0.75f}};
            float col[3] = {0.9453125f * (float)k / 128.0f, 0.9140625f * (float)k / 128.0f, 0.6484375f * (float)k / 128.0f};
            // the colour is the light colour scaled by k/128 so that every channel walks through the 1/128 grid
            if (!core) {
                float vbuf[6][5];
                for (int t = 0; t < 6; ++t) { int q = tri[t]; vbuf[t][0] = quad[q][0]; vbuf[t][1] = quad[q][1]; vbuf[t][2] = quad[q][2]; vbuf[t][3] = uvs[q][0] * 4096.0f; vbuf[t][4] = uvs[q][1] * 4096.0f; }
                glUniform4f(glGetUniformLocation(prog, "uColor"), col[0], col[1], col[2], 1.0f);
                glVertexAttrib4f(0, 1, 1, 1, 1);
                glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(float) * 5, &vbuf[0][3]);
                glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, 0, sizeof(float) * 5, &vbuf[0][0]);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            } else {
                float vbuf[6][8];
                for (int t = 0; t < 6; ++t) { int q = tri[t]; vbuf[t][0] = quad[q][0]; vbuf[t][1] = quad[q][1]; vbuf[t][2] = quad[q][2]; vbuf[t][3] = uvs[q][0]; vbuf[t][4] = uvs[q][1]; vbuf[t][5] = col[0]; vbuf[t][6] = col[1]; vbuf[t][7] = col[2]; }
                glBufferData(GL_ARRAY_BUFFER, sizeof vbuf, vbuf, GL_STATIC_DRAW);
                glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, 0, 32, (void*)0);
                glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, 0, 32, (void*)12);
                glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, 0, 32, (void*)20);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
        }
    }
    glFinish();
    unsigned char* px = malloc(1280 * 720 * 4);
    glReadPixels(0, 0, 1280, 720, GL_RGBA, GL_UNSIGNED_BYTE, px);
    FILE* o = fopen(out, "wb");
    fprintf(o, "P6\n%d %d\n255\n", 1280, 720);
    for (int y = 719; y >= 0; --y) for (int x = 0; x < 1280; ++x) fwrite(px + 4 * (y * 1280 + x), 1, 3, o);
    fclose(o);
    printf("%s -> %s\n", mode, out);
    return 0;
}
