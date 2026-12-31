// gldraw_trace.c - LD_PRELOAD per-draw GL state recorder (gl_diff lane tool).
//
// Where tools/glxtrace.c logs every GL call as text (47 MB for the original's menus plus 43 in-play
// frames, 178 MB for 44 frames of the implementation), this shim keeps a SHADOW of the GL state and
// writes ONE JSON line per draw call with the complete state at that moment, for the frames that are
// wanted only. The same shim runs under the original game (GLES2 over EGL, client-side vertex arrays)
// and under the implementation (GL core, VAO + VBO), so the two draw lists are directly comparable
// (tools/gldt_report.py, tools/gldt_align.py).
//
// Per draw it records: call, mode, count, first, index type/hash; program id and shader hashes; every
// active uniform with its current value; textures bound on every unit (size, formats, filters, wrap,
// content token); enables, blend func/equation, depth func/mask, cull mode, front face, color mask,
// scissor box, viewport, stencil; framebuffer; the enabled vertex attributes (size, type, stride,
// pointer/offset, buffer) and, with GLDT_GEO=1 (default), the DECODED vertex data (position, uv,
// colour ...) and the indices of the draw in a binary side file, so a screen-space bounding box or an
// id buffer can be computed offline with the recorded MVP.
//
// Environment:
//   GLDT_OUT=<dir>          output directory (created); nothing is written without it
//   GLDT_FROM=<n> GLDT_TO=<m>  record frames n..m-1 (frame = swap index, 0-based). Without them the shim
//                           runs in RING mode: every frame that has draws is recorded, only the last
//                           GLDT_KEEP (default 6) frames stay on disk (the capture of the original
//                           ends when the driver kills the game, so no fixed frame number is known)
//   GLDT_RANGES=a-b,c-d,... record the frames of several windows [a,b) (menu flows); overrides GLDT_FROM / GLDT_TO
//   GLDT_GEO=0              do not dump vertex/index data
//   GLDT_GEOMAX=<n>         dump vertex/index data only for draws that span at most n vertices (2D sprite lanes: 6 per sprite; the 3D scene's geometry is skipped)
//   GLDT_SHOT=1             also write the back buffer of every recorded frame (read just before the swap) as shot_<n>.ppm (P6; GLDT_W x GLDT_H,
//                           default 1280 x 720), so an image and the per-draw trace belong to the same frame
//   GLDT_MINDRAWS=<n>       ring mode: only frames with at least n draws count (default 1)
// Files in GLDT_OUT:
//   frames.log              one line per frame: index, draws, DrawArrays, DrawElements, clears
//   uploads.log             every glTexImage2D/glCompressedTexImage2D (level 0): frame, id, size, formats, token
//   shaders/<hash>.glsl     every shader source, hash = FNV-1a of the text
//   fr_<n>.jsonl            recorded frame n: draw/clear records, then tex and prog tables
//   geo_<n>.bin             recorded frame n: decoded vertex floats and u32 indices (offsets in the JSON)
//   shot_<n>.ppm            recorded frame n: the rendered image (GLDT_SHOT=1)
//
// Build (armhf on the RPi5, native):  gcc -O2 -shared -fPIC -o gldt.so gldraw_trace.c -ldl -lpthread
// Run:   LD_PRELOAD=$PWD/gldt.so GLDT_OUT=/tmp/x GLDT_FROM=148 GLDT_TO=152 ./dgf ...
//
// The shim has no constructor and does nothing until the first GL call. The real GL entry points are
// resolved with dlsym(RTLD_NEXT). SDL_GL_GetProcAddress / eglGetProcAddress / glXGetProcAddress are
// hooked too, so function pointers an application loads at run time also reach the hooks.

#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

// ---------------------------------------------------------------- real GL entry points ---
#define DEFFN(ret, name, params) typedef ret (*t_##name) params; static t_##name r_##name;
#define RES(name) do { if (!r_##name) r_##name = (t_##name)dlsym(RTLD_NEXT, #name); } while (0)

DEFFN(void, glEnable, (unsigned))
DEFFN(void, glDisable, (unsigned))
DEFFN(void, glBlendFunc, (unsigned, unsigned))
DEFFN(void, glBlendFuncSeparate, (unsigned, unsigned, unsigned, unsigned))
DEFFN(void, glBlendEquation, (unsigned))
DEFFN(void, glBlendEquationSeparate, (unsigned, unsigned))
DEFFN(void, glBlendColor, (float, float, float, float))
DEFFN(void, glDepthFunc, (unsigned))
DEFFN(void, glDepthMask, (unsigned char))
DEFFN(void, glDepthRange, (double, double))
DEFFN(void, glDepthRangef, (float, float))
DEFFN(void, glCullFace, (unsigned))
DEFFN(void, glFrontFace, (unsigned))
DEFFN(void, glColorMask, (unsigned char, unsigned char, unsigned char, unsigned char))
DEFFN(void, glStencilFunc, (unsigned, int, unsigned))
DEFFN(void, glStencilOp, (unsigned, unsigned, unsigned))
DEFFN(void, glStencilMask, (unsigned))
DEFFN(void, glScissor, (int, int, int, int))
DEFFN(void, glViewport, (int, int, int, int))
DEFFN(void, glPolygonOffset, (float, float))
DEFFN(void, glClearColor, (float, float, float, float))
DEFFN(void, glClearDepth, (double))
DEFFN(void, glClearDepthf, (float))
DEFFN(void, glClear, (unsigned))
DEFFN(void, glDrawArrays, (unsigned, int, int))
DEFFN(void, glDrawElements, (unsigned, int, unsigned, const void*))
DEFFN(void, glActiveTexture, (unsigned))
DEFFN(void, glBindTexture, (unsigned, unsigned))
DEFFN(void, glDeleteTextures, (int, const unsigned*))
DEFFN(void, glGenTextures, (int, unsigned*))
DEFFN(void, glTexImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void*))
DEFFN(void, glCompressedTexImage2D, (unsigned, int, unsigned, int, int, int, int, const void*))
DEFFN(void, glTexSubImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void*))
DEFFN(void, glCompressedTexSubImage2D, (unsigned, int, int, int, int, int, unsigned, int, const void*))
DEFFN(void, glCopyTexImage2D, (unsigned, int, unsigned, int, int, int, int, int))
DEFFN(void, glCopyTexSubImage2D, (unsigned, int, int, int, int, int, int, int))
DEFFN(void, glTexParameteri, (unsigned, unsigned, int))
DEFFN(void, glTexParameterf, (unsigned, unsigned, float))
DEFFN(void, glGenerateMipmap, (unsigned))
DEFFN(void, glBindBuffer, (unsigned, unsigned))
DEFFN(void, glBufferData, (unsigned, intptr_t, const void*, unsigned))
DEFFN(void, glBufferSubData, (unsigned, intptr_t, intptr_t, const void*))
DEFFN(void, glDeleteBuffers, (int, const unsigned*))
DEFFN(void, glVertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void*))
DEFFN(void, glEnableVertexAttribArray, (unsigned))
DEFFN(void, glDisableVertexAttribArray, (unsigned))
DEFFN(void, glVertexAttrib1f, (unsigned, float))
DEFFN(void, glVertexAttrib2f, (unsigned, float, float))
DEFFN(void, glVertexAttrib3f, (unsigned, float, float, float))
DEFFN(void, glVertexAttrib4f, (unsigned, float, float, float, float))
DEFFN(void, glVertexAttrib4fv, (unsigned, const float*))
DEFFN(void, glBindVertexArray, (unsigned))
DEFFN(void, glDeleteVertexArrays, (int, const unsigned*))
DEFFN(unsigned, glCreateShader, (unsigned))
DEFFN(void, glShaderSource, (unsigned, int, const char* const*, const int*))
DEFFN(void, glAttachShader, (unsigned, unsigned))
DEFFN(unsigned, glCreateProgram, (void))
DEFFN(void, glDeleteProgram, (unsigned))
DEFFN(void, glLinkProgram, (unsigned))
DEFFN(void, glUseProgram, (unsigned))
DEFFN(void, glGetProgramiv, (unsigned, unsigned, int*))
DEFFN(void, glGetActiveUniform, (unsigned, unsigned, int, int*, int*, unsigned*, char*))
DEFFN(int, glGetUniformLocation, (unsigned, const char*))
DEFFN(void, glGetActiveAttrib, (unsigned, unsigned, int, int*, int*, unsigned*, char*))
DEFFN(int, glGetAttribLocation, (unsigned, const char*))
DEFFN(void, glUniform1f, (int, float))
DEFFN(void, glUniform2f, (int, float, float))
DEFFN(void, glUniform3f, (int, float, float, float))
DEFFN(void, glUniform4f, (int, float, float, float, float))
DEFFN(void, glUniform1i, (int, int))
DEFFN(void, glUniform2i, (int, int, int))
DEFFN(void, glUniform3i, (int, int, int, int))
DEFFN(void, glUniform4i, (int, int, int, int, int))
DEFFN(void, glUniform1fv, (int, int, const float*))
DEFFN(void, glUniform2fv, (int, int, const float*))
DEFFN(void, glUniform3fv, (int, int, const float*))
DEFFN(void, glUniform4fv, (int, int, const float*))
DEFFN(void, glUniform1iv, (int, int, const int*))
DEFFN(void, glUniform2iv, (int, int, const int*))
DEFFN(void, glUniform3iv, (int, int, const int*))
DEFFN(void, glUniform4iv, (int, int, const int*))
DEFFN(void, glUniformMatrix2fv, (int, int, unsigned char, const float*))
DEFFN(void, glUniformMatrix3fv, (int, int, unsigned char, const float*))
DEFFN(void, glUniformMatrix4fv, (int, int, unsigned char, const float*))
DEFFN(void, glBindFramebuffer, (unsigned, unsigned))
DEFFN(void, glFramebufferTexture2D, (unsigned, unsigned, unsigned, unsigned, int))
DEFFN(void, glDeleteFramebuffers, (int, const unsigned*))
DEFFN(void, glReadPixels, (int, int, int, int, unsigned, unsigned, void*))
DEFFN(unsigned, eglSwapBuffers, (void*, void*))
DEFFN(void, glXSwapBuffers, (void*, unsigned long))
DEFFN(void, SDL_GL_SwapWindow, (void*))
DEFFN(void*, SDL_GL_GetProcAddress, (const char*))
DEFFN(void*, eglGetProcAddress, (const char*))
DEFFN(void*, glXGetProcAddress, (const unsigned char*))
DEFFN(void*, glXGetProcAddressARB, (const unsigned char*))

