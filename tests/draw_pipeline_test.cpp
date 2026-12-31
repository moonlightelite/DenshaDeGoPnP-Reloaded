// draw_pipeline_test.cpp — Tests for the deferred draw-packet system
// (BLOCK_J_RENDERING.md J17/J18): opcode table, writer→executor round-trip,
// order tags, single render-thread consumption, job-pool parallel production.
// These tests are headless — the sink is a recorder, no GL involved.
//
// Spec: BLOCK_J_RENDERING.md J17 (executed opcode table 0x00-0x41, DrawThreadFunc
//       loop), J18 (job-pool producers stamping 0x3D order tags, single consumer).

#include "../src/render/draw_packet.h"
#include "../src/render/job_pool.h"
#include "../src/render/render_thread.h"
#include "../src/graphics/draw_tail.h"
#include "../src/graphics/draw_vertex_list.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <cstring>

using namespace dgf;

// ── Recording sink: counts dispatches, captures arg spot-checks ──
struct RecordingSink : public DrawCommandSink {
    int clearColorN = 0, clearN = 0, viewportN = 0, useProgramN = 0;
    int uniform4fN = 0, uniform2fN = 0, uniformMat4N = 0, drawArraysN = 0;
    int drawElementsN = 0, bindBufferN = 0, bufferDataN = 0, bindTextureN = 0;
    int swapN = 0, endOfFrameN = 0, orderTagN = 0, currentOrderN = 0;
    int enableN = 0, disableN = 0, bindFramebufferN = 0;
    int bindRenderbufferN = 0, renderbufferStorageN = 0, texImageN = 0;
    int vertexAttribPointerN = 0, vertexAttrib4fN = 0, vertexAttrib3fN = 0, vertexAttrib2fN = 0;
    float lastClearR = 0, lastClearG = 0, lastClearB = 0, lastClearA = 0;
    uint32_t lastOrder = 0;
    int lastVAPtrIndex = -1, lastVAPtrSize = 0, lastVAPtrStride = 0, lastVAPtrOffset = 0, lastVA4fLoc = -1;
    float lastVA4fX = 0, lastVA4fY = 0, lastVA4fZ = 0, lastVA4fW = 0, lastVA3fX = 0, lastVA2fX = 0, lastVA2fY = 0;
    std::vector<uint32_t> orderTags;
    std::vector<uint32_t> drawModes;

    int textureOps() const { return texImageN; }

    void onClearColor(float r, float g, float b, float a) override {
        clearColorN++; lastClearR = r; lastClearG = g; lastClearB = b; lastClearA = a;
    }
    void onClear(uint32_t) override { clearN++; }
    void onViewport(int32_t, int32_t, int32_t, int32_t) override { viewportN++; }
    void onUseProgram(uint32_t) override { useProgramN++; }
    void onUniform4f(int32_t, float, float, float, float) override { uniform4fN++; }
    void onUniform2f(int32_t, float, float) override { uniform2fN++; }
    void onUniformMatrix4fv(int32_t, const float*, int) override { uniformMat4N++; }
    void onDrawArrays(uint32_t mode, int32_t, uint32_t) override { drawArraysN++; drawModes.push_back(mode); }
    void onDrawElements(uint32_t mode, uint32_t, uint32_t, uint32_t) override { drawElementsN++; drawModes.push_back(mode); }
    void onVertexAttribPointer(uint32_t index, int32_t size, uint32_t, int32_t stride, int32_t offsetBytes) override {
        vertexAttribPointerN++; lastVAPtrIndex = (int)index; lastVAPtrSize = size; lastVAPtrStride = stride; lastVAPtrOffset = offsetBytes;
    }
    void onVertexAttrib4f(int32_t loc, float x, float y, float z, float w) override {
        vertexAttrib4fN++; lastVA4fLoc = loc; lastVA4fX = x; lastVA4fY = y; lastVA4fZ = z; lastVA4fW = w;
    }
    void onVertexAttrib3f(int32_t, float x, float, float) override { vertexAttrib3fN++; lastVA3fX = x; }
    void onVertexAttrib2f(int32_t, float x, float y) override { vertexAttrib2fN++; lastVA2fX = x; lastVA2fY = y; }
    void onGenTextures(uint32_t n, uint32_t* out) override { if (out && n) *out = 0x100u; }
    void onGenRenderbuffers(uint32_t n, uint32_t* out) override { if (out && n) *out = 0x300u; }
    void onGenFramebuffers(uint32_t n, uint32_t* out) override { if (out && n) *out = 0x200u; }
    void onBindBuffer(uint32_t, uint32_t) override { bindBufferN++; }
    void onBufferData(uint32_t, size_t, const void*, uint32_t) override { bufferDataN++; }
    void onBindTexture(uint32_t, uint32_t) override { bindTextureN++; }
    void onBindFramebuffer(uint32_t, uint32_t) override { bindFramebufferN++; }
    void onBindRenderbuffer(uint32_t, uint32_t) override { bindRenderbufferN++; }
    void onRenderbufferStorage(uint32_t, uint32_t, int32_t, int32_t) override { renderbufferStorageN++; }
    void onTexImage2D(uint32_t, int32_t, uint32_t, int32_t, int32_t, int32_t,
                      uint32_t, uint32_t, const void*) override { texImageN++; }
    void onSwapBuffers() override { swapN++; }
    void onEndOfFrame() override { endOfFrameN++; }
    void onLastPacketOrder(uint32_t o) override { orderTagN++; lastOrder = o; orderTags.push_back(o); }
    void onCurrentOrder() override { currentOrderN++; }
    void onEnable(uint32_t) override { enableN++; }
    void onDisable(uint32_t) override { disableN++; }
};

