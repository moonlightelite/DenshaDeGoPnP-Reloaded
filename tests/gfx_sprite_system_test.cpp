// gfx_sprite_system_test.cpp — the sprite system (0x20db60/0x20d988/0x20df3c)
// tests.
//
// Covers the byte-exact per-frame sprite system:
//   floatToInt (0x1b1ac1): round-half-away with the residual cached ONCE
//     before both half-boundary checks (the 2.5 → 3, -2.5 → -3 cases).
//   initSprMove / freeSprMove / cancelSprMove: the sprmove pool lifecycle.
//   setSprMoveFromTo / setSprMoveTo: entry field seeding / re-targeting.
//   entrySprMoveSlowdown / entrySprMoveFrame: slot search + per-mode seeding.
//   procSprMove (0x20db60): per-entry lerp —
//     - Gate: pool null / sprmovemax < 1 → no-op; active == 0 / done == 1 → skip.
//     - Mode 0 (exponential): cur += ((float)tgt - cur) * factor; done latches
//       when both integer outputs reach the target.
//     - Mode 1 (linear): cur += (tgt - cur) * step / totalSteps; done latches
//       when step reaches totalSteps.
//   procSprAttach:
//     - Object positions set to (base_x + dx, base_y + dy) → obj->+0x18/+0x1c.
//     - Gate: count <= 0 → no-op. Sub-entry flag == 0 → skipped.
//   procSprShade:
//     - Gate: head == null / count == 0 → no-op.
//     - 2/3-record chain: record i = previous record's original body, keeping
//       its own +0x08 and +0x30..+0x3c.
//
// Pure state-machine work — no GL/audio device involved (DGF_NO_RENDER).

#include "../src/gamelogic/game_loop.h"
#include "../src/gamelogic/native_ports.h"
#include "../src/graphics/sprite_system.h"
#include "../src/graphics/menu_draw.h"
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static void check(bool cond, const char* what) {
    g_checks++;
    if (cond) {
        std::printf("[PASS] %s\n", what);
    } else {
        g_fails++;
        std::printf("[FAIL] %s\n", what);
    }
}

static bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

// ── procSprMove setup ────────────────────────────────────────────────────
// The sprmove pool: an array of SprMoveEntry (0x40 bytes each, widened for
// 8-byte pointers). The entry output pointers (pX/pY) aim at live int fields.
static dgf::SprMoveEntry g_sprmove[4];

static void setupSprMovePool(GameState& s, int n) {
    s = GameState{};
    std::memset(g_sprmove, 0, sizeof(g_sprmove));
    s.sprmove = g_sprmove;
    s.sprmovemax = n;
    nativeGameSession() = &s;
}

// ── procSprShade setup ───────────────────────────────────────────────────
// One widened group with a head + up to 4 record object buffers (0x80 bytes
// each, covering the 0x78 body copy + the +8/+0x30..+0x3c fields).
static dgf::gfx::SprShadeGroup g_shade_group;
static uint32_t g_shade_head[0x80 / 4];
static uint32_t g_shade_rec[4][0x80 / 4];

static void setupSprShade(GameState& s, int j) {
    s = GameState{};
    std::memset(&g_shade_group, 0, sizeof(g_shade_group));
    g_shade_group.head = g_shade_head;
    for (int i = 0; i < j && i < 24; ++i)
        g_shade_group.rec[i] = g_shade_rec[i];
    g_shade_group.count = j;
    s.sprshade  = &g_shade_group;
    s.sprshadeEnd = reinterpret_cast<char*>(&g_shade_group) + sizeof(dgf::gfx::SprShadeGroup);
    nativeGameSession() = &s;
}

