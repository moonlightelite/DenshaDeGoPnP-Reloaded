// tests/gfx_sprite_drain_test.cpp — the sprite_drain.h locks: sortSprite
// (0x1b1350) — the gates, the attach fixup, the DALSpriteCommand build
// (the authoritative 0x44 layout), the seams, and the flush contract.
#include "../src/graphics/sprite_drain.h"

#include <cstdio>
#include <vector>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf::gfx::spritedrain;

// The captured seam state.
static std::vector<SpriteCommand> g_added;
static std::vector<uint32_t> g_matLookups;
static std::vector<uint32_t> g_texLookups;
static std::vector<std::pair<uint32_t, void*>> g_suspends;
static int g_drawStarts = 0;
static uint32_t g_drawStartArg = 0;

static void ResetSeams() {
    g_added.clear(); g_matLookups.clear(); g_texLookups.clear();
    g_suspends.clear(); g_drawStarts = 0; g_drawStartArg = 0;
}
static DrainSeams MakeSeams() {
    DrainSeams s;
    s.add = [](const SpriteCommand& c) { g_added.push_back(c); };
    s.drawStart = [](uint32_t a) { ++g_drawStarts; g_drawStartArg = a; };
    s.suspend2DMan = [](uint32_t w, void* r) { g_suspends.push_back({w, r}); };
    s.getALTexture = [](uint32_t h) { g_texLookups.push_back(h); return h * 7; };
    s.getWinMaterial = [](uint32_t h) { g_matLookups.push_back(h); return h + 0x334; };
    return s;
}

// A record built as raw 0x78 bytes.
struct RawRec {
    std::byte b[0x78];
    void set(uint32_t off, uint32_t v) { std::memcpy(b + off, &v, 4); }
    uint32_t get(uint32_t off) const {
        uint32_t v; std::memcpy(&v, b + off, 4); return v;
    }
};
static void ZeroRec(RawRec& r) { std::memset(r.b, 0, sizeof(r.b)); }

