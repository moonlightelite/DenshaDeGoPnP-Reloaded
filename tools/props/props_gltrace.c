// props_gltrace.c - LD_PRELOAD GLES2/EGL draw recorder for the ORIGINAL Densha de GO!
// (area 'props', 2026-10-17).  Unlike tools/glxtrace.c it records ONLY a few chosen frames
// (armed by a trigger file, so the long menu navigation costs nothing) and for every draw it
// writes the full draw state AND dumps the vertex/index bytes (client-side arrays, hash-named,
// de-duplicated) so each drawn mesh can be matched against the model archives offline.
//
// Env:
//   PGL_OUT=<dir>       output dir (must exist)
//   PGL_TRIGGER=<path>  start recording at the first eglSwapBuffers after this file exists
//   PGL_FRAMES=<n>      frames to record (default 2)
// Output (in PGL_OUT): draws.txt, tex.txt, v/<fnv64>.bin, i/<fnv64>.bin, done
//
// Build (armhf, on the RPi5): gcc -O1 -shared -fPIC -o props_gltrace.so props_gltrace.c -ldl
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAXPROG 64
#define MAXLOC 40
#define MAXTEX 8192

static int g_recording = 0, g_done = 0, g_frame = -1, g_frames_wanted = 2, g_seq = 0;
static long g_swaps = 0;
static FILE* g_draws = NULL;
static char g_out[512] = "", g_trigger[512] = "";

// ---- state tracking -------------------------------------------------------------------------
static unsigned g_prog = 0, g_unit = 0, g_arrbuf = 0, g_elembuf = 0;
static unsigned g_tex[8];                    // bound GL_TEXTURE_2D per unit
typedef struct { int w, h; unsigned fmt, type; char tok[40]; int compressed; int wrapS, wrapT, minf, magf; } TexInfo;
static TexInfo g_texinfo[MAXTEX];
typedef struct { float v[16]; int n; char type; int set; } Uni;
static Uni g_uni[MAXPROG][MAXLOC];
static char g_uname[MAXPROG][MAXLOC][24];
typedef struct { int enabled; int size; unsigned type; int norm; int stride; const void* ptr; unsigned buf; float cv[4]; } Attr;
static Attr g_attr[8];
static int g_blend = -1, g_depth = -1, g_cull = -1;
static unsigned g_bsrc = 0, g_bdst = 0, g_cullface = 0, g_dmask = 1, g_depthfunc = 0;

#define REAL(name, ret, args) static ret (*f) args = 0; if (!f) f = (ret (*) args)dlsym(RTLD_NEXT, name)

