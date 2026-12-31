/* frame_probe.c - LD_PRELOAD probe for the ORIGINAL game (armhf, non-PIE: the data symbols sit at fixed addresses).
 *
 * Why: the /proc/PID/mem pollers of tools/lane/orig_*.sh read the game at ~8 Hz of wall time, so counters that move once per
 * game frame are sampled with gaps and no picture is tied to a counter. This library runs INSIDE the game process and records, at
 * every eglSwapBuffers (the render thread's present, event S) and optionally at every call of the game's frame yield (ALYield_,
 * the pointer ttDelayTask 0x198e1c calls once per game frame from GameTask 0x1e718c, event Y), the values of the listed game words,
 * so counter and picture are one sample. Optionally it writes the picture of the frame about to be presented (glReadPixels of the
 * default framebuffer, box-downscaled, or full size) so a frame can be compared to the implementation's.
 *
 * The game fibers have small stacks, so the yield hook does no stdio: it copies the words into a ring buffer and a flusher
 * thread (started when the library loads) formats the lines.
 *
 * Build (on the RPi5):  gcc -shared -fPIC -O1 -o frame_probe.so frame_probe.c -ldl -lpthread
 * Use: put it AHEAD of the dgf-port shim in LD_PRELOAD (it forwards with RTLD_NEXT; the shim is never edited):
 *   LD_PRELOAD=$PWD/frame_probe.so:libdgf_shim.so FP_OUT=... FP_ADDRS=... ./dgf
 *
 * Environment:
 *   FP_OUT        log file (default $HOME/fp.log), one line per event
 *   FP_ADDRS      comma list name:HEXADDR[:t]  (t = i signed int (default), u unsigned, f float, x hex);
 *                 the pseudo address "tkread" is checkTaikouRead() 0x1bf5a8 evaluated in the probe (1 = a taikou train in runState 1)
 *   FP_YIELD      1 = also hook ALYield_ (0x733458): an event 'Y' per yield (all game fibers yield through it; filter on ra / sp)
 *   FP_ARM_FILE   if set, nothing is recorded or captured until that file exists (keeps menu time out of the log)
 *   FP_SHOT_DIR   directory for pictures; with FP_SHOT_ADDR/FP_SHOT_MIN/FP_SHOT_MAX_N: a thumbnail (FP_SHOT_DIV, default 4) of every
 *                 swap whose int word at FP_SHOT_ADDR is >= FP_SHOT_MIN, up to FP_SHOT_MAX_N pictures; FP_SHOT_FULL=n1,n2,... = full
 *                 size pictures of those picture ordinals (the n-th captured swap, 0-based)
 *   FP_SHOT_EVERY capture every n-th qualifying swap (default 1)
 *   FP_SHOT_SLOW_AFTER / FP_SHOT_SLOW_EVERY  after that many pictures capture only every k-th qualifying swap (keeps a long wait small)
 * Line format:  S|Y <event#> <swap#> <ms since start> name=value ... [ra=.. sp=..] [shot=<file>]
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <execinfo.h>
#include <signal.h>

#define MAXV 96
#define RING 16384
struct var { char name[24]; uint32_t addr; char t; int special; };
static struct var g_vars[MAXV];
static int g_nvars;
static FILE *g_log;
static volatile unsigned long g_ev, g_swap;
static struct timespec g_t0;
static const char *g_arm, *g_shotdir;
static uint32_t g_shot_addr;
static int g_shot_min = 1, g_shot_max = 0, g_shot_div = 4, g_shot_every = 1, g_shot_n, g_shot_q, g_slow_after = 0, g_slow_every = 1;
static int g_full[64], g_nfull;
static void (**g_yield_ptr)(void) = (void (**)(void))0x733458;   /* ALYield_ (dynamic OBJECT symbol, .data) */
static void (*g_yield_real)(void);
static int g_want_yield;

struct ev {
    volatile unsigned seq;      /* 0 = free, else event number + 1 */
    char kind;
    uint32_t ra, sp;
    unsigned long swap;
    float ms;
    uint32_t v[MAXV];
    char shot[24];
};
static struct ev *g_ring;
static unsigned long g_tail;
static volatile int g_stop;

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - g_t0.tv_sec) * 1000.0 + (t.tv_nsec - g_t0.tv_nsec) / 1e6;
}

