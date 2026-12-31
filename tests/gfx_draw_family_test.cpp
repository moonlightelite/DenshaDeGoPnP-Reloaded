// gfx_draw_family_test.cpp — byte-exact test for the DAL draw family
// (src/graphics/draw_family.h), starting with DALSpriteDraw (0x19ccd8).
//
// The seams (draw_family.h) are bound here as RECORDING fixtures: each engine
// call the draw reaches into appends a token to a global log. The test issues
// crafted draw calls, runs DALSpriteDraw, and asserts the exact operation
// sequence + the retained/use map state — the byte-exact contract (control
// flow, the reuse-or-create decision, and the SetScale/SetScreen/+0x88/Draw
// tail) the port must preserve.
//
// The use-count is reset per frame by the host (the original clears the
// Use*Map use-counts at the start of each draw pass); the test models that
// with a resetUseCounts() between frames so the cross-frame reuse is
// exercised.

#include "../src/graphics/draw_family.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dgf::gfx::drawfamily;

// ── The recording log ───────────────────────────────────────────────────────
static std::vector<std::string> g_log;
static void rec(const std::string& s) { g_log.push_back(s); }
static void resetLog() { g_log.clear(); }

// The node allocator (the original's ALSpriteImp::Create; returns ++g_nodes).
static uintptr_t g_nodes = 100;

// The white / one constants (the host binds the engine globals ALColor::White
// (0x730012dc) and ALFRect::One (0x73001324); the test uses markers: white =
// the real (1,1,1,1), one = (7,7,7,7) so the arg is identifiable in the log).
static const float g_whiteC[4] = {1.0f, 1.0f, 1.0f, 1.0f};
static const float g_oneC[4]   = {7.0f, 7.0f, 7.0f, 7.0f};

// ── The seams (recording fixtures) ──────────────────────────────────────────
static void bindSeams() {
    s_hash  = [](const uint8_t*, size_t) -> uint32_t { return 3; };  // ALCalcHash
    s_memcmp = [](const void* a, const void* b, size_t n) {
        rec(std::string("memcmp") + (memcmp(a, b, n) == 0 ? "=0" : "!=0"));
        return memcmp(a, b, n);
    };
    s_createSprite = []() -> uintptr_t {
        const uintptr_t n = ++g_nodes;
        rec("Create" + std::to_string(n));
        return n;
    };
    s_setScale  = [](uintptr_t n, float x, float y) {
        rec("SetScale(" + std::to_string(n) + ")");
        (void)x; (void)y;
    };
    s_setScreen = [](uintptr_t n, uintptr_t s) {
        rec("SetScreen(" + std::to_string(n) + ")");
        (void)s;
    };
    s_nodeDraw  = [](uintptr_t n, int f) {
        rec("NodeDraw(" + std::to_string(n) + "," + std::to_string(f) + ")");
    };
    s_setScreenFlag = [](uintptr_t s) {
        rec("ScreenFlag(" + std::to_string(s) + ")");
    };
    // configureSprite's texture/pattern/base seams: record, no-op.
    s_setTexture   = [](uintptr_t n, uintptr_t t, int) {
        rec("SetTexture(" + std::to_string(n) + ")");
        (void)t;
    };
    s_texTiled = [](uintptr_t t) -> uint32_t { (void)t; return 1; };  // tiled → skip pattern
    s_createPattern = [](uintptr_t, const float*) -> uint16_t { return 0; };
    s_setPattern  = [](uintptr_t n, uint16_t p) {
        rec("SetPattern(" + std::to_string(n) + ")");
        (void)p;
    };
    s_setSpriteBase = [](uintptr_t n, uintptr_t b) {
        rec("SetSpriteBase(" + std::to_string(n) + ")");
        (void)b;
    };
    // DALPrimDraw's seams: record the receiver + the exact arg values.
    s_createPrim = []() -> uintptr_t {
        const uintptr_t n = ++g_nodes;
        rec("CreatePrim" + std::to_string(n));
        return n;
    };
    s_primObj = [](uintptr_t n) -> uintptr_t {
        rec("PrimObj(" + std::to_string(n) + ")");
        return n;  // the fixture: receiver == the node
    };
    s_primBegin1 = [](uintptr_t p) { rec("Begin1(" + std::to_string(p) + ")"); };
    s_primBegin2 = [](uintptr_t p) { rec("Begin2(" + std::to_string(p) + ")"); };
    s_primEnd    = [](uintptr_t p) { rec("End(" + std::to_string(p) + ")"); };
    s_primAddTriangle = [](uintptr_t p, const float v0[2], const float v1[2],
                           const float v2[2], const float c0[4], const float c1[4],
                           const float c2[4], const float u0[2], const float u1[2],
                           const float u2[2]) {
        (void)u0; (void)u1; (void)u2;
        char buf[160];
        std::snprintf(buf, sizeof buf, "Tri(%lu;%.0f,%.0f|%.0f,%.0f|%.0f,%.0f;%d,%d,%d)",
                      (unsigned long)p, v0[0], v0[1], v1[0], v1[1], v2[0], v2[1],
                      (int)c0[0], (int)c1[0], (int)c2[0]);
        rec(buf);
    };
    s_primAddFillRect = [](uintptr_t p, const float rect[4], const float white[4],
                           const float one[4]) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "FillRect(%lu;%.0f,%.0f,%.0f,%.0f;w=%d,o=%d)",
                      (unsigned long)p, rect[0], rect[1], rect[2], rect[3],
                      (int)white[0], (int)one[0]);
        rec(buf);
    };
    g_whiteColor = g_whiteC;
    g_rectOne    = g_oneC;
}

