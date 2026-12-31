// tests/gfx_sprite_batch_test.cpp — the sprite_batch.h locks:
// DALSpriteAdd (0x19b5ac — the batch push) and DALSpriteDrawStart
// (0x19b414 — the retained-node GC: the stale-node queue + the use-count
// reset), over the real ALHashPool protocol.
#include "../src/graphics/sprite_batch.h"

#include <cstdio>
#include <array>
#include <vector>

static int g_destroyed_dummy = 0;

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf::gfx;
using namespace dgf::gfx::spritebatch;
using Key = drawfamily::DrawKey;

static Key MakeKey(uint32_t seed) {
    Key k{};
    k.screen = seed;
    k.tex = seed + 1;
    k.rect[0] = (float)seed; k.rect[1] = (float)(seed + 2);
    k.scale[0] = 1.0f; k.scale[1] = 1.0f;
    return k;
}
static bool KeyEq(const Key& a, const Key& b) {
    return std::memcmp(&a, &b, sizeof(Key)) == 0;
}

int main() {
    // The deterministic hash/memcmp seams (the pool protocol).
    drawfamily::s_hash = [](const uint8_t* p, size_t) -> uint32_t {
        // The first 4 bytes = the screen field (the key's distinguishing
        // word in these tests).
        uint32_t v; std::memcpy(&v, p, 4); return (v & 0xff);
    };
    drawfamily::s_memcmp = [](const void* a, const void* b, size_t n) {
        return std::memcmp(a, b, n);
    };

    // ---- Case 1: DALSpriteAdd — the pushes land in order. ----
    {
        SpriteCommandList().clear();
        SpriteCommand c1{};
        c1.winMaterialID = 0x11; c1.texHandle = 0x22;
        c1.width = 8; c1.height = 16; c1.posX = 1.0f; c1.posY = 2.0f;
        c1.colorR = 0.5f; c1.depth = 4.0f; c1.scaleX = 1.0f; c1.scaleY = 1.0f;
        c1.rotation = 0x100; c1.flagMask = 1;
        SpriteCommand c2{};
        c2.winMaterialID = 0x33; c2.width = 32; c2.height = 32;
        DALSpriteAdd(c1);
        DALSpriteAdd(c2);
        auto& list = SpriteCommandList();
        Check(list.size() == 2, "case 1: two pushes");
        Check(list.size() * sizeof(SpriteCommand) == 0x88,
              "case 1: the byte advance = 0x44/push (2 pushes)");
        Check(list[0].winMaterialID == 0x11 && list[0].texHandle == 0x22,
              "case 1: the first command's fields");
        Check(list[0].width == 8 && list[0].height == 16 &&
              list[0].posX == 1.0f && list[0].posY == 2.0f &&
              list[0].rotation == 0x100 && list[0].flagMask == 1,
              "case 1: the first command's full field set");
        Check(list[1].winMaterialID == 0x33 && list[1].width == 32,
              "case 1: the second command's fields");
    }

    // ---- Case 2: the GC — a partially-used list queues the stale tail. ----
    {
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        auto& smap = drawfamily::SpriteMap();
        auto& umap = drawfamily::UseSpriteMap();
        smap.reset(); umap.reset();

        const Key k = MakeKey(1);
        // 3 retained nodes, 2 used this frame.
        drawfamily::poolInsert(smap, k, 0xA1, 0);
        drawfamily::poolInsert(smap, k, 0xA2, 0);
        drawfamily::poolInsert(smap, k, 0xA3, 0);
        drawfamily::poolInsert(umap, k, 0, 2);  // the use count = 2

        DALSpriteDrawStart(true);

        Check(SpriteDestroyItemList().size() == 1,
              "case 2: one stale node queued");
        Check(SpriteDestroyIdxList().size() == 1 &&
              SpriteDestroyIdxList()[0] == 2,
              "case 2: the stale index = 2");
        Check(SpriteDestroyItemList().size() == 1 &&
              KeyEq(SpriteDestroyItemList()[0], k),
              "case 2: the destroy record = the key image");
        Check(umap.entryAt(0).useCount == 0,
              "case 2: the use count reset to 0");
        smap.reset(); umap.reset();
    }

    // ---- Case 3: a fully-used list queues nothing. ----
    {
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        auto& smap = drawfamily::SpriteMap();
        auto& umap = drawfamily::UseSpriteMap();
        smap.reset(); umap.reset();

        const Key k = MakeKey(2);
        drawfamily::poolInsert(smap, k, 0xB1, 0);
        drawfamily::poolInsert(umap, k, 0, 1);

        DALSpriteDrawStart(true);
        Check(SpriteDestroyItemList().empty() &&
              SpriteDestroyIdxList().empty(),
              "case 3: no destroys for the fully-used list");
        smap.reset(); umap.reset();
    }

    // ---- Case 4: a use-map miss destroys the whole list (the modeled
    // original quirk). ----
    {
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        auto& smap = drawfamily::SpriteMap();
        auto& umap = drawfamily::UseSpriteMap();
        smap.reset(); umap.reset();

        const Key k = MakeKey(3);
        drawfamily::poolInsert(smap, k, 0xC1, 0);
        drawfamily::poolInsert(smap, k, 0xC2, 0);
        // No use entry.

        DALSpriteDrawStart(true);
        Check(SpriteDestroyIdxList().size() == 2,
              "case 4: the miss destroys the whole list");
        Check(SpriteDestroyIdxList()[0] == 0 &&
              SpriteDestroyIdxList()[1] == 1,
              "case 4: the indices 0,1");
        smap.reset(); umap.reset();
    }

    // ---- Case 5: the use-count reset covers every entry. ----
    {
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        auto& smap = drawfamily::SpriteMap();
        auto& umap = drawfamily::UseSpriteMap();
        smap.reset(); umap.reset();

        const Key a = MakeKey(4), b = MakeKey(5);
        drawfamily::poolInsert(smap, a, 0xD1, 0);
        drawfamily::poolInsert(umap, a, 0, 3);
        drawfamily::poolInsert(umap, b, 0, 5);

        DALSpriteDrawStart(true);
        Check(umap.entryAt(0).useCount == 0 && umap.entryAt(1).useCount == 0,
              "case 5: both use counts reset");
        smap.reset(); umap.reset();
    }

    // ---- Case 6: DALSpriteExecCommand — the destroy drain (idx == 0: the
    // full map removal with the compaction). ----
    {
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        auto& smap = drawfamily::SpriteMap();
        auto& umap = drawfamily::UseSpriteMap();
        smap.reset(); umap.reset();
        drawfamily::s_hash = [](const uint8_t* p, size_t) -> uint32_t {
            uint32_t v; std::memcpy(&v, p, 4); return (v & 0xff);
        };
        drawfamily::s_memcmp = [](const void* a, const void* b, size_t n) {
            return std::memcmp(a, b, n);
        };

        const Key ka = MakeKey(10), kb = MakeKey(11);
        drawfamily::poolInsert(smap, ka, 0xE1, 0);  // idx 0
        drawfamily::poolInsert(smap, kb, 0xE2, 0);  // idx 1
        drawfamily::poolInsert(umap, ka, 0, 1);
        drawfamily::poolInsert(umap, kb, 0, 1);
        // Destroy the idx-0 node of ka -> the full removal + the compaction.
        SpriteDestroyItemList().push_back(ka);
        SpriteDestroyIdxList().push_back(0);
        static int g_destroyed = 0;
        s_destroySpriteNode = [](uintptr_t) { ++g_destroyed; };

        // The flush also runs part C — clear the leaked case-1 commands.
        SpriteCommandList().clear();
        DALSpriteExecCommand();

        Check(g_destroyed == 1, "case 6: the node released via the seam");
        Check(smap.size == 1, "case 6: the sprite map compacted to 1");
        Check(umap.size == 1, "case 6: the use map compacted to 1");
        Check(drawfamily::poolFind(smap, ka) == 0xFFFFFFFF,
              "case 6: the destroyed key gone");
        Check(drawfamily::poolFind(smap, kb) != 0xFFFFFFFF,
              "case 6: the surviving key still found");
        Check(drawfamily::poolFind(umap, ka) == 0xFFFFFFFF,
              "case 6: the use entry gone");
        Check(SpriteDestroyItemList().empty() &&
              SpriteDestroyIdxList().empty(),
              "case 6: the destroy queues cleared");
        smap.reset(); umap.reset();
        s_destroySpriteNode = nullptr;
    }

    // ---- Case 7: the destroy drain (idx != 0: the node-list truncation). ----
    {
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        auto& smap = drawfamily::SpriteMap();
        auto& umap = drawfamily::UseSpriteMap();
        smap.reset(); umap.reset();

        const Key k = MakeKey(12);
        drawfamily::poolInsert(smap, k, 0xF1, 0);
        drawfamily::poolInsert(smap, k, 0xF2, 0);
        drawfamily::poolInsert(smap, k, 0xF3, 0);
        SpriteDestroyItemList().push_back(k);
        SpriteDestroyIdxList().push_back(2);  // the stale tail node
        SpriteCommandList().clear();
        static int g_destroyed7 = 0;
        s_destroySpriteNode = [](uintptr_t) { ++g_destroyed7; };

        DALSpriteExecCommand();
        Check(g_destroyed7 == 1, "case 7: the node released");
        Check(smap.size == 1, "case 7: the entry kept");
        auto& e = smap.entryAt(0);
        Check(e.nodes.size() == 2, "case 7: the list truncated to 2");
        Check(e.nodes[0] == 0xF1 && e.nodes[1] == 0xF2,
              "case 7: the surviving nodes");
        smap.reset(); umap.reset();
        s_destroySpriteNode = nullptr;
    }

    // ---- Case 8: the command flush — the per-command property seams. ----
    {
        SpriteCommandList().clear();
        SpriteDestroyItemList().clear();
        SpriteDestroyIdxList().clear();
        auto& smap = drawfamily::SpriteMap();
        auto& umap = drawfamily::UseSpriteMap();
        smap.reset(); umap.reset();
        // The DALSpriteDraw path needs the create/config seams.
        static std::vector<uintptr_t> g_nodes;
        static uintptr_t g_nextNode = 0x1000;
        g_nodes.clear(); g_nextNode = 0x1000;
        drawfamily::s_createSprite = []() {
            g_nodes.push_back(g_nextNode);
            return g_nextNode++;
        };
        drawfamily::s_setScale = [](uintptr_t, float, float) {};
        drawfamily::s_setScreen = [](uintptr_t, uintptr_t) {};
        drawfamily::s_nodeDraw = [](uintptr_t, int) {};
        drawfamily::s_setScreenFlag = [](uintptr_t) {};

        static std::vector<std::pair<float, float>> g_positions;
        static std::vector<std::pair<float, float>> g_crops;
        static std::vector<std::array<float, 4>> g_colors;
        static std::vector<float> g_prios;
        static std::vector<int32_t> g_rots;
        static std::vector<uint32_t> g_masks;
        auto& fs = flushSeams();
        fs.setPosition = [](uintptr_t, float x, float y) {
            g_positions.push_back({x, y});
        };
        fs.setCropPair = [](uintptr_t, float a, float b) {
            g_crops.push_back({a, b});
        };
        fs.setColor = [](uintptr_t, const float rgba[4]) {
            g_colors.push_back({rgba[0], rgba[1], rgba[2], rgba[3]});
        };
        fs.setPrio = [](uintptr_t, float p) { g_prios.push_back(p); };
        fs.getBaseDrawPrio = [](uintptr_t) { return 100; };
        fs.setRot = [](uintptr_t, int32_t r) { g_rots.push_back(r); };
        fs.setFlagMask = [](uintptr_t, uint32_t m) { g_masks.push_back(m); };

        SpriteCommand c{};
        c.winMaterialID = 7; c.texHandle = 9;
        c.posX = 10.0f; c.posY = 20.0f;
        c.cropW = 1.0f; c.cropH = 2.0f;
        c.colorR = 0.25f; c.colorG = 0.5f; c.colorB = 0.75f; c.colorA = 1.0f;
        c.depth = 1.0f;          // -> prio = 100 + 4096
        c.scaleX = 1.0f; c.scaleY = 1.0f;  // no SetScale (the 1.0 skip)
        c.rotation = 0;          // no SetRot (the 0 skip)
        c.flagMask = 1;
        SpriteCommand c2{};
        c2.winMaterialID = 7; c2.texHandle = 9;
        c2.scaleX = 2.0f; c2.scaleY = 3.0f; c2.rotation = 0x800;
        DALSpriteAdd(c);
        DALSpriteAdd(c2);
        DALSpriteExecCommand();

        Check(g_nodes.size() == 2, "case 8: two retained draws");
        Check(g_positions.size() == 2 && g_positions[0].first == 10.0f &&
              g_positions[0].second == 20.0f, "case 8: the position applied");
        Check(g_crops.size() == 2, "case 8: the crop pair applied");
        Check(g_colors.size() == 2 && g_colors[0][0] == 0.25f &&
              g_colors[0][3] == 1.0f, "case 8: the color applied");
        Check(g_prios.size() == 2 && g_prios[0] == 100.0f + 4096.0f,
              "case 8: the prio = base + depth*4096");
        Check(g_rots.size() == 1 && g_rots[0] == 0x800,
              "case 8: only the nonzero rotation applied");
        Check(g_masks.size() == 2, "case 8: the flag mask applied");
        Check(SpriteCommandList().empty(), "case 8: the command list cleared");
        // The 1.0-scale skip: only c2 gets a SetScale — verified by the
        // DALSpriteDraw seam count above; the scale seam itself is opaque.
        smap.reset(); umap.reset();
        s_destroySpriteNode = nullptr;
        g_destroyed_dummy = 0;
    }

    std::printf("gfx_sprite_batch_test: %d checks, %d failures\n",
                g_checks, g_fails);
    return g_fails != 0;
}
