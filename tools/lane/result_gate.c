// result_gate.c - LD_PRELOAD frame gate for the ORIGINAL game's result ("Get Credit") screen captures.
//
// WHY TWO HOOKS. The original is a three-stage pipeline (ALSystemImpGLES::Process 0x3852dc, called once per frame by the game loop):
//   1. logic thread: SyncFrame 0x226c1c decides how many UpdateAll steps this frame runs (the game's own update, procGameResult & co.;
//      normally 1, up to 5 when the frame is late: the engine catches up), then ALSceneImp::ProcessAll and ALMaterialImp::BeginProcess
//      0x2a6d78, then it posts the AL draw thread;
//   2. AL draw thread (ALSystemImpGLES::DrawThreadFunc 0x3855d0): ALScreenList::DrawAll turns the scene lists into GL command packets and
//      ends with ALDrawPacketGLES::SwapBuffer 0x3934b8, which appends the command 0x3a to the packet ring;
//   3. GL thread (ALDrawPacketGLES::DrawThreadFunc 0x3942f0): executes the packets; command 0x3a is the eglSwapBuffers call.
// Counters read at the swap would belong to a logic frame that is already further on (stage 1 runs concurrently with stages 2 and 3),
// and counters read in stage 2 race with the next frame's update steps. So the snapshot is taken in stage 1:
//
//   logic hook (patched into the entry of ALMaterialImp::BeginProcess 0x2a6d78, a thunk that the frame calls exactly once, after all
//     update steps and before the draw thread is posted; installed by the library constructor, the way the dgf-port shim patches
//     getMenuKey): snapshots the result-screen words (and the five row sprite-move structs) into ring[L], computes the DRAW-TIME label of
//     that frame, applies the seed (once, at the first frame end after menu_topneeds[0] became 1 while the screen is not up, so the seed
//     always lands before initGameResult 0x1fc758 reads it) and, with "sync1" in the plan, forces ONE update step per frame (see below).
//   swap hook (eglSwapBuffers, GL thread): after the real swap returned, pops ring[idx] (idx = swaps so far minus swaps that had no logic
//     frame), logs it, evaluates the stop rules of the plan file against that snapshot and on a match writes $RGATE_DIR/stop.cur (the
//     snapshot, not the live memory) and stops the whole process with SIGSTOP (RGATE_MODE=stop, default; the driver reads memory twice,
//     takes the scrot, copies the GL tracer ring files and sends SIGCONT to exactly that pid) or blocks the GL thread until
//     $RGATE_DIR/go appears (RGATE_MODE=block).
//   The picture on the X server and the snapshot of a stop therefore belong to the same logic frame (every Process() call posts exactly
//   one AL draw pass, which ends in exactly one 0x3a, i.e. one swap: the sequences are 1:1; "# extra swap" / DESYNC lines in stamps.log
//   report any violation). If the patch cannot be installed (bytes differ) the swap hook snapshots at swap time instead (approximate,
//   "hook=0" in stamps.log).
// sync1: SyncFrame returns 1 (no frame limiter, no catch-up) when ALSystem::_Imp->+0x438 (the target frame rate) is 0; with "sync1 1" the
//   hook writes 0 there every frame. The game then runs exactly one update step per rendered frame, so every counter value is shown on
//   exactly one picture (without it a late frame runs up to 5 steps and the picture shows the state after the last one). Game time is
//   then slower than real time; the pictures are the same as at the cabinet's fixed 60 Hz.
// Nothing is done in a process whose executable is not called "dgf" and nothing without RGATE_DIR.
//
// CRASH NOTE (2026-10-21). The natural "No" path (game over -> Get Credit) of the original under the dgf-port + Mesa llvmpipe dies with SIGSEGV
// in ~2 of 3 runs on the loaded RPi5, at the first frames of the menu open (mainMapMode 5, menu_topneeds[0] == 1). The core dump
// (local/research/result_screen_original_evidence_2026-10-20.md) shows the faulting thread is a llvmpipe rasteriser thread executing JIT-compiled
// fragment code (vld1.8 from an address near a texture base): the game deletes the 3D map's textures while the software rasteriser is still
// sampling them. "finish 1" makes the GL thread wait for the rasteriser after every swap, so nothing is deleted under a frame in flight.
//
// DRAW-TIME LABEL. procGameResult 0x1fceb4 draws with the counter value it started with and increments it at the end of the same call,
// so the snapshot of a logic frame (taken at its end) is one step ahead of its picture. The draw-time state of logic frame L is the
// snapshot of frame L-1 (dr_rp, dr_cnt), with one exception, the very first frame of the screen (initGameResult + inGameResult +
// procGameResult run in one frame: its snapshot is state 2 cnt 1, its draw-time state is state 2 cnt 0). A frame whose cnt did not step
// by exactly 1 since the previous frame (skip != 0: a catch-up burst of logic frames, or a frame without logic) has an unreliable label
// and never fires a state rule.
//
// Plan file ($RGATE_DIR/plan.txt, re-read whenever its size or mtime changes; a rule whose tag was already fired stays fired):
//   mode stop|block
//   sync1 <0|1>                             force one update step per frame (see above)
//   finish <0|1>                            glFinish() in the GL thread after every swap (see the CRASH note)
//   drain <0|1>                             bounded pipeline: after the draw thread was posted the logic thread waits (<= 3 s) until the PREVIOUS
//                                           frame is on screen (a second hook, ALTextureImp::Process 0x29a260). The engine hands a frame's packets to
//                                           the GL thread only at the next frame's Process(), so the minimum depth is one frame: the swap of frame k
//                                           completes at about the end of logic frame k+1 (D lines of stamps.log: "lag" 0 = exactly that)
//   prereset <n>                            restart the PRE counter when n changes (a stale top0 word)
//   seed <hexaddr>=<int> [...]              written once, e.g.  seed 6dcb34=5 6dcb38=123456 6dcb40=1 6dcb44=1
//   rule <S2|S4|PRE|POST|SW> <n> <tag>      one stop when the label equals n
//     S2 n   draw-time resultput == 2 and cnt == n         S4 n   draw-time resultput == 4 and cnt == n
//     PRE n  n-th frame since menu_topneeds[0]==1 while the screen is not up (n = 0 is the first such frame)
//     POST n n-th frame after resultput went 4 -> 0 (n = 0 is that frame = the draw-time S4 label of the "return" frame, so use n >= 1)
//     SW n   frame index n (0-based, counted by this library)
//     EV n   n-th logic frame since the decision (evmark <token> arms it; ev_n = 0 on the first frame whose go_mainSt is 3; evnow <token> restarts the
//            count at the next logic frame, e.g. after a key press)
//     W <word> <v> <tag>   (rule form) after the decision: the first frame whose snapshot word equals v
//   A rule is exact: when the label jumps over n the rule is marked missed ("# miss" in stamps.log) and not fired.
//
// stamps.log: "L t_us frame rp cnt flag top0 loadcnt mmm dr_rp dr_cnt pre_n post_n skip lead" lines for logic frames (t_us = CLOCK_MONOTONIC
// microseconds since the library start; only while something is going on, plus every 16th) and "D t_us swap lag" lines for presented frames
// (lag = logic frames already finished but not yet presented), "# ..." comments for seeds, stops, resumes and missed rules.
//
// Build (armhf, on the RPi5):  gcc -O2 -Wall -march=armv7-a+fp -mthumb -fvisibility=hidden -shared -fPIC -o result_gate.so result_gate.c -ldl
// (hidden visibility keeps the patched entry stub free of PLT calls and text relocations; only eglSwapBuffers is exported)
// Use:   LD_PRELOAD=/path/result_gate.so RGATE_DIR=/path/dir  (first in the preload list, before gldt.so)

