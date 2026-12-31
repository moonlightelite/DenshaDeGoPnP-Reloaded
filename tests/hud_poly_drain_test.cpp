// hud_poly_drain_test.cpp - the box pool of the HUD (initPoly 0x1ae089, entryFastBox1 0x1ac01c, sortPoly 0x1ae0d0 4-colour
// path, __cancelentry1 0x1abe6c): an axis-aligned box drains as one scaled sprite, a triangle (the speedometer pie,
// hud_speedmeter.h smMeterCircle: v3 == v1) is filled as pixel rows, and cancelEntry1 releases the slots on a 64-bit host
// (the ledger holds the low 32 bits of the slot address, which is not in the sprite sidecar).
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

static void box(uint32_t* poly, int x0, int y0, int x1, int y1, uint32_t col) {
    std::memset(poly, 0, 19 * 4);
    poly[0] = 0x1000;  poly[1] = 0x4b;  poly[4] = col;
    poly[2] = x0; poly[3] = y0; poly[5] = x1; poly[6] = y0; poly[8] = x0; poly[9] = y1; poly[11] = x1; poly[12] = y1;
}

int main() {
    hudsp::polyGhostForce() = 0;   // the retained-node ghosts have their own test (hud_poly_ghost_test.cpp); this one checks the live drain only
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(8);
    initSprPool(4);   // allocates the entry1 ledger
    CHECK(gs.polyBuff && gs.entry1, "pools allocated");

    uint32_t p[19];
    namespace sb = dgf::gfx::spritebatch;
    std::vector<sb::SpriteDrawRec> out;

    // 1. axis-aligned box: one sprite, pos (10,20), scale (20,4), colour bytes * 2/255 clamped
    box(p, 10, 20, 30, 24, 0x80402010u);
    entryFastBox1(nullptr, p);
    CHECK(gs.entry1cnt == 1, "ledger entry written");
    hudsp::polyDrain(out, 7);
    CHECK(out.size() == 1, "axis box -> one sprite");
    if (out.size() == 1) {
        CHECK(out[0].cmd.posX == 10.0f && out[0].cmd.posY == 20.0f, "box pos");
        CHECK(out[0].cmd.scaleX == 20.0f && out[0].cmd.scaleY == 4.0f, "box scale");
        CHECK(out[0].cmd.colorA == 1.0f && out[0].cmd.colorR > 0.12f && out[0].cmd.colorR < 0.13f, "box colour");
    }
    // 2. the 64-bit cancel: the slot is released
    hudsp::cancelEntry1();
    CHECK(gs.entry1cnt == 0, "ledger cleared");
    out.clear();
    hudsp::polyDrain(out, 7);
    CHECK(out.empty(), "cancelEntry1 released the box slot");

    // 3. triangle v0=(0,0) v1=(8,0) v2=(0,8) v3=v1: pixel centres with x + y < 7 -> 28 pixels in rows of 7..1
    std::memset(p, 0, sizeof(p));
    p[0] = 0x1000; p[1] = 0x4b; p[4] = 0x80207080u;
    p[2] = 0; p[3] = 0; p[5] = 8; p[6] = 0; p[8] = 0; p[9] = 8; p[11] = 8; p[12] = 0;
    entryFastBox1(nullptr, p);
    out.clear();
    hudsp::polyDrain(out, 7);
    int px = 0;
    for (const auto& r : out) px += static_cast<int>(r.cmd.scaleX * r.cmd.scaleY);
    CHECK(out.size() == 7, "triangle -> 7 rows");
    CHECK(px == 28, "triangle covers 28 pixel centres");
    hudsp::cancelEntry1();
    out.clear();
    hudsp::polyDrain(out, 7);
    CHECK(out.empty(), "triangle slot released");

    // 4. one owner path per record (sortPoly's DALPrimAdd list against the sprite batch). The batch paints the larger depth value first (gl_renderer.h
    // writeSpriteBatchPackets; the original's recorded draw order is the same), so a box whose depth value is below some sprite's is drawn after it, over it, and
    // belongs to the batch, its prim command withdrawn (DGF_POLY_OWNER_BEHIND, the departure intro's closing letterbox bars over the HUD's top row); a box
    // behind every sprite is the batch's too (its place in the sort); a record without a prim command is the batch's alone. With no sprite pending the prim
    // path keeps the record (nothing to order against).
    {
        namespace dg = dgf::gfx;
        auto primFor = [](const uint32_t* poly) {
            dg::DALPrimCommand c;
            c.drawPriority = static_cast<float>(static_cast<int32_t>(poly[1])) * 0.00390625f;
            const int idx[8] = {2, 3, 5, 6, 8, 9, 11, 12};
            for (int k = 0; k < 8; ++k) c.point[k] = static_cast<int16_t>(poly[idx[k]]);
            return c;
        };
        sb::SpriteDrawRec spr{};
        spr.cmd.depth = 0.25f;                       // the only pending sprite
        sb::SpritePendingDraws().push_back(spr);
        dg::primCommandList().clear();

        uint32_t front[19], behind[19], alone[19];
        box(front, 0, 0, 40, 40, 0x80402010u);  front[1] = 0x20;     // depth 0.125 < 0.25: drawn after the sprite, over it
        box(behind, 50, 0, 90, 4, 0x80402010u); behind[1] = 0x4b;    // depth 0.293 > 0.25: drawn before the sprite
        box(alone, 100, 0, 140, 4, 0x80402010u); alone[1] = 0x4b;
        entryFastBox1(nullptr, front);
        entryFastBox1(nullptr, behind);
        entryFastBox1(nullptr, alone);
        dg::DALPrimAdd(primFor(front));
        dg::DALPrimAdd(primFor(behind));             // 'alone' has no prim command
        out.clear();
        hudsp::polyDrain(out, 7);
        CHECK(out.size() == 3, "owner: the box over the sprite, the box behind it and the command-less box all go to the batch");
        CHECK(dg::primCommandList().empty(), "owner: the batch's boxes withdraw their prim commands");
        hudsp::cancelEntry1();
        dg::primCommandList().clear();

        // with no sprite pending the prim path keeps the record
        sb::SpritePendingDraws().clear();
        uint32_t lone[19];
        box(lone, 0, 0, 40, 40, 0x80402010u);  lone[1] = 0x20;
        entryFastBox1(nullptr, lone);
        dg::DALPrimAdd(primFor(lone));
        out.clear();
        hudsp::polyDrain(out, 7);
        CHECK(out.empty() && dg::primCommandList().size() == 1, "owner: no sprite to order against: the prim path keeps the box");
        hudsp::cancelEntry1();
        sb::SpritePendingDraws().clear();
        dg::primCommandList().clear();
        out.clear();
    }

    if (failures == 0) std::printf("hud_poly_drain_test: OK\n");
    return failures ? 1 : 0;
}
