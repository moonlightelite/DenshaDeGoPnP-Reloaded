// gfx_gltrace_test.cpp — the verification-harness gate
// (docs/GFX_EXECUTION_PLAN.md §1A, "GL call-trace equality").
//
// What this proves (all on this machine, no GPU / no QEMU):
//   (a) gfx_sha256.h matches the FIPS-180 vector ("abc").
//   (b) GLTraceFormat emits the canonical dgf-gltrace v1 format: the header
//       line + "<seq> <fn> <args>" with ints 0x%08x, floats as IEEE bits,
//       data payloads 0x<size>@<sha256> — the exact rules tools/glxtrace.c
//       applies (the two captures are therefore line-comparable).
//   (c) The ported pipeline (DrawMain -> Recorder -> Executor) is DETERMINISTIC:
//       two runs on the same fixed scene produce byte-identical traces, and
//       trace_diff.py classifies the pair as IDENTICAL (exit 0).
//   (d) A single planted perturbation (one object's uniform) changes EXACTLY
//       the expected line; the C++ firstDivergence and trace_diff.py both
//       report the divergence at that line (exit 1).
//
// (c)+(d) are the mechanism the final byte-exactness proof rides on: on the
// render target, the same canonical format is captured from the original and
// the integrated implementation via the LD_PRELOAD shim, and trace_diff.py
// reports the first divergent GL call.

#include "../src/graphics/scene.h"
#include "../src/graphics/drawlist.h"
#include "../src/graphics/trace_format.h"
#include "../src/graphics/gfx_sha256.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace scene = dgf::gfx::scene;
using namespace dgf::gfx;  // Recorder, Executor, GLTraceFormat, DrawPacketOpcode

static scene::ALScreenImp g_screen;  // the fixed scene (built once in main)

static void expectTrue(bool cond, const char* what) {
    if (!cond) throw std::runtime_error(what);
}
static void expectEq(const std::string& a, const std::string& b, const char* what) {
    if (a != b) {
        std::fprintf(stderr, "MISMATCH (%s):\n  A: %s\n  B: %s\n", what, a.c_str(), b.c_str());
        throw std::runtime_error(what);
    }
}

// The perturbation knob: only object o2 (pos16==1) reads it.
static float gUniformValue = 1.5f;

// The L1 object's Draw (vtable+0x70): the packet producer. Emits, per object,
// SetTest + UseProgram + Uniform1f + DrawArrays (a distinct DrawArrays count
// per object, and o2's uniform driven by gUniformValue for the perturbation).
static int32_t ObjectDraw(scene::ALDraw* self) {
    auto* rec = static_cast<Recorder*>(scene::CurrentPacketSink());
    expectTrue(rec != nullptr, "CurrentPacketSink bound to a Recorder");
    const uint32_t count = 10u + self->pos16 * 7u;   // o1=10, o2=17, o3=24
    const float uni = (self->pos16 == 1) ? gUniformValue : 1.0f;
    rec->addSetTest(0x05);
    rec->addUseProgram(1);
    rec->addUniform1f(0, uni);
    rec->addDrawArrays(/*mode=*/0x0004, /*first=*/0, count);
    return 0;
}
static float GetDrawSortPos(scene::ALDraw* self) { (void)self; return 1.0f; }
static void ScreenOnDrawStart(scene::ALScreenImp* self) { (void)self; }
static void OnEnd1(void* self) { (void)self; }
static void OnEnd2(void* self) { (void)self; }

// Drive the full L1->L3 pipeline once and return the canonical trace text.
static std::string runScene() {
    Recorder rec;
    scene::CurrentPacketSink() = &rec;
    GLTraceFormat backend;
    Executor exec(backend);
    scene::DrawMain(&g_screen);
    exec.run(rec);
    return backend.toText();
}

// Run a shell command, return its exit code (-1 if it could not run).
static int runCmd(const std::string& cmd) {
    const int st = std::system(cmd.c_str());
    if (st == -1) return -1;
    return (st >> 8) & 0xff;
}

// Split a trace into lines (no trailing empty piece).
static std::vector<std::string> splitLines(const std::string& t) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < t.size()) {
        size_t j = t.find('\n', i);
        if (j == std::string::npos) break;
        out.push_back(t.substr(i, j - i));
        i = j + 1;
    }
    return out;
}

