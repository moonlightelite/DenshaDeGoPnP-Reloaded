// hud_poly_gradient_test.cpp - the per-vertex colour quads of the box pool (sortPoly 0x1ae0d0 bit 13 records = DALPrimAdd 0x19b814 primType 2 commands, drawn by
// DALPrimDraw 0x19da24 as two triangles with a colour per vertex): hudsp::polyDrain gives the sprite batch ONE corner record per quad (SpriteDrawRec::corner, the batch
// writer draws the two triangles, render/sprite_corner_quad.h) instead of a fill of 4 x 4 cells, in the batch's painter order slot. The station-result panel's two grade bars
// (original frame gs3_f039 records 36 / 37 = draws 127 / 128: the 295 x 23 boxes at the canvas positions (0,285) and (304,285), white -> green / white -> yellow, alpha
// 0x30 * 2/255 = 0.3765 at every corner) were 2 x 444 = 888 cells. DGF_POLY_GRADIENT_QUAD=0 (polyGradientForce() = 0 here) restores the cells.
#include <algorithm>
#include <cmath>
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
namespace sb = dgf::gfx::spritebatch;

// the entryFastBox input poly (entryFastBox 0x1ae870 copies it to the 0x7c record): flags, depth, v0 (x,y), c0, v1, c1, v2, c2, v3, c3
static void quad(uint32_t* poly, uint32_t flags, uint32_t depth, int x0, int y0, int x1, int y1, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3) {
    std::memset(poly, 0, 19 * 4);
    poly[0] = flags; poly[1] = depth;
    poly[2] = x0; poly[3] = y0; poly[4] = c0;
    poly[5] = x1; poly[6] = y0; poly[7] = c1;
    poly[8] = x0; poly[9] = y1; poly[10] = c2;
    poly[11] = x1; poly[12] = y1; poly[13] = c3;
}
static uint32_t col(int r, int g, int b, int a) { return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) | (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(a) << 24); }
static float chan(int byte) { const float v = static_cast<float>(byte) * 0.007843138f; return v > 1.0f ? 1.0f : v; }   // 0x3c008081 (2/255), clamped to 1.0 (sortPoly 0x1ae0fe)
static bool feq(float a, float b) { return std::fabs(a - b) < 1e-6f; }

