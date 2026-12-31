// end_hold_test.cpp - the End mode's hand-over frames of the game-over Continue (gamelogic/end_hold.h): B active, C and D inactive, E active and the seat, then F = the first intro tick.
// Evidence: the original's nrc2 hold (Yamanote 01, Continue "Yes"): timeline rows L 7711 .. 7715 (mmm 4, 4, 4, 0, 1) and rand.log (one libc draw at rows 7711, 7714, 7715; none at 7712, 7713).
#include <cstdio>

#include "gamelogic/end_hold.h"

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

int main() {
    using namespace dgf::endhold;
    CHECK(activeResult(1) == 1, "B (endMapFunc(-1)) is an active frame: one _addviewcant draw");
    CHECK(activeResult(2) == 0 && activeResult(3) == 0, "C and D (changeStation's waiting frames) are not active: no draw");
    CHECK(activeResult(4) == 1, "E (setMainMapMode(0) -> initMapFunc) is an active frame: one draw");
    CHECK(!seatDue(1) && !seatDue(2) && !seatDue(3), "the seat is not made in B, C or D");
    CHECK(seatDue(4), "the seat is made at the end of E: the next frame is the retry's first intro tick");
    int draws = 0;
    for (int f = 1; f <= 4; ++f) draws += activeResult(f);
    CHECK(draws == 2, "two libc draws in the four End frames (rows 7711 and 7714 of nrc2); the fade-out frame before and the intro tick after draw on their own");
    // the pause menu's "back to the start station" (hold hl3pb: mmm 4 at L 7352 .. 7354, mmm 0 at 7355, no libc draw on any row): the same four frames, none active
    for (int f = 1; f <= 4; ++f) CHECK(activeResult(f, true) == 0, "pause restart: no frame takes the _addviewcant draw");
    CHECK(seatDue(4) && !seatDue(3), "pause restart: the seat is made at the end of the fourth frame as well");
    // hl4 (2026-11-14): C and D run no active block at all (the host's tail skips its state updates: the guide plates of hl3rt2 pr_229 .. pr_232 hold the blink value of B through C and D and
    // step once at E; the pause restart hl3pb pb_150 .. pb_154 shows the same freeze), B and E do run it
    CHECK(!waitFrame(1) && waitFrame(2) && waitFrame(3) && !waitFrame(4), "the waiting frames are C and D: the tail runs in B and E");
    CHECK(waitFrame(2) == (activeResult(2) == 0) && waitFrame(3) == (activeResult(3) == 0), "a Continue's waiting frames are the frames without an active result");
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
