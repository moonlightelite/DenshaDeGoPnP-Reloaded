// menu_alias_atlas_test.cpp - the ALTX parser (assets/altx_atlas.h, ALTextureAtxLoader::Load 0x328240) and the menu pack alias tables
// (graphics/menu_alias_atlas.h, ReplaceUsMenuTexture 0x21401c / ReplaceFjMenuTexture 0x2140b4 / ReplaceLectTexture 0x214108).
// The synthetic containers test the format reading (both table modes, the centre points); the real-data checks (skipped when the
// game data is not found) pin the facts the port rests on: the 41 / 33 children of OptionMenu.atx / DiaThumb.atx, the plate
// "E231系500番台" of the route-select page (slot 305 = id 0x510117 = (228, 312, 172 x 21), centre (-2, -1)), the sampled payload
// hash of the OptionMenu sheet = the token of the original's GL trace (s090a524c26019cd7) and that every alias record resolves.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "assets/altx_atlas.h"
#include "graphics/menu_alias_atlas.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static void put16(std::vector<uint8_t>& b, size_t off, uint32_t v) { b[off] = uint8_t(v); b[off + 1] = uint8_t(v >> 8); }
static void put32(std::vector<uint8_t>& b, size_t off, uint32_t v) { put16(b, off, v & 0xffff); put16(b, off + 2, v >> 16); }

// a 2-child ALTX: child 0 (id 0x510101, flags 6: centre points) bounds (1,2,3,4) centre (-2,-1); child 1 (id 0x510102, flags 4) bounds (5,6,7,8)
static std::vector<uint8_t> makeAltx(int mode) {
    std::vector<uint8_t> b(0x40 + 0x20 + 16, 0);
    std::memcpy(b.data(), "ALTX", 4);
    b[4] = uint8_t(mode);
    b[5] = 0;
    put16(b, 6, 2);
    put32(b, 8, 0x40);
    put16(b, 0xc, 0x10);
    put16(b, 0xe, mode == 0 ? 0x24 : 0x14);
    put32(b, 0x10, 0x510101); put16(b, 0x14, 1); b[0x16] = 6;
    put16(b, 0x18, 1); put16(b, 0x1a, 2); put16(b, 0x1c, 3); put16(b, 0x1e, 4);
    put16(b, 0x20, uint16_t(-2)); put16(b, 0x22, uint16_t(-1));
    put32(b, 0x24, 0x510102); put16(b, 0x28, 1); b[0x2a] = 4;
    put16(b, 0x2c, 5); put16(b, 0x2e, 6); put16(b, 0x30, 7); put16(b, 0x32, 8);
    std::memcpy(b.data() + 0x40, "ALIG", 4);
    b[0x44] = 1; b[0x45] = 1;
    std::memcpy(b.data() + 0x48, "BGRA", 4);
    put32(b, 0x50, 2); put32(b, 0x54, 2); put32(b, 0x5c, 0x20);
    for (int i = 0; i < 4; ++i) {             // BGRA pixels (10 * i + 1, 2, 3, 4) -> RGBA (3, 2, 10 * i + 1, 4)
        b[0x60 + 4 * i + 0] = uint8_t(10 * i + 1);
        b[0x60 + 4 * i + 1] = 2;
        b[0x60 + 4 * i + 2] = 3;
        b[0x60 + 4 * i + 3] = 4;
    }
    return b;
}