// ---------------------------------------------------------------- small utilities ---
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&g_mtx)
#define UNLOCK() pthread_mutex_unlock(&g_mtx)

typedef struct { char* p; size_t n, cap; } SB;
static void sb_need(SB* s, size_t add) {
    if (s->n + add + 1 <= s->cap) return;
    size_t nc = s->cap ? s->cap : 4096;
    while (nc < s->n + add + 1) nc *= 2;
    s->p = (char*)realloc(s->p, nc);
    s->cap = nc;
}
static void sb_put(SB* s, const char* t) {
    size_t l = strlen(t);
    sb_need(s, l);
    memcpy(s->p + s->n, t, l);
    s->n += l;
    s->p[s->n] = 0;
}
static void sb_printf(SB* s, const char* fmt, ...) {
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int l = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (l < 0) return;
    if ((size_t)l < sizeof tmp) { sb_put(s, tmp); return; }
    sb_need(s, (size_t)l);
    va_start(ap, fmt);
    vsnprintf(s->p + s->n, (size_t)l + 1, fmt, ap);
    va_end(ap);
    s->n += (size_t)l;
}
static void sb_f(SB* s, float f) {
    if (isnan(f) || isinf(f)) sb_put(s, "null");
    else sb_printf(s, "%.9g", (double)f);
}

static uint64_t fnv64(const void* data, size_t n) {
    const unsigned char* p = (const unsigned char*)data;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}
// Fast content token: one multiply-xorshift round per 8 bytes (about 1 GB/s on the RPi5),
// plus the length. Not the glxtrace token: do not compare the two.
static uint64_t fast64(const void* data, size_t n) {
    const unsigned char* p = (const unsigned char*)data;
    uint64_t h = 0x9E3779B97F4A7C15ULL ^ (uint64_t)n;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w; memcpy(&w, p + i, 8);
        h = (h ^ w) * 0xFF51AFD7ED558CCDULL;
        h ^= h >> 32;
    }
    uint64_t t = 0;
    for (size_t k = 0; i + k < n; ++k) t |= (uint64_t)p[i + k] << (8 * k);
    h = (h ^ t) * 0xC4CEB9FE1A85EC53ULL;
    h ^= h >> 29;
    return h;
}

static size_t type_bytes(unsigned t) {
    switch (t) {
        case 0x1400: case 0x1401: return 1;           // BYTE, UNSIGNED_BYTE
        case 0x1402: case 0x1403: case 0x140B: case 0x8D61: return 2;  // SHORT, USHORT, HALF_FLOAT(_OES)
        case 0x1404: case 0x1405: case 0x1406: case 0x140C: return 4;  // INT, UINT, FLOAT, FIXED
        default: return 0;
    }
}
static size_t texel_bytes(unsigned fmt, unsigned type) {
    if (type == 0x1403 || type == 0x8033 || type == 0x8034 || type == 0x8363) return 2;  // packed 16 bit
    size_t cp = (fmt == 0x1908) ? 4 : (fmt == 0x1907) ? 3 : (fmt == 0x190A) ? 2 : 1;
    size_t tp = (type == 0x1406 || type == 0x1405) ? 4 : (type == 0x8D61) ? 2 : 1;
    return cp * tp;
}

// True when [p, p+n) is mapped (mincore). Client-side vertex arrays of the original are plain
// process memory: a stale pointer must not crash the game while it is being traced.
static int mem_ok(const void* p, size_t n) {
    if (!p) return 0;
    if (n == 0) return 1;
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)4095;
    uintptr_t e = ((uintptr_t)p + n + 4095) & ~(uintptr_t)4095;
    if (e < a || e - a > ((size_t)1 << 28)) return 0;
    size_t pages = (e - a) / 4096;
    unsigned char* vec = (unsigned char*)malloc(pages);
    if (!vec) return 0;
    int ok = (mincore((void*)a, e - a, vec) == 0);
    free(vec);
    return ok;
}

// ---------------------------------------------------------------- shadow state ---
typedef struct {
    int used, w, h, cmp, levels;
    unsigned ifmt, fmt, type;
    unsigned minf, magf, ws, wt;
    uint64_t tok, subtok;
    unsigned uploads, subs, fbo_attached, copies;
    size_t bytes;
    long ref_frame;  // last recorded frame that referenced the texture
} Tex;
static Tex* g_tex; static size_t g_ntex;
static Tex* tex_get(unsigned id) {
    if (id > (1u << 22)) return NULL;
    if (id >= g_ntex) {
        size_t nn = g_ntex ? g_ntex : 1024;
        while (nn <= id) nn *= 2;
        g_tex = (Tex*)realloc(g_tex, nn * sizeof(Tex));
        memset(g_tex + g_ntex, 0, (nn - g_ntex) * sizeof(Tex));
        g_ntex = nn;
    }
    Tex* t = &g_tex[id];
    if (!t->used) {
        t->used = 1; t->minf = 0x2702; t->magf = 0x2601; t->ws = t->wt = 0x2901; t->ref_frame = -1;
    }
    return t;
}

typedef struct { unsigned id; uint8_t* data; size_t size; unsigned uploads; } Buf;
static Buf* g_buf; static size_t g_nbuf;
static Buf* buf_get(unsigned id) {
    if (id == 0 || id > (1u << 22)) return NULL;
    if (id >= g_nbuf) {
        size_t nn = g_nbuf ? g_nbuf : 256;
        while (nn <= id) nn *= 2;
        g_buf = (Buf*)realloc(g_buf, nn * sizeof(Buf));
        memset(g_buf + g_nbuf, 0, (nn - g_nbuf) * sizeof(Buf));
        g_nbuf = nn;
    }
    return &g_buf[id];
}

typedef struct { int en, size, norm, stride; unsigned type, buf; uintptr_t ptr; } Attr;
typedef struct { Attr a[16]; unsigned elem; } Vao;
static Vao* g_vao; static size_t g_nvao;
static Vao* vao_get(unsigned id) {
    if (id > (1u << 20)) id = 0;
    if (id >= g_nvao) {
        size_t nn = g_nvao ? g_nvao : 64;
        while (nn <= id) nn *= 2;
        g_vao = (Vao*)realloc(g_vao, nn * sizeof(Vao));
        memset(g_vao + g_nvao, 0, (nn - g_nvao) * sizeof(Vao));
        g_nvao = nn;
    }
    return &g_vao[id];
}

typedef struct { unsigned char n; char kind; union { float f[16]; int i[16]; } v; } UVal;
typedef struct { char name[64]; unsigned type; int size; int loc; } UInfo;
typedef struct { char name[40]; unsigned type; int size; int loc; char role[8]; } AInfo;
#define MAXLOC 256
typedef struct {
    int used, linked;
    unsigned sh[8]; int nsh;
    uint64_t vs_hash, fs_hash;
    int nu, na;
    UInfo* uni; AInfo* att;
    UVal* val;
    long ref_frame;
} Prog;
static Prog* g_prog; static size_t g_nprog;
static Prog* prog_get(unsigned id) {
    if (id > (1u << 16)) return NULL;
    if (id >= g_nprog) {
        size_t nn = g_nprog ? g_nprog : 64;
        while (nn <= id) nn *= 2;
        g_prog = (Prog*)realloc(g_prog, nn * sizeof(Prog));
        memset(g_prog + g_nprog, 0, (nn - g_nprog) * sizeof(Prog));
        g_nprog = nn;
    }
    Prog* p = &g_prog[id];
    if (!p->used) { p->used = 1; p->ref_frame = -1; }
    return p;
}
typedef struct { unsigned type; uint64_t hash; } Shader;
static Shader g_sh[4096];

typedef struct { unsigned fbo_tex; } Fbo;
static unsigned g_fbo_color[1024];

// GL state (defaults are the GL initial values)
static int g_en_blend, g_en_cull, g_en_depth, g_en_dither = 1, g_en_poly, g_en_scissor, g_en_stencil, g_en_a2c, g_en_cov;
static unsigned g_bsrc = 1, g_bdst = 0, g_bsrca = 1, g_bdsta = 0, g_beq = 0x8006, g_beqa = 0x8006;
static float g_bcol[4];
static unsigned g_dfunc = 0x201; static int g_dmask = 1; static double g_dn = 0, g_df = 1;
static unsigned g_cullmode = 0x405, g_front = 0x901;
static unsigned char g_cmask[4] = {1, 1, 1, 1};
static unsigned g_sfunc = 0x207, g_sop[3] = {0x1E00, 0x1E00, 0x1E00}, g_smask = 0xFFFFFFFFu; static int g_sref;
static unsigned g_sfmask = 0xFFFFFFFFu;
static int g_scissor[4], g_vp[4];
static float g_poff[2];
static float g_ccol[4]; static double g_cdepth = 1.0;
static unsigned g_unit;  // active texture unit index
static unsigned g_bound2d[16];
static unsigned g_prog_cur, g_vao_cur, g_arraybuf, g_fbo_draw;
static float g_cattr[16][4];

// frame bookkeeping
static unsigned long g_frame;           // completed swaps
static unsigned long g_draw_total;
static unsigned g_f_draws, g_f_arrays, g_f_elems, g_f_clears;
static int g_win_set; static unsigned long g_from, g_to;
static unsigned long g_rng[2048][2]; static int g_nrng;   // GLDT_RANGES=a-b,c-d,...: several recorded windows [a,b) (menu / HUD flows: one run, many screens; 64 windows were the limit before 2026-11-12: a long menu scenario has hundreds)
static int g_keep = 6, g_mindraws = 1, g_geo_on = 1, g_geo_max;   // g_geo_max (GLDT_GEOMAX=n): dump the vertex data only of draws with at most n vertices (2D sprite lanes: no 3D geometry)
static int g_shot_on, g_shot_w = 1280, g_shot_h = 720;
static char g_out[512];
static int g_init;
static char g_skip_path[512];            // GLDT_SKIP: draw calls are swallowed while this file exists (checked once per swap)
static volatile int g_skip;
static int g_skip_log;                   // GLDT_SKIP_LOG=1 (natural-drive census, default off): the skip file also swallows the draws of a RECORDED frame (the draw stream is logged, the rasteriser is not run, the shot is not read back); =2: the same but the geometry (geo_N.bin) is kept
static SB g_fr;            // current frame JSON text
static FILE* g_geo;        // current frame geometry file
static size_t g_geo_off;
static int g_rec;          // currently recording this frame
static long g_ring[256]; static int g_ring_n;
static FILE* g_uplog; static FILE* g_frlog;
static __thread int t_in_swap;