// Reset every Use*Map entry's useCount to 0 (the host's per-frame reset).
static void resetUseCounts() {
    for (auto& e : UseSpriteMap().entries) e.useCount = 0;
    for (auto& e : UsePrimMap().entries)    e.useCount = 0;
    for (auto& e : UseModelMap().entries)   e.useCount = 0;
}

// Clear all six maps (between tests).
static void resetMaps() {
    SpriteMap().reset();   UseSpriteMap().reset();
    PrimMap().reset();     UsePrimMap().reset();
    ModelMap().reset();    UseModelMap().reset();
}

static int g_fail = 0;
static void expectSeq(const std::vector<std::string>& want, const char* name) {
    bool ok = (g_log == want);
    if (!ok) {
        ++g_fail;
        std::printf("FAIL %s:\n  got: ", name);
        for (auto& s : g_log) std::printf("[%s] ", s.c_str());
        std::printf("\n  want: ");
        for (auto& s : want) std::printf("[%s] ", s.c_str());
        std::printf("\n");
    } else {
        std::printf("PASS %s\n", name);
    }
    resetLog();
}

// ── Test 1: first draw (new key) → create + configure + insert + tail ───────
// configureSprite(tex=0x2000, tiled) → SetTexture only (texTiled → skip pattern).
static void test_first_draw() {
    resetMaps();
    g_nodes = 100;
    float rect[2] = {1, 2}, sc[2] = {3, 4};
    uintptr_t n = DALSpriteDraw(0x1000, 0x2000, rect, sc);
    expectSeq({"Create101", "SetTexture(101)", "SetSpriteBase(101)",
               "SetScale(101)", "SetScreen(101)", "ScreenFlag(4096)",
               "NodeDraw(101,1)"},
              "first_draw");
    if (n != 101) { ++g_fail; std::printf("FAIL first_draw: n=%lu want 101\n", (unsigned long)n); }
    if (SpriteMap().size != 1) { ++g_fail; std::printf("FAIL first_draw: smap=%u want 1\n", (unsigned)SpriteMap().size); }
    if (UseSpriteMap().size != 1) { ++g_fail; std::printf("FAIL first_draw: umap=%u want 1\n", (unsigned)UseSpriteMap().size); }
}

// ── Test 2: second draw, same key, same frame → use-count(1) NOT < size(1) →
// create a NEW node, extend the retained node-vector, bump the use-count.
static void test_second_draw_same_frame() {
    resetMaps();
    g_nodes = 100;
    float rect[2] = {1, 2}, sc[2] = {3, 4};
    DALSpriteDraw(0x1000, 0x2000, rect, sc);   // frame: draw 1 (create 101)
    resetLog();
    uintptr_t n = DALSpriteDraw(0x1000, 0x2000, rect, sc);   // draw 2 (create 102)
    expectSeq({"memcmp=0", "memcmp=0", "Create102", "SetTexture(102)", "SetSpriteBase(102)",
               "SetScale(102)", "SetScreen(102)", "ScreenFlag(4096)",
               "NodeDraw(102,1)"},
              "second_draw_same_frame");
    if (n != 102) { ++g_fail; std::printf("FAIL second_draw_same_frame: n=%lu want 102\n", (unsigned long)n); }
    // Retained entry's node vector now holds both nodes.
    if (SpriteMap().entryAt(0).nodes.size() != 2) {
        ++g_fail; std::printf("FAIL second_draw_same_frame: nodes=%u want 2\n", (unsigned)SpriteMap().entryAt(0).nodes.size());
    }
    if (UseSpriteMap().entryAt(0).useCount != 2) {
        ++g_fail; std::printf("FAIL second_draw_same_frame: useCount=%u want 2\n", (unsigned)UseSpriteMap().entryAt(0).useCount);
    }
}

