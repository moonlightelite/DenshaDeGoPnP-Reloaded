// Locks the initStartDemoFade (0x1e43d5) port against the disassembly.
//
// initStartDemoFade is a one-time start-of-demo fade setup (29 instructions,
// 0x1e43d4-0x1e442c): it stamps the 13-word global `polyv` box-vertex block
// @ 0x5c8c90 (+0x10 = 0x80010101, +0x4 = 0x1a, +0xc = 0, +0x18 = 0,
// +0x8 = 0xffffffb5, +0x20 = 0xffffffb5, +0x14 = 0x2a2, +0x2c = 0x2a2,
// +0x24 = 0x1df, +0x30 = 0x1df — leaving +0x0 and +0x28 untouched), the
// fade block @ 0x6d67f4 (fadeMode = 0, fadeCol = 0x80, fadeDist = 0x1a, via
// the ascending stm), and finally calls entryFastBox(0, &polyv), storing
// the result into fadePm (0x6d6800).
//
// The observable operations are the 13 polyv stores, the 3 fade-state
// stores, the 1 entryFastBox call (args: win = 0, poly = the polyv
// address), and the fadePm store. The lock is the exact final state of
// every polyv word (incl. the two untouched words) and every fade word,
// the recorded call arguments, and the return-value store. The phases:
//   1. happy path: all 17 stores exact + entryFastBox(0, &polyv) with the
//      return stored into fadePm; the two untouched polyv words keep their
//      sentinels.
//   2. unbound polyv slot (negative control): no stores, no call.
//   3. unbound fade-state slot (negative control): no stores, no call.
//   4. unbound entryFastBox seam (negative control): all 16 stores still
//      run; fadePm is stored as nullptr.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/init_start_demo_fade.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace fd = init_start_demo_fade_detail;

static fd::Polyv g_polyv;
static fd::FadeState g_fade;

// ── Recording fixture ──────────────────────────────────────────────────────
static int n_fastbox = 0;
static void* fastboxWin = (void*)0x1;   // sentinel (the port must pass 0)
static void* fastboxPoly = (void*)0x1;  // sentinel (the port must pass &g_polyv)
static void* fastboxRet = nullptr;
static uint32_t fastboxRead13 = 0;  // src[13] (+0x34) — entryFastBox reads this
static uint32_t fastboxRead18 = 0;  // src[18] (+0x48) — entryFastBox may read through here

static void* fxEntryFastBox(void* win, void* poly) {
    ++n_fastbox;
    fastboxWin = win;
    fastboxPoly = poly;
    // In-bounds coverage: the real entryFastBox (0x1ae870) reads src[13] (+0x34)
    // unconditionally and may read through src[18] (+0x48). Polyv is 0x4c (19
    // words), so these reads are in-bounds; the fixture exercises them to prove
    // the struct covers the seam's read extent (a 0x34 struct would fault here).
    if (poly) {
        const uint32_t* src = reinterpret_cast<const uint32_t*>(poly);
        fastboxRead13 = src[13];  // +0x34
        fastboxRead18 = src[18];  // +0x48
    }
    return fastboxRet;
}