int main() {
    std::printf("== sprite system tests ==\n");
    using namespace dgf::gfx;

    // ── floatToInt: round-half-away, residual cached once ────────────────
    {
        check(floatToInt(2.5f) == 3, "floatToInt: 2.5 → 3 (half-away, cached residual)");
        check(floatToInt(-2.5f) == -3, "floatToInt: -2.5 → -3 (half-away)");
        check(floatToInt(2.4f) == 2, "floatToInt: 2.4 → 2");
        check(floatToInt(2.6f) == 3, "floatToInt: 2.6 → 3");
        check(floatToInt(0.0f) == 0, "floatToInt: 0.0 → 0");
    }

    // ── initSprMove / freeSprMove: pool lifecycle ────────────────────────
    {
        GameState s;
        s = GameState{};
        nativeGameSession() = &s;
        initSprMove(4);
        check(s.sprmove != nullptr, "initSprMove: pool allocated");
        check(s.sprmovemax == 4, "initSprMove: sprmovemax = 4");
        initSprMove(2);  // re-init frees the old pool
        check(s.sprmove != nullptr, "initSprMove: re-alloc works");
        check(s.sprmovemax == 2, "initSprMove: sprmovemax = 2");
        freeSprMove();
        check(s.sprmove == nullptr, "freeSprMove: pool freed + null");
    }

    // ── setSprMoveFromTo / setSprMoveTo: field seeding ───────────────────
    {
        dgf::SprMoveEntry e;
        std::memset(&e, 0, sizeof(e));
        setSprMoveFromTo(&e, /*x1=*/10, /*y1=*/20, /*x2=*/30, /*y2=*/40);
        check(e.curX == 10.0f, "setSprMoveFromTo: curX = (float)x1");
        check(e.curY == 20.0f, "setSprMoveFromTo: curY = (float)y1");
        check(e.tgtX == 30, "setSprMoveFromTo: tgtX = x2");
        check(e.tgtY == 40, "setSprMoveFromTo: tgtY = y2");
        check(e.done == 0, "setSprMoveFromTo: done = 0");

        std::memset(&e, 0, sizeof(e));
        e.tgtX = 999;  // pre-existing, must be overwritten
        setSprMoveTo(&e, /*x=*/50, /*y=*/60);
        check(e.tgtX == 50, "setSprMoveTo: tgtX = x");
        check(e.tgtY == 60, "setSprMoveTo: tgtY = y");
        check(e.done == 0, "setSprMoveTo: done = 0");
    }

    // ── cancelSprMove: zero the entry + null ─────────────────────────────
    {
        dgf::SprMoveEntry e;
        std::memset(&e, 0xAB, sizeof(e));
        void* ep = &e;
        cancelSprMove(&ep);
        check(ep == nullptr, "cancelSprMove: pointer nulled");
        check(e.active == 0 && e.curX == 0.0f && e.tgtX == 0,
              "cancelSprMove: entry zeroed");
    }

    // ── procSprMove gate: pool null → no-op ──────────────────────────────
    {
        GameState s;
        s = GameState{};
        nativeGameSession() = &s;
        int outX = 999;
        procSprMove();
        check(outX == 999, "procSprMove gate: pool null → no-op");
    }

    // ── procSprMove gate: sprmovemax < 1 → no-op ─────────────────────────
    {
        GameState s;
        setupSprMovePool(s, 0);
        g_sprmove[0].active = 1;
        g_sprmove[0].mode = 0;
        g_sprmove[0].curX = 2.0f;
        int outX = 999;
        g_sprmove[0].pX = &outX;
        procSprMove();
        check(outX == 999, "procSprMove gate: max<1 → no-op (out unchanged)");
    }

    // ── procSprMove gate: active == 0 → skipped ──────────────────────────
    {
        GameState s;
        setupSprMovePool(s, 1);
        g_sprmove[0].active = 0;
        g_sprmove[0].mode = 0;
        g_sprmove[0].curX = 2.0f;
        int outX = 999;
        g_sprmove[0].pX = &outX;
        procSprMove();
        check(outX == 999, "procSprMove gate: active=0 → skipped");
    }

    // ── procSprMove gate: done == 1 → skipped ────────────────────────────
    {
        GameState s;
        setupSprMovePool(s, 1);
        g_sprmove[0].active = 1;
        g_sprmove[0].done = 1;
        g_sprmove[0].mode = 0;
        g_sprmove[0].curX = 2.0f;
        int outX = 999;
        g_sprmove[0].pX = &outX;
        procSprMove();
        check(outX == 999, "procSprMove gate: done=1 → skipped");
    }

    // ── procSprMove mode 0: exponential lerp, first step ─────────────────
    {
        GameState s;
        setupSprMovePool(s, 1);
        auto& e = g_sprmove[0];
        e.active = 1;
        e.mode = 0;
        e.curX = 2.0f;
        e.curY = 2.0f;
        e.factor = 0.5f;
        e.tgtX = 12;
        e.tgtY = 22;
        int outX = 0, outY = 0;
        e.pX = &outX;
        e.pY = &outY;
        procSprMove();
        // newCurX = 2 + (12-2)*0.5 = 7 ; newCurY = 2 + (22-2)*0.5 = 12
        check(approx(e.curX, 7.0f), "procSprMove m0: curX → 7.0");
        check(approx(e.curY, 12.0f), "procSprMove m0: curY → 12.0");
        check(outX == 7, "procSprMove m0: outX = floatToInt(7.0) = 7");
        check(outY == 12, "procSprMove m0: outY = floatToInt(12.0) = 12");
        check(e.done == 0, "procSprMove m0: done not set (not at target)");
    }

    // ── procSprMove mode 0: done-latch when outputs reach target ─────────
    {
        GameState s;
        setupSprMovePool(s, 1);
        auto& e = g_sprmove[0];
        e.active = 1;
        e.mode = 0;
        e.curX = 9.6f;
        e.curY = 19.2f;
        e.factor = 0.5f;
        e.tgtX = 10;
        e.tgtY = 20;
        int outX = 0, outY = 0;
        e.pX = &outX;
        e.pY = &outY;
        for (int i = 0; i < 64 && e.done == 0; ++i) procSprMove();
        check(e.done == 1, "procSprMove m0: done-latch set at target");
        check(outX == 10 && outY == 20, "procSprMove m0: outputs reached target");
    }

    // ── procSprMove mode 1: linear lerp over totalSteps ──────────────────
    {
        GameState s;
        setupSprMovePool(s, 1);
        auto& e = g_sprmove[0];
        e.active = 1;
        e.mode = 1;
        e.curIX = 0;
        e.curIY = 0;
        e.tgtX = 100;
        e.tgtY = 50;
        e.step = 0;
        e.totalSteps = 10;
        int outX = -1, outY = -1;
        e.pX = &outX;
        e.pY = &outY;
        procSprMove();  // frame 1: step 0 → outX = 0, step → 1
        check(outX == 0, "procSprMove m1: frame 1 outX = 0 (step 0)");
        check(e.step == 1, "procSprMove m1: step advanced to 1");
        check(e.done == 0, "procSprMove m1: not done (step < totalSteps)");
        for (int i = 0; i < 32 && e.done == 0; ++i) procSprMove();
        check(e.done == 1, "procSprMove m1: done when step reaches totalSteps");
        check(outX == 100, "procSprMove m1: final outX = tgtX");
        check(e.curIX == 100, "procSprMove m1: curIX latched to output at done");
    }

    // ── slot search: fill the pool, then null ────────────────────────────
    {
        GameState s;
        s = GameState{};
        nativeGameSession() = &s;
        initSprMove(2);
        int a = 0, b = 0, c = 0;
        void* e1 = entrySprMoveFrame(&a, &a, 10, 10, 1);
        void* e2 = entrySprMoveFrame(&b, &b, 20, 20, 1);
        check(e1 != nullptr && e2 != nullptr, "slot search: first two slots allocated");
        check(e1 != e2, "slot search: distinct slots");
        void* e3 = entrySprMoveFrame(&c, &c, 30, 30, 1);
        check(e3 == nullptr, "slot search: pool full → null");
        freeSprMove();
    }

    // ── entrySprMoveSlowdown: mode 0 seed + procSprMove advances ─────────
    {
        GameState s;
        s = GameState{};
        nativeGameSession() = &s;
        initSprMove(4);
        int posX = 100, posY = 200;
        void* e = entrySprMoveSlowdown(&posX, &posY, /*x2=*/110, /*y2=*/210, /*factor=*/0.5f);
        check(e != nullptr, "entrySprMoveSlowdown: returns an entry");
        auto* ent = static_cast<dgf::SprMoveEntry*>(e);
        check(ent->active == 1 && ent->mode == 0 && ent->done == 0,
              "entrySprMoveSlowdown: active/mode/done set");
        check(ent->curX == 100.0f && ent->curY == 200.0f,
              "entrySprMoveSlowdown: cur = (float)*p");
        check(ent->tgtX == 110 && ent->tgtY == 210 && ent->factor == 0.5f,
              "entrySprMoveSlowdown: tgt/factor set");
        procSprMove();  // newCurX = 100 + (110-100)*0.5 = 105
        check(posX == 105, "entrySprMoveSlowdown + procSprMove: posX → 105");
        check(posY == 205, "entrySprMoveSlowdown + procSprMove: posY → 205");
        freeSprMove();
    }

    // The renderer's menu adapter must preserve both coordinate pointers.
    {
        GameState s{};
        nativeGameSession() = &s;
        initSprMove(4);
        int x = 750, y = 120;
        void* move = gfx::menuEntrySprMoveSlowdown(&x, &y, 250, 186, 0.5f);
        check(move != nullptr, "menu movement adapter allocates a live move");
        procSprMove();
        check(x == 500 && y == 153, "menu movement adapter advances both coordinates");
        freeSprMove();
        nativeGameSession() = nullptr;
    }

    // Releasing an attachment disables its count, not its X coordinate.
    {
        gfx::SprAttachGroup group{750, 120, 5, nullptr};
        void* handle = &group;
        cancelSprAttach(&handle);
        check(handle == nullptr, "cancelSprAttach nulls owner handle");
        check(group.count == 0, "cancelSprAttach disables group count");
        check(group.base_x == 750 && group.base_y == 120,
              "cancelSprAttach preserves group coordinates");
    }

    // ── entrySprMoveFrame: mode 1 seed + converges to target ─────────────
    {
        GameState s;
        s = GameState{};
        nativeGameSession() = &s;
        initSprMove(4);
        int posX = 0, posY = 0;
        void* e = entrySprMoveFrame(&posX, &posY, /*x2=*/100, /*y2=*/50, /*totalSteps=*/10);
        check(e != nullptr, "entrySprMoveFrame: returns an entry");
        auto* ent = static_cast<dgf::SprMoveEntry*>(e);
        check(ent->mode == 1 && ent->step == 0 && ent->totalSteps == 10,
              "entrySprMoveFrame: mode/step/totalSteps set");
        check(ent->curIX == 0 && ent->tgtX == 100, "entrySprMoveFrame: curIX/tgtX set");
        for (int i = 0; i < 32 && ent->done == 0; ++i) procSprMove();
        check(ent->done == 1, "entrySprMoveFrame: done at totalSteps");
        check(posX == 100 && posY == 50, "entrySprMoveFrame: pos reached target");
        freeSprMove();
    }

    // ── procSprAttach: positions set to base + delta ────────────────────
    {
        GameState s;
        s = GameState{};
        static int obj[0x20 / 4];
        std::memset(obj, 0, sizeof(obj));
        static dgf::gfx::SprAttachSub subs[2];
        static dgf::gfx::SprAttachGroup group;
        group.base_x = 100;   // base_x
        group.base_y = 200;   // base_y
        group.count = 2;      // 2 sub-entries
        group.sub_ptr = subs;
        subs[0].obj = obj;    // first sub → obj
        subs[0].dx = 10;
        subs[0].dy = 20;
        subs[0].flag = 1;
        subs[1].obj = obj;    // second sub → same obj (overwrites)
        subs[1].dx = 100;
        subs[1].dy = 200;
        subs[1].flag = 1;
        s.sprattachPool = &group;
        s.sprattachMax = 1;
        nativeGameSession() = &s;
        procSprAttach();
        // Second sub overwrites: obj->+0x18 = 100+100 = 200, obj->+0x1c = 200+200 = 400
        check(obj[0x18 / 4] == 200, "procSprAttach: obj->+0x18 = base_x + dx");
        check(obj[0x1c / 4] == 400, "procSprAttach: obj->+0x1c = base_y + dy");
    }

    // ── procSprAttach: flag == 0 → skipped ──────────────────────────────
    {
        GameState s;
        s = GameState{};
        static int obj[0x20 / 4];
        std::memset(obj, 0x55, sizeof(obj));  // non-zero sentinel
        static dgf::gfx::SprAttachSub subs[1];
        static dgf::gfx::SprAttachGroup group;
        group.base_x = 100;
        group.base_y = 200;
        group.count = 1;
        group.sub_ptr = subs;
        subs[0].obj = obj;
        subs[0].dx = 10;
        subs[0].dy = 20;
        subs[0].flag = 0;  // flag = 0 → skip
        s.sprattachPool = &group;
        s.sprattachMax = 1;
        nativeGameSession() = &s;
        procSprAttach();
        check(obj[0x18 / 4] == 0x55555555, "procSprAttach: flag=0 → skipped");
    }

    // -- procSprShade gate: head == null -> no-op -------------------------
    {
        GameState s;
        setupSprShade(s, 2);
        g_shade_group.head = nullptr;  // inactive group
        g_shade_rec[0][0] = 0xAAAA;
        g_shade_rec[1][0] = 0xBBBB;
        procSprShade();
        check(g_shade_rec[0][0] == 0xAAAA && g_shade_rec[1][0] == 0xBBBB,
              "procSprShade gate: head=null -> no-op");
    }

    // -- procSprShade gate: count == 0 -> no-op ---------------------------
    {
        GameState s;
        setupSprShade(s, 0);  // head non-null, count 0
        g_shade_rec[0][0] = 0xCCCC;
        procSprShade();
        check(g_shade_rec[0][0] == 0xCCCC, "procSprShade gate: count=0 -> no-op");
    }

    // -- procSprShade 2-record chain --------------------------------------
    // record i (processed high-to-low) = previous record's ORIGINAL body,
    // keeping its own +0x08 and +0x30..+0x3c.
    {
        GameState s;
        for (int k = 0; k < 0x80 / 4; ++k) {
            g_shade_head[k]   = 0x100 + k;
            g_shade_rec[0][k] = 0x200 + k;
            g_shade_rec[1][k] = 0x300 + k;
        }
        setupSprShade(s, 2);
        procSprShade();
        // record1 (i=1, first) = record0 ORIGINAL (0x200+k), keep 0x302/0x30c..0x30f
        check(g_shade_rec[1][0]    == 0x200, "procSprShade r1: body[0] from record0");
        check(g_shade_rec[1][1]    == 0x201, "procSprShade r1: body[1] from record0");
        check(g_shade_rec[1][2]    == 0x302, "procSprShade r1: +0x08 preserved");
        check(g_shade_rec[1][3]    == 0x203, "procSprShade r1: body[3] from record0");
        check(g_shade_rec[1][12]   == 0x30c, "procSprShade r1: +0x30 preserved");
        check(g_shade_rec[1][13]   == 0x30d, "procSprShade r1: +0x34 preserved");
        check(g_shade_rec[1][14]   == 0x30e, "procSprShade r1: +0x38 preserved");
        check(g_shade_rec[1][15]   == 0x30f, "procSprShade r1: +0x3c preserved");
        check(g_shade_rec[1][16]   == 0x210, "procSprShade r1: body[16] from record0");
        check(g_shade_rec[1][29]   == 0x21d, "procSprShade r1: body[29] (last copied slot) from record0");
        // record0 (i=0, second) = head (0x100+k), keep 0x202/0x20c..0x20f
        check(g_shade_rec[0][0]   == 0x100, "procSprShade r0: body[0] from head");
        check(g_shade_rec[0][2]   == 0x202, "procSprShade r0: +0x08 preserved");
        check(g_shade_rec[0][12]  == 0x20c, "procSprShade r0: +0x30 preserved");
        check(g_shade_rec[0][16]  == 0x110, "procSprShade r0: body[16] from head");
        // decreasing-order witness: r1 holds record0's ORIGINAL (0x200), not
        // r0's post-shift body (0x100)
        check(g_shade_rec[1][0] != g_shade_rec[0][0],
              "procSprShade: decreasing order (r1 body != r0 body)");
    }

    // -- procSprShade 3-record chain (full down-the-chain shift) ----------
    {
        GameState s;
        for (int k = 0; k < 0x80 / 4; ++k) {
            g_shade_head[k]   = 0x100 + k;
            g_shade_rec[0][k] = 0x200 + k;
            g_shade_rec[1][k] = 0x300 + k;
            g_shade_rec[2][k] = 0x400 + k;
        }
        setupSprShade(s, 3);
        procSprShade();
        // i=2 first: rec2 = rec1 ORIGINAL (0x300+k), keep +8 (0x402)
        check(g_shade_rec[2][0] == 0x300, "procSprShade 3r: r2 body from rec1 (0x300)");
        check(g_shade_rec[2][2] == 0x402, "procSprShade 3r: r2 +0x08 preserved");
        // i=1 second: rec1 = rec0 ORIGINAL (0x200+k), keep +8 (0x302)
        check(g_shade_rec[1][0] == 0x200, "procSprShade 3r: r1 body from rec0 (0x200)");
        check(g_shade_rec[1][2] == 0x302, "procSprShade 3r: r1 +0x08 preserved");
        // i=0 third: rec0 = head (0x100+k), keep +8 (0x202)
        check(g_shade_rec[0][0] == 0x100, "procSprShade 3r: r0 body from head (0x100)");
        check(g_shade_rec[0][2] == 0x202, "procSprShade 3r: r0 +0x08 preserved");
    }

    std::printf("\n%d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
