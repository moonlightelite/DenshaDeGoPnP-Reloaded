// sigprof.c - a tiny statistical profiler for the RPi5 lane (no perf/gdb session needed).
//
//   gcc -shared -fPIC -O2 -o libsigprof.so tools/lane/sigprof.c -ldl -lpthread
//   LD_PRELOAD=$PWD/libsigprof.so SIGPROF_OUT=/path/prof.txt SIGPROF_HZ=250 ./dgfimpl_xxx ...
//
// Every thread gets its own CPU-time timer (SIGEV_THREAD_ID delivery), so a sample belongs to the thread that was
// really running: threads created through pthread_create are caught by a wrapper, and a monitor thread scans
// /proc/self/task every 50 ms for the rest (the llvmpipe rasterizer threads are started by libc's thrd_create, which
// does not go through the PLT) and arms a timer on their CPU clock (clock id = (~tid << 3) | 6). The handler records the interrupted
// PC + LR + thread id in a lock-free ring. On exit, on SIGTERM and on SIGUSR2 the samples are aggregated per
// thread (comm) and per module, and the hottest PCs are printed as `module+0xoffset` (resolve offline with
// `addr2line -f -C -e <module>`), or as the dladdr symbol when the module exports it. JIT code (llvmpipe
// shaders) shows up as module "[jit]".
//
// Only processes whose name starts with SIGPROF_COMM (default "dgfimpl") start the timer, so the shim is harmless
// when it is inherited by `script`, `perl`, ... through LD_PRELOAD.
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#define MAXS (1u << 20)

typedef struct {
    uint32_t tid;
    uintptr_t pc, lr;
} Sample;

static Sample* g_samples;
static atomic_uint g_n;
static int g_started;
static int g_hz = 250;
static char g_out[512];

// One CPU-time timer per thread, delivering SIGPROF to that thread only. Idempotent per tid.
#define MAXT 512
static pid_t g_tids[MAXT];
static atomic_int g_ntids;
static pthread_mutex_t g_tid_mu = PTHREAD_MUTEX_INITIALIZER;

static void arm_tid(pid_t tid) {
    pthread_mutex_lock(&g_tid_mu);
    int n = atomic_load(&g_ntids);
    for (int i = 0; i < n; ++i)
        if (g_tids[i] == tid) { pthread_mutex_unlock(&g_tid_mu); return; }
    if (n >= MAXT) { pthread_mutex_unlock(&g_tid_mu); return; }
    g_tids[n] = tid;
    atomic_store(&g_ntids, n + 1);
    pthread_mutex_unlock(&g_tid_mu);
    struct sigevent sev;
    memset(&sev, 0, sizeof sev);
    sev.sigev_notify = SIGEV_THREAD_ID;
    sev.sigev_signo = SIGPROF;
    sev._sigev_un._tid = tid;
    timer_t t;
    const clockid_t clk = (clockid_t)(((~(unsigned)tid) << 3) | 6u);  // CPUCLOCK_PERTHREAD | CPUCLOCK_SCHED
    if (timer_create(clk, &sev, &t) != 0) return;
    struct itimerspec its;
    its.it_interval.tv_sec = 0;
    its.it_interval.tv_nsec = 1000000000L / (g_hz > 0 ? g_hz : 250);
    its.it_value = its.it_interval;
    timer_settime(t, 0, &its, NULL);
}

static void start_thread_timer(void) { arm_tid((pid_t)syscall(SYS_gettid)); }

static void scan_threads(void) {
    DIR* d = opendir("/proc/self/task");
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        const int tid = atoi(e->d_name);
        if (tid > 0) arm_tid((pid_t)tid);
    }
    closedir(d);
}

typedef struct {
    void* (*fn)(void*);
    void* arg;
} Tramp;

static void* trampoline(void* a) {
    Tramp t = *(Tramp*)a;
    free(a);
    start_thread_timer();
    return t.fn(t.arg);
}

