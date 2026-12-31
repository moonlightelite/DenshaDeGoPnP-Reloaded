// libc_rand.h - the original's libc rand() stream, platform independent.
//
// The shipped binary never seeds libc (initRand 0x1b1c90 has no caller; the only srand caller, SW2001_verify 0x402bc0, is `movs r0,#1; bx lr` in the shipped
// dgf, the unpatched dgf.orig has the dongle check with srand(tv_usec)), so every rand() / getRand (0x1b1c94, rand() % n) / getRandom (0x1b1ca8) of the
// original draws from glibc's default seed-1 sequence: 1804289383, 846930886, 1681692777, ... A consumer is identified by its draw index.
// This is glibc's TYPE_3 additive feedback generator, r[i] = r[i - 31] + r[i - 3], the output r[i] >> 1, the first 310 words after the 34 seed words
// discarded (what std::rand() computes on the RPi5; the Windows C runtime's rand() is another generator, so the menu code takes this one).
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dgf {
namespace libcrand {

// DGF_RAND_TRACE=1 (diagnostic, default off): one `[rand] idx=N val=V loop=L` stderr line per draw, L = the main-loop iteration (the DGF_KEYSCRIPT counter) the host sets
inline int& traceLoop() { static int v = 0; return v; }

struct GlibcRand {
    // `ring` holds the last 34 words (ring[pos] is the oldest, the one the next word replaces)
    uint32_t ring[34] = {};
    int pos = 0;
    bool seeded = false;
    uint32_t drawn = 0;   // the draws taken so far (the index of the next draw in the seed-1 sequence)
    void seed(uint32_t s) {
        int32_t w[34];
        w[0] = static_cast<int32_t>(s ? s : 1);
        for (int i = 1; i < 31; ++i) {
            const int64_t v = (16807LL * w[i - 1]) % 2147483647LL;
            w[i] = static_cast<int32_t>(v < 0 ? v + 2147483647LL : v);
        }
        for (int i = 31; i < 34; ++i) w[i] = w[i - 31];
        for (int i = 0; i < 34; ++i) ring[i] = static_cast<uint32_t>(w[i]);
        pos = 0;
        seeded = true;
        drawn = 0;
        for (int i = 0; i < 310; ++i) (void)raw();
    }
    uint32_t raw() {
        const uint32_t v = ring[(pos + 3) % 34] + ring[(pos + 31) % 34];   // r[i - 31] + r[i - 3]
        ring[pos] = v;
        pos = (pos + 1) % 34;
        return v;
    }
    int next() {
        if (!seeded) seed(1);
        ++drawn;
        const int v = static_cast<int>(raw() >> 1);
        static const bool trace = std::getenv("DGF_RAND_TRACE") != nullptr;
        if (trace) std::fprintf(stderr, "[rand] idx=%u val=%d loop=%d\n", drawn - 1, v, traceLoop());
        return v;
    }
    // consume draws until `index` of them have been taken (no-op when the stream is already at or past it)
    void advanceTo(uint32_t index) {
        while (drawn < index) (void)next();
    }
};

// What happened to the original's stream before the game's own consumers (tools/lane/rand_log.c + orig_randlog.sh on the RPi5, run rl1, 2026-11-05):
//   * 32 draws of random() (rand()'s state) made by a shared library of the process at start-up, before the first logic tick (_SysCount 0): every line has the
//     same caller address 0xdd808bbc (in the mapping of the Mesa / LLVM stack of that host), none comes from the game;
//   * then the game's own consumers: initTitle 0x1f1660 getRand(2) at titleman 1 (the first boot only: menu_getBootNumber() == 0), _com_autobgpic_title
//     getRand(1) at titleman 2 and at the first state-7 call (draws 32, 33, 34), _com_autobgpic_menu's procAutoBgPic getRand(4) at __tm_tomenu's counter 60
//     (draw 35: 1125898167 % 4 = 3 = menu_bg3, the photograph of mg_tt), _putmenuopen0 four per open from draw 36 (tm 11, sys 523: TOP), the TOP -> title
//     -> TOP return takes three (titleman 2, 7 and the menu photograph; draws 64 .. 66).
// The library draws depend on the host's GL stack (the options0 launch of the original had 114 draws before its first open, mg_tt / mg_mu / rl1 had 36).
constexpr uint32_t kLibraryDraws = 32;
constexpr uint32_t kTitlePhaseDraws = 3;   // initTitle + the two _com_autobgpic_title requests of the first title visit: the menu photograph is draw 35

// the process-wide stream: one per process, like libc's; it starts after the library's draws (DGF_RAND_LIBRARY_DRAWS=N overrides: a harness fit, default off)
inline GlibcRand& stream() {
    static GlibcRand g;
    static bool started = false;
    if (!started) {
        started = true;
        uint32_t n = kLibraryDraws;
        if (const char* e = std::getenv("DGF_RAND_LIBRARY_DRAWS")) n = static_cast<uint32_t>(std::atoi(e));
        g.advanceTo(n);
    }
    return g;
}

// getRand(n) = rand() % n (0x1b1c94) on the process stream
inline int getRand(int bound) { return bound > 0 ? stream().next() % bound : 0; }

}  // namespace libcrand
}  // namespace dgf
