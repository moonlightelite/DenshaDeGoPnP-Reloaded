// glxtrace.c — LD_PRELOAD GL command-stream tracer (byte-exact verification harness).
//
// Part 1 of the GFX verification triple bar (docs/GFX_EXECUTION_PLAN.md §1A):
// "GL call-trace equality". Intercepts the GL entry points the game issues and
// records each call (name + every argument) to a canonical, diffable text trace
// so the original's GPU command stream and the implementation's can be compared
// line-for-line on identical pinned input.
//
// Canonical trace format (also emitted by the C++ TraceBackend, so the two are
// directly diffable by tools/trace_diff.py):
//
//   # dgf-gltrace v1
//   1 glViewport 0x00000000 0x00000000 0x00000258 0x000001e0
//   2 glClear 0x4000
//   3 glUseProgram 0x00000001
//   4 glBufferData 0x8892 0x00001000@<sha256hex> 0x88e0
//   5 glDrawArrays 0x0004 0x0000000a 0x00000011
//
//   * one line per GL call; the line number is the call sequence.
//   * int args as 0x%08x; float args as 0x%08x IEEE-754 bits (arg type is fixed
//     by the GL signature — no type tag needed for the diff).
//   * data-ptr args as 0x<size>@<sha256> (a hash mismatch == data divergence).
//
// Enable:  LD_PRELOAD=glxtrace.so GLXTRACE_OUT=/path/trace.txt <game>
//          GLXTRACE_VERBOSE=1  -> one stderr line on load (else silent).
//
// Supersedes tools/gltrace_shim.c (the 3-call debug probe). This file has no
// deps beyond libc/libdl/libpthread; the SHA-256 is embedded below (verified
// against the FIPS "abc" vector in tests/gfx_gltrace_test.cpp).

#define _GNU_SOURCE
#include <dlfcn.h>
#include <unistd.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ── SHA-256 (FIPS 180-4) — shared with the C++ harness (single implementation) ──
#include "../src/graphics/gfx_sha256.h"

// ── emit infrastructure (thread-safe, lazy) ───────────────────────────────
static FILE*        g_out  = NULL;
static int          g_init = 0;
static unsigned long long g_seq = 0;
static volatile int g_active = 0;           // 1 while the gate window is open
static int g_frames_left = 0, g_gate_done = 0;
static FILE* g_dumpf = NULL;                // GLXTRACE_DUMP/draws.bin
static FILE* g_texlog = NULL;               // GLXTRACE_TEXLOG
static unsigned g_cur_tex[16]; static unsigned g_act_unit = 0;   // 0 = GL_TEXTURE0
static unsigned g_arraybuf = 0;
static struct { int en; int size; unsigned type; int norm; int stride; const void* ptr; } g_attr[16];
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;

static void emit_core(const char* name, const char* args);
static void tex_log(const char* name, const char* args);
// while the gate is closed only the program/uniform-name bookkeeping goes to the side log
static void emit(const char* name, const char* args) {
    if (g_active) { emit_core(name, args); return; }
    if (!strcmp(name, "glGetUniformLocation") || !strcmp(name, "glBindAttribLocation") ||
        !strcmp(name, "glCreateProgram") || !strcmp(name, "glLinkProgram") ||
        !strcmp(name, "glCreateShader") || !strcmp(name, "glAttachShader"))
        tex_log(name, args);
}
static void emit_core(const char* name, const char* args) {
    pthread_mutex_lock(&g_mtx);
    if (!g_init) {
        g_init = 1;
        const char* p = getenv("GLXTRACE_OUT");
        if (p && *p) {
            g_out = fopen(p, "w");
            if (g_out) { fprintf(g_out, "# dgf-gltrace v1\n"); fflush(g_out); }
        }
    }
    if (g_out) {
        fprintf(g_out, "%llu %s %s\n", ++g_seq, name, args);
        fflush(g_out);
    }
    pthread_mutex_unlock(&g_mtx);
}

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static void tex_log(const char* name, const char* args) {
    pthread_mutex_lock(&g_mtx);
    if (!g_texlog) {
        const char* p = getenv("GLXTRACE_TEXLOG");
        if (p && *p) g_texlog = fopen(p, "w");
    }
    if (g_texlog) { fprintf(g_texlog, "%llu %s %s\n", g_seq, name, args); fflush(g_texlog); }
    pthread_mutex_unlock(&g_mtx);
}

// bytes per texel: the packed 16-bit types (UNSIGNED_SHORT and the 4444 / 5551 /
// 565 forms) are 2 bytes per texel whatever the channel count. Multiplying them
// by the channel count overestimated the upload, and the strided payload hash
// then read past the buffer (SIGSEGV in the RPi5 original, 2026-10-16).
static size_t texel_bytes(unsigned int format, unsigned int type) {
    if (type == 0x1403 || type == 0x8033 || type == 0x8034 || type == 0x8363) return 2;
    int cp = (format == 0x1908) ? 4 : (format == 0x1907) ? 3 :
             (format == 0x190A) ? 2 : 1;                          // RGBA / RGB / LUMINANCE_ALPHA / else
    int tp = (type == 0x1406) ? 4 : (type == 0x1405) ? 4 :
             (type == 0x8D61) ? 2 : 1;                            // FLOAT / UINT / HALF_FLOAT / UBYTE
    return (size_t)cp * (size_t)tp;
}

// GLXTRACE_SAMPLED=1: 64-bit FNV-1a over a fixed sample of the payload (the
// first and last 64 bytes, 4096 strided bytes, and the size). Under qemu-user
// a full SHA-256 of a 4096^2 atlas costs minutes per upload, so both traces of
// a comparison must be made with the same setting; the default stays the
// canonical SHA-256 token.
static int sampled_mode(void) {
    static int mode = -1;
    if (mode < 0) {
        const char* e = getenv("GLXTRACE_SAMPLED");
        mode = (e && e[0] == '1');
    }
    return mode;
}

