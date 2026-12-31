// gfx_material_test.cpp — L2 material draw-packet producer (confirmed subset).
//
// Pins the ported ALMaterial's (src/graphics/resources.h) draw-packet EMIT-
// TION — the byte-exact target the L3 Executor (drawlist.h) replays into GL.
// Every assertion below is against a decompiled original emitter (research/
// R-l2-4.md); the packet stream is the confirmed byte-exact subset.
//
// What is CONFIRMED here (opcode, aux, payload, order — from the decompiles):
//   1. State word init 0xe000 + the bit-mask setters whose writers are traced
//      (depth_test 15, depth_write 14, color_write 13, stencil 9, alpha 8,
//      cull 19-20, fog 21, stencil_write 22, tex_count 24-27). The blend-mode
//      WRITER (bits 28-31) is a clean-room seam (emitter state>>28 confirmed,
//      native writer CONFIRM-PENDING) — exercised only to drive the 0x40 emit.
//   2. UseAll (0x386680) packet order:
//      ApplyTexture -> 0x3f SetTest -> 0x40 SetBlend -> ApplyEtc. (ApplyLight
//      is static-state / no packet — a deferred ALVertexList seam, not tested.)
//   3. ApplyTexture: texCount 0 -> ActiveTexture(GL_TEXTURE0) +
//      BindTexture(GL_TEXTURE_2D, name 0); texCount N -> per-slot Use, each
//      emitting ActiveTexture(0x84c0+i) + BindTexture(GL_TEXTURE_2D, name_i).
//   4. ApplyTest (0x3865dc): the 4-bit key packing
//      (bit0 depth_test, bit1 depth_write, bit2 stencil_test, bit3 stencil_write).
//   5. ApplyColor (0x3867dc): SetBlend(state>>28).
//   6. ApplyEtc (0x386620): cull 0 -> Disable(GL_CULL_FACE); 1 -> Enable +
//      CullFace(BACK 0x404); 2 -> Enable + CullFace(FRONT_AND_BACK 0x405).
//      (Mode 3 is not observed in-game; its BACK result is the confirmed else
//      branch, included only to pin the fallback — not a real draw state.)
//
// No OpenGL: the packets are inspected as raw bytes in the Recorder (the same
// retained stream the L3 Executor dispatches).

#include "../src/graphics/resources.h"
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace dgf;
using namespace dgf::gfx;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("[PASS] %s\n", msg); } \
    else { printf("[FAIL] %s\n", msg); ++g_fail; } \
} while (0)

// Compare a 4-float vector against expected components with a small tolerance
// (the ApplyLight math below uses exact values; the tolerance guards against
// platform FP differences).
static bool v4Close(const ALVector4& a, float x, float y, float z, float w) {
    auto close = [](float p, float q) { float d = p - q; if (d < 0) d = -d; return d < 1e-6f; };
    return close(a.v[0], x) && close(a.v[1], y) && close(a.v[2], z) && close(a.v[3], w);
}

// ── record walker ───────────────────────────────────────────────────────────
// One decoded draw-packet record: [u16 op][u16 aux][payload].
struct Rec {
    uint16_t op = 0;
    uint16_t aux = 0;
    std::vector<uint8_t> payload;
};

static std::vector<Rec> walk(const Recorder& rec) {
    std::vector<Rec> out;
    const std::vector<uint8_t>& d = rec.data();
    size_t off = 0;
    while (off + 4 <= d.size()) {
        const uint16_t op = (uint16_t)(d[off] | (d[off + 1] << 8));
        const uint16_t aux = (uint16_t)(d[off + 2] | (d[off + 3] << 8));
        const size_t total = PacketSize::record((DrawPacketOpcode)op);
        if (total == 0) break;  // unknown opcode — defensive stop
        Rec r;
        r.op = op;
        r.aux = aux;
        r.payload.assign(d.begin() + off + 4, d.begin() + off + total);
        out.push_back(std::move(r));
        off += total;
    }
    return out;
}