static void testSynthetic() {
    for (int mode = 0; mode < 2; ++mode) {
        const auto b = makeAltx(mode);
        AltxAtlas a;
        CHECK(parseAltxAtlas(b.data(), b.size(), a), "the synthetic ALTX parses");
        CHECK(a.children.size() == 2, "two children");
        CHECK(a.width == 2 && a.height == 2 && a.rgba.size() == 16, "the 2x2 image");
        CHECK(a.rgba[0] == 3 && a.rgba[1] == 2 && a.rgba[2] == 1 && a.rgba[3] == 4, "BGRA -> RGBA of the first pixel");
        CHECK(a.rgba[4 * 3 + 2] == 31, "BGRA -> RGBA of the last pixel");
        const AltxChild* c0 = a.find(0x510101);
        const AltxChild* c1 = a.find(0x510102);
        CHECK(c0 && c1 && !a.find(0x510103), "the ids resolve");
        if (c0 && c1) {
            CHECK(c0->bounds.size() == 1 && c0->bounds[0].x == 1 && c0->bounds[0].y == 2 && c0->bounds[0].w == 3 && c0->bounds[0].h == 4,
                  "child 0 bounds");
            CHECK(c0->centerX() == -2 && c0->centerY() == -1, "child 0 centre point");
            CHECK(c0->linear(), "child 0 flag 4");
            CHECK(c1->bounds.size() == 1 && c1->bounds[0].x == 5 && c1->bounds[0].w == 7 && c1->bounds[0].h == 8, "child 1 bounds");
            CHECK(c1->centers.empty() && c1->centerX() == 0 && c1->centerY() == 0, "child 1 has no centre point");
        }
    }
    {
        auto b = makeAltx(1);
        b[0] = 'X';
        AltxAtlas a;
        CHECK(!parseAltxAtlas(b.data(), b.size(), a), "a bad magic is rejected");
        b = makeAltx(1);
        b.resize(0x30);
        CHECK(!parseAltxAtlas(b.data(), b.size(), a), "a truncated file is rejected");
    }
}

