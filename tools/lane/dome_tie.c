// dome_tie.c - one recorded draw of the original (dome_blob.py / plane_blob.py / mask_blob.py cut the blob from a gldt capture + the original's ETC1 payloads) through the original's GLES 2 program and through
// the port's, on the RPi5's llvmpipe, window target, and the pixel difference (2026-11-12, local/research/world_pipeline_2026-11-12.md).
//   dome_tie MODE blob.bin out.ppm vs.glsl fs.glsl        (shaders: tools/lane/dome_tie_shaders/)
//   MODE es       the original's form: DrawElements, uniform names of programs 16 / 17 / 7, GLES 2 (orig_vs + orig_fs / orig_fs_mask)
//        esarr    the original's shaders, vertices expanded to DrawArrays in a VBO
//        esport   the port's bgmodel form in a GLES 2 context        core    the same in a GL 3.3 core context       corecol  the port's NEW bgmodel form (vColor = aColor * uColor, glVertexAttrib4f)
//        coreplane / coremask   the port's world plane / masked program (prog 18: per-vertex aColor array, uMask, uFadeOut ...; port_vs + port_fs), GL 3.3 core
// Results (Osaki start): dome: core (uniform multiply) 2 985 / 520 890 pixels differ, vColor = uColor 2 941, corecol 0; planes 0 / 2 / 4 of the merged draws 13 / 1 / 5 pixels (LEQUAL against LESS), masked
// batch 0 at the same depth function (18 425 with LEQUAL against LESS: isolated overlapping alpha layers).
// gcc -O1 -o dome_tie dome_tie.c -lEGL -lX11 -lm   (both GL APIs are resolved with eglGetProcAddress; run under Xvfb with EGL_PLATFORM=x11 LIBGL_ALWAYS_SOFTWARE=1)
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
#define GL_LUMINANCE 0x1909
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


static const unsigned char* rd; static size_t rp;
static unsigned U32(void) { unsigned v; memcpy(&v, rd + rp, 4); rp += 4; return v; }
static const void* BYTES(size_t n) { const void* p = rd + rp; rp += n; return p; }