static void init_once(void) {
    if (g_init) return;
    g_init = 1;
    const char* o = getenv("GLDT_OUT");
    if (o && *o) {
        snprintf(g_out, sizeof g_out, "%s", o);
        mkdir(g_out, 0755);
        char sub[600]; snprintf(sub, sizeof sub, "%s/shaders", g_out); mkdir(sub, 0755);
        char fn[600];
        snprintf(fn, sizeof fn, "%s/uploads.log", g_out); g_uplog = fopen(fn, "w");
        snprintf(fn, sizeof fn, "%s/frames.log", g_out); g_frlog = fopen(fn, "w");
    }
    const char* e;
    if ((e = getenv("GLDT_FROM")) && *e) { g_win_set = 1; g_from = strtoul(e, 0, 10); g_to = g_from + 1; }
    if ((e = getenv("GLDT_TO")) && *e) g_to = strtoul(e, 0, 10);
    if ((e = getenv("GLDT_RANGES")) && *e) {
        const char* q = e;
        while (*q && g_nrng < 2048) {
            char* endp;
            unsigned long a = strtoul(q, &endp, 10);
            unsigned long b = a + 1;
            if (*endp == '-') { b = strtoul(endp + 1, &endp, 10); }
            g_rng[g_nrng][0] = a; g_rng[g_nrng][1] = b; ++g_nrng;
            q = endp;
            while (*q == ',' || *q == ' ') ++q;
            if (endp == q && *q && *q != ',') break;
        }
        if (g_nrng) g_win_set = 1;
    }
    if ((e = getenv("GLDT_KEEP")) && *e) g_keep = atoi(e);
    if (g_keep < 1) g_keep = 1;
    if (g_keep > 200) g_keep = 200;
    if ((e = getenv("GLDT_MINDRAWS")) && *e) g_mindraws = atoi(e);
    if ((e = getenv("GLDT_GEO")) && *e) g_geo_on = atoi(e);
    if ((e = getenv("GLDT_GEOMAX")) && *e) g_geo_max = atoi(e);
    if ((e = getenv("GLDT_SHOT")) && *e) g_shot_on = atoi(e);
    if ((e = getenv("GLDT_W")) && *e) g_shot_w = atoi(e);
    if ((e = getenv("GLDT_H")) && *e) g_shot_h = atoi(e);
    // GLDT_SKIP=<file> (route census, 2026-11-11): while this file exists glDrawArrays / glDrawElements / glClear are NOT forwarded to the driver (the call is still
    // recorded and counted), so the original's frames cost almost nothing: on the loaded RPi5 software GL left the original at ~1 logic frame per second, and a
    // leg of 2 km took an hour; with the draws skipped the game runs near real time. The census driver creates the file while it only drives and removes it a
    // few frames before a capture (the frames of the ring are drawn for real).
    if ((e = getenv("GLDT_SKIP")) && *e) snprintf(g_skip_path, sizeof g_skip_path, "%s", e);
    if ((e = getenv("GLDT_SKIP_LOG")) && *e) g_skip_log = atoi(e);
    g_rec = -1;
}

static int want_record(void) {
    if (!g_out[0]) return 0;
    if (g_nrng) { for (int i = 0; i < g_nrng; ++i) if (g_frame >= g_rng[i][0] && g_frame < g_rng[i][1]) return 1; return 0; }
    if (g_win_set) return g_frame >= g_from && g_frame < g_to;
    return 1;
}

// ---------------------------------------------------------------- program / shader bookkeeping ---
static const char* role_of(const char* n) {
    char l[64]; size_t i;
    for (i = 0; n[i] && i < 63; ++i) l[i] = (char)((n[i] >= 'A' && n[i] <= 'Z') ? n[i] + 32 : n[i]);
    l[i] = 0;
    if (strstr(l, "pos")) return "pos";
    if (strstr(l, "tex") || strstr(l, "uv") || strstr(l, "coord")) return "uv";
    if (strstr(l, "col")) return "color";
    if (strstr(l, "norm")) return "normal";
    if (strstr(l, "bone") || strstr(l, "weight") || strstr(l, "joint")) return "skin";
    return "other";
}

static void prog_reflect(unsigned id) {
    Prog* p = prog_get(id);
    if (!p) return;
    RES(glGetProgramiv); RES(glGetActiveUniform); RES(glGetUniformLocation);
    RES(glGetActiveAttrib); RES(glGetAttribLocation);
    free(p->uni); free(p->att); free(p->val);
    p->uni = NULL; p->att = NULL; p->val = NULL; p->nu = p->na = 0;
    p->val = (UVal*)calloc(MAXLOC, sizeof(UVal));
    p->linked = 1;
    int n = 0, ok = 0;
    if (r_glGetProgramiv) r_glGetProgramiv(id, 0x8B82, &ok);  // LINK_STATUS
    if (!ok || !r_glGetProgramiv) return;
    r_glGetProgramiv(id, 0x8B86, &n);  // ACTIVE_UNIFORMS
    if (n > 0 && n < 512) {
        p->uni = (UInfo*)calloc((size_t)n, sizeof(UInfo));
        for (int i = 0; i < n; ++i) {
            char name[64] = {0}; int len = 0, size = 0; unsigned type = 0;
            r_glGetActiveUniform(id, (unsigned)i, 63, &len, &size, &type, name);
            // strip the "[0]" suffix of arrays
            char* b = strstr(name, "[0]");
            char base[64]; snprintf(base, sizeof base, "%s", name);
            if (b) *strstr(base, "[0]") = 0;
            UInfo* u = &p->uni[p->nu++];
            snprintf(u->name, sizeof u->name, "%s", base);
            u->type = type; u->size = size;
            u->loc = r_glGetUniformLocation(id, name);
        }
    }
    r_glGetProgramiv(id, 0x8B89, &n);  // ACTIVE_ATTRIBUTES
    if (n > 0 && n < 64) {
        p->att = (AInfo*)calloc((size_t)n, sizeof(AInfo));
        for (int i = 0; i < n; ++i) {
            char name[64] = {0}; int len = 0, size = 0; unsigned type = 0;
            r_glGetActiveAttrib(id, (unsigned)i, 63, &len, &size, &type, name);
            AInfo* a = &p->att[p->na++];
            snprintf(a->name, sizeof a->name, "%s", name);
            a->type = type; a->size = size;
            a->loc = r_glGetAttribLocation(id, name);
            snprintf(a->role, sizeof a->role, "%s", role_of(name));
        }
    }
}

static void uval_set_f(int loc, int count, int comps, const float* v, char kind) {
    Prog* p = prog_get(g_prog_cur);
    if (!p || !p->val || loc < 0) return;
    for (int i = 0; i < count; ++i) {
        int l = loc + i;
        if (l >= MAXLOC) break;
        UVal* u = &p->val[l];
        u->n = (unsigned char)comps; u->kind = kind;
        memcpy(u->v.f, v + (size_t)i * (size_t)comps, (size_t)comps * sizeof(float));
    }
}
static void uval_set_i(int loc, int count, int comps, const int* v) {
    Prog* p = prog_get(g_prog_cur);
    if (!p || !p->val || loc < 0) return;
    for (int i = 0; i < count; ++i) {
        int l = loc + i;
        if (l >= MAXLOC) break;
        UVal* u = &p->val[l];
        u->n = (unsigned char)comps; u->kind = 'i';
        memcpy(u->v.i, v + (size_t)i * (size_t)comps, (size_t)comps * sizeof(int));
    }
}

// ---------------------------------------------------------------- draw recording ---
static void geo_write(const void* d, size_t n, size_t* off) {
    *off = g_geo_off;
    if (g_geo) { fwrite(d, 1, n, g_geo); g_geo_off += n; }
}

static int decode_attr(const Attr* a, unsigned long v0, unsigned long v1, float* out, int dim) {
    size_t eb = type_bytes(a->type);
    if (!eb) return 0;
    size_t stride = a->stride ? (size_t)a->stride : eb * (size_t)a->size;
    const uint8_t* base = NULL; size_t limit = (size_t)-1;
    if (a->buf) {
        Buf* b = buf_get(a->buf);
        if (!b || !b->data) return 0;
        base = b->data + a->ptr; limit = b->size;
        if (a->ptr > limit) return 0;
        limit -= a->ptr;
    } else {
        base = (const uint8_t*)a->ptr;
        if (!base) return 0;
        if (!mem_ok(base + (size_t)v0 * stride, (size_t)(v1 - v0) * stride + eb * (size_t)a->size)) return 0;
    }
    for (unsigned long v = v0; v <= v1; ++v) {
        size_t off = (size_t)v * stride;
        if (a->buf && off + eb * (size_t)a->size > limit) return 0;
        const uint8_t* q = base + off;
        for (int c = 0; c < dim; ++c) {
            float f = 0.0f;
            if (c < a->size) {
                const uint8_t* e = q + (size_t)c * eb;
                switch (a->type) {
                    case 0x1400: { int8_t x; memcpy(&x, e, 1); f = a->norm ? fmaxf((float)x / 127.0f, -1.0f) : (float)x; break; }
                    case 0x1401: { uint8_t x; memcpy(&x, e, 1); f = a->norm ? (float)x / 255.0f : (float)x; break; }
                    case 0x1402: { int16_t x; memcpy(&x, e, 2); f = a->norm ? fmaxf((float)x / 32767.0f, -1.0f) : (float)x; break; }
                    case 0x1403: { uint16_t x; memcpy(&x, e, 2); f = a->norm ? (float)x / 65535.0f : (float)x; break; }
                    case 0x1404: { int32_t x; memcpy(&x, e, 4); f = (float)x; break; }
                    case 0x1405: { uint32_t x; memcpy(&x, e, 4); f = (float)x; break; }
                    case 0x1406: { memcpy(&f, e, 4); break; }
                    case 0x140C: { int32_t x; memcpy(&x, e, 4); f = (float)x / 65536.0f; break; }
                    default: f = 0.0f;
                }
            } else {
                f = (c == 3) ? 1.0f : 0.0f;
            }
            *out++ = f;
        }
    }
    return 1;
}

static void sb_uval(SB* s, const UVal* u) {
    if (!u->n) { sb_put(s, "null"); return; }
    sb_put(s, "[");
    for (int i = 0; i < u->n; ++i) {
        if (i) sb_put(s, ",");
        if (u->kind == 'i') sb_printf(s, "%d", u->v.i[i]); else sb_f(s, u->v.f[i]);
    }
    sb_put(s, "]");
}