/* checkTaikouRead() 0x1bf5a8: any entry (stride 0x1b0, 0xa200 bytes) of _TaikouList (*0x6d2e74) whose riltrain pointer (+0xc) has runState (+0x28) == 1 */
static uint32_t taikou_read(void) {
    uint32_t lst = *(volatile uint32_t *)0x6d2e74;
    if (lst < 0x10000) return 0;
    for (uint32_t i = 0; i != 0xa200; i += 0x1b0) {
        uint32_t rt = *(volatile uint32_t *)(uintptr_t)(lst + i + 0xc);
        if (rt > 0x10000 && rt < 0xc0000000u && *(volatile uint32_t *)(uintptr_t)(rt + 0x28) == 1) return 1;
    }
    return 0;
}

static int armed(void) {
    if (!g_arm) return 1;
    static int is_armed;
    if (is_armed) return 1;
    if (access(g_arm, F_OK) == 0) is_armed = 1;
    return is_armed;
}

static void claim(char kind, uint32_t ra, uint32_t sp, const char *shot) {
    unsigned long n = __sync_fetch_and_add(&g_ev, 1);
    struct ev *e = &g_ring[n % RING];
    e->seq = 0;
    e->kind = kind;
    e->swap = g_swap;
    e->ms = (float)now_ms();
    for (int i = 0; i < g_nvars; ++i)
        e->v[i] = g_vars[i].special ? taikou_read() : *(volatile uint32_t *)(uintptr_t)g_vars[i].addr;
    e->ra = ra;
    e->sp = sp;
    if (shot) snprintf(e->shot, sizeof e->shot, "%s", shot); else e->shot[0] = 0;
    e->seq = (unsigned)(n + 1);       /* published last: the flusher prints only complete entries */
}

static void print_event(const struct ev *e, unsigned long n) {
    fprintf(g_log, "%c %lu %lu %.1f", e->kind, n, e->swap, (double)e->ms);
    for (int i = 0; i < g_nvars; ++i) {
        const struct var *v = &g_vars[i];
        uint32_t w = e->v[i];
        switch (v->t) {
        case 'f': { float x; memcpy(&x, &w, 4); fprintf(g_log, " %s=%.4f", v->name, (double)x); break; }
        case 'u': fprintf(g_log, " %s=%u", v->name, w); break;
        case 'x': fprintf(g_log, " %s=%x", v->name, w); break;
        default: fprintf(g_log, " %s=%d", v->name, (int32_t)w);
        }
    }
    if (e->kind == 'Y') fprintf(g_log, " ra=%x sp=%x", e->ra, e->sp);
    if (e->shot[0]) fprintf(g_log, " shot=%s", e->shot);
    fputc('\n', g_log);
}

