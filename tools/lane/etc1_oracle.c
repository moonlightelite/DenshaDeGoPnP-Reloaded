/* etc1_oracle.c -- LD_PRELOAD helper (armhf, built and run on the RPi5 lane) that calls the ORIGINAL binary's own ETC1 block compressors
 * (ALImageHandlerETC.cpp: compressBlockDiffFlip{Average,Combined,Fast,Medium,Slow}[Perceptual]) on blocks read from a file, writes their
 * two code words and exits before the game's main() runs.  Dev-time ground truth for tools/pc_assets/aar/etc1.c.
 *
 *   ETC1_ORACLE_IN   file: u32 mode, u32 nblocks, then nblocks x 64 bytes (a 4x4 RGBA block, row-major, the layout CompressMain gives
 *                    the compressors: 4 bytes per pixel, channels 0..2 read as r g b)
 *   ETC1_ORACLE_OUT  file: nblocks x (u32 compressed1, u32 compressed2)   (host order = the words CompressMain byte-swaps into the stream)
 *   ETC1_ORACLE_THREADS  worker threads (default 1)
 * mode = function (0 Average, 1 Combined, 2 Fast, 3 Medium, 4 Slow) + 8 for the Perceptual variant.
 * Build: gcc -O2 -shared -fPIC -o etc1_oracle.so etc1_oracle.c -lpthread
 * Run:   LD_PRELOAD=./etc1_oracle.so ETC1_ORACLE_IN=.. ETC1_ORACLE_OUT=.. ./<copy of the original executable, not named dgf>
 * The addresses are those of the Ghidra / Binary Ninja analysis of the shipped (non-PIE, Thumb-2) executable; the compressors are pure
 * functions of the 4x4 block (no globals), so calling them from a constructor before main() is safe.  The original executable is run
 * under the lane's /tmp/dgf_rpi5_orig.lock (it never reaches its main()). */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void (*fn7_t)(uint8_t *, int, int, int, int, uint32_t *, uint32_t *);
typedef void (*fnfast_t)(uint8_t *, uint8_t *, int, int, int, int, uint32_t *, uint32_t *);

static const uint32_t ADDR[16] = {
    0x3c376c, 0x3c5e7c, 0x3c6c38, 0x3c9c20, 0x3cb8bc, 0, 0, 0,   /* plain: Average Combined Fast Medium Slow */
    0x3c7084, 0x3c8908, 0x3c978c, 0x3cd368, 0x3cf138, 0, 0, 0};  /* perceptual */

static uint8_t *g_in;
static uint32_t *g_out;
static int g_mode, g_n, g_next, g_threads = 1;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;

static void *worker(void *arg) {
    (void)arg;
    uintptr_t fa = (uintptr_t)ADDR[g_mode] | 1u; /* Thumb */
    for (;;) {
        pthread_mutex_lock(&g_mu);
        int b0 = g_next;
        g_next += 64;
        pthread_mutex_unlock(&g_mu);
        if (b0 >= g_n) break;
        int b1 = b0 + 64 < g_n ? b0 + 64 : g_n;
        for (int b = b0; b < b1; b++) {
            uint8_t blk[64], dec[64];
            memcpy(blk, g_in + (size_t)b * 64, 64);
            memset(dec, 0, sizeof dec);
            uint32_t c1 = 0, c2 = 0;
            if ((g_mode & 7) == 2) ((fnfast_t)fa)(blk, dec, 4, 4, 0, 0, &c1, &c2);
            else ((fn7_t)fa)(blk, 4, 4, 0, 0, &c1, &c2);
            g_out[2 * b] = c1;
            g_out[2 * b + 1] = c2;
        }
    }
    return NULL;
}

__attribute__((constructor)) static void oracle_main(void) {
    const char *in = getenv("ETC1_ORACLE_IN"), *out = getenv("ETC1_ORACLE_OUT");
    if (!in || !out) return;
    FILE *f = fopen(in, "rb");
    if (!f) { perror("etc1_oracle: open in"); _exit(2); }
    uint32_t hdr[2];
    if (fread(hdr, 4, 2, f) != 2) _exit(2);
    g_mode = (int)hdr[0];
    g_n = (int)hdr[1];
    if (g_mode < 0 || g_mode > 15 || !ADDR[g_mode]) { fprintf(stderr, "etc1_oracle: bad mode %d\n", g_mode); _exit(2); }
    g_in = malloc((size_t)g_n * 64);
    g_out = calloc((size_t)g_n * 2, 4);
    if (fread(g_in, 64, (size_t)g_n, f) != (size_t)g_n) { fprintf(stderr, "etc1_oracle: short input\n"); _exit(2); }
    fclose(f);
    const char *t = getenv("ETC1_ORACLE_THREADS");
    if (t) g_threads = atoi(t) > 0 ? atoi(t) : 1;
    pthread_t th[16];
    if (g_threads > 16) g_threads = 16;
    for (int i = 0; i < g_threads; i++) pthread_create(&th[i], NULL, worker, NULL);
    for (int i = 0; i < g_threads; i++) pthread_join(th[i], NULL);
    FILE *o = fopen(out, "wb");
    if (!o) { perror("etc1_oracle: open out"); _exit(2); }
    fwrite(g_out, 8, (size_t)g_n, o);
    fclose(o);
    fprintf(stderr, "etc1_oracle: mode %d, %d blocks done\n", g_mode, g_n);
    _exit(0);
}
