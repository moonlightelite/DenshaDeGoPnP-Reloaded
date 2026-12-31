// replay_frame.c - replay a whole recorded frame of the original (replay_frame_extract.py) on llvmpipe, GLES2 over EGL like the original; writes the colour buffer as PPM.
// gcc -O1 -o replay_frame replay_frame.c -lEGL -lGLESv2 -lX11 -lm ; ./replay_frame frame.bin out.ppm [depthbits]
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

static unsigned char* buf; static size_t pos_, len_;
static uint32_t U32(void) { uint32_t v; memcpy(&v, buf + pos_, 4); pos_ += 4; return v; }
static int32_t I32(void) { int32_t v; memcpy(&v, buf + pos_, 4); pos_ += 4; return v; }
static float F32(void) { float v; memcpy(&v, buf + pos_, 4); pos_ += 4; return v; }
static const unsigned char* BYTES(size_t n) { const unsigned char* p = buf + pos_; pos_ += n; return p; }

typedef struct { char* text; } Shader;
static Shader* shs; static uint32_t nsh;
typedef struct { uint32_t kind, w, h, nbytes; const unsigned char* data; GLuint gl; } Tex;
static Tex* texs; static uint32_t ntex;
#define MAXPROG 64
static struct { uint32_t id; GLuint prog; uint32_t vs, fs; } progs[MAXPROG]; static int nprog;

static GLuint mk(GLenum t, const char* s) {
    GLuint h = glCreateShader(t);
    glShaderSource(h, 1, &s, 0);
    glCompileShader(h);
    GLint ok = 0;
    glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
    if (!ok) { char b[2048]; glGetShaderInfoLog(h, 2048, 0, b); fprintf(stderr, "shader: %s\n%s\n", b, s); exit(2); }
    return h;
}

