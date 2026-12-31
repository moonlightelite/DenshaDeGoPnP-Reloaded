// get_random_shared_test.cpp - getRandom (0x1b1ca8) under DGF_RAND_SHARED draws BOTH of its rand() calls from the one process-wide glibc stream (gamelogic/libc_rand.h), like the original's rand.log of the
// natural-drive holds (callers 0x1b1cb1 value, 0x1b1cbd sign): each call advances the stream by exactly 2 draws, the value is draw_k % n and the sign is negative iff draw_{k+1} % 20 > 10 (the
// getRand(n) of the same mode advances it by 1). The port drew getRandom from std::rand() and the shared stream lagged 2 draws per call (tools/lane/rand_pair.py on hold swf_y01_s1: 30 draws in 11 854
// ticks). The env pin is read once (randShared() caches it), so it is set before the first call.
#include <cstdio>
#include <cstdlib>

#include "gamelogic/game_loop.h"    // native_ports.h is not self-contained (kirastar_test.cpp includes game_loop.h first)
#include "gamelogic/libc_rand.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            std::printf("FAIL: %s (line %d)\n", msg, __LINE__);       \
            ++failures;                                               \
        }                                                             \
    } while (0)

int main() {
    setenv("DGF_RAND_SHARED", "0", 1);
    CHECK(randShared(), "DGF_RAND_SHARED pins the shared stream");
    // a reference stream: glibc seed 1, the sequence the shared stream starts at (libc_rand_stream_test.cpp)
    libcrand::GlibcRand ref;
    ref.seed(1);
    const uint32_t d0 = libcrand::stream().drawn;   // the process stream starts after the library's draws
    ref.advanceTo(d0);
    int expectNeg = 0, expectPos = 0;
    for (int k = 0; k < 40; ++k) {
        const unsigned v = static_cast<unsigned>(ref.next());
        const unsigned s = static_cast<unsigned>(ref.next());
        const int n = 50 + k;
        const int q = static_cast<int>(v % static_cast<unsigned>(n));
        const int want = (static_cast<int>(s % 0x14u) > 10) ? -q : q;
        const uint32_t before = libcrand::stream().drawn;
        const int got = getRandom(n);
        CHECK(libcrand::stream().drawn == before + 2, "getRandom consumes exactly two draws of the shared stream");
        CHECK(got == want, "getRandom = draw_k % n, negated iff draw_k+1 % 20 > 10");
        (want < 0 ? expectNeg : expectPos) += 1;
    }
    CHECK(libcrand::stream().drawn == d0 + 80, "forty calls = eighty draws");
    CHECK(expectNeg > 0 && expectPos > 0, "the checked range exercises both signs");
    const uint32_t b = libcrand::stream().drawn;
    (void)getRand(7);
    CHECK(libcrand::stream().drawn == b + 1, "getRand consumes one draw (unchanged)");
    CHECK(getRandom(0) == 0 && libcrand::stream().drawn == b + 1, "getRandom(n <= 0) draws nothing");
    if (failures == 0) std::printf("ALL PASS\n");
    return failures == 0 ? 0 : 1;
}