int pthread_create(pthread_t* th, const pthread_attr_t* attr, void* (*fn)(void*), void* arg) {
    static int (*real)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
    if (!real) real = (int (*)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*))dlsym(RTLD_NEXT, "pthread_create");
    if (!g_started) return real(th, attr, fn, arg);
    Tramp* t = (Tramp*)malloc(sizeof(Tramp));
    if (!t) return real(th, attr, fn, arg);
    t->fn = fn;
    t->arg = arg;
    return real(th, attr, trampoline, t);
}

static void on_prof(int sig, siginfo_t* si, void* ctx) {
    (void)sig;
    (void)si;
    const ucontext_t* uc = (const ucontext_t*)ctx;
    const unsigned i = atomic_fetch_add(&g_n, 1);
    if (i >= MAXS) return;
#if defined(__arm__)
    g_samples[i].pc = uc->uc_mcontext.arm_pc;
    g_samples[i].lr = uc->uc_mcontext.arm_lr;
#elif defined(__aarch64__)
    g_samples[i].pc = uc->uc_mcontext.pc;
    g_samples[i].lr = uc->uc_mcontext.regs[30];
#elif defined(__x86_64__)
    g_samples[i].pc = uc->uc_mcontext.gregs[REG_RIP];
    g_samples[i].lr = 0;
#else
    g_samples[i].pc = 0;
    g_samples[i].lr = 0;
#endif
    g_samples[i].tid = (uint32_t)syscall(SYS_gettid);
}

typedef struct {
    char key[160];
    unsigned n;
} Bin;

static int bin_find(Bin* bins, int* nb, const char* key) {
    for (int i = 0; i < *nb; ++i)
        if (strcmp(bins[i].key, key) == 0) return i;
    if (*nb >= 4096) return -1;
    strncpy(bins[*nb].key, key, sizeof bins[*nb].key - 1);
    bins[*nb].key[sizeof bins[*nb].key - 1] = 0;
    bins[*nb].n = 0;
    return (*nb)++;
}

static int cmp_bin(const void* a, const void* b) {
    return (int)((const Bin*)b)->n - (int)((const Bin*)a)->n;
}

static void describe(uintptr_t pc, char* out, size_t cap, char* mod, size_t modcap) {
    Dl_info info;
    if (pc && dladdr((void*)pc, &info) && info.dli_fname) {
        const char* base = strrchr(info.dli_fname, '/');
        base = base ? base + 1 : info.dli_fname;
        snprintf(mod, modcap, "%s", base);
        if (info.dli_sname)
            snprintf(out, cap, "%s:%s+0x%lx", base, info.dli_sname, (unsigned long)(pc - (uintptr_t)info.dli_saddr));
        else
            snprintf(out, cap, "%s+0x%lx", base, (unsigned long)(pc - (uintptr_t)info.dli_fbase));
    } else {
        snprintf(mod, modcap, "[jit]");
        snprintf(out, cap, "[jit]");
    }
}

static void thread_name(uint32_t tid, char* out, size_t cap) {
    char path[64];
    snprintf(path, sizeof path, "/proc/self/task/%u/comm", tid);
    FILE* f = fopen(path, "r");
    out[0] = 0;
    if (f) {
        if (fgets(out, (int)cap, f)) out[strcspn(out, "\n")] = 0;
        fclose(f);
    }
    if (!out[0]) snprintf(out, cap, "tid%u", tid);
}