#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#define HOOKFN 0x2a6d78u       // ALMaterialImp::BeginProcess(): once per frame, after the update steps, before the draw thread is posted
#define HOOK2 0x29a260u        // ALTextureImp::Process(): once per frame AFTER the draw thread was posted (drain hook)
#define IMP_PTR 0x72edf4u      // ALSystem::_Imp (pointer); +0x438 = target frame rate read by SyncFrame

typedef struct { const char* name; unsigned addr; } Word;
static const Word WORDS[] = {
    {"rp", 0x6e1378}, {"cnt", 0x6e137c}, {"flag", 0x6e1380}, {"aw_st", 0x6e1384}, {"aw_score", 0x6e1388}, {"aw_nodmg", 0x6e138c},
    {"aw_cond", 0x6e1390}, {"aw_total", 0x6e1394}, {"secret", 0x6e1398}, {"stations", 0x6e139c},
    {"top0", 0x6dcb2c}, {"top1", 0x6dcb30}, {"top2", 0x6dcb34}, {"top3", 0x6dcb38}, {"top4", 0x6dcb3c}, {"top5", 0x6dcb40}, {"top6", 0x6dcb44},
    {"credits", 0x6e3d88},
    {"creditput", 0x6ce4f8}, {"cr_alpha", 0x6ce4fc}, {"cr_fade", 0x6ce500}, {"cr_stagger", 0x6ce504}, {"cr_disp", 0x6ce510},
    {"titput", 0x6e1698}, {"tit_cnt", 0x6e169c},
    {"explmsg", 0x6ce548}, {"ex_4c", 0x6ce54c}, {"ex_50", 0x6ce550}, {"ex_54", 0x6ce554}, {"ex_58", 0x6ce558}, {"ex_5c", 0x6ce55c},
    {"menuinfo", 0x6dca60}, {"sp_fade", 0x6dca64}, {"sp_6c", 0x6dca6c}, {"sp_70", 0x6dca70}, {"subproc", 0x6dcb64}, {"mmm", 0x6d74d4},
    {"loadcnt", 0x6d67d4}, {"gc", 0x6d74cc}, {"life", 0x6d3300}, {"go_sel", 0x6d7430}, {"go_mainSt", 0x6d745c}, {"go_contMde", 0x6d744c},
    {"go_toneMode", 0x6d7450}, {"go_toneFrm", 0x6d74bc}, {"go_curSt", 0x6d742c}, {"go_contSt", 0x6d7460}, {"go_contFrm", 0x6d7464},
    {"go_contCnt", 0x6d74c0}, {"stInt", 0x6d5494}, {"st14", 0x6ec150}, {"fo_mode", 0x6d74f4}, {"fo_frame", 0x6d74f8},
    // departure intro / retry sequence (orig_intro_capture.sh): station-int panel, startMapFunc statics, fadeInMap statics, speed-meter widget
    {"stIntMode", 0x6d5498}, {"mapCnt", 0x6d54a8}, {"openCnt", 0x6d54ac}, {"dispEnd", 0x6d54b0}, {"routeCnt", 0x6d54b4}, {"sCnt", 0x6d7970},
    {"sWait", 0x6d7974}, {"sMode", 0x6d7978}, {"sDoor", 0x6d7980}, {"fi_mode", 0x6d74ec}, {"fi_frame", 0x6d74f0}, {"sm_state", 0x6d4bf0},
    {"sm_fade", 0x6d4bf8},
};
#define NW ((int)(sizeof WORDS / sizeof WORDS[0]))
#define W_RP 0
#define W_CNT 1
#define W_FLAG 2
#define W_TOP0 10
#define W_MMM 36
#define W_LOADCNT 37
static int IW_GC, IW_LIFE, IW_STINT, IW_MAINST, IW_FOM, IW_FOF, IW_FIM, IW_FIF, IW_SCNT, IW_SMODE, IW_OPEN, IW_MAPC, IW_STIM, IW_SMS, IW_SMF;      // looked up by name in init_once
#define NROWW 9     // per row: mv ptr, attach ptr, mv x, y, tx, ty, done, base x, base y (raw 32-bit words, floats as bits)

