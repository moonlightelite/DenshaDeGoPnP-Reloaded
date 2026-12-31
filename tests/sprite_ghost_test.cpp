// sprite_ghost_test - the retained unused nodes of the last tick (DGF_SPRITE_GHOST, src/graphics/sprite_batch.h).
//
// The original's DALSpriteDraw node key is {screen, texture, crop rect, scale}: a sprite whose scale changes every tick (a title label wiping in) is flushed
// on a new node each tick and the node of the previous key stays alive and drawn one more frame (recorded: the title -> TOP stops tt_165 .. tt_185 draw every
// wiping label twice, the second record one wipe step narrower).  This drives the real tick sequence of the port's loop (sortSprite -> DALSpriteDrawStart,
// then DALSpriteExecCommand) and checks which draws a tick's pending list holds.
#include "../src/graphics/sprite_batch.h"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace dgf::gfx;
using namespace dgf::gfx::spritebatch;

static int g_checks = 0, g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

static SpriteCommand label(float scaleX) {
    SpriteCommand c{};
    c.winMaterialID = 7;
    c.texHandle = 9;
    c.cropW = 0.0f; c.cropH = 6.0f;
    c.posX = 60.0f; c.posY = 118.0f;
    c.width = 104; c.height = 14;
    c.colorR = c.colorG = c.colorB = c.colorA = 1.0f;
    c.depth = 60.0f * 0.00390625f;
    c.scaleX = scaleX; c.scaleY = 1.0f;
    return c;
}

// one logic tick of the port: the drain (DALSpriteAdd per live sprite + DALSpriteDrawStart), then the flush
static std::vector<SpriteDrawRec> tick(const std::vector<SpriteCommand>& live) {
    for (const auto& c : live) DALSpriteAdd(c);
    DALSpriteDrawStart(true);
    DALSpriteExecCommand();
    return SpritePendingDraws();
}

int main() {
    // the hash / compare seams of the pool protocol (the original's ALCalcHash / ALMemCompare): FNV-1a over the key bytes
    drawfamily::s_hash = [](const uint8_t* p, size_t n) -> uint32_t {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; }
        return h;
    };
    drawfamily::s_memcmp = [](const void* a, const void* b, size_t n) { return std::memcmp(a, b, n); };
    static uintptr_t next = 0x1000;
    drawfamily::s_createSprite = []() { return next++; };
    drawfamily::s_setScale = [](uintptr_t, float, float) {};
    drawfamily::s_setScreen = [](uintptr_t, uintptr_t) {};
    drawfamily::s_nodeDraw = [](uintptr_t, int) {};
    drawfamily::s_setScreenFlag = [](uintptr_t) {};

    for (int mode = 0; mode < 2; ++mode) {
        ghostForce() = mode;
        drawfamily::SpriteMap().reset();
        drawfamily::UseSpriteMap().reset();
        SpriteCommandList().clear();
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        SpritePendingDraws().clear();
        const bool on = mode == 1;
        const float u = 1.0f / 16.0f;   // one wipe step (the +0x5c word 0x100 / 0x1000)

        auto p1 = tick({label(1 * u)});
        Check(p1.size() == 1, "first visible tick: one draw (no earlier node, no ghost)");

        auto p2 = tick({label(2 * u)});
        Check(p2.size() == (on ? 2u : 1u), on ? "wipe step 2: the live draw and the node of the previous scale" : "ghost off: the live draw only");
        if (on && p2.size() == 2) {
            Check(p2[0].cmd.scaleX == 1 * u, "the ghost carries the previous tick's scale and comes first");
            Check(p2[1].cmd.scaleX == 2 * u, "the live draw follows");
        }

        auto p3 = tick({label(3 * u)});
        Check(p3.size() == (on ? 2u : 1u), "wipe step 3: still one ghost (the scale-1 node was destroyed by the use-count GC)");
        if (on && p3.size() == 2) Check(p3[0].cmd.scaleX == 2 * u, "the ghost is the previous tick's draw, not the one before");

        auto p4 = tick({label(3 * u)});   // the scale stops changing: the key of the last tick is used again, the stale node of the tick before is destroyed
        Check(p4.size() == 1, "scale settled: the live draw only (the key's own node serves again)");
        auto p5 = tick({label(3 * u)});
        Check(p5.size() == 1, "settled: no ghost any more");

        auto p6 = tick({});   // the sprite leaves
        Check(p6.size() == (on ? 1u : 0u), on ? "a vanished sprite is drawn once more" : "ghost off: nothing");
        auto p7 = tick({});
        Check(p7.empty(), "and then it is gone");
    }
    {   // the node key's ALXYWH is the u16 quad {field08, field0a, width, height} at cmd+8 (DALSpriteExecCommand 0x19d244), not the crop pair at cmd+0x18:
        // a partial icon whose height changes every tick (the life widget, rec[0x24] = fillH) draws its previous node once more; a crop-only change keeps the node
        ghostForce() = 1;
        drawfamily::SpriteMap().reset();
        drawfamily::UseSpriteMap().reset();
        SpriteCommandList().clear();
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        SpritePendingDraws().clear();
        auto icon = [](uint16_t h, float cropH) { SpriteCommand c = label(1.0f); c.width = 24; c.height = h; c.cropH = cropH; return c; };
        auto q1 = tick({icon(4, 22)});
        Check(q1.size() == 1, "icon: first tick one draw");
        auto q2 = tick({icon(6, 22)});
        Check(q2.size() == 2, "icon: the height changed, the previous node draws once more");
        if (q2.size() == 2) Check(q2[0].cmd.height == 4 && q2[1].cmd.height == 6, "icon: the ghost carries last tick's height and comes first");
        auto q3 = tick({icon(6, 22)});
        Check(q3.size() == 1, "icon: height settled, no ghost");
        auto q4 = tick({icon(6, 10)});
        Check(q4.size() == 1, "icon: a crop-only change keeps the node (the crop pair is not in the key)");
    }
    ghostForce() = -1;
    std::printf("sprite_ghost_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails != 0;
}