// ── Test 1: opcode values match the recovered J17 table ──
static void test_opcode_table() {
#define CHECK_OP(NAME, VAL) \
    if (static_cast<int>(DrawPacketOpcode::NAME) != (VAL)) \
        throw std::runtime_error("opcode " #NAME " != " #VAL)
    CHECK_OP(Enable, 0x00);
    CHECK_OP(Disable, 0x01);
    CHECK_OP(BindTexture, 0x04);
    CHECK_OP(GenTextures, 0x0C);
    CHECK_OP(TexParameteri, 0x0D);
    CHECK_OP(TexImage2D, 0x0E);
    CHECK_OP(Uniform2f, 0x11);
    CHECK_OP(Uniform3fv, 0x1B);
    CHECK_OP(Uniform4fv, 0x1C);
    CHECK_OP(GenFramebuffers, 0x1E);
    CHECK_OP(BindFramebuffer, 0x1F);
    CHECK_OP(FramebufferTexture2D, 0x20);
    CHECK_OP(RenderbufferStorage, 0x23);
    CHECK_OP(FramebufferRenderbuffer, 0x24);
    CHECK_OP(Viewport, 0x25);
    CHECK_OP(ClearColor, 0x26);
    CHECK_OP(Clear, 0x28);
    CHECK_OP(UniformMatrix4fv, 0x2E);
    CHECK_OP(DrawElements, 0x35);
    CHECK_OP(DrawArrays, 0x36);
    CHECK_OP(UniformMatrix4fvSingle, 0x37);
    CHECK_OP(SwapBuffers, 0x3A);
    CHECK_OP(EndOfFrame, 0x3B);
    CHECK_OP(CurrentOrder, 0x3C);
    CHECK_OP(LastPacketOrder, 0x3D);
    CHECK_OP(SetTest, 0x3F);
    CHECK_OP(SetBlend, 0x40);
#undef CHECK_OP
    printf("[PASS] Opcode table matches J17 (spot-checked 27 opcodes)\n");
}

// ── Test 2: packet frame round-trip through the executor ──
static void test_frame_round_trip() {
    DrawPacketWriter w;
    w.addViewport(0, 0, 1280, 720);
    w.addClearColor(0.1f, 0.2f, 0.3f, 1.0f);
    w.addClear(0x4000u);
    w.addUseProgram(7u);
    float m[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 4,5,6,1 };
    w.addUniformMatrix4fv(3, m);
    w.addUniform2f(4, 640.0f, 360.0f);
    w.addUniform4f(5, 0.9f, 0.1f, 0.2f, 1.0f);
    w.addDrawArrays(4u, 0, 6u);
    w.addLastPacketOrder(7u);
    w.addEndOfFrame();

    RecordingSink sink;
    DrawPacketExecutor exec;
    size_t records = exec.execPackets(w, sink);
    if (records != 10) throw std::runtime_error("expected 10 records");
    if (sink.viewportN != 1 || sink.clearColorN != 1 || sink.clearN != 1 ||
        sink.useProgramN != 1 || sink.uniformMat4N != 1 || sink.uniform2fN != 1 ||
        sink.uniform4fN != 1 || sink.drawArraysN != 1 || sink.orderTagN != 1 ||
        sink.endOfFrameN != 1)
        throw std::runtime_error("record dispatch counts wrong");
    if (sink.lastClearR != 0.1f || sink.lastClearG != 0.2f || sink.lastClearB != 0.3f)
        throw std::runtime_error("clear color payload decode wrong");
    if (sink.lastOrder != 7u) throw std::runtime_error("order tag payload wrong");
    if (sink.drawModes[0] != 4u) throw std::runtime_error("draw mode payload wrong");
    if (sink.swapN != 0) throw std::runtime_error("execPackets must not swap");
    printf("[PASS] Frame round-trip: 10 records, payloads decoded, no spam swap\n");
}

// ── Test 3: execFrame stops at the 0x3B end-of-frame marker ──
static void test_exec_frame_boundary() {
    DrawPacketWriter w;
    w.addClearColor(0.5f, 0.5f, 0.5f, 1.0f);
    w.addDrawArrays(4u, 0, 3u);
    w.addEndOfFrame();
    w.addClear(0x4000u);   // records after the marker must NOT be replayed
    w.addSwapBuffers();

    RecordingSink sink;
    DrawPacketExecutor exec;
    size_t records = exec.execFrame(w, sink);
    if (records != 3) throw std::runtime_error("execFrame should stop at 0x3B (3 records)");
    if (sink.clearColorN != 1 || sink.drawArraysN != 1 || sink.endOfFrameN != 1)
        throw std::runtime_error("frame-boundary dispatch wrong");
    if (sink.swapN != 0 || sink.clearN != 0)
        throw std::runtime_error("records after 0x3B leaked into the frame");
    printf("[PASS] execFrame stops at 0x3B; trailing records excluded (DrawThreadFunc step e)\n");
}

// ── Test 4: render thread consumes frames in submit order, swaps each ──
static void test_render_thread_consumption() {
    RecordingSink sink;
    RenderThread rt(&sink);
    rt.start();
    const int kFrames = 40;
    for (int i = 0; i < kFrames; ++i) {
        auto w = std::make_shared<DrawPacketWriter>();
        w->addLastPacketOrder(static_cast<uint32_t>(i));  // 0x3D submit tag
        w->addDrawArrays(4u, 0, 6u);
        w->addEndOfFrame();
        RenderFrame f;
        f.order = static_cast<uint32_t>(i);
        f.packets = w;
        rt.submitFrame(std::move(f));
    }
    rt.stop();
    if (rt.framesConsumed() != kFrames) throw std::runtime_error("not all frames consumed");
    if (sink.swapN != kFrames) throw std::runtime_error("swap must run once per consumed frame");
    if (sink.orderTagN != kFrames) throw std::runtime_error("order tags lost");
    if (sink.orderTags.size() != static_cast<size_t>(kFrames))
        throw std::runtime_error("order tag count wrong");
    for (int i = 0; i < kFrames; ++i)
        if (sink.orderTags[static_cast<size_t>(i)] != static_cast<uint32_t>(i))
            throw std::runtime_error("frames replayed out of submit order");
    printf("[PASS] Render thread: %d frames consumed in order, one swap each\n", kFrames);
}

// ── Test 4b: submitFrame must not return until the replay has FINISHED ──
// Regression test for the 2026-08-12c handshake race: the render thread
// cleared its "pending" flag the moment it DEQUEUED a frame, and the producer
// waited on that flag (under a different mutex), so submitFrame returned while
// the replay was still executing. The producer then built the next frame —
// mutating the same GLRenderer the render thread was replaying into.
// A slow sink makes the race deterministic: if submitFrame returns before the
// sink's swap ran, the handshake is broken.
static void test_submit_frame_waits_for_replay() {
    struct SlowSink : public RecordingSink {
        std::atomic<bool> inReplay{false};
        std::atomic<bool> overlapped{false};
        void onDrawArrays(uint32_t mode, int32_t first, uint32_t count) override {
            inReplay.store(true);
            std::this_thread::sleep_for(std::chrono::microseconds(500));
            RecordingSink::onDrawArrays(mode, first, count);
            inReplay.store(false);
        }
    };
    SlowSink sink;
    RenderThread rt(&sink);
    rt.start();
    // Iteration count and replay delay matter: measured against the pre-fix
    // code this shape returned early on 3664 of 5000 frames, while a
    // 10-frame/20 ms variant never tripped once (the long sleep let the
    // producer win the mutex every time). 800 x 500 us keeps it ~0.4 s.
    const int kIters = 800;
    int earlyReturns = 0;
    for (int i = 0; i < kIters; ++i) {
        auto w = std::make_shared<DrawPacketWriter>();
        w->addDrawArrays(4u, 0, 6u);
        w->addEndOfFrame();
        RenderFrame f;
        f.order = static_cast<uint32_t>(i);
        f.packets = w;
        rt.submitFrame(std::move(f));
        // On return the replay must be complete: swap counted, not mid-draw.
        if (sink.inReplay.load()) sink.overlapped.store(true);
        if (sink.swapN != i + 1) earlyReturns++;
    }
    rt.stop();
    if (earlyReturns != 0 || sink.overlapped.load())
        throw std::runtime_error("submitFrame returned while the render thread "
                                 "was still replaying the frame");
    printf("[PASS] submitFrame blocks until the replay + present completed "
           "(%d frames, 0 early returns)\n", kIters);
}

// ── Test 5: job pool producers stamp 0x3D and share the packet buffer ──
static void test_job_pool_producers() {
    DrawPacketWriter shared;
    std::mutex writerMutex;
    JobPool pool(3);
    pool.start();
    const int kJobs = 30;
    for (int i = 0; i < kJobs; ++i) {
        pool.runScreenDraw(shared, writerMutex, [i](DrawPacketWriter& w) {
            w.addDrawArrays(4u, 0, static_cast<uint32_t>(i) + 1u);
        });
    }
    pool.shutdown();

    RecordingSink sink;
    DrawPacketExecutor exec;
    exec.execPackets(shared, sink);
    if (sink.orderTagN != kJobs) throw std::runtime_error("0x3D must stamp every job batch");
    if (sink.drawArraysN != kJobs) throw std::runtime_error("draw job count wrong");
    if (sink.bindBufferN != 0) throw std::runtime_error("no GL binding in producer path");
    // Order tags must be strictly increasing (job submission order preserved).
    for (size_t i = 1; i < sink.orderTags.size(); ++i)
        if (sink.orderTags[i] != sink.orderTags[i - 1] + 1)
            throw std::runtime_error("job order tags out of sequence");
    if (sink.orderTags.front() != 0 || sink.orderTags.back() != kJobs - 1)
        throw std::runtime_error("job order tag range wrong");
    printf("[PASS] Job pool: 3 workers, %d jobs stamped 0x3D in submit order\n", kJobs);
}

// ── Test 6: FBO init sequence replays bind/attach opcodes (ALScreenImpGLES ctor) ──
// NOTE: the clean-room generates GL object names with direct glGen* calls
// BEFORE recording (the recovered avatar does the same: glGen* synchronously,
// then enqueues bind packets with the known handle — recording Gen* into the
// stream would leave the bind record carrying a stale id 0 and the attachments
// would land on the default framebuffer, observed live as FBO-incomplete).
// The packet stream covers opcodes 0x04/0x0E/0x1F-0x24.
static void test_fbo_init_sequence() {
    DrawPacketWriter w2;
    uint32_t tex = 0x100u, fbo = 0x200u, rb = 0x300u;  // pre-generated ids
    w2.addBindTexture(0x0DE1u, tex);   // GL_TEXTURE_2D
    w2.addTexImage2D(0x0DE1u, 0, 0x1908u, 1280, 720, 0, 0x1908u, 0x1401u, nullptr);  // GL_RGBA/GL_UNSIGNED_BYTE
    w2.addTexParameteri(0x0DE1u, 0x2801u, 0x2600u);  // GL_TEXTURE_MAG_FILTER, GL_NEAREST
    w2.addBindFramebuffer(0x8D40u, fbo);  // GL_FRAMEBUFFER
    w2.addFramebufferTexture2D(0x8D40u, 0x8CE0u, 0x0DE1u, tex, 0);
    w2.addBindRenderbuffer(0x8D41u, rb);  // GL_RENDERBUFFER
    w2.addRenderbufferStorage(0x8D41u, 0x81A5u, 1280, 720);  // GL_DEPTH24_STENCIL8
    w2.addFramebufferRenderbuffer(0x8D40u, 0x8D00u, 0x8D41u, rb);

    RecordingSink sink;
    DrawPacketExecutor exec;
    size_t n = exec.execPackets(w2, sink);
    if (n != 8) throw std::runtime_error("FBO sequence should replay 8 records");
    if (sink.bindTextureN != 1 || sink.texImageN != 1 ||
        sink.bindFramebufferN != 1 || sink.bindRenderbufferN != 1 ||
        sink.renderbufferStorageN != 1)
        throw std::runtime_error("FBO records not dispatched");
    printf("[PASS] FBO init sequence (0x04/0x0E/0x1F-0x24) replays %zu records\n", n);
}

// ── Test: the scene pass must never draw `vbo3d_` geometry while the
// TEXTURED program is current (2026-08-12j regression).
//
// `writeScenePackets` emits every piece of world scenery (stop marker, signal
// posts, pole band, G3 area objects, G3 sight-wall strips, ...) as
// bindBuffer(vbo3d_) + bufferData + uniform4f(uColor3d_) + drawArrays, WITHOUT
// an addUseProgram of its own — they all inherit whatever program the last
// emitter left current.  The textured track-ribbon branch (taken only once the
// scene atlas decodes, i.e. only on a real GPU with real assets) used to leave
// `programTex3d_` current.  Because `onUseProgram` also switches the VAO, and a
// VAO's attribute pointers are permanently bound to the buffer that was current
// when glVertexAttribPointer ran, that made every scenery draw source STALE
// RIBBON VERTICES out of `vboTex3d_` at a 5-float stride with a live UV
// attribute — garbage geometry, garbage texcoords, textured with the (clean)
// scene atlas.  That is the "salt-and-pepper noise + jagged spiky silhouettes +
// slabs through the track" defect first seen on screen in 2026-08-12i.
//
// The invariant is checked against the SOURCE, because `writeScenePackets`
// cannot run headless (it early-outs on `ok3d_`, which only init() sets and
// init() needs a live GL context).  A linear scan is sound here: both arms of
// every program-switching if/else in the pass end on `program3d_`, so taking
// "the last useProgram seen" is conservative in the failing direction.
static void test_scene_pass_program_state() {
    const std::string path = std::string(DGF_SOURCE_DIR) + "/src/render/gl_renderer.h";
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("cannot open " + path);
    std::string src;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) src.append(buf, n);
    fclose(f);

    const size_t begin = src.find("void writeScenePackets(");
    if (begin == std::string::npos)
        throw std::runtime_error("writeScenePackets not found");
    const size_t end = src.find("// HUD frame producer", begin);
    if (end == std::string::npos)
        throw std::runtime_error("scene-pass end marker not found");

    // ── Phase 1 (2026-08-12k): the pass emits some geometry through `auto
    // NAME = [&](...)` lambdas (drawCarMesh, drawCarLightParts).  A linear
    // source scan cannot see those: their bodies are DEFINED early in the
    // pass but CALLED later — three of drawCarMesh's four call sites sit
    // after the ribbon's restore and before the vbo3d_ scenery draws.  A
    // textured lambda that returns with `programTex3d_` still current
    // reintroduces the exact 2026-08-12i defect at those sites, and the
    // original scan reported PASS while it did.
    //
    // So each lambda body is checked on its own first: every
    // addUseProgram(programTex3d_) must be followed, later in the SAME body,
    // by an addUseProgram(program3d_).  Only once that holds is it sound for
    // phase 2 to treat a call to that lambda as leaving the flat program
    // current — and phase 2 skips the bodies so their internal texture
    // switches are not mistaken for pass-level state.
    struct Range { size_t begin, end; };
    std::vector<Range> lambdaBodies;
    for (const char* name : {"drawCarMesh", "drawCarLightParts"}) {
        const std::string decl = std::string("auto ") + name + " = [&](";
        const size_t d = src.find(decl, begin);
        if (d == std::string::npos || d >= end)
            throw std::runtime_error(std::string("lambda not found: ") + name);
        const size_t bodyBegin = src.find('{', d);
        if (bodyBegin == std::string::npos)
            throw std::runtime_error(std::string("lambda body: ") + name);
        int depth = 0;
        size_t bodyEnd = bodyBegin;
        for (size_t i = bodyBegin; i < end; ++i) {
            if (src[i] == '{') ++depth;
            else if (src[i] == '}') {
                if (--depth == 0) { bodyEnd = i; break; }
            }
        }
        if (bodyEnd <= bodyBegin)
            throw std::runtime_error(std::string("unbalanced lambda: ") + name);
        const std::string body = src.substr(bodyBegin, bodyEnd - bodyBegin);
        if (body.find("addUseProgram(programTex3d_)") != std::string::npos) {
            // The restore must sit AFTER the body's last draw. Anchoring on
            // "a flat useProgram appears somewhere later in the text" is not
            // enough and was measured to be not enough: the textured and
            // flat setup branches are an if/else, so the else arm's own
            // addUseProgram(program3d_) trivially satisfies that weaker
            // check while the emitter still returns textured. (Verified by
            // deleting the restore: the weak form reported PASS.)
            const size_t lastDraw = body.rfind("addDrawArrays");
            if (lastDraw == std::string::npos)
                throw std::runtime_error(std::string(name) + ": no draw found");
            if (body.find("addUseProgram(program3d_)", lastDraw) ==
                std::string::npos) {
                throw std::runtime_error(
                    std::string(name) +
                    " can return with programTex3d_ current — its call sites "
                    "after the ribbon would then draw vbo3d_ scenery through "
                    "vaoTex3d_ (the 2026-08-12i defect)");
            }
        }
        lambdaBodies.push_back({bodyBegin, bodyEnd});
        printf("  lambda %s: restores program3d_ after every textured draw\n",
               name);
    }
    auto inLambdaBody = [&](size_t off) {
        for (const Range& r : lambdaBodies)
            if (off >= r.begin && off <= r.end) return true;
        return false;
    };

    std::string current = "none";
    std::string lastArrayBuffer = "none";
    int checkedDraws = 0;
    size_t pos = begin, lineNo = 1;
    for (size_t i = 0; i < begin; ++i) if (src[i] == '\n') ++lineNo;
    while (pos < end) {
        if (inLambdaBody(pos)) {                 // phase 2 skips lambda bodies
            size_t skipNl = src.find('\n', pos);
            if (skipNl == std::string::npos || skipNl > end) break;
            pos = skipNl + 1;
            ++lineNo;
            continue;
        }
        size_t nl = src.find('\n', pos);
        if (nl == std::string::npos || nl > end) nl = end;
        const std::string line = src.substr(pos, nl - pos);
        pos = nl + 1;
        ++lineNo;
        if (line.find("//") != std::string::npos &&
            line.find("//") < line.find("w.add"))
            continue;                        // commented-out / prose line
        if (line.find("addUseProgram(program3d_)") != std::string::npos)
            current = "flat";
        else if (line.find("addUseProgram(programTex3d_)") != std::string::npos)
            current = "tex";
        // Sound only because of phase 1: both emitters provably return with
        // program3d_ current, whichever branch they took.
        else if (line.find("drawCarMesh(") != std::string::npos ||
                 line.find("drawCarLightParts(") != std::string::npos)
            current = "flat";
        if (line.find("addBindBuffer(GL_ARRAY_BUFFER") != std::string::npos) {
            if (line.find("vboTex3d_") != std::string::npos) lastArrayBuffer = "tex";
            else if (line.find("vbo3d_") != std::string::npos) lastArrayBuffer = "flat";
            else lastArrayBuffer = "other";
        }
        if (line.find("addDrawArrays") != std::string::npos &&
            lastArrayBuffer == "flat") {
            ++checkedDraws;
            if (current != "flat") {
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "gl_renderer.h:%zu draws vbo3d_ geometry while the "
                              "'%s' program is current (must be program3d_)",
                              lineNo, current.c_str());
                throw std::runtime_error(msg);
            }
        }
    }
    if (checkedDraws < 8)
        throw std::runtime_error("scene-pass scan found too few vbo3d_ draws "
                                 "— the scan is not matching the real source");
    printf("[PASS] scene pass: all %d vbo3d_ draws run under program3d_\n",
           checkedDraws);
}