static void *flusher(void *arg) {
    (void)arg;
    for (;;) {
        unsigned long head = g_ev;
        if (g_tail + RING < head) g_tail = head - RING + 1;   /* overrun: drop the oldest */
        int any = 0;
        while (g_tail < head) {
            struct ev *e = &g_ring[g_tail % RING];
            if (e->seq != (unsigned)(g_tail + 1)) break;      /* writer still filling it */
            print_event(e, g_tail);
            ++g_tail;
            any = 1;
        }
        if (any && g_log) fflush(g_log);
        if (g_stop && g_tail >= g_ev) break;
        struct timespec ts = {0, 20 * 1000 * 1000};
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static void yield_wrap(void) {
    if (armed())   /* the caller (ttDelayTask 0x198e1c for GameTask's per-frame ttDelayTask(1)) and the fiber's stack tell the game fiber's yields apart */
        claim('Y', (unsigned)(uintptr_t)__builtin_return_address(0), (unsigned)(uintptr_t)__builtin_frame_address(0) >> 12, NULL);
    if (g_yield_real) g_yield_real();
}

/* crash report (the probe must not be what crashes the game unnoticed): fault address, registers' PC and a backtrace to stderr (game.log) */
static void segv_handler(int sig, siginfo_t *si, void *uc) {
    void *bt[40];
    int n = backtrace(bt, 40);
    char msg[160];
    int len = snprintf(msg, sizeof msg, "[frame_probe] signal %d fault addr %p\n", sig, si ? si->si_addr : NULL);
    if (write(2, msg, (size_t)len) < 0) {}
    backtrace_symbols_fd(bt, n, 2);
    (void)uc;
    _exit(139);
}

__attribute__((constructor)) static void init_once(void) {
    clock_gettime(CLOCK_MONOTONIC, &g_t0);
    {
        static char altstack[64 * 1024];
        stack_t ss = {altstack, 0, sizeof altstack};
        sigaltstack(&ss, NULL);
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = segv_handler;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
    }
    const char *out = getenv("FP_OUT");
    char def[512];
    if (!out) { snprintf(def, sizeof def, "%s/fp.log", getenv("HOME") ? getenv("HOME") : "."); out = def; }
    g_log = fopen(out, "a");
    const char *a = getenv("FP_ADDRS");
    if (a) {
        char *dup = strdup(a), *save = NULL;
        for (char *tok = strtok_r(dup, ",", &save); tok && g_nvars < MAXV; tok = strtok_r(NULL, ",", &save)) {
            char *c1 = strchr(tok, ':');
            if (!c1) continue;
            *c1++ = 0;
            char *c2 = strchr(c1, ':');
            char t = 'i';
            if (c2) { *c2++ = 0; t = *c2; }
            struct var *v = &g_vars[g_nvars++];
            snprintf(v->name, sizeof v->name, "%s", tok);
            v->special = strcmp(c1, "tkread") == 0;
            v->addr = v->special ? 0 : (uint32_t)strtoul(c1, NULL, 16);
            v->t = t;
        }
        free(dup);
    }
    g_arm = getenv("FP_ARM_FILE");
    g_shotdir = getenv("FP_SHOT_DIR");
    g_want_yield = getenv("FP_YIELD") != NULL;
    if (getenv("FP_SHOT_ADDR")) g_shot_addr = (uint32_t)strtoul(getenv("FP_SHOT_ADDR"), NULL, 16);
    if (getenv("FP_SHOT_MIN")) g_shot_min = atoi(getenv("FP_SHOT_MIN"));
    if (getenv("FP_SHOT_MAX_N")) g_shot_max = atoi(getenv("FP_SHOT_MAX_N"));
    if (getenv("FP_SHOT_DIV")) g_shot_div = atoi(getenv("FP_SHOT_DIV"));
    if (getenv("FP_SHOT_EVERY")) g_shot_every = atoi(getenv("FP_SHOT_EVERY"));
    if (getenv("FP_SHOT_SLOW_AFTER")) g_slow_after = atoi(getenv("FP_SHOT_SLOW_AFTER"));
    if (getenv("FP_SHOT_SLOW_EVERY")) g_slow_every = atoi(getenv("FP_SHOT_SLOW_EVERY"));
    if (getenv("FP_SHOT_FULL")) {
        char *dup = strdup(getenv("FP_SHOT_FULL")), *save = NULL;
        for (char *tok = strtok_r(dup, ",", &save); tok && g_nfull < 64; tok = strtok_r(NULL, ",", &save)) g_full[g_nfull++] = atoi(tok);
        free(dup);
    }
    if (g_shotdir) mkdir(g_shotdir, 0755);
    g_ring = (struct ev *)calloc(RING, sizeof(struct ev));
    if (g_log && g_ring) {
        pthread_t th;
        pthread_create(&th, NULL, flusher, NULL);
        pthread_detach(th);
    }
}

typedef unsigned int (*eglQuerySurface_t)(void *, void *, int, int *);
typedef void *(*eglGetCurrentContext_t)(void);
typedef void (*glReadPixels_t)(int, int, int, int, unsigned, unsigned, void *);
typedef void (*glPixelStorei_t)(unsigned, int);

static int take_picture(void *dpy, void *surf, int full, char *name_out, size_t plen) {
    static eglQuerySurface_t q;
    static eglGetCurrentContext_t cur;
    static glReadPixels_t rp;
    static glPixelStorei_t ps;
    if (!q) q = (eglQuerySurface_t)dlsym(RTLD_DEFAULT, "eglQuerySurface");
    if (!cur) cur = (eglGetCurrentContext_t)dlsym(RTLD_DEFAULT, "eglGetCurrentContext");
    if (!rp) rp = (glReadPixels_t)dlsym(RTLD_DEFAULT, "glReadPixels");
    if (!ps) ps = (glPixelStorei_t)dlsym(RTLD_DEFAULT, "glPixelStorei");
    if (!q || !cur || !rp || !cur()) return -1;
    int w = 0, h = 0;
    q(dpy, surf, 0x3057 /* EGL_WIDTH */, &w);
    q(dpy, surf, 0x3056 /* EGL_HEIGHT */, &h);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return -1;
    uint8_t *px = (uint8_t *)malloc((size_t)w * h * 4);
    if (!px) return -1;
    if (ps) ps(0x0D05 /* GL_PACK_ALIGNMENT */, 1);
    rp(0, 0, w, h, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, px);
    int d = full ? 1 : (g_shot_div > 0 ? g_shot_div : 4);
    int ow = w / d, oh = h / d;
    char path[400];
    snprintf(name_out, plen, "f%06d%s.ppm", g_shot_n, full ? "F" : "");
    snprintf(path, sizeof path, "%s/%s", g_shotdir, name_out);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", ow, oh);
        uint8_t *row = (uint8_t *)malloc((size_t)ow * 3);
        for (int y = 0; y < oh; ++y) {
            for (int x = 0; x < ow; ++x) {
                unsigned r = 0, g = 0, b = 0;
                for (int dy = 0; dy < d; ++dy)
                    for (int dx = 0; dx < d; ++dx) {
                        /* top-down source row t = y*d + dy; the GL origin is bottom-left */
                        const uint8_t *p = px + ((size_t)(h - 1 - (y * d + dy)) * w + (size_t)(x * d + dx)) * 4;
                        r += p[0]; g += p[1]; b += p[2];
                    }
                row[x * 3 + 0] = (uint8_t)(r / (d * d));
                row[x * 3 + 1] = (uint8_t)(g / (d * d));
                row[x * 3 + 2] = (uint8_t)(b / (d * d));
            }
            fwrite(row, 1, (size_t)ow * 3, f);
        }
        free(row);
        fclose(f);
    }
    free(px);
    return 0;
}

/* The game assigns ALYield_ when its fiber system starts (after the first swap), so the check is repeated on every swap. */
static void try_hook_yield(void) {
    if (!g_want_yield) return;
    void (*cur)(void) = *g_yield_ptr;
    if (cur && cur != yield_wrap) {
        g_yield_real = cur;
        *g_yield_ptr = yield_wrap;
    }
}

unsigned int eglSwapBuffers(void *dpy, void *surface) {
    static unsigned int (*real)(void *, void *);
    if (!real) real = (unsigned int (*)(void *, void *))dlsym(RTLD_NEXT, "eglSwapBuffers");
    try_hook_yield();
    if (armed() && g_ring) {
        char name[32] = "";
        if (g_shotdir) {
            int qualifies = 1;
            if (g_shot_addr) qualifies = *(volatile int32_t *)(uintptr_t)g_shot_addr >= g_shot_min;
            const int every = (g_slow_after > 0 && g_shot_n >= g_slow_after && g_slow_every > 0) ? g_slow_every : (g_shot_every > 0 ? g_shot_every : 1);
            if (qualifies && (g_shot_max == 0 || g_shot_n < g_shot_max) && (g_shot_q++ % every) == 0) {
                int full = 0;
                for (int i = 0; i < g_nfull; ++i) if (g_full[i] == g_shot_n) full = 1;
                if (take_picture(dpy, surface, full, name, sizeof name) == 0) g_shot_n++;
                else name[0] = 0;
            }
        }
        claim('S', 0, 0, name[0] ? name : NULL);
        g_swap++;
    }
    return real ? real(dpy, surface) : 0;
}
