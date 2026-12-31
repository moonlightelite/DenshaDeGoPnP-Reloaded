// title_circle_test.cpp - the menu title's ring emblem (graphics/title_circle.h: initTitCircle 0x1fe270, changeTitCircle 0x1fe348,
// procTitCircle 0x1fe37c, __pattern0 0x1fe1f0 / __pattern1 0x1fe230) against the decompiles (Ghidra and Binary Ninja agree) and
// the disassembly of getTransPosXZ (0x1b1ce4: *x = r * sin(ang), *z = -(r * cos(ang))): the initial state, the per-frame steps
// (radius 12, alpha 4, colour 4 per channel, the centre following the radius), the ring positions (the original's pool dumps put the
// three rings at (R sin, -R cos), truncated toward zero, around the centre) and the end of pattern 0 (radius 0: all three rings on
// the centre (60, 55)).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/title_circle.h"
using namespace dgf;
namespace tc = dgf::titcircle;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;
struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head ringHead{0, 104, 104, 0, 0, 0};

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x200);
    initSprAttach(0x20, 0x20);
    initSprMove(0x40);
    initSprShade(0x10);
    tc::hooks().fjHead = [](int id) -> void* { return id == 0x46 ? &ringHead : nullptr; };

    // initTitCircle: titcircle = 0x1e, changed = 0, three rings at 1/3 turns, colour targets (0x50, 0x73, 0x6e), radius field 0x20
    tc::initTitCircle();
    tc::State& s = tc::st();
    CHECK(s.cnt == 0x1e && s.changed == 0, "init: titcircle 0x1e, changed 0");
    CHECK(s.ring[0].angle == 0 && s.ring[1].angle == 0x1000 / 3 && s.ring[2].angle == 0x2000 / 3, "ring base angles 0, 0x1000/3, 0x2000/3");
    for (int k = 0; k < 3; ++k) {
        CHECK(s.ring[k].tr == 0x50 && s.ring[k].tg == 0x73 && s.ring[k].tb == 0x6e && s.ring[k].alpha == 0 && s.ring[k].radius == 0x20,
              "ring colour targets / alpha / radius");
        CHECK(s.ring[k].spr != nullptr && s.ring[k].shade != nullptr, "ring sprite and its shade group");
    }

    // changeTitCircle(0): pattern 0 = radius 300 -> 0, centre (130, 130) -> (60, 55), alpha 0 -> 48 (0x1fe210..0x1fe22f)
    tc::changeTitCircle(0);
    CHECK(s.changed == 1 && s.cnt == 0, "changeTitCircle: changed 1, counter 0");
    CHECK(s.cur[0] == 300 && s.cur[1] == 130 && s.cur[2] == 130 && s.cur[3] == 0, "current = the pattern's start");
    CHECK(s.p1[0] == 0 && s.p1[1] == 60 && s.p1[2] == 55 && s.p1[3] == 48, "target = the pattern's end");

    // The expected (x, y) per tick, from the decompile formulas (see lead notes: tick n: R = 300 - 12 n, centre by the integer
    // interpolation, angle = base + 4 R, position = centre + trunc(R sin, -R cos): the stores at 0x1fe47c / 0x1fe480 follow vcvt.s32.f32, which
    // truncates toward zero). The expected positions are the head rings of the original's pool dumps (mg_tt oLine_51 .. 76: the line list's title
    // circle; tick n = stop 50 + n), exact.
    struct Exp { int n, R, cx, cy, p[3][2]; };
    const Exp exp[] = {
        {1, 288, 128, 127, {{410, 183}, {-61, 343}, {36, -145}}},
        {2, 276, 125, 124, {{398, 157}, {-41, 344}, {18, -130}}},
        {9, 192, 105, 103, {{282, 30}, {81, 293}, {-47, -13}}},
        {20, 60, 74, 70, {{95, 15}, {111, 116}, {15, 79}}},
        {25, 0, 60, 55, {{60, 55}, {60, 55}, {60, 55}}},
    };
    int tick = 0;
    for (const Exp& e : exp) {
        while (tick < e.n) { tc::procTitCircle(); ++tick; }
        CHECK(s.cur[0] == e.R && s.cur[1] == e.cx && s.cur[2] == e.cy, "radius / centre after the tick");
        CHECK(s.cur[3] == (4 * e.n < 48 ? 4 * e.n : 48), "alpha 4 per tick up to 48");
        if (e.n == 1) {
            // the first procTitCircle after changeTitCircle relocates every clone of every shade group to its ring (shadeSetLocate)
            for (int k = 0; k < 3; ++k) {
                auto* g = static_cast<shade_detail::Group*>(s.ring[k].shade);
                CHECK(g && g->count == 8, "eight clones per ring");
                for (int j = 0; g && j < g->count; ++j)
                    CHECK(rdI(g->rec[j], 0x18) == rdI(s.ring[k].spr, 0x18) && rdI(g->rec[j], 0x1c) == rdI(s.ring[k].spr, 0x1c),
                          "every clone sits on its ring after the first tick");
            }
        }
        for (int k = 0; k < 3; ++k) {
            const int x = rdI(s.ring[k].spr, 0x18), y = rdI(s.ring[k].spr, 0x1c);
            if (x != e.p[k][0] || y != e.p[k][1]) {
                std::printf("tick %d ring %d: got (%d, %d) want (%d, %d)\n", e.n, k, x, y, e.p[k][0], e.p[k][1]);
                CHECK(false, "ring position (R sin, -R cos) + centre");
            }
        }
    }
    // the colour steps 4 per channel per tick towards (0x50, 0x73, 0x6e) and the alpha rides in the top byte
    {
        const uint32_t w = rdU(s.ring[0].spr, 0x30);
        const int r = w & 0xff, g = (w >> 8) & 0xff, b = (w >> 16) & 0xff, a = w >> 24;
        CHECK(r == 0x50 && g == 4 * 25 && b == 4 * 25 && a == 48, "colour after 25 ticks: R at its target 0x50, G / B at 100 (< 0x73 / 0x6e)");
    }

    // changeTitCircle(1) (outTitPut): radius 0 -> 500, centre (60, 55) -> (130, 130), alpha 48 -> 0
    tc::changeTitCircle(1);
    CHECK(s.cur[0] == 0 && s.cur[1] == 60 && s.cur[2] == 55 && s.cur[3] == 48, "pattern 1 start");
    CHECK(s.p1[0] == 500 && s.p1[1] == 130 && s.p1[2] == 130 && s.p1[3] == 0, "pattern 1 end");
    tc::procTitCircle();
    CHECK(s.cur[0] == 12 && s.cur[3] == 44, "pattern 1: radius +12, alpha -4 per tick");

    // settleColour: a late-created engine starts from the settled colour (the original's rings live for the whole menu session): the next
    // tick keeps the target colour instead of stepping up from black, and a changeTitCircle(0) flies the rings in at that colour
    tc::initTitCircle();
    tc::settleColour();
    tc::changeTitCircle(0);
    tc::procTitCircle();
    {
        const uint32_t w = rdU(s.ring[1].spr, 0x30);
        CHECK((w & 0xff) == 0x50 && ((w >> 8) & 0xff) == 0x73 && ((w >> 16) & 0xff) == 0x6e, "settled colour (0x50, 0x73, 0x6e) after the first tick");
    }

    tc::freeTitCircle();
    if (failures) { std::printf("title_circle_test: %d FAILED\n", failures); return 1; }
    std::printf("title_circle_test: all checks passed\n");
    return 0;
}