// ── Test: LegacyDrawPacketWriter ring mechanics (0x38df00 Draw path) ──
// Verifies the byte-exact ring semantics recovered from the disassembly:
// 1MB malloc'd (not zero-init) buffer, cursor advance by total record size,
// the 0x3948d0-da wrap guard (cursor + 0x48 > 1MiB → 0), reserve() rejecting
// oversize records, and untouched record bytes preserved (never zeroed).
static void test_legacy_ring_writer() {
    LegacyDrawPacketWriter w;
    if (w.bufferSize() != 0x100000) throw std::runtime_error("buffer != 1MiB");
    if (w.cursor() != 0) throw std::runtime_error("cursor != 0 at start");

    // recordSize: the verified sizes from the AddWriteWork call sites.
    if (LegacyDrawPacketWriter::recordSize(0x31) != 0x14) throw std::runtime_error("0x31 size");
    if (LegacyDrawPacketWriter::recordSize(0x37) != 0x48) throw std::runtime_error("0x37 size");
    if (LegacyDrawPacketWriter::recordSize(0x38) != 0x2c) throw std::runtime_error("0x38 size");
    if (LegacyDrawPacketWriter::recordSize(0x11) != 0x10) throw std::runtime_error("0x11 size");
    if (LegacyDrawPacketWriter::recordSize(0x13) != 0x18) throw std::runtime_error("0x13 size");
    if (LegacyDrawPacketWriter::recordSize(0x02) != 8) throw std::runtime_error("0x02 size");
    if (LegacyDrawPacketWriter::recordSize(0x30) != 0x10) throw std::runtime_error("0x30 size");
    if (LegacyDrawPacketWriter::recordSize(0x1c) != 0x0c) throw std::runtime_error("0x1c size");
    if (LegacyDrawPacketWriter::recordSize(0x1b) != 0x0c) throw std::runtime_error("0x1b size");
    if (LegacyDrawPacketWriter::recordSize(0x0f) != 0x0c) throw std::runtime_error("0x0f size");
    if (LegacyDrawPacketWriter::recordSize(0x99) != 0) throw std::runtime_error("unknown size != 0");
    // Draw-path records 0x32..0x36 (verified 2026-08-23 at the AddWriteWork
    // call sites in the Draw disasm; 0x36 corrected from the draft's 0x14 to
    // 0x10 — the 0x36 emit sites 0x38eba4/0x38ebd0 use `movs r1,#0x10`).
    if (LegacyDrawPacketWriter::recordSize(0x32) != 0x18) throw std::runtime_error("0x32 size");
    if (LegacyDrawPacketWriter::recordSize(0x33) != 0x14) throw std::runtime_error("0x33 size");
    if (LegacyDrawPacketWriter::recordSize(0x34) != 0x10) throw std::runtime_error("0x34 size");
    if (LegacyDrawPacketWriter::recordSize(0x35) != 0x14) throw std::runtime_error("0x35 size");
    if (LegacyDrawPacketWriter::recordSize(0x36) != 0x10) throw std::runtime_error("0x36 size");

    // ── Sentinel: the [2..3] count field is preserved by writeOpcodeOnly ──
    // (and overwritten by writeHeader). The original writes [2] ONLY for
    // 0x30/0x1c/0x1b (0x38e01a/0x38e9b0/0x38e9f6); every 0x11 site
    // (0x38e044/0x38e972/0x38eb52 path), 0x13, 0x0f, 0x37, 0x38, 0x32..0x36
    // leave [2..3] UNTOUCHED (the malloc/prior-lap value is preserved). Seed
    // [2..3] and assert writeOpcodeOnly preserves them; assert writeHeader
    // (the 0x30/0x1c/0x1b path) overwrites them with the count.
    {
        uint8_t hdr[4] = {0xAA, 0xBB, 0xCC, 0xDD};
        LegacyDrawPacketWriter::writeOpcodeOnly(hdr, 0x11);
        if (hdr[0] != 0x11 || hdr[1] != 0x00 || hdr[2] != 0xCC || hdr[3] != 0xDD)
            throw std::runtime_error("writeOpcodeOnly(0x11) must preserve [2..3]");
        LegacyDrawPacketWriter::writeOpcodeOnly(hdr, 0x13);
        if (hdr[0] != 0x13 || hdr[1] != 0x00 || hdr[2] != 0xCC || hdr[3] != 0xDD)
            throw std::runtime_error("writeOpcodeOnly(0x13) must preserve [2..3]");
        LegacyDrawPacketWriter::writeHeader(hdr, 0x30, 1);
        if (hdr[0] != 0x30 || hdr[1] != 0x00 || hdr[2] != 0x01 || hdr[3] != 0x00)
            throw std::runtime_error("writeHeader(0x30,1) must write [2]=1");
    }

    // Stable location values (the shader-work entry equivalent). The writer
    // stores POINTERS to these (P2V); ExecPacketMain dereferences them
    // (`**(int**)(packet+off)`).
    uint32_t loc002 = 0x300;   // attr-loc for the 0x02 packet
    uint32_t loc031 = 0x400;   // attr-loc for the 0x31 packet
    uint32_t loc037 = 0x200;   // uniform loc for the 0x37 packet

    // Cursor advances by the total record size.
    w.addEnableVertexAttribArray(&loc002);
    if (w.cursor() != 8) throw std::runtime_error("cursor != 8 after 0x02");
    float m44[16] = {};
    w.addUniformMatrix4fv(m44, &loc037);
    if (w.cursor() != 8 + 0x48) throw std::runtime_error("cursor != 0x50 after 0x37");

    // reserve() rejects oversize (> kTailReserve) and empty records.
    if (w.reserve(0x49) != nullptr) throw std::runtime_error("reserve(0x49) must be nullptr");
    if (w.reserve(0) != nullptr) throw std::runtime_error("reserve(0) must be nullptr");
    if (w.cursor() != 8 + 0x48) throw std::runtime_error("cursor moved on rejected reserve");

    // 0x02: opcode-only write leaves [2..3] UNTOUCHED; [4] holds the P2V
    // pointer to the attr-loc (NOT the raw value). ExecPacketMain case 2
    // derefs it: **([4]). On a 64-bit host the original's 32-bit pointer is
    // truncated, so compare the 4 wire bytes to the truncated address (never
    // deref the truncated address itself).
    uint8_t* r = w.addEnableVertexAttribArray(&loc002);
    if (r[0] != 0x02 || r[1] != 0x00) throw std::runtime_error("0x02 opcode bytes");
    uint32_t r4 = 0; std::memcpy(&r4, r + 4, 4);
    if (r4 != static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&loc002)))
        throw std::runtime_error("0x02 [4] must store the P2V pointer, not the raw value");
    if (loc002 != 0x300) throw std::runtime_error("loc002 value corrupted");

    // 0x31: full field layout verified. [0xc] holds the P2V pointer to the
    // attr-loc; [0x10] is the (truncated) data pointer; [0x0a..0x0b] untouched.
    float dummy = 0;
    uint8_t* v = w.addVertexAttribPointer(3, 0x1406, 0x08, &loc031, &dummy);
    if (v[0] != 0x31 || v[1] != 0x00) throw std::runtime_error("0x31 opcode");
    if (v[2] != 0x03 || v[3] != 0x00) throw std::runtime_error("0x31 count=3");
    if (v[4] != 0x06 || v[5] != 0x14) throw std::runtime_error("0x31 GL type");
    if (v[6] != 0x00 || v[7] != 0x00) throw std::runtime_error("0x31 reserved=0");
    if (v[8] != 0x08 || v[9] != 0x00) throw std::runtime_error("0x31 stride");
    uint32_t vc = 0; std::memcpy(&vc, v + 0xc, 4);
    if (vc != static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&loc031)))
        throw std::runtime_error("0x31 [0xc] must store the P2V pointer, not the raw value");
    if (loc031 != 0x400) throw std::runtime_error("loc031 value corrupted");
    uint32_t v10 = 0; std::memcpy(&v10, v + 0x10, 4);
    if (v10 != static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&dummy)))
        throw std::runtime_error("0x31 [0x10] must be the data pointer");

    // ── Draw-path records 0x32..0x36: byte-exact field layouts ──
    // 0x32 (0x18): [4..0x13] = 1.0f x4, [0x14] = data ptr; opcode-only header.
    uint8_t* d32 = w.add32(&dummy);
    if (d32[0] != 0x32 || d32[1] != 0x00) throw std::runtime_error("0x32 opcode");
    uint32_t f32 = 0;
    std::memcpy(&f32, d32 + 4, 4);  if (f32 != 0x3f800000u) throw std::runtime_error("0x32 [4] != 1.0f");
    std::memcpy(&f32, d32 + 8, 4);  if (f32 != 0x3f800000u) throw std::runtime_error("0x32 [8] != 1.0f");
    std::memcpy(&f32, d32 + 0xc, 4); if (f32 != 0x3f800000u) throw std::runtime_error("0x32 [0xc] != 1.0f");
    std::memcpy(&f32, d32 + 0x10, 4); if (f32 != 0x3f800000u) throw std::runtime_error("0x32 [0x10] != 1.0f");
    uint32_t dp32 = 0; std::memcpy(&dp32, d32 + 0x14, 4);
    if (dp32 != static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&dummy)))
        throw std::runtime_error("0x32 [0x14] must be the data pointer");

    // 0x33 (0x14): [4]=1.0f, [8]=[0xc]=0, [0x10]=loc P2V (pointer, NOT raw).
    uint32_t loc033 = 0x500;
    uint8_t* d33 = w.add33(&loc033);
    if (d33[0] != 0x33 || d33[1] != 0x00) throw std::runtime_error("0x33 opcode");
    std::memcpy(&f32, d33 + 4, 4);  if (f32 != 0x3f800000u) throw std::runtime_error("0x33 [4] != 1.0f");
    uint32_t z33 = 0; std::memcpy(&z33, d33 + 8, 4);  if (z33 != 0) throw std::runtime_error("0x33 [8] != 0");
    std::memcpy(&z33, d33 + 0xc, 4); if (z33 != 0) throw std::runtime_error("0x33 [0xc] != 0");
    uint32_t l33 = 0; std::memcpy(&l33, d33 + 0x10, 4);
    if (l33 != static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&loc033)))
        throw std::runtime_error("0x33 [0x10] must store the P2V pointer, not the raw value");
    if (loc033 != 0x500) throw std::runtime_error("loc033 value corrupted");

    // 0x34 (0x10): [4]=[8]=0, [0xc]=data ptr.
    uint8_t* d34 = w.add34(&dummy);
    if (d34[0] != 0x34 || d34[1] != 0x00) throw std::runtime_error("0x34 opcode");
    uint32_t z34 = 0; std::memcpy(&z34, d34 + 4, 4); if (z34 != 0) throw std::runtime_error("0x34 [4] != 0");
    std::memcpy(&z34, d34 + 8, 4); if (z34 != 0) throw std::runtime_error("0x34 [8] != 0");
    uint32_t dp34 = 0; std::memcpy(&dp34, d34 + 0xc, 4);
    if (dp34 != static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&dummy)))
        throw std::runtime_error("0x34 [0xc] must be the data pointer");

    // 0x35 (0x14): [4]=a, [8]=b, [0xc]=c, [0x10]=d — all raw u32 (the original
    // stores r12/r3/r4/[this+0x5c]=drawIndexCount, all values not pointers).
    uint8_t* d35 = w.add35(0x5, 0x111, 0x222, 0x333);
    if (d35[0] != 0x35 || d35[1] != 0x00) throw std::runtime_error("0x35 opcode");
    uint32_t z35 = 0;
    std::memcpy(&z35, d35 + 4, 4);    if (z35 != 0x5)   throw std::runtime_error("0x35 [4]");
    std::memcpy(&z35, d35 + 8, 4);    if (z35 != 0x111) throw std::runtime_error("0x35 [8]");
    std::memcpy(&z35, d35 + 0xc, 4);  if (z35 != 0x222) throw std::runtime_error("0x35 [0xc]");
    std::memcpy(&z35, d35 + 0x10, 4); if (z35 != 0x333) throw std::runtime_error("0x35 [0x10]");

    // 0x36 (0x10): [4]=a, [8]=b, [0xc]=drawMode (raw u32, NOT a pointer —
    // the original stores [this+0xc]=drawMode directly).
    uint8_t* d36 = w.add36(0x4, 0x777, 0x0005);
    if (d36[0] != 0x36 || d36[1] != 0x00) throw std::runtime_error("0x36 opcode");
    uint32_t z36 = 0;
    std::memcpy(&z36, d36 + 4, 4);  if (z36 != 0x4)   throw std::runtime_error("0x36 [4]");
    std::memcpy(&z36, d36 + 8, 4);  if (z36 != 0x777) throw std::runtime_error("0x36 [8]");
    std::memcpy(&z36, d36 + 0xc, 4); if (z36 != 0x5)  throw std::runtime_error("0x36 [0xc] drawMode must be raw");

    // Wrap guard (0x3948d0-da), verified against the disassembly:
    //   0x3948c8-ce  [r4+0x14] = cursor + total          (advance first)
    //   0x3948d0-da  if (cursor + 0x48) > [r4+0x4] (unsigned hi) cursor = 0
    // The record is placed at the PRE-advance cursor; only the cursor wraps.
    //
    // Boundary: a size-8 record at 0xFFFB0 advances the cursor to 0xFFFB8,
    // and 0xFFFB8 + 0x48 == 1MiB (NOT >), so it does NOT wrap — the last
    // no-wrap position.
    w.setCursor(0xfffb0);
    uint8_t* a = w.reserve(8);
    if (a != w.buffer() + 0xfffb0) throw std::runtime_error("boundary reserve start");
    if (w.cursor() != 0xfffb8) throw std::runtime_error("boundary cursor must not wrap");
    // The very next record (cursor at 0xFFFB8) advances to 0xFFC0; since
    // 0xFFC0 + 0x48 == 0x100008 > 1MiB, the cursor wraps to 0 while the record
    // itself is placed at the pre-advance cursor 0xFFFB8.
    uint8_t* b = w.reserve(8);
    if (b != w.buffer() + 0xfffb8) throw std::runtime_error("wrap record placed at pre-advance cursor");
    if (w.cursor() != 0) throw std::runtime_error("wrap cursor must be 0");
    //
    // Largest record (0x48) at the last position that fits (0xFFFB8): it ends
    // exactly at the 1MiB edge (0xFFFB8 + 0x48 == 1MiB, no overflow) and the
    // cursor wraps to 0 (0x100000 + 0x48 > 1MiB).
    w.setCursor(0xfffb8);
    uint8_t* c = w.reserve(0x48);
    if (c != w.buffer() + 0xfffb8) throw std::runtime_error("max record start");
    if (w.cursor() != 0) throw std::runtime_error("max record must wrap to 0");

    printf("[PASS] Legacy ring writer: 1MiB, cursor advance, wrap guard, oversize reject, field layout\n");
}