typedef struct {
    volatile unsigned long L;
    long long t_us;
    unsigned self;
    int w[NW];
    unsigned row[5][NROWW];
    int dr_rp, dr_cnt, pre_n, post_n, skip, ev_n;
} Snap;
#define RING 1024
static Snap g_ring[RING];

enum { K_S2, K_S4, K_PRE, K_POST, K_SW, K_EV, K_W };
typedef struct { int kind, val, fired, missed, widx; char tag[56]; } Rule;
static Rule g_rules[1024];
static int g_nrules;
static struct { volatile int on, done; int n; unsigned a[16]; int v[16]; } g_seed;
static int g_block;
static volatile int g_sync1, g_drain, g_finish;
static volatile unsigned long g_presented, g_presented_next;   // logic frames [0, g_presented) have been swapped to the screen
unsigned rg_tramp2_addr;
static int g_drain_timeouts;
static int g_evmark = -1, g_evnow = -1, g_ev_n = -1;    // ev_n: -1 idle, -2 armed (waiting for the decision), >= 0 frames since the decision

static char g_dir[400], g_plan[440];
static FILE* g_stamps;
static volatile int g_init, g_off, g_hook_ok, g_hook2_ok;
static volatile unsigned long g_L, g_P;
static long long g_t0_us;
static unsigned g_stopseq;
static time_t g_plan_mt; static long g_plan_ns; static off_t g_plan_sz = -1;
static int g_have_prev, g_prev_rp, g_prev_cnt;
static int g_pre_n = -1, g_seen_result, g_post_n = -1, g_top0_prev, g_prereset = -1;
unsigned rg_tramp_addr;            // thumb address of the trampoline back into SwapBuffer (read by the entry stub)
static unsigned g_instances[4]; static unsigned long g_inst_n[4];

static long long now_us(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

static inline int rdi(unsigned a) { return *(volatile int*)(uintptr_t)a; }
static inline void wri(unsigned a, int v) { *(volatile int*)(uintptr_t)a = v; }
static int safe_rd(unsigned a, void* out, size_t n) {   // EFAULT instead of a crash for pointers read out of game memory
    struct iovec l = {out, n}, r = {(void*)(uintptr_t)a, n};
    return syscall(SYS_process_vm_readv, getpid(), &l, 1, &r, 1, 0) == (long)n;
}

static int widx_of(const char* n) {
    for (int i = 0; i < NW; ++i) if (!strcmp(WORDS[i].name, n)) return i;
    return -1;
}

static void init_once(void) {
    if (g_init) return;
    g_init = 1;
    char exe[256]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) { exe[n] = 0; const char* b = strrchr(exe, '/'); b = b ? b + 1 : exe; if (strcmp(b, "dgf")) { g_off = 1; return; } }
    const char* d = getenv("RGATE_DIR");
    if (!d || !*d) { g_off = 1; return; }
    IW_GC = widx_of("gc"); IW_LIFE = widx_of("life"); IW_STINT = widx_of("stInt"); IW_MAINST = widx_of("go_mainSt"); IW_FOM = widx_of("fo_mode"); IW_FOF = widx_of("fo_frame");
    IW_FIM = widx_of("fi_mode"); IW_FIF = widx_of("fi_frame"); IW_SCNT = widx_of("sCnt"); IW_SMODE = widx_of("sMode"); IW_OPEN = widx_of("openCnt");
    IW_MAPC = widx_of("mapCnt"); IW_STIM = widx_of("stIntMode"); IW_SMS = widx_of("sm_state"); IW_SMF = widx_of("sm_fade");
    if (IW_GC < 0 || IW_LIFE < 0 || IW_STINT < 0 || IW_MAINST < 0 || IW_FOM < 0 || IW_FOF < 0) { fprintf(stderr, "[result-gate] WORDS name lookup failed\n"); g_off = 1; return; }
    if (strcmp(WORDS[W_RP].name, "rp") || strcmp(WORDS[W_CNT].name, "cnt") || strcmp(WORDS[W_FLAG].name, "flag") || strcmp(WORDS[W_TOP0].name, "top0") ||
        strcmp(WORDS[W_MMM].name, "mmm") || strcmp(WORDS[W_LOADCNT].name, "loadcnt")) { fprintf(stderr, "[result-gate] WORDS index table is wrong\n"); g_off = 1; return; }
    snprintf(g_dir, sizeof g_dir, "%s", d);
    snprintf(g_plan, sizeof g_plan, "%s/plan.txt", g_dir);
    char fn[460]; snprintf(fn, sizeof fn, "%s/stamps.log", g_dir);
    g_stamps = fopen(fn, "a");
    g_t0_us = now_us();
    const char* m = getenv("RGATE_MODE");
    if (m && !strcmp(m, "block")) g_block = 1;
    if (g_stamps) {
        fprintf(g_stamps, "# hook=%d tramp=%x\n# L t_us frame rp cnt flag top0 loadcnt mmm dr_rp dr_cnt pre_n post_n skip lead | D t_us swap lag\n", g_hook_ok, rg_tramp_addr);
        fflush(g_stamps);
    }
}