int main(int argc, char** argv) {
    const char* mode = argv[1];      // es | core
    const char* blob = argv[2];
    const char* out = argv[3];
    const char* vs_path = argv[4]; const char* fs_path = argv[5];
    int mask = !strcmp(mode, "coremask");
    int plane = !strcmp(mode, "coreplane") || mask;   // the port's world plane program
    int portform = !strcmp(mode, "core") || !strcmp(mode, "esport") || !strcmp(mode, "corecol") || plane;
    int withcol = !strcmp(mode, "corecol");   // the port's new bgmodel form: vColor = aColor * uColor, aColor = glVertexAttrib4f(2, 1,1,1,1)
    int esarr = !strcmp(mode, "esarr");   // original shaders and uniforms, vertices expanded to DrawArrays in a VBO
    int core = !strcmp(mode, "core") || withcol || plane;   // desktop core context; "esport" = the port-form draw (DrawArrays, uniform colour names) in a GLES2 context
    FILE* bf = fopen(blob, "rb"); fseek(bf, 0, SEEK_END); long bn = ftell(bf); fseek(bf, 0, SEEK_SET);
    unsigned char* bb = malloc(bn); fread(bb, 1, bn, bf); fclose(bf); rd = bb; rp = 0;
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
    if (!portform) { glBindAttribLocation(prog, 0, "aColor"); glBindAttribLocation(prog, 1, "aTexCoord"); glBindAttribLocation(prog, 2, "aPosition"); }
    else { glBindAttribLocation(prog, 0, "aPosition"); glBindAttribLocation(prog, 1, "aTexCoord"); if (withcol || plane) glBindAttribLocation(prog, 2, "aColor"); }
    glLinkProgram(prog);
    GLint ok = 0; glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) { char b[2048]; glGetProgramInfoLog(prog, 2048, 0, b); fprintf(stderr, "link: %s\n", b); return 4; }
    glUseProgram(prog);
    glViewport(0, 0, 1280, 720);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    GLuint vao = 0, vbo = 0, ibo = 0;
    if (portform) { if (core) { glGenVertexArrays(1, &vao); glBindVertexArray(vao); } glGenBuffers(1, &vbo); glGenBuffers(1, &ibo); }
    if (plane && !mask) { glDisable(GL_BLEND); } else { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
    glEnable(GL_DEPTH_TEST); glDepthFunc((plane && !mask) ? GL_LEQUAL : GL_LESS); glDisable(GL_CULL_FACE); glEnable(GL_DITHER);
    glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    unsigned nd = U32();
    struct D { unsigned nv, ni; const float* pos; const float* uv; const unsigned short* idx; float mvp[16]; float col[4]; } dd[4];
    for (unsigned i = 0; i < nd; ++i) {
        dd[i].nv = U32(); dd[i].ni = U32();
        dd[i].pos = BYTES(dd[i].nv * 12); dd[i].uv = BYTES(dd[i].nv * 8); dd[i].idx = BYTES(((dd[i].ni * 2) + 3) & ~3u);
        memcpy(dd[i].mvp, BYTES(64), 64); memcpy(dd[i].col, BYTES(16), 16);
    }
    unsigned tw = U32(), th = U32(); const unsigned char* rgb = BYTES((size_t)tw * th * 3);
    unsigned mw = 0, mh = 0; const unsigned char* mrgb = 0;
    if (rp + 8 <= (size_t)bn) { mw = U32(); mh = U32(); if (mw) mrgb = BYTES((size_t)mw * mh * 3); }
    int masked = mw != 0;
    glActiveTexture(GL_TEXTURE0);
    GLuint tex = 0; glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    if (portform) {
        glActiveTexture(GL_TEXTURE0 + 1); GLuint mt; glGenTextures(1, &mt); glBindTexture(GL_TEXTURE_2D, mt);
        unsigned char w = 255;
        if (masked) { unsigned char* r8 = malloc((size_t)mw * mh); for (size_t q = 0; q < (size_t)mw * mh; ++q) r8[q] = mrgb[q * 3]; glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, mw, mh, 0, GL_RED, GL_UNSIGNED_BYTE, r8); free(r8); }
        else if (core) glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &w); else glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 1, 1, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, &w);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glUniform1i(glGetUniformLocation(prog, "uTex"), 0); glUniform1i(glGetUniformLocation(prog, "uMask"), 1);
        if (plane) { glUniform1f(glGetUniformLocation(prog, "uFadeOut"), 0); glUniform1f(glGetUniformLocation(prog, "uAlphaRef"), mask ? 0.5019608f : 0.5f); glUniform1f(glGetUniformLocation(prog, "uMaskAlpha"), mask ? 1.0f : 0.0f); GLint u = glGetUniformLocation(prog, "uFixed8"); if (u >= 0) glUniform1f(u, 0); u = glGetUniformLocation(prog, "uFogEnd"); if (u >= 0) glUniform1f(u, 0); u = glGetUniformLocation(prog, "uFogStart"); if (u >= 0) glUniform1f(u, 0); u = glGetUniformLocation(prog, "uZOffset"); if (u >= 0) glUniform1f(u, 0); }
    } else {
        { glActiveTexture(GL_TEXTURE0 + 1); GLuint mt; glGenTextures(1, &mt); glBindTexture(GL_TEXTURE_2D, mt); unsigned char w = 255; if (masked) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, mw, mh, 0, GL_RGB, GL_UNSIGNED_BYTE, mrgb); else glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 1, 1, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, &w);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glActiveTexture(GL_TEXTURE0); }
        glUniformMatrix2fv(glGetUniformLocation(prog, "uTextureMatrix"), 1, 0, (float[]){0.000244140625f, 0, 0, 0.000244140625f});
        glUniform2f(glGetUniformLocation(prog, "uTextureTrans"), 0, 0); glUniform2f(glGetUniformLocation(prog, "uUVOffset"), 0, 0);
        glUniform1f(glGetUniformLocation(prog, "uZOffset"), 0);
        { GLint ua = glGetUniformLocation(prog, "uAlphaRef"); if (ua >= 0) glUniform1f(ua, 0.501960814f); }
        glUniform1iv(glGetUniformLocation(prog, "s_texture"), 4, (GLint[]){0, 1, 2, 3});
    }
    for (unsigned i = 0; i < nd; ++i) {
        if (!portform) {
            glUniformMatrix4fv(glGetUniformLocation(prog, "uMVPMatrix"), 1, 0, dd[i].mvp);
            glUniform4f(glGetUniformLocation(prog, "uColor"), dd[i].col[0], dd[i].col[1], dd[i].col[2], dd[i].col[3]);
            glVertexAttrib4f(0, 1, 1, 1, 1);
            glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, 0, 8, dd[i].uv);
            glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, 0, 12, dd[i].pos);
            if (esarr) {
                unsigned n = dd[i].ni;
                float* buf = malloc((size_t)n * 5 * 4);
                for (unsigned k = 0; k < n; ++k) {
                    unsigned v = dd[i].idx[k];
                    buf[k * 5 + 0] = dd[i].pos[v * 3 + 0]; buf[k * 5 + 1] = dd[i].pos[v * 3 + 1]; buf[k * 5 + 2] = dd[i].pos[v * 3 + 2];
                    buf[k * 5 + 3] = dd[i].uv[v * 2 + 0]; buf[k * 5 + 4] = dd[i].uv[v * 2 + 1];
                }
                GLuint b2; glGenBuffers(1, &b2); glBindBuffer(GL_ARRAY_BUFFER, b2); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * 20, buf, GL_STATIC_DRAW);
                glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, 0, 20, (void*)0);
                glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, 0, 20, (void*)12);
                glDrawArrays(GL_TRIANGLES, 0, n);
                glBindBuffer(GL_ARRAY_BUFFER, 0);
                free(buf);
            } else glDrawElements(GL_TRIANGLES, dd[i].ni, GL_UNSIGNED_SHORT, dd[i].idx);
        } else {
            // the port: DrawArrays of the cooked soup, uv = raw / 4096
            unsigned n = dd[i].ni;
            const int fl = plane ? 8 : 5;
            float* buf = malloc((size_t)n * fl * 4);
            for (unsigned k = 0; k < n; ++k) {
                unsigned v = dd[i].idx[k];
                buf[k * fl + 0] = dd[i].pos[v * 3 + 0]; buf[k * fl + 1] = dd[i].pos[v * 3 + 1]; buf[k * fl + 2] = dd[i].pos[v * 3 + 2];
                buf[k * fl + 3] = dd[i].uv[v * 2 + 0] * (1.0f / 4096.0f); buf[k * fl + 4] = dd[i].uv[v * 2 + 1] * (1.0f / 4096.0f);
                if (plane) { buf[k * fl + 5] = dd[i].col[0]; buf[k * fl + 6] = dd[i].col[1]; buf[k * fl + 7] = dd[i].col[2]; }
            }
            if (withcol) glVertexAttrib4f(2, 1, 1, 1, 1);
            glUniformMatrix4fv(glGetUniformLocation(prog, "uMvp"), 1, 0, dd[i].mvp);
            glUniform4f(glGetUniformLocation(prog, "uColor"), dd[i].col[0], dd[i].col[1], dd[i].col[2], dd[i].col[3]);
            glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * fl * 4, buf, GL_STATIC_DRAW);
            glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, 0, fl * 4, (void*)0);
            glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, 0, fl * 4, (void*)12);
            if (plane) { glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, 0, 32, (void*)20); }
            glDrawArrays(GL_TRIANGLES, 0, n);
            free(buf);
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