// ── Tail (draw-record) emission test: EmitDrawRecordTail ─────────────────
// Byte-exact test of the tail of ALVertexListImpShaderGLES::Draw
// (0x38e71a..0x38ecca). Pins specific input states and asserts the emitted
// record sequence matches the disassembly field values.
static void test_draw_tail() {
    using namespace dgf::gfx;

    // ── Tail gate (TailGatePasses) ─────────────────────────────────────────
    // ldrh zero-extends; lsls #0x18 moves bit 7 to bit 31; bpl on positive.
    // Passes iff (raw & 0x80) != 0. The critical case is 0x8000: as a raw
    // u16, bit 7 is set (0x8000 & 0x80 == 0x00 — wait, 0x8000 & 0x80 == 0).
    // Actually 0x8000 = 0b1000_0000_0000_0000. Bit 7 = 0. So 0x8000 does NOT
    // pass. The advisory's concern was about int16_t < 0: 0x8000 as int16_t
    // is -32768 (< 0), but as a raw u16 with bit-7 test, it does NOT pass.
    // The correct behavior: only values with bit 7 set pass.
    if (TailGatePasses(0x0000)) throw std::runtime_error("gate 0x0000 must fail");
    if (TailGatePasses(0x007f)) throw std::runtime_error("gate 0x007f must fail");
    if (!TailGatePasses(0x0080)) throw std::runtime_error("gate 0x0080 must pass");
    if (!TailGatePasses(0x00ff)) throw std::runtime_error("gate 0x00ff must pass");
    if (TailGatePasses(0x0100)) throw std::runtime_error("gate 0x0100 must fail (bit 7 clear)");
    if (!TailGatePasses(0x0180)) throw std::runtime_error("gate 0x0180 must pass (bit 7 set)");
    if (TailGatePasses(0x8000)) throw std::runtime_error("gate 0x8000 must fail (bit 7 clear, bit 15 set)");
    if (!TailGatePasses(0x8080)) throw std::runtime_error("gate 0x8080 must pass (bit 7 set)");
    if (!TailGatePasses(0xffff)) throw std::runtime_error("gate 0xffff must pass");

    // ── 0x35 path (DrawElements): indexBuffer != 0 ─────────────────────────
    // GL type: indexType high nibble 2 → 0x1403 (GL_SHORT), else 0x1401.
    // a values by case: 0→4, 1→5, 3→1, 4→3, 5→0.
    // b = indexBuffer, c = glType, d = drawIndexCount.
    struct Case35 { uint32_t ic; uint32_t a; };
    Case35 cases35[] = {{0,4},{1,5},{3,1},{4,3},{5,0}};
    for (uint8_t idxT : {0x00, 0x20}) {  // nibble 0 and 2
        uint32_t glType = ((idxT >> 4) == 2) ? 0x1403u : 0x1401u;
        for (auto& c : cases35) {
            LegacyDrawPacketWriter w;
            ALVertexList vl;
            vl.setIndexBuffer(0xBEEF);
            vl.setIndexCount(c.ic);
            vl.setIndexType(idxT);
            vl.setDrawIndexCount(0x42);
            bool emitted = EmitDrawRecordTail(vl, 0x80, w);
            if (!emitted) throw std::runtime_error("0x35 must emit");
            uint32_t n = 0; std::memcpy(&n, w.buffer() + 0, 1);
            if (w.buffer()[0] != 0x35) throw std::runtime_error("0x35 opcode");
            uint32_t v = 0;
            std::memcpy(&v, w.buffer() + 4, 4);  if (v != c.a)   throw std::runtime_error("0x35 [4] a");
            std::memcpy(&v, w.buffer() + 8, 4);  if (v != 0xBEEF) throw std::runtime_error("0x35 [8] b=indexBuffer");
            std::memcpy(&v, w.buffer() + 0xc,4); if (v != glType) throw std::runtime_error("0x35 [0xc] c=glType");
            std::memcpy(&v, w.buffer() + 0x10,4);if (v != 0x42)   throw std::runtime_error("0x35 [0x10] d=drawIndexCount");
        }
    }

    // ── 0x36 path (DrawArrays): indexBuffer == 0 ───────────────────────────
    // a values by case: 0→4, 1→5, 3→1, 4→3, 5→0.
    // b = 0 (always), drawMode = this+0x0c.
    struct Case36 { uint32_t ic; uint32_t a; };
    Case36 cases36[] = {{0,4},{1,5},{3,1},{4,3},{5,0}};
    for (auto& c : cases36) {
        LegacyDrawPacketWriter w;
        ALVertexList vl;
        vl.setIndexBuffer(0);
        vl.setIndexCount(c.ic);
        vl.setDrawMode(0x0005);  // GL_TRIANGLES
        bool emitted = EmitDrawRecordTail(vl, 0x80, w);
        if (!emitted) throw std::runtime_error("0x36 must emit");
        if (w.buffer()[0] != 0x36) throw std::runtime_error("0x36 opcode");
        uint32_t v = 0;
        std::memcpy(&v, w.buffer() + 4, 4);  if (v != c.a)    throw std::runtime_error("0x36 [4] a");
        std::memcpy(&v, w.buffer() + 8, 4);  if (v != 0)      throw std::runtime_error("0x36 [8] b must be 0");
        std::memcpy(&v, w.buffer() + 0xc,4); if (v != 0x0005) throw std::runtime_error("0x36 [0xc] drawMode");
    }

    // ── Gate blocked → no emission ─────────────────────────────────────────
    {
        LegacyDrawPacketWriter w;
        ALVertexList vl;
        vl.setIndexBuffer(0xBEEF);
        vl.setIndexCount(0);
        bool emitted = EmitDrawRecordTail(vl, 0x00, w);
        if (emitted) throw std::runtime_error("gate-blocked must not emit");
    }

    // ── Default indexCount → no emission ───────────────────────────────────
    for (uint32_t badIc : {2u, 6u, 7u, 100u}) {
        {
            LegacyDrawPacketWriter w;
            ALVertexList vl;
            vl.setIndexBuffer(0xBEEF);
            vl.setIndexCount(badIc);
            if (EmitDrawRecordTail(vl, 0x80, w))
                throw std::runtime_error("0x35 default must not emit");
        }
        {
            LegacyDrawPacketWriter w;
            ALVertexList vl;
            vl.setIndexBuffer(0);
            vl.setIndexCount(badIc);
            if (EmitDrawRecordTail(vl, 0x80, w))
                throw std::runtime_error("0x36 default must not emit");
        }
    }

    printf("[PASS] Draw tail: gate (bit-7 test), 0x35x5 cases, 0x36x5 cases, default, gate-blocked\n");
}

// ── Alternate-path hook helpers (file scope) ──────────────────────────────
static int s_fogOnlyCalls, s_drawBindCalls, s_defaultShaderCalls;
static uint32_t s_lastFogUB, s_lastDBEntry, s_lastShaderPtr;
static void s_fogHook(const dgf::gfx::DrawInputs& in, uint32_t ub) {
    (void)in; s_fogOnlyCalls++; s_lastFogUB = ub;
}
static void s_dbHook(const dgf::gfx::DrawInputs& in, uint32_t entry) {
    (void)in; s_drawBindCalls++; s_lastDBEntry = entry;
}
static void s_dsHook(const dgf::gfx::DrawInputs& in, uint32_t sp) {
    (void)in; s_defaultShaderCalls++; s_lastShaderPtr = sp;
}

static int s_vt0x2cCalls;
static float s_vt0x2cFloats[4] = {};
static void s_vt0x2cHook(const dgf::gfx::DrawInputs& in, const float f[4]) {
    (void)in; s_vt0x2cCalls++;
    for (int i = 0; i < 4; i++) s_vt0x2cFloats[i] = f[i];
}

