// rand_log.c - LD_PRELOAD logger of every libc rand() / srand() call of the ORIGINAL game (menu RNG reconstruction, 2026-11-05).
//
// The original never seeds libc (initRand 0x1b1c90 has no caller; SW2001_verify 0x402bc0, the only srand caller, is patched to `movs r0,#1; bx lr` in the shipped
// binary), so rand() is glibc's default seed-1 stream (1804289383, 846930886, ...): the menu photograph (procAutoBgPic 0x1a9290: getRand(4) = rand() % 4), the
// BgWord glyph spawns (procBgWord 0x1aa928), the title's moviecnt (initTitle 0x1f1660), the list opens' arrow jitter (_putmenuopen0 0x21ed78) and every other
// getRand draw from ONE stream, so a draw's index and its call site tell what consumed it. This logger writes one line per call to $RANDLOG_OUT:
//
//   <n> <rv> <sys> <tm> <tmc> <mgid> <subp> <f28> <bgw> <bgc> <lr> <val>
//
//   n    draw index (0 based)         rv   rand() result            sys  _SysCount 0x6f05a8 (the motherTask logic tick)
//   tm   title manager state 0x6dcba8 tmc  title counter 0x6dcbb4    mgid MENUGID 0x616910       subp SubProc 0x6dcb64
//   f28  menuwk field_28 0x6f2b30     bgw  bgwordman state 0x6ce4e8 bgc  bgwordman counter 0x6ce4ec
//   lr   the caller's return address (Thumb bit set); then up to three more return addresses of the call chain (backtrace(): libgcc unwinds the
//        main executable through its .ARM.exidx), 0x0 where the chain ends. rand() called through getRand 0x1b1c94 shows an lr inside getRand and the
//        getRand caller as the second address.
//
// Build (armhf, on the RPi5):  gcc -O2 -Wall -funwind-tables -fvisibility=hidden -shared -fPIC -o rand_log.so rand_log.c -ldl
// Use:   LD_PRELOAD=/path/rand_log.so RANDLOG_OUT=/path/rand.log   (only active in a process whose executable is called "dgf")
#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int (*real_rand)(void);
static void (*real_srand)(unsigned);
static long (*real_random)(void);
static void (*real_srandom)(unsigned);
static int g_words = 1;   // RANDLOG_NOWORDS=1: skip the reads of the game words (a test program has no such addresses)
static int g_fd = -2;
static unsigned g_n;

static int active(void) {
    if (g_fd == -2) {
        char exe[256];
        ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
        const char* out = getenv("RANDLOG_OUT");
        g_fd = -1;
        if (k > 0 && out) {
            exe[k] = 0;
            const char* base = strrchr(exe, '/');
            base = base ? base + 1 : exe;
            if (strcmp(base, "dgf") == 0) g_fd = open(out, O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (getenv("RANDLOG_NOWORDS")) g_words = 0;
        }
    }
    return g_fd >= 0;
}

static int rd(unsigned a) {
    return g_words ? *(volatile int*)(uintptr_t)a : 0;
}

static __attribute__((noinline)) void logline(const char* kind, void* lr, int rv, unsigned val) {
    char b[320];
    void* bt[7] = {0, 0, 0, 0, 0, 0, 0};
    int nb = backtrace(bt, 7);
    (void)nb;
    // bt[0] = logline, bt[1] = rand / srand (this preload), bt[2] = the lr, bt[3..5] = the chain above it
    int n = snprintf(b, sizeof b, "%s %u %d %d %d %d 0x%x %d %d %d %d 0x%x 0x%x 0x%x 0x%x %u\n", kind, g_n, rv, rd(0x6f05a8), rd(0x6dcba8), rd(0x6dcbb4),
                     (unsigned)rd(0x616910), rd(0x6dcb64), rd(0x6f2b30), rd(0x6ce4e8), rd(0x6ce4ec), (unsigned)(uintptr_t)lr, (unsigned)(uintptr_t)bt[3],
                     (unsigned)(uintptr_t)bt[4], (unsigned)(uintptr_t)bt[5], val);
    if (write(g_fd, b, n) < 0) {}
}

__attribute__((visibility("default"))) int rand(void) {
    if (!real_rand) real_rand = (int (*)(void))dlsym(RTLD_NEXT, "rand");
    int v = real_rand();
    if (active()) {
        logline("R", __builtin_return_address(0), v, 0);
        ++g_n;
    }
    return v;
}

__attribute__((visibility("default"))) void srand(unsigned s) {
    if (!real_srand) real_srand = (void (*)(unsigned))dlsym(RTLD_NEXT, "srand");
    if (active()) logline("S", __builtin_return_address(0), 0, s);
    real_srand(s);
}

// random() / srandom() share rand()'s state in glibc (rand() is __random()): a library that calls them directly moves the stream without a rand() line, so
// they are logged too (kind M / T; the value column of M is the random() result, so rand_analyze.py's pos column shows any gap in the stream)
__attribute__((visibility("default"))) long random(void) {
    if (!real_random) real_random = (long (*)(void))dlsym(RTLD_NEXT, "random");
    long v = real_random();
    if (active()) {
        logline("M", __builtin_return_address(0), (int)v, 0);
        ++g_n;
    }
    return v;
}

__attribute__((visibility("default"))) void srandom(unsigned s) {
    if (!real_srandom) real_srandom = (void (*)(unsigned))dlsym(RTLD_NEXT, "srandom");
    if (active()) logline("T", __builtin_return_address(0), 0, s);
    real_srandom(s);
}
