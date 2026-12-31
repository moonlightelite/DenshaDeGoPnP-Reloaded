// mac_segv.c - DYLD_INSERT_LIBRARIES crash reporter for the Mac lane (no debugger / no crash-report round trip).
// On SIGSEGV/SIGBUS/SIGABRT/SIGILL it prints the signal, the fault address, pc/sp and a backtrace with symbol+offset
// to stderr, then re-raises. Build:  clang -arch x86_64 -dynamiclib -o libmacsegv.dylib mac_segv.c
// Use:  DYLD_INSERT_LIBRARIES=.../libmacsegv.dylib ./dgf ...   (the lane's mac_ab.sh does this with MAC_SEGV=1).
#include <dlfcn.h>
#include <execinfo.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ucontext.h>
#include <unistd.h>

static void handler(int sig, siginfo_t* si, void* uc_) {
    char buf[512];
    ucontext_t* uc = (ucontext_t*)uc_;
    int n = snprintf(buf, sizeof buf, "\n[macsegv] signal %d code %d fault addr %p\n", sig, si->si_code, si->si_addr);
    (void)!write(2, buf, n);
#if defined(__x86_64__)
    n = snprintf(buf, sizeof buf, "[macsegv] pc=%p sp=%p\n", (void*)uc->uc_mcontext->__ss.__rip,
                 (void*)uc->uc_mcontext->__ss.__rsp);
    (void)!write(2, buf, n);
#elif defined(__aarch64__)
    n = snprintf(buf, sizeof buf, "[macsegv] pc=%p sp=%p\n", (void*)uc->uc_mcontext->__ss.__pc,
                 (void*)uc->uc_mcontext->__ss.__sp);
    (void)!write(2, buf, n);
#endif
    void* frames[64];
    int cnt = backtrace(frames, 64);
    for (int i = 0; i < cnt; i++) {
        Dl_info di;
        if (dladdr(frames[i], &di) && di.dli_fname) {
            n = snprintf(buf, sizeof buf, "[macsegv] #%d %p %s+0x%lx (%s)\n", i, frames[i],
                         di.dli_sname ? di.dli_sname : "?",
                         (unsigned long)((char*)frames[i] - (char*)(di.dli_saddr ? di.dli_saddr : di.dli_fbase)),
                         di.dli_fname);
        } else {
            n = snprintf(buf, sizeof buf, "[macsegv] #%d %p\n", i, frames[i]);
        }
        (void)!write(2, buf, n);
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

__attribute__((constructor)) static void install(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = handler;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
}