// ── Test 3: cross-frame reuse (use-count reset per frame) → frame 2 & 3 reuse
// frame 1's nodes (index 0 then 1).
static void test_cross_frame_reuse() {
    resetMaps();
    g_nodes = 100;
    float rect[2] = {1, 2}, sc[2] = {3, 4};
    uintptr_t f1a = DALSpriteDraw(0x1000, 0x2000, rect, sc);
    uintptr_t f1b = DALSpriteDraw(0x1000, 0x2000, rect, sc);
    resetUseCounts();
    uintptr_t f2a = DALSpriteDraw(0x1000, 0x2000, rect, sc);
    uintptr_t f2b = DALSpriteDraw(0x1000, 0x2000, rect, sc);
    resetUseCounts();
    uintptr_t f3a = DALSpriteDraw(0x1000, 0x2000, rect, sc);
    uintptr_t f3b = DALSpriteDraw(0x1000, 0x2000, rect, sc);

    bool ok = (f1a == 101) && (f1b == 102)
           && (f2a == 101) && (f2b == 102)
           && (f3a == 101) && (f3b == 102);
    if (!ok) {
        ++g_fail;
        std::printf("FAIL cross_frame_reuse: f1a=%lu f1b=%lu f2a=%lu f2b=%lu f3a=%lu f3b=%lu\n",
                    (unsigned long)f1a, (unsigned long)f1b,
                    (unsigned long)f2a, (unsigned long)f2b,
                    (unsigned long)f3a, (unsigned long)f3b);
    } else {
        std::printf("PASS cross_frame_reuse\n");
    }
    // Only one retained entry (key1) with two nodes; the reuse created no new entries.
    if (SpriteMap().size != 1) { ++g_fail; std::printf("FAIL cross_frame_reuse: smap=%u want 1\n", (unsigned)SpriteMap().size); }
    if (UseSpriteMap().size != 1) { ++g_fail; std::printf("FAIL cross_frame_reuse: umap=%u want 1\n", (unsigned)UseSpriteMap().size); }
    if (g_nodes != 102) { ++g_fail; std::printf("FAIL cross_frame_reuse: created %lu nodes want 2\n", (unsigned long)(g_nodes - 100)); }
}

// ── Test 4: a third, distinct key → its own retained entry (poolInsert on a
// fresh bucket → direct slot).
static void test_distinct_key() {
    resetMaps();
    g_nodes = 100;
    float rect[2] = {1, 2}, sc[2] = {3, 4};
    float rect2[2] = {5, 6};
    uintptr_t n1 = DALSpriteDraw(0x1000, 0x2000, rect, sc);
    uintptr_t n2 = DALSpriteDraw(0x3000, 0x2000, rect2, sc);
    bool ok = (n1 == 101) && (n2 == 102) && (SpriteMap().size == 2) && (UseSpriteMap().size == 2);
    if (!ok) {
        ++g_fail;
        std::printf("FAIL distinct_key: n1=%lu n2=%lu smap=%u umap=%u\n",
                    (unsigned long)n1, (unsigned long)n2,
                    (unsigned)SpriteMap().size, (unsigned)UseSpriteMap().size);
    } else {
        std::printf("PASS distinct_key\n");
    }
}

// ── Test 0: PrimKey layout (the byte image the hash / memcmp walk) ──────────
// sizeof == kPtr + 28 (packed, no tail padding) + the field offsets —
// width-aware: 0x24/0x00/0x08/0x10/0x20 on 64-bit, 0x20/0x00/0x04/0x0c/0x1c
// on 32-bit (the packed screen pointer shrinks to 4 bytes). The static
// asserts in the header lock these at compile time; this re-checks them at
// runtime so a toolchain that mis-pads the struct fails the test, not the
// prim body.
static void test_primkey_layout() {
    const size_t p = kPtr;
    bool ok = (sizeof(PrimKey) == p + 28)
           && (offsetof(PrimKey, screen)   == 0x00)
           && (offsetof(PrimKey, scale)    == p)
           && (offsetof(PrimKey, point)    == p + 8)
           && (offsetof(PrimKey, primType) == p + 24)
           && (PrimKey::kSize == p + 28);
    if (!ok) {
        ++g_fail;
        std::printf("FAIL primkey_layout: sizeof=%zu screen=%zu scale=%zu point=%zu primType=%zu kSize=%zu\n",
                    sizeof(PrimKey),
                    (size_t)offsetof(PrimKey, screen),
                    (size_t)offsetof(PrimKey, scale),
                    (size_t)offsetof(PrimKey, point),
                    (size_t)offsetof(PrimKey, primType),
                    PrimKey::kSize);
    } else {
        std::printf("PASS primkey_layout\n");
    }
}

