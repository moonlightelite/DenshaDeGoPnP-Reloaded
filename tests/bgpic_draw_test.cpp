// Locks the __draw_1 (0x1aa199) / __draw_0 (0x1aa289) port against the
// disassembly — the BgPic per-frame color-fade driver (graphics/bgpic_draw.h,
// impl___draw; the 72-instruction ARM bodies are identical instruction by
// instruction, verified side-by-side, so they share one impl).
//
// The behavior locked here (src/graphics/bgpic_draw.h documents the exact
// instruction sequence):
//   * The 0x6ce1c0 tgt_col block (destination RGB, com_setBgPicRGB's target)
//     vs the 0x6ce1d0 col block (the animated fade value) — the fade moves
//     TOWARD the destination.
//   * Per-component step: (int32)((int64)(dst - fade) * 0x66666667 >> 33) -
//     ((dst - fade) >> 31) — the NEON lane chain (vsub/vmull.s32/vtrn.32/
//     vshr.s32 #1/vsub) for R,G and the scalar chain (subs/smull/asrs #0x1f/
//     rsb asr #1) for B are the same formula; it equals trunc(delta/5) for
//     every int32 delta (table-locked below).
//   * SNAP-TO-DST: when the step rounds to 0, the fade word is set to the
//     destination value (vceq + vbsl select the dst lane; B: it ne / mov.ne
//     skipped), so the fade converges exactly instead of drifting.
//   * Color pack (B<<16)|(G<<8)|R — the UNMASKED lsl/orr chain (32-bit
//     wrap), from the updated fade words.
//   * The 4 bgpic color slots (+0x30, +0x38, +0x40, +0x48) get
//     (old & 0xff000000) | color (top byte = per-slot alpha preserved); each
//     strd pair's +4 word passes through unchanged (orr with 0).
//   * First-time init (md +0xc == 0): bl _checkbgpic_used (constant 0xc),
//     if (used == 1) bgpic[+0xc] &= ~0x8000, md[+0xc] = 1, then FALL THROUGH
//     to the fade + stores (b 0x1aa1a8) — the body runs on the first call.
//   * The forwarders __draw_1/__draw_0 (native_ports.h) call impl___draw.
//
// md[+0x30] carries the bgpic pointer as a 32-bit word (the original's
// 32-bit store), so the fixtures live in a MAP_32BIT region (the landed
// cursor2_move_test / set_map_train_test idiom).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/bgpic_draw.h"

#include <sys/mman.h>
#include "map_32bit_compat.h"

#include <cmath>
#include <cstdint>
#include <cstdio>

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL(%d): %s\n", __LINE__, msg); \
            failures++; \
        } \
    } while (0)

namespace d = bgpicdraw_detail;

// ── MAP_32BIT fixtures ------------------------------------------------------
static constexpr uintptr_t REGION = 0x1000;
static constexpr uintptr_t OFF_MD = 0x0000;  // mdstat: 16 words (needs +0x34)
static constexpr uintptr_t OFF_BGPIC = 0x0040;  // bgpic: 20 words (needs +0x50)

static uint8_t* g_lo = nullptr;
static int32_t* Md() { return reinterpret_cast<int32_t*>(g_lo + OFF_MD); }
static uint32_t* Bg() { return reinterpret_cast<uint32_t*>(g_lo + OFF_BGPIC); }

// ── The _checkbgpic_used seam fixture (original: constant 0xc) --------------
static int g_usedRet = 0xc;
static int g_usedCalls = 0;
static int fxCheckBgPicUsed() {
    g_usedCalls++;
    return g_usedRet;
}

// ── The tgt_col (0x6ce1c0) destination-block fixture ------------------------
static int32_t g_tgt[3] = {};

static void resetAll() {
    std::memset(g_lo, 0, REGION);
    d::g_bgpicFadeCol[0] = d::g_bgpicFadeCol[1] = 0;
    d::g_bgpicFadeCol[2] = d::g_bgpicFadeCol[3] = 0;
    g_usedCalls = 0;
    g_usedRet = 0xc;
    d::bindTgtCol(g_tgt);
}

// Fresh mdstat + bgpic, the init flag at `initFlg`, dst colors r/g/b, fade
// values fr/fg/fb. Returns nothing; inspect Md()/Bg()/g_bgpicFadeCol.
static void setup(int initFlg, int r, int g, int b, int fr, int fg, int fb) {
    resetAll();
    g_tgt[0] = r;
    g_tgt[1] = g;
    g_tgt[2] = b;
    d::g_bgpicFadeCol[0] = fr;
    d::g_bgpicFadeCol[1] = fg;
    d::g_bgpicFadeCol[2] = fb;
    Md()[0xc / 4] = initFlg;
    Md()[0x30 / 4] = static_cast<int32_t>(reinterpret_cast<uintptr_t>(Bg()));
    d::bindCheckBgPicUsed(fxCheckBgPicUsed);
}