// ── Draw producer byte-exact test ─────────────────────────────────────────
// Pins the input state and verifies the emitted record sequence matches the
// disassembly field values for the normal body emission sites.
static void test_draw_producer() {
    using namespace dgf::gfx;

    // Helper: read u32 from buffer at offset
    auto rd32 = [](const uint8_t* p, uint32_t off) -> uint32_t {
        uint32_t v; std::memcpy(&v, p + off, 4); return v;
    };
    auto rd16 = [](const uint8_t* p, uint32_t off) -> uint16_t {
        uint16_t v; std::memcpy(&v, p + off, 2); return v;
    };

    // ── Case 0a: entry gate — materialPlus0x10!=0, vtable[0xa0]==0 → return ─
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.materialPlus0x10 = 0xBEEF;           // non-zero → vtable path
        in.materialVtable0xa0Result = 0;        // vtable[0xa0] returns 0 → early return
        in.thisPlus0x1b = 1;                  // would emit pos attr if gate passed
        in.thisPlus0x40 = 0x5000;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        gfx::Draw(in, w);
        if (w.cursor() != 0)
            throw std::runtime_error("Case 0a: vtable[0xa0]==0 must return early");
    }

    // ── Case 0b: entry gate — materialPlus0x10==0 → skips vtable, proceeds ──
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.materialPlus0x10 = 0;               // zero → skip vtable calls
        in.thisPlus0xd9 = 1;                 // skip fog-only gate
        in.thisPlus0x5a = 1;                 // disable alpha
        in.thisPlus0x1b = 1;                 // pos attr enabled
        in.thisPlus0x40 = 0x5000;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        gfx::Draw(in, w);
        if (w.cursor() == 0)
            throw std::runtime_error("Case 0b: materialPlus0x10==0 must proceed");
        if (w.buffer()[0] != 0x37)
            throw std::runtime_error("Case 0b: expected 0x37 first (unconditional)");
        if (w.buffer()[0x48] != 0x31)
            throw std::runtime_error("Case 0b: expected 0x31 pos attr at 0x48");
    }

    // ── Case 0b2: entry gate — materialPlus0x10!=0, vtable[0xa0]!=0 → proceed ─
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.materialPlus0x10 = 0xBEEF;           // non-zero → vtable path
        in.materialVtable0xa0Result = 1;        // vtable[0xa0] returns 1 → continue
        in.thisPlus0xd9 = 1;                  // skip fog-only gate
        in.thisPlus0x5a = 1;                  // disable alpha
        in.thisPlus0x1b = 1;                  // pos attr enabled
        in.thisPlus0x40 = 0x5000;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        gfx::Draw(in, w);
        if (w.cursor() == 0)
            throw std::runtime_error("Case 0b2: vtable[0xa0]!=0 must proceed");
        if (w.buffer()[0] != 0x37)
            throw std::runtime_error("Case 0b2: expected 0x37 first (unconditional)");
        if (w.buffer()[0x48] != 0x31)
            throw std::runtime_error("Case 0b2: expected 0x31 pos attr at 0x48");
    }

    // ── Case 0c: fog path sets sp8=1; vtable0x2c hook called with the F
    //    floats (0x38ea26); pos attr is STILL emitted (main variant since
    //    thisPlus0x1b=1 — sp8 no longer gates the attr block) ───────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 0;           // fog-only gate enabled
        in.statePlus0x184 = 1;         // non-zero
        in.indexBuffer = 0xBEEF;       // non-zero
        in.drawBind20Plus0xc = 1.0f;   // gate passes
        in.thisPlus0x1b = 1;           // pos attr main variant
        in.thisPlus0x40 = 0x5000;      // pos [0x10]
        in.swFlag0x88 = 0;             // no other attrs
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        in.fogSavedFloats[0] = 1.5f; in.fogSavedFloats[1] = 2.5f;
        in.fogSavedFloats[2] = 3.5f; in.fogSavedFloats[3] = 4.5f;
        in.materialVtable0x2cHook = reinterpret_cast<void*>(&s_vt0x2cHook);
        s_vt0x2cCalls = 0;
        gfx::Draw(in, w);
        if (s_vt0x2cCalls != 1)
            throw std::runtime_error("Case 0c: vtable0x2c hook not called");
        if (s_vt0x2cFloats[0] != 1.5f || s_vt0x2cFloats[3] != 4.5f)
            throw std::runtime_error("Case 0c: vtable0x2c F floats wrong");
        // 0x37 (0x48) + 0x31 (0x14) + 0x02 (0x8) = 0x64
        if (w.cursor() != 0x64)
            throw std::runtime_error("Case 0c: expected 0x64 bytes");
        const uint8_t* buf = w.buffer();
        if (buf[0] != 0x37)
            throw std::runtime_error("Case 0c: expected 0x37 first (unconditional)");
        if (buf[0x48] != 0x31)
            throw std::runtime_error("Case 0c: expected 0x31 pos attr at 0x48");
        // [0x4c] = kTypeTablePos[0] = 0x1406 (thisPlus0x2c defaults to 0)
        if (rd16(buf, 0x4c) != 0x1406)
            throw std::runtime_error("Case 0c: 0x31 [4] GL type");
        // [0x4e] = 0 in the main variant (the fallback variant stores sp8)
        if (rd16(buf, 0x4e) != 0)
            throw std::runtime_error("Case 0c: 0x31 [6]=0 main variant");
        if (buf[0x5c] != 0x02)
            throw std::runtime_error("Case 0c: expected 0x02 at 0x5c");
    }


    // ── Case 1: minimal path → 0x37 (skip-matrix) + 0x31/0x02 (fallback) ──
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;       // skip fog-only gate
        in.modelFlag0x84 = 0;         // no bit7, no bit1, no bit11, no bit24
        in.swFlag0x88 = 0;         // bit3 clear → no 0x32 colour fallback
        in.matFlag0xc = 0;         // no fog path
        in.thisPlus0x1a = 0;       // skip-matrix path (0x38e796 → 0x37)
        in.thisPlus0x1b = 0;       // fallback 0x31 (0x38e520)
        in.thisPlus0x5a = 1;       // no 0x0f alpha
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;           // no tail
        Draw(in, w);
        // Expected: 0x37 (0x48) + 0x31 (0x14) + 0x02 (0x8) = 0x64
        // (first 0x37 unconditional; thisPlus0x1a==0 → no second multiply;
        //  bit24 clear → no second 0x37 from section 6)
        if (w.cursor() != 0x64)
            throw std::runtime_error("Case 1: expected 0x64 bytes");
        // First record: 0x37
        if (w.buffer()[0] != 0x37)
            throw std::runtime_error("Case 1: expected 0x37");
        // Second record at 0x48: 0x31
        if (w.buffer()[0x48] != 0x31)
            throw std::runtime_error("Case 1: expected 0x31 at 0x48");
        // Third record at 0x5c: 0x02
        if (w.buffer()[0x5c] != 0x02)
            throw std::runtime_error("Case 1: expected 0x02 at 0x5c");
    }

    // ── Case 2: 0x30/0x11 only (gate: modelFlag0x84 bit7, thisPlus0x2f&0xf==4) ──
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = (1u << 7);  // bit 7 set
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.thisPlus0x2f = 0x4;           // & 0xf == 4 → uv==4 path
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.uniformBase = 0x3000;
        in.modelPlus0x1c = 0x301c;
        in.modelPlus0x20 = 0x1020;
        in.uv4FogEnableValue = 0x1234;
        in.vl = nullptr;
        Draw(in, w);
        // Should emit 0x30 + 0x11
        const uint8_t* buf = w.buffer();
        if (buf[0] != 0x30) throw std::runtime_error("Case 2: expected 0x30");
        if (rd16(buf, 0x2) != 1) throw std::runtime_error("Case 2: 0x30 [2]=1");
        if (rd32(buf, 0x4) != 0) throw std::runtime_error("Case 2: 0x30 [4]=0");
        // [8] = modelPlus0x1c = 0x301c
        if (rd32(buf, 0x8) != 0x301c) throw std::runtime_error("Case 2: 0x30 [8]");
        // [0xc] = uv4FogEnableValue = 0x1234
        if (rd32(buf, 0xc) != 0x1234) throw std::runtime_error("Case 2: 0x30 [0xc]");
        // 0x11 at offset 0x10
        if (buf[0x10] != 0x11) throw std::runtime_error("Case 2: expected 0x11");
        if (rd32(buf, 0x14) != 0) throw std::runtime_error("Case 2: 0x11 [4]=0");
        if (rd32(buf, 0x18) != 0) throw std::runtime_error("Case 2: 0x11 [8]=0");
        // [0xc] = modelPlus0x20 = 0x1020
        if (rd32(buf, 0x1c) != 0x1020) throw std::runtime_error("Case 2: 0x11 [0xc]");
    }

    // ── Case 3: 0x30 main path (thisPlus0x2f&0xf != 4) ───────────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = (1u << 7);
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.thisPlus0x2f = 0x2;           // & 0xf == 2 → main path
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.modelPlus0x1c = 0x301c;
        in.modelPlus0x20 = 0x1020;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        if (buf[0] != 0x30) throw std::runtime_error("Case 3: expected 0x30");
        // [8] = modelPlus0x1c = 0x301c
        if (rd32(buf, 0x8) != 0x301c) throw std::runtime_error("Case 3: 0x30 [8]");
        // [0xc] = 0x755e28 (main path, always)
        if (rd32(buf, 0xc) != 0x755e28u)
            throw std::runtime_error("Case 3: 0x30 [0xc]=0x755e28");
    }

    // ── Case 4: 0x13 colour (gate: +0x84 bit1, fogColour[0]!=1.0f) ──────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = (1u << 1);  // bit 1 set
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.fogColour[0] = 0.5f;    // != 1.0f
        in.fogColour[1] = 0.25f;
        in.fogColour[2] = 0.75f;
        in.fogColour[3] = 1.0f;
        in.fogColourData = 0x3000;
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.uniformBase = 0x3000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        if (buf[0] != 0x13) throw std::runtime_error("Case 4: expected 0x13");
        // P2V: uniformBase+0x14 = 0x3014
        if (rd32(buf, 0x14) != 0x3014) throw std::runtime_error("Case 4: 0x13 [0x14] P2V");
        // rgba: verify first float
        float r; std::memcpy(&r, buf + 0x4, 4);
        if (r != 0.5f) throw std::runtime_error("Case 4: 0x13 rgba[0]=0.5");
    }

    // ── Case 5: 0x1c white (all fogColour == 1.0f) ───────────────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = (1u << 1);
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.fogColour[0] = 1.0f;
        in.fogColour[1] = 1.0f;
        in.fogColour[2] = 1.0f;
        in.fogColour[3] = 1.0f;
        in.fogColourData = 0x3000;
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.uniformBase = 0x3000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        if (buf[0] != 0x1c) throw std::runtime_error("Case 5: expected 0x1c");
        if (rd16(buf, 0x2) != 1) throw std::runtime_error("Case 5: 0x1c [2]=1");
        // P2V: uniformBase+0x1c = 0x301c
        if (rd32(buf, 0x4) != 0x301c) throw std::runtime_error("Case 5: 0x1c [4] P2V");
        // data: fogColourData = 0x3000
        if (rd32(buf, 0x8) != 0x3000) throw std::runtime_error("Case 5: 0x1c [8]=data");
    }

    // ── Case 6: 0x0f two-pointer (bit19 path) ────────────────────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = (1u << 19);  // bit 19 set → 0x0f path
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.state2Plus0x3c = 0x403c;
        in.modelPlus0x50 = 0x5050;
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.uniformBase = 0x3000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        if (buf[0] != 0x0f) throw std::runtime_error("Case 6: expected 0x0f");
        if (rd32(buf, 0x4) != 0x403c) throw std::runtime_error("Case 6: 0x0f [4]");
        if (rd32(buf, 0x8) != 0x5050) throw std::runtime_error("Case 6: 0x0f [8]");
    }

    // ── Case 7: 0x38e940 path (gate: matFlag0xc bit21) ───────────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = (1u << 21);  // bit 21 set → 0x38e940 path
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.screenPlus0xc8 = 0x10c8;
        in.screenPlus0xcc = 0x10cc;
        in.screenPlus0xb8 = 0x10b8;
        in.modelPlus0x54 = 0x5054;
        in.modelPlus0x58 = 0x5058;
        in.modelPlus0x60 = 0x5060;
        in.vtable0x94Return = 0x6000;
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.uniformBase = 0x3000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        // 0x11 at offset 0
        if (buf[0] != 0x11) throw std::runtime_error("Case 7: expected 0x11");
        // 0x11 [4] = screenPlus0xc8 = 0x10c8
        if (rd32(buf, 0x4) != 0x10c8) throw std::runtime_error("Case 7: 0x11 [4]");
        // 0x11 [8] = screenPlus0xcc = 0x10cc
        if (rd32(buf, 0x8) != 0x10cc) throw std::runtime_error("Case 7: 0x11 [8]");
        // 0x11 [0xc] = modelPlus0x54 = 0x5054
        if (rd32(buf, 0xc) != 0x5054) throw std::runtime_error("Case 7: 0x11 [0xc]");
        // 0x1c at offset 0x10
        if (buf[0x10] != 0x1c) throw std::runtime_error("Case 7: expected 0x1c");
        // 0x1b at offset 0x1c
        if (buf[0x1c] != 0x1b) throw std::runtime_error("Case 7: expected 0x1b");
        // 0x1b [4] = modelPlus0x60 = 0x5060
        if (rd32(buf, 0x1c + 0x4) != 0x5060) throw std::runtime_error("Case 7: 0x1b [4]");
        // 0x1b [8] = vtable0x94Return = 0x6000
        if (rd32(buf, 0x1c + 0x8) != 0x6000) throw std::runtime_error("Case 7: 0x1b [8]");
    }

    // ── Case 8: 0x31 pos attr + 0x02 (gate: this+0x1b!=0) ────────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 1;       // pos attr enabled
        in.thisPlus0x5a = 1;
        in.thisPlus0x40 = 0x5000;
        in.thisPlus0x2c = 0;  // (this+0x2c&0xf)&3=0 → kTypeTablePos[0]=0x1406
        in.uvType = 0x37;          // this+0x37 (uv type)
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        // First record: unconditional 0x37 (0x48 bytes)
        if (buf[0] != 0x37) throw std::runtime_error("Case 8: expected 0x37 first");
        // pos 0x31 now at 0x48
        if (buf[0x48] != 0x31) throw std::runtime_error("Case 8: expected 0x31 at 0x48");
        if (rd16(buf, 0x4a) != 3) throw std::runtime_error("Case 8: 0x31 [2]=3");
        if (rd16(buf, 0x4c) != 0x1406) throw std::runtime_error("Case 8: 0x31 [4]=GL type");
        if (rd16(buf, 0x50) != 0x37) throw std::runtime_error("Case 8: 0x31 [8]=uvType");
        // P2V: entryBase+0x68 = 0x1068
        if (rd32(buf, 0x54) != 0x1068) throw std::runtime_error("Case 8: 0x31 [0xc] P2V");
        if (rd32(buf, 0x58) != 0x5000) throw std::runtime_error("Case 8: 0x31 [0x10]=posData");
        // 0x02 at offset 0x5c
        if (buf[0x5c] != 0x02) throw std::runtime_error("Case 8: expected 0x02");
        // 0x02 P2V: entryBase+0x68 = 0x1068
        if (rd32(buf, 0x5c + 0x4) != 0x1068) throw std::runtime_error("Case 8: 0x02 [4] P2V");
    }

    // ── Case 9: 0x33 fallback (gate: +0x88 bit1, normalData==0) ──────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = (1u << 1);  // bit 1 set
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.thisPlus0x44 = 0;      // 0 → 0x33 fallback
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        // First record: unconditional 0x37 (0x48 bytes); attrs shift +0x48.
        if (buf[0] != 0x37) throw std::runtime_error("Case 9: expected 0x37 first");
        // Fallback 0x31 (thisPlus0x1b==0) at offset 0x48
        if (buf[0x48] != 0x31) throw std::runtime_error("Case 9: expected 0x31");
        // 0x02 at offset 0x5c
        if (buf[0x5c] != 0x02) throw std::runtime_error("Case 9: expected 0x02");
        // 0x33 at offset 0x64
        if (buf[0x64] != 0x33) throw std::runtime_error("Case 9: expected 0x33");
        // 0x33 [4] = 1.0f
        if (rd32(buf, 0x64 + 0x4) != 0x3f800000u) throw std::runtime_error("Case 9: 0x33 [4]=1.0f");
        // P2V: entryBase+0x6c = 0x106c
        if (rd32(buf, 0x64 + 0x10) != 0x106c) throw std::runtime_error("Case 9: 0x33 [0x10] P2V");
        // 0x02 enable at 0x78: [4]=model+0x6c (fallback 0x33 → 0x02 per 0x38e612)
        if (buf[0x78] != 0x02) throw std::runtime_error("Case 9: expected 0x02 at 0x78");
        if (rd32(buf, 0x78 + 0x4) != 0x106c) throw std::runtime_error("Case 9: 0x02 [4]");
        // total: 0x37(0x48) + 0x31(0x14) + 0x02(8) + 0x33(0x14) + 0x02(8) = 0x80
        if (w.cursor() != 0x80) throw std::runtime_error("Case 9: expected 0x80 bytes");
    }

    // ── Case 10: 0x32 fallback (this+0x50==0, swFlag0x88 bit3 SET) ───────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = (1u << 3);  // bit3 SET → 0x32 emitted
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.thisPlus0x50 = 0;       // 0 → 0x32 fallback
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        // First record: unconditional 0x37 (0x48 bytes); attrs shift +0x48.
        if (buf[0] != 0x37) throw std::runtime_error("Case 10: expected 0x37 first");
        // Fallback 0x31 (thisPlus0x1b==0) at offset 0x48
        if (buf[0x48] != 0x31) throw std::runtime_error("Case 10: expected 0x31");
        // 0x02 at offset 0x5c
        if (buf[0x5c] != 0x02) throw std::runtime_error("Case 10: expected 0x02");
        // 0x32 at offset 0x64
        if (buf[0x64] != 0x32) throw std::runtime_error("Case 10: expected 0x32");
        // [4..0x10] = 1.0f x4
        for (uint32_t off : {0x64u + 0x4, 0x64u + 0x8, 0x64u + 0xc, 0x64u + 0x10}) {
            if (rd32(buf, off) != 0x3f800000u)
                throw std::runtime_error("Case 10: 0x32 [offset]=1.0f");
        }
        // P2V: entryBase+0x74 = 0x1074
        if (rd32(buf, 0x64 + 0x14) != 0x1074) throw std::runtime_error("Case 10: 0x32 [0x14] P2V");
    }

    // ── Case 10a: normal attr main path, this+0x2d&0xf=5 (flag=1) ────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = (1u << 1);   // bit1 only → normal attr, no 0x32
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 1;       // main variant (this+0x2d flag path)
        in.thisPlus0x5a = 1;
        in.thisPlus0x44 = 0x6000;    // != 0 → main path
        in.thisPlus0x2d = 5;         // &0xf=5 != 4 → flag=1
        in.thisPlus0x38 = 3;         // uvType
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        // 0x37(0x48) + 0x31(pos,0x14) + 0x02(0x8) + 0x31(normal,0x14) + 0x02(0x8) = 0x80
        if (w.cursor() != 0x80) throw std::runtime_error("Case 10a: expected 0x80 bytes");
        // Normal 0x31 at offset 0x64
        if (buf[0x64] != 0x31) throw std::runtime_error("Case 10a: expected 0x31 at 0x64");
        // [rec+6] = 1 (flag)
        if (rd16(buf, 0x64 + 0x6) != 1) throw std::runtime_error("Case 10a: [rec+6]=1");
        // [rec+8] = this+0x38 = 3
        if (rd16(buf, 0x64 + 0x8) != 3) throw std::runtime_error("Case 10a: [rec+8]=3");
        // [rec+0x10] = this+0x44 = 0x6000
        if (rd32(buf, 0x64 + 0x10) != 0x6000) throw std::runtime_error("Case 10a: [rec+0x10]");
        // [rec+2] = 2 (components); [rec+4] = kTypeTablePos[5&3=1] = 0x8d61
        if (rd16(buf, 0x64 + 0x2) != 2) throw std::runtime_error("Case 10a: [rec+2]=2");
        if (rd16(buf, 0x64 + 0x4) != 0x8d61) throw std::runtime_error("Case 10a: [rec+4] type");
        // 0x02 enable at offset 0x78
        if (buf[0x78] != 0x02) throw std::runtime_error("Case 10a: 0x02 at 0x78");
    }

    // ── Case 10b: colour attr main path, this+0x2e&0xf=7 (flag=1) ────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 1;       // main variant (this+0x2e flag path)
        in.thisPlus0x5a = 1;
        in.thisPlus0x50 = 0x8000;    // != 0 → main path
        in.thisPlus0x2e = 7;         // &0xf=7 != 4 → flag=1
        in.thisPlus0x39 = 2;         // uvType
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        // 0x37(0x48) + 0x31(pos,0x14) + 0x02(0x8) + 0x31(colour,0x14) + 0x02(0x8) = 0x80
        if (w.cursor() != 0x80) throw std::runtime_error("Case 10b: expected 0x80 bytes");
        // Colour 0x31 at offset 0x64
        if (buf[0x64] != 0x31) throw std::runtime_error("Case 10b: expected 0x31 at 0x64");
        // [rec+6] = 1 (flag)
        if (rd16(buf, 0x64 + 0x6) != 1) throw std::runtime_error("Case 10b: [rec+6]=1");
        // [rec+8] = this+0x39 = 2
        if (rd16(buf, 0x64 + 0x8) != 2) throw std::runtime_error("Case 10b: [rec+8]=2");
        // [rec+0x10] = this+0x50 = 0x8000
        if (rd32(buf, 0x64 + 0x10) != 0x8000) throw std::runtime_error("Case 10b: [rec+0x10]");
        // [rec+2] = 4 (components); [rec+4] = kTypeTableColour[7&3=3] = 0x1404
        if (rd16(buf, 0x64 + 0x2) != 4) throw std::runtime_error("Case 10b: [rec+2]=4");
        if (rd16(buf, 0x64 + 0x4) != 0x1404) throw std::runtime_error("Case 10b: [rec+4] type");
        // 0x02 enable at offset 0x78
        if (buf[0x78] != 0x02) throw std::runtime_error("Case 10b: 0x02 at 0x78");
    }

    // ── Case 10c: normal attr main path, this+0x2d&0xf=4 (flag=0) ────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = (1u << 1);   // bit1 only → normal attr, no 0x32
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 1;       // main variant (this+0x2d flag path)
        in.thisPlus0x5a = 1;
        in.thisPlus0x44 = 0x6000;    // != 0 → main path
        in.thisPlus0x2d = 4;         // &0xf=4 → flag=0
        in.thisPlus0x38 = 3;
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        if (w.cursor() != 0x80) throw std::runtime_error("Case 10c: expected 0x80 bytes");
        // [rec+6] = 0 (flag)
        if (rd16(buf, 0x64 + 0x6) != 0) throw std::runtime_error("Case 10c: [rec+6]=0");
        // [rec+4] = kTypeTablePos[4&3=0] = 0x1406
        if (rd16(buf, 0x64 + 0x4) != 0x1406) throw std::runtime_error("Case 10c: [rec+4] type");
    }

    // ── Case 11: 0x34 uv-default (gate: +0x88 bit2) ──────────────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = (1u << 2);  // bit 2 set
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        const uint8_t* buf = w.buffer();
        // First record: unconditional 0x37 (0x48 bytes); attrs shift +0x48.
        if (buf[0] != 0x37) throw std::runtime_error("Case 11: expected 0x37 first");
        // Fallback 0x31 (thisPlus0x1b==0) at offset 0x48
        if (buf[0x48] != 0x31) throw std::runtime_error("Case 11: expected 0x31");
        // 0x02 at offset 0x5c
        if (buf[0x5c] != 0x02) throw std::runtime_error("Case 11: expected 0x02");
        // 0x34 at offset 0x64
        if (buf[0x64] != 0x34) throw std::runtime_error("Case 11: expected 0x34");
        if (rd32(buf, 0x64 + 0x4) != 0) throw std::runtime_error("Case 11: 0x34 [4]=0");
        if (rd32(buf, 0x64 + 0x8) != 0) throw std::runtime_error("Case 11: 0x34 [8]=0");
        // P2V: entryBase+0x70 = 0x1070
        if (rd32(buf, 0x64 + 0xc) != 0x1070) throw std::runtime_error("Case 11: 0x34 [0xc] P2V");
        // 0x03 companion at 0x74: [0]=3 [4]=model+0x70 (no 0x02 follows 0x34)
        if (buf[0x74] != 0x03) throw std::runtime_error("Case 11: expected 0x03 at 0x74");
        if (rd32(buf, 0x74 + 0x4) != 0x1070) throw std::runtime_error("Case 11: 0x03 [4]");
        // total: 0x37(0x48) + 0x31(0x14) + 0x02(8) + 0x34(0x10) + 0x03(8) = 0x7c
        if (w.cursor() != 0x7c) throw std::runtime_error("Case 11: expected 0x7c bytes");
    }


    // ── Case 12: Fog-only gate passes, hook called, continues to body ────
    {
        LegacyDrawPacketWriter w;
        gfx::DrawInputs in;
        in.thisPlus0xd9 = 0;           // fog-only gate enabled
        in.statePlus0x184 = 1;         // non-zero
        in.indexBuffer = 0xBEEF;       // non-zero
        in.drawBind20Plus0xc = 1.0f;   // gate passes
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        in.fogOnly = reinterpret_cast<void*>(&s_fogHook);
        s_fogOnlyCalls = 0;
        gfx::Draw(in, w);
        if (s_fogOnlyCalls != 1)
            throw std::runtime_error("Case 12: fogOnly hook not called");
        if (s_lastFogUB != 0x3000)
            throw std::runtime_error("Case 12: fogOnly uniformBase wrong");
    }

    // ── Case 13: Fog-only gate fails (drawBind20Plus0xc != 1.0f) ─────────
    {
        LegacyDrawPacketWriter w;
        gfx::DrawInputs in;
        in.thisPlus0xd9 = 0;
        in.statePlus0x184 = 1;
        in.indexBuffer = 0xBEEF;
        in.drawBind20Plus0xc = 0.5f;   // gate fails
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        in.fogOnly = reinterpret_cast<void*>(&s_fogHook);
        s_fogOnlyCalls = 0;
        gfx::Draw(in, w);
        if (s_fogOnlyCalls != 0)
            throw std::runtime_error("Case 13: fogOnly hook should NOT be called");
    }

    // ── Case 14: DrawBind path (vtableReturn != 0), hook called with r1 ──
    {
        LegacyDrawPacketWriter w;
        gfx::DrawInputs in;
        in.thisPlus0xd9 = 1;           // skip fog-only gate
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        in.drawBindPlus0x30 = 0xAAAA;  // non-zero (needed for the path)
        in.drawBindVtableReturn = 1;   // vtable[0xe0/4] returns non-zero
        in.drawBindPlus0x2c = 0x2000;
        in.entryPlus0x8c = 0x1000;
        in.entryPlus0x90 = 4;
        // r1 = (0x2000 - 0x1000) >> 4 = 0x1000 >> 4 = 0x100
        in.drawBindHook = reinterpret_cast<void*>(&s_dbHook);
        s_drawBindCalls = 0;
        gfx::Draw(in, w);
        if (s_drawBindCalls != 1)
            throw std::runtime_error("Case 14: drawBindHook not called");
        if (s_lastDBEntry != 0x100)
            throw std::runtime_error("Case 14: r1 wrong (expected 0x100)");
    }

    // ── Case 14b: DrawBind gate fails (vtableReturn == 0), hook NOT called ─
    {
        LegacyDrawPacketWriter w;
        gfx::DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        in.drawBindPlus0x30 = 0xAAAA;
        in.drawBindVtableReturn = 0;   // vtable[0xe0/4] returns 0
        in.drawBindPlus0x2c = 0x2000;
        in.entryPlus0x8c = 0x1000;
        in.entryPlus0x90 = 4;
        in.drawBindHook = reinterpret_cast<void*>(&s_dbHook);
        s_drawBindCalls = 0;
        gfx::Draw(in, w);
        if (s_drawBindCalls != 0)
            throw std::runtime_error("Case 14b: drawBindHook should NOT be called");
    }

    // ── Case 15: Default-shader path (drawBindPlus0x30 == 0), hook called ─
    {
        LegacyDrawPacketWriter w;
        gfx::DrawInputs in;
        in.thisPlus0xd9 = 1;           // skip fog-only gate
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;
        in.thisPlus0x5a = 1;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        in.drawBindPlus0x30 = 0;       // zero → default-shader path
        in.defaultShaderHook = reinterpret_cast<void*>(&s_dsHook);
        s_defaultShaderCalls = 0;
        gfx::Draw(in, w);
        if (s_defaultShaderCalls != 1)
            throw std::runtime_error("Case 15: defaultShaderHook not called");
        if (s_lastShaderPtr != 0x755e50)
            throw std::runtime_error("Case 15: default shader ptr wrong");
    }

    // ── Case 16: full fallback variant — pos + normal + uv + colour ──────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = (1u << 1) | (1u << 3);  // normal + colour gates
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;       // fallback variant
        in.thisPlus0x5a = 1;
        in.thisPlus0x44 = 0x6000;  // normal main (this+0x44 != 0)
        in.thisPlus0x54 = 0x6400;  // uv main (this+0x54 != 0)
        in.thisPlus0x50 = 0x6800;  // colour main (this+0x50 != 0)
        in.thisPlus0xb0 = 0x5000;  // fallback data base
        in.thisPlus0x34 = 0xfc;   // &0xfc = 0xfc → normal data 0x50fc
        in.thisPlus0x36 = 0x24;   // &0xfc = 0x24 → uv data 0x5024
        in.thisPlus0x35 = 0x08;   // &0xfc = 0x08 → colour data 0x5008
        in.thisPlus0xd4 = 0x07;    // [8] field
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        // 0x37(0x48) + pos(0x14)+0x02(8) + normal(0x14)+0x02(8)
        // + uv(0x14)+0x02(8) + colour(0x14)+0x02(8) = 0xb8
        if (w.cursor() != 0xb8) throw std::runtime_error("Case 16: expected 0xb8 bytes");
        const uint8_t* buf = w.buffer();
        // pos @0x48: [4]=0x1406 [6]=sp8=0 [8]=this+0xd4 [0x10]=this+0xb0
        if (rd16(buf, 0x48 + 0x4) != 0x1406) throw std::runtime_error("Case 16: pos [4]");
        if (rd16(buf, 0x48 + 0x6) != 0) throw std::runtime_error("Case 16: pos [6]=sp8");
        if (rd16(buf, 0x48 + 0x8) != 0x07) throw std::runtime_error("Case 16: pos [8]");
        if (rd32(buf, 0x48 + 0x10) != 0x5000) throw std::runtime_error("Case 16: pos [0x10]");
        // normal @0x64: [2]=3 [4]=0x1406 [0xc]=model+0x6c [0x10]=0x5000+0xfc
        if (buf[0x64] != 0x31) throw std::runtime_error("Case 16: normal opcode");
        if (rd16(buf, 0x64 + 0x2) != 3) throw std::runtime_error("Case 16: normal [2]");
        if (rd16(buf, 0x64 + 0x4) != 0x1406) throw std::runtime_error("Case 16: normal [4]");
        if (rd32(buf, 0x64 + 0xc) != 0x106c) throw std::runtime_error("Case 16: normal [0xc]");
        if (rd32(buf, 0x64 + 0x10) != 0x50fc) throw std::runtime_error("Case 16: normal [0x10]");
        // uv @0x80: [2]=2 [4]=0x1406 [0xc]=model+0x70 [0x10]=0x5000+0x24
        if (buf[0x80] != 0x31) throw std::runtime_error("Case 16: uv opcode");
        if (rd16(buf, 0x80 + 0x2) != 2) throw std::runtime_error("Case 16: uv [2]");
        if (rd32(buf, 0x80 + 0xc) != 0x1070) throw std::runtime_error("Case 16: uv [0xc]");
        if (rd32(buf, 0x80 + 0x10) != 0x5024) throw std::runtime_error("Case 16: uv [0x10]");
        // colour @0x9c: [2]=4 [4]=0x1401 [6]=1 [0xc]=model+0x74 [0x10]=0x5000+0x08
        if (buf[0x9c] != 0x31) throw std::runtime_error("Case 16: colour opcode");
        if (rd16(buf, 0x9c + 0x2) != 4) throw std::runtime_error("Case 16: colour [2]");
        if (rd16(buf, 0x9c + 0x4) != 0x1401) throw std::runtime_error("Case 16: colour [4]");
        if (rd16(buf, 0x9c + 0x6) != 1) throw std::runtime_error("Case 16: colour [6]=1");
        if (rd32(buf, 0x9c + 0xc) != 0x1074) throw std::runtime_error("Case 16: colour [0xc]");
        if (rd32(buf, 0x9c + 0x10) != 0x5008) throw std::runtime_error("Case 16: colour [0x10]");
    }

    // ── Case 17: fog path + fallback variant → pos [6]=sp8=1 ─────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 0;           // fog-only gate
        in.statePlus0x184 = 1;
        in.indexBuffer = 0xBEEF;
        in.drawBind20Plus0xc = 1.0f;   // gate passes → sp8=1
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = 0;
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 0;           // fallback variant
        in.thisPlus0x5a = 1;
        in.entryBase = 0x1000;
        in.uniformBase = 0x3000;
        Draw(in, w);
        // pos fallback @0: [6]=sp8=1 (the fallback pos field that mirrors sp8)
        const uint8_t* buf = w.buffer();
        // First record: unconditional 0x37 (0x48 bytes); pos 0x31 shifts to 0x48.
        if (buf[0] != 0x37) throw std::runtime_error("Case 17: expected 0x37 first");
        if (buf[0x48] != 0x31) throw std::runtime_error("Case 17: pos 0x31 at 0x48");
        if (rd16(buf, 0x48 + 0x6) != 1) throw std::runtime_error("Case 17: pos [6]=sp8=1");
        if (w.cursor() != 0x64) throw std::runtime_error("Case 17: expected 0x64 bytes");
    }

    // ── Case 18: main variant 0x33/0x34 + 0x03 companions ────────────────
    {
        LegacyDrawPacketWriter w;
        DrawInputs in;
        in.thisPlus0xd9 = 1;
        in.modelFlag0x84 = 0;
        in.swFlag0x88 = (1u << 1) | (1u << 2);  // normal + uv gates
        in.matFlag0xc = 0;
        in.thisPlus0x1a = 0;
        in.thisPlus0x1b = 1;       // main variant
        in.thisPlus0x5a = 1;
        in.thisPlus0x44 = 0;       // 0 → 0x33
        in.thisPlus0x54 = 0;       // 0 → 0x34
        in.entryBase = 0x1000;
        in.matBase = 0x2000;
        in.vl = nullptr;
        Draw(in, w);
        // 0x37(0x48) + pos(0x14)+0x02(8) + 0x33(0x14)+0x03(8) + 0x34(0x10)+0x03(8) = 0x98
        if (w.cursor() != 0x98) throw std::runtime_error("Case 18: expected 0x98 bytes");
        const uint8_t* buf = w.buffer();
        // 0x33 @0x64: [4]=1.0f [0x10]=model+0x6c; no 0x02 follows
        if (buf[0x64] != 0x33) throw std::runtime_error("Case 18: 0x33 opcode");
        if (rd32(buf, 0x64 + 0x4) != 0x3f800000u) throw std::runtime_error("Case 18: 0x33 [4]");
        if (rd32(buf, 0x64 + 0x10) != 0x106c) throw std::runtime_error("Case 18: 0x33 [0x10]");
        // 0x03 @0x78: [4]=model+0x6c
        if (buf[0x78] != 0x03) throw std::runtime_error("Case 18: 0x03 after 0x33");
        if (rd32(buf, 0x78 + 0x4) != 0x106c) throw std::runtime_error("Case 18: 0x03 [4]");
        // 0x34 @0x80: [4]=0 [8]=0 [0xc]=model+0x70
        if (buf[0x80] != 0x34) throw std::runtime_error("Case 18: 0x34 opcode");
        if (rd32(buf, 0x80 + 0xc) != 0x1070) throw std::runtime_error("Case 18: 0x34 [0xc]");
        // 0x03 @0x90: [4]=model+0x70
        if (buf[0x90] != 0x03) throw std::runtime_error("Case 18: 0x03 after 0x34");
        if (rd32(buf, 0x90 + 0x4) != 0x1070) throw std::runtime_error("Case 18: 0x03 [4]");
    }

    printf("[PASS] Draw producer: 26 cases (entry-gate, normal body, alternate paths, fog-sp8, main/fallback variants, 0x03 companions)\n");


}