// ── Prim-draw tests (DALPrimDraw, 0x19da24) ─────────────────────────────────
// The seam fixtures log the receiver + the exact arg values; the expected
// sequences below are derived from the decompile + the 0x19dcd0-0x19e082
// instruction stream (vertex/rect components = the point shorts cast to
// float; the white/colored triangle pairs; the rectangle fold for pt==0).

// P1: first prim draw (new key), primType=2 (colored) → create, sprite-base,
// Begin1+Begin2, two colored triangles, End, tail. No memcmp (empty buckets).
static void test_prim_first_colored() {
    resetMaps();
    resetLog();  // the distinct_key test leaves the log dirty (no expectSeq)
    g_nodes = 200;
    const int16_t pt[8] = {10, 20, 30, 40, 50, 60, 70, 80};
    const float sc[2] = {0.5f, 2.0f};
    const float col[16] = {1, 0, 0, 0,   2, 0, 0, 0,   3, 0, 0, 0,   4, 0, 0, 0};
    uintptr_t n = DALPrimDraw(0x2000, pt, 2, sc, col);
    expectSeq({"CreatePrim201", "SetSpriteBase(201)", "PrimObj(201)", "Begin1(201)",
               "Begin2(201)",
               "Tri(201;10,20|30,40|70,80;1,2,4)",
               "Tri(201;10,20|50,60|70,80;1,3,4)",
               "End(201)", "SetScale(201)", "SetScreen(201)", "NodeDraw(201,1)"},
              "prim_first_colored");
    if (n != 201) { ++g_fail; std::printf("FAIL prim_first_colored: n=%lu want 201\n", (unsigned long)n); }
    if (PrimMap().size != 1)   { ++g_fail; std::printf("FAIL prim_first_colored: pmap=%u want 1\n", (unsigned)PrimMap().size); }
    if (UsePrimMap().size != 1){ ++g_fail; std::printf("FAIL prim_first_colored: ump=%u want 1\n", (unsigned)UsePrimMap().size); }
}

// P2: second draw, same key, same frame → use(1) NOT < size(1) → create a NEW
// prim, extend the retained node-vector, bump the use-count to 2.
static void test_prim_extend_same_frame() {
    const int16_t pt[8] = {10, 20, 30, 40, 50, 60, 70, 80};
    const float sc[2] = {0.5f, 2.0f};
    const float col[16] = {1, 0, 0, 0,   2, 0, 0, 0,   3, 0, 0, 0,   4, 0, 0, 0};
    uintptr_t n = DALPrimDraw(0x2000, pt, 2, sc, col);
    expectSeq({"memcmp=0", "memcmp=0", "CreatePrim202", "SetSpriteBase(202)",
               "PrimObj(202)", "Begin1(202)", "Begin2(202)",
               "Tri(202;10,20|30,40|70,80;1,2,4)",
               "Tri(202;10,20|50,60|70,80;1,3,4)",
               "End(202)", "SetScale(202)", "SetScreen(202)", "NodeDraw(202,1)"},
              "prim_extend_same_frame");
    if (n != 202) { ++g_fail; std::printf("FAIL prim_extend_same_frame: n=%lu want 202\n", (unsigned long)n); }
    if (PrimMap().entryAt(0).nodes.size() != 2) {
        ++g_fail; std::printf("FAIL prim_extend_same_frame: nodes=%zu want 2\n", PrimMap().entryAt(0).nodes.size());
    }
    if (UsePrimMap().entryAt(0).useCount != 2) {
        ++g_fail; std::printf("FAIL prim_extend_same_frame: use=%u want 2\n", (unsigned)UsePrimMap().entryAt(0).useCount);
    }
}