int main() {
    fd::p_polyv = &g_polyv;
    fd::p_fadeState = &g_fade;
    fd::bindEntryFastBox(fxEntryFastBox);

    // ── Phase 1: happy path ───────────────────────────────────────────────
    std::memset(&g_polyv, 0x5A, sizeof g_polyv);
    std::memset(&g_fade, 0x5A, sizeof g_fade);
    n_fastbox = 0;
    fastboxWin = (void*)0x1;
    fastboxPoly = (void*)0x1;
    fastboxRet = (void*)0x4000;
    impl_initStartDemoFade();

    CHECK(g_polyv.w_0x10 == (int32_t)0x80010101, "phase1 polyv+0x10 = 0x80010101");
    CHECK(g_polyv.w_0x04 == 0x1a, "phase1 polyv+0x4 = 0x1a");
    CHECK(g_polyv.w_0x0c == 0, "phase1 polyv+0xc = 0");
    CHECK(g_polyv.w_0x18 == 0, "phase1 polyv+0x18 = 0");
    CHECK(g_polyv.w_0x08 == (int32_t)0xffffffb5, "phase1 polyv+0x8 = -75");
    CHECK(g_polyv.w_0x20 == (int32_t)0xffffffb5, "phase1 polyv+0x20 = -75");
    CHECK(g_polyv.w_0x14 == 0x2a2, "phase1 polyv+0x14 = 0x2a2");
    CHECK(g_polyv.w_0x2c == 0x2a2, "phase1 polyv+0x2c = 0x2a2");
    CHECK(g_polyv.w_0x24 == 0x1df, "phase1 polyv+0x24 = 0x1df");
    CHECK(g_polyv.w_0x30 == 0x1df, "phase1 polyv+0x30 = 0x1df");
    CHECK(g_polyv.w_0x00 == (int32_t)0x5A5A5A5A, "phase1 polyv+0x0 untouched");
    CHECK(g_polyv.w_0x28 == (int32_t)0x5A5A5A5A, "phase1 polyv+0x28 untouched");
    CHECK(g_polyv.w_0x1c == (int32_t)0x5A5A5A5A,
          "phase1 polyv+0x1c untouched (the padding word)");
    // In-bounds: entryFastBox read src[13] (+0x34) + src[18] (+0x48) during the
    // call; both are in-bounds in the 0x4c struct + untouched (sentinels).
    CHECK(fastboxRead13 == 0x5A5A5A5A,
          "phase1 entryFastBox src[13] (+0x34) in-bounds + untouched");
    CHECK(fastboxRead18 == 0x5A5A5A5A,
          "phase1 entryFastBox src[18] (+0x48) in-bounds + untouched");

    CHECK(g_fade.fadeMode == 0, "phase1 fadeMode = 0");
    CHECK(g_fade.fadeCol == 0x80, "phase1 fadeCol = 0x80");
    CHECK(g_fade.fadeDist == 0x1a, "phase1 fadeDist = 0x1a");
    CHECK(g_fade.fadePm == (void*)0x4000, "phase1 fadePm = entryFastBox result");

    CHECK(n_fastbox == 1, "phase1 entryFastBox once");
    CHECK(fastboxWin == nullptr, "phase1 entryFastBox win = 0");
    CHECK(fastboxPoly == &g_polyv, "phase1 entryFastBox poly = &polyv");

    // ── Phase 2: unbound polyv slot (negative control) ────────────────────
    std::memset(&g_polyv, 0x77, sizeof g_polyv);
    std::memset(&g_fade, 0x77, sizeof g_fade);
    n_fastbox = 0;
    fd::Polyv* savedPoly = fd::p_polyv;
    fd::p_polyv = nullptr;
    impl_initStartDemoFade();
    CHECK(n_fastbox == 0, "phase2 no call (unbound polyv)");
    CHECK(g_polyv.w_0x10 == (int32_t)0x77777777, "phase2 polyv untouched");
    CHECK(g_fade.fadeMode == (int32_t)0x77777777, "phase2 fade untouched");
    fd::p_polyv = savedPoly;

    // ── Phase 3: unbound fade-state slot (negative control) ───────────────
    std::memset(&g_polyv, 0x78, sizeof g_polyv);
    std::memset(&g_fade, 0x78, sizeof g_fade);
    n_fastbox = 0;
    fd::FadeState* savedFade = fd::p_fadeState;
    fd::p_fadeState = nullptr;
    impl_initStartDemoFade();
    CHECK(n_fastbox == 0, "phase3 no call (unbound fade state)");
    CHECK(g_polyv.w_0x10 == (int32_t)0x78787878, "phase3 polyv untouched");
    CHECK(g_fade.fadeMode == (int32_t)0x78787878, "phase3 fade untouched");
    fd::p_fadeState = savedFade;

    // ── Phase 4: unbound entryFastBox seam (negative control) ─────────────
    std::memset(&g_polyv, 0, sizeof g_polyv);
    std::memset(&g_fade, 0, sizeof g_fade);
    n_fastbox = 0;
    fd::bindEntryFastBox(nullptr);
    g_fade.fadePm = (void*)0xEE;
    impl_initStartDemoFade();
    CHECK(g_fade.fadePm == nullptr, "phase4 fadePm = nullptr (unbound seam)");
    CHECK(g_polyv.w_0x10 == (int32_t)0x80010101 && g_polyv.w_0x30 == 0x1df,
          "phase4 polyv stores still run");
    CHECK(g_fade.fadeMode == 0 && g_fade.fadeCol == 0x80 &&
              g_fade.fadeDist == 0x1a,
          "phase4 fade stores still run");
    fd::bindEntryFastBox(fxEntryFastBox);

    if (failures == 0)
        std::printf("init_start_demo_fade: all checks passed\n");
    return failures ? 1 : 0;
}
