// Locks the ReleaseALTexture (0x2141b9) port against the disassembly.
//
// ReleaseALTexture is the per-`_txm_dat` texture-release walk (21 instructions,
// 0x2141b8-0x2141e9, one parameter: the _txm_dat*). For each of the entryCount
// entries it resolves the head — from a pointer array (packMode==1: head =
// headPtrArray[i]) or an inline head array (packMode!=1: head = headArray +
// i*0x10) — and hands it to the per-head releaser (0x197fe8, the seam). The
// loop re-reads entryCount each pass and runs while entryCount > i.
//
// The releaseHead fixture RECORDS each head argument (the real 0x197fe8 does a
// TextureMap lookup + AL destroy + erase). The observable impl work is the
// per-entry head resolution (in the original's order) + the per-entry release
// call.
#include <cstdint>
#include <cstdio>

#include "graphics/release_al_texture.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── releaseHead operation log ────────────────────────────────────────────────
static void* g_headLog[8];
static int g_headN = 0;

// ReleaseALTextureHead @ 0x197fe8 — RECORD ONLY.
static void f_releaseHead(void* h) {
    if (g_headN < 8)
        g_headLog[g_headN] = h;
    ++g_headN;
}

// Fixtures: a head-pointer array (packMode==1) and an inline head array
// (packMode!=1, 0x10-byte stride).
static void*   g_heads[4];               // head-pointer array
static uint8_t g_inlineHeads[4 * 0x10];  // inline 0x10-byte heads

int main() {
    namespace d = release_al_texture_detail;
    d::bindReleaseHead(f_releaseHead);
    TxmDat t;

    // ── Phase 1: packMode == 1 (pointer array), 3 entries ─────────────────
    g_heads[0] = reinterpret_cast<void*>(0x1000u);
    g_heads[1] = reinterpret_cast<void*>(0x2000u);
    g_heads[2] = reinterpret_cast<void*>(0x3000u);
    t.headPtrArray.value = g_heads;
    t.headArray.value = nullptr;
    t.packMode = 1;
    t.entryCount = 3;
    g_headN = 0;
    impl_ReleaseALTexture(&t);
    CHECK(g_headN == 3, "phase1: 3 releaseHead calls");
    CHECK(g_headLog[0] == g_heads[0], "phase1: head0 = headPtrArray[0]");
    CHECK(g_headLog[1] == g_heads[1], "phase1: head1 = headPtrArray[1]");
    CHECK(g_headLog[2] == g_heads[2], "phase1: head2 = headPtrArray[2]");

    // ── Phase 2: packMode == 0 (inline array, 0x10-byte stride), 2 entries ─
    t.headPtrArray.value = nullptr;
    t.headArray.value = g_inlineHeads;
    t.packMode = 0;
    t.entryCount = 2;
    g_headN = 0;
    impl_ReleaseALTexture(&t);
    CHECK(g_headN == 2, "phase2: 2 releaseHead calls");
    CHECK(g_headLog[0] == static_cast<void*>(g_inlineHeads + 0x00),
          "phase2: head0 = headArray + 0x00");
    CHECK(g_headLog[1] == static_cast<void*>(g_inlineHeads + 0x10),
          "phase2: head1 = headArray + 0x10");

    // ── Phase 3 (negative): entryCount == 0 -> no calls ───────────────────
    t.entryCount = 0;
    g_headN = 0;
    impl_ReleaseALTexture(&t);
    CHECK(g_headN == 0, "phase3: entryCount 0 -> no releaseHead calls");

    // ── Phase 4 (boundary): entryCount == 1 (single entry) ────────────────
    t.packMode = 1;
    t.headPtrArray.value = g_heads;
    t.entryCount = 1;
    g_headN = 0;
    impl_ReleaseALTexture(&t);
    CHECK(g_headN == 1, "phase4: entryCount 1 -> 1 releaseHead call");
    CHECK(g_headLog[0] == g_heads[0], "phase4: head0 = headPtrArray[0]");

    // ── Phase 5 (boundary): a packMode other than 1 also uses the inline ──
    // path (the original compares `== 1`, so any other value takes headArray).
    t.headPtrArray.value = nullptr;
    t.headArray.value = g_inlineHeads;
    t.packMode = 2;
    t.entryCount = 1;
    g_headN = 0;
    impl_ReleaseALTexture(&t);
    CHECK(g_headN == 1, "phase5: packMode 2 -> 1 releaseHead call");
    CHECK(g_headLog[0] == static_cast<void*>(g_inlineHeads + 0x00),
          "phase5: head0 = headArray + 0x00 (packMode != 1 -> inline)");

    if (failures == 0)
        std::printf("release_al_texture: all checks passed\n");
    return failures ? 1 : 0;
}
