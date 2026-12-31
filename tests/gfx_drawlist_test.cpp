// gfx_drawlist_test.cpp — Ground-truth tests for the L3 draw-packet port
// (src/graphics/drawlist.h). These verify the pure command-recording logic:
// a known scene -> the exact retained packet sequence -> the exact GL call
// sequence replayed through a TraceBackend, in order. They also verify the
// confirmed cached-key behavior (UseProgram/SetTest/SetBlend skip on repeat)
// and the frame-boundary cache reset (0x3a).
//
// Ground truth: the confirmed DrawMain pass order + the per-opcode GL mapping
// from the ExecPacketMain 0x393c74 decompile/disassembly (see drawlist.h).
// These are exact-value structural tests; no FMA rounding is involved (the
// packet layer carries values by reference, it does not transform them).

#include "../src/graphics/drawlist.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dgf::gfx;

// ── helpers ──────────────────────────────────────────────────────────────
static void expectTrue(bool cond, const char* what) {
    if (!cond) throw std::runtime_error(what);
}
static void expectEq(const std::vector<std::string>& got, const std::vector<std::string>& want,
                     const char* what) {
    if (got != want) {
        char buf[64]; std::snprintf(buf, sizeof(buf), "size mismatch: got %zu want %zu", got.size(), want.size());
        throw std::runtime_error(std::string(what) + ": " + buf);
    }
    for (size_t i = 0; i < got.size(); ++i) {
        if (got[i] != want[i]) {
            char b[96]; std::snprintf(b, sizeof(b), "%s: step %zu got '%s' want '%s'",
                                      what, i, got[i].c_str(), want[i].c_str());
            throw std::runtime_error(b);
        }
    }
}
static bool argEq(const TraceBackend::Call& c, size_t idx, uint64_t want) {
    return idx < c.args.size() && c.args[idx] == want;
}
static void expectEqVec(const std::vector<uint16_t>& got, const std::vector<uint16_t>& want,
                        const char* what) {
    if (got != want) {
        throw std::runtime_error(std::string(what) + ": opcode sequence mismatch");
    }
}
static uint32_t fbits(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

// ── Test 1: known scene -> exact retained packet sequence (opcode order) ──
// A scene of three draw objects with distinct sort positions; each emits a
// small packet batch. DrawMain must order them by ascending sort position and
// accumulate the packets in that order (command order == execution order).
static void test_scene_order() {
    // Object that emits a batch tagged by its id.
    struct TaggedDraw : DrawObject {
        uint32_t id;
        float CalcSortPos() const override { return (float)id; }  // id == sort pos
        void Draw(Recorder& r) const override {
            r.addUseProgram(id);
            r.addEnable(0x0be2u);  // GL_BLEND
            r.addDrawArrays(0x0004u, 0, 6);
        }
        TaggedDraw(uint32_t id_, float z) : id(id_) { sortPos = z; }
    };
    TaggedDraw far_(3, 3.0f);
    TaggedDraw mid_(2, 2.0f);
    TaggedDraw near_(1, 1.0f);

    ScreenImp screen;
    // Register out of sort order; DrawMain must reorder by sort pos.
    screen.addDraw(&far_);
    screen.addDraw(&near_);
    screen.addDraw(&mid_);

    Recorder rec;
    screen.DrawMain(rec);

    // Expected retained opcode sequence (ascending sort pos: 1, 2, 3).
    const std::vector<uint16_t> want = {
        0x18, 0x00, 0x36,  // object id=1: UseProgram, Enable, DrawArrays
        0x18, 0x00, 0x36,  // object id=2
        0x18, 0x00, 0x36,  // object id=3
    };
    std::vector<uint16_t> got;
    const std::vector<uint8_t>& d = rec.data();
    size_t off = 0;
    while (off + 4 <= d.size()) {
        got.push_back((uint16_t)(d[off] | (d[off + 1] << 8)));
        off += PacketSize::record((dgf::DrawPacketOpcode)got.back());
    }
    expectEqVec(got, want, "scene order");
    printf("[PASS] scene order: 3 objects reordered by sort pos, packet order == exec order\n");
}


// ── Test 2: executor dispatches each opcode to the exact GL call (Trace) ──
// Build a packet stream by hand (the faithful original wire format) and assert
// the recorded GL calls match the confirmed per-opcode mapping, in order.
static void test_dispatch_mapping() {
    TraceBackend trace;
    Executor exec(trace);
    Recorder rec;

    // Frame setup: viewport + clear color + clear.
    rec.addViewport(0, 0, 1280, 720);      // 0x25
    rec.addClearColor(0.5f, 0.5f, 0.5f, 1.0f); // 0x26
    rec.addClear(0x4000u | 0x0400u);       // GL_DEPTH_BUFFER_BIT | COLOR (0x4400)
    // Program + texture + draw.
    rec.addUseProgram(7);                   // 0x18
    rec.addBindTexture(0x0de1u, 42);        // GL_TEXTURE_2D, tex 42 (0x04)
    rec.addDrawArrays(0x0004u, 0, 3);       // GL_TRIANGLES (0x36)
    // Frame boundary: swap resets caches.
    rec.addSwapBuffers();                   // 0x3a

    exec.run(rec);

    const auto names = trace.names();
    const std::vector<std::string> want = {
        "Viewport", "ClearColor", "Clear", "UseProgram", "BindTexture", "DrawArrays", "SwapBuffers"
    };
    expectEq(names, want, "dispatch mapping");

    const auto& c = trace.calls();
    // Viewport args (x, y, w, h).
    expectTrue(argEq(c[0], 0, 0) && argEq(c[0], 1, 0) && argEq(c[0], 2, 1280) && argEq(c[0], 3, 720),
               "viewport args");
    // ClearColor bits for (0.5,0.5,0.5,1.0).
    expectTrue(argEq(c[1], 0, fbits(0.5f)) && argEq(c[1], 3, fbits(1.0f)), "clearcolor args");
    // Clear mask.
    expectTrue(argEq(c[2], 0, 0x4400u), "clear mask");
    // UseProgram(7).
    expectTrue(argEq(c[3], 0, 7), "useprogram arg");
    // BindTexture(GL_TEXTURE_2D, 42).
    expectTrue(argEq(c[4], 0, 0x0de1u) && argEq(c[4], 1, 42), "bindtexture args");
    // DrawArrays(GL_TRIANGLES, 0, 3).
    expectTrue(argEq(c[5], 0, 0x0004u) && argEq(c[5], 1, 0) && argEq(c[5], 2, 3), "drawarrays args");
    printf("[PASS] dispatch mapping: 7 opcodes -> exact GL calls + args, in order\n");
}

// ── Test 3: cached-key behavior + frame-boundary reset ──
// Repeated UseProgram/SetTest/SetBlend with the SAME key must NOT re-issue the
// GL call (the cached-key check); a different key must. SwapBuffers resets the
// caches so the next UseProgram(7) issues again.
static void test_cached_keys_and_reset() {
    TraceBackend trace;
    Executor exec(trace);
    Recorder rec;

    rec.addUseProgram(7);      // issues (program cache was -1)
    rec.addUseProgram(7);      // skipped (cached)
    rec.addSetTest(0x5);       // issues (test cache was sentinel)
    rec.addSetTest(0x5);       // skipped (cached)
    rec.addSetBlend(2);        // issues (blend cache was sentinel)
    rec.addSetBlend(2);        // skipped (cached)
    rec.addSwapBuffers();      // resets all three caches
    rec.addUseProgram(7);      // issues again (program cache reset to -1)
    rec.addEndOfFrame();

    exec.run(rec);

    const auto names = trace.names();
    const std::vector<std::string> want = {
        "UseProgram",   // 7 (was -1)
        // 7 (cached) -> none
        "SetTest",      // 5 (was sentinel)
        // 5 (cached) -> none
        "SetBlend",     // 2 (was sentinel)
        // 2 (cached) -> none
        "SwapBuffers",
        "UseProgram",   // 7 again (cache reset by swap)
    };
    expectEq(names, want, "cached keys + reset");
    // Verify the SetBlend arg is the mode 2 (call index 2: 0=UseProgram 1=SetTest 2=SetBlend).
    expectTrue(argEq(trace.calls()[2], 0, 2), "setblend arg");
    printf("[PASS] cached keys + frame-boundary reset: repeats skipped, swap re-issues\n");
}

// ── Test 4: unknown opcode returns size 0 (dispatcher stops) ──
// The original returns 0 for any opcode outside 0x00..0x41 (decompile default).
static void test_unknown_opcode() {
    TraceBackend trace;
    Executor exec(trace);
    // Hand-craft a record with opcode 0x7f (unknown).
    std::vector<uint8_t> raw = {0x7f, 0x00, 0x00, 0x00, 0, 0, 0, 0};
    expectTrue(exec.Dispatch(raw.data()) == 0, "unknown opcode must return 0");
    expectTrue(trace.calls().empty(), "unknown opcode must not call GL");
    printf("[PASS] unknown opcode returns size 0 and issues no GL call\n");
}

// ── Test 5: L2 emission layouts round-trip through the Executor ──
// The array-uniform (0x19-0x1c), matrix-pointer (0x2e-0x30), and
// VertexAttribPointer (0x31) records: Recorder typed helpers -> retained
// queue -> Executor dispatch -> TraceBackend, asserting the exact GL call +
// argument values (locations, counts, component data) survive the round trip.
static void test_array_matrix_attrib_roundtrip() {
    TraceBackend trace;
    Executor exec(trace);
    Recorder rec;

    // Pinned source values (helpers copy them via pinData; locals are fine).
    const int32_t ivec[2] = {10, 20};
    const float v2[2] = {1.5f, -2.5f};
    const float v3[6] = {3.5f, -4.5f, 5.5f, 6.5f, 7.5f, 8.5f};
    const float v4[4] = {0.25f, 0.5f, 0.75f, -1.0f};
    float m44[16];
    for (int i = 0; i < 16; ++i) m44[i] = (float)i;
    const float m33[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const float verts[6] = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f};

    rec.addUniform1iv(11, ivec, 2);    // 0x19: loc 11, count 2
    rec.addUniform2fv(12, v2, 1);      // 0x1a: loc 12, count 1 (one vec2)
    rec.addUniform3fv(13, v3, 2);      // 0x1b: loc 13, count 2 (6 floats)
    rec.addUniform4fv(14, v4, 1);      // 0x1c: loc 14, count 1
    rec.addUniformMatrix4fv(15, m44, 1, false); // 0x30
    rec.addUniformMatrix3fv(16, m33, 1, false); // 0x2f
    rec.addUniformMatrix2fv(17, m33, 1, false); // 0x2e (2x2 = first 4 floats)
    rec.addVertexAttribPointer(3, 3, 0x001au, false, 12, verts, sizeof(verts)); // 0x31

    exec.run(rec);

    const auto names = trace.names();
    const std::vector<std::string> want = {
        "Uniform1iv", "Uniform2fv", "Uniform3fv", "Uniform4fv",
        "UniformMatrix4fv", "UniformMatrix3fv", "UniformMatrix2fv",
        "VertexAttribPointer",
    };
    expectEq(names, want, "array/matrix/attrib round-trip names");

    const auto& c = trace.calls();
    // Uniform1iv: (loc, count, data...) -> 11, 2, 10, 20.
    expectTrue(argEq(c[0], 0, 11) && argEq(c[0], 1, 2)
               && argEq(c[0], 2, 10) && argEq(c[0], 3, 20), "uniform1iv");
    // Uniform2fv: (loc, count, x, y) -> 12, 2, 1.5, -2.5.
    expectTrue(argEq(c[1], 0, 12) && argEq(c[1], 1, 1)
               && argEq(c[1], 2, fbits(1.5f)) && argEq(c[1], 3, fbits(-2.5f)), "uniform2fv");
    // Uniform3fv: (loc, count, data[6]) -> z of first vec (5.5) at arg 4.
    expectTrue(argEq(c[2], 0, 13) && argEq(c[2], 1, 2) && argEq(c[2], 4, fbits(5.5f)), "uniform3fv");
    // Uniform4fv: (loc, count, data[4]) -> w (-1.0) at arg 5.
    expectTrue(argEq(c[3], 0, 14) && argEq(c[3], 1, 1) && argEq(c[3], 5, fbits(-1.0f)), "uniform4fv");
    // Matrix4fv: (loc, count, transpose, m4[0], m4[3], m4[12], m4[15]).
    expectTrue(argEq(c[4], 0, 15) && argEq(c[4], 1, 1) && argEq(c[4], 2, 0)
               && argEq(c[4], 3, fbits(0.0f)) && argEq(c[4], 4, fbits(3.0f))
               && argEq(c[4], 5, fbits(12.0f)) && argEq(c[4], 6, fbits(15.0f)), "uniformmatrix4fv");
    // Matrix3fv: (loc, count, transpose, m3[0], m3[4], m3[8]) -> m3[8]=1.
    expectTrue(argEq(c[5], 0, 16) && argEq(c[5], 1, 1) && argEq(c[5], 2, 0)
               && argEq(c[5], 5, fbits(1.0f)), "uniformmatrix3fv");
    // Matrix2fv: (loc, count, transpose, m2[0], m2[2]) -> m2[2]=0.
    expectTrue(argEq(c[6], 0, 17) && argEq(c[6], 1, 1) && argEq(c[6], 4, fbits(0.0f)), "uniformmatrix2fv");
    // VertexAttribPointer: (index, size, type, normalized, stride, v0, v1, v2).
    expectTrue(argEq(c[7], 0, 3) && argEq(c[7], 1, 3) && argEq(c[7], 2, 0x001au)
               && argEq(c[7], 3, 0) && argEq(c[7], 4, 12)
               && argEq(c[7], 5, fbits(0.0f)) && argEq(c[7], 6, fbits(1.0f))
               && argEq(c[7], 7, fbits(2.0f)), "vertexattribpointer");
    printf("[PASS] L2 emission layouts (0x19-0x1c, 0x2e-0x30, 0x31) round-trip through executor\n");
}

int main() {
    test_scene_order();
    test_dispatch_mapping();
    test_cached_keys_and_reset();
    test_array_matrix_attrib_roundtrip();
    test_unknown_opcode();
    printf("[PASS] all gfx_drawlist tests passed\n");
    return 0;
}
