/* alspy.c - LD_PRELOAD logger for the ORIGINAL game's OpenAL calls (RPi5, native armhf): one text line per sound event.
 *
 *   arm-linux-gnueabihf-gcc -O1 -fPIC -shared -U_FILE_OFFSET_BITS -U_TIME_BITS -o libalspy.so tools/lane/alspy.c -ldl -lpthread
 *   LD_PRELOAD=/path/libalspy.so ALSPY_LOG=/path/alspy.log ALSOFT_DRIVERS=null ./dgf ...
 *
 * The original plays its sound effects through OpenAL Soft (libopenal.so.1): DALPlaySound (0x20ab60) opens the .asn asset, decodes it,
 * alBufferData's it and alSourcePlay's a source; the volume is alSourcef(AL_GAIN), the pan alSource3f(AL_POSITION). This shim forwards
 * every call and logs, with CLOCK_MONOTONIC seconds since the first call:
 *
 *   t=12.345 open  file=Data/Se0031.asn
 *   t=12.350 buf   buf=3 bytes=94208 freq=22050 fmt=0x1103 file=Se0031.asn
 *   t=12.351 gain  src=7 v=0.000
 *   t=12.351 play  src=7 buf=3 gain=0.000 pitch=1.000 loop=1 file=Se0031.asn
 *   t=14.200 stop  src=7
 *
 * tools/lane/audio_timeline.py reads the same lines (it keys on `play`/`stop`/`gain`/`pitch`); the log is the original's event list that
 * the implementation's DGF_AUDIO_LOG=2 list (tools/lane/audio_timeline.py) is compared with.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef unsigned int ALuint;
typedef int ALint;
typedef int ALsizei;
typedef int ALenum;
typedef float ALfloat;
typedef void ALvoid;

#define AL_PITCH 0x1003
#define AL_POSITION 0x1004
#define AL_LOOPING 0x1007
#define AL_BUFFER 0x1009
#define AL_GAIN 0x100A

#define NSRC 1024
typedef struct { ALuint buf; float gain, pitch, px; int loop; int queued; } Src;
typedef struct { int bytes, freq; ALenum fmt; char file[64]; } Buf;
static Src g_src[NSRC];
static Buf g_buf[NSRC];
static FILE* g_log;
static struct timespec g_t0, g_t0r;   /* g_t0r: the same instant on CLOCK_REALTIME, logged once so other logs (memory probes) can be aligned */
static int g_t0set;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static char g_lastAsn[64];

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (!g_t0set) { g_t0 = t; clock_gettime(CLOCK_REALTIME, &g_t0r); g_t0set = 1; }
    return (double)(t.tv_sec - g_t0.tv_sec) + (double)(t.tv_nsec - g_t0.tv_nsec) * 1e-9;
}
static void logf_(const char* fmt, ...) {
    va_list ap;
    if (!g_log) {
        const char* p = getenv("ALSPY_LOG");
        g_log = p ? fopen(p, "w") : stderr;
        if (!g_log) g_log = stderr;
        fprintf(g_log, "# epoch0 %ld.%03ld\n", (long)g_t0r.tv_sec, (long)(g_t0r.tv_nsec / 1000000));
    }
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}
#define NEXT(ret, name, args) static ret(*real)args; if (!real) real = (ret(*)args)dlsym(RTLD_NEXT, name)

static void noteFile(const char* path) {
    const char* base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (strstr(path, ".asn") || strstr(path, ".wav") || strstr(path, ".dat")) {
        pthread_mutex_lock(&g_mu);
        if (strstr(path, ".asn") || strstr(path, ".wav")) {
            strncpy(g_lastAsn, base, sizeof g_lastAsn - 1);
            g_lastAsn[sizeof g_lastAsn - 1] = 0;
        }
        logf_("t=%.3f open  file=%s", now(), path);
        pthread_mutex_unlock(&g_mu);
    }
}
int open(const char* path, int flags, ...) {
    NEXT(int, "open", (const char*, int, ...));
    mode_t m = 0;
    if (flags & O_CREAT) { va_list ap; va_start(ap, flags); m = va_arg(ap, mode_t); va_end(ap); }
    if (path) noteFile(path);
    return real(path, flags, m);
}
int open64(const char* path, int flags, ...) {
    NEXT(int, "open64", (const char*, int, ...));
    mode_t m = 0;
    if (flags & O_CREAT) { va_list ap; va_start(ap, flags); m = va_arg(ap, mode_t); va_end(ap); }
    if (path) noteFile(path);
    return real(path, flags, m);
}
FILE* fopen(const char* path, const char* mode) {
    NEXT(FILE*, "fopen", (const char*, const char*));
    if (path) noteFile(path);
    return real(path, mode);
}
FILE* fopen64(const char* path, const char* mode) {
    NEXT(FILE*, "fopen64", (const char*, const char*));
    if (path) noteFile(path);
    return real(path, mode);
}

