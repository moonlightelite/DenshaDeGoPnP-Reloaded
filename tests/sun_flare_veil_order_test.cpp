// sun_flare_veil_order_test.cpp - the sun flare's SunPoly veil is not withdrawn from the HUD box drain (sun_flare_glue.h registerPoly).
//
// The original draws the sprites and the boxes of the 2D pass in ONE list, the larger priority value first: the veil box (priority 0x78) comes after the ghost sprites (0x79), over them,
// and before the HUD sprites (0x41..0x4d). The Tokaido 44 start frame's draw stream: the 23 additive ghost sprites are draws 177..199, the veil (SRC_ALPHA / ONE_MINUS_SRC_ALPHA,
// uColor (0.91, 1, 1, 20/128)) is draw 200. The port's 2D prim path draws a box under the whole sprite batch, so the veil has to go through hudsp::polyDrain (its owner decision puts a box with
// a sprite behind it into the batch, in the original's place): polyDrainSkip must stay empty.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/hud_gamesp.h"
#include "render/sun_flare_glue.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

int main() {
    hudsp::polyGhostForce() = 0;
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(8);
    initSprPool(4);
    CHECK(gs.polyBuff && gs.entry1, "pools allocated");

    sunflare::Run r;
    r.polyColour = 0x00808074u;
    sunflare::registerPoly(r);
    CHECK(sunflare::polySlot() != nullptr, "the veil box is registered in the poly pool");
    CHECK(gfx::spritedrain::polyDrainSkip() == nullptr, "the veil box is not withdrawn from the HUD box drain (DGF_SUN_POLY_ORDER default on)");
    sunflare::releasePoly();
    CHECK(gfx::spritedrain::polyDrainSkip() == nullptr, "releasePoly leaves the skip empty");

    std::printf("%s\n", failures ? "FAILED" : "all sun flare veil-order checks passed");
    return failures ? 1 : 0;
}