// ---------------------------------------------------------------------------------------------- plan
static int kind_of(const char* s) {
    if (!strcmp(s, "S2")) return K_S2;
    if (!strcmp(s, "S4")) return K_S4;
    if (!strcmp(s, "PRE")) return K_PRE;
    if (!strcmp(s, "POST")) return K_POST;
    if (!strcmp(s, "SW")) return K_SW;
    if (!strcmp(s, "EV")) return K_EV;
    if (!strcmp(s, "W")) return K_W;
    return -1;
}

static void load_plan(void) {
    struct stat st;
    if (stat(g_plan, &st) != 0) return;
    if (st.st_size == g_plan_sz && st.st_mtime == g_plan_mt && st.st_mtim.tv_nsec == g_plan_ns) return;
    FILE* f = fopen(g_plan, "r");
    if (!f) return;
    g_plan_sz = st.st_size; g_plan_mt = st.st_mtime; g_plan_ns = st.st_mtim.tv_nsec;
    static Rule old[1024]; int nold = g_nrules;   // static: the game threads have small stacks
    memcpy(old, g_rules, sizeof(Rule) * (size_t)nold);
    g_nrules = 0;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char* tok[24]; int nt = 0;
        for (char* p = strtok(line, " \t\r\n"); p && nt < 24; p = strtok(NULL, " \t\r\n")) tok[nt++] = p;
        if (!nt || tok[0][0] == '#') continue;
        if (!strcmp(tok[0], "mode") && nt >= 2) g_block = !strcmp(tok[1], "block");
        else if (!strcmp(tok[0], "sync1") && nt >= 2) g_sync1 = atoi(tok[1]);
        else if (!strcmp(tok[0], "drain") && nt >= 2) g_drain = atoi(tok[1]);
        else if (!strcmp(tok[0], "finish") && nt >= 2) g_finish = atoi(tok[1]);
        else if (!strcmp(tok[0], "evnow") && nt >= 2) {
            int m = atoi(tok[1]);
            if (m != g_evnow) { g_evnow = m; g_ev_n = -3; }        // start counting at the next logic frame (ev_n = 0 there)
        }
        else if (!strcmp(tok[0], "evmark") && nt >= 2) {
            int m = atoi(tok[1]);
            if (m != g_evmark) { g_evmark = m; g_ev_n = -2; }      // armed: ev_n becomes 0 on the first frame whose go_mainSt is 3 (decision taken)
        }
        else if (!strcmp(tok[0], "seed")) {
            int nn = 0;
            unsigned a[16]; int v[16];
            memset(a, 0, sizeof a); memset(v, 0, sizeof v);
            for (int i = 1; i < nt && nn < 16; ++i) {
                char* eq = strchr(tok[i], '=');
                if (!eq) continue;
                *eq = 0; a[nn] = (unsigned)strtoul(tok[i], 0, 16); v[nn] = (int)strtol(eq + 1, 0, 10); ++nn;
            }
            if (!g_seed.on || g_seed.n != nn || memcmp(a, g_seed.a, sizeof a) || memcmp(v, g_seed.v, sizeof v)) {
                memcpy(g_seed.a, a, sizeof a); memcpy(g_seed.v, v, sizeof v); g_seed.n = nn; g_seed.done = 0; g_seed.on = nn > 0;
            }
        } else if (!strcmp(tok[0], "prereset") && nt >= 2) {
            int tokv = atoi(tok[1]);
            if (tokv != g_prereset) { g_prereset = tokv; g_pre_n = -1; g_top0_prev = 0; g_seen_result = 0; }
        } else if (!strcmp(tok[0], "rule") && nt >= 4 && g_nrules < 1024) {
            int k = kind_of(tok[1]), widx = -1, tagi = 3;
            if (k < 0) continue;
            if (k == K_W) {                                    // rule W <word> <value> <tag>: after the decision, when the snapshot word equals the value
                if (nt < 5) continue;
                widx = widx_of(tok[2]);
                if (widx < 0) continue;
                tagi = 4;
            }
            Rule* r = &g_rules[g_nrules++];
            memset(r, 0, sizeof *r);
            r->kind = k; r->widx = widx; r->val = atoi(tok[k == K_W ? 3 : 2]); snprintf(r->tag, sizeof r->tag, "%s", tok[tagi]);
            for (int i = 0; i < nold; ++i)
                if (!strcmp(old[i].tag, r->tag)) { r->fired = old[i].fired; r->missed = old[i].missed; break; }
        }
    }
    fclose(f);
}

