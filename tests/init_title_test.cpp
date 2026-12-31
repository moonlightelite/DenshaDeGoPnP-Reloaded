// Locks the initTitle (0x1f1661) port against the disassembly.
//
// initTitle is a one-time title setup (35 instructions, 0x1f1660-0x1f16b4):
// it stamps titleman = 1 and four zero words (DAT_006dcbb0/b4/b8 +
// 0x6dcbbc) into the 0x6dcba8 title block, calls com_initBgPic(), reads
// menu_getBootNumber(), then branches: boot 0 stores moviecnt = getRand(2)
// and selector 3; any other boot stores selector 7 (DAT_006dcbac). It
// finally loads "TitleMenu.atx" via ALTextureImp::CreateTry and stores the
// result's T0 wrapper (result+0x40) into TitleMenuTex (0x6dcbf8) — if the
// wrapper is null it first fires the result's vtable[0] lazy load and
// RE-READS the wrapper.
//
// The observable operations are the 8 state stores, the 5 seam calls (in
// the original's order), and the call arguments. The lock is the exact
// final state of every 0x6dcba8 field (plus the untouched pad region), the
// exact seam call counts, and the recorded arguments. The phases:
//   1. boot != 0, T0 ready: selector 7, moviecnt untouched, T0 stored,
//      no getRand, no vcall; the CreateTry string arg is "TitleMenu.atx".
//   2. boot == 0, T0 ready: selector 3, moviecnt = getRand(2) (arg 2).
//   3. T0 == 0: the lazy vcall fires exactly once on the result object and
//      TitleMenuTex is the RE-READ wrapper (the vcall fixture lazy-loads a
//      new T0).
//   4. unbound state slot (negative control): no seam calls, zero writes.
//   5. unbound CreateTry seam (negative control): the pre-CreateTry stores
//      and calls still run; TitleMenuTex is left untouched.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/init_title.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace it = init_title_detail;

static it::TitleInitState g_state;
static it::TexResult g_tex;

// ── Recording fixtures ─────────────────────────────────────────────────────
static int n_bgpic = 0, n_boot = 0, n_rand = 0, n_create = 0, n_vcall = 0;
static int bootVal = 0;
static int randVal = 0;
static int lastRandArg = -1;
static const char* lastAtxName = nullptr;
static void* texT0 = nullptr;      // the CreateTry fixture's initial T0
static void* lazyT0 = nullptr;     // the vcall fixture's lazy-loaded T0
static it::TexResult* vcallArg = nullptr;

static void fxComInitBgPic() { ++n_bgpic; }
static int fxBoot() { ++n_boot; return bootVal; }
static int fxGetRand(int n) { ++n_rand; lastRandArg = n; return randVal; }
static it::TexResult* fxCreateTry(const char* name) {
    ++n_create;
    lastAtxName = name;
    g_tex.texture = texT0;
    return &g_tex;
}
static void fxVcall0(it::TexResult* tex) {
    ++n_vcall;
    vcallArg = tex;
    if (tex == &g_tex) tex->texture = lazyT0;
}

static void resetCounters() {
    n_bgpic = n_boot = n_rand = n_create = n_vcall = 0;
    lastRandArg = -1;
    lastAtxName = nullptr;
    vcallArg = nullptr;
}