// the sampled payload hash of tools/glxtrace.c (GLXTRACE_SAMPLED=1)
static uint64_t sampledHash(const uint8_t* p, size_t n) {
    uint64_t h = 1469598103934665603ULL;
    size_t i, step;
    for (i = 0; i < n && i < 64; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    for (i = n > 64 ? n - 64 : 64; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    step = n / 4096;
    if (step == 0) step = 1;
    for (i = 0; i < n; i += step) { h ^= p[i]; h *= 1099511628211ULL; }
    for (i = 0; i < 4; ++i) { h ^= uint8_t(n >> (8 * i)); h *= 1099511628211ULL; }
    return h;
}

static std::string findData() {
    std::vector<std::string> cands;
    if (const char* e = std::getenv("DGF_DATA_DIR")) cands.push_back(e);   // the lane's test runner (rpi5_run_tests.sh)
    if (const char* e = std::getenv("DGF_DATA")) cands.push_back(e);
    cands.push_back("Data");
    cands.push_back("../Data");
    cands.push_back("../../dgtyp3zzzz.tar/Data");
    if (const char* h = std::getenv("HOME")) {
        cands.push_back(std::string(h) + "/Data");
        cands.push_back(std::string(h) + "/dgtyp3zzzz.tar/Data");
    }
    cands.push_back("$HOME/code/dgtyp3zzzz.tar/Data");
    for (const auto& c : cands) {
        std::FILE* f = std::fopen((c + "/OptionMenu.atx").c_str(), "rb");
        if (f) { std::fclose(f); return c; }
    }
    return "";
}

static void testTables() {
    CHECK(menualias::kUsRecCount == 69, "69 US records");
    std::set<int> slots;
    for (size_t i = 0; i < menualias::kUsRecCount; ++i) slots.insert(menualias::kUsRecs[i].slot);
    CHECK(slots.size() == 69, "the US slots are distinct");
    CHECK(menualias::kUsRecs[0].slot == 0x169, "the first record: slot 0x169");
    CHECK(slots.count(291) && slots.count(322) && !slots.count(323), "the 32 plate slots are 291 .. 322");
    CHECK(slots.count(361) && slots.count(368) && slots.count(476) && slots.count(477) && slots.count(495) && slots.count(496) &&
              slots.count(497) && slots.count(634) && slots.count(638) && slots.count(655) && slots.count(670) && slots.count(703) &&
              slots.count(705),
          "the photograph / icon slots");
    CHECK(menualias::kFjRecs[0].slot == 257 && menualias::kFjRecs[0].id == 0x510100, "FJ slot 257");
    CHECK(menualias::kLectRecs[0].slot == 2 && menualias::kLectRecs[1].id == 0x510108, "Lect slots 2 / 3");
}

static void testRealData() {
    const std::string dir = findData();
    if (dir.empty()) {
        std::printf("SKIP real-data checks: OptionMenu.atx not found (set DGF_DATA)\n");
        return;
    }
    AltxAtlas dia, opt;
    CHECK(loadAltxAtlasFile(dir + "/DiaThumb.atx", dia), "DiaThumb.atx loads (ALLZ + ALTX)");
    CHECK(loadAltxAtlasFile(dir + "/OptionMenu.atx", opt), "OptionMenu.atx loads");
    CHECK(opt.width == 512 && opt.height == 424 && opt.children.size() == 41, "OptionMenu: 512 x 424, 41 children");
    CHECK(dia.width == 512 && dia.height == 160 && dia.children.size() == 33, "DiaThumb: 512 x 160, 33 children");
    char tok[40];
    std::snprintf(tok, sizeof tok, "s%016llx", (unsigned long long)sampledHash(opt.rgba.data(), opt.rgba.size()));
    CHECK(std::strcmp(tok, "s090a524c26019cd7") == 0, "the OptionMenu RGBA payload hash is the token of the original's GL trace upload");
    // the plate of slot 305 (Yamanote's "E231-500" plate in the route-select page)
    const AltxChild* plate = opt.find(0x510117);
    CHECK(plate && plate->bounds.size() == 1, "child 0x510117");
    if (plate) {
        const AltxBounds& r = plate->bounds[0];
        CHECK(r.x == 228 && r.y == 312 && r.w == 172 && r.h == 21, "plate bounds (228, 312, 172 x 21): the trace's uv (0.4443,0.7347)-(0.7803,0.7842)");
        CHECK(plate->centerX() == -2 && plate->centerY() == -1, "plate centre point (-2, -1)");
        const float u0 = (r.x - 0.5f) / 512.0f, u1 = (r.x + r.w - 0.5f) / 512.0f, v0 = (r.y - 0.5f) / 424.0f, v1 = (r.y + r.h - 0.5f) / 424.0f;
        CHECK(std::fabs(u0 - 0.4443f) < 1e-4f && std::fabs(u1 - 0.7803f) < 1e-4f && std::fabs(v0 - 0.7347f) < 1e-4f && std::fabs(v1 - 0.7842f) < 1e-4f,
              "the -0.5 texel uv of the plate is the trace's");
    }
    // every record of the three tables resolves to a child; the heads get distinct handles
    menualias::Pool pool;
    pool.items.push_back({&dia, 11});
    pool.items.push_back({&opt, 12});
    static uint16_t heads[800][8];
    gfx::comMemTexRegistry().clear();
    const auto headOf = [](int slot) -> const void* { return slot >= 0 && slot < 800 ? &heads[slot] : nullptr; };
    CHECK(menualias::bindRecords(menualias::kUsRecs, menualias::kUsRecCount, pool, headOf) == 69, "all 69 US records bind");
    CHECK(menualias::bindRecords(menualias::kFjRecs, 1, pool, headOf) == 1, "the FJ record binds");
    CHECK(menualias::bindRecords(menualias::kLectRecs, 2, pool, headOf) == 2, "the Lect records bind");
    std::set<uintptr_t> handles;
    for (const auto& kv : gfx::comMemTexRegistry()) {
        CHECK(kv.second.child && kv.second.atlasGl != 0 && kv.second.rw > 0 && kv.second.rh > 0, "a bound entry is a child with bounds");
        handles.insert(kv.second.gl);
    }
    CHECK(handles.size() == gfx::comMemTexRegistry().size(), "every child has its own handle");
    const auto it = gfx::comMemTexRegistry().find(&heads[305]);
    CHECK(it != gfx::comMemTexRegistry().end() && it->second.atlasGl == 12 && it->second.rx == 228 && it->second.ry == 312 &&
              it->second.rw == 172 && it->second.rh == 21 && it->second.cx == -2 && it->second.cy == -1,
          "slot 305 is the 172 x 21 plate of the OptionMenu sheet");
    const auto it2 = gfx::comMemTexRegistry().find(&heads[364]);
    CHECK(it2 != gfx::comMemTexRegistry().end() && it2->second.atlasGl == 11 && it2->second.rw == 56 && it2->second.rh == 40,
          "slot 364 is a 56 x 40 photograph of the DiaThumb sheet");
    gfx::comMemTexRegistry().clear();
}

// The quads of two child textures against the original's own GL trace (the route-select page capture sm1, GLXTRACE_VERTS=1, 1280x720):
//   the plate "E231系500番台" (slot 305), settled: rect (228.57, 540.00)-(523.50, 576.01), uv (0.4443, 0.7347)-(0.7803, 0.7842), the sprite
//   at (58, 314) (attach group + glyph offsets of inLootMenu), scale 0x1001 / 4096 (baseReg field20 / field24);
//   the StartCheck controller (FJ slot 257 = 0x510100): rect (439.43, 209.14)-(957.27, 478.35), uv (-0.0010, -0.0012)-(0.5889, 0.3691), the
//   exam sprite at (300 - 344 / 2 + 55, 210 - 184 / 2) = (183, 118) from the pack head's 344 x 184, scale 0x1001 / 4096.
static void testQuads() {
    const std::string dir = findData();
    if (dir.empty()) return;
    AltxAtlas opt;
    if (!loadAltxAtlasFile(dir + "/OptionMenu.atx", opt)) return;
    menualias::Pool pool;
    pool.items.push_back({&opt, 12});
    static uint16_t heads[800][8];   // slots up to 705 (the icons 476 / 477 are read below)
    gfx::comMemTexRegistry().clear();
    const auto headOf = [](int slot) -> const void* { return slot >= 0 && slot < 800 ? &heads[slot] : nullptr; };
    menualias::bindRecords(menualias::kUsRecs, menualias::kUsRecCount, pool, headOf);
    menualias::bindRecords(menualias::kFjRecs, 1, pool, headOf);
    const float nativeScale = 720.0f * 0.00238095247f;                       // DALSpriteExecCommand SpBase scale (0x3b1c09c1)
    const float offX = (1280.0f - 600.0f * nativeScale) * 0.5f;
    const float scale = 4097.0f / 4096.0f;                                    // 0x1001 * 2^-12
    const auto quad = [&](int slot, float posX, float posY, float out[4]) {
        const auto& e = gfx::comMemTexRegistry().at(&heads[slot]);
        const auto pv = menualias::childPivot(e, 0.0f, 0.0f, scale, scale);
        out[0] = (posX - pv.x) * nativeScale + offX;
        out[1] = (posY - pv.y) * nativeScale;
        out[2] = out[0] + float(e.rw) * scale * nativeScale;
        out[3] = out[1] + float(e.rh) * scale * nativeScale;
    };
    float r[4];
    quad(305, 58.0f, 314.0f, r);
    CHECK(std::fabs(r[0] - 228.57f) < 0.02f && std::fabs(r[1] - 540.00f) < 0.02f && std::fabs(r[2] - 523.50f) < 0.02f && std::fabs(r[3] - 576.01f) < 0.02f,
          "the settled plate quad is the original's (228.57, 540.00)-(523.50, 576.01)");
    quad(257, 183.0f, 118.0f, r);
    CHECK(std::fabs(r[0] - 439.43f) < 0.02f && std::fabs(r[1] - 209.14f) < 0.02f && std::fabs(r[2] - 957.27f) < 0.02f && std::fabs(r[3] - 478.35f) < 0.02f,
          "the StartCheck controller quad is the original's (439.43, 209.14)-(957.27, 478.35)");
    const auto uv = menualias::childUv(gfx::comMemTexRegistry().at(&heads[257]), -0.5f);
    CHECK(std::fabs(uv.u0 + 0.0010f) < 1e-4f && std::fabs(uv.v0 + 0.0012f) < 1e-4f && std::fabs(uv.u1 - 0.5889f) < 1e-4f && std::fabs(uv.v1 - 0.3691f) < 1e-4f,
          "the StartCheck controller uv is the original's");
    // the icons the Options rows draw: child 0x510101 (48 x 28, centre (0, -10)) / 0x510102 (46 x 42, centre (0, -4)) sit centred in the 50-high pack slot
    const auto& i476 = gfx::comMemTexRegistry().at(&heads[476]);
    const auto& i477 = gfx::comMemTexRegistry().at(&heads[477]);
    CHECK(i476.rw == 48 && i476.rh == 28 && i476.cy == -10 && std::abs((50 - i476.rh) / 2 + i476.cy) <= 1, "icon 476: the centre point re-centres the 28-high child in the 50-high slot (+/- 1)");
    CHECK(i477.rw == 46 && i477.rh == 42 && i477.cy == -4 && (50 - i477.rh) / 2 + i477.cy == 0, "icon 477: the centre point re-centres the 42-high child in the 50-high slot");
    gfx::comMemTexRegistry().clear();
}

int main() {
    testSynthetic();
    testTables();
    testRealData();
    testQuads();
    if (failures == 0) std::printf("menu_alias_atlas_test: all checks passed\n");
    return failures ? 1 : 0;
}