void alBufferData(ALuint buffer, ALenum format, const ALvoid* data, ALsizei size, ALsizei freq) {
    NEXT(void, "alBufferData", (ALuint, ALenum, const ALvoid*, ALsizei, ALsizei));
    pthread_mutex_lock(&g_mu);
    Buf* b = &g_buf[buffer % NSRC];
    b->bytes = size; b->freq = freq; b->fmt = format;
    strncpy(b->file, g_lastAsn, sizeof b->file - 1);
    logf_("t=%.3f buf   buf=%u bytes=%d freq=%d fmt=0x%x file=%s", now(), buffer, size, freq, format, g_lastAsn);
    pthread_mutex_unlock(&g_mu);
    real(buffer, format, data, size, freq);
}
void alSourcei(ALuint src, ALenum param, ALint value) {
    NEXT(void, "alSourcei", (ALuint, ALenum, ALint));
    pthread_mutex_lock(&g_mu);
    Src* s = &g_src[src % NSRC];
    if (param == AL_BUFFER) { s->buf = (ALuint)value; s->queued = 0; }
    else if (param == AL_LOOPING) s->loop = value;
    pthread_mutex_unlock(&g_mu);
    real(src, param, value);
}
void alSourcef(ALuint src, ALenum param, ALfloat value) {
    NEXT(void, "alSourcef", (ALuint, ALenum, ALfloat));
    pthread_mutex_lock(&g_mu);
    Src* s = &g_src[src % NSRC];
    if (param == AL_GAIN) { s->gain = value; logf_("t=%.3f gain  src=%u v=%.4f", now(), src, value); }
    else if (param == AL_PITCH) { s->pitch = value; logf_("t=%.3f pitch src=%u v=%.4f", now(), src, value); }
    pthread_mutex_unlock(&g_mu);
    real(src, param, value);
}
void alSource3f(ALuint src, ALenum param, ALfloat a, ALfloat b, ALfloat c) {
    NEXT(void, "alSource3f", (ALuint, ALenum, ALfloat, ALfloat, ALfloat));
    if (param == AL_POSITION) {
        pthread_mutex_lock(&g_mu);
        g_src[src % NSRC].px = a;
        logf_("t=%.3f pan   src=%u x=%.3f", now(), src, a);
        pthread_mutex_unlock(&g_mu);
    }
    real(src, param, a, b, c);
}
void alBufferiv(ALuint buffer, ALenum param, const ALint* values) {
    NEXT(void, "alBufferiv", (ALuint, ALenum, const ALint*));
    pthread_mutex_lock(&g_mu);
    logf_("t=%.3f bufiv buf=%u param=0x%x v0=%d v1=%d file=%s", now(), buffer, param, values ? values[0] : 0, values ? values[1] : 0, g_buf[buffer % NSRC].file);
    pthread_mutex_unlock(&g_mu);
    real(buffer, param, values);
}
void alBufferi(ALuint buffer, ALenum param, ALint value) {
    NEXT(void, "alBufferi", (ALuint, ALenum, ALint));
    pthread_mutex_lock(&g_mu);
    logf_("t=%.3f bufi  buf=%u param=0x%x v=%d", now(), buffer, param, value);
    pthread_mutex_unlock(&g_mu);
    real(buffer, param, value);
}
void* alGetProcAddress(const char* name) {
    NEXT(void*, "alGetProcAddress", (const char*));
    pthread_mutex_lock(&g_mu);
    logf_("t=%.3f procaddr %s", now(), name ? name : "(null)");
    pthread_mutex_unlock(&g_mu);
    return real(name);
}
void alSourceQueueBuffers(ALuint src, ALsizei n, const ALuint* bufs) {
    NEXT(void, "alSourceQueueBuffers", (ALuint, ALsizei, const ALuint*));
    pthread_mutex_lock(&g_mu);
    /* a streaming source has no AL_BUFFER: its first queued buffer names the sound for the `play` lines (and `queued` counts the queue's history) */
    if (n > 0 && g_src[src % NSRC].queued == 0) g_src[src % NSRC].buf = bufs[0];
    g_src[src % NSRC].queued += n;
    if (n > 0) logf_("t=%.3f queue src=%u n=%d first=%u file=%s", now(), src, n, bufs[0], g_buf[bufs[0] % NSRC].file);
    pthread_mutex_unlock(&g_mu);
    real(src, n, bufs);
}
void alSourcePlay(ALuint src) {
    NEXT(void, "alSourcePlay", (ALuint));
    pthread_mutex_lock(&g_mu);
    Src* s = &g_src[src % NSRC];
    Buf* b = &g_buf[s->buf % NSRC];
    logf_("t=%.3f play  src=%u buf=%u gain=%.4f pitch=%.4f loop=%d queued=%d bytes=%d freq=%d file=%s", now(), src, s->buf, s->gain, s->pitch, s->loop,
          s->queued, b->bytes, b->freq, b->file);
    pthread_mutex_unlock(&g_mu);
    real(src);
}
void alSourceStop(ALuint src) {
    NEXT(void, "alSourceStop", (ALuint));
    pthread_mutex_lock(&g_mu);
    logf_("t=%.3f stop  src=%u", now(), src);
    pthread_mutex_unlock(&g_mu);
    real(src);
}
void alSourcePause(ALuint src) {
    NEXT(void, "alSourcePause", (ALuint));
    pthread_mutex_lock(&g_mu);
    logf_("t=%.3f pause src=%u", now(), src);
    pthread_mutex_unlock(&g_mu);
    real(src);
}
void alSourceRewind(ALuint src) {
    NEXT(void, "alSourceRewind", (ALuint));
    pthread_mutex_lock(&g_mu);
    logf_("t=%.3f rewind src=%u", now(), src);
    pthread_mutex_unlock(&g_mu);
    real(src);
}