// ── Test: the live DrawPacketExecutor dispatches the Draw producer's
//    attribute-default (0x32-0x34) + draw (0x35) + VAP (0x31) opcodes to the
//    sink by-value (the compatibility contract the GLRenderer backend fulfills).
static void test_attrib_dispatch_compatibility() {
    DrawPacketWriter w;
    // 0x31 VertexAttribPointer: index=2, size=3, type=GL_FLOAT(0x1406), stride=0, offset=12.
    w.addVertexAttribPointer(2, 3, 0x1406, 0, 12);
    // 0x32 VertexAttrib4f: loc=5, (0.9, 0.1, 0.2, 1.0).
    w.addVertexAttrib4f(5, 0.9f, 0.1f, 0.2f, 1.0f);
    // 0x33 VertexAttrib3f: loc=6, (1.0, 0.0, 0.0).
    w.addVertexAttrib3f(6, 1.0f, 0.0f, 0.0f);
    // 0x34 VertexAttrib2f: loc=7, (0.5, 0.25).
    w.addVertexAttrib2f(7, 0.5f, 0.25f);
    // 0x35 DrawElements: mode=GL_TRIANGLES(4), count=36, type=GL_UNSIGNED_SHORT(0x1403), offset=0.
    w.addDrawElements(4, 36, 0x1403, 0);
    w.addEndOfFrame();

    RecordingSink sink;
    DrawPacketExecutor exec;
    size_t records = exec.execPackets(w, sink);
    if (records != 6) throw std::runtime_error("attrib compat: expected 6 records");
    if (sink.vertexAttribPointerN != 1) throw std::runtime_error("attrib compat: 0x31 not dispatched");
    if (sink.vertexAttrib4fN != 1) throw std::runtime_error("attrib compat: 0x32 not dispatched");
    if (sink.vertexAttrib3fN != 1) throw std::runtime_error("attrib compat: 0x33 not dispatched");
    if (sink.vertexAttrib2fN != 1) throw std::runtime_error("attrib compat: 0x34 not dispatched");
    if (sink.drawElementsN != 1) throw std::runtime_error("attrib compat: 0x35 not dispatched");
    // 0x31 arg spot-checks (the offsetBytes must decode as a 4-byte value, not a
    // kPtrSize pointer — the pre-fix ptr(16) read 4 bytes past the payload).
    if (sink.lastVAPtrIndex != 2 || sink.lastVAPtrSize != 3 || sink.lastVAPtrStride != 0 ||
        sink.lastVAPtrOffset != 12)
        throw std::runtime_error("attrib compat: 0x31 payload decode wrong");
    // 0x32 arg spot-checks (the by-value loc + floats).
    if (sink.lastVA4fLoc != 5 || sink.lastVA4fX != 0.9f || sink.lastVA4fY != 0.1f ||
        sink.lastVA4fZ != 0.2f || sink.lastVA4fW != 1.0f)
        throw std::runtime_error("attrib compat: 0x32 payload decode wrong");
    if (sink.lastVA3fX != 1.0f) throw std::runtime_error("attrib compat: 0x33 payload decode wrong");
    if (sink.lastVA2fX != 0.5f || sink.lastVA2fY != 0.25f)
        throw std::runtime_error("attrib compat: 0x34 payload decode wrong");
    printf("[PASS] Live executor dispatches 0x31-0x35 by-value to the sink (VAP offset + attrib-default loc/floats + DrawElements) — the GLRenderer backend contract\n");
}