int main() {
    hudsp::polyGhostForce() = 0;   // the retained-node ghosts have their own test (hud_poly_ghost_test.cpp)
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(8);
    initSprPool(4);
    CHECK(gs.polyBuff && gs.entry1, "pools allocated");

    // the bytes of the original's recorded colours: white = 0x80 (0x80 * 2/255 clamps to 1.0), green = (0x52, 0x70, 0x5f) = (0.643, 0.878, 0.745), yellow = (0x80, 0x80, 0x4e) = (1, 1, 0.612)
    const uint32_t cw = col(0x80, 0x80, 0x80, 0x30), cg = col(0x52, 0x70, 0x5f, 0x30), cy = col(0x80, 0x80, 0x4e, 0x30);
    const uint32_t kFlags = 0x2000u;   // sortPoly 0x1ae0d0 `uVar8 << 0x12 < 0` = bit 13, bit 12 clear: the per-vertex colour path (primType 2)
    const uint32_t kDepth = 0x2a;      // __putgradebase's depth 0x2a / 0x2b (gl_renderer.h: 0.164 - 0.168)
    std::vector<sb::SpriteDrawRec> out;

    // 1. the panel's two grade bars: ONE corner record each, the four corner colours, the box placement of the flat record
    {
        gs.polySearch = nullptr;   // slots are taken from the pool start (entryFastBox 0x1ae870 searches on from polySearch and wraps): the pool order is the entry order
        uint32_t left[19], right[19];
        quad(left, kFlags, kDepth, 0, 285, 295, 308, cw, cg, cw, cg);
        quad(right, kFlags, kDepth, 304, 285, 599, 308, cw, cy, cw, cy);
        entryFastBox1(nullptr, left);
        entryFastBox1(nullptr, right);
        hudsp::polyGradientForce() = -1;   // the default: on
        out.clear();
        hudsp::polyDrain(out, 7);
        CHECK(hudsp::polyGradientQuadOn(), "default: DGF_POLY_GRADIENT_QUAD on");
        CHECK(out.size() == 2, "two grade bars -> two batch records (not 888 cells)");
        if (out.size() == 2) {
            const sb::SpriteDrawRec& a = out[0];
            CHECK(a.corner && out[1].corner, "records are corner records");
            CHECK(a.cmd.texHandle == 7 && a.cmd.width == 1 && a.cmd.height == 1, "the 1 x 1 white page, like the flat box record");
            CHECK(a.cmd.posX == 0.0f && a.cmd.posY == 285.0f && a.cmd.scaleX == 295.0f && a.cmd.scaleY == 23.0f, "left bar placement (0,285) 295 x 23");
            CHECK(out[1].cmd.posX == 304.0f && out[1].cmd.posY == 285.0f && out[1].cmd.scaleX == 295.0f && out[1].cmd.scaleY == 23.0f, "right bar placement (304,285) 295 x 23");
            CHECK(a.cmd.depth == static_cast<float>(kDepth) * 0.00390625f, "depth = rec[8] / 256 (sortPoly 0x1ae102)");
            // corner order: c0 top-left rec[0x1c], c1 top-right rec[0x28], c2 bottom-left rec[0x34], c3 bottom-right rec[0x40] (DALPrimDraw: T1 {c0,c1,c3}, T2 {c0,c2,c3})
            bool ok = true;
            const int wb[4] = {0x80, 0x80, 0x80, 0x30}, gb[4] = {0x52, 0x70, 0x5f, 0x30}, yb[4] = {0x80, 0x80, 0x4e, 0x30};
            for (int b = 0; b < 4; ++b) {
                ok = ok && feq(a.cornerColor[0][b], chan(wb[b])) && feq(a.cornerColor[1][b], chan(gb[b])) && feq(a.cornerColor[2][b], chan(wb[b])) && feq(a.cornerColor[3][b], chan(gb[b]));
                ok = ok && feq(out[1].cornerColor[0][b], chan(wb[b])) && feq(out[1].cornerColor[1][b], chan(yb[b])) && feq(out[1].cornerColor[2][b], chan(wb[b])) && feq(out[1].cornerColor[3][b], chan(yb[b]));
            }
            CHECK(ok, "the four corner colours = the record's bytes * 2/255, clamped to 1.0");
            CHECK(feq(a.cornerColor[1][0], 0.6431373f) && feq(a.cornerColor[1][1], 0.8784314f) && feq(a.cornerColor[1][2], 0.7450980f) && feq(a.cornerColor[1][3], 0.3764706f),
                  "the green corner is the recorded (0.643, 0.878, 0.745, 0.376)");
            CHECK(a.cornerColor[0][0] == 1.0f && a.cornerColor[0][3] == a.cornerColor[3][3], "white clamps to 1.0, alpha equal at every corner");
        }
        // 2. the opt-out: the cells of the bilinear colour (4 x 4 px: ceil(295 / 4) * ceil(23 / 4) = 74 * 6 = 444 per bar)
        hudsp::polyGradientForce() = 0;
        CHECK(!hudsp::polyGradientQuadOn(), "DGF_POLY_GRADIENT_QUAD=0 switches the corner record off");
        std::vector<sb::SpriteDrawRec> cells;
        hudsp::polyDrain(cells, 7);
        CHECK(cells.size() == 888, "opt-out: 2 x 444 = 888 cells (the measured port-only record count of the panel)");
        bool anyCorner = false;
        double area = 0.0;
        for (const auto& r : cells) { anyCorner = anyCorner || r.corner; area += static_cast<double>(r.cmd.scaleX) * r.cmd.scaleY; }
        CHECK(!anyCorner, "opt-out: plain sprite cells");
        CHECK(std::fabs(area - 2.0 * 295.0 * 23.0) < 1e-3, "opt-out: the cells cover both bars exactly");
        if (!cells.empty()) {
            // the first cell is the 4 x 4 at the top-left: the bilinear colour at its centre (tx = 2/295, ty = 2/23)
            const float tx = 2.0f / 295.0f;
            CHECK(std::fabs(cells[0].cmd.colorR - (1.0f + (chan(0x52) - 1.0f) * tx)) < 1e-5f, "opt-out: bilinear colour of the first cell");
        }
        hudsp::polyGradientForce() = -1;
        hudsp::cancelEntry1();
        out.clear();
        hudsp::polyDrain(out, 7);
        CHECK(out.empty(), "slots released");
    }

    // 3. four equal corner colours stay the flat box (the display fade's __hide record); four alphas of 0 are still ONE corner record (no alpha test in sortPoly 0x1ae0d0 /
    // DALPrimDraw 0x19da24: the original issues the draw, and an invisible record keeps the owner path whole); a skewed quad is skipped as before
    {
        gs.polySearch = nullptr;
        uint32_t flat[19], clear[19], skew[19];
        quad(flat, kFlags, kDepth, 10, 20, 30, 24, cw, cw, cw, cw);
        quad(clear, kFlags, kDepth, 10, 40, 30, 44, col(0x80, 0x10, 0x10, 0), col(0x10, 0x80, 0x10, 0), col(0x10, 0x10, 0x80, 0), col(0x80, 0x80, 0x80, 0));
        quad(skew, kFlags, kDepth, 10, 60, 30, 64, cw, cg, cw, cg);
        skew[6] = 62;   // v1.y != v0.y: not an axis-aligned quad
        entryFastBox1(nullptr, flat);
        entryFastBox1(nullptr, clear);
        entryFastBox1(nullptr, skew);
        out.clear();
        hudsp::polyDrain(out, 7);
        CHECK(out.size() == 2, "flat box + the alpha-0 gradient (the skewed quad draws nothing)");
        if (out.size() == 2) {
            CHECK(!out[0].corner && out[0].cmd.posX == 10.0f && out[0].cmd.scaleX == 20.0f && out[0].cmd.scaleY == 4.0f, "equal corner colours: one flat box, not a corner record");
            CHECK(out[1].corner && out[1].cornerColor[0][3] == 0.0f && out[1].cornerColor[3][3] == 0.0f && out[1].cmd.posY == 40.0f, "four alphas of 0: still one corner record");
        }
        hudsp::cancelEntry1();
        out.clear();
    }

    // 4. painter order: the corner record sits where its cells did, between the same neighbours. The batch (gl_renderer.h writeSpriteBatchPackets) stable-sorts by depth
    // value, larger first; the boxes are inserted ahead of the sprites (main.cpp) and keep the pool's order: flat box A, the gradient bar, flat box B (same depth, as in the
    // original's draws 117 .. 128), the textured sprites around them (draw 129 comes after: the sprite depth is below the boxes').
    {
        gs.polySearch = nullptr;
        uint32_t boxA[19], bar[19], boxB[19];
        quad(boxA, 0x1000u, kDepth, 0, 476, 295, 486, cw, cw, cw, cw);
        quad(bar, kFlags, kDepth, 0, 285, 295, 308, cw, cg, cw, cg);
        quad(boxB, 0x1000u, kDepth, 0, 528, 295, 538, cw, cw, cw, cw);
        entryFastBox1(nullptr, boxA);
        entryFastBox1(nullptr, bar);
        entryFastBox1(nullptr, boxB);
        std::vector<sb::SpriteDrawRec> boxes;
        hudsp::polyDrain(boxes, 7);
        CHECK(boxes.size() == 3, "A, bar, B -> three batch records");
        sb::SpriteDrawRec behind{}, above{};
        behind.cmd.depth = 0.25f;   // larger depth value: drawn before the boxes
        above.cmd.depth = 0.10f;    // smaller: drawn after them (the textured sprite 129)
        std::vector<sb::SpriteDrawRec> pend = {behind, above};
        pend.insert(pend.begin(), boxes.begin(), boxes.end());
        std::vector<const sb::SpriteDrawRec*> ordered;
        for (const auto& r : pend) ordered.push_back(&r);
        std::stable_sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) { return a->cmd.depth > b->cmd.depth; });
        // the painter sequence by what each record is: the sprite behind (depth 0.25), box A (y 476), the gradient bar (y 285, corner), box B (y 528), the sprite in front (0.10)
        std::vector<int> seq;
        for (const auto* r : ordered) seq.push_back(r->cmd.depth == 0.25f ? 0 : r->cmd.depth == 0.10f ? 4 : r->corner ? 2 : r->cmd.posY == 476.0f ? 1 : r->cmd.posY == 528.0f ? 3 : -1);
        CHECK(seq == std::vector<int>({0, 1, 2, 3, 4}), "painter order: sprite(0.25), box A, gradient bar (corner record), box B, sprite(0.10)");
        int corners = 0;
        for (const auto& r : boxes) corners += r.corner ? 1 : 0;
        CHECK(corners == 1, "only the bar is a corner record");
        hudsp::cancelEntry1();
    }

    // 5. one owner path per record (hud_poly_drain_test case 4): a gradient bar above some sprite is the batch's and its prim command (DALPrimAdd of sortPoly) is withdrawn;
    // with no sprite pending the prim path (writePrimPackets, the exact two triangles) keeps it
    {
        namespace dg = dgf::gfx;
        auto primFor = [](const uint32_t* poly) {
            dg::DALPrimCommand c;
            c.drawPriority = static_cast<float>(static_cast<int32_t>(poly[1])) * 0.00390625f;
            const int idx[8] = {2, 3, 5, 6, 8, 9, 11, 12};
            for (int k = 0; k < 8; ++k) c.point[k] = static_cast<int16_t>(poly[idx[k]]);
            return c;
        };
        uint32_t bar[19];
        quad(bar, kFlags, kDepth, 0, 285, 295, 308, cw, cg, cw, cg);
        entryFastBox1(nullptr, bar);
        dg::primCommandList().clear();
        dg::DALPrimAdd(primFor(bar));
        sb::SpriteDrawRec spr{};
        spr.cmd.depth = 0.25f;
        sb::SpritePendingDraws().push_back(spr);
        out.clear();
        hudsp::polyDrain(out, 7);
        CHECK(out.size() == 1 && out[0].corner, "owner: the bar behind a sprite is one corner record of the batch");
        CHECK(dg::primCommandList().empty(), "owner: its prim command is withdrawn");
        hudsp::cancelEntry1();

        sb::SpritePendingDraws().clear();
        entryFastBox1(nullptr, bar);
        dg::primCommandList().clear();
        dg::DALPrimAdd(primFor(bar));
        out.clear();
        hudsp::polyDrain(out, 7);
        CHECK(out.empty() && dg::primCommandList().size() == 1, "owner: no sprite to order against: the prim path keeps the bar");
        hudsp::cancelEntry1();
        dg::primCommandList().clear();
        out.clear();
    }

    if (failures == 0) std::printf("hud_poly_gradient_test: OK\n");
    return failures ? 1 : 0;
}