int main() {
    // ── (a) SHA-256 FIPS-180 vector ─────────────────────────────────────────
    {
        const uint8_t in[3] = {'a', 'b', 'c'};
        const char* want = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        char got[65];
        gfx_sha256_hex(in, 3, got);
        expectEq(got, want, "SHA-256(\"abc\") matches the FIPS-180 vector");
    }

    // ── Build the fixed scene (same scaffolding as gfx_scene_integration) ──
    {
        const void* objVtbl[0x100 / sizeof(void*)];
        std::memset(objVtbl, 0, sizeof(objVtbl));
        objVtbl[0x34 / 4] = reinterpret_cast<void*>(&GetDrawSortPos);
        objVtbl[0x70 / 4] = reinterpret_cast<void*>(&ObjectDraw);
        const void* screenVtbl[0x100 / sizeof(void*)];
        std::memset(screenVtbl, 0, sizeof(screenVtbl));
        screenVtbl[0x78 / 4] = reinterpret_cast<void*>(&ScreenOnDrawStart);
        const void* endVtbl[0x100 / sizeof(void*)];
        std::memset(endVtbl, 0, sizeof(endVtbl));
        endVtbl[0x74 / 4] = reinterpret_cast<void*>(&OnEnd1);
        endVtbl[0x78 / 4] = reinterpret_cast<void*>(&OnEnd2);

        static std::vector<uint8_t> mem(4096, 0);
        scene::ALDraw* o0 = reinterpret_cast<scene::ALDraw*>(mem.data() + 0);    // sentinel
        scene::ALDraw* o1 = reinterpret_cast<scene::ALDraw*>(mem.data() + 64);
        scene::ALDraw* o2 = reinterpret_cast<scene::ALDraw*>(mem.data() + 128);
        scene::ALDraw* o3 = reinterpret_cast<scene::ALDraw*>(mem.data() + 192);
        scene::ALNode* n1 = reinterpret_cast<scene::ALNode*>(mem.data() + 256);
        scene::ALNode* n2 = reinterpret_cast<scene::ALNode*>(mem.data() + 384);
        scene::ALNode* n3 = reinterpret_cast<scene::ALNode*>(mem.data() + 512);
        for (int i = 0; i < 3; ++i) {
            scene::ALDraw* o = (i == 0) ? o1 : (i == 1) ? o2 : o3;
            o->vtable = objVtbl;
            o->calcFunc = nullptr;
            o->pos16 = static_cast<uint16_t>(i);
        }
        o1->node = n1; o2->node = n2; o3->node = n3;
        for (scene::ALNode* n : {n1, n2, n3}) { n->vtable = nullptr; n->calcArg = nullptr; n->drawMask = 0x1; }
        o0->nextPrio = o1; o1->nextPrio = o2; o2->nextPrio = o3; o3->nextPrio = nullptr;

        std::memset(&g_screen, 0, sizeof(g_screen));
        g_screen.vtable = screenVtbl;
        g_screen.visibilityMask = 0x1;
        g_screen.sortCounter1 = 0; g_screen.sortCounter2 = 0;
        g_screen.rangeStart = 0; g_screen.rangeEnd = 0;
        static uint8_t mgrMem[0x134 + sizeof(scene::ALPrioList)];
        scene::ALPrioManager* mgr = reinterpret_cast<scene::ALPrioManager*>(mgrMem);
        mgr->prioList.bottom = o0;
        g_screen.prioManager = mgr;
        static uint8_t endObj[16];
        *reinterpret_cast<void**>(endObj) = endVtbl;
        g_screen.onDrawEnd = endObj;

        scene::CurrentDrawScreen() = &g_screen;
        static uint32_t gOrder = 0; scene::CurrentDrawOrder() = &gOrder;
        static scene::MaterialState gMat{0, 0}; scene::CurrentMaterialState() = &gMat;
    }

    // ── (b) canonical format: a known hand-built backend ───────────────────
    {
        GLTraceFormat b;
        b.Viewport(0, 0, 640, 480);
        b.Clear(0x4000);
        b.Uniform1f(3, 1.5f);
        const float data[2] = {1.0f, 2.0f};
        b.BufferData(0x8892, 8, data, 0x88e0);
        b.DrawArrays(0x4, 0, 10);
        std::string t = b.toText();
        const std::vector<std::string> L = b.lines();
        expectTrue(t.rfind("# dgf-gltrace v1\n", 0) == 0, "header line present");
        expectEq(L[0], "glViewport 0x00000000 0x00000000 0x00000280 0x000001e0", "glViewport canonical");
        expectEq(L[1], "glClear 0x00004000", "glClear canonical");
        expectEq(L[2], "glUniform1f 0x00000003 0x3fc00000", "glUniform1f float bits");
        // glBufferData: "glBufferData 0x<target> 0x<size>@<64-hex sha> 0x<usage>"
        expectTrue(L[3].rfind("glBufferData 0x00008892 0x8@", 0) == 0, "glBufferData data token 0x8@<sha>");
        expectTrue(L[3].size() == 28 + 64 + 1 + 10, "glBufferData line length (103)");
        expectTrue(L[3].compare(28 + 64 + 1, 10, "0x000088e0") == 0, "glBufferData usage suffix");
        expectEq(L[4], "glDrawArrays 0x00000004 0x00000000 0x0000000a", "glDrawArrays canonical");
        expectTrue(t.find("1 glViewport ") != std::string::npos, "seq 1 on first line");
        expectTrue(t.find("5 glDrawArrays ") != std::string::npos, "seq 5 on fifth line");
    }

    // ── (c) determinism of the ported pipeline ─────────────────────────────
    gUniformValue = 1.5f;
    const std::string A = runScene();
    const std::string B = runScene();
    expectTrue(!A.empty() && A.size() > 20, "scene produced a trace");
    expectEq(A, B, "two identical runs -> byte-identical trace");
    const std::vector<std::string> la = splitLines(A);
    // The Executor caches program/test state (spec 0x18/0x3f): o1's SetTest and
    // UseProgram dispatch (cache miss); o2/o3's repeat keys are skipped. So 8 ops:
    // o1(SetTest,Use,Uni,Draw) + o2(Uni,Draw) + o3(Uni,Draw); +header = 9 lines.
    expectTrue(la.size() == 9, "9 lines (header + 8 ops)");

    // ── (d) planted perturbation -> divergence at the expected line ─────────
    gUniformValue = 2.5f;  // only o2 (pos16==1) reads this
    const std::string C = runScene();
    const std::vector<std::string> lc = splitLines(C);
    expectTrue(la.size() == lc.size(), "same line count after perturbation");
    const int first = GLTraceFormat::firstDivergence(la, lc);
    // la[0]=header; seq k is la[k]. o2's Uniform1f is seq 5 (o1/o2/o3 SetTest and
    // UseProgram are cached after o1, so per-object it's Uni,Draw except o1's 4):
    expectTrue(first == 5, "divergence at the o2 Uniform1f line (seq 5)");
    expectTrue(la[first].find("0x3fc00000") != std::string::npos, "A has 1.5f bits at the divergence");
    expectTrue(lc[first].find("0x40200000") != std::string::npos, "C has 2.5f bits at the divergence");
    for (size_t i = static_cast<size_t>(first) + 1; i < la.size(); ++i)
        expectTrue(la[i] == lc[i], "lines after the perturbation are unchanged");

    // ── trace_diff.py cross-check (best-effort; skipped if no python3) ──────
    {
        const char* script =
#if defined(GFX_TRACE_DIFF_PY)
            GFX_TRACE_DIFF_PY
#else
            ""
#endif
            ;
        bool havePy = (std::string(script) != "") && (runCmd("python3 --version >/dev/null 2>&1") == 0);
        if (!havePy) {
            std::printf("[note] python3/trace_diff.py not available; skipping CLI cross-check\n");
        } else {
            std::string base = "/tmp/gfx_gltrace_test_";
#if defined(__unix__) || defined(__APPLE__)
            base += std::to_string(static_cast<long>(::getpid()));
#else
            base += "x";
#endif
            const std::string fa = base + ".a", fb = base + ".b", fc = base + ".c";
            auto wfile = [](const std::string& p, const std::string& s) {
                std::FILE* f = std::fopen(p.c_str(), "wb");
                if (!f) return false;
                std::fwrite(s.data(), 1, s.size(), f);
                std::fclose(f);
                return true;
            };
            if (wfile(fa, A) && wfile(fb, B) && wfile(fc, C)) {
                const int same = runCmd(std::string("python3 ") + script + " " + fa + " " + fb);
                expectTrue(same == 0, "trace_diff.py: identical pair -> exit 0");
                const int diff = runCmd(std::string("python3 ") + script + " " + fa + " " + fc);
                expectTrue(diff == 1, "trace_diff.py: perturbed pair -> exit 1");
            }
            std::remove(fa.c_str()); std::remove(fb.c_str()); std::remove(fc.c_str());
        }
    }

    std::printf("[PASS] gfx_gltrace: sha256 + canonical format + determinism + planted-divergence (seq 5)\n");
    return 0;
}
