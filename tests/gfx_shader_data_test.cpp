// gfx_shader_data_test.cpp — L1 shader-subsystem byte-exactness.
//
// Proves the ported ALDefaultShaderImpGLES (src/render/dgf_default_shader.h)
// reproduces the original's shader data and logic byte-exact:
//   1. The three embedded ALLZ streams decode to the exact expected sizes and
//      SHA-256 (the reference is the original binary decoded by the verified
//      reference decoder).
//   2. The offset-table structure: 576 variant slots each; 72 unique vertex and
//      48 unique fragment GLSL bodies; the first bodies are the expected GLSL.
//   3. The variant-selection formulas (GetShaderIndexInternal, the 7-axis
//      GetShaderIndex) match the decompiled arithmetic exactly.
//   4. The MakeShader GL sequence (recording stub) is the original's exact
//      order: program -> vertex(0x8B31) -> fragment(0x8B30) -> link.
//
// No OpenGL required: the GL entry points are a recording stub.

#include "../src/render/dgf_default_shader.h"
#include "../src/graphics/gfx_sha256.h"
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <set>

using namespace dgf;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("[PASS] %s\n", msg); } \
    else { printf("[FAIL] %s\n", msg); ++g_fail; } \
} while (0)

static void sha256(const uint8_t* d, size_t n, std::string& out) {
    char hex[65];
    gfx_sha256_hex(d, n, hex);
    out = hex;
}

// ── Recording GL stub ─────────────────────────────────────────────────────
// Records the GL entry-point calls MakeShader issues, so the test can assert
// the exact sequence without a live context. Named statics (not lambdas) so the
// recorder is unambiguously "used" (avoids a -Wunused-variable false positive).
struct GLRecorder {
    std::vector<std::string> calls;
    uint32_t next = 0;
};
static GLRecorder g_rec;
static uint32_t recCreateProgram() { g_rec.calls.push_back("glCreateProgram"); return ++g_rec.next; }
static uint32_t recCreateShader(uint32_t t) { g_rec.calls.push_back("glCreateShader(" + std::to_string(t) + ")"); return ++g_rec.next; }
static void recShaderSource(uint32_t, int, const char* const*, const int*) { g_rec.calls.push_back("glShaderSource"); }
static void recCompileShader(uint32_t) { g_rec.calls.push_back("glCompileShader"); }
static void recAttachShader(uint32_t, uint32_t) { g_rec.calls.push_back("glAttachShader"); }
static void recLinkProgram(uint32_t) { g_rec.calls.push_back("glLinkProgram"); }
static uint32_t recGetError() { return 0; }