// P3: cross-frame reuse (use-count reset per frame) → frame 2 reuses node 201
// (slot 0), the 4th draw reuses node 202 (slot 1). No creates.
static void test_prim_cross_frame_reuse() {
    const int16_t pt[8] = {10, 20, 30, 40, 50, 60, 70, 80};
    const float sc[2] = {0.5f, 2.0f};
    const float col[16] = {1, 0, 0, 0,   2, 0, 0, 0,   3, 0, 0, 0,   4, 0, 0, 0};
    resetUseCounts();
    uintptr_t n = DALPrimDraw(0x2000, pt, 2, sc, col);
    expectSeq({"memcmp=0", "memcmp=0", "SetSpriteBase(201)", "PrimObj(201)",
               "Begin1(201)", "Begin2(201)",
               "Tri(201;10,20|30,40|70,80;1,2,4)",
               "Tri(201;10,20|50,60|70,80;1,3,4)",
               "End(201)", "SetScale(201)", "SetScreen(201)", "NodeDraw(201,1)"},
              "prim_cross_frame_reuse");
    if (n != 201) { ++g_fail; std::printf("FAIL prim_cross_frame_reuse: n=%lu want 201\n", (unsigned long)n); }
    n = DALPrimDraw(0x2000, pt, 2, sc, col);
    expectSeq({"memcmp=0", "memcmp=0", "SetSpriteBase(202)", "PrimObj(202)",
               "Begin1(202)", "Begin2(202)",
               "Tri(202;10,20|30,40|70,80;1,2,4)",
               "Tri(202;10,20|50,60|70,80;1,3,4)",
               "End(202)", "SetScale(202)", "SetScreen(202)", "NodeDraw(202,1)"},
              "prim_cross_frame_reuse2");
    if (n != 202) { ++g_fail; std::printf("FAIL prim_cross_frame_reuse2: n=%lu want 202\n", (unsigned long)n); }
}

// P4: primType=0 with a RECTANGLE point (p4==p0 && p2==p6 && p1==p3 &&
// p7==p5) → folds to a single AddFillRectList (White, One).
static void test_prim_rect_fill() {
    resetMaps();
    g_nodes = 300;
    const int16_t pt[8] = {1, 2, 3, 2, 1, 4, 3, 4};
    const float sc[2] = {1.0f, 1.0f};
    const float col[16] = {0};  // ignored for pt==0
    uintptr_t n = DALPrimDraw(0x3000, pt, 0, sc, col);
    expectSeq({"CreatePrim301", "SetSpriteBase(301)", "PrimObj(301)", "Begin1(301)",
               "Begin2(301)",
               "FillRect(301;1,2,3,4;w=1,o=7)",
               "End(301)", "SetScale(301)", "SetScreen(301)", "NodeDraw(301,1)"},
              "prim_rect_fill");
    if (n != 301) { ++g_fail; std::printf("FAIL prim_rect_fill: n=%lu want 301\n", (unsigned long)n); }
}

// P5: primType=0 with a NON-rectangle point → two WHITE triangles
// ((p0,p1)(p2,p3)(p6,p7) then (p0,p1)(p4,p5)(p6,p7)); the color arg is
// ignored.
static void test_prim_white_tris() {
    resetMaps();
    g_nodes = 400;
    const int16_t pt[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    const float sc[2] = {1.0f, 1.0f};
    const float col[16] = {0};  // ignored for pt==0
    uintptr_t n = DALPrimDraw(0x4000, pt, 0, sc, col);
    expectSeq({"CreatePrim401", "SetSpriteBase(401)", "PrimObj(401)", "Begin1(401)",
               "Begin2(401)",
               "Tri(401;1,2|3,4|7,8;1,1,1)",
               "Tri(401;1,2|5,6|7,8;1,1,1)",
               "End(401)", "SetScale(401)", "SetScreen(401)", "NodeDraw(401,1)"},
              "prim_white_tris");
    if (n != 401) { ++g_fail; std::printf("FAIL prim_white_tris: n=%lu want 401\n", (unsigned long)n); }
}

// P6: primType=1 (neither 0 nor 2) → NO geometry: no PrimObj/Begin/Tri/End,
// just create + sprite-base + tail.
static void test_prim_no_geometry() {
    resetMaps();
    g_nodes = 500;
    const int16_t pt[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    const float sc[2] = {1.0f, 1.0f};
    const float col[16] = {0};
    uintptr_t n = DALPrimDraw(0x5000, pt, 1, sc, col);
    expectSeq({"CreatePrim501", "SetSpriteBase(501)",
               "SetScale(501)", "SetScreen(501)", "NodeDraw(501,1)"},
              "prim_no_geometry");
    if (n != 501) { ++g_fail; std::printf("FAIL prim_no_geometry: n=%lu want 501\n", (unsigned long)n); }
}


int main() {
    bindSeams();
    test_primkey_layout();
    test_first_draw();
    test_second_draw_same_frame();
    test_cross_frame_reuse();
    test_distinct_key();
    test_prim_first_colored();
    test_prim_extend_same_frame();
    test_prim_cross_frame_reuse();
    test_prim_rect_fill();
    test_prim_white_tris();
    test_prim_no_geometry();
    if (g_fail == 0) { std::printf("ALL PASS\n"); return 0; }
    std::printf("%d FAILURE(S)\n", g_fail);
    return 1;
}