// ── Test: flat-quad run coalescing (perf lane) is invisible to the rasteriser ──
// QuadTextEmitter::emitQuad used to write 10 records per quad. DrawPacketWriter::addFlatQuad now holds a run of
// identical-state quads back and writes ONE buffer upload + ONE draw. The test replays the legacy per-quad record
// sequence and the coalesced one through a state-tracking sink and compares, quad by quad, the full GL state
// snapshot at draw time (program, colour, blend state, resolution uniform, attribute layout, buffer name) and the
// six vertices each quad draws — plus the order of unrelated records interleaved between quads.
namespace {
struct QuadSnapSink : public DrawCommandSink {
    struct Snap {
        uint32_t program = 0, buffer = 0;
        float color[4] = {0, 0, 0, 0};
        float res[2] = {0, 0};
        bool blend = false;
        uint32_t sfactor = 0, dfactor = 0;
        int attr0Size = 0, attr0Stride = 0, attr0Off = 0;
        float v[12] = {0};
        int other = -1;   // >= 0: an unrelated record (Uniform1i value), v unused
        bool operator==(const Snap& o) const {
            return program == o.program && buffer == o.buffer && blend == o.blend && sfactor == o.sfactor &&
                   dfactor == o.dfactor && attr0Size == o.attr0Size && attr0Stride == o.attr0Stride &&
                   attr0Off == o.attr0Off && other == o.other &&
                   std::memcmp(color, o.color, sizeof color) == 0 && std::memcmp(res, o.res, sizeof res) == 0 &&
                   std::memcmp(v, o.v, sizeof v) == 0;
        }
    };
    std::vector<Snap> seen;
    int draws = 0, bufferDatas = 0;
    uint32_t curProgram = 0, curBuffer = 0;
    float color[4] = {0, 0, 0, 0}, res[2] = {0, 0};
    bool blend = false;
    uint32_t sfactor = 0, dfactor = 0;
    int a0Size = 0, a0Stride = 0, a0Off = 0;
    std::map<uint32_t, std::vector<float>> bufData;
    void onUseProgram(uint32_t p) override { curProgram = p; }
    void onBindBuffer(uint32_t, uint32_t b) override { curBuffer = b; }
    void onBufferData(uint32_t, size_t size, const void* d, uint32_t) override {
        ++bufferDatas;
        auto& v = bufData[curBuffer];
        v.resize(size / sizeof(float));
        std::memcpy(v.data(), d, size);
    }
    void onUniform4f(int32_t, float r, float g, float b, float a) override { color[0] = r; color[1] = g; color[2] = b; color[3] = a; }
    void onUniform2f(int32_t, float x, float y) override { res[0] = x; res[1] = y; }
    void onEnable(uint32_t cap) override { if (cap == 0x0BE2u) blend = true; }
    void onDisable(uint32_t cap) override { if (cap == 0x0BE2u) blend = false; }
    void onBlendFunc(uint32_t s, uint32_t d) override { sfactor = s; dfactor = d; }
    void onVertexAttribPointer(uint32_t idx, int32_t size, uint32_t, int32_t stride, int32_t off) override {
        if (idx == 0) { a0Size = size; a0Stride = stride; a0Off = off; }
    }
    void onUniform1i(int32_t, int32_t v) override { Snap s; s.other = v; seen.push_back(s); }
    void onDrawArrays(uint32_t, int32_t first, uint32_t count) override {
        ++draws;
        const auto& v = bufData[curBuffer];
        for (uint32_t q = 0; q + 6 <= count; q += 6) {
            Snap s;
            s.program = curProgram; s.buffer = curBuffer;
            std::memcpy(s.color, color, sizeof color); std::memcpy(s.res, res, sizeof res);
            s.blend = blend; s.sfactor = sfactor; s.dfactor = dfactor;
            s.attr0Size = a0Size; s.attr0Stride = a0Stride; s.attr0Off = a0Off;
            const size_t base = static_cast<size_t>(first + q) * 2;
            if (base + 12 > v.size()) throw std::runtime_error("coalesce: draw reads past the uploaded vertices");
            std::memcpy(s.v, v.data() + base, sizeof s.v);
            seen.push_back(s);
        }
    }
};
}  // namespace

