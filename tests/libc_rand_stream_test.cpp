// Locks the process-wide glibc seed-1 rand() stream of gamelogic/libc_rand.h against the ORIGINAL's recorded draws (tools/lane/rand_log.c, the 2026-11-11 departure-intro capture
// of Yamanote 01, /code/lane_wt/seq/sqa_full/rand.log): global draw index -> value. The departure intro's cab-sway trigger (startMapFunc case 3: getRand(0x80) == 0) is one of these draws:
// idx 542 and 876 are the first two triggers of the capture (rv % 128 == 0 at startMapFunc::cnt 45 and 242), idx 52 is the original's first intro-frame draw (sequence frame 2) and
// idx 455 its first mode-3 frame draw. DGF_RAND_SHARED=<n> (main.cpp, native_ports.h getRand) positions the stream at draw <n> at the first intro frame.
#include <cstdint>
#include <cstdio>

#include "gamelogic/libc_rand.h"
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
    libcrand::GlibcRand g;
    g.seed(1);
    // glibc's default seed-1 sequence
    CHECK(g.next() == 1804289383, "draw 0 = 1804289383");
    CHECK(g.next() == 846930886, "draw 1 = 846930886");
    CHECK(g.next() == 1681692777, "draw 2 = 1681692777");
    // the original's recorded draws by global index
    g.advanceTo(52);
    CHECK(g.next() == 412776091, "draw 52 = 412776091 (rand.log: the first intro frame's draw)");
    CHECK(g.drawn == 53, "drawn counter");
    g.advanceTo(455);
    CHECK(g.next() == 1583571043, "draw 455 = 1583571043 (rand.log: the first mode-3 frame's draw)");
    g.advanceTo(542);
    const int trig1 = g.next();
    CHECK(trig1 == 1156541312, "draw 542 = 1156541312 (the first cab-sway trigger)");
    CHECK(trig1 % 128 == 0, "the first trigger draw is 0 modulo 128 (getRand(0x80) == 0)");
    g.advanceTo(876);
    const int trig2 = g.next();
    CHECK(trig2 == 1735079296, "draw 876 = 1735079296 (the second trigger)");
    CHECK(trig2 % 128 == 0, "the second trigger draw is 0 modulo 128");
    // no draw between the two triggers is a trigger when the sway cannot fire (the original drew them without a hit): 543 % 128 != 0
    libcrand::GlibcRand h;
    h.seed(1);
    h.advanceTo(543);
    CHECK(h.next() % 128 != 0, "draw 543 is not a trigger");
    if (failures == 0) std::printf("libc_rand_stream_test: OK\n");
    return failures == 0 ? 0 : 1;
}