int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END); len_ = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc(len_); fread(buf, 1, len_, f); fclose(f);
    const int depthbits = argc > 3 ? atoi(argv[3]) : 24;
    if (memcmp(buf, "RPL1", 4)) return 3;
    pos_ = 4;
    nsh = U32(); shs = calloc(nsh, sizeof(Shader));
    for (uint32_t i = 0; i < nsh; ++i) { uint32_t n = U32(); shs[i].text = malloc(n + 1); memcpy(shs[i].text, BYTES((n + 3) & ~3u), n); shs[i].text[n] = 0; }
    ntex = U32(); texs = calloc(ntex, sizeof(Tex));
    for (uint32_t i = 0; i < ntex; ++i) {
        texs[i].kind = U32(); texs[i].w = U32(); texs[i].h = U32(); texs[i].nbytes = U32(); (void)U32();
        texs[i].data = BYTES((texs[i].nbytes + 3) & ~3u);
    }
    const uint32_t nrec = U32();

    const int FW = 1280, FH = 720;
    Display* dpy = XOpenDisplay(0);
    Window win = XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, FW, FH, 0, 0, 0);
    XMapWindow(dpy, win); XSync(dpy, 0);
    EGLDisplay ed = eglGetDisplay((EGLNativeDisplayType)dpy);
    eglInitialize(ed, 0, 0); eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfgAttr[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, depthbits, EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig cfg; EGLint nc = 0;
    eglChooseConfig(ed, cfgAttr, &cfg, 1, &nc);
    EGLSurface es = eglCreateWindowSurface(ed, cfg, win, 0);
    EGLint ctxAttr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ec = eglCreateContext(ed, cfg, EGL_NO_CONTEXT, ctxAttr);
    eglMakeCurrent(ed, es, es, ec);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (getenv("RPFBO")) {   // render into an FBO like the port (src/render/gl_renderer.h 7273); RPFBO = 1: RGBA8 texture, 2: RGB8 texture, 3: RGBA8 renderbuffer, 4: RGB8 renderbuffer, 5: BGRA8 renderbuffer-ish (GL_BGRA8_EXT unsupported -> skipped)
        int mode = atoi(getenv("RPFBO"));
        GLuint fbo, ct, rb, cb;
        glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb);
        glRenderbufferStorage(GL_RENDERBUFFER, 0x88F0 /* GL_DEPTH24_STENCIL8 (GLES3 / OES) */, FW, FH);
        glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (mode == 5) {   // GL_BGRA_EXT texture (EXT_texture_format_BGRA8888): Mesa picks B8G8R8A8_UNORM
            glGenTextures(1, &ct); glBindTexture(GL_TEXTURE_2D, ct);
            glTexImage2D(GL_TEXTURE_2D, 0, 0x80E1, FW, FH, 0, 0x80E1, GL_UNSIGNED_BYTE, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ct, 0);
        } else if (mode <= 2) {
            glGenTextures(1, &ct); glBindTexture(GL_TEXTURE_2D, ct);
            if (mode == 1) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, FW, FH, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
            else glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, FW, FH, 0, GL_RGB, GL_UNSIGNED_BYTE, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ct, 0);
        } else {
            glGenRenderbuffers(1, &cb); glBindRenderbuffer(GL_RENDERBUFFER, cb);
            glRenderbufferStorage(GL_RENDERBUFFER, mode == 3 ? 0x8058 /* GL_RGBA8 */ : 0x8051 /* GL_RGB8 */, FW, FH);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, cb);
        }
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, 0x821A /* GL_DEPTH_STENCIL_ATTACHMENT */, GL_RENDERBUFFER, rb);
        fprintf(stderr, "fbo mode %d status 0x%x\n", mode, glCheckFramebufferStatus(GL_FRAMEBUFFER));
    }
    int draws = 0, skipped = 0;
    for (uint32_t r = 0; r < nrec; ++r) {
        const uint32_t type = U32();
        if (getenv("RPDBG")) { fprintf(stderr, "rec %u type %u\n", r, type); fflush(stderr); }
        if (type == 1) {   // clear
            const uint32_t mask = U32(); float col[4]; for (int i = 0; i < 4; ++i) col[i] = F32();
            const float depth = F32(); uint32_t cm[4]; for (int i = 0; i < 4; ++i) cm[i] = U32();
            const uint32_t dmask = U32(); const uint32_t sc_en = U32(); int sc[4]; for (int i = 0; i < 4; ++i) sc[i] = I32();
            glColorMask(cm[0], cm[1], cm[2], cm[3]); glDepthMask(dmask);
            if (sc_en) { glEnable(GL_SCISSOR_TEST); glScissor(sc[0], sc[1], sc[2], sc[3]); } else glDisable(GL_SCISSOR_TEST);
            glClearColor(col[0], col[1], col[2], col[3]); glClearDepthf(depth); glClearStencil(0);
            glClear(mask);
            continue;
        }
        const uint32_t call = U32(), mode = U32(), count = U32(), first = U32(), vs = U32(), fs = U32(), progid = U32(), en_blend = U32(), en_depth = U32(), en_cull = U32();
        const uint32_t en_scissor = U32(), en_dither = U32(); uint32_t bl[6]; for (int i = 0; i < 6; ++i) bl[i] = U32();
        const uint32_t dfunc = U32(), dmask = U32(), cmode = U32(), cface = U32(); uint32_t cm[4]; for (int i = 0; i < 4; ++i) cm[i] = U32();
        int sc[4], vp[4]; for (int i = 0; i < 4; ++i) sc[i] = I32(); for (int i = 0; i < 4; ++i) vp[i] = I32();
        const uint32_t nt = U32();
        struct { uint32_t unit, tex, mn, mg, ws, wt, sub; } tu[8];
        for (uint32_t i = 0; i < nt; ++i) { tu[i].unit = U32(); tu[i].tex = U32(); tu[i].mn = U32(); tu[i].mg = U32(); tu[i].ws = U32(); tu[i].wt = U32(); tu[i].sub = U32(); }
        const uint32_t nu = U32();
        struct { char name[32]; uint32_t ty, n; float v[16]; } un[16];
        for (uint32_t i = 0; i < nu; ++i) { memcpy(un[i].name, BYTES(32), 32); un[i].ty = U32(); un[i].n = U32(); for (int k = 0; k < 16; ++k) un[i].v[k] = F32(); }
        const uint32_t na = U32();
        struct { uint32_t loc; char name[16]; uint32_t en, size; float cst[4]; uint32_t nv, dim; const float* data; } at[8];
        for (uint32_t i = 0; i < na; ++i) {
            at[i].loc = U32(); memcpy(at[i].name, BYTES(16), 16); at[i].en = U32(); at[i].size = U32(); for (int k = 0; k < 4; ++k) at[i].cst[k] = F32();
            at[i].nv = U32(); at[i].dim = U32(); at[i].data = (const float*)BYTES(4 * (size_t)at[i].nv * at[i].dim);
        }
        const uint32_t ni = U32(); const uint16_t* idx = ni ? (const uint16_t*)BYTES(((2 * (size_t)ni) + 3) & ~3u) : 0;

        // program
        GLuint prog = 0;
        for (int i = 0; i < nprog; ++i) if (progs[i].id == progid && progs[i].vs == vs && progs[i].fs == fs) prog = progs[i].prog;
        if (!prog) {
            prog = glCreateProgram();
            glAttachShader(prog, mk(GL_VERTEX_SHADER, shs[vs].text));
            glAttachShader(prog, mk(GL_FRAGMENT_SHADER, shs[fs].text));
            for (uint32_t i = 0; i < na; ++i) glBindAttribLocation(prog, at[i].loc, at[i].name);
            glLinkProgram(prog);
            GLint ok = 0; glGetProgramiv(prog, GL_LINK_STATUS, &ok);
            if (!ok) { char b[2048]; glGetProgramInfoLog(prog, 2048, 0, b); fprintf(stderr, "link: %s\n", b); exit(2); }
            progs[nprog].id = progid; progs[nprog].vs = vs; progs[nprog].fs = fs; progs[nprog].prog = prog; ++nprog;
        }
        glUseProgram(prog);
        for (uint32_t i = 0; i < nu; ++i) {
            char nm[40]; snprintf(nm, sizeof nm, "%s", un[i].name);
            GLint loc = glGetUniformLocation(prog, nm);
            if (loc < 0) { snprintf(nm, sizeof nm, "%s[0]", un[i].name); loc = glGetUniformLocation(prog, nm); }
            if (loc < 0) continue;
            switch (un[i].ty) {
            case 35676: if (getenv("RPFLIP")) { float m[16]; memcpy(m, un[i].v, 64); m[1] = -m[1]; m[5] = -m[5]; m[9] = -m[9]; m[13] = -m[13]; glUniformMatrix4fv(loc, 1, 0, m); } else glUniformMatrix4fv(loc, 1, 0, un[i].v); break;
            case 35674: glUniformMatrix2fv(loc, 1, 0, un[i].v); break;
            case 35666: glUniform4fv(loc, 1, un[i].v); break;
            case 35664: glUniform2fv(loc, 1, un[i].v); break;
            case 5126: glUniform1f(loc, un[i].v[0]); break;
            case 35678: { GLint iv[8]; for (uint32_t k = 0; k < un[i].n && k < 8; ++k) iv[k] = (GLint)un[i].v[k]; glUniform1iv(loc, un[i].n < 8 ? un[i].n : 8, iv); break; }
            default: break;
            }
        }
        for (uint32_t i = 0; i < nt; ++i) {
            Tex* T = &texs[tu[i].tex];
            if (!T->gl) {
                glGenTextures(1, &T->gl);
                glActiveTexture(GL_TEXTURE0 + 7); glBindTexture(GL_TEXTURE_2D, T->gl);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                if (T->kind == 0) glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_ETC1_RGB8_OES, T->w, T->h, 0, T->nbytes, T->data);
                else if (T->kind == 1) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, T->w, T->h, 0, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, T->data);
                else if (T->kind == 2) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, T->w, T->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, T->data);
                else if (T->kind == 3) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, T->w, T->h, 0, GL_RGB, GL_UNSIGNED_BYTE, T->data);
                else { unsigned char g[4] = {128, 128, 128, 255}; glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, g); ++skipped; }
            }
            glActiveTexture(GL_TEXTURE0 + tu[i].unit);
            glBindTexture(GL_TEXTURE_2D, T->gl);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, tu[i].mn); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, tu[i].mg);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, tu[i].ws); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, tu[i].wt);
        }
        for (int i = 0; i < 8; ++i) glDisableVertexAttribArray(i);
        for (uint32_t i = 0; i < na; ++i) {
            if (at[i].en) { glEnableVertexAttribArray(at[i].loc); glVertexAttribPointer(at[i].loc, at[i].dim, GL_FLOAT, 0, 0, at[i].data); }
            else glVertexAttrib4fv(at[i].loc, at[i].cst);
        }
        if (en_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (en_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        if (en_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        if (en_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        if (en_dither) glEnable(GL_DITHER); else glDisable(GL_DITHER);
        glBlendFuncSeparate(bl[0], bl[1], bl[2], bl[3]); glBlendEquationSeparate(bl[4], bl[5]);
        glDepthFunc(dfunc); glDepthMask(dmask); glCullFace(cmode); glFrontFace(getenv("RPFLIP") ? (cface == 0x0900 ? 0x0901 : 0x0900) : cface);
        glColorMask(cm[0], cm[1], cm[2], cm[3]); glScissor(sc[0], sc[1], sc[2], sc[3]); glViewport(vp[0], vp[1], vp[2], vp[3]);
        if (call == 0) glDrawArrays(mode, first, count);
        else glDrawElements(mode, count, GL_UNSIGNED_SHORT, idx);
        ++draws;
    }
    glFinish();
    unsigned char* px = malloc(FW * FH * 4);
    glReadPixels(0, 0, FW, FH, GL_RGBA, GL_UNSIGNED_BYTE, px);
    FILE* o = fopen(argv[2], "wb");
    fprintf(o, "P6\n%d %d\n255\n", FW, FH);
    if (getenv("RPFLIP")) { for (int y = 0; y < FH; ++y) for (int x = 0; x < FW; ++x) fwrite(px + 4 * (y * FW + x), 1, 3, o); }
    else for (int y = FH - 1; y >= 0; --y) for (int x = 0; x < FW; ++x) fwrite(px + 4 * (y * FW + x), 1, 3, o);
    fclose(o);
    printf("replayed %d draws (%d textures without payload) -> %s\n", draws, skipped, argv[2]);
    return 0;
}