static void rec_draw(const char* call, unsigned mode, int first, int count, unsigned itype, const void* iptr) {
    Prog* p = prog_get(g_prog_cur);
    Vao* vao = vao_get(g_vao_cur);
    SB* s = &g_fr;
    // index data: hash, range, (copy to geo)
    unsigned long vmin = 0, vmax = 0; uint64_t ihash = 0; int have_idx = 0;
    uint32_t* idx32 = NULL; size_t ioff = 0; unsigned ibuf = 0;
    if (itype) {
        size_t ib = type_bytes(itype);
        const uint8_t* ip = NULL;
        if (vao->elem) {
            Buf* b = buf_get(vao->elem);
            ibuf = vao->elem;
            if (b && b->data && (uintptr_t)iptr + (size_t)count * ib <= b->size) ip = b->data + (uintptr_t)iptr;
        } else {
            ip = (const uint8_t*)iptr;
            if (ip && !mem_ok(ip, (size_t)(count > 0 ? count : 0) * ib)) ip = NULL;
        }
        if (ip && ib && count > 0 && count <= (1 << 24)) {
            have_idx = 1;
            ihash = fnv64(ip, (size_t)count * ib);
            vmin = (unsigned long)-1; vmax = 0;
            idx32 = (uint32_t*)malloc((size_t)count * 4);
            for (int i = 0; i < count; ++i) {
                uint32_t v = 0;
                if (ib == 1) v = ip[i]; else if (ib == 2) { uint16_t x; memcpy(&x, ip + 2 * (size_t)i, 2); v = x; }
                else { memcpy(&v, ip + 4 * (size_t)i, 4); }
                idx32[i] = v;
                if (v < vmin) vmin = v;
                if (v > vmax) vmax = v;
            }
            if (vmin == (unsigned long)-1) { vmin = 0; vmax = 0; }
        }
    } else {
        vmin = (unsigned long)(first < 0 ? 0 : first);
        vmax = vmin + (unsigned long)(count > 0 ? count - 1 : 0);
    }
    sb_printf(s, "{\"k\":\"draw\",\"n\":%lu,\"f\":%lu,\"fd\":%u,\"call\":\"%s\",\"mode\":%u,\"count\":%d,\"first\":%d,\"itype\":%u",
              g_draw_total, g_frame, g_f_draws, call, mode, count, first, itype);
    if (itype) sb_printf(s, ",\"ihash\":\"%016llx\",\"ibuf\":%u,\"ioff\":%llu,\"vmin\":%lu,\"vmax\":%lu", (unsigned long long)ihash, ibuf, ibuf ? (unsigned long long)(uintptr_t)iptr : 0ull, vmin, vmax);
    sb_printf(s, ",\"fbo\":%u,\"fbotex\":%u,\"prog\":%u", g_fbo_draw, g_fbo_draw < 1024 ? g_fbo_color[g_fbo_draw] : 0, g_prog_cur);
    if (p) {
        sb_printf(s, ",\"vs\":\"%016llx\",\"fs\":\"%016llx\"", (unsigned long long)p->vs_hash, (unsigned long long)p->fs_hash);
        p->ref_frame = (long)g_frame;
    }
    sb_printf(s, ",\"vp\":[%d,%d,%d,%d]", g_vp[0], g_vp[1], g_vp[2], g_vp[3]);
    sb_printf(s, ",\"en\":{\"blend\":%d,\"depth\":%d,\"cull\":%d,\"scissor\":%d,\"stencil\":%d,\"dither\":%d,\"polyoff\":%d}",
              g_en_blend, g_en_depth, g_en_cull, g_en_scissor, g_en_stencil, g_en_dither, g_en_poly);
    sb_printf(s, ",\"blend\":[%u,%u,%u,%u,%u,%u]", g_bsrc, g_bdst, g_bsrca, g_bdsta, g_beq, g_beqa);
    sb_printf(s, ",\"depth\":[%u,%d]", g_dfunc, g_dmask);
    sb_printf(s, ",\"cull\":[%u,%u],\"cmask\":[%d,%d,%d,%d]", g_cullmode, g_front, g_cmask[0], g_cmask[1], g_cmask[2], g_cmask[3]);
    sb_printf(s, ",\"scissor\":[%d,%d,%d,%d]", g_scissor[0], g_scissor[1], g_scissor[2], g_scissor[3]);
    sb_printf(s, ",\"stencil\":[%u,%d,%u,%u,%u,%u]", g_sfunc, g_sref, g_sfmask, g_sop[0], g_sop[1], g_sop[2]);
    if (g_en_poly) sb_printf(s, ",\"poff\":[%.6g,%.6g]", (double)g_poff[0], (double)g_poff[1]);
    // textures
    sb_put(s, ",\"tex\":[");
    int firsttex = 1;
    for (unsigned u = 0; u < 16; ++u) {
        unsigned id = g_bound2d[u];
        if (!id) continue;
        Tex* t = tex_get(id);
        if (!t) continue;
        t->ref_frame = (long)g_frame;
        if (!firsttex) sb_put(s, ",");
        firsttex = 0;
        sb_printf(s, "{\"u\":%u,\"id\":%u,\"w\":%d,\"h\":%d,\"ifmt\":%u,\"fmt\":%u,\"type\":%u,\"cmp\":%d,\"lv\":%d,\"min\":%u,\"mag\":%u,\"ws\":%u,\"wt\":%u,\"tok\":\"%016llx\",\"sub\":%u,\"subtok\":\"%016llx\",\"fboatt\":%u}",
                  u, id, t->w, t->h, t->ifmt, t->fmt, t->type, t->cmp, t->levels, t->minf, t->magf, t->ws, t->wt,
                  (unsigned long long)t->tok, t->subs, (unsigned long long)t->subtok, t->fbo_attached);
    }
    sb_put(s, "]");
    // uniforms
    sb_put(s, ",\"uni\":{");
    if (p && p->uni) {
        int first_u = 1;
        for (int i = 0; i < p->nu; ++i) {
            UInfo* u = &p->uni[i];
            if (u->loc < 0) continue;
            if (!first_u) sb_put(s, ",");
            first_u = 0;
            sb_printf(s, "\"%s\":{\"t\":%u,\"sz\":%d,\"v\":", u->name, u->type, u->size);
            if (u->size > 1) {
                sb_put(s, "[");
                for (int e = 0; e < u->size && u->loc + e < MAXLOC; ++e) {
                    if (e) sb_put(s, ",");
                    sb_uval(s, &p->val[u->loc + e]);
                }
                sb_put(s, "]");
            } else {
                sb_uval(s, &p->val[u->loc]);
            }
            if (u->loc < MAXLOC && p->val[u->loc].kind == 'M') sb_put(s, ",\"tr\":1");
            sb_put(s, "}");
        }
    }
    sb_put(s, "}");
    // attributes (+ decoded data)
    sb_put(s, ",\"att\":[");
    int first_a = 1;
    int do_geo = g_geo_on && g_geo && count > 0 && vmax >= vmin && (vmax - vmin) < (1ul << 21) && (g_geo_max <= 0 || (vmax - vmin + 1) <= (unsigned long)g_geo_max);
    unsigned long nv = (vmax >= vmin) ? (vmax - vmin + 1) : 0;
    for (int loc = 0; loc < 16; ++loc) {
        const Attr* a = &vao->a[loc];
        const AInfo* ai = NULL;
        if (p && p->att) for (int k = 0; k < p->na; ++k) if (p->att[k].loc == loc) { ai = &p->att[k]; break; }
        if (!ai && !a->en) continue;
        if (!first_a) sb_put(s, ",");
        first_a = 0;
        sb_printf(s, "{\"loc\":%d,\"name\":\"%s\",\"role\":\"%s\",\"en\":%d", loc, ai ? ai->name : "?", ai ? ai->role : "?", a->en);
        if (a->en) {
            sb_printf(s, ",\"size\":%d,\"type\":%u,\"norm\":%d,\"stride\":%d,\"buf\":%u,\"ptr\":%llu", a->size, a->type, a->norm, a->stride, a->buf, (unsigned long long)a->ptr);
            if (do_geo && ai) {
                int dim = a->size > 0 && a->size <= 4 ? a->size : 4;
                float* tmp = (float*)malloc((size_t)nv * (size_t)dim * sizeof(float));
                if (tmp && decode_attr(a, vmin, vmax, tmp, dim)) {
                    size_t off = 0;
                    geo_write(tmp, (size_t)nv * (size_t)dim * sizeof(float), &off);
                    sb_printf(s, ",\"geo\":{\"off\":%zu,\"n\":%lu,\"dim\":%d,\"v0\":%lu}", off, nv, dim, vmin);
                } else {
                    sb_put(s, ",\"geo\":null");
                }
                free(tmp);
            }
        } else {
            sb_put(s, ",\"const\":["); for (int c = 0; c < 4; ++c) { if (c) sb_put(s, ","); sb_f(s, g_cattr[loc][c]); } sb_put(s, "]");
        }
        sb_put(s, "}");
    }
    sb_put(s, "]");
    if (have_idx && do_geo) {
        geo_write(idx32, (size_t)count * 4, &ioff);
        sb_printf(s, ",\"geoidx\":{\"off\":%zu,\"n\":%d}", ioff, count);
    }
    sb_put(s, "}\n");
    free(idx32);
}

// ---------------------------------------------------------------- frame control ---
static void frame_files_open(void) {
    if (!g_out[0]) return;
    char fn[640];
    if (g_geo_on && !(g_skip && g_skip_log == 1)) {   // GLDT_SKIP_LOG=1: a skip-logged frame (draws swallowed) keeps no vertex data (the dense natural-drive windows compare draw streams); GLDT_SKIP_LOG=2 (menu series): the draws are swallowed but the vertex data is kept
        snprintf(fn, sizeof fn, "%s/geo_%lu.bin", g_out, g_frame);
        g_geo = fopen(fn, "wb");
        g_geo_off = 0;
    }
    g_fr.n = 0;
    if (g_fr.p) g_fr.p[0] = 0;
}