// ---------------------------------------------------------------------------------------------- logic side
// Called once per logic frame, in the logic thread, at the end of the frame (entry of ALMaterialImp::BeginProcess), or from the swap
// hook when the patch is not installed.
void rg_logic_hook(unsigned self) {
    init_once();
    if (g_off) return;
    long long t = now_us() - g_t0_us;
    unsigned long L = g_L;
    Snap* s = &g_ring[L % RING];
    s->L = (unsigned long)-1;           // not published until complete
    s->t_us = t; s->self = self;
    for (int i = 0; i < NW; ++i) s->w[i] = rdi(WORDS[i].addr);
    memset(s->row, 0, sizeof s->row);
    int rp = s->w[W_RP], cnt = s->w[W_CNT], top0 = s->w[W_TOP0];

    if (g_sync1) {      // SyncFrame: target frame rate 0 = no limiter, exactly one update step (takes effect from the next frame)
        unsigned imp = 0; int fr = 0;
        if (safe_rd(IMP_PTR, &imp, 4) && imp && safe_rd(imp + 0x438, &fr, 4) && fr != 0) wri(imp + 0x438, 0);
    }
    if (g_seed.on && !g_seed.done && top0 == 1 && rp == 0) {
        for (int i = 0; i < g_seed.n; ++i) wri(g_seed.a[i], g_seed.v[i]);
        g_seed.done = 1;
        if (g_stamps) {
            fprintf(g_stamps, "# SEED applied after logic frame %lu t_us=%lld:", L, t);
            for (int i = 0; i < g_seed.n; ++i) fprintf(g_stamps, " %x=%d", g_seed.a[i], g_seed.v[i]);
            fprintf(g_stamps, "\n"); fflush(g_stamps);
        }
        for (int i = 0; i < NW; ++i) s->w[i] = rdi(WORDS[i].addr);     // the snapshot shows the seeded topneeds
    }
    if (rp != 0) {
        for (int r = 0; r < 5; ++r) {
            unsigned mv = 0, gp = 0;
            safe_rd(0x6e1450u + 4u * (unsigned)r, &mv, 4);
            safe_rd(0x6e1464u + 4u * (unsigned)r, &gp, 4);
            s->row[r][0] = mv; s->row[r][1] = gp;
            if (mv) { safe_rd(mv, &s->row[r][2], 8); safe_rd(mv + 0x24, &s->row[r][4], 8); safe_rd(mv + 0x34, &s->row[r][6], 4); }
            if (gp) safe_rd(gp, &s->row[r][7], 8);
        }
    }
    // PRE counter: frames since menu_topneeds[0] became 1 while the screen has not been up yet
    if (rp != 0) g_seen_result = 1;
    if (top0 == 1 && !g_seen_result && rp == 0) g_pre_n = (g_top0_prev == 1 && g_pre_n >= 0) ? g_pre_n + 1 : 0;
    else g_pre_n = -1;
    g_top0_prev = top0;
    // POST counter: frames since resultput went 4 -> 0
    if (g_have_prev && g_prev_rp == 4 && rp == 0) g_post_n = 0;
    else if (g_post_n >= 0) ++g_post_n;

    int dr_rp = g_have_prev ? g_prev_rp : -1, dr_cnt = g_have_prev ? g_prev_cnt : -1;
    if (rp == 2 && cnt == 1 && g_have_prev && g_prev_rp != 2) { dr_rp = 2; dr_cnt = 0; }
    int skip = (g_have_prev && g_prev_rp == rp && rp != 0) ? (cnt - g_prev_cnt) - 1 : 0;   // 0 = one logic step; +n catch-up burst; -1 no step
    if (g_ev_n == -3) g_ev_n = 0;
    else if (g_ev_n == -2 && s->w[IW_MAINST] == 3) g_ev_n = 0;
    else if (g_ev_n >= 0) ++g_ev_n;
    s->dr_rp = dr_rp; s->dr_cnt = dr_cnt; s->pre_n = g_pre_n; s->post_n = g_post_n; s->skip = skip; s->ev_n = g_ev_n;
    g_prev_rp = rp; g_prev_cnt = cnt; g_have_prev = 1;

    for (int i = 0; i < 4; ++i) {
        if (g_instances[i] == self) { ++g_inst_n[i]; break; }
        if (!g_instances[i]) { g_instances[i] = self; ++g_inst_n[i]; break; }
    }
    if (g_stamps && (top0 == 1 || rp != 0 || g_post_n >= 0 || g_ev_n >= 0 || (L % 16) == 0)) {
        fprintf(g_stamps, "L %lld %lu %d %d %d %d %d %d %d %d %d %d %d %ld ev=%d fo=%d,%d gm=%d gc=%d life=%d si=%d fi=%d,%d sc=%d,%d open=%d map=%d sim=%d sm=%d,%d\n", t, L, rp, cnt, s->w[W_FLAG], top0, s->w[W_LOADCNT], s->w[W_MMM],
                dr_rp, dr_cnt, g_pre_n, g_post_n, skip, (long)(L - g_P), g_ev_n, s->w[IW_FOM], s->w[IW_FOF], s->w[IW_MAINST], s->w[IW_GC], s->w[IW_LIFE], s->w[IW_STINT],
                s->w[IW_FIM], s->w[IW_FIF], s->w[IW_SCNT], s->w[IW_SMODE], s->w[IW_OPEN], s->w[IW_MAPC], s->w[IW_STIM], s->w[IW_SMS], s->w[IW_SMF]);
        fflush(g_stamps);
    }
    __sync_synchronize();
    s->L = L;
    g_L = L + 1;
}

