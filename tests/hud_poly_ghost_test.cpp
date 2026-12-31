// hud_poly_ghost_test.cpp - the retained prim nodes of the box drain (hud_gamesp.h polyGhostOn): sortPoly 0x1ae0d0 -> DALPrimAdd -> DALPrimDraw 0x19da24 finds a node by the
// key {screen, scale, point[8], primType}; a record whose vertices change gets a new node and the node of the previous key stays alive (drawn with its last flush's
// properties) for one more frame; a colour-only change keeps the node; a record that is not drawn any more leaves its node for one frame. The ghosts are drawn
// ahead of the live records (the original's recorded draw order at equal depth: the older node first). The numbers are the closing route panel's letterbox bars of the
// departure intro (original frames p1_402 / p1_403 / p1_404: 135.4 -> 125.1 -> 114.9 px, the previous pair drawn first).
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/hud_gamesp.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;
static int g_clock = 0;

static void box(uint32_t* poly, int x0, int y0, int x1, int y1, uint32_t col, uint32_t depth = 0x28) {
    std::memset(poly, 0, 19 * 4);
    poly[0] = 0x1000;  poly[1] = depth;  poly[4] = col;
    poly[2] = x0; poly[3] = y0; poly[5] = x1; poly[6] = y0; poly[8] = x0; poly[9] = y1; poly[11] = x1; poly[12] = y1;
}

// one tick: the boxes are entered, drained, and cancelled like the host's per-frame chain
static std::vector<gfx::spritebatch::SpriteDrawRec> tick(const std::vector<std::array<uint32_t, 19>>& boxes) {
    for (const auto& b : boxes) entryFastBox1(nullptr, const_cast<uint32_t*>(b.data()));
    std::vector<gfx::spritebatch::SpriteDrawRec> out;
    hudsp::polyDrain(out, 7);
    hudsp::cancelEntry1();
    ++g_clock;
    return out;
}
static std::array<uint32_t, 19> mk(int x0, int y0, int x1, int y1, uint32_t col, uint32_t depth = 0x28) {
    std::array<uint32_t, 19> a;
    box(a.data(), x0, y0, x1, y1, col, depth);
    return a;
}

int main() {
    hudsp::polyGhostForce() = 1;
    hudsp::polyGhostClock = [] { return g_clock; };
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(16);
    initSprPool(8);
    CHECK(gs.polyBuff && gs.entry1, "pools allocated");
    const uint32_t black = 0xff000000u;

    // 1. a static box: drawn once, tick after tick
    auto o = tick({mk(0, 0, 100, 135, black)});
    CHECK(o.size() == 1, "first tick: one box");
    o = tick({mk(0, 0, 100, 135, black)});
    CHECK(o.size() == 1, "static box: no ghost");

    // 2. its bottom edge moves (135 -> 125 -> 115): the node of the last tick's key is drawn first, then the live box
    o = tick({mk(0, 0, 100, 125, black)});
    CHECK(o.size() == 2, "a changed box draws twice");
    if (o.size() == 2) {
        CHECK(o[0].cmd.scaleY == 135.0f && o[1].cmd.scaleY == 125.0f, "the previous tick's box first, the live one second");
        CHECK(o[0].cmd.depth == o[1].cmd.depth, "both at the box's depth");
    }
    o = tick({mk(0, 0, 100, 115, black)});
    CHECK(o.size() == 2 && o[0].cmd.scaleY == 125.0f && o[1].cmd.scaleY == 115.0f, "the ghost is the previous tick's record, not the first one");

    // 3. a box that does not change any more: the ghost goes
    o = tick({mk(0, 0, 100, 115, black)});
    CHECK(o.size() == 1 && o[0].cmd.scaleY == 115.0f, "a box that stopped changing draws once again");

    // 4. a colour-only change keeps the node: no ghost
    o = tick({mk(0, 0, 100, 115, 0x80000000u)});
    CHECK(o.size() == 1, "a colour-only change draws once");
    o = tick({mk(0, 0, 100, 115, 0x40000000u, 0x30)});
    CHECK(o.size() == 1, "a depth-only change draws once");

    // 5. a box that is not drawn any more is drawn one more frame with the properties of its last flush, then it is gone
    o = tick({});
    CHECK(o.size() == 1 && o[0].cmd.scaleY == 115.0f && o[0].cmd.colorA > 0.45f && o[0].cmd.colorA < 0.55f, "a cancelled box leaves its node for one frame (last colour)");
    o = tick({});
    CHECK(o.empty(), "...and not longer");

    // 6. a box that is new has no ghost; two identical boxes keep two nodes
    o = tick({mk(10, 10, 50, 20, black), mk(10, 10, 50, 20, black)});
    CHECK(o.size() == 2, "two identical new boxes: two draws");
    o = tick({mk(10, 10, 50, 20, black), mk(10, 10, 50, 20, black)});
    CHECK(o.size() == 2, "two identical boxes keep their two nodes");
    o = tick({mk(10, 10, 50, 20, black)});
    CHECK(o.size() == 2, "one of the two went: its node draws one more frame");
    o = tick({mk(10, 10, 50, 20, black)});
    CHECK(o.size() == 1, "...and then the single node");

    tick({});
    tick({});
    // 7. the five navi marks of the intro: all slide, each gets its ghost, in the pool's order
    std::vector<std::array<uint32_t, 19>> marks;
    for (int i = 0; i < 5; ++i) marks.push_back(mk(1334, 280 + 40 * i, 1382, 284 + 40 * i, 0x10000000u));
    o = tick(marks);
    CHECK(o.size() == 5, "five new marks: five draws");
    for (int i = 0; i < 5; ++i) marks[i] = mk(1290, 280 + 40 * i, 1338, 284 + 40 * i, 0x20000000u);
    o = tick(marks);
    CHECK(o.size() == 10, "five sliding marks: ten draws");
    if (o.size() == 10) {
        bool order = true;
        for (int i = 0; i < 5; ++i) order = order && o[i].cmd.posX == 1334.0f && o[5 + i].cmd.posX == 1290.0f;
        CHECK(order, "the five previous marks first, then the five live ones");
    }
    tick({});
    tick({});

    // 8. the nodes are dropped when the drain was not called for more than 2 swaps (a HUD that came back has none)
    o = tick({mk(0, 0, 100, 135, black)});
    g_clock += 5;
    o = tick({mk(0, 0, 100, 125, black)});
    CHECK(o.size() == 1, "stale retained set: no ghost after a long gap");

    // 9. opt-out
    hudsp::polyGhostForce() = 0;
    tick({mk(0, 0, 100, 135, black)});
    o = tick({mk(0, 0, 100, 125, black)});
    CHECK(o.size() == 1, "DGF_POLY_GHOST=0: the live box only");

    if (failures == 0) std::printf("hud_poly_ghost_test: OK\n");
    return failures ? 1 : 0;
}