static uint64_t fnv64(const uint8_t* p, size_t n) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}
static uint64_t sampled(const uint8_t* p, size_t n) {   // same recipe as glxtrace.c
    uint64_t h = 1469598103934665603ULL; size_t i, step;
    for (i = 0; i < n && i < 64; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    for (i = n > 64 ? n - 64 : 64; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    step = n / 4096; if (step == 0) step = 1;
    for (i = 0; i < n; i += step) { h ^= p[i]; h *= 1099511628211ULL; }
    for (i = 0; i < 4; ++i) { h ^= (uint8_t)(n >> (8 * i)); h *= 1099511628211ULL; }
    return h;
}

// ---- dump dedupe ------------------------------------------------------------------------------
static uint64_t g_seen[1 << 16];
static int seen_add(uint64_t h) {   // 1 = new
    unsigned i = (unsigned)(h ^ (h >> 32)) & 0xffff;
    for (int k = 0; k < 65536; ++k, i = (i + 1) & 0xffff) {
        if (g_seen[i] == h) return 0;
        if (g_seen[i] == 0) { g_seen[i] = h ? h : 1; return 1; }
    }
    return 0;
}
static void dump_blob(const char* sub, uint64_t h, const void* p, size_t n) {
    if (!seen_add(h ^ (sub[0] == 'v' ? 0x5555555555555555ULL : 0))) return;
    char path[700];
    snprintf(path, sizeof path, "%s/%s/%016llx.bin", g_out, sub, (unsigned long long)h);
    FILE* f = fopen(path, "wb");
    if (f) { fwrite(p, 1, n, f); fclose(f); }
}

// ---- wrappers: state --------------------------------------------------------------------------
void glUseProgram(unsigned p) { REAL("glUseProgram", void, (unsigned)); f(p); g_prog = p; }
void glActiveTexture(unsigned u) { REAL("glActiveTexture", void, (unsigned)); f(u); g_unit = u - 0x84c0; if (g_unit > 7) g_unit = 7; }
void glBindTexture(unsigned t, unsigned n) { REAL("glBindTexture", void, (unsigned, unsigned)); f(t, n); if (t == 0x0de1) g_tex[g_unit] = n; }
void glTexParameteri(unsigned t, unsigned pn, int v) {
    REAL("glTexParameteri", void, (unsigned, unsigned, int));
    f(t, pn, v);
    if (t == 0x0de1 && g_tex[g_unit] < MAXTEX) {
        TexInfo* ti = &g_texinfo[g_tex[g_unit]];
        if (pn == 0x2802) ti->wrapS = v; else if (pn == 0x2803) ti->wrapT = v; else if (pn == 0x2801) ti->minf = v; else if (pn == 0x2800) ti->magf = v;
    }
}
void glBindBuffer(unsigned t, unsigned n) { REAL("glBindBuffer", void, (unsigned, unsigned)); f(t, n); if (t == 0x8892) g_arrbuf = n; else if (t == 0x8893) g_elembuf = n; }
void glEnable(unsigned c) { REAL("glEnable", void, (unsigned)); f(c); if (c == 0xbe2) g_blend = 1; else if (c == 0xb71) g_depth = 1; else if (c == 0xb44) g_cull = 1; }
void glDisable(unsigned c) { REAL("glDisable", void, (unsigned)); f(c); if (c == 0xbe2) g_blend = 0; else if (c == 0xb71) g_depth = 0; else if (c == 0xb44) g_cull = 0; }
void glBlendFunc(unsigned s, unsigned d) { REAL("glBlendFunc", void, (unsigned, unsigned)); f(s, d); g_bsrc = s; g_bdst = d; }
void glBlendFuncSeparate(unsigned s, unsigned d, unsigned sa, unsigned da) { REAL("glBlendFuncSeparate", void, (unsigned, unsigned, unsigned, unsigned)); f(s, d, sa, da); g_bsrc = s; g_bdst = d; }
void glDepthMask(unsigned char m) { REAL("glDepthMask", void, (unsigned char)); f(m); g_dmask = m; }
void glDepthFunc(unsigned m) { REAL("glDepthFunc", void, (unsigned)); f(m); g_depthfunc = m; }
void glCullFace(unsigned m) { REAL("glCullFace", void, (unsigned)); f(m); g_cullface = m; }

int glGetUniformLocation(unsigned prog, const char* name) {
    REAL("glGetUniformLocation", int, (unsigned, const char*));
    int loc = f(prog, name);
    if (prog < MAXPROG && loc >= 0 && loc < MAXLOC) { strncpy(g_uname[prog][loc], name, 23); g_uname[prog][loc][23] = 0; }
    return loc;
}
static void setu(int loc, char type, int n, const float* v, int nv) {
    if (g_prog >= MAXPROG || loc < 0 || loc >= MAXLOC) return;
    Uni* u = &g_uni[g_prog][loc];
    u->type = type; u->n = nv > 16 ? 16 : nv; u->set = 1;
    for (int i = 0; i < u->n; ++i) u->v[i] = v[i];
    (void)n;
}
void glUniform1f(int l, float a) { REAL("glUniform1f", void, (int, float)); f(l, a); float v[1] = {a}; setu(l, 'f', 1, v, 1); }
void glUniform2f(int l, float a, float b) { REAL("glUniform2f", void, (int, float, float)); f(l, a, b); float v[2] = {a, b}; setu(l, 'f', 1, v, 2); }
void glUniform3f(int l, float a, float b, float c) { REAL("glUniform3f", void, (int, float, float, float)); f(l, a, b, c); float v[3] = {a, b, c}; setu(l, 'f', 1, v, 3); }
void glUniform4f(int l, float a, float b, float c, float d) { REAL("glUniform4f", void, (int, float, float, float, float)); f(l, a, b, c, d); float v[4] = {a, b, c, d}; setu(l, 'f', 1, v, 4); }
void glUniform1fv(int l, int n, const float* v) { REAL("glUniform1fv", void, (int, int, const float*)); f(l, n, v); setu(l, 'f', n, v, n > 0 ? 1 : 0); }
void glUniform2fv(int l, int n, const float* v) { REAL("glUniform2fv", void, (int, int, const float*)); f(l, n, v); setu(l, 'f', n, v, 2); }
void glUniform3fv(int l, int n, const float* v) { REAL("glUniform3fv", void, (int, int, const float*)); f(l, n, v); setu(l, 'f', n, v, 3); }
void glUniform4fv(int l, int n, const float* v) { REAL("glUniform4fv", void, (int, int, const float*)); f(l, n, v); setu(l, 'f', n, v, 4); }
void glUniform1i(int l, int a) { REAL("glUniform1i", void, (int, int)); f(l, a); float v[1] = {(float)a}; setu(l, 'i', 1, v, 1); }
void glUniformMatrix2fv(int l, int n, unsigned char t, const float* v) { REAL("glUniformMatrix2fv", void, (int, int, unsigned char, const float*)); f(l, n, t, v); setu(l, 'm', n, v, 4); }
void glUniformMatrix3fv(int l, int n, unsigned char t, const float* v) { REAL("glUniformMatrix3fv", void, (int, int, unsigned char, const float*)); f(l, n, t, v); setu(l, 'm', n, v, 9); }
void glUniformMatrix4fv(int l, int n, unsigned char t, const float* v) { REAL("glUniformMatrix4fv", void, (int, int, unsigned char, const float*)); f(l, n, t, v); setu(l, 'M', n, v, 16); }

void glVertexAttribPointer(unsigned i, int size, unsigned type, unsigned char norm, int stride, const void* p) {
    REAL("glVertexAttribPointer", void, (unsigned, int, unsigned, unsigned char, int, const void*));
    f(i, size, type, norm, stride, p);
    if (i < 8) { Attr* a = &g_attr[i]; a->size = size; a->type = type; a->norm = norm; a->stride = stride; a->ptr = p; a->buf = g_arrbuf; }
}
void glEnableVertexAttribArray(unsigned i) { REAL("glEnableVertexAttribArray", void, (unsigned)); f(i); if (i < 8) g_attr[i].enabled = 1; }
void glDisableVertexAttribArray(unsigned i) { REAL("glDisableVertexAttribArray", void, (unsigned)); f(i); if (i < 8) g_attr[i].enabled = 0; }
void glVertexAttrib4f(unsigned i, float a, float b, float c, float d) { REAL("glVertexAttrib4f", void, (unsigned, float, float, float, float)); f(i, a, b, c, d); if (i < 8) { g_attr[i].cv[0] = a; g_attr[i].cv[1] = b; g_attr[i].cv[2] = c; g_attr[i].cv[3] = d; } }

// textures: remember size + sampled token for every upload (uploads happen long before the trigger)
static size_t texel_bytes(unsigned fmt, unsigned type) {
    if (type == 0x1403 || type == 0x8033 || type == 0x8034 || type == 0x8363) return 2;
    int cp = (fmt == 0x1908) ? 4 : (fmt == 0x1907) ? 3 : (fmt == 0x190a) ? 2 : 1;
    int tp = (type == 0x1406) ? 4 : (type == 0x1405) ? 4 : 1;
    return (size_t)cp * (size_t)tp;
}
void glTexImage2D(unsigned t, int lv, int ifmt, int w, int h, int b, unsigned fmt, unsigned type, const void* px) {
    REAL("glTexImage2D", void, (unsigned, int, int, int, int, int, unsigned, unsigned, const void*));
    if (t == 0x0de1 && lv == 0 && g_tex[g_unit] < MAXTEX) {
        TexInfo* ti = &g_texinfo[g_tex[g_unit]];
        ti->w = w; ti->h = h; ti->fmt = fmt; ti->type = type; ti->compressed = 0;
        size_t n = px ? (size_t)w * (size_t)h * texel_bytes(fmt, type) : 0;
        snprintf(ti->tok, sizeof ti->tok, "0x%zx@s%016llx", n, px ? (unsigned long long)sampled((const uint8_t*)px, n) : 0ULL);
    }
    f(t, lv, ifmt, w, h, b, fmt, type, px);
}
void glCompressedTexImage2D(unsigned t, int lv, unsigned ifmt, int w, int h, int b, int sz, const void* px) {
    REAL("glCompressedTexImage2D", void, (unsigned, int, unsigned, int, int, int, int, const void*));
    if (t == 0x0de1 && lv == 0 && g_tex[g_unit] < MAXTEX) {
        TexInfo* ti = &g_texinfo[g_tex[g_unit]];
        ti->w = w; ti->h = h; ti->fmt = ifmt; ti->type = 0; ti->compressed = 1;
        snprintf(ti->tok, sizeof ti->tok, "0x%x@s%016llx", sz, px ? (unsigned long long)sampled((const uint8_t*)px, (size_t)sz) : 0ULL);
    }
    f(t, lv, ifmt, w, h, b, sz, px);
}

// ---- draw recording ---------------------------------------------------------------------------
static void print_uniforms(void) {
    if (g_prog >= MAXPROG) return;
    for (int l = 0; l < MAXLOC; ++l) {
        Uni* u = &g_uni[g_prog][l];
        if (!u->set) continue;
        fprintf(g_draws, " u%d(%s,%c)=", l, g_uname[g_prog][l][0] ? g_uname[g_prog][l] : "?", u->type);
        for (int i = 0; i < u->n; ++i) fprintf(g_draws, "%s%a", i ? "," : "", (double)u->v[i]);
    }
}
static void print_attrs(const char* extra) {
    for (int i = 0; i < 4; ++i) {
        Attr* a = &g_attr[i];
        fprintf(g_draws, " a%d=%s,sz%d,t%x,n%d,s%d,p%p,b%u", i, a->enabled ? "on" : "off", a->size, a->type, a->norm, a->stride, a->ptr, a->buf);
        if (!a->enabled) fprintf(g_draws, ",c%a/%a/%a/%a", (double)a->cv[0], (double)a->cv[1], (double)a->cv[2], (double)a->cv[3]);
    }
    fputs(extra, g_draws);
}
static void print_state(void) {
    fprintf(g_draws, " P%u tex=", g_prog);
    for (int u = 0; u < 4; ++u) {
        unsigned n = g_tex[u];
        if (n && n < MAXTEX && g_texinfo[n].w) fprintf(g_draws, "%s%u[%dx%d %s w%x/%x f%x/%x]", u ? "," : "", n, g_texinfo[n].w, g_texinfo[n].h, g_texinfo[n].tok, g_texinfo[n].wrapS, g_texinfo[n].wrapT, g_texinfo[n].minf, g_texinfo[n].magf);
        else fprintf(g_draws, "%s%u[?]", u ? "," : "", n);
    }
    fprintf(g_draws, " bl%d dp%d cu%d bf%x/%x dm%u cf%x df%x", g_blend, g_depth, g_cull, g_bsrc, g_bdst, g_dmask, g_cullface, g_depthfunc);
}
static void dump_vertices(unsigned maxIdx, int firstOrZero, char* out, size_t cap) {
    // vertex block = [base, base + (maxIdx+1)*stride) over the enabled client-pointer attribs
    const uint8_t* base = NULL; int stride = 0; int any = 0;
    for (int i = 0; i < 4; ++i) {
        Attr* a = &g_attr[i];
        if (!a->enabled || a->buf || !a->ptr) continue;
        if (!any || (const uint8_t*)a->ptr < base) base = (const uint8_t*)a->ptr;
        int es = a->size * (a->type == 0x1406 ? 4 : (a->type == 0x1402 || a->type == 0x1403) ? 2 : 1);
        int st = a->stride ? a->stride : es;
        if (st > stride) stride = st;
        any = 1;
    }
    if (!any || stride <= 0) { snprintf(out, cap, " vtx=none"); return; }
    // exact touched extent: max over attribs of (ptr - base) + lastVertex * stride + element size
    size_t n = 0;
    for (int i = 0; i < 4; ++i) {
        Attr* a = &g_attr[i];
        if (!a->enabled || a->buf || !a->ptr) continue;
        int es = a->size * (a->type == 0x1406 ? 4 : (a->type == 0x1402 || a->type == 0x1403) ? 2 : 1);
        int st = a->stride ? a->stride : es;
        size_t end = (size_t)((const uint8_t*)a->ptr - base) + ((size_t)maxIdx + (size_t)firstOrZero) * (size_t)st + (size_t)es;
        if (end > n) n = end;
    }
    if (n > (8u << 20)) { snprintf(out, cap, " vtx=toobig:%zu", n); return; }
    uint64_t h = fnv64(base, n);
    dump_blob("v", h, base, n);
    snprintf(out, cap, " vtx=%016llx:%zu:s%d", (unsigned long long)h, n, stride);
}
void glDrawElements(unsigned mode, int count, unsigned type, const void* idx) {
    REAL("glDrawElements", void, (unsigned, int, unsigned, const void*));
    if (g_recording && g_draws && count > 0) {
        char vtx[160] = " vtx=?", idxs[100] = "";
        if (!g_elembuf) {
            size_t isz = (type == 0x1405) ? 4 : (type == 0x1401) ? 1 : 2;
            size_t n = (size_t)count * isz;
            uint64_t h = fnv64((const uint8_t*)idx, n);
            dump_blob("i", h, idx, n);
            unsigned mx = 0, mn = 0xffffffffu;
            for (int k = 0; k < count; ++k) {
                unsigned v = isz == 4 ? ((const uint32_t*)idx)[k] : isz == 1 ? ((const uint8_t*)idx)[k] : ((const uint16_t*)idx)[k];
                if (v > mx) mx = v; if (v < mn) mn = v;
            }
            snprintf(idxs, sizeof idxs, " idx=%016llx:%zu min%u max%u", (unsigned long long)h, n, mn, mx);
            dump_vertices(mx, 0, vtx, sizeof vtx);
        } else snprintf(idxs, sizeof idxs, " idx=buffer%u+%p", g_elembuf, idx);
        fprintf(g_draws, "F%d S%d E m%x c%d t%x%s", g_frame, g_seq++, mode, count, type, idxs);
        print_state(); print_attrs(vtx); print_uniforms(); fputc('\n', g_draws);
    }
    f(mode, count, type, idx);
}
void glDrawArrays(unsigned mode, int first, int count) {
    REAL("glDrawArrays", void, (unsigned, int, int));
    if (g_recording && g_draws && count > 0) {
        char vtx[160] = " vtx=?";
        dump_vertices((unsigned)(count - 1), first, vtx, sizeof vtx);
        fprintf(g_draws, "F%d S%d A m%x f%d c%d", g_frame, g_seq++, mode, first, count);
        print_state(); print_attrs(vtx); print_uniforms(); fputc('\n', g_draws);
    }
    f(mode, first, count);
}

static void write_textures(void) {
    char path[700]; snprintf(path, sizeof path, "%s/tex.txt", g_out);
    FILE* f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < MAXTEX; ++i) if (g_texinfo[i].w) fprintf(f, "%d %d %d fmt=%x type=%x cmp=%d %s\n", i, g_texinfo[i].w, g_texinfo[i].h, g_texinfo[i].fmt, g_texinfo[i].type, g_texinfo[i].compressed, g_texinfo[i].tok);
    fclose(f);
}
unsigned eglSwapBuffers(void* d, void* s) {
    REAL("eglSwapBuffers", unsigned, (void*, void*));
    unsigned r = f(d, s);
    ++g_swaps;
    if (g_done) return r;
    if (g_recording) {
        if (g_frame + 1 >= g_frames_wanted) {
            g_recording = 0; g_done = 1;
            if (g_draws) { fclose(g_draws); g_draws = NULL; }
            write_textures();
            char path[700]; snprintf(path, sizeof path, "%s/done", g_out);
            FILE* fd = fopen(path, "w"); if (fd) { fprintf(fd, "swaps=%ld\n", g_swaps); fclose(fd); }
        } else { ++g_frame; g_seq = 0; if (g_draws) fprintf(g_draws, "# swap -> frame %d\n", g_frame); }
        return r;
    }
    if (g_trigger[0] && access(g_trigger, F_OK) == 0) {
        char path[700]; snprintf(path, sizeof path, "%s/draws.txt", g_out);
        g_draws = fopen(path, "w");
        if (g_draws) { g_recording = 1; g_frame = 0; g_seq = 0; fprintf(g_draws, "# props_gltrace swap=%ld\n", g_swaps); }
        else g_done = 1;
    }
    return r;
}

__attribute__((constructor))
static void pgl_init(void) {
    const char* o = getenv("PGL_OUT"); const char* t = getenv("PGL_TRIGGER"); const char* n = getenv("PGL_FRAMES");
    if (o) strncpy(g_out, o, sizeof g_out - 1);
    if (t) strncpy(g_trigger, t, sizeof g_trigger - 1);
    if (n) g_frames_wanted = atoi(n);
    if (g_frames_wanted < 1) g_frames_wanted = 1;
    char p[700];
    snprintf(p, sizeof p, "%s/v", g_out); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/i", g_out); mkdir(p, 0755);
    fprintf(stderr, "[props_gltrace] out=%s trigger=%s frames=%d\n", g_out, g_trigger, g_frames_wanted);
}
