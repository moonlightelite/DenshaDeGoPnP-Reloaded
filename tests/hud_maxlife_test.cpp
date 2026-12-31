// hud_maxlife_test.cpp - the life widget's maximum comes from the run (getMaxLife 0x1cbefc), not from the feed's default.
//
// getMaxLife() = ScoreTbl[(Enjoy flag) * 0x43 + tier] (Ghidra and Binary Ninja): 100 / 90 / 80 / 70 / 50 by the diagram's difficulty tier. initGameSp calls
// setLifeInfo(&life, getMaxLife()); initLife 0x1d0fe8 shows only ceil(maxLife / 10) back-row icons and procLife's colour ramp is keyed on maxLife / 2. The HUD feed
// (HudFeed::maxLife) kept its default 100 whatever the run, so a tier 2 run (Tokaido 58, start life 80) drew ten dark slots and the ramp of a 100-point life, where the
// original shows eight slots and a greener fill (original frame orig/sx_L3R15 of the route audit).
#include <cstdio>
#include <cstring>
#include <new>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/diagram_meta_data.h"
#include "graphics/hud_gamesp.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

int main() {
    std::memset(static_cast<void*>(&gs), 0, sizeof(gs));
    new (&gs) GameState();
    nativeGameSession() = &gs;

    // the feed follows the run's maximum
    for (int mx : {100, 90, 80, 70, 50}) {
        gs.maxLife = mx;
        gs.score.life = mx - 20;
        hudsp::hudFeedUpdate(gs);
        CHECK(hudsp::hudFeed().maxLife == mx, "the feed carries GameState::maxLife");
        CHECK(hudsp::hudFeed().life == mx - 20, "the feed carries the life");
    }

    // the maximum the run latches is the tier's start value (main.cpp startDiagramRun: scoreTableStartValue(row, tier)): Tokaido 58 (global diagram 58) is tier 2 = 80
    CHECK(kDiagramDifficultyTier[58] == 2, "Tokaido 58 is difficulty tier 2");
    CHECK(scoreTableStartValue(0, 2) == 80, "tier 2 starts with 80 life");
    CHECK(scoreTableStartValue(0, 0) == 100 && scoreTableStartValue(0, 1) == 90 && scoreTableStartValue(0, 3) == 70 && scoreTableStartValue(0, 4) == 50, "tiers 0 / 1 / 3 / 4 start with 100 / 90 / 70 / 50");

    if (failures) std::printf("%d FAILURES\n", failures);
    else std::printf("OK\n");
    return failures ? 1 : 0;
}