static void test_flat_quad_coalescing() {
    struct Emitter {  // the QuadTextEmitter latch
        DrawPacketWriter& w; uint32_t vbo, program; int32_t uRes, uColor; int width, height;
        bool programBound = false; bool coalesce;
        void quad(float x, float y, float qw, float qh, float r, float g, float b, float a) {
            float verts[] = { x, y + qh, x + qw, y + qh, x + qw, y, x, y + qh, x + qw, y, x, y };
            if (coalesce) {
                w.addFlatQuad(vbo, program, uRes, uColor, width, height, !programBound, verts, r, g, b, a);
                programBound = true;
                return;
            }
            // the legacy per-quad sequence (QuadTextEmitter::emitQuad before the perf lane)
            w.addBindBuffer(0x8892u, vbo);
            w.addBufferData(0x8892u, sizeof(verts), verts, 0x88E8u);
            w.addUseProgram(program);
            w.addEnableVertexAttribArray(0);
            w.addVertexAttribPointer(0, 2, 0x1406u, 8, 0);
            w.addEnableVertexAttribArray(1);
            w.addVertexAttribPointer(1, 2, 0x1406u, 8, 8);
            if (!programBound) {
                if (uRes >= 0) w.addUniform2f(uRes, (float)width, (float)height);
                w.addEnable(0x0BE2u);
                w.addBlendFunc(0x0302u, 0x0303u);
                programBound = true;
            }
            if (uColor >= 0) w.addUniform4f(uColor, r, g, b, a);
            w.addDrawArrays(0x0004u, 0, 6);
        }
    };
    static const float palette[4][4] = {{1, 1, 1, 1}, {0.2f, 0.4f, 0.6f, 1}, {1, 0, 0, 0.5f}, {0, 0, 0, 1}};
    unsigned seed = 12345u;
    auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) & 0xFFFFu; };

    DrawPacketWriter legacy, fast;
    Emitter el{legacy, 3, 5, 1, 2, 1280, 720, false, false};
    Emitter ef{fast, 3, 5, 1, 2, 1280, 720, false, true};
    int quads = 0, others = 0;
    for (int i = 0; i < 3000; ++i) {
        const unsigned op = rnd() % 100;
        if (op < 80) {                    // a quad, mostly the same few colours so runs form
            const float* c = palette[rnd() % 4];
            const float x = (float)(rnd() % 1280), y = (float)(rnd() % 720);
            const float qw = 1.0f + (float)(rnd() % 40), qh = 1.0f + (float)(rnd() % 40);
            el.quad(x, y, qw, qh, c[0], c[1], c[2], c[3]);
            ef.quad(x, y, qw, qh, c[0], c[1], c[2], c[3]);
            ++quads;
        } else if (op < 88) {             // an unrelated record between quads
            legacy.addUniform1i(77, i); fast.addUniform1i(77, i);
            ++others;
        } else if (op < 94) {             // the emitter latch is cleared (a textured draw ran in between)
            el.programBound = false; ef.programBound = false;
        } else {                          // a run of identical quads (text glyph pixels)
            const float* c = palette[rnd() % 4];
            for (int k = 0; k < 12; ++k) {
                el.quad(10.0f + k, 20.0f, 1, 1, c[0], c[1], c[2], c[3]);
                ef.quad(10.0f + k, 20.0f, 1, 1, c[0], c[1], c[2], c[3]);
                ++quads;
            }
        }
    }
    legacy.addEndOfFrame(); fast.addEndOfFrame();
    QuadSnapSink sa, sb;
    DrawPacketExecutor ea, eb;
    ea.execPackets(legacy, sa);
    eb.execPackets(fast, sb);
    if (sa.seen.size() != sb.seen.size())
        throw std::runtime_error("coalesce: expanded draw count differs");
    for (size_t i = 0; i < sa.seen.size(); ++i)
        if (!(sa.seen[i] == sb.seen[i]))
            throw std::runtime_error("coalesce: GL state/vertices differ at expanded quad " + std::to_string(i));
    if (sa.draws != quads) throw std::runtime_error("coalesce: legacy stream should be one draw per quad");
    if (sb.draws >= sa.draws / 2) throw std::runtime_error("coalesce: draw calls were not reduced");
    // the flush also happens through the const accessors (a writer read before addEndOfFrame)
    DrawPacketWriter partial;
    const float zero12[12] = {0};
    partial.addFlatQuad(1, 2, 0, 1, 10, 10, true, zero12, 1, 1, 1, 1);
    if (partial.size() == 0) throw std::runtime_error("coalesce: size() must flush the pending run");
    printf("[PASS] Flat-quad coalescing: %d quads + %d unrelated records, %d draws -> %d, identical per-quad GL state and vertices\n",
           quads, others, sa.draws, sb.draws);
}

// ── Test: addTexImage2DOwned hands the pixel buffer to the arena without a copy ──
// The producer's vector is moved into the writer (the original's SetResident policy: the CPU image is released once
// it is on its way to the GPU); the executor must hand the very same pixels to the sink, and the returned pointer is
// the key a pending-upload completion uses.
static void test_tex_image_owned() {
    struct PixSink : public DrawCommandSink {
        const void* seen = nullptr;
        int seenW = 0, seenH = 0;
        std::vector<uint8_t> copy;
        void onTexImage2D(uint32_t, int32_t, uint32_t, int32_t w, int32_t h, int32_t, uint32_t, uint32_t,
                          const void* px) override {
            seen = px; seenW = w; seenH = h;
            copy.assign(static_cast<const uint8_t*>(px), static_cast<const uint8_t*>(px) + w * h * 3);
        }
    };
    std::vector<uint8_t> big(16 * 8 * 3);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>(i * 7 + 3);
    const std::vector<uint8_t> expect = big;
    const void* dataBefore = big.data();
    DrawPacketWriter w;
    const void* key = w.addTexImage2DOwned(0x0DE1, 0, 0x1907, 16, 8, 0, 0x1907, 0x1401, std::move(big));
    if (key != dataBefore) throw std::runtime_error("owned: the arena must keep the producer's heap block (no copy)");
    if (!big.empty()) throw std::runtime_error("owned: the producer's vector must be emptied by the hand-over");
    w.addEndOfFrame();
    PixSink sink;
    DrawPacketExecutor exec;
    exec.execPackets(w, sink);
    if (sink.seen != key) throw std::runtime_error("owned: the sink must receive the returned key pointer");
    if (sink.seenW != 16 || sink.seenH != 8 || sink.copy != expect)
        throw std::runtime_error("owned: pixels or dimensions differ");
    // an empty vector records a null pixel pointer (glTexImage2D then allocates storage only)
    DrawPacketWriter w2;
    const void* none = w2.addTexImage2DOwned(0x0DE1, 0, 0x1908, 4, 4, 0, 0x1908, 0x1401, std::vector<uint8_t>());
    if (none != nullptr) throw std::runtime_error("owned: empty hand-over must return null");
    printf("[PASS] addTexImage2DOwned: no copy, producer vector released, sink sees the same pixels\n");
}

int main() {
    printf("=== Draw Pipeline Tests (BLOCK_J J17/J18) ===\n\n");
    test_scene_pass_program_state(); printf("\n");
    test_opcode_table();        printf("\n");
    test_frame_round_trip();    printf("\n");
    test_exec_frame_boundary(); printf("\n");
    test_render_thread_consumption();
    test_submit_frame_waits_for_replay(); printf("\n");
    test_job_pool_producers();  printf("\n");
    test_fbo_init_sequence();   printf("\n");
    test_legacy_ring_writer();  printf("\n");
    test_draw_tail();           printf("\n");
    test_draw_producer();       printf("\n");
    test_attrib_dispatch_compatibility(); printf("\n");
    test_flat_quad_coalescing(); printf("\n");
    test_tex_image_owned(); printf("\n");
    printf("=== All draw pipeline tests passed ===\n");
    return 0;
}