#if defined(__arm__)
// the patched entry of BeginProcess jumps to rg_entry: save the argument registers, call the C hook, restore, then run the displaced
// first two instructions through the trampoline and continue in BeginProcess
void rg_entry_c(unsigned self) { rg_logic_hook(self); }
void rg_post_c(void) {
    if (!g_drain || g_off || !g_hook_ok || !g_hook2_ok) return;
    long long t0 = now_us();
    while (g_presented + 1 < g_L) {          // picture k-1 must be on screen before frame k+1 starts (the GL thread executes frame k only after logic k+1)
        if (now_us() - t0 > 3000000LL) {       // the swap of this frame never came (frames without a swap): stop waiting, give up after 5 times
            if (++g_drain_timeouts >= 5) { g_drain = 0; if (g_stamps) { fprintf(g_stamps, "# drain switched off after 5 timeouts (frame %lu, presented %lu)\n", g_L, g_presented); fflush(g_stamps); } }
            return;
        }
        usleep(100);
    }
}
__asm__(
    ".text\n.syntax unified\n.thumb\n.align 2\n.global rg_entry\n.hidden rg_entry\n.thumb_func\n.type rg_entry, %function\n"
    "rg_entry:\n"
    "    push {r0-r3, r12, lr}\n"
    "    bl rg_entry_c\n"
    "    pop {r0-r3, r12, lr}\n"
    "    ldr r12, 1f\n"
    "2:  add r12, pc\n"
    "    ldr r12, [r12]\n"
    "    bx r12\n"
    "    .align 2\n"
    "1:  .word rg_tramp_addr - (2b + 4)\n");
__asm__(
    ".text\n.syntax unified\n.thumb\n.align 2\n.global rg_entry2\n.hidden rg_entry2\n.thumb_func\n.type rg_entry2, %function\n"
    "rg_entry2:\n"
    "    push {r0-r3, r12, lr}\n"
    "    bl rg_post_c\n"
    "    pop {r0-r3, r12, lr}\n"
    "    ldr r12, 1f\n"
    "2:  add r12, pc\n"
    "    ldr r12, [r12]\n"
    "    bx r12\n"
    "    .align 2\n"
    "1:  .word rg_tramp2_addr - (2b + 4)\n");
extern void rg_entry2(void);
extern void rg_entry(void);