static uint64_t sampled_hash(const uint8_t* p, size_t n) {
    uint64_t h = 1469598103934665603ULL;
    size_t i, step;
    for (i = 0; i < n && i < 64; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    for (i = n > 64 ? n - 64 : 64; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    step = n / 4096;
    if (step == 0) step = 1;
    for (i = 0; i < n; i += step) { h ^= p[i]; h *= 1099511628211ULL; }
    for (i = 0; i < 4; ++i) { h ^= (uint8_t)(n >> (8 * i)); h *= 1099511628211ULL; }
    return h;
}

// data-ptr arg token: 0x<size>@<sha256> (or 0x<size> when there is no data)
static int g_force_hash = 0;
static void data_token(const void* p, size_t size, char* out, size_t cap) {
    if (!g_active && !g_force_hash) { snprintf(out, cap, "0x%zx", size); return; }
    if (p && size > 0 && (sampled_mode() || (!g_active && g_force_hash))) {
        snprintf(out, cap, "0x%zx@s%016llx", size,
                 (unsigned long long)sampled_hash((const uint8_t*)p, size));
    } else if (p && size > 0) {
        char h[65];
        gfx_sha256_hex((const uint8_t*)p, size, h);
        snprintf(out, cap, "0x%zx@%s", size, h);
    } else {
        snprintf(out, cap, "0x%zx", size);
    }
}

// ── state ─────────────────────────────────────────────────────────────────
void glEnable(unsigned int c){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glEnable");f(c);char a[40];snprintf(a,sizeof a,"0x%08x",c);emit("glEnable",a);}
void glDisable(unsigned int c){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glDisable");f(c);char a[40];snprintf(a,sizeof a,"0x%08x",c);emit("glDisable",a);}
void glCullFace(unsigned int m){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glCullFace");f(m);char a[40];snprintf(a,sizeof a,"0x%08x",m);emit("glCullFace",a);}
void glDepthFunc(unsigned int m){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glDepthFunc");f(m);char a[40];snprintf(a,sizeof a,"0x%08x",m);emit("glDepthFunc",a);}
void glDepthMask(unsigned char m){static void(*f)(unsigned char)=0;if(!f)f=(void(*)(unsigned char))dlsym(RTLD_NEXT,"glDepthMask");f(m);char a[40];snprintf(a,sizeof a,"0x%02x",m);emit("glDepthMask",a);}
void glColorMask(unsigned char r,unsigned char g,unsigned char b,unsigned char a){static void(*f)(unsigned char,unsigned char,unsigned char,unsigned char)=0;if(!f)f=(void(*)(unsigned char,unsigned char,unsigned char,unsigned char))dlsym(RTLD_NEXT,"glColorMask");f(r,g,b,a);char s[80];snprintf(s,sizeof s,"0x%02x 0x%02x 0x%02x 0x%02x",r,g,b,a);emit("glColorMask",s);}
void glBlendEquation(unsigned int m){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glBlendEquation");f(m);char a[40];snprintf(a,sizeof a,"0x%08x",m);emit("glBlendEquation",a);}
void glBlendEquationSeparate(unsigned int r,unsigned int a){static void(*f)(unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glBlendEquationSeparate");f(r,a);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",r,a);emit("glBlendEquationSeparate",s);}
void glBlendFunc(unsigned int s,unsigned int d){static void(*f)(unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glBlendFunc");f(s,d);char s2[80];snprintf(s2,sizeof s2,"0x%08x 0x%08x",s,d);emit("glBlendFunc",s2);}
void glBlendFuncSeparate(unsigned int sr,unsigned int dr,unsigned int sa,unsigned int da){static void(*f)(unsigned int,unsigned int,unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int,unsigned int,unsigned int))dlsym(RTLD_NEXT,"glBlendFuncSeparate");f(sr,dr,sa,da);char s[120];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",sr,dr,sa,da);emit("glBlendFuncSeparate",s);}
void glStencilFunc(unsigned int f,int r,unsigned int m){static void(*f2)(unsigned int,int,unsigned int)=0;if(!f2)f2=(void(*)(unsigned int,int,unsigned int))dlsym(RTLD_NEXT,"glStencilFunc");f2(f,r,m);char s[96];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x",f,(unsigned)r,m);emit("glStencilFunc",s);}
void glStencilMask(unsigned int m){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glStencilMask");f(m);char a[40];snprintf(a,sizeof a,"0x%08x",m);emit("glStencilMask",a);}
void glStencilOp(unsigned int f,unsigned int p,unsigned int r){static void(*f2)(unsigned int,unsigned int,unsigned int)=0;if(!f2)f2=(void(*)(unsigned int,unsigned int,unsigned int))dlsym(RTLD_NEXT,"glStencilOp");f2(f,p,r);char s[96];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x",f,p,r);emit("glStencilOp",s);}
void glDepthRange(float n,float f){static void(*f2)(float,float)=0;if(!f2)f2=(void(*)(float,float))dlsym(RTLD_NEXT,"glDepthRange");f2(n,f);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",fbits(n),fbits(f));emit("glDepthRange",s);}
void glViewport(int x,int y,int w,int h){static void(*f)(int,int,int,int)=0;if(!f)f=(void(*)(int,int,int,int))dlsym(RTLD_NEXT,"glViewport");f(x,y,w,h);char s[120];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",(unsigned)x,(unsigned)y,(unsigned)w,(unsigned)h);emit("glViewport",s);}
void glScissor(int x,int y,int w,int h){static void(*f)(int,int,int,int)=0;if(!f)f=(void(*)(int,int,int,int))dlsym(RTLD_NEXT,"glScissor");f(x,y,w,h);char s[120];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",(unsigned)x,(unsigned)y,(unsigned)w,(unsigned)h);emit("glScissor",s);}
void glClearColor(float r,float g,float b,float a){static void(*f)(float,float,float,float)=0;if(!f)f=(void(*)(float,float,float,float))dlsym(RTLD_NEXT,"glClearColor");f(r,g,b,a);char s[120];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",fbits(r),fbits(g),fbits(b),fbits(a));emit("glClearColor",s);}
void glClearDepth(float d){static void(*f)(float)=0;if(!f)f=(void(*)(float))dlsym(RTLD_NEXT,"glClearDepth");f(d);char a[40];snprintf(a,sizeof a,"0x%08x",fbits(d));emit("glClearDepth",a);}
void glClearStencil(int s){static void(*f)(int)=0;if(!f)f=(void(*)(int))dlsym(RTLD_NEXT,"glClearStencil");f(s);char a[40];snprintf(a,sizeof a,"0x%08x",(unsigned)s);emit("glClearStencil",a);}
void glClear(unsigned int m){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glClear");f(m);char a[40];snprintf(a,sizeof a,"0x%08x",m);emit("glClear",a);}
void glFlush(void){static void(*f)(void)=0;if(!f)f=(void(*)(void))dlsym(RTLD_NEXT,"glFlush");f();emit("glFlush","");}
void glFinish(void){static void(*f)(void)=0;if(!f)f=(void(*)(void))dlsym(RTLD_NEXT,"glFinish");f();emit("glFinish","");}
void glDrawArrays(unsigned int m,int f0,unsigned int c){static void(*f)(unsigned int,int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,int,unsigned int))dlsym(RTLD_NEXT,"glDrawArrays");f(m,f0,c);char s[96];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x",m,(unsigned)f0,c);emit("glDrawArrays",s);}
static void dump_draw(unsigned m, unsigned c, unsigned t, const void* idx) {
    // record: 'DRW1' u32 seq,mode,count,type,minIdx,maxIdx,nAttr,arraybuf ; per attr u32 index,size,type,norm,stride,len + bytes ; index bytes
    if (!g_dumpf || !g_active || !idx || g_arraybuf) return;
    size_t isz = (t == 0x1405) ? 4 : (t == 0x1401 ? 1 : 2);
    unsigned minI = 0xffffffffu, maxI = 0, i;
    for (i = 0; i < c; ++i) {
        unsigned v = isz == 4 ? ((const uint32_t*)idx)[i] : (isz == 2 ? ((const uint16_t*)idx)[i] : ((const uint8_t*)idx)[i]);
        if (v < minI) minI = v;
        if (v > maxI) maxI = v;
    }
    if (c == 0) return;
    unsigned nA = 0, a;
    for (a = 0; a < 16; ++a) if (g_attr[a].en && g_attr[a].ptr) ++nA;
    uint32_t hdr[9] = { 0x31575244u, (uint32_t)(g_seq + 1ULL), m, c, t, minI, maxI, nA, g_arraybuf };
    fwrite(hdr, 4, 9, g_dumpf);
    for (a = 0; a < 16; ++a) {
        if (!(g_attr[a].en && g_attr[a].ptr)) continue;
        unsigned eb = (g_attr[a].type == 0x1406 || g_attr[a].type == 0x1404 || g_attr[a].type == 0x1405) ? 4 :
                      ((g_attr[a].type == 0x1402 || g_attr[a].type == 0x1403) ? 2 : 1);
        unsigned natural = (unsigned)g_attr[a].size * eb;
        unsigned stride = g_attr[a].stride ? (unsigned)g_attr[a].stride : natural;
        size_t len = (size_t)maxI * stride + natural;
        const uint8_t* base = (const uint8_t*)g_attr[a].ptr;
        size_t payload = len - (size_t)minI * stride;   // bytes from vertex minIdx to the end of vertex maxIdx's attribute
        uint32_t ah[6] = { a, (uint32_t)g_attr[a].size, g_attr[a].type, (uint32_t)g_attr[a].norm, stride, (uint32_t)payload };
        fwrite(ah, 4, 6, g_dumpf);
        fwrite(base + (size_t)minI * stride, 1, payload, g_dumpf);
    }
    fwrite(idx, isz, c, g_dumpf);
}
void glDrawElements(unsigned int m,unsigned int c,unsigned int t,const void* idx){if(g_active)dump_draw(m,c,t,idx);static void(*f)(unsigned int,unsigned int,unsigned int,const void*)=0;if(!f)f=(void(*)(unsigned int,unsigned int,unsigned int,const void*))dlsym(RTLD_NEXT,"glDrawElements");size_t sz=c*((t==0x1405)?4:2);char dt[120];data_token(idx,sz,dt,sizeof dt);f(m,c,t,idx);char s[160];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x %s",m,c,t,dt);emit("glDrawElements",s);}

// ── textures ──────────────────────────────────────────────────────────────
void glActiveTexture(unsigned int u){g_act_unit=(u>=0x84c0&&u<0x84d0)?(u-0x84c0):0;static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glActiveTexture");f(u);char a[40];snprintf(a,sizeof a,"0x%08x",u);emit("glActiveTexture",a);}
void glBindTexture(unsigned int t,unsigned int x){if(t==0x0de1&&g_act_unit<16)g_cur_tex[g_act_unit]=x;static void(*f)(unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glBindTexture");f(t,x);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",t,x);emit("glBindTexture",s);}
void glDeleteTextures(unsigned int n,const unsigned int* ids){static void(*f)(unsigned int,const unsigned int*)=0;if(!f)f=(void(*)(unsigned int,const unsigned int*))dlsym(RTLD_NEXT,"glDeleteTextures");char s[120];int i;int o=0;s[0]=0;for(i=0;i<n&&o<100;i++){o+=snprintf(s+o,sizeof s-o,"0x%08x ",ids[i]);}f(n,ids);emit("glDeleteTextures",s);}
void glGenTextures(unsigned int n,unsigned int* ids){static void(*f)(unsigned int,unsigned int*)=0;if(!f)f=(void(*)(unsigned int,unsigned int*))dlsym(RTLD_NEXT,"glGenTextures");f(n,ids);char s[160];int i;int o=snprintf(s,sizeof s,"0x%08x",n);for(i=0;i<n&&o<140;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",ids[i]);}emit("glGenTextures",s);}

// GLXTRACE_DUMP=<dir>: write up to GLXTRACE_DUMP_MAX (default 40) payloads to
// <dir>: large texture uploads (>= 64 KiB) and vertex/index buffers (<= 1 MiB), named
// by the call sequence, so an upload can be decoded byte-for-byte on both sides.
static int g_dump_budget = -1;
static void dump_payload(const char* name, const void* p, size_t n) {
    const char* dir = getenv("GLXTRACE_DUMP");
    if (g_dump_budget < 0) {
        const char* m = getenv("GLXTRACE_DUMP_MAX");
        g_dump_budget = (m && *m) ? atoi(m) : 40;
    }
    if (!dir || !*dir || !p || n == 0 || g_dump_budget <= 0) return;
    char path[600];
    snprintf(path, sizeof path, "%s/%06llu_%s.bin", dir, g_seq + 1ULL, name);
    FILE* f = fopen(path, "wb");
    if (f) { fwrite(p, 1, n, f); fclose(f); }
    --g_dump_budget;
}
void glTexImage2D(unsigned int t,int l,unsigned int ifmt,int w,int h,int b,unsigned int fmt,unsigned int type,const void* px){static void(*f)(unsigned int,int,unsigned int,int,int,int,unsigned int,unsigned int,const void*)=0;if(!f)f=(void(*)(unsigned int,int,unsigned int,int,int,int,unsigned int,unsigned int,const void*))dlsym(RTLD_NEXT,"glTexImage2D");size_t sz=(size_t)w*(size_t)h*texel_bytes(fmt,type);char dt[120];g_force_hash=1;data_token(px,sz,dt,sizeof dt);g_force_hash=0;if(sz>=65536){char nm[160];snprintf(nm,sizeof nm,"tex_%dx%d_f%04x_t%04x",w,h,fmt,type);dump_payload(nm,px,sz);}f(t,l,ifmt,w,h,b,fmt,type,px);char s[260];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x %s bound=0x%x",t,(unsigned)l,ifmt,(unsigned)w,(unsigned)h,(unsigned)b,fmt,type,dt,g_cur_tex[g_act_unit<16?g_act_unit:0]);emit("glTexImage2D",s);if(!g_active){tex_log("glTexImage2D",s);}}
void glCompressedTexImage2D(unsigned int t,int l,unsigned int ifmt,int w,int h,int b,int sz,const void* d){static void(*f)(unsigned int,int,unsigned int,int,int,int,int,const void*)=0;if(!f)f=(void(*)(unsigned int,int,unsigned int,int,int,int,int,const void*))dlsym(RTLD_NEXT,"glCompressedTexImage2D");char dt[120];g_force_hash=1;data_token(d,(size_t)sz,dt,sizeof dt);g_force_hash=0;f(t,l,ifmt,w,h,b,sz,d);char s[260];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x %s bound=0x%x",t,(unsigned)l,ifmt,(unsigned)w,(unsigned)h,(unsigned)b,dt,g_cur_tex[g_act_unit<16?g_act_unit:0]);emit("glCompressedTexImage2D",s);if(!g_active){tex_log("glCompressedTexImage2D",s);}}
void glTexSubImage2D(unsigned int t,int l,int x,int y,int w,int h,unsigned int fmt,unsigned int type,const void* px){static void(*f)(unsigned int,int,int,int,int,int,unsigned int,unsigned int,const void*)=0;if(!f)f=(void(*)(unsigned int,int,int,int,int,int,unsigned int,unsigned int,const void*))dlsym(RTLD_NEXT,"glTexSubImage2D");size_t sz=(size_t)w*(size_t)h*texel_bytes(fmt,type);char dt[120];data_token(px,sz,dt,sizeof dt);f(t,l,x,y,w,h,fmt,type,px);char s[220];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x 0x%08x %s",t,(unsigned)l,(unsigned)x,(unsigned)y,(unsigned)w,(unsigned)h,fmt,type,dt);emit("glTexSubImage2D",s);}
void glTexParameteri(unsigned int t,unsigned int p,int v){static void(*f)(unsigned int,unsigned int,int)=0;if(!f)f=(void(*)(unsigned int,unsigned int,int))dlsym(RTLD_NEXT,"glTexParameteri");f(t,p,v);char s[96];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x",t,p,(unsigned)v);emit("glTexParameteri",s);}
void glTexParameterf(unsigned int t,unsigned int p,float v){static void(*f)(unsigned int,unsigned int,float)=0;if(!f)f=(void(*)(unsigned int,unsigned int,float))dlsym(RTLD_NEXT,"glTexParameterf");f(t,p,v);char s[96];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x",t,p,fbits(v));emit("glTexParameterf",s);}

// ── buffers / vertex ──────────────────────────────────────────────────────
void glBindBuffer(unsigned int t,unsigned int b){if(t==0x8892)g_arraybuf=b;static void(*f)(unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glBindBuffer");f(t,b);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",t,b);emit("glBindBuffer",s);}
void glBufferData(unsigned int t,long sz,const void* d,unsigned int u){static void(*f)(unsigned int,long,const void*,unsigned int)=0;if(!f)f=(void(*)(unsigned int,long,const void*,unsigned int))dlsym(RTLD_NEXT,"glBufferData");char dt[120];data_token(d,(sz>0)?(size_t)sz:0,dt,sizeof dt);if(sz>0&&sz<=(1L<<20)){char nm[160];snprintf(nm,sizeof nm,"buf_t%04x_u%04x",t,u);dump_payload(nm,d,(size_t)sz);}f(t,sz,d,u);char s[160];snprintf(s,sizeof s,"0x%08x %s 0x%08x",t,dt,u);emit("glBufferData",s);}
void glBufferSubData(unsigned int t,long off,long sz,const void* d){static void(*f)(unsigned int,long,long,const void*)=0;if(!f)f=(void(*)(unsigned int,long,long,const void*))dlsym(RTLD_NEXT,"glBufferSubData");char dt[120];data_token(d,(sz>0)?(size_t)sz:0,dt,sizeof dt);f(t,off,sz,d);char s[160];snprintf(s,sizeof s,"0x%08x 0x%lx %s",t,(unsigned long)off,dt);emit("glBufferSubData",s);}
void glDeleteBuffers(unsigned int n,const unsigned int* ids){static void(*f)(unsigned int,const unsigned int*)=0;if(!f)f=(void(*)(unsigned int,const unsigned int*))dlsym(RTLD_NEXT,"glDeleteBuffers");char s[120];int i;int o=0;s[0]=0;for(i=0;i<n&&o<100;i++){o+=snprintf(s+o,sizeof s-o,"0x%08x ",ids[i]);}f(n,ids);emit("glDeleteBuffers",s);}
void glGenBuffers(unsigned int n,unsigned int* ids){static void(*f)(unsigned int,unsigned int*)=0;if(!f)f=(void(*)(unsigned int,unsigned int*))dlsym(RTLD_NEXT,"glGenBuffers");f(n,ids);char s[160];int i;int o=snprintf(s,sizeof s,"0x%08x",n);for(i=0;i<n&&o<140;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",ids[i]);}emit("glGenBuffers",s);}
void glVertexAttribPointer(unsigned int idx,int size,unsigned int type,unsigned char norm,int stride,const void* p){if(idx<16){g_attr[idx].size=size;g_attr[idx].type=type;g_attr[idx].norm=norm;g_attr[idx].stride=stride;g_attr[idx].ptr=p;}static void(*f)(unsigned int,int,unsigned int,unsigned char,int,const void*)=0;if(!f)f=(void(*)(unsigned int,int,unsigned int,unsigned char,int,const void*))dlsym(RTLD_NEXT,"glVertexAttribPointer");f(idx,size,type,norm,stride,p);char s[160];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%02x 0x%08x 0x%p",idx,(unsigned)size,type,norm,(unsigned)stride,p);emit("glVertexAttribPointer",s);}
void glVertexAttrib1f(unsigned int l,float x){static void(*f)(unsigned int,float)=0;if(!f)f=(void(*)(unsigned int,float))dlsym(RTLD_NEXT,"glVertexAttrib1f");f(l,x);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",l,fbits(x));emit("glVertexAttrib1f",s);}
void glVertexAttrib2f(unsigned int l,float x,float y){static void(*f)(unsigned int,float,float)=0;if(!f)f=(void(*)(unsigned int,float,float))dlsym(RTLD_NEXT,"glVertexAttrib2f");f(l,x,y);char s[120];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x",l,fbits(x),fbits(y));emit("glVertexAttrib2f",s);}
void glVertexAttrib3f(unsigned int l,float x,float y,float z){static void(*f)(unsigned int,float,float,float)=0;if(!f)f=(void(*)(unsigned int,float,float,float))dlsym(RTLD_NEXT,"glVertexAttrib3f");f(l,x,y,z);char s[160];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",l,fbits(x),fbits(y),fbits(z));emit("glVertexAttrib3f",s);}
void glVertexAttrib4f(unsigned int l,float x,float y,float z,float w){static void(*f)(unsigned int,float,float,float,float)=0;if(!f)f=(void(*)(unsigned int,float,float,float,float))dlsym(RTLD_NEXT,"glVertexAttrib4f");f(l,x,y,z,w);char s[200];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x 0x%08x",l,fbits(x),fbits(y),fbits(z),fbits(w));emit("glVertexAttrib4f",s);}
void glEnableVertexAttribArray(unsigned int i){if(i<16)g_attr[i].en=1;static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glEnableVertexAttribArray");f(i);char a[40];snprintf(a,sizeof a,"0x%08x",i);emit("glEnableVertexAttribArray",a);}
void glDisableVertexAttribArray(unsigned int i){if(i<16)g_attr[i].en=0;static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glDisableVertexAttribArray");f(i);char a[40];snprintf(a,sizeof a,"0x%08x",i);emit("glDisableVertexAttribArray",a);}

// ── shaders / programs ────────────────────────────────────────────────────
unsigned int glCreateShader(unsigned int t){static unsigned int(*f)(unsigned int)=0;if(!f)f=(unsigned int(*)(unsigned int))dlsym(RTLD_NEXT,"glCreateShader");unsigned int r=f(t);char s[80];snprintf(s,sizeof s,"0x%08x => 0x%08x",t,r);emit("glCreateShader",s);return r;}
void glDeleteShader(unsigned int s){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glDeleteShader");f(s);char a[40];snprintf(a,sizeof a,"0x%08x",s);emit("glDeleteShader",a);}
void glShaderSource(unsigned int s,int n,const char* const* str,const int* len){static void(*f)(unsigned int,int,const char* const*,const int*)=0;if(!f)f=(void(*)(unsigned int,int,const char* const*,const int*))dlsym(RTLD_NEXT,"glShaderSource");f(s,n,str,len);char a[80];int tot=0;int i;for(i=0;i<n;i++){if(str[i])tot+= (int)strlen(str[i]);}snprintf(a,sizeof a,"0x%08x 0x%08x 0x%x@%d",s,(unsigned)n,tot,n);emit("glShaderSource",a);}
void glCompileShader(unsigned int s){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glCompileShader");f(s);char a[40];snprintf(a,sizeof a,"0x%08x",s);emit("glCompileShader",a);}
void glGetShaderiv(unsigned int s,unsigned int p,int* o){static void(*f)(unsigned int,unsigned int,int*)=0;if(!f)f=(void(*)(unsigned int,unsigned int,int*))dlsym(RTLD_NEXT,"glGetShaderiv");f(s,p,o);char s2[96];snprintf(s2,sizeof s2,"0x%08x 0x%08x => 0x%08x",s,p,o?(unsigned)*o:0u);emit("glGetShaderiv",s2);}
unsigned int glCreateProgram(void){static unsigned int(*f)(void)=0;if(!f)f=(unsigned int(*)(void))dlsym(RTLD_NEXT,"glCreateProgram");unsigned int r=f();char a[40];snprintf(a,sizeof a,"=> 0x%08x",r);emit("glCreateProgram",a);return r;}
void glDeleteProgram(unsigned int p){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glDeleteProgram");f(p);char a[40];snprintf(a,sizeof a,"0x%08x",p);emit("glDeleteProgram",a);}
void glAttachShader(unsigned int p,unsigned int s){static void(*f)(unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glAttachShader");f(p,s);char s2[80];snprintf(s2,sizeof s2,"0x%08x 0x%08x",p,s);emit("glAttachShader",s2);}
void glDetachShader(unsigned int p,unsigned int s){static void(*f)(unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glDetachShader");f(p,s);char s2[80];snprintf(s2,sizeof s2,"0x%08x 0x%08x",p,s);emit("glDetachShader",s2);}
void glLinkProgram(unsigned int p){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glLinkProgram");f(p);char a[40];snprintf(a,sizeof a,"0x%08x",p);emit("glLinkProgram",a);}
void glGetProgramiv(unsigned int p,unsigned int o,int* r){static void(*f)(unsigned int,unsigned int,int*)=0;if(!f)f=(void(*)(unsigned int,unsigned int,int*))dlsym(RTLD_NEXT,"glGetProgramiv");f(p,o,r);char s[96];snprintf(s,sizeof s,"0x%08x 0x%08x => 0x%08x",p,o,r?(unsigned)*r:0u);emit("glGetProgramiv",s);}
int glGetUniformLocation(unsigned int p,const char* n){static int(*f)(unsigned int,const char*)=0;if(!f)f=(int(*)(unsigned int,const char*))dlsym(RTLD_NEXT,"glGetUniformLocation");int r=f(p,n);char s[96];snprintf(s,sizeof s,"0x%08x %s => %d",p,n?n:"(null)",r);emit("glGetUniformLocation",s);return r;}
void glBindAttribLocation(unsigned int p,unsigned int i,const char* n){static void(*f)(unsigned int,unsigned int,const char*)=0;if(!f)f=(void(*)(unsigned int,unsigned int,const char*))dlsym(RTLD_NEXT,"glBindAttribLocation");f(p,i,n);char s[96];snprintf(s,sizeof s,"0x%08x 0x%08x %s",p,i,n?n:"(null)");emit("glBindAttribLocation",s);}
void glUseProgram(unsigned int p){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glUseProgram");f(p);char a[40];snprintf(a,sizeof a,"0x%08x",p);emit("glUseProgram",a);}
void glUniform1f(int l,float v){static void(*f)(int,float)=0;if(!f)f=(void(*)(int,float))dlsym(RTLD_NEXT,"glUniform1f");f(l,v);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",(unsigned)l,fbits(v));emit("glUniform1f",s);}
void glUniform1i(int l,int v){static void(*f)(int,int)=0;if(!f)f=(void(*)(int,int))dlsym(RTLD_NEXT,"glUniform1i");f(l,v);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",(unsigned)l,(unsigned)v);emit("glUniform1i",s);}
void glUniform1iv(int l,int n,const int* v){static void(*f)(int,int,const int*)=0;if(!f)f=(void(*)(int,int,const int*))dlsym(RTLD_NEXT,"glUniform1iv");f(l,n,v);char s[200];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x",(unsigned)l,(unsigned)n);for(i=0;i<n&&o<170;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",(unsigned)v[i]);}emit("glUniform1iv",s);}
void glUniform1fv(int l,int n,const float* v){static void(*f)(int,int,const float*)=0;if(!f)f=(void(*)(int,int,const float*))dlsym(RTLD_NEXT,"glUniform1fv");f(l,n,v);char s[200];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x",(unsigned)l,(unsigned)n);for(i=0;i<n&&o<170;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",fbits(v[i]));}emit("glUniform1fv",s);}
void glUniform2f(int l,float x,float y){static void(*f)(int,float,float)=0;if(!f)f=(void(*)(int,float,float))dlsym(RTLD_NEXT,"glUniform2f");f(l,x,y);char s[120];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x",(unsigned)l,fbits(x),fbits(y));emit("glUniform2f",s);}
void glUniform2fv(int l,int n,const float* v){static void(*f)(int,int,const float*)=0;if(!f)f=(void(*)(int,int,const float*))dlsym(RTLD_NEXT,"glUniform2fv");f(l,n,v);char s[220];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x",(unsigned)l,(unsigned)n);for(i=0;i<2*n&&o<190;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",fbits(v[i]));}emit("glUniform2fv",s);}
void glUniform3f(int l,float x,float y,float z){static void(*f)(int,float,float,float)=0;if(!f)f=(void(*)(int,float,float,float))dlsym(RTLD_NEXT,"glUniform3f");f(l,x,y,z);char s[160];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",(unsigned)l,fbits(x),fbits(y),fbits(z));emit("glUniform3f",s);}
void glUniform3fv(int l,int n,const float* v){static void(*f)(int,int,const float*)=0;if(!f)f=(void(*)(int,int,const float*))dlsym(RTLD_NEXT,"glUniform3fv");f(l,n,v);char s[240];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x",(unsigned)l,(unsigned)n);for(i=0;i<3*n&&o<210;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",fbits(v[i]));}emit("glUniform3fv",s);}
void glUniform4f(int l,float x,float y,float z,float w){static void(*f)(int,float,float,float,float)=0;if(!f)f=(void(*)(int,float,float,float,float))dlsym(RTLD_NEXT,"glUniform4f");f(l,x,y,z,w);char s[200];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x 0x%08x",(unsigned)l,fbits(x),fbits(y),fbits(z),fbits(w));emit("glUniform4f",s);}
void glUniform4fv(int l,int n,const float* v){static void(*f)(int,int,const float*)=0;if(!f)f=(void(*)(int,int,const float*))dlsym(RTLD_NEXT,"glUniform4fv");f(l,n,v);char s[260];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x",(unsigned)l,(unsigned)n);for(i=0;i<4*n&&o<230;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",fbits(v[i]));}emit("glUniform4fv",s);}
void glUniformMatrix2fv(int l,int n,unsigned char tr,const float* v){static void(*f)(int,int,unsigned char,const float*)=0;if(!f)f=(void(*)(int,int,unsigned char,const float*))dlsym(RTLD_NEXT,"glUniformMatrix2fv");f(l,n,tr,v);char s[240];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x 0x%02x",(unsigned)l,(unsigned)n,tr);for(i=0;i<4*n&&o<210;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",fbits(v[i]));}emit("glUniformMatrix2fv",s);}
void glUniformMatrix3fv(int l,int n,unsigned char tr,const float* v){static void(*f)(int,int,unsigned char,const float*)=0;if(!f)f=(void(*)(int,int,unsigned char,const float*))dlsym(RTLD_NEXT,"glUniformMatrix3fv");f(l,n,tr,v);char s[320];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x 0x%02x",(unsigned)l,(unsigned)n,tr);for(i=0;i<9*n&&o<290;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",fbits(v[i]));}emit("glUniformMatrix3fv",s);}
void glUniformMatrix4fv(int l,int n,unsigned char tr,const float* v){static void(*f)(int,int,unsigned char,const float*)=0;if(!f)f=(void(*)(int,int,unsigned char,const float*))dlsym(RTLD_NEXT,"glUniformMatrix4fv");f(l,n,tr,v);char s[400];int i;int o=snprintf(s,sizeof s,"0x%08x 0x%08x 0x%02x",(unsigned)l,(unsigned)n,tr);for(i=0;i<16*n&&o<370;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",fbits(v[i]));}emit("glUniformMatrix4fv",s);}

// ── framebuffer / renderbuffer ────────────────────────────────────────────
void glGenFramebuffers(unsigned int n,unsigned int* ids){static void(*f)(unsigned int,unsigned int*)=0;if(!f)f=(void(*)(unsigned int,unsigned int*))dlsym(RTLD_NEXT,"glGenFramebuffers");f(n,ids);char s[160];int i;int o=snprintf(s,sizeof s,"0x%08x",n);for(i=0;i<n&&o<140;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",ids[i]);}emit("glGenFramebuffers",s);}
void glDeleteFramebuffers(unsigned int n,const unsigned int* ids){static void(*f)(unsigned int,const unsigned int*)=0;if(!f)f=(void(*)(unsigned int,const unsigned int*))dlsym(RTLD_NEXT,"glDeleteFramebuffers");char s[120];int i;int o=0;s[0]=0;for(i=0;i<n&&o<100;i++){o+=snprintf(s+o,sizeof s-o,"0x%08x ",ids[i]);}f(n,ids);emit("glDeleteFramebuffers",s);}
void glBindFramebuffer(unsigned int t,unsigned int fbo){static void(*fp)(unsigned int,unsigned int)=0;if(!fp)fp=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glBindFramebuffer");fp(t,fbo);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",t,fbo);emit("glBindFramebuffer",s);}
void glFramebufferTexture2D(unsigned int t,unsigned int a,unsigned int tt,unsigned int tex,int l){static void(*f)(unsigned int,unsigned int,unsigned int,unsigned int,int)=0;if(!f)f=(void(*)(unsigned int,unsigned int,unsigned int,unsigned int,int))dlsym(RTLD_NEXT,"glFramebufferTexture2D");f(t,a,tt,tex,l);char s[160];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x 0x%08x",t,a,tt,tex,(unsigned)l);emit("glFramebufferTexture2D",s);}
void glFramebufferRenderbuffer(unsigned int t,unsigned int a,unsigned int rt,unsigned int rb){static void(*f)(unsigned int,unsigned int,unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int,unsigned int,unsigned int))dlsym(RTLD_NEXT,"glFramebufferRenderbuffer");f(t,a,rt,rb);char s[160];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",t,a,rt,rb);emit("glFramebufferRenderbuffer",s);}
unsigned int glCheckFramebufferStatus(unsigned int t){static unsigned int(*f)(unsigned int)=0;if(!f)f=(unsigned int(*)(unsigned int))dlsym(RTLD_NEXT,"glCheckFramebufferStatus");unsigned int r=f(t);char s[80];snprintf(s,sizeof s,"0x%08x => 0x%08x",t,r);emit("glCheckFramebufferStatus",s);return r;}
void glGenRenderbuffers(unsigned int n,unsigned int* ids){static void(*f)(unsigned int,unsigned int*)=0;if(!f)f=(void(*)(unsigned int,unsigned int*))dlsym(RTLD_NEXT,"glGenRenderbuffers");f(n,ids);char s[160];int i;int o=snprintf(s,sizeof s,"0x%08x",n);for(i=0;i<n&&o<140;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",ids[i]);}emit("glGenRenderbuffers",s);}
void glDeleteRenderbuffers(unsigned int n,const unsigned int* ids){static void(*f)(unsigned int,const unsigned int*)=0;if(!f)f=(void(*)(unsigned int,const unsigned int*))dlsym(RTLD_NEXT,"glDeleteRenderbuffers");char s[120];int i;int o=0;s[0]=0;for(i=0;i<n&&o<100;i++){o+=snprintf(s+o,sizeof s-o,"0x%08x ",ids[i]);}f(n,ids);emit("glDeleteRenderbuffers",s);}
void glBindRenderbuffer(unsigned int t,unsigned int rb){static void(*f)(unsigned int,unsigned int)=0;if(!f)f=(void(*)(unsigned int,unsigned int))dlsym(RTLD_NEXT,"glBindRenderbuffer");f(t,rb);char s[80];snprintf(s,sizeof s,"0x%08x 0x%08x",t,rb);emit("glBindRenderbuffer",s);}
void glRenderbufferStorage(unsigned int t,unsigned int ifmt,int w,int h){static void(*f)(unsigned int,unsigned int,int,int)=0;if(!f)f=(void(*)(unsigned int,unsigned int,int,int))dlsym(RTLD_NEXT,"glRenderbufferStorage");f(t,ifmt,w,h);char s[160];snprintf(s,sizeof s,"0x%08x 0x%08x 0x%08x 0x%08x",t,ifmt,(unsigned)w,(unsigned)h);emit("glRenderbufferStorage",s);}

// ── VAO ───────────────────────────────────────────────────────────────────
void glGenVertexArrays(unsigned int n,unsigned int* ids){static void(*f)(unsigned int,unsigned int*)=0;if(!f)f=(void(*)(unsigned int,unsigned int*))dlsym(RTLD_NEXT,"glGenVertexArrays");f(n,ids);char s[160];int i;int o=snprintf(s,sizeof s,"0x%08x",n);for(i=0;i<n&&o<140;i++){o+=snprintf(s+o,sizeof s-o," 0x%08x",ids[i]);}emit("glGenVertexArrays",s);}
void glDeleteVertexArrays(unsigned int n,const unsigned int* ids){static void(*f)(unsigned int,const unsigned int*)=0;if(!f)f=(void(*)(unsigned int,const unsigned int*))dlsym(RTLD_NEXT,"glDeleteVertexArrays");char s[120];int i;int o=0;s[0]=0;for(i=0;i<n&&o<100;i++){o+=snprintf(s+o,sizeof s-o,"0x%08x ",ids[i]);}f(n,ids);emit("glDeleteVertexArrays",s);}
void glBindVertexArray(unsigned int v){static void(*f)(unsigned int)=0;if(!f)f=(void(*)(unsigned int))dlsym(RTLD_NEXT,"glBindVertexArray");f(v);char a[40];snprintf(a,sizeof a,"0x%08x",v);emit("glBindVertexArray",a);}

// ── queries ───────────────────────────────────────────────────────────────
void glGetIntegerv(unsigned int p,int* o){static void(*f)(unsigned int,int*)=0;if(!f)f=(void(*)(unsigned int,int*))dlsym(RTLD_NEXT,"glGetIntegerv");f(p,o);char s[96];snprintf(s,sizeof s,"0x%08x => 0x%08x",p,o?(unsigned)*o:0u);emit("glGetIntegerv",s);}

// ── swap (frame boundary) ─────────────────────────────────────────────────
static void gate_tick(void) {
    if (g_gate_done) return;
    const char* gate = getenv("GLXTRACE_GATE");
    if (!gate || !*gate) return;
    if (!g_active) {
        if (access(gate, F_OK) == 0) {
            const char* nf = getenv("GLXTRACE_FRAMES");
            g_frames_left = (nf && *nf) ? atoi(nf) : 2;
            const char* dd = getenv("GLXTRACE_DUMP");
            if (dd && *dd) { char p[700]; snprintf(p, sizeof p, "%s/draws.bin", dd); g_dumpf = fopen(p, "wb"); }
            g_active = 1;
            char st[400]; int o = snprintf(st, sizeof st, "act=%u tex:", g_act_unit);
            unsigned k; for (k = 0; k < 8 && o < 360; ++k) o += snprintf(st + o, sizeof st - o, " %u", g_cur_tex[k]);
            emit_core("GATE_OPEN", st);
        }
    } else if (--g_frames_left <= 0) {
        emit_core("GATE_CLOSE", "");
        g_active = 0; g_gate_done = 1;
        if (g_dumpf) { fclose(g_dumpf); g_dumpf = NULL; }
    }
}
void eglSwapBuffers(void* d,void* s){static void(*f)(void*,void*)=0;if(!f)f=(void(*)(void*,void*))dlsym(RTLD_NEXT,"eglSwapBuffers");f(d,s);emit("eglSwapBuffers","");gate_tick();}
void SDL_GL_SwapWindow(void* w){static void(*f)(void*)=0;if(!f)f=(void(*)(void*))dlsym(RTLD_NEXT,"SDL_GL_SwapWindow");f(w);emit("SDL_GL_SwapWindow","");}

__attribute__((constructor))
static void glxtrace_init(void) {
    if (getenv("GLXTRACE_VERBOSE")) {
        const char* p = getenv("GLXTRACE_OUT");
        fprintf(stderr, "[glxtrace] loaded; out=%s\n", p ? p : "(unset)");
    }
}

// ── SDL_GL_GetProcAddress interposer ───────────────────────────────────────
// The implementation resolves its GL entry points through SDL, which returns the
// driver's pointers directly and so bypasses the PLT interposition above. Return
// the traced wrapper for every name defined in this file and the real pointer
// for everything else (SDL_GL_GetProcAddress interposer).
typedef void* (*sdl_getproc_fn)(const char*);
static sdl_getproc_fn g_real_sdl_getproc = NULL;
static const struct { const char* name; void* fn; } g_wrap_tbl[] = {
    { "glEnable", (void*)glEnable },
    { "glDisable", (void*)glDisable },
    { "glCullFace", (void*)glCullFace },
    { "glDepthFunc", (void*)glDepthFunc },
    { "glDepthMask", (void*)glDepthMask },
    { "glColorMask", (void*)glColorMask },
    { "glBlendEquation", (void*)glBlendEquation },
    { "glBlendEquationSeparate", (void*)glBlendEquationSeparate },
    { "glBlendFunc", (void*)glBlendFunc },
    { "glBlendFuncSeparate", (void*)glBlendFuncSeparate },
    { "glStencilFunc", (void*)glStencilFunc },
    { "glStencilMask", (void*)glStencilMask },
    { "glStencilOp", (void*)glStencilOp },
    { "glDepthRange", (void*)glDepthRange },
    { "glViewport", (void*)glViewport },
    { "glScissor", (void*)glScissor },
    { "glClearColor", (void*)glClearColor },
    { "glClearDepth", (void*)glClearDepth },
    { "glClearStencil", (void*)glClearStencil },
    { "glClear", (void*)glClear },
    { "glFlush", (void*)glFlush },
    { "glFinish", (void*)glFinish },
    { "glDrawArrays", (void*)glDrawArrays },
    { "glDrawElements", (void*)glDrawElements },
    { "glActiveTexture", (void*)glActiveTexture },
    { "glBindTexture", (void*)glBindTexture },
    { "glDeleteTextures", (void*)glDeleteTextures },
    { "glGenTextures", (void*)glGenTextures },
    { "glTexImage2D", (void*)glTexImage2D },
    { "glCompressedTexImage2D", (void*)glCompressedTexImage2D },
    { "glTexSubImage2D", (void*)glTexSubImage2D },
    { "glTexParameteri", (void*)glTexParameteri },
    { "glTexParameterf", (void*)glTexParameterf },
    { "glBindBuffer", (void*)glBindBuffer },
    { "glBufferData", (void*)glBufferData },
    { "glBufferSubData", (void*)glBufferSubData },
    { "glDeleteBuffers", (void*)glDeleteBuffers },
    { "glGenBuffers", (void*)glGenBuffers },
    { "glVertexAttribPointer", (void*)glVertexAttribPointer },
    { "glVertexAttrib1f", (void*)glVertexAttrib1f },
    { "glVertexAttrib2f", (void*)glVertexAttrib2f },
    { "glVertexAttrib3f", (void*)glVertexAttrib3f },
    { "glVertexAttrib4f", (void*)glVertexAttrib4f },
    { "glEnableVertexAttribArray", (void*)glEnableVertexAttribArray },
    { "glDisableVertexAttribArray", (void*)glDisableVertexAttribArray },
    { "glCreateShader", (void*)glCreateShader },
    { "glDeleteShader", (void*)glDeleteShader },
    { "glShaderSource", (void*)glShaderSource },
    { "glCompileShader", (void*)glCompileShader },
    { "glGetShaderiv", (void*)glGetShaderiv },
    { "glCreateProgram", (void*)glCreateProgram },
    { "glDeleteProgram", (void*)glDeleteProgram },
    { "glAttachShader", (void*)glAttachShader },
    { "glDetachShader", (void*)glDetachShader },
    { "glLinkProgram", (void*)glLinkProgram },
    { "glGetProgramiv", (void*)glGetProgramiv },
    { "glGetUniformLocation", (void*)glGetUniformLocation },
    { "glBindAttribLocation", (void*)glBindAttribLocation },
    { "glUseProgram", (void*)glUseProgram },
    { "glUniform1f", (void*)glUniform1f },
    { "glUniform1i", (void*)glUniform1i },
    { "glUniform1iv", (void*)glUniform1iv },
    { "glUniform1fv", (void*)glUniform1fv },
    { "glUniform2f", (void*)glUniform2f },
    { "glUniform2fv", (void*)glUniform2fv },
    { "glUniform3f", (void*)glUniform3f },
    { "glUniform3fv", (void*)glUniform3fv },
    { "glUniform4f", (void*)glUniform4f },
    { "glUniform4fv", (void*)glUniform4fv },
    { "glUniformMatrix2fv", (void*)glUniformMatrix2fv },
    { "glUniformMatrix3fv", (void*)glUniformMatrix3fv },
    { "glUniformMatrix4fv", (void*)glUniformMatrix4fv },
    { "glGenFramebuffers", (void*)glGenFramebuffers },
    { "glDeleteFramebuffers", (void*)glDeleteFramebuffers },
    { "glBindFramebuffer", (void*)glBindFramebuffer },
    { "glFramebufferTexture2D", (void*)glFramebufferTexture2D },
    { "glFramebufferRenderbuffer", (void*)glFramebufferRenderbuffer },
    { "glCheckFramebufferStatus", (void*)glCheckFramebufferStatus },
    { "glGenRenderbuffers", (void*)glGenRenderbuffers },
    { "glDeleteRenderbuffers", (void*)glDeleteRenderbuffers },
    { "glBindRenderbuffer", (void*)glBindRenderbuffer },
    { "glRenderbufferStorage", (void*)glRenderbufferStorage },
    { "glGenVertexArrays", (void*)glGenVertexArrays },
    { "glDeleteVertexArrays", (void*)glDeleteVertexArrays },
    { "glBindVertexArray", (void*)glBindVertexArray },
    { "glGetIntegerv", (void*)glGetIntegerv },
};

void* SDL_GL_GetProcAddress(const char* name) {
    size_t i;
    if (name) {
        for (i = 0; i < sizeof g_wrap_tbl / sizeof g_wrap_tbl[0]; ++i)
            if (strcmp(name, g_wrap_tbl[i].name) == 0) return g_wrap_tbl[i].fn;
    }
    if (!g_real_sdl_getproc)
        g_real_sdl_getproc = (sdl_getproc_fn)dlsym(RTLD_NEXT, "SDL_GL_GetProcAddress");
    return g_real_sdl_getproc ? g_real_sdl_getproc(name) : NULL;
}