int main() {
    printf("=== L1 Shader-Subsystem Byte-Exactness Test ===\n\n");
    DGFDefaultShaderGLES sh;

    // ── 1. Decoded stream sizes + SHA-256 (byte-exact) ────────────────────
    const uint8_t* fv = sh.vertStream().base();
    const uint8_t* ff = sh.fragStream().base();
    const uint8_t* fu = sh.useStream().base();
    size_t vsz = sh.vertStream().size(), fsz = sh.fragStream().size(), usz = sh.useStream().size();

    CHECK(vsz == 101188, "VertShaderData decodes to 101188 bytes");
    CHECK(fsz == 25788,  "FragShaderData decodes to 25788 bytes");
    CHECK(usz == 4608,   "UseShaderData decodes to 4608 bytes");

    std::string hv, hf, hu;
    sha256(fv, vsz, hv); sha256(ff, fsz, hf); sha256(fu, usz, hu);
    printf("[INFO] vert sha256=%s\n", hv.c_str());
    printf("[INFO] frag sha256=%s\n", hf.c_str());
    printf("[INFO] use  sha256=%s\n", hu.c_str());
    CHECK(hv == "91b768cd5ec3a8ee82a117529778a6e4b3d175fbb502b120816bf49ae9fa33e8",
          "vert decoded SHA-256 matches the original reference");
    CHECK(hf == "96035224ec1b9623cfa8acd61b754b1a38d0464212afeb13fed754ac4bee4603",
          "frag decoded SHA-256 matches the original reference");
    CHECK(hu == "9d7a1280ca5575009b9477481b2ff2d07939af8aa0e61df94be714678ab8bf29",
          "use decoded SHA-256 matches the original reference");

    // ── 2. Offset-table structure ─────────────────────────────────────────
    CHECK(sh.vertCount() == 576, "vert stream variant-slot count == 576");
    CHECK(sh.fragCount() == 576, "frag stream variant-slot count == 576");

    auto countUnique = [](const DGFDefaultShaderGLES& s, const DGFDefaultShaderGLES::Stream& st) {
        (void)s;
        std::set<uint32_t> offs;
        for (uint32_t i = 0; i < st.count(); ++i) {
            const char* src = st.source(i);
            if (!src) continue;
            const uint8_t* p = reinterpret_cast<const uint8_t*>(src);
            uint32_t off = (uint32_t)(p - st.base());
            offs.insert(off);
        }
        return (int)offs.size();
    };
    int uvert = countUnique(sh, sh.vertStream());
    int ufrag = countUnique(sh, sh.fragStream());
    printf("[INFO] unique vert bodies=%d  unique frag bodies=%d\n", uvert, ufrag);
    CHECK(uvert == 72, "72 unique vertex GLSL bodies");
    CHECK(ufrag == 48, "48 unique fragment GLSL bodies");

    // The first slot's source for each stream (slot 0 -> table[1]).
    const char* v0 = sh.GetVertShaderSource(0);
    const char* f0 = sh.GetFragShaderSource(0);
    CHECK(v0 && std::string(v0).rfind("uniform mat4 uMVPMatrix", 0) == 0,
          "vert slot 0 source begins with 'uniform mat4 uMVPMatrix'");
    CHECK(f0 && std::string(f0).rfind("precision lowp float", 0) == 0,
          "frag slot 0 source begins with 'precision lowp float'");
    // A textured body uses the GLES2 texture2D + sampler-array form.
    bool haveTexFrag = false;
    for (uint32_t i = 0; i < sh.fragCount(); ++i) {
        const char* s = sh.GetFragShaderSource(i);
        if (s && std::string(s).find("texture2D( s_texture[0], uv )") != std::string::npos)
            haveTexFrag = true;
    }
    CHECK(haveTexFrag, "a fragment body uses the GLES2 'texture2D( s_texture[0], uv )' form");

    // ── 3. Variant-selection formulas ─────────────────────────────────────
    // GetShaderIndexInternal(vert, frag) = 576*vert + frag.
    CHECK(sh.GetShaderIndexInternal(0, 0) == 0, "GetShaderIndexInternal(0,0)==0");
    CHECK(sh.GetShaderIndexInternal(1, 0) == 576, "GetShaderIndexInternal(1,0)==576");
    CHECK(sh.GetShaderIndexInternal(3, 5) == 576 * 3 + 5, "GetShaderIndexInternal(3,5)==576*3+5");

    // The 7-axis product formula (decompiled 0x391c18), checked by hand-evaluating
    // the nested expression for a few inputs.
    auto formula = [](uint32_t a1, uint32_t a2, bool a3, bool a4, uint32_t a5, bool a6, uint32_t a7) {
        return (uint32_t)a6 + (((uint32_t)a4 + ((uint32_t)a3 + (a2 + (a1 + a7) * 3) * 2) * 2) * 3 + a5) * 2;
    };
    CHECK(DGFDefaultShaderGLES::GetShaderIndex(0, 0, false, false, 0, false, 0) == 0,
          "GetShaderIndex(all-zero)==0");
    CHECK(DGFDefaultShaderGLES::GetShaderIndex(1, 0, false, false, 0, false, 0) == formula(1, 0, false, false, 0, false, 0),
          "GetShaderIndex axis-1 matches the decompiled formula");
    CHECK(DGFDefaultShaderGLES::GetShaderIndex(2, 1, true, 2, 3, true, 1) == formula(2, 1, true, 2, 3, true, 1),
          "GetShaderIndex(mixed) matches the decompiled formula");
    // The 7-axis index stays within the 576-slot domain for in-range axes.
    bool inDomain = true;
    for (uint32_t a1 = 0; a1 < 3; ++a1)
    for (uint32_t a7 = 0; a7 < 3; ++a7)
    for (uint32_t a2 = 0; a2 < 2; ++a2)
    for (bool a3 : {false, true})
    for (uint32_t a4 = 0; a4 < 3; ++a4)
    for (uint32_t a5 = 0; a5 < 8; ++a5)
    for (bool a6 : {false, true}) {
        uint32_t idx = DGFDefaultShaderGLES::GetShaderIndex(a1, a2, a3, a4, a5, a6, a7);
        if (idx >= 576) inDomain = false;
    }
    CHECK(inDomain, "7-axis GetShaderIndex stays within the 576-slot domain");

    // ── 4. MakeShader GL sequence (recording stub) ────────────────────────
    // Build a DGFShaderGL backed by a recorder using a file-scope adapter.
    DGFShaderGL gl;
    gl.glCreateProgram = recCreateProgram;
    gl.glCreateShader = recCreateShader;
    gl.glShaderSource = recShaderSource;
    gl.glCompileShader = recCompileShader;
    gl.glAttachShader = recAttachShader;
    gl.glLinkProgram = recLinkProgram;
    gl.glGetError = recGetError;
    g_rec = GLRecorder{};  // reset
    sh.DoSetupShader(0, gl);
    std::vector<std::string> expected = {
        "glCreateProgram",
        "glCreateShader(35633)",  // 0x8B31 GL_VERTEX_SHADER
        "glShaderSource",
        "glCompileShader",
        "glAttachShader",
        "glCreateShader(35632)",  // 0x8B30 GL_FRAGMENT_SHADER
        "glShaderSource",
        "glCompileShader",
        "glAttachShader",
        "glLinkProgram",
    };
    printf("[INFO] recorded %zu GL calls\n", g_rec.calls.size());
    for (size_t i = 0; i < g_rec.calls.size() && i < expected.size(); ++i)
        printf("       %zu: %s\n", i, g_rec.calls[i].c_str());
    CHECK(g_rec.calls == expected, "MakeShader GL sequence matches the original order");

    printf("\n%s (%d failure%s)\n", g_fail ? "FAILED" : "PASSED", g_fail, g_fail == 1 ? "" : "s");
    return g_fail ? 1 : 0;
}
