// gfx_shader_program_test.cpp — L2 shader-program wiring into the draw path.
//
// Proves the ported default shaders (L1 DGFDefaultShaderGLES) are wired into
// the draw path through the L2 ALShaderProgram (src/graphics/resources.h):
//
//   1. ALShaderProgram::setupShader (ALShaderImpGLES::SetupShader 0x3e) issues
//      the original's exact MakeShader GL sequence when the variant is not yet
//      compiled: glCreateProgram -> vertex(0x8B31) -> fragment(0x8B30) -> link.
//   2. The per-variant program cache: a second setupShader for the same slot
//      returns the cached program with NO GL calls (the original's fast path);
//      a different slot compiles its own program.
//   3. The draw-path wiring: a SetupShader (0x3e) draw packet dispatched
//      through the L3 Executor -> ShaderProgramBackend drives the ALShaderProgram
//      (the MakeShader GL sequence appears), exactly as the original's
//      draw-packet executor calls ALShaderImpGLES::SetupShader.
//
// No OpenGL required: the compile-pipeline GL entry points are a recording
// stub (the DGFShaderGL injection), following the gfx_shader_data_test pattern.

#include "../src/graphics/resources.h"  // ALShaderProgram, ShaderProgramBackend
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace dgf;
using namespace dgf::gfx;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("[PASS] %s\n", msg); } \
    else { printf("[FAIL] %s\n", msg); ++g_fail; } \
} while (0)

// ── Recording GL stub (the DGFShaderGL injection) ────────────────────────────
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

static DGFShaderGL makeRecordingGL() {
    DGFShaderGL gl;
    gl.glCreateProgram = recCreateProgram;
    gl.glCreateShader = recCreateShader;
    gl.glShaderSource = recShaderSource;
    gl.glCompileShader = recCompileShader;
    gl.glAttachShader = recAttachShader;
    gl.glLinkProgram = recLinkProgram;
    gl.glGetError = recGetError;
    return gl;
}

// The original's MakeShader GL order (L1, verified in gfx_shader_data_test):
// program -> vertex(0x8B31=35633) -> fragment(0x8B30=35632) -> link.
static const std::vector<std::string> kMakeShaderSeq = {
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

// Emit one SetupShader (0x3e) draw packet: [u16 op][u16 aux][u32 program@4]
// [u32 shaderIndex@8]. The original writer (ALDrawPacketGLES::SetupShader
// 0x393534) stores the shader index at record @8; the Executor reads it there
// (u32(payload, 4)). The program @4 is unused by the Executor (the program is
// derived from the index via the ALShaderProgram cache).
static void emitSetupShader(Recorder& rec, uint32_t shaderIndex) {
    uint8_t* p = rec.reserve(DrawPacketOpcode::SetupShader);
    Recorder::putU32(p + 4, shaderIndex);  // record @8
}

int main() {
    printf("=== L2 Shader-Program Wiring Test ===\n\n");

    // ── 1. ALShaderProgram::setupShader issues the exact MakeShader sequence ─
    {
        ALShaderProgram sp;
        sp.bindGL(makeRecordingGL());
        g_rec = GLRecorder{};  // reset
        const uint32_t prog = sp.setupShader(0);
        CHECK(g_rec.calls == kMakeShaderSeq,
              "setupShader(0) issues the original's exact MakeShader GL sequence");
        CHECK(prog != 0, "setupShader(0) returns a non-zero program handle");
        CHECK(sp.hasProgram(0), "the program for slot 0 is cached");
        CHECK(sp.program(0) == prog, "program(0) returns the compiled handle");
        CHECK(sp.variantSlots() == 576, "the variant cache spans the 576-domain");
    }

    // ── 2. The per-variant program cache (compile once, reuse) ───────────────
    {
        ALShaderProgram sp;
        sp.bindGL(makeRecordingGL());
        g_rec = GLRecorder{};
        const uint32_t p0 = sp.setupShader(0);   // compiles (10 GL calls)
        const size_t after0 = g_rec.calls.size();
        CHECK(after0 == kMakeShaderSeq.size(), "first setupShader compiles (one MakeShader)");

        g_rec.calls.clear();
        const uint32_t p0again = sp.setupShader(0);  // cached: NO GL calls
        CHECK(g_rec.calls.empty(),
              "second setupShader(0) is cached (no GL calls — the original fast path)");
        CHECK(p0again == p0, "the cached setupShader returns the same program handle");

        g_rec.calls.clear();
        const uint32_t p1 = sp.setupShader(1);   // a different slot compiles its own
        CHECK(g_rec.calls == kMakeShaderSeq,
              "setupShader(1) compiles a distinct program (different variant slot)");
        CHECK(p1 != p0, "distinct variant slots get distinct program handles");
        CHECK(sp.hasProgram(0) && sp.hasProgram(1), "both slots are cached");
    }

    // ── 3. The draw-path wiring: Executor -> ShaderProgramBackend -> ALShaderProgram ─
    {
        ShaderProgramBackend backend;
        backend.shaders().bindGL(makeRecordingGL());
        g_rec = GLRecorder{};  // reset

        Recorder rec;
        emitSetupShader(rec, /*shaderIndex=*/0);
        Executor exec(backend);
        const size_t n = exec.run(rec);
        CHECK(n == 1, "the Executor ran one SetupShader packet");
        CHECK(g_rec.calls == kMakeShaderSeq,
              "dispatching SetupShader through the draw path compiles the ported shader");

        // A second SetupShader for the same slot: the draw path reuses the
        // cached program (no recompile), matching the original's fast path.
        g_rec.calls.clear();
        rec.clear();
        emitSetupShader(rec, /*shaderIndex=*/0);
        exec.run(rec);
        CHECK(g_rec.calls.empty(),
              "a repeated SetupShader slot reuses the cached program (no recompile)");

        // A second slot through the draw path compiles its own program.
        g_rec.calls.clear();
        rec.clear();
        emitSetupShader(rec, /*shaderIndex=*/2);
        exec.run(rec);
        CHECK(g_rec.calls == kMakeShaderSeq,
              "a different SetupShader slot compiles its own program via the draw path");
        CHECK(backend.shaders().hasProgram(0) && backend.shaders().hasProgram(2),
              "the draw path cached both programs");
    }

    printf("\n%s (%d failure%s)\n", g_fail ? "FAILED" : "PASSED", g_fail, g_fail == 1 ? "" : "s");
    return g_fail ? 1 : 0;
}