static void emit_tables(void) {
    SB* s = &g_fr;
    for (size_t i = 0; i < g_ntex; ++i) {
        Tex* t = &g_tex[i];
        if (!t->used || t->ref_frame != (long)g_frame) continue;
        sb_printf(s, "{\"k\":\"tex\",\"id\":%zu,\"w\":%d,\"h\":%d,\"ifmt\":%u,\"fmt\":%u,\"type\":%u,\"cmp\":%d,\"lv\":%d,\"min\":%u,\"mag\":%u,\"ws\":%u,\"wt\":%u,\"tok\":\"%016llx\",\"uploads\":%u,\"subs\":%u,\"bytes\":%zu}\n",
                  i, t->w, t->h, t->ifmt, t->fmt, t->type, t->cmp, t->levels, t->minf, t->magf, t->ws, t->wt,
                  (unsigned long long)t->tok, t->uploads, t->subs, t->bytes);
    }
    for (size_t i = 0; i < g_nprog; ++i) {
        Prog* p = &g_prog[i];
        if (!p->used || p->ref_frame != (long)g_frame) continue;
        sb_printf(s, "{\"k\":\"prog\",\"id\":%zu,\"vs\":\"%016llx\",\"fs\":\"%016llx\",\"uniforms\":[", i,
                  (unsigned long long)p->vs_hash, (unsigned long long)p->fs_hash);
        for (int k = 0; k < p->nu; ++k)
            sb_printf(s, "%s{\"name\":\"%s\",\"type\":%u,\"size\":%d,\"loc\":%d}", k ? "," : "", p->uni[k].name, p->uni[k].type, p->uni[k].size, p->uni[k].loc);
        sb_put(s, "],\"attribs\":[");
        for (int k = 0; k < p->na; ++k)
            sb_printf(s, "%s{\"name\":\"%s\",\"type\":%u,\"size\":%d,\"loc\":%d,\"role\":\"%s\"}", k ? "," : "", p->att[k].name, p->att[k].type, p->att[k].size, p->att[k].loc, p->att[k].role);
        sb_put(s, "]}\n");
    }
}

static void frame_end(void) {
    init_once();
    if (g_frlog) {
        fprintf(g_frlog, "%lu draws=%u arrays=%u elements=%u clears=%u\n", g_frame, g_f_draws, g_f_arrays, g_f_elems, g_f_clears);
        fflush(g_frlog);
    }
    if (g_rec == 1) {
        int keep = g_win_set ? 1 : (int)(g_f_draws >= (unsigned)g_mindraws);
        if (g_geo) { fclose(g_geo); g_geo = NULL; }
        if (keep) {
            emit_tables();
            char fn[640];
            snprintf(fn, sizeof fn, "%s/fr_%lu.jsonl", g_out, g_frame);
            FILE* f = fopen(fn, "wb");
            if (f) { fwrite(g_fr.p ? g_fr.p : "", 1, g_fr.n, f); fclose(f); }
            if (!g_win_set) {
                // ring: forget frames older than the newest g_keep recorded ones
                if (g_ring_n < 256) g_ring[g_ring_n++] = (long)g_frame;
                while (g_ring_n > g_keep) {
                    char old[640];
                    snprintf(old, sizeof old, "%s/fr_%ld.jsonl", g_out, g_ring[0]); unlink(old);
                    snprintf(old, sizeof old, "%s/geo_%ld.bin", g_out, g_ring[0]); unlink(old);
                    snprintf(old, sizeof old, "%s/shot_%ld.ppm", g_out, g_ring[0]); unlink(old);
                    memmove(g_ring, g_ring + 1, (size_t)(g_ring_n - 1) * sizeof(long));
                    --g_ring_n;
                }
            }
        } else {
            char old[640];
            snprintf(old, sizeof old, "%s/geo_%lu.bin", g_out, g_frame); unlink(old);
            snprintf(old, sizeof old, "%s/shot_%lu.ppm", g_out, g_frame); unlink(old);
        }
        g_fr.n = 0;
    }
    ++g_frame;
    g_f_draws = g_f_arrays = g_f_elems = g_f_clears = 0;
    g_rec = want_record() ? 1 : 0;
    g_skip = (g_skip_path[0] && access(g_skip_path, F_OK) == 0 && (g_rec != 1 || g_skip_log)) ? 1 : 0;   // never skip a frame that is being recorded (unless GLDT_SKIP_LOG)
    if (g_rec == 1) frame_files_open();
}

static void on_draw(const char* call, unsigned mode, int first, int count, unsigned itype, const void* iptr) {
    init_once();
    if (g_rec < 0) { g_rec = want_record() ? 1 : 0; if (g_rec == 1) frame_files_open(); }
    ++g_draw_total;
    if (g_rec == 1) rec_draw(call, mode, first, count, itype, iptr);
    ++g_f_draws;
    if (itype) ++g_f_elems; else ++g_f_arrays;
}

// ---------------------------------------------------------------- hooks: state ---
static void set_cap(unsigned c, int v) {
    switch (c) {
        case 0x0BE2: g_en_blend = v; break;
        case 0x0B44: g_en_cull = v; break;
        case 0x0B71: g_en_depth = v; break;
        case 0x0BD0: g_en_dither = v; break;
        case 0x8037: g_en_poly = v; break;
        case 0x0C11: g_en_scissor = v; break;
        case 0x0B90: g_en_stencil = v; break;
        case 0x809E: g_en_a2c = v; break;
        case 0x80A0: g_en_cov = v; break;
        default: break;
    }
}
void glEnable(unsigned c) { RES(glEnable); LOCK(); set_cap(c, 1); UNLOCK(); if (r_glEnable) r_glEnable(c); }
void glDisable(unsigned c) { RES(glDisable); LOCK(); set_cap(c, 0); UNLOCK(); if (r_glDisable) r_glDisable(c); }
void glBlendFunc(unsigned s, unsigned d) { RES(glBlendFunc); LOCK(); g_bsrc = g_bsrca = s; g_bdst = g_bdsta = d; UNLOCK(); if (r_glBlendFunc) r_glBlendFunc(s, d); }
void glBlendFuncSeparate(unsigned a, unsigned b, unsigned c, unsigned d) { RES(glBlendFuncSeparate); LOCK(); g_bsrc = a; g_bdst = b; g_bsrca = c; g_bdsta = d; UNLOCK(); if (r_glBlendFuncSeparate) r_glBlendFuncSeparate(a, b, c, d); }
void glBlendEquation(unsigned m) { RES(glBlendEquation); LOCK(); g_beq = g_beqa = m; UNLOCK(); if (r_glBlendEquation) r_glBlendEquation(m); }
void glBlendEquationSeparate(unsigned a, unsigned b) { RES(glBlendEquationSeparate); LOCK(); g_beq = a; g_beqa = b; UNLOCK(); if (r_glBlendEquationSeparate) r_glBlendEquationSeparate(a, b); }
void glBlendColor(float r, float g, float b, float a) { RES(glBlendColor); LOCK(); g_bcol[0] = r; g_bcol[1] = g; g_bcol[2] = b; g_bcol[3] = a; UNLOCK(); if (r_glBlendColor) r_glBlendColor(r, g, b, a); }
void glDepthFunc(unsigned f) { RES(glDepthFunc); LOCK(); g_dfunc = f; UNLOCK(); if (r_glDepthFunc) r_glDepthFunc(f); }
void glDepthMask(unsigned char m) { RES(glDepthMask); LOCK(); g_dmask = m ? 1 : 0; UNLOCK(); if (r_glDepthMask) r_glDepthMask(m); }
void glDepthRange(double n, double f) { RES(glDepthRange); LOCK(); g_dn = n; g_df = f; UNLOCK(); if (r_glDepthRange) r_glDepthRange(n, f); }
void glDepthRangef(float n, float f) { RES(glDepthRangef); LOCK(); g_dn = n; g_df = f; UNLOCK(); if (r_glDepthRangef) r_glDepthRangef(n, f); }
void glCullFace(unsigned m) { RES(glCullFace); LOCK(); g_cullmode = m; UNLOCK(); if (r_glCullFace) r_glCullFace(m); }
void glFrontFace(unsigned m) { RES(glFrontFace); LOCK(); g_front = m; UNLOCK(); if (r_glFrontFace) r_glFrontFace(m); }
void glColorMask(unsigned char r, unsigned char g, unsigned char b, unsigned char a) { RES(glColorMask); LOCK(); g_cmask[0] = r; g_cmask[1] = g; g_cmask[2] = b; g_cmask[3] = a; UNLOCK(); if (r_glColorMask) r_glColorMask(r, g, b, a); }
void glStencilFunc(unsigned f, int r, unsigned m) { RES(glStencilFunc); LOCK(); g_sfunc = f; g_sref = r; g_sfmask = m; UNLOCK(); if (r_glStencilFunc) r_glStencilFunc(f, r, m); }
void glStencilOp(unsigned a, unsigned b, unsigned c) { RES(glStencilOp); LOCK(); g_sop[0] = a; g_sop[1] = b; g_sop[2] = c; UNLOCK(); if (r_glStencilOp) r_glStencilOp(a, b, c); }
void glStencilMask(unsigned m) { RES(glStencilMask); LOCK(); g_smask = m; UNLOCK(); if (r_glStencilMask) r_glStencilMask(m); }
void glScissor(int x, int y, int w, int h) { RES(glScissor); LOCK(); g_scissor[0] = x; g_scissor[1] = y; g_scissor[2] = w; g_scissor[3] = h; UNLOCK(); if (r_glScissor) r_glScissor(x, y, w, h); }
void glViewport(int x, int y, int w, int h) { RES(glViewport); LOCK(); g_vp[0] = x; g_vp[1] = y; g_vp[2] = w; g_vp[3] = h; UNLOCK(); if (r_glViewport) r_glViewport(x, y, w, h); }
void glPolygonOffset(float f, float u) { RES(glPolygonOffset); LOCK(); g_poff[0] = f; g_poff[1] = u; UNLOCK(); if (r_glPolygonOffset) r_glPolygonOffset(f, u); }
void glClearColor(float r, float g, float b, float a) { RES(glClearColor); LOCK(); g_ccol[0] = r; g_ccol[1] = g; g_ccol[2] = b; g_ccol[3] = a; UNLOCK(); if (r_glClearColor) r_glClearColor(r, g, b, a); }
void glClearDepth(double d) { RES(glClearDepth); LOCK(); g_cdepth = d; UNLOCK(); if (r_glClearDepth) r_glClearDepth(d); }
void glClearDepthf(float d) { RES(glClearDepthf); LOCK(); g_cdepth = d; UNLOCK(); if (r_glClearDepthf) r_glClearDepthf(d); }
void glClear(unsigned m) {
    RES(glClear);
    LOCK();
    init_once();
    if (g_rec < 0) { g_rec = want_record() ? 1 : 0; if (g_rec == 1) frame_files_open(); }
    ++g_f_clears;
    if (g_rec == 1)
        sb_printf(&g_fr, "{\"k\":\"clear\",\"f\":%lu,\"fd\":%u,\"mask\":%u,\"color\":[%.6g,%.6g,%.6g,%.6g],\"depth\":%.6g,\"fbo\":%u,\"scissor_en\":%d,\"scissor\":[%d,%d,%d,%d],\"cmask\":[%d,%d,%d,%d],\"dmask\":%d}\n",
                  g_frame, g_f_draws, m, (double)g_ccol[0], (double)g_ccol[1], (double)g_ccol[2], (double)g_ccol[3], g_cdepth, g_fbo_draw,
                  g_en_scissor, g_scissor[0], g_scissor[1], g_scissor[2], g_scissor[3], g_cmask[0], g_cmask[1], g_cmask[2], g_cmask[3], g_dmask);
    UNLOCK();
    if (r_glClear) r_glClear(m);
}