static void install_hook(void) {
    char exe[256]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return;
    exe[n] = 0; const char* b = strrchr(exe, '/'); b = b ? b + 1 : exe;
    if (strcmp(b, "dgf") || !getenv("RGATE_DIR")) return;
    // movw r3,#0xe604 ; movt r3,#0x61 (2 x 32 bit, position independent): the first 8 bytes of ALMaterialImp::BeginProcess
    static const unsigned char expect[8] = {0x4e, 0xf2, 0x04, 0x63, 0xc0, 0xf2, 0x61, 0x03};
    if (memcmp((void*)(uintptr_t)HOOKFN, expect, 8) != 0) { fprintf(stderr, "[result-gate] BeginProcess bytes differ: hook not installed\n"); return; }
    unsigned char* tr = (unsigned char*)mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (tr == MAP_FAILED) return;
    memcpy(tr, expect, 8);
    const unsigned char ldrpc[4] = {0xdf, 0xf8, 0x00, 0xf0};      // ldr.w pc, [pc, #0]  (the literal follows)
    memcpy(tr + 8, ldrpc, 4);
    unsigned ret = (HOOKFN + 8) | 1;
    memcpy(tr + 12, &ret, 4);
    __builtin___clear_cache((char*)tr, (char*)tr + 16);
    rg_tramp_addr = (unsigned)(uintptr_t)tr | 1;
    unsigned char patch[8];
    unsigned ent = (unsigned)(uintptr_t)&rg_entry | 1;
    memcpy(patch, ldrpc, 4);
    memcpy(patch + 4, &ent, 4);
    unsigned long page = HOOKFN & ~0xffful;
    if (mprotect((void*)(uintptr_t)page, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) { fprintf(stderr, "[result-gate] mprotect failed\n"); return; }
    memcpy((void*)(uintptr_t)HOOKFN, patch, 8);
    __builtin___clear_cache((char*)(uintptr_t)HOOKFN, (char*)(uintptr_t)HOOKFN + 8);
    g_hook_ok = 1;
    fprintf(stderr, "[result-gate] BeginProcess hook installed (entry %x, trampoline %x)\n", ent, rg_tramp_addr);
    // second hook: ALTextureImp::Process, first 10 bytes = push {r4,r5,r6,lr}; movw r6,#0x4950; movt r6,#0x73 (position independent);
    // the 8-byte patch overwrites push, movw and the first half of movt, which is never executed in place again (the trampoline holds all 10)
    static const unsigned char expect2[10] = {0x70, 0xb5, 0x44, 0xf6, 0x50, 0x16, 0xc0, 0xf2, 0x73, 0x06};
    if (memcmp((void*)(uintptr_t)HOOK2, expect2, 10) != 0) { fprintf(stderr, "[result-gate] ALTextureImp::Process bytes differ: no drain hook\n"); return; }
    unsigned char* tr2 = (unsigned char*)mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (tr2 == MAP_FAILED) return;
    memcpy(tr2, expect2, 10);
    tr2[10] = 0x00; tr2[11] = 0xbf;                       // nop (aligns the ldr.w pc below)
    memcpy(tr2 + 12, ldrpc, 4);
    unsigned ret2 = (HOOK2 + 10) | 1;
    memcpy(tr2 + 16, &ret2, 4);
    __builtin___clear_cache((char*)tr2, (char*)tr2 + 20);
    rg_tramp2_addr = (unsigned)(uintptr_t)tr2 | 1;
    unsigned char patch2[8];
    unsigned ent2 = (unsigned)(uintptr_t)&rg_entry2 | 1;
    memcpy(patch2, ldrpc, 4);
    memcpy(patch2 + 4, &ent2, 4);
    unsigned long page2 = HOOK2 & ~0xffful;
    if (mprotect((void*)(uintptr_t)page2, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) { fprintf(stderr, "[result-gate] mprotect (2) failed\n"); return; }
    memcpy((void*)(uintptr_t)HOOK2, patch2, 8);
    __builtin___clear_cache((char*)(uintptr_t)HOOK2, (char*)(uintptr_t)HOOK2 + 8);
    g_hook2_ok = 1;
    fprintf(stderr, "[result-gate] drain hook installed (entry %x, trampoline %x)\n", ent2, rg_tramp2_addr);
}
#endif

// the constructor runs before any game thread exists: patch first, then initialise (so stamps.log knows whether the hook is in)
__attribute__((constructor)) static void rg_ctor(void) {
#if defined(__arm__)
    install_hook();
#endif
    init_once();
}

// ---------------------------------------------------------------------------------------------- draw side
static void write_stop(const Rule* r, const Snap* e, unsigned long P, long long t_us, unsigned long lag) {
    char tmp[470], fin[470];
    snprintf(tmp, sizeof tmp, "%s/stop.cur.tmp", g_dir); snprintf(fin, sizeof fin, "%s/stop.cur", g_dir);
    FILE* f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "seq=%u swapno=%lu frame=%lu tag=%s kind=%d val=%d rp=%d cnt=%d flag=%d top0=%d dr_rp=%d dr_cnt=%d pre_n=%d post_n=%d skip=%d lag=%lu ev_n=%d t_us=%lld t_logic_us=%lld",
            g_stopseq, P, e->L, r->tag, r->kind, r->val, e->w[W_RP], e->w[W_CNT], e->w[W_FLAG], e->w[W_TOP0], e->dr_rp, e->dr_cnt, e->pre_n, e->post_n, e->skip, lag, e->ev_n,
            t_us, e->t_us);
    for (int i = 0; i < NW; ++i) fprintf(f, " w_%s=%d", WORDS[i].name, e->w[i]);
    for (int rr = 0; rr < 5; ++rr) {
        float x, y; memcpy(&x, &e->row[rr][2], 4); memcpy(&y, &e->row[rr][3], 4);
        fprintf(f, " r%d_mv=%u r%d_x=%.3f r%d_y=%.3f r%d_tx=%d r%d_ty=%d r%d_done=%d r%d_bx=%d r%d_by=%d", rr, e->row[rr][0], rr, x, rr, y, rr, (int)e->row[rr][4], rr,
                (int)e->row[rr][5], rr, (int)e->row[rr][6], rr, (int)e->row[rr][7], rr, (int)e->row[rr][8]);
    }
    fprintf(f, "\n");
    fclose(f);
    rename(tmp, fin);
}

static unsigned long g_extra;      // swaps that had no logic frame (e.g. the non-threaded ExecPacket path): index = swap - extra

static void after_swap_inner(void) {
    init_once();
    if (g_off) return;
    long long t = now_us() - g_t0_us;
    unsigned long P = g_P++;
    unsigned long idx = P - g_extra;
    if (!g_hook_ok) { rg_logic_hook(0); idx = g_L - 1; }     // approximate fallback: snapshot at swap time
    else {
        // the logic hook runs before SwapBuffer writes the 0x3a command, so entry idx exists unless this swap is not a SwapBuffer one
        for (int spin = 0; g_L <= idx && spin < 200; ++spin) usleep(100);
        if (g_L <= idx) {
            ++g_extra;
            if (g_stamps) { fprintf(g_stamps, "# extra swap %lu without a logic frame (extra=%lu)\n", P, g_extra); fflush(g_stamps); }
            return;
        }
    }
    Snap* e = &g_ring[idx % RING];
    if (e->L != idx) { if (g_stamps) { fprintf(g_stamps, "# DESYNC swap %lu: ring entry holds %lu, wanted %lu\n", P, e->L, idx); fflush(g_stamps); } return; }
    unsigned long lag = g_L > idx + 1 ? g_L - idx - 1 : 0;
    if (idx + 1 > g_presented) g_presented_next = idx + 1;
    load_plan();
    int rp = e->w[W_RP], top0 = e->w[W_TOP0];
    if (g_stamps && (top0 == 1 || rp != 0 || e->post_n >= 0 || (P % 16) == 0)) {
        fprintf(g_stamps, "D %lld %lu %lu %lu\n", t, P, lag, idx);
        fflush(g_stamps);
    }
    for (int i = 0; i < g_nrules; ++i) {
        Rule* r = &g_rules[i];
        if (r->fired || r->missed) continue;
        int lab = -1, hit = 0, miss = 0;
        switch (r->kind) {
        // a frame whose counter did not step by exactly one (a catch-up burst of logic frames) has an unreliable draw-time label:
        // it never fires a state rule, the rule is marked missed by the next frame (label > val)
        case K_S2: if (e->dr_rp == 2) { lab = e->dr_cnt; hit = lab == r->val && !e->skip; miss = lab > r->val; } break;
        case K_S4: if (e->dr_rp == 4) { lab = e->dr_cnt; hit = lab == r->val && !e->skip; miss = lab > r->val; } break;
        case K_PRE: if (e->pre_n >= 0) { lab = e->pre_n; hit = lab == r->val; miss = lab > r->val; } else if (rp != 0) miss = 1; break;
        case K_POST: if (e->post_n >= 0) { lab = e->post_n; hit = lab == r->val; miss = lab > r->val; } break;
        case K_SW: lab = (int)P; hit = lab == r->val; miss = lab > r->val; break;
        case K_EV: if (e->ev_n >= 0) { lab = e->ev_n; hit = lab == r->val; miss = lab > r->val; } break;
        case K_W: if (e->ev_n >= 0) { lab = e->w[r->widx]; hit = lab == r->val; } break;
        }
        if (miss && !hit) { r->missed = 1; if (g_stamps) { fprintf(g_stamps, "# miss %s at frame %lu (label %d, skip %d)\n", r->tag, P, lab, e->skip); fflush(g_stamps); } continue; }
        if (!hit) continue;
        r->fired = 1;
        ++g_stopseq;
        write_stop(r, e, P, t, lag);
        if (g_stamps) { fprintf(g_stamps, "# stop %u %s at frame %lu t_us=%lld lag=%lu\n", g_stopseq, r->tag, P, t, lag); fflush(g_stamps); }
        if (!g_block) {
            raise(SIGSTOP);
        } else {
            char go[470]; snprintf(go, sizeof go, "%s/go", g_dir);
            while (access(go, F_OK) != 0) usleep(300);
            unlink(go);
        }
        long long t2 = now_us() - g_t0_us;
        if (g_stamps) { fprintf(g_stamps, "# resume %u t_us=%lld (stopped %lld us)\n", g_stopseq, t2, t2 - t); fflush(g_stamps); }
        break;   // one stop per swap
    }
}

// g_presented advances only after the stop of this swap (if any) was released: with drain the logic thread stays blocked while the process is
// frozen, so the live memory of a stopped process equals the snapshot of the frame on screen
static void after_swap(void) {
    after_swap_inner();
    if (g_presented_next > g_presented) g_presented = g_presented_next;
}

typedef unsigned (*t_swap)(void*, void*);
__attribute__((visibility("default"))) unsigned eglSwapBuffers(void* d, void* s) {
    static t_swap real;
    if (!real) real = (t_swap)dlsym(RTLD_NEXT, "eglSwapBuffers");
    unsigned r = real ? real(d, s) : 0;
    if (g_finish) {      // wait until the software rasteriser (llvmpipe threads) has finished this frame, see the CRASH note above
        static void (*fin)(void);
        if (!fin) fin = (void (*)(void))dlsym(RTLD_DEFAULT, "glFinish");
        if (fin) fin();
    }
    after_swap();
    return r;
}

__attribute__((destructor)) static void rg_dump_instances(void) {
    if (g_off || !g_stamps) return;
    fprintf(g_stamps, "# logic frames %lu, swaps %lu; SwapBuffer instances:", g_L, g_P);
    for (int i = 0; i < 4 && g_instances[i]; ++i) fprintf(g_stamps, " %x x%lu", g_instances[i], g_inst_n[i]);
    fprintf(g_stamps, "\n");
    fflush(g_stamps);
}