static uint32_t payloadU32(const Rec& r, size_t at) {
    return (uint32_t)r.payload[at] | ((uint32_t)r.payload[at + 1] << 8) |
           ((uint32_t)r.payload[at + 2] << 16) | ((uint32_t)r.payload[at + 3] << 24);
}

// Dereference a pointer-valued payload operand and read the u32 it points at
// (the P2V operand convention: the record stores a pointer to a pinned copy).
static uint32_t ptrU32(const Rec& r, size_t at) {
    uintptr_t p;
    std::memcpy(&p, r.payload.data() + at, sizeof(p));
    uint32_t v;
    std::memcpy(&v, (const void*)p, sizeof(v));
    return v;
}

// (op, value) for compact sequence comparison. Header-only packets
// (SetTest 0x3f / SetBlend 0x40) carry the value in aux; scalar-op packets
// carry it in payload[0].
struct OV { uint16_t op; uint32_t val; };
static OV ov(const Rec& r) {
    if (r.op == 0x3F || r.op == 0x40) return {r.op, r.aux};
    if (r.payload.size() >= 4) return {r.op, payloadU32(r, 0)};
    return {r.op, 0};
}
static bool sameSeq(const std::vector<Rec>& got, const std::vector<OV>& want) {
    if (got.size() != want.size()) return false;
    for (size_t i = 0; i < want.size(); ++i) {
        const OV g = ov(got[i]);
        if (g.op != want[i].op || g.val != want[i].val) return false;
    }
    return true;
}

