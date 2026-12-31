// lever_replay_test.cpp - locks src/gamelogic/lever_replay.h (DGF_LEVER_REPLAY, the natural-drive census's input replay): live segments, the first live frame of a leg takes row 0, the
// j-th live frame takes row j, a leg start takes the next segment, a clock that does not track is counted and re-synchronised inside +-kResync rows, and past the end of a segment the
// lever is left alone.
#include <cstdio>
#include <cstdlib>
#include <string>
#include "gamelogic/lever_replay.h"

static int g_fail = 0;
#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__); \
            std::printf("\n"); \
            g_fail++; \
        } \
    } while (0)

int main() {
    const std::string path = std::string(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : ".") + "/lever_replay_test_table.txt";
    {
        FILE* f = std::fopen(path.c_str(), "w");
        if (!f) { std::printf("cannot write %s\n", path.c_str()); return 2; }
        std::fputs("# test\nseg 0\n99 59 0 9\n100 0 0 9\n100 1 5 0\n100 2 5 0\n100 3 0 3\nseg 1\n200 57 0 0\n200 58 5 0\n200 59 5 0\n201 0 0 1\nseg 2\n300 0 0 0 100 0.001 0.5 0.25 -0.125\n300 1 0 0 80 0.002 0.5 0.25 -0.124\n300 2 0 0 100 0.003 0.5 0.25 -0.123\ntail 2\n300 3 0 9 100 0.004 0.5 0 -0.122\n300 4 0 9 100 0.005 0 0 -0.121\n", f);
        std::fclose(f);
    }
    dgf::lever::Replay r;
    CHECK(r.load(path.c_str()), "load");
    CHECK(r.segments() == 3, "segments %d", r.segments());
    int n = -1, b = -1;
    // leg 1: row 0 is the transition frame; the first live-starting frame takes row 1, the following frames rows 2, 3, 4
    CHECK(r.next(true, n, b) && n == 0 && b == 9 && r.row() == 1, "row1 %d %d (row %d)", n, b, r.row());
    CHECK(r.check(100, 0) == 0, "clock row1");
    CHECK(r.next(false, n, b) && n == 5 && b == 0, "row2 %d %d", n, b);
    CHECK(r.check(100, 1) == 0, "clock row2");
    // the port's clock runs one tick ahead (a missed frame): re-synchronised to row 4
    CHECK(r.next(false, n, b) && n == 5 && b == 0, "row3 %d %d", n, b);
    CHECK(r.check(100, 3) == 1 && r.row() == 4 && r.mismatches() == 1, "resync to row 4 (row %d, mismatches %d)", r.row(), r.mismatches());
    // past the end of the segment: no lever, counted
    CHECK(!r.next(false, n, b), "past the end");
    CHECK(r.pastEnd() == 1, "pastEnd %d", r.pastEnd());
    // leg 2 (a live edge): segment 1 row 1, the clock wraps 59 -> 0 inside the segment
    CHECK(r.next(true, n, b) && r.currentSegment() == 1 && n == 5 && b == 0, "seg1 row1");
    CHECK(r.check(200, 58) == 0, "seg1 clock 1");
    CHECK(r.next(false, n, b) && r.check(200, 59) == 0, "seg1 clock 2");
    CHECK(r.next(false, n, b) && n == 0 && b == 1 && r.check(201, 0) == 0, "seg1 wrap");
    // a clock that matches no row within the window is reported (9999), the row is kept
    CHECK(!r.next(false, n, b), "seg1 end");
    CHECK(r.check(999, 9) == 0, "no row: nothing to compare");
    // seg 2 has the optional life / acomp columns: the first live-starting frame is row 1 (the leg start: life 80 is set), row 2 raises the life back to 100 (restore) and carries acomp 0.003
    int lv = -1; float ac = 0.0f;
    CHECK(r.next(true, n, b) && r.lifeRestore(lv) && lv == 80 && r.acomp(ac) && ac > 0.0019f && ac < 0.0021f, "seg2 row1 sets the life at the leg start (life %d, acomp %g)", lv, ac);
    CHECK(r.next(false, n, b) && r.lifeRestore(lv) && lv == 100 && r.acomp(ac) && ac > 0.0029f && ac < 0.0031f, "seg2 row2 life restore %d acomp %g", lv, ac);
    // seg 2 rows carry the sway offset and the cloud phase too (columns 7..9); the frames AFTER the segment (the tail) are addressed by the live-edge row index: the segment has 3 rows, so j = 3 is
    // tail row 0 and j = 4 is tail row 1; before the end and past the tail there is no row
    CHECK(r.currentRow().hasSway && r.currentRow().swx == 0.5f && r.currentRow().swy == 0.25f && r.currentRow().roty == -0.123f, "seg2 row2 sway columns");
    dgf::lever::Row tr;
    CHECK(!r.tailRow(2, 2, tr), "j = 2 is a live row, not a tail row");
    CHECK(r.tailRow(2, 3, tr) && tr.hasSway && tr.swx == 0.5f && tr.swy == 0.0f && tr.hasAcomp && tr.acomp > 0.0039f && tr.acomp < 0.0041f && tr.roty == -0.122f, "tail row 0");
    CHECK(r.tailRow(2, 4, tr) && tr.swx == 0.0f && tr.roty == -0.121f, "tail row 1");
    CHECK(!r.tailRow(2, 5, tr), "past the tail");
    CHECK(!r.tailRow(0, 5, tr) && !r.tailRow(3, 5, tr) && !r.tailRow(-1, 5, tr), "a segment without a tail / no such segment");
    // seg 0 rows carry no columns: no restore, no acomp
    // a fourth live edge with no segment left
    CHECK(!r.next(true, n, b), "no fourth segment");
    std::remove(path.c_str());
    if (g_fail) { std::printf("%d failure(s)\n", g_fail); return 1; }
    std::printf("lever_replay_test OK\n");
    return 0;
}