// ---------------------------------------------------------------- hooks: textures ---
void glActiveTexture(unsigned u) { RES(glActiveTexture); LOCK(); g_unit = (u >= 0x84C0 && u < 0x84C0 + 16) ? u - 0x84C0 : 0; UNLOCK(); if (r_glActiveTexture) r_glActiveTexture(u); }
void glBindTexture(unsigned target, unsigned id) {
    RES(glBindTexture);
    LOCK();
    if (target == 0x0DE1) { g_bound2d[g_unit] = id; if (id) tex_get(id); }
    UNLOCK();
    if (r_glBindTexture) r_glBindTexture(target, id);
}
void glGenTextures(int n, unsigned* ids) { RES(glGenTextures); if (r_glGenTextures) r_glGenTextures(n, ids); LOCK(); for (int i = 0; i < n && ids; ++i) { Tex* t = tex_get(ids[i]); if (t) { unsigned keep = 0; (void)keep; memset(t, 0, sizeof *t); t->used = 1; t->minf = 0x2702; t->magf = 0x2601; t->ws = t->wt = 0x2901; t->ref_frame = -1; } } UNLOCK(); }
void glDeleteTextures(int n, const unsigned* ids) {
    RES(glDeleteTextures);
    LOCK();
    for (int i = 0; i < n && ids; ++i) {
        Tex* t = tex_get(ids[i]);
        if (t) memset(t, 0, sizeof *t);
        for (int u = 0; u < 16; ++u) if (g_bound2d[u] == ids[i]) g_bound2d[u] = 0;
    }
    UNLOCK();
    if (r_glDeleteTextures) r_glDeleteTextures(n, ids);
}
// GLDT_TEXDUMP=1 (default on for a process called "dgf", the original): every level-0 texture upload payload is
// written once to <out>/tex/<token>.bin (ETC1/EC1A blobs and RGBA/4444 images exactly as handed to the driver), so
// the original's atlases can be decoded and compared offline; uploads.log gives id, size, formats and token.
static int g_texdump = -1;
static void dump_tex(uint64_t tok, const void* p, size_t n) {
    if (!p || !n || !g_out[0]) return;
    if (g_texdump < 0) {
        const char* e = getenv("GLDT_TEXDUMP");
        if (e && *e) g_texdump = atoi(e);
        else {
            char exe[512]; ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
            exe[k > 0 ? k : 0] = 0;
            const char* b = strrchr(exe, '/'); b = b ? b + 1 : exe;
            g_texdump = (strcmp(b, "dgf") == 0);
        }
        if (g_texdump) { char d[600]; snprintf(d, sizeof d, "%s/tex", g_out); mkdir(d, 0755); }
    }
    if (!g_texdump) return;
    char fn[700];
    snprintf(fn, sizeof fn, "%s/tex/%016llx.bin", g_out, (unsigned long long)tok);
    if (access(fn, F_OK) == 0) return;
    FILE* f = fopen(fn, "wb");
    if (f) { fwrite(p, 1, n, f); fclose(f); }
}
static void log_upload(const char* how, unsigned id, int w, int h, unsigned ifmt, unsigned fmt, unsigned type, size_t bytes, uint64_t tok) {
    if (g_uplog) {
        fprintf(g_uplog, "f=%lu %s id=%u %dx%d ifmt=0x%x fmt=0x%x type=0x%x bytes=%zu tok=%016llx\n", g_frame, how, id, w, h, ifmt, fmt, type, bytes, (unsigned long long)tok);
        fflush(g_uplog);
    }
}
void glTexImage2D(unsigned target, int level, int ifmt, int w, int h, int border, unsigned fmt, unsigned type, const void* px) {
    RES(glTexImage2D);
    LOCK();
    init_once();
    if (target == 0x0DE1) {
        Tex* t = tex_get(g_bound2d[g_unit]);
        if (t && level == 0) {
            size_t nb = (size_t)w * (size_t)h * texel_bytes(fmt, type);
            t->w = w; t->h = h; t->ifmt = (unsigned)ifmt; t->fmt = fmt; t->type = type; t->cmp = 0;
            t->bytes = px ? nb : 0; t->tok = px ? fast64(px, nb) : 0; t->subtok = 0; ++t->uploads; t->subs = 0; t->levels = 1;
            log_upload("tex", g_bound2d[g_unit], w, h, (unsigned)ifmt, fmt, type, t->bytes, t->tok);
            if (px) dump_tex(t->tok, px, nb);
        } else if (t && level > 0 && t->levels < level + 1) {
            t->levels = level + 1;
        }
    }
    UNLOCK();
    if (r_glTexImage2D) r_glTexImage2D(target, level, ifmt, w, h, border, fmt, type, px);
}
void glCompressedTexImage2D(unsigned target, int level, unsigned ifmt, int w, int h, int border, int size, const void* data) {
    RES(glCompressedTexImage2D);
    LOCK();
    init_once();
    if (target == 0x0DE1) {
        Tex* t = tex_get(g_bound2d[g_unit]);
        if (t && level == 0) {
            t->w = w; t->h = h; t->ifmt = ifmt; t->fmt = 0; t->type = 0; t->cmp = 1;
            t->bytes = (size_t)size; t->tok = data ? fast64(data, (size_t)size) : 0; t->subtok = 0; ++t->uploads; t->subs = 0; t->levels = 1;
            log_upload("ctex", g_bound2d[g_unit], w, h, ifmt, 0, 0, t->bytes, t->tok);
            if (data) dump_tex(t->tok, data, (size_t)size);
        } else if (t && level > 0 && t->levels < level + 1) {
            t->levels = level + 1;
        }
    }
    UNLOCK();
    if (r_glCompressedTexImage2D) r_glCompressedTexImage2D(target, level, ifmt, w, h, border, size, data);
}
void glTexSubImage2D(unsigned target, int level, int x, int y, int w, int h, unsigned fmt, unsigned type, const void* px) {
    RES(glTexSubImage2D);
    LOCK();
    if (target == 0x0DE1 && level == 0) {
        Tex* t = tex_get(g_bound2d[g_unit]);
        if (t) {
            size_t nb = (size_t)w * (size_t)h * texel_bytes(fmt, type);
            t->subtok ^= (px ? fast64(px, nb) : 0) + 0x9E3779B97F4A7C15ULL * (uint64_t)(unsigned)(x * 31 + y);
            ++t->subs;
        }
    }
    UNLOCK();
    if (r_glTexSubImage2D) r_glTexSubImage2D(target, level, x, y, w, h, fmt, type, px);
}
void glCompressedTexSubImage2D(unsigned target, int level, int x, int y, int w, int h, unsigned fmt, int size, const void* data) {
    RES(glCompressedTexSubImage2D);
    LOCK();
    if (target == 0x0DE1 && level == 0) {
        Tex* t = tex_get(g_bound2d[g_unit]);
        if (t) { t->subtok ^= (data ? fast64(data, (size_t)size) : 0) + (uint64_t)(unsigned)(x * 31 + y); ++t->subs; }
    }
    UNLOCK();
    if (r_glCompressedTexSubImage2D) r_glCompressedTexSubImage2D(target, level, x, y, w, h, fmt, size, data);
}
void glCopyTexImage2D(unsigned target, int level, unsigned ifmt, int x, int y, int w, int h, int border) {
    RES(glCopyTexImage2D);
    LOCK();
    if (target == 0x0DE1 && level == 0) { Tex* t = tex_get(g_bound2d[g_unit]); if (t) { t->w = w; t->h = h; t->ifmt = ifmt; ++t->copies; t->levels = 1; } }
    UNLOCK();
    if (r_glCopyTexImage2D) r_glCopyTexImage2D(target, level, ifmt, x, y, w, h, border);
}
void glCopyTexSubImage2D(unsigned target, int level, int xo, int yo, int x, int y, int w, int h) {
    RES(glCopyTexSubImage2D);
    LOCK();
    if (target == 0x0DE1) { Tex* t = tex_get(g_bound2d[g_unit]); if (t) ++t->copies; }
    UNLOCK();
    if (r_glCopyTexSubImage2D) r_glCopyTexSubImage2D(target, level, xo, yo, x, y, w, h);
}
static void tex_param(unsigned target, unsigned pname, unsigned v) {
    if (target != 0x0DE1) return;
    Tex* t = tex_get(g_bound2d[g_unit]);
    if (!t) return;
    switch (pname) {
        case 0x2801: t->minf = v; break;
        case 0x2800: t->magf = v; break;
        case 0x2802: t->ws = v; break;
        case 0x2803: t->wt = v; break;
        default: break;
    }
}
void glTexParameteri(unsigned t, unsigned p, int v) { RES(glTexParameteri); LOCK(); tex_param(t, p, (unsigned)v); UNLOCK(); if (r_glTexParameteri) r_glTexParameteri(t, p, v); }
void glTexParameterf(unsigned t, unsigned p, float v) { RES(glTexParameterf); LOCK(); tex_param(t, p, (unsigned)v); UNLOCK(); if (r_glTexParameterf) r_glTexParameterf(t, p, v); }
void glGenerateMipmap(unsigned target) {
    RES(glGenerateMipmap);
    LOCK();
    if (target == 0x0DE1) { Tex* t = tex_get(g_bound2d[g_unit]); if (t) { int m = 1, w = t->w > t->h ? t->w : t->h; while (w > 1) { w >>= 1; ++m; } t->levels = m; } }
    UNLOCK();
    if (r_glGenerateMipmap) r_glGenerateMipmap(target);
}