int main() {
    printf("=== L2 ALMaterial Draw-Packet Producer Test ===\n\n");

    // ── 1. State word init + setters ────────────────────────────────────────
    {
        ALMaterial m;
        CHECK(m.StateWord() == 0xe000, "state word init 0xe000 (color|depth write|depth test)");
        m.SetZTestEnable(false);
        CHECK((m.StateWord() & 0x8000) == 0, "SetZTestEnable(false) clears bit15");
        CHECK((m.StateWord() & 0x4000) == 0x4000, "depth_write bit14 survives a depth_test toggle");
        m.SetZWriteEnable(false);
        CHECK((m.StateWord() & 0x4000) == 0, "SetZWriteEnable(false) clears bit14");
        m.SetColorWriteEnable(false);
        CHECK((m.StateWord() & 0x2000) == 0, "SetColorWriteEnable(false) clears bit13");
        m.SetCullMode(2);
        CHECK(((m.StateWord() >> 19) & 3) == 2, "SetCullMode(2) -> bits19-20 == 2");
        m.SetBlendMode(4);
        CHECK(((m.StateWord() >> 28) & 0xF) == 4, "SetBlendMode(4) -> bits28-31 == 4");
        m.SetStencilWriteEnable(true);
        CHECK((m.StateWord() & 0x400000) != 0, "SetStencilWriteEnable sets bit22");
        m.SetStencilTestEnable(true);
        CHECK((m.StateWord() & 0x200) != 0, "SetStencilTestEnable sets bit9");
        m.SetAlphaTestEnable(true);
        CHECK((m.StateWord() & 0x100) != 0, "SetAlphaTestEnable sets bit8");
        m.SetFogEnable(true);
        CHECK((m.StateWord() & 0x200000) != 0, "SetFogEnable sets bit21");
    }

    // ── 2. UseAll emission order (default material) ─────────────────────────
    // state 0xe000: depth_test=1, depth_write=1, cull=0, blend=0, tex=0.
    {
        ALMaterial m;
        Recorder rec;
        m.UseAll(rec);
        const auto rs = walk(rec);
        const std::vector<OV> want = {
            {0x05, 0x84c0},  // ApplyTexture: ActiveTexture GL_TEXTURE0
            {0x04, 0xde1},   // ApplyTexture: BindTexture GL_TEXTURE_2D (name 0)
            {0x3F, 3},       // ApplyTest: key = depth_test|depth_write = 1|2 = 3
            {0x40, 0},       // ApplyColor: SetBlend(state>>28 = 0)
            {0x01, 0xb44},   // ApplyEtc: cull 0 -> Disable(GL_CULL_FACE)
        };
        CHECK(rs.size() == want.size(),
              "UseAll emits exactly 5 packets (tex dummy + test + blend + cull)");
        CHECK(sameSeq(rs, want),
              "UseAll sequence exact: Active/Bind/SetTest(3)/SetBlend(0)/Disable(CULL)");
        // The dummy bind carries name 0 in the P2V operand.
        CHECK(rs.size() >= 2 && ptrU32(rs[1], 4) == 0,
              "dummy ApplyTexture binds GL texture name 0");
    }

    // ── 3. ApplyTest 4-bit key packing ──────────────────────────────────────
    {
        // depth_test=0, depth_write=1, stencil_test=1, stencil_write=1
        // key = 0 | (1<<1) | (1<<2) | (1<<3) = 2+4+8 = 14
        ALMaterial m;
        m.SetZTestEnable(false);
        m.SetStencilTestEnable(true);
        m.SetStencilWriteEnable(true);
        Recorder rec;
        m.ApplyTest(rec);
        const auto rs = walk(rec);
        CHECK(rs.size() == 1 && rs[0].op == 0x3F, "ApplyTest emits one 0x3f SetTest packet");
        CHECK(rs.size() == 1 && rs[0].aux == 14,
              "ApplyTest key=14 (dw|st|sw; dt cleared) — exact 4-bit packing");
    }

    // ── 4. ApplyColor blend mode ────────────────────────────────────────────
    {
        ALMaterial m;
        m.SetBlendMode(4);
        Recorder rec;
        m.ApplyColor(rec);
        const auto rs = walk(rec);
        CHECK(rs.size() == 1 && rs[0].op == 0x40, "ApplyColor emits one 0x40 SetBlend packet");
        CHECK(rs.size() == 1 && rs[0].aux == 4, "ApplyColor SetBlend aux = blend_mode (4)");
    }

    // ── 5. ApplyEtc cull modes ──────────────────────────────────────────────
    {
        struct CullCase { int mode; std::vector<OV> want; const char* name; };
        const CullCase cases[] = {
            {0, {{0x01, 0xb44}}, "cull 0 -> Disable(CULL_FACE)"},
            {1, {{0x00, 0xb44}, {0x06, 0x404}}, "cull 1 -> Enable(CULL) + CullFace(BACK)"},
            {2, {{0x00, 0xb44}, {0x06, 0x405}}, "cull 2 -> Enable(CULL) + CullFace(FRONT_AND_BACK)"},
            {3, {{0x00, 0xb44}, {0x06, 0x404}}, "cull 3 (unobserved) -> else-branch Enable(CULL) + CullFace(BACK)"},
        };
        for (const auto& c : cases) {
            ALMaterial m;
            m.SetCullMode(c.mode);
            Recorder rec;
            m.ApplyEtc(rec);
            const auto rs = walk(rec);
            CHECK(sameSeq(rs, c.want), c.name);
        }
    }

    // ── 6. ApplyTexture with real textures ──────────────────────────────────
    {
        // One texture at slot 0 (name 0x1234): texCount -> 1.
        ALMaterial m;
        ALTexture t0;
        t0.SetName(0x1234);
        m.SetTexture(0, &t0);
        CHECK(m.TexCount() == 1, "SetTexture(0, tex) raises texCount to 1");
        Recorder rec;
        m.ApplyTexture(rec);
        const auto rs = walk(rec);
        // Use(0x84c0) -> ActiveTexture(0x84c0) + BindTexture(0xde1, 0x1234)
        const std::vector<OV> want = {
            {0x05, 0x84c0},
            {0x04, 0xde1},
        };
        CHECK(sameSeq(rs, want), "ApplyTexture(tex@0): ActiveTexture(0x84c0) + BindTexture");
        CHECK(rs.size() >= 2 && ptrU32(rs[1], 4) == 0x1234,
              "ApplyTexture binds the real texture name 0x1234");

        // Two textures (slots 0,1): texCount -> 2; per-slot Use at 0x84c0,0x84c1.
        ALMaterial m2;
        ALTexture a, b;
        a.SetName(0xAA);
        b.SetName(0xBB);
        m2.SetTexture(0, &a);
        m2.SetTexture(1, &b);
        CHECK(m2.TexCount() == 2, "SetTexture(1, tex) raises texCount to 2");
        Recorder rec2;
        m2.ApplyTexture(rec2);
        const auto rs2 = walk(rec2);
        const std::vector<OV> want2 = {
            {0x05, 0x84c0}, {0x04, 0xde1},   // slot 0
            {0x05, 0x84c1}, {0x04, 0xde1},   // slot 1 (GL_TEXTURE0 + 1)
        };
        CHECK(sameSeq(rs2, want2),
              "ApplyTexture(2 tex): per-slot ActiveTexture(0x84c0+i) + BindTexture");
        CHECK(rs2.size() >= 4 && ptrU32(rs2[1], 4) == 0xAA &&
              ptrU32(rs2[3], 4) == 0xBB,
              "ApplyTexture binds names 0xAA (unit0) and 0xBB (unit1)");
    }

    // ── 7. SetTexture texCount compaction on clear ──────────────────────────
    {
        ALMaterial m;
        ALTexture a, b;
        a.SetName(1);
        b.SetName(2);
        m.SetTexture(0, &a);
        m.SetTexture(1, &b);
        CHECK(m.TexCount() == 2, "two slots filled -> texCount 2");
        m.SetTexture(1, nullptr);  // clear the last slot
        CHECK(m.TexCount() == 1, "clearing the last slot compacts texCount to 1");
        m.SetTexture(0, nullptr);  // clear the only slot
        CHECK(m.TexCount() == 0, "clearing the only slot compacts texCount to 0");
    }

    // ── 8. Full UseAll with a texture + cull + blend (composite) ────────────
    {
        ALMaterial m;
        ALTexture t;
        t.SetName(0x55);
        m.SetTexture(0, &t);
        m.SetCullMode(1);          // -> Enable(CULL) + CullFace(BACK)
        m.SetBlendMode(2);         // -> SetBlend(2)
        // state: dt=1, dw=1, st=0, sw=0 -> key = 1|2 = 3
        Recorder rec;
        m.UseAll(rec);
        const auto rs = walk(rec);
        const std::vector<OV> want = {
            {0x05, 0x84c0},   // ApplyTexture: ActiveTexture
            {0x04, 0xde1},    // ApplyTexture: BindTexture (name 0x55)
            {0x3F, 3},        // ApplyTest: key 3
            {0x40, 2},        // ApplyColor: SetBlend(2)
            {0x00, 0xb44},    // ApplyEtc: Enable(CULL)
            {0x06, 0x404},    // ApplyEtc: CullFace(BACK)
        };
        CHECK(sameSeq(rs, want),
              "composite UseAll: tex + SetTest(3) + SetBlend(2) + Enable/CullFace(BACK)");
        CHECK(rs.size() >= 2 && ptrU32(rs[1], 4) == 0x55,
              "composite UseAll binds the texture name 0x55");
    }

    // ── 9. ApplyLight (0x3863e4): dir/colour/specular globals + count ──────
    {
        // identity 3x4 and a 90-degree Z rotation (all exact values)
        ALMatrix mId, mRotZ;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) { mId.m[r][c] = 0.0f; mRotZ.m[r][c] = 0.0f; }
        mId.m[0][0] = 1.0f; mId.m[1][1] = 1.0f; mId.m[2][2] = 1.0f;
        mRotZ.m[0][1] = -1.0f; mRotZ.m[1][0] = 1.0f; mRotZ.m[2][2] = 1.0f;

        // colour descriptors: light1/3 -> White (flag 0), light2 -> custom (bit2)
        uint8_t block2[32] = {};
        const float custom2[4] = {0.5f, 0.25f, 0.125f, 0.75f};
        std::memcpy(block2 + 0x10, custom2, 16);
        ALLightColorDesc desc1, desc2, desc3;
        desc1.flag = 0;    desc1.colorBlock = nullptr;
        desc2.flag = 0x04; desc2.colorBlock = block2;   // colour at block2+0x10
        desc3.flag = 0;    desc3.colorBlock = nullptr;
        ALLightColorObj co1, co2, co3;
        co1.colorDesc = &desc1; co2.colorDesc = &desc2; co3.colorDesc = &desc3;

        // the per-light entries
        ALLightEntry L1, L2, L3;
        L1.matrix = &mId;   L1.colorObj = &co1; L1.dir = {1.0f, 0.0f, 0.0f};
        L1.specular = {0.1f, 0.2f, 0.3f, 0.4f};
        L2.matrix = &mId;   L2.colorObj = &co2; L2.dir = {0.0f, 2.0f, 0.0f};
        L2.specular = {0.5f, 0.6f, 0.7f, 0.8f};
        L3.matrix = &mRotZ; L3.colorObj = &co3; L3.dir = {0.0f, 1.0f, 0.0f};
        L3.specular = {0.9f, 0.8f, 0.7f, 0.6f};

        // the table: entry[0] is a header; lights at indices 1..3
        const void* entries[4] = {nullptr, &L1, &L2, &L3};
        ALMaterialParam table;
        table.entriesPtr = entries;
        table.stride = (int)sizeof(entries[0]);  // host pointer width (8 on 64-bit)
        table.lightCount = 4;         // -> indices 1, 2, 3 processed
        table.specularFactor = 1.0f;  // enable the specular copy

        ApplyLight(&table);

        CHECK(g_alLightCount == 3, "ApplyLight: 3 lights processed (count 4, header at 0)");
        CHECK(v4Close(g_alLightDirArray[0], -1, 0, 0, 0), "dir0 = -normalize({1,0,0})");
        CHECK(v4Close(g_alLightDirArray[1], 0, -1, 0, 0), "dir1 = -normalize({0,2,0})");
        CHECK(v4Close(g_alLightDirArray[2], 1, 0, 0, 0), "dir2 = -normalize(rotZ90 * {0,1,0})");
        CHECK(v4Close(g_alLightColorArray[0], 1, 1, 1, 1), "col0 = White (flag 0)");
        CHECK(v4Close(g_alLightColorArray[1], 0.5f, 0.25f, 0.125f, 0.75f), "col1 = custom block (bit2)");
        CHECK(v4Close(g_alLightColorArray[2], 1, 1, 1, 1), "col2 = White (flag 0)");
        CHECK(v4Close(g_alLightSpecularArray[0], 0.1f, 0.2f, 0.3f, 0.4f), "spec0 copied (factor != 0)");
        CHECK(v4Close(g_alLightSpecularArray[1], 0.5f, 0.6f, 0.7f, 0.8f), "spec1 copied");
        CHECK(v4Close(g_alLightSpecularArray[2], 0.9f, 0.8f, 0.7f, 0.6f), "spec2 copied");

        // specular disabled -> the specular arrays stay cleared
        table.specularFactor = 0.0f;
        ApplyLight(&table);
        CHECK(v4Close(g_alLightSpecularArray[0], 0, 0, 0, 0), "spec0 stays 0 (factor == 0)");
        CHECK(v4Close(g_alLightSpecularArray[2], 0, 0, 0, 0), "spec2 stays 0 (factor == 0)");

        // partial table (count 2) -> only index 1 processed
        table.specularFactor = 1.0f;
        table.lightCount = 2;
        ApplyLight(&table);
        CHECK(g_alLightCount == 1, "ApplyLight(count 2): only index 1 processed");
        CHECK(v4Close(g_alLightDirArray[0], -1, 0, 0, 0), "partial dir0 = light1");
        CHECK(v4Close(g_alLightDirArray[1], 0, 0, 0, 0), "partial dir1 cleared (index 2 not processed)");
    }

    printf("\n%s (%d failures)\n", g_fail ? "FAILED" : "PASSED", g_fail);
    return g_fail ? 1 : 0;
}