static void dump(void) {
    unsigned n = atomic_load(&g_n);
    if (n > MAXS) n = MAXS;
    FILE* f = g_out[0] ? fopen(g_out, "w") : stderr;
    if (!f) f = stderr;
    fprintf(f, "# sigprof: %u samples\n", n);
    // per-thread totals; thread ids -> names; then the top PCs and modules per thread group
    static Bin thr[256], mods[4096], pcs[4096];
    int nthr = 0, nmod = 0, npc = 0;
    // pass 1: per thread
    for (unsigned i = 0; i < n; ++i) {
        char nm[64], key[160];
        thread_name(g_samples[i].tid, nm, sizeof nm);
        snprintf(key, sizeof key, "%s/%u", nm, g_samples[i].tid);
        int b = bin_find(thr, &nthr, key);
        if (b >= 0) thr[b].n++;
    }
    qsort(thr, (size_t)nthr, sizeof(Bin), cmp_bin);
    fprintf(f, "## samples per thread\n");
    for (int i = 0; i < nthr; ++i) fprintf(f, "%6u %5.1f%%  %s\n", thr[i].n, 100.0 * thr[i].n / (n ? n : 1), thr[i].key);
    // pass 2: modules and hottest PCs, per thread name (without tid)
    for (int t = 0; t < nthr && t < 12; ++t) {
        char want[160];
        snprintf(want, sizeof want, "%s", thr[t].key);
        unsigned tid = (unsigned)atoi(strrchr(want, '/') + 1);
        nmod = npc = 0;
        unsigned tot = 0;
        for (unsigned i = 0; i < n; ++i) {
            if (g_samples[i].tid != tid) continue;
            char d[160], m[160];
            describe(g_samples[i].pc, d, sizeof d, m, sizeof m);
            int b = bin_find(mods, &nmod, m);
            if (b >= 0) mods[b].n++;
            b = bin_find(pcs, &npc, d);
            if (b >= 0) pcs[b].n++;
            tot++;
        }
        qsort(mods, (size_t)nmod, sizeof(Bin), cmp_bin);
        qsort(pcs, (size_t)npc, sizeof(Bin), cmp_bin);
        fprintf(f, "## thread %s: %u samples; modules:\n", thr[t].key, tot);
        for (int i = 0; i < nmod && i < 8; ++i) fprintf(f, "  %6u %5.1f%%  %s\n", mods[i].n, 100.0 * mods[i].n / (tot ? tot : 1), mods[i].key);
        fprintf(f, "## thread %s: hottest PCs:\n", thr[t].key);
        for (int i = 0; i < npc && i < 18; ++i) fprintf(f, "  %6u %5.1f%%  %s\n", pcs[i].n, 100.0 * pcs[i].n / (tot ? tot : 1), pcs[i].key);
    }
    if (f != stderr) fclose(f);
}

// The dump allocates and prints, so it must not run inside a signal handler (it could interrupt malloc in the game
// and deadlock): the handlers only post a semaphore, a dedicated thread does the work.
static sem_t g_dump_sem;
static volatile int g_term;

static void on_usr2(int sig) {
    (void)sig;
    sem_post(&g_dump_sem);
}

static void on_term(int sig) {
    (void)sig;
    g_term = 1;
    sem_post(&g_dump_sem);
}

static void* dumper(void* arg) {
    (void)arg;
    for (;;) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 50 * 1000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec += 1; ts.tv_nsec -= 1000000000L; }
        if (sem_timedwait(&g_dump_sem, &ts) != 0) {
            if (g_started) scan_threads();  // arm the timers of threads the pthread_create wrapper did not see
            continue;
        }
        dump();
        if (g_term) _exit(0);
    }
    return NULL;
}

__attribute__((constructor)) static void sigprof_init(void) {
    const char* comm_want = getenv("SIGPROF_COMM");
    if (!comm_want) comm_want = "dgfimpl";
    char comm[32] = {0};
    FILE* f = fopen("/proc/self/comm", "r");
    if (f) {
        if (fgets(comm, sizeof comm, f)) comm[strcspn(comm, "\n")] = 0;
        fclose(f);
    }
    if (strncmp(comm, comm_want, strlen(comm_want)) != 0) return;
    const char* out = getenv("SIGPROF_OUT");
    if (out) snprintf(g_out, sizeof g_out, "%s", out);
    g_samples = (Sample*)calloc(MAXS, sizeof(Sample));
    if (!g_samples) return;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_prof;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, NULL);
    sem_init(&g_dump_sem, 0, 0);
    {
        pthread_t t;
        pthread_create(&t, NULL, dumper, NULL);  // g_started is still 0: no timer for the dumper thread
        pthread_detach(t);
    }
    signal(SIGUSR2, on_usr2);
    signal(SIGTERM, on_term);
    atexit(dump);
    g_hz = getenv("SIGPROF_HZ") ? atoi(getenv("SIGPROF_HZ")) : 250;
    g_started = 1;
    start_thread_timer();  // the main thread; the others start theirs in the pthread_create trampoline
}