// ---------------------------------------------------------------- hooks: buffers / vertex arrays ---
void glBindBuffer(unsigned target, unsigned b) {
    RES(glBindBuffer);
    LOCK();
    if (target == 0x8892) g_arraybuf = b;
    else if (target == 0x8893) vao_get(g_vao_cur)->elem = b;
    UNLOCK();
    if (r_glBindBuffer) r_glBindBuffer(target, b);
}
static unsigned cur_buf(unsigned target) { return target == 0x8892 ? g_arraybuf : target == 0x8893 ? vao_get(g_vao_cur)->elem : 0; }
void glBufferData(unsigned target, intptr_t size, const void* data, unsigned usage) {
    RES(glBufferData);
    LOCK();
    Buf* b = buf_get(cur_buf(target));
    if (b && size >= 0 && size < (intptr_t)(1 << 28)) {
        b->data = (uint8_t*)realloc(b->data, (size_t)size + 1);
        b->size = (size_t)size;
        if (data) memcpy(b->data, data, (size_t)size); else memset(b->data, 0, (size_t)size);
        ++b->uploads;
    }
    UNLOCK();
    if (r_glBufferData) r_glBufferData(target, size, data, usage);
}
void glBufferSubData(unsigned target, intptr_t off, intptr_t size, const void* data) {
    RES(glBufferSubData);
    LOCK();
    Buf* b = buf_get(cur_buf(target));
    if (b && b->data && data && off >= 0 && size >= 0 && (size_t)(off + size) <= b->size) memcpy(b->data + off, data, (size_t)size);
    UNLOCK();
    if (r_glBufferSubData) r_glBufferSubData(target, off, size, data);
}
void glDeleteBuffers(int n, const unsigned* ids) {
    RES(glDeleteBuffers);
    LOCK();
    for (int i = 0; i < n && ids; ++i) { Buf* b = buf_get(ids[i]); if (b) { free(b->data); memset(b, 0, sizeof *b); } }
    UNLOCK();
    if (r_glDeleteBuffers) r_glDeleteBuffers(n, ids);
}
void glVertexAttribPointer(unsigned idx, int size, unsigned type, unsigned char norm, int stride, const void* ptr) {
    RES(glVertexAttribPointer);
    LOCK();
    if (idx < 16) {
        Attr* a = &vao_get(g_vao_cur)->a[idx];
        a->size = size; a->type = type; a->norm = norm; a->stride = stride; a->ptr = (uintptr_t)ptr; a->buf = g_arraybuf;
    }
    UNLOCK();
    if (r_glVertexAttribPointer) r_glVertexAttribPointer(idx, size, type, norm, stride, ptr);
}
void glEnableVertexAttribArray(unsigned i) { RES(glEnableVertexAttribArray); LOCK(); if (i < 16) vao_get(g_vao_cur)->a[i].en = 1; UNLOCK(); if (r_glEnableVertexAttribArray) r_glEnableVertexAttribArray(i); }
void glDisableVertexAttribArray(unsigned i) { RES(glDisableVertexAttribArray); LOCK(); if (i < 16) vao_get(g_vao_cur)->a[i].en = 0; UNLOCK(); if (r_glDisableVertexAttribArray) r_glDisableVertexAttribArray(i); }
void glVertexAttrib1f(unsigned i, float x) { RES(glVertexAttrib1f); LOCK(); if (i < 16) { g_cattr[i][0] = x; g_cattr[i][1] = 0; g_cattr[i][2] = 0; g_cattr[i][3] = 1; } UNLOCK(); if (r_glVertexAttrib1f) r_glVertexAttrib1f(i, x); }
void glVertexAttrib2f(unsigned i, float x, float y) { RES(glVertexAttrib2f); LOCK(); if (i < 16) { g_cattr[i][0] = x; g_cattr[i][1] = y; g_cattr[i][2] = 0; g_cattr[i][3] = 1; } UNLOCK(); if (r_glVertexAttrib2f) r_glVertexAttrib2f(i, x, y); }
void glVertexAttrib3f(unsigned i, float x, float y, float z) { RES(glVertexAttrib3f); LOCK(); if (i < 16) { g_cattr[i][0] = x; g_cattr[i][1] = y; g_cattr[i][2] = z; g_cattr[i][3] = 1; } UNLOCK(); if (r_glVertexAttrib3f) r_glVertexAttrib3f(i, x, y, z); }
void glVertexAttrib4f(unsigned i, float x, float y, float z, float w) { RES(glVertexAttrib4f); LOCK(); if (i < 16) { g_cattr[i][0] = x; g_cattr[i][1] = y; g_cattr[i][2] = z; g_cattr[i][3] = w; } UNLOCK(); if (r_glVertexAttrib4f) r_glVertexAttrib4f(i, x, y, z, w); }
void glVertexAttrib4fv(unsigned i, const float* v) { RES(glVertexAttrib4fv); LOCK(); if (i < 16 && v) memcpy(g_cattr[i], v, 16); UNLOCK(); if (r_glVertexAttrib4fv) r_glVertexAttrib4fv(i, v); }
void glBindVertexArray(unsigned v) { RES(glBindVertexArray); LOCK(); g_vao_cur = v; vao_get(v); UNLOCK(); if (r_glBindVertexArray) r_glBindVertexArray(v); }
void glDeleteVertexArrays(int n, const unsigned* ids) {
    RES(glDeleteVertexArrays);
    LOCK();
    for (int i = 0; i < n && ids; ++i) { if (ids[i] && ids[i] < g_nvao) memset(&g_vao[ids[i]], 0, sizeof(Vao)); if (g_vao_cur == ids[i]) g_vao_cur = 0; }
    UNLOCK();
    if (r_glDeleteVertexArrays) r_glDeleteVertexArrays(n, ids);
}

// ---------------------------------------------------------------- hooks: shaders / programs ---
unsigned glCreateShader(unsigned type) {
    RES(glCreateShader);
    unsigned id = r_glCreateShader ? r_glCreateShader(type) : 0;
    LOCK(); if (id < 4096) { g_sh[id].type = type; g_sh[id].hash = 0; } UNLOCK();
    return id;
}
void glShaderSource(unsigned sh, int n, const char* const* str, const int* len) {
    RES(glShaderSource);
    LOCK();
    init_once();
    if (sh < 4096) {
        SB acc = {0};
        for (int i = 0; i < n; ++i) {
            if (!str || !str[i]) continue;
            size_t l = (len && len[i] >= 0) ? (size_t)len[i] : strlen(str[i]);
            sb_need(&acc, l); memcpy(acc.p + acc.n, str[i], l); acc.n += l; acc.p[acc.n] = 0;
        }
        g_sh[sh].hash = acc.p ? fnv64(acc.p, acc.n) : 0;
        if (g_out[0] && acc.p) {
            char fn[700];
            snprintf(fn, sizeof fn, "%s/shaders/%016llx.glsl", g_out, (unsigned long long)g_sh[sh].hash);
            FILE* f = fopen(fn, "wb");
            if (f) { fwrite(acc.p, 1, acc.n, f); fclose(f); }
        }
        free(acc.p);
    }
    UNLOCK();
    if (r_glShaderSource) r_glShaderSource(sh, n, str, len);
}
void glAttachShader(unsigned p, unsigned sh) {
    RES(glAttachShader);
    LOCK();
    Prog* pr = prog_get(p);
    if (pr && pr->nsh < 8) pr->sh[pr->nsh++] = sh;
    UNLOCK();
    if (r_glAttachShader) r_glAttachShader(p, sh);
}
unsigned glCreateProgram(void) {
    RES(glCreateProgram);
    unsigned id = r_glCreateProgram ? r_glCreateProgram() : 0;
    LOCK(); Prog* p = prog_get(id); if (p) { p->nsh = 0; p->linked = 0; } UNLOCK();
    return id;
}
void glDeleteProgram(unsigned id) {
    RES(glDeleteProgram);
    LOCK(); Prog* p = prog_get(id); if (p) { free(p->uni); free(p->att); free(p->val); memset(p, 0, sizeof *p); } UNLOCK();
    if (r_glDeleteProgram) r_glDeleteProgram(id);
}
void glLinkProgram(unsigned id) {
    RES(glLinkProgram);
    if (r_glLinkProgram) r_glLinkProgram(id);
    LOCK();
    init_once();
    Prog* p = prog_get(id);
    if (p) {
        p->vs_hash = p->fs_hash = 0;
        for (int i = 0; i < p->nsh; ++i) {
            unsigned s = p->sh[i];
            if (s >= 4096) continue;
            if (g_sh[s].type == 0x8B31) p->vs_hash = g_sh[s].hash; else if (g_sh[s].type == 0x8B30) p->fs_hash = g_sh[s].hash;
        }
        prog_reflect(id);
    }
    UNLOCK();
}
void glUseProgram(unsigned id) { RES(glUseProgram); LOCK(); g_prog_cur = id; UNLOCK(); if (r_glUseProgram) r_glUseProgram(id); }