int main() {
    void* lo = mmap(nullptr, REGION, PROT_READ | PROT_WRITE,
                    MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (lo == MAP_FAILED) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
#ifdef __LP64__
    if (reinterpret_cast<uintptr_t>(lo) >= 0x80000000u) {
        std::printf("FAIL: MAP_32BIT mapping unavailable\n");
        return 1;
    }
#endif
    g_lo = static_cast<uint8_t*>(lo);

    // ═══════════════════════════════════════════════════════════════════
    // T1: the step formula == trunc(delta / 5) for every int32 delta
    // (locks the NEON lane math: 0x66666667 * delta >> 33 minus the sign).
    // ═══════════════════════════════════════════════════════════════════
    {
        const int32_t deltas[] = {0, 1, 2, 4, 5, 6, 9, 19, 25, 33, 127, 255,
                                  1000, 0x3fffffff, INT32_MAX,
                                  -1, -2, -4, -5, -6, -19, -25, -33, -127,
                                  -255, -1000, -0x3fffffff, INT32_MIN};
        for (int i = 0; i < 28; ++i) {
            const int32_t delta = deltas[i];
            CHECK(d::fadeStep(delta) == delta / 5,
                  "T1: fadeStep(delta) == trunc(delta/5)");
        }
    }

    // ═══════════════════════════════════════════════════════════════════
    // T2: first-time init — md[+0xc]==0: the seam is called once, md[+0xc]
    // becomes 1, and the fade + stores RUN this call (the b 0x1aa1a8 fall-
    // through). dst (0x10,0x20,0x30), fade 0: steps 3/6/9, color 0x090603.
    // ═══════════════════════════════════════════════════════════════════
    {
        setup(0, 0x10, 0x20, 0x30, 0, 0, 0);
        Bg()[13] = 0x11111111u;  // a +4 word that must survive
        impl___draw(reinterpret_cast<void*>(Md()));
        CHECK(Md()[0xc / 4] == 1, "T2: md[+0xc] set to 1");
        CHECK(g_usedCalls == 1, "T2: _checkbgpic_used called once");
        CHECK(d::g_bgpicFadeCol[0] == 3 && d::g_bgpicFadeCol[1] == 6 &&
                  d::g_bgpicFadeCol[2] == 9,
              "T2: fade stepped by 1/5 (3, 6, 9)");
        CHECK(d::g_bgpicFadeCol[3] == 0, "T2: fade word 3 (0x6ce1dc) untouched");
        const uint32_t color = 0x090603u;  // (9<<16)|(6<<8)|3
        CHECK(Bg()[12] == color && Bg()[14] == color && Bg()[16] == color &&
                  Bg()[18] == color,
              "T2: the 4 color slots (alpha 0) got the packed color");
        CHECK(Bg()[13] == 0x11111111u && Bg()[15] == 0 && Bg()[17] == 0 &&
                  Bg()[19] == 0,
              "T2: the +4 words passed through unchanged");
    }

    // ═══════════════════════════════════════════════════════════════════
    // T3: init with used == 1 clears bit 0x8000 of bgpic[+0xc]; with the
    // original's constant (0xc) the bit stays.
    // ═══════════════════════════════════════════════════════════════════
    {
        setup(0, 0, 0, 0, 0, 0, 0);
        g_usedRet = 1;
        Bg()[3] = 0x8000u | 0x1234u;
        impl___draw(reinterpret_cast<void*>(Md()));
        CHECK(Bg()[3] == 0x1234u, "T3: used==1 clears bgpic[+0xc] bit 0x8000");
        CHECK(Md()[0xc / 4] == 1, "T3: md[+0xc] still set to 1");

        setup(0, 0, 0, 0, 0, 0, 0);  // g_usedRet back to 0xc
        Bg()[3] = 0x8000u | 0x5678u;
        impl___draw(reinterpret_cast<void*>(Md()));
        CHECK(Bg()[3] == (0x8000u | 0x5678u),
              "T3: used==0xc (the original constant) leaves the bit set");
    }

    // ═══════════════════════════════════════════════════════════════════
    // T4: the bgpic store pattern — (old & 0xff000000) | color keeps each
    // slot's alpha byte; the +4 words pass through. Also locks the pack
    // order: tgt (R=0x11, G=0x22, B=0x33) already at the fade -> step 0 ->
    // snap (unchanged) -> color 0x332211.
    // ═══════════════════════════════════════════════════════════════════
    {
        setup(1, 0x11, 0x22, 0x33, 0x11, 0x22, 0x33);
        Bg()[12] = 0xA1000000u | 0x111111u;
        Bg()[13] = 0xDEADBEEFu;
        Bg()[14] = 0xB2000000u | 0x222222u;
        Bg()[15] = 0xCAFEBABEu;
        Bg()[16] = 0xC3000000u | 0x333333u;
        Bg()[17] = 0x01020304u;
        Bg()[18] = 0xD4000000u | 0x444444u;
        Bg()[19] = 0xFEDCBA98u;
        impl___draw(reinterpret_cast<void*>(Md()));
        CHECK(d::g_bgpicFadeCol[0] == 0x11 && d::g_bgpicFadeCol[1] == 0x22 &&
                  d::g_bgpicFadeCol[2] == 0x33,
              "T4: step 0 snaps the fade to the dst (unchanged here)");
        CHECK(Bg()[12] == 0xA1332211u, "T4: slot 0x30 keeps alpha 0xA1");
        CHECK(Bg()[14] == 0xB2332211u, "T4: slot 0x38 keeps alpha 0xB2");
        CHECK(Bg()[16] == 0xC3332211u, "T4: slot 0x40 keeps alpha 0xC3");
        CHECK(Bg()[18] == 0xD4332211u, "T4: slot 0x48 keeps alpha 0xD4");
        CHECK(Bg()[13] == 0xDEADBEEFu && Bg()[15] == 0xCAFEBABEu &&
                  Bg()[17] == 0x01020304u && Bg()[19] == 0xFEDCBA98u,
              "T4: all +4 words unchanged");
    }

    // ═══════════════════════════════════════════════════════════════════
    // T5: fade ABOVE the destination (negative deltas) — the approach from
    // the other side: dst (100,100,100), fade (250,200,100): steps -30/-20/
    // 0 -> fade (220,180,100), color 0x64B4DC.
    // ═══════════════════════════════════════════════════════════════════
    {
        setup(1, 100, 100, 100, 250, 200, 100);
        Bg()[12] = 0xFF000000u;
        impl___draw(reinterpret_cast<void*>(Md()));
        CHECK(d::g_bgpicFadeCol[0] == 220 && d::g_bgpicFadeCol[1] == 180 &&
                  d::g_bgpicFadeCol[2] == 100,
              "T5: negative-delta approach (220, 180, 100)");
        CHECK(Bg()[12] == 0xFF64B4DCu, "T5: color 0x64B4DC, alpha 0xFF kept");
        CHECK(Bg()[14] == 0x64B4DCu && Bg()[16] == 0x64B4DCu &&
                  Bg()[18] == 0x64B4DCu,
              "T5: the other 3 slots got the color");
    }

    // ═══════════════════════════════════════════════════════════════════
    // T6: convergence — repeated calls (md[+0xc] stays 1) approach in 1/5
    // steps and SNAP exactly onto the destination (no drift).
    // ═══════════════════════════════════════════════════════════════════
    {
        setup(1, 255, 200, 101, 0, 0, 0);
        int steps = 0;
        for (int i = 0; i < 64 &&
             (d::g_bgpicFadeCol[0] != 255 || d::g_bgpicFadeCol[1] != 200 ||
              d::g_bgpicFadeCol[2] != 101);
             ++i, ++steps) {
            impl___draw(reinterpret_cast<void*>(Md()));
        }
        CHECK(d::g_bgpicFadeCol[0] == 255 && d::g_bgpicFadeCol[1] == 200 &&
                  d::g_bgpicFadeCol[2] == 101,
              "T6: the fade lands EXACTLY on the destination (snap)");
        CHECK(steps >= 6 && steps <= 40,
              "T6: converged in a plausible number of 1/5 steps");
        CHECK(Bg()[12] == 0x65C8FFu,
              "T6: final color (101<<16)|(200<<8)|255 = 0x65C8FF (alpha 0 kept)");
    }

    // ═══════════════════════════════════════════════════════════════════
    // T7: the forwarders __draw_1 / __draw_0 (native_ports.h) drive
    // impl___draw — identical observable behavior from both entry points.
    // ═══════════════════════════════════════════════════════════════════
    {
        setup(0, 0x10, 0x20, 0x30, 0, 0, 0);
        __draw_1(reinterpret_cast<void*>(Md()));
        CHECK(Md()[0xc / 4] == 1 && d::g_bgpicFadeCol[0] == 3 &&
                  d::g_bgpicFadeCol[1] == 6 && d::g_bgpicFadeCol[2] == 9,
              "__draw_1 forwarder: init + one 1/5 step");

        setup(0, 0x10, 0x20, 0x30, 0, 0, 0);
        __draw_0(reinterpret_cast<void*>(Md()));
        CHECK(Md()[0xc / 4] == 1 && d::g_bgpicFadeCol[0] == 3 &&
                  d::g_bgpicFadeCol[1] == 6 && d::g_bgpicFadeCol[2] == 9,
              "__draw_0 forwarder: identical behavior");
    }

    // ═══════════════════════════════════════════════════════════════════
    // T8: the _checkbgpic_used seam UNBOUND -> the original's verified
    // constant (0xc) is replayed: no bit clear, md[+0xc] still set.
    // ═══════════════════════════════════════════════════════════════════
    {
        setup(0, 0, 0, 0, 0, 0, 0);
        Bg()[3] = 0x8000u | 0x9999u;
        d::bindCheckBgPicUsed(nullptr);
        impl___draw(reinterpret_cast<void*>(Md()));
        CHECK(Md()[0xc / 4] == 1, "T8: unbound seam still sets md[+0xc]");
        CHECK(Bg()[3] == (0x8000u | 0x9999u),
              "T8: unbound seam replays 0xc (no bit clear)");
    }

    if (failures == 0) std::printf("bgpic_draw_test: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