int main() {
    it::p_titleState = &g_state;
    it::bindComInitBgPic(fxComInitBgPic);
    it::bindMenuGetBootNumber(fxBoot);
    it::bindGetRand(fxGetRand);
    it::bindALTextureImpCreateTry(fxCreateTry);
    it::bindTexResultVcall0(fxVcall0);

    // ── Phase 1: boot != 0, T0 ready ──────────────────────────────────────
    std::memset(&g_state, 0xAB, sizeof g_state);
    resetCounters();
    bootVal = 2;
    randVal = 5;  // must NOT be used
    texT0 = (void*)0x1234;
    g_state.moviecnt = 0x11111111;
    impl_initTitle();

    CHECK(g_state.titleman == 1, "phase1 titleman = 1");
    CHECK(g_state.w_0x08 == 0, "phase1 DAT_006dcbb0 = 0");
    CHECK(g_state.w_0x0c == 0, "phase1 DAT_006dcbb4 = 0");
    CHECK(g_state.w_0x10 == 0, "phase1 DAT_006dcbb8 = 0");
    CHECK(g_state.w_0x14 == 0, "phase1 DAT_006dcbbc = 0");
    CHECK(g_state.bootSel == 7, "phase1 selector = 7 (boot != 0)");
    CHECK(g_state.moviecnt == 0x11111111,
          "phase1 moviecnt untouched (boot != 0)");
    CHECK(g_state.titleMenuTex == (void*)0x1234, "phase1 TitleMenuTex = T0");
    CHECK(g_state.pad1[0] == 0xAB && g_state.pad1[0x33] == 0xAB,
          "phase1 pad region untouched");
    CHECK(n_bgpic == 1, "phase1 com_initBgPic once");
    CHECK(n_boot == 1, "phase1 menu_getBootNumber once");
    CHECK(n_rand == 0, "phase1 getRand NOT called (boot != 0)");
    CHECK(n_create == 1, "phase1 CreateTry once");
    CHECK(n_vcall == 0, "phase1 no lazy vcall (T0 ready)");
    CHECK(lastAtxName != nullptr &&
              std::strcmp(lastAtxName, "TitleMenu.atx") == 0,
          "phase1 CreateTry arg = \"TitleMenu.atx\"");

    // ── Phase 2: boot == 0, T0 ready ──────────────────────────────────────
    std::memset(&g_state, 0xCD, sizeof g_state);
    resetCounters();
    bootVal = 0;
    randVal = 5;
    texT0 = (void*)0x77;
    impl_initTitle();

    CHECK(g_state.titleman == 1, "phase2 titleman = 1");
    CHECK(g_state.bootSel == 3, "phase2 selector = 3 (boot == 0)");
    CHECK(g_state.moviecnt == 5, "phase2 moviecnt = getRand result");
    CHECK(lastRandArg == 2, "phase2 getRand(2) arg");
    CHECK(n_rand == 1, "phase2 getRand once");
    CHECK(g_state.titleMenuTex == (void*)0x77, "phase2 TitleMenuTex = T0");
    CHECK(n_vcall == 0, "phase2 no lazy vcall (T0 ready)");

    // ── Phase 3: T0 == 0 -> lazy load, then re-read ───────────────────────
    std::memset(&g_state, 0, sizeof g_state);
    resetCounters();
    bootVal = 0;
    randVal = 9;
    texT0 = nullptr;
    lazyT0 = (void*)0xBEEF;
    impl_initTitle();

    CHECK(n_vcall == 1, "phase3 lazy vcall exactly once");
    CHECK(vcallArg == &g_tex, "phase3 vcall received the result object");
    CHECK(g_state.titleMenuTex == (void*)0xBEEF,
          "phase3 TitleMenuTex = re-read T0 after lazy load");
    CHECK(g_state.moviecnt == 9, "phase3 moviecnt = getRand result");
    CHECK(g_state.bootSel == 3, "phase3 selector = 3 (boot == 0)");

    // ── Phase 4: unbound state slot (negative control) ────────────────────
    resetCounters();
    it::TitleInitState* saved = it::p_titleState;
    it::p_titleState = nullptr;
    std::memset(&g_state, 0xEF, sizeof g_state);
    impl_initTitle();
    CHECK(n_bgpic == 0 && n_boot == 0 && n_rand == 0 && n_create == 0 &&
              n_vcall == 0,
          "phase4 no seam calls (unbound state)");
    CHECK(g_state.titleman == (int32_t)0xEFEFEFEF,
          "phase4 state untouched (unbound)");
    it::p_titleState = saved;

    // ── Phase 5: unbound CreateTry seam (negative control) ────────────────
    std::memset(&g_state, 0, sizeof g_state);
    resetCounters();
    bootVal = 1;
    g_state.titleMenuTex = (void*)0x99;
    it::bindALTextureImpCreateTry(nullptr);
    impl_initTitle();
    CHECK(g_state.titleMenuTex == (void*)0x99,
          "phase5 TitleMenuTex untouched (unbound CreateTry)");
    CHECK(g_state.titleman == 1 && g_state.bootSel == 7,
          "phase5 pre-CreateTry stores still run");
    CHECK(n_bgpic == 1 && n_boot == 1 && n_rand == 0 && n_create == 0 &&
              n_vcall == 0,
          "phase5 calls up to the CreateTry still run");
    it::bindALTextureImpCreateTry(fxCreateTry);

    if (failures == 0)
        std::printf("init_title: all checks passed\n");
    return failures ? 1 : 0;
}