void glUniform1f(int l, float a) { RES(glUniform1f); float v[1] = {a}; LOCK(); uval_set_f(l, 1, 1, v, 'f'); UNLOCK(); if (r_glUniform1f) r_glUniform1f(l, a); }
void glUniform2f(int l, float a, float b) { RES(glUniform2f); float v[2] = {a, b}; LOCK(); uval_set_f(l, 1, 2, v, 'f'); UNLOCK(); if (r_glUniform2f) r_glUniform2f(l, a, b); }
void glUniform3f(int l, float a, float b, float c) { RES(glUniform3f); float v[3] = {a, b, c}; LOCK(); uval_set_f(l, 1, 3, v, 'f'); UNLOCK(); if (r_glUniform3f) r_glUniform3f(l, a, b, c); }
void glUniform4f(int l, float a, float b, float c, float d) { RES(glUniform4f); float v[4] = {a, b, c, d}; LOCK(); uval_set_f(l, 1, 4, v, 'f'); UNLOCK(); if (r_glUniform4f) r_glUniform4f(l, a, b, c, d); }
void glUniform1i(int l, int a) { RES(glUniform1i); int v[1] = {a}; LOCK(); uval_set_i(l, 1, 1, v); UNLOCK(); if (r_glUniform1i) r_glUniform1i(l, a); }
void glUniform2i(int l, int a, int b) { RES(glUniform2i); int v[2] = {a, b}; LOCK(); uval_set_i(l, 1, 2, v); UNLOCK(); if (r_glUniform2i) r_glUniform2i(l, a, b); }
void glUniform3i(int l, int a, int b, int c) { RES(glUniform3i); int v[3] = {a, b, c}; LOCK(); uval_set_i(l, 1, 3, v); UNLOCK(); if (r_glUniform3i) r_glUniform3i(l, a, b, c); }
void glUniform4i(int l, int a, int b, int c, int d) { RES(glUniform4i); int v[4] = {a, b, c, d}; LOCK(); uval_set_i(l, 1, 4, v); UNLOCK(); if (r_glUniform4i) r_glUniform4i(l, a, b, c, d); }
void glUniform1fv(int l, int n, const float* v) { RES(glUniform1fv); LOCK(); uval_set_f(l, n, 1, v, 'f'); UNLOCK(); if (r_glUniform1fv) r_glUniform1fv(l, n, v); }
void glUniform2fv(int l, int n, const float* v) { RES(glUniform2fv); LOCK(); uval_set_f(l, n, 2, v, 'f'); UNLOCK(); if (r_glUniform2fv) r_glUniform2fv(l, n, v); }
void glUniform3fv(int l, int n, const float* v) { RES(glUniform3fv); LOCK(); uval_set_f(l, n, 3, v, 'f'); UNLOCK(); if (r_glUniform3fv) r_glUniform3fv(l, n, v); }
void glUniform4fv(int l, int n, const float* v) { RES(glUniform4fv); LOCK(); uval_set_f(l, n, 4, v, 'f'); UNLOCK(); if (r_glUniform4fv) r_glUniform4fv(l, n, v); }
void glUniform1iv(int l, int n, const int* v) { RES(glUniform1iv); LOCK(); uval_set_i(l, n, 1, v); UNLOCK(); if (r_glUniform1iv) r_glUniform1iv(l, n, v); }
void glUniform2iv(int l, int n, const int* v) { RES(glUniform2iv); LOCK(); uval_set_i(l, n, 2, v); UNLOCK(); if (r_glUniform2iv) r_glUniform2iv(l, n, v); }
void glUniform3iv(int l, int n, const int* v) { RES(glUniform3iv); LOCK(); uval_set_i(l, n, 3, v); UNLOCK(); if (r_glUniform3iv) r_glUniform3iv(l, n, v); }
void glUniform4iv(int l, int n, const int* v) { RES(glUniform4iv); LOCK(); uval_set_i(l, n, 4, v); UNLOCK(); if (r_glUniform4iv) r_glUniform4iv(l, n, v); }
void glUniformMatrix2fv(int l, int n, unsigned char t, const float* v) { RES(glUniformMatrix2fv); LOCK(); uval_set_f(l, n, 4, v, t ? 'M' : 'f'); UNLOCK(); if (r_glUniformMatrix2fv) r_glUniformMatrix2fv(l, n, t, v); }
void glUniformMatrix3fv(int l, int n, unsigned char t, const float* v) { RES(glUniformMatrix3fv); LOCK(); uval_set_f(l, n, 9, v, t ? 'M' : 'f'); UNLOCK(); if (r_glUniformMatrix3fv) r_glUniformMatrix3fv(l, n, t, v); }
void glUniformMatrix4fv(int l, int n, unsigned char t, const float* v) { RES(glUniformMatrix4fv); LOCK(); uval_set_f(l, n, 16, v, t ? 'M' : 'f'); UNLOCK(); if (r_glUniformMatrix4fv) r_glUniformMatrix4fv(l, n, t, v); }

// ---------------------------------------------------------------- hooks: framebuffer ---
void glBindFramebuffer(unsigned target, unsigned fbo) {
    RES(glBindFramebuffer);
    LOCK(); if (target == 0x8D40 || target == 0x8CA9) g_fbo_draw = fbo; UNLOCK();
    if (r_glBindFramebuffer) r_glBindFramebuffer(target, fbo);
}
void glFramebufferTexture2D(unsigned target, unsigned att, unsigned textarget, unsigned tex, int level) {
    RES(glFramebufferTexture2D);
    LOCK();
    if (att == 0x8CE0 && g_fbo_draw < 1024) g_fbo_color[g_fbo_draw] = tex;
    if (tex) { Tex* t = tex_get(tex); if (t) ++t->fbo_attached; }
    UNLOCK();
    if (r_glFramebufferTexture2D) r_glFramebufferTexture2D(target, att, textarget, tex, level);
}
void glDeleteFramebuffers(int n, const unsigned* ids) {
    RES(glDeleteFramebuffers);
    LOCK(); for (int i = 0; i < n && ids; ++i) if (ids[i] < 1024) g_fbo_color[ids[i]] = 0; UNLOCK();
    if (r_glDeleteFramebuffers) r_glDeleteFramebuffers(n, ids);
}

// ---------------------------------------------------------------- hooks: draws ---
void glDrawArrays(unsigned mode, int first, int count) {
    RES(glDrawArrays);
    LOCK(); on_draw("DrawArrays", mode, first, count, 0, NULL); UNLOCK();
    if (g_skip) return;
    if (r_glDrawArrays) r_glDrawArrays(mode, first, count);
}
void glDrawElements(unsigned mode, int count, unsigned type, const void* idx) {
    RES(glDrawElements);
    LOCK(); on_draw("DrawElements", mode, 0, count, type, idx); UNLOCK();
    if (g_skip) return;
    if (r_glDrawElements) r_glDrawElements(mode, count, type, idx);
}

// GLDT_SHOT: the back buffer of the frame being recorded, read before the swap (rows flipped: GL's origin is the bottom-left).
static void dump_shot(void) {
    if (!g_shot_on || g_rec != 1 || !g_out[0] || g_skip) return;   // a skipped (draws swallowed) frame has no picture to read back
    RES(glReadPixels);
    if (!r_glReadPixels) return;
    const int w = g_shot_w, h = g_shot_h;
    unsigned char* px = (unsigned char*)malloc((size_t)w * h * 4);
    unsigned char* rgb = (unsigned char*)malloc((size_t)w * h * 3);
    if (px && rgb) {
        r_glReadPixels(0, 0, w, h, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, px);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const unsigned char* sp = px + ((size_t)(h - 1 - y) * w + x) * 4;
                unsigned char* dp = rgb + ((size_t)y * w + x) * 3;
                dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2];
            }
        char fn[640];
        snprintf(fn, sizeof fn, "%s/shot_%lu.ppm", g_out, g_frame);
        FILE* f = fopen(fn, "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(rgb, 1, (size_t)w * h * 3, f); fclose(f); }
    }
    free(px); free(rgb);
}

// ---------------------------------------------------------------- hooks: swaps and proc lookup ---
unsigned eglSwapBuffers(void* d, void* s) {
    RES(eglSwapBuffers);
    if (!t_in_swap) { LOCK(); dump_shot(); UNLOCK(); }
    unsigned r = r_eglSwapBuffers ? r_eglSwapBuffers(d, s) : 0;
    if (!t_in_swap) { LOCK(); frame_end(); UNLOCK(); }
    return r;
}
void glXSwapBuffers(void* d, unsigned long w) {
    RES(glXSwapBuffers);
    if (!t_in_swap) { LOCK(); dump_shot(); UNLOCK(); }
    if (r_glXSwapBuffers) r_glXSwapBuffers(d, w);
    if (!t_in_swap) { LOCK(); frame_end(); UNLOCK(); }
}
void SDL_GL_SwapWindow(void* w) {
    RES(SDL_GL_SwapWindow);
    if (!t_in_swap) { LOCK(); dump_shot(); UNLOCK(); }
    ++t_in_swap;
    if (r_SDL_GL_SwapWindow) r_SDL_GL_SwapWindow(w);
    --t_in_swap;
    if (!t_in_swap) { LOCK(); frame_end(); UNLOCK(); }
}

static const char* const k_hooked[] = {
    "glEnable", "glDisable", "glBlendFunc", "glBlendFuncSeparate", "glBlendEquation", "glBlendEquationSeparate", "glBlendColor",
    "glDepthFunc", "glDepthMask", "glDepthRange", "glDepthRangef", "glCullFace", "glFrontFace", "glColorMask", "glStencilFunc",
    "glStencilOp", "glStencilMask", "glScissor", "glViewport", "glPolygonOffset", "glClearColor", "glClearDepth", "glClearDepthf",
    "glClear", "glDrawArrays", "glDrawElements", "glActiveTexture", "glBindTexture", "glDeleteTextures", "glGenTextures",
    "glTexImage2D", "glCompressedTexImage2D", "glTexSubImage2D", "glCompressedTexSubImage2D", "glCopyTexImage2D",
    "glCopyTexSubImage2D", "glTexParameteri", "glTexParameterf", "glGenerateMipmap", "glBindBuffer", "glBufferData",
    "glBufferSubData", "glDeleteBuffers", "glVertexAttribPointer", "glEnableVertexAttribArray", "glDisableVertexAttribArray",
    "glVertexAttrib1f", "glVertexAttrib2f", "glVertexAttrib3f", "glVertexAttrib4f", "glVertexAttrib4fv", "glBindVertexArray",
    "glDeleteVertexArrays", "glCreateShader", "glShaderSource", "glAttachShader", "glCreateProgram", "glDeleteProgram",
    "glLinkProgram", "glUseProgram", "glUniform1f", "glUniform2f", "glUniform3f", "glUniform4f", "glUniform1i", "glUniform2i",
    "glUniform3i", "glUniform4i", "glUniform1fv", "glUniform2fv", "glUniform3fv", "glUniform4fv", "glUniform1iv", "glUniform2iv",
    "glUniform3iv", "glUniform4iv", "glUniformMatrix2fv", "glUniformMatrix3fv", "glUniformMatrix4fv", "glBindFramebuffer",
    "glFramebufferTexture2D", "glDeleteFramebuffers", "eglSwapBuffers", "glXSwapBuffers", "SDL_GL_SwapWindow", NULL};

static void* ours_or(const char* name, void* real) {
    if (!name) return real;
    for (int i = 0; k_hooked[i]; ++i)
        if (!strcmp(name, k_hooked[i])) {
            void* me = dlsym(RTLD_DEFAULT, name);  // the first definition in the global scope: this library
            if (me) return me;
        }
    return real;
}
void* SDL_GL_GetProcAddress(const char* name) {
    RES(SDL_GL_GetProcAddress);
    void* real = r_SDL_GL_GetProcAddress ? r_SDL_GL_GetProcAddress(name) : NULL;
    return ours_or(name, real);
}
void* eglGetProcAddress(const char* name) {
    RES(eglGetProcAddress);
    void* real = r_eglGetProcAddress ? r_eglGetProcAddress(name) : NULL;
    return ours_or(name, real);
}
void* glXGetProcAddress(const unsigned char* name) {
    RES(glXGetProcAddress);
    void* real = r_glXGetProcAddress ? r_glXGetProcAddress(name) : NULL;
    return ours_or((const char*)name, real);
}
void* glXGetProcAddressARB(const unsigned char* name) {
    RES(glXGetProcAddressARB);
    void* real = r_glXGetProcAddressARB ? r_glXGetProcAddressARB(name) : NULL;
    return ours_or((const char*)name, real);
}