int main() {
    // ---- Case 1: the full valid record — every command field. ----
    {
        ResetSeams();
        RawRec a, b;
        ZeroRec(a); ZeroRec(b);
        a.set(0x04, 1);          // active
        a.set(0x08, 0x400);      // depth in  -> 0x400 * 2^-8 = 4.0
        a.set(0x0c, 0x40000000); // flags (bit 30 set -> flagMask 1)
        a.set(0x10, 0x1234);     // the win handle
        a.set(0x18, 300);        // posX
        a.set(0x1c, 205);        // posY
        a.set(0x20, 0x10002);    // width (the low u16 = 2)
        a.set(0x24, 0x30004);    // height (the low u16 = 4)
        a.set(0x28, 0x110011);   // field08 = 0x0011
        a.set(0x2c, 0x220022);   // field0a = 0x0022
        a.set(0x30, 0x40ff7f3f); // the color: R=0x3f G=0x7f B=0xff A=0x40
        a.set(0x50, 0x55aa);     // the tex handle
        a.set(0x54, 16);         // cropW
        a.set(0x58, 32);         // cropH
        a.set(0x5c, 0x1000);     // scaleX fixed -> 1.0
        a.set(0x60, 0x1000);     // scaleY fixed -> 1.0
        a.set(0x64, 0x100);      // rotation -> 0x1000
        b.set(0x04, 0);          // inactive -> skipped entirely

        const RawRec recs[2] = {a, b};
        sortSpriteImpl(recs, recs + 2, MakeSeams());

        Check(g_added.size() == 1, "case 1: one command emitted");
        Check(g_suspends.size() == 1, "case 1: one suspend (the b record skipped)");
        if (g_added.size() == 1) {
            const auto& c = g_added[0];
            Check(c.winMaterialID == 0x1234 + 0x334, "case 1: winMaterialID via the seam");
            Check(c.texHandle == 0x55aa * 7, "case 1: texHandle via the seam");
            Check(c.field08 == 0x11 && c.field0a == 0x22, "case 1: field08/0a u16 truncation");
            Check(c.width == 2 && c.height == 4, "case 1: width/height u16 truncation");
            Check(c.posX == 300.0f && c.posY == 205.0f, "case 1: posX/posY");
            Check(c.cropW == 16.0f && c.cropH == 32.0f, "case 1: cropW/cropH");
            const float f = 0.007843138f;
            Check(c.colorR == 0x3f * f, "case 1: colorR = 0x3f * 2/255");
            Check(c.colorG == 0x7f * f, "case 1: colorG = 0x7f * 2/255 (no clamp)");
            Check(c.colorB == 1.0f, "case 1: colorB clamps (0xff)");
            Check(c.colorA == 0x40 * f, "case 1: colorA = 0x40 * 2/255");
            Check(c.depth == 4.0f, "case 1: depth = 0x400 * 2^-8");
            Check(c.scaleX == 1.0f && c.scaleY == 1.0f, "case 1: the 0x1000 scale -> One");
            Check(c.rotation == 0x1000, "case 1: rotation = 0x100 << 4");
            Check(c.flagMask == 1, "case 1: flagMask = the flags bit 30");
        }
        Check(g_drawStarts == 1 && g_drawStartArg == 1,
              "case 1: the flush after the walk");
        Check(g_texLookups.size() == 1 && g_texLookups[0] == 0x55aa,
              "case 1: the tex lookup got the handle");
        Check(g_matLookups.size() == 1 && g_matLookups[0] == 0x1234,
              "case 1: the material lookup got the win handle");
    }

    // ---- Case 2: the scale non-0x1000 path. ----
    {
        ResetSeams();
        RawRec a;
        ZeroRec(a);
        a.set(0x04, 1);
        a.set(0x20, 1); a.set(0x24, 1);
        a.set(0x30, 0xff000000); // the alpha byte = 0xff
        a.set(0x50, 9);
        a.set(0x5c, 0x2000);     // -> 0x2000 * 2^-12 = 2.0
        a.set(0x60, 0x0800);     // -> 0.5
        sortSpriteImpl(&a, &a + 1, MakeSeams());
        Check(g_added.size() == 1, "case 2: emitted");
        if (g_added.size() == 1) {
            Check(g_added[0].scaleX == 2.0f, "case 2: scaleX = 0x2000 * 2^-12");
            Check(g_added[0].scaleY == 0.5f, "case 2: scaleY = 0x0800 * 2^-12");
        }
    }

    // ---- Case 3: the attach fixup (rec[0x68] != 0). ----
    {
        ResetSeams();
        RawRec a;
        ZeroRec(a);
        a.set(0x04, 1);
        a.set(0x18, 100); a.set(0x1c, 200); // the stale pos
        a.set(0x20, 1); a.set(0x24, 1);
        a.set(0x30, 0xff000000);
        a.set(0x50, 1);
        a.set(0x68, 7);   // the gate value
        a.set(0x6c, 30);  // the addend
        a.set(0x70, 5);   // -> pos.y = 30 + 5
        sortSpriteImpl(&a, &a + 1, MakeSeams());
        Check(g_added.size() == 1, "case 3: emitted");
        if (g_added.size() == 1) {
            Check(g_added[0].posX == 37.0f, "case 3: posX = 0x68 + 0x6c = 37");
            Check(g_added[0].posY == 35.0f, "case 3: posY = 0x6c + 0x70 = 35");
        }
        // The record's own fields are updated too (the in-place fixup).
        RawRec* mutableRec = &a;
        Check(mutableRec->get(0x18) == 37 && mutableRec->get(0x1c) == 35,
              "case 3: the in-place record fixup");
    }

    // ---- Case 4: the gates skip without the suspend; the tex/alpha gate
    // skips the command but keeps the suspend. ----
    {
        ResetSeams();
        RawRec r[5];
        for (auto& x : r) ZeroRec(x);
        r[0].set(0x04, 0);                        // inactive
        r[1].set(0x04, 1); r[1].set(0x0c, 0x80000000); // negative flags
        r[2].set(0x04, 1); r[2].set(0x20, 0);     // width 0
        r[3].set(0x04, 1); r[3].set(0x24, 0);     // height 0
        r[4].set(0x04, 1); r[4].set(0x20, 1); r[4].set(0x24, 1);
        r[4].set(0x50, 0);                        // tex null -> no cmd, suspend
        sortSpriteImpl(r, r + 5, MakeSeams());
        Check(g_added.size() == 0, "case 4: no commands");
        Check(g_suspends.size() == 1, "case 4: only the tex-gate record suspends");
    }
    {
        ResetSeams();
        RawRec a;
        ZeroRec(a);
        a.set(0x04, 1); a.set(0x20, 1); a.set(0x24, 1);
        a.set(0x50, 5);
        a.set(0x30, 0x00ffffff); // the alpha byte = 0 -> no cmd, suspend
        sortSpriteImpl(&a, &a + 1, MakeSeams());
        Check(g_added.size() == 0, "case 4b: the alpha-byte 0 gate");
        Check(g_suspends.size() == 1, "case 4b: the suspend still runs");
    }

    // Both original decompilers (0x1b1350): only the first packed corner
    // becomes DALSpriteCommand RGBA. The other three colors are retained
    // by menu/shade code but are not gradient inputs to this render path.
    {
        RawRec a;
        ZeroRec(a);
        a.set(4, 1); a.set(0x20, 32); a.set(0x24, 16);
        a.set(0x50, 1); a.set(0x5c, 0x1000); a.set(0x60, 0x1000);
        a.set(0x30, 0x40302010);
        for (uint32_t other : {0u, 0x80808080u, 0xffffffffu, 0x00800000u}) {
            ResetSeams();
            for (uint32_t offset : {0x38u, 0x40u, 0x48u}) a.set(offset, other);
            sortSpriteImpl(&a, &a + 1, MakeSeams());
            Check(g_added.size() == 1, "corner isolation: one command");
            if (!g_added.empty()) {
                const auto& c = g_added[0];
                Check(c.colorR == 16 * 0.007843138f && c.colorG == 32 * 0.007843138f &&
                      c.colorB == 48 * 0.007843138f && c.colorA == 64 * 0.007843138f,
                      "corner isolation: other corners do not affect emitted RGBA");
            }
        }
        ResetSeams();
        a.set(0x30, 0x00302010);
        a.set(0x38, 0xffffffff); a.set(0x40, 0xffffffff); a.set(0x48, 0xffffffff);
        sortSpriteImpl(&a, &a + 1, MakeSeams());
        Check(g_added.empty(), "corner isolation: first alpha gates even with opaque other corners");
    }

    // ---- Case 5: the flush contract. ----
    {
        ResetSeams();
        RawRec a;
        ZeroRec(a);
        sortSpriteImpl(&a, &a, MakeSeams()); // the empty range
        Check(g_added.size() == 0 && g_suspends.size() == 0,
              "case 5: the empty range walks nothing");
        Check(g_drawStarts == 1, "case 5: the flush still runs");
        ResetSeams();
        sortSpriteImpl(nullptr, nullptr, MakeSeams()); // spBuff null
        Check(g_drawStarts == 0,
              "case 5: the null pool skips the flush entirely");
    }

    std::printf("gfx_sprite_drain_test: %d checks, %d failures\n",
                g_checks, g_fails);
    return g_fails != 0;
}
