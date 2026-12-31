// gfx_wall_render_test.cpp — Tests for the byte-exact wall (barrier) model-draw
// emitter (src/graphics/wall_render.h): the port of the original's
// trRilRendWall2 @ 0x206b0c.
//
// The emitter is a pure CPU-side walk: it hops the wall-model table (from the
// SightTable wall type), iterates the rail chain, applies the near-cull + the
// wall-display-limit fade, computes each segment's orientation + position,
// looks up the wall model in the Oki-model directory, applies the bound cull,
// and appends an 84-byte DALModelCommand. The GL-consumer (DALModelAdd /
// modelCommandList) is already locked by gfx_model_cmd_test; here we lock the
// EMITTER's decisions (table hop, cull gates, alpha, orientation/position,
// model lookup, flags) against the decompile + ARM disassembly.
//
// The bounded WALL2 integration test locks the dispatcher -> queue -> emitter
// seam: trRilRendSight appends a WALL2 SightDispatch, the test reads it back,
// materializes the contiguous rail span, and drives trRilRendWall2. The live
// rend_map consumer is intentionally NOT wired (the SubRailTable high half is
// opaque; a guessed consumer would fabricate render flags).
//
// The Oki-model directory (the `datTag` seam) is an 8-byte-stride array of
// DAT_HEAD pointers (the original's 32-bit layout). A C `const void*` array
// only matches that stride on x64 (4-byte slots on armhf), so the fixtures
// build explicit 8-byte-slot byte buffers (DatDirectory) on every host width
// and pass the buffer as the `datTag` (the emitter reinterprets
// `datTag + modelID*8` and reads the slot at the byte offset).

#include "../src/graphics/wall_render.h"
#include "../src/graphics/sight_render.h"
#include "../src/graphics/model_cmd.h"
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <stdexcept>
#include <vector>

using namespace dgf::gfx;

static void check(bool cond, const char* fmt, ...) {
    if (!cond) {
        char buf[256];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        throw std::runtime_error(buf);
    }
}

static ALMatrix44 identity44() {
    ALMatrix44 m{};
    m.m[0][0] = m.m[1][1] = m.m[2][2] = m.m[3][3] = 1.0f;
    return m;
}

// The Oki-model directory fixture: 8-byte slots, host-width pointer payload
// (the emitter reads a host `const void*` at byte offset modelID*8).
struct DatDirectory {
    uint8_t slots[64 * 8] = {};
    void set(int idx, uintptr_t v) {
        std::memset(slots + 8 * idx, 0, 8);
        *reinterpret_cast<void**>(slots + 8 * idx) =
            reinterpret_cast<void*>(v);
    }
    const uint8_t* base() const { return slots; }
};

// A WallRenderState built fresh inline (NOT via buildWallRenderState, which
// requires a live session and leaves the data tables null/0). The test supplies
// real tables + a wallDispLimit + an identity view so the emitter's decisions
// are observable. `datTag` is the Oki-model directory (the DatDirectory base).
static WallRenderState testState(const int16_t* wallTbl, int wallMax,
                                 const int32_t* asmTbl, const uint8_t* datTag,
                                 float wallDispLimit, int viewType = 0) {
    WallRenderState st{};
    st.baseVector[0] = st.baseVector[1] = st.baseVector[2] = 0.0f;
    st.viewType = viewType;
    st.cameraScale = 1.0f;
    st.wallDispLimit = wallDispLimit;
    st.baseColor[0] = 128.0f; st.baseColor[1] = 128.0f;
    st.baseColor[2] = 128.0f; st.baseColor[3] = 128.0f;
    st.winGroupPtr = 0xABCD;
    st.mapHwinDef = 0;
    st.viewMatrix = identity44();
    st.wallModelTable = wallTbl;
    st.wallModelTableMax = wallMax;
    st.assembleTable = asmTbl;
    st.datTag = datTag;
    // The default helper seams (no cull / no-op).
    st.noClipCheck = wallDefaultNoClipCheck;
    st.wgpGetWin0 = wallDefaultWgpGetWin0;
    st.pdbGetBoundBallSize = wallDefaultPdbGetBoundBallSize;
    st.pdbCheckBoundBox = wallDefaultPdbCheckBoundBox;
    st.pdbCheckBoundBoxNz = wallDefaultPdbCheckBoundBoxNz;
    st.checkBoundBall4 = wallDefaultCheckBoundBall4;
    st.dbColorFn = wallDefaultDbColor;
    st.dbAlphaFn = wallDefaultDbAlpha;
    return st;
}

// ── The wall fade constants (byte-exact against the trRilRendWall2 literals) ──
static void test_wall_constants() {
    check(kWallNearCull == -80.0f, "kWallNearCull == -80.0");
    check(kWallColorScale == 0.0078125f, "kWallColorScale == 1/128");
    check(kWallAlphaCap == 128.0f, "kWallAlphaCap == 128.0");
    // 128.0/70.0 as float32 is ~1.8285714.
    check(kWallFadeRate > 1.8285f && kWallFadeRate < 1.8286f,
          "kWallFadeRate ~ 128/70");
    check(kWallBoundThresh == 100.0f, "kWallBoundThresh == 100.0");
    check(kWallOffsetZ == 5.0f, "kWallOffsetZ == 5.0");
    printf("[PASS] wall constants match the original literals\n");
}

// ── The wall-type gate (wallType <= 1 -> no emit) ──
static void test_wall_type_gate() {
    const int16_t wallTbl[8] = {0, 0, 5, 5, 6, 6, 7, 7};
    const int32_t asmTbl[16] = {0, 0, 0, 0, 0, 0x30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    DatDirectory dat;
    dat.set(5, 0x20000u);  // DAT_HEAD for modelID 5

    RAIL_TAG rails[2] = {};
    rails[0].z = 50.0f; rails[1].z = 60.0f;

    for (short wt : {0, 1}) {
        clearModelCommands();
        trRilRendWall2(rails, 1, wt, testState(wallTbl, 8, asmTbl, dat.base(), 140.0f));
        check(modelCommandCount() == 0, "wallType %d (<=1) -> no emit (got %zu)",
              wt, modelCommandCount());
    }
    printf("[PASS] wall-type gate: wallType <= 1 emits nothing\n");
}

// ── The wall-model table hop: idx = ((wallType - 2) >> 1) + 2, bounds, neg ──
static void test_wall_table_hop() {
    // wallModelTable[idx] = modelID. We set distinct modelIDs per idx so the
    // emitted modelDataPtr reveals which idx the hop chose.
    // assembleTable[modelID] = 0x10000 + modelID (reveals the modelID).
    const int16_t wallTbl[8] = {0, 0, 20, 21, 22, 23, 24, 25};
    int32_t asmTbl[64] = {0};
    for (int i = 0; i < 64; ++i) asmTbl[i] = 0x10000 + i;
    DatDirectory dat;
    for (int i = 0; i < 64; ++i) dat.set(i, 0x20000u);  // all non-null

    RAIL_TAG rails[2] = {};
    rails[0].z = 50.0f; rails[1].z = 60.0f;

    // wallType 2 -> idx 0 + 2 = 2 -> modelID 20.
    // wallType 3 -> idx 0 + 2 = 2 -> modelID 20.
    // wallType 4 -> idx 1 + 2 = 3 -> modelID 21.
    // wallType 5 -> idx 1 + 2 = 3 -> modelID 21.
    // wallType 6 -> idx 2 + 2 = 4 -> modelID 22.
    struct Case { short wt; int idx; int modelID; };
    const Case cases[] = {
        {2, 2, 20}, {3, 2, 20}, {4, 3, 21}, {5, 3, 21}, {6, 4, 22},
    };
    for (const Case& c : cases) {
        clearModelCommands();
        trRilRendWall2(rails, 1, c.wt, testState(wallTbl, 8, asmTbl, dat.base(), 140.0f));
        check(modelCommandCount() == 1, "wallType %d -> 1 emit (got %zu)",
              c.wt, modelCommandCount());
        if (modelCommandCount() == 1) {
            const DALModelCommand& cmd = modelCommandList()[0];
            check(cmd.modelDataPtr == (uint32_t)(0x10000 + c.modelID),
                  "wallType %d -> idx %d -> modelID %d (got 0x%x)",
                  c.wt, c.idx, c.modelID, cmd.modelDataPtr);
        }
    }

    // Bounds: idx >= wallModelTableMax -> no emit. wallType 20 -> idx 9 + 2 = 11
    // (>= 8) -> no emit.
    clearModelCommands();
    trRilRendWall2(rails, 1, 20, testState(wallTbl, 8, asmTbl, dat.base(), 140.0f));
    check(modelCommandCount() == 0, "wallType 20 -> idx out of bounds -> no emit");

    // Negative model ID -> no emit. wallModelTable[2] = -1 (wallType 2 -> idx 2).
    const int16_t wallTblNeg[8] = {0, 0, -1, 21, 22, 23, 24, 25};
    clearModelCommands();
    trRilRendWall2(rails, 1, 2, testState(wallTblNeg, 8, asmTbl, dat.base(), 140.0f));
    check(modelCommandCount() == 0, "negative modelID -> no emit");

    printf("[PASS] wall-model table hop: idx = ((wt-2)>>1)+2, bounds + neg\n");
}

// ── The cull gates (near-cull viewZ < -80, far-cull viewZ >= wallDispLimit) ──
static void test_wall_cull_gates() {
    const int16_t wallTbl[8] = {0, 0, 5, 5, 6, 6, 7, 7};
    const int32_t asmTbl[16] = {0, 0, 0, 0, 0, 0x30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    DatDirectory dat;
    dat.set(5, 0x20000u);

    // wallType 4 -> idx 3 -> modelID 5.
    struct Case { float z; bool expectEmit; const char* why; };
    const Case cases[] = {
        {-90.0f, false, "near-cull (viewZ < -80)"},
        {-80.0f, true,  "viewZ == -80 (not < -80) -> emit"},
        {50.0f, true,   "near path (viewZ < 70) -> emit"},
        {100.0f, true,  "fade path (70 <= viewZ < 140) -> emit"},
        {140.0f, false, "far-cull (viewZ >= 140)"},
        {150.0f, false, "far-cull (viewZ > 140)"},
    };
    for (const Case& c : cases) {
        RAIL_TAG rails[2] = {};
        rails[0].z = c.z; rails[1].z = c.z + 10.0f;
        clearModelCommands();
        trRilRendWall2(rails, 1, 4, testState(wallTbl, 8, asmTbl, dat.base(), 140.0f));
        const size_t n = modelCommandCount();
        check(n == (c.expectEmit ? 1 : 0), "z=%.1f %s (got %zu, want %d)",
              c.z, c.why, n, c.expectEmit ? 1 : 0);
    }
    printf("[PASS] cull gates: near-cull viewZ<-80, far-cull viewZ>=limit\n");
}

// ── The alpha (near path full 128, fade path (limit-viewZ)*(128/70)) ──
// The DB base-alpha setter is a seam; we capture the value it is called with.
static float g_capturedAlpha = -1.0f;
static int g_alphaCallCount = 0;
static void captureDbAlpha(float a) { g_capturedAlpha = a; ++g_alphaCallCount; }

static void test_wall_alpha() {
    const int16_t wallTbl[8] = {0, 0, 5, 5, 6, 6, 7, 7};
    const int32_t asmTbl[16] = {0, 0, 0, 0, 0, 0x30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    DatDirectory dat;
    dat.set(5, 0x20000u);

    struct Case { float z; float expectAlpha; const char* why; };
    const Case cases[] = {
        {50.0f, 128.0f, "near path (viewZ < 70) -> full alpha"},
        {100.0f, (140.0f - 100.0f) * kWallFadeRate, "fade (140-100)*128/70"},
        {139.0f, (140.0f - 139.0f) * kWallFadeRate, "fade (140-139)*128/70 (small)"},
    };
    for (const Case& c : cases) {
        RAIL_TAG rails[2] = {};
        rails[0].z = c.z; rails[1].z = c.z + 10.0f;
        WallRenderState st = testState(wallTbl, 8, asmTbl, dat.base(), 140.0f);
        st.dbAlphaFn = captureDbAlpha;
        g_capturedAlpha = -1.0f; g_alphaCallCount = 0;
        clearModelCommands();
        trRilRendWall2(rails, 1, 4, st);
        check(modelCommandCount() == 1, "z=%.1f emit (got %zu)", c.z, modelCommandCount());
        check(g_alphaCallCount == 1, "dbAlphaFn called once (got %d)", g_alphaCallCount);
        check(std::fabs(g_capturedAlpha - c.expectAlpha) < 1e-4f,
              "z=%.1f %s (got %.6f, want %.6f)", c.z, c.why,
              g_capturedAlpha, c.expectAlpha);
    }
    printf("[PASS] alpha: near full 128, fade (limit-viewZ)*128/70\n");
}

// ── The orientation + position (parity flips ONLY the Z-vector direction;
//    the anchor is ALWAYS rail[i+1]) ──
static void test_wall_orientation_position() {
    const int16_t wallTbl[8] = {0, 0, 5, 5, 6, 6, 7, 7};
    const int32_t asmTbl[16] = {0, 0, 0, 0, 0, 0x30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    DatDirectory dat;
    dat.set(5, 0x20000u);

    // rail[0] = (0,0,50), rail[1] = (0,0,60). The anchor is ALWAYS rail[1]
    // (0,0,60). The parity flips the Z-vector direction:
    //   even (wallType 4): orient = rail[0] - rail[1] = (0,0,-10)
    //   odd  (wallType 5): orient = rail[1] - rail[0] = (0,0, 10)
    RAIL_TAG rails[2] = {};
    rails[0].z = 50.0f; rails[1].z = 60.0f;

    // Compute the expected final position + quat directly (the emitter uses the
    // same zVectorToMatrix + sceVu0ApplyMatrix + quatAssign).
    for (short wt : {4, 5}) {
        const ALVector orient = (wt & 1) == 0
            ? ALVector{0.0f, 0.0f, -10.0f}
            : ALVector{0.0f, 0.0f,  10.0f};
        ALMatrix m;
        zVectorToMatrix(orient, m);
        ALVector rotOff;
        sceVu0ApplyMatrix(rotOff, m, ALVector{0.0f, 0.0f, kWallOffsetZ});
        const ALVector anchor{0.0f, 0.0f, 60.0f};  // always rail[1]
        const ALVector expectPos{anchor.x + rotOff.x, anchor.y + rotOff.y,
                                 anchor.z + rotOff.z};
        ALQuat q;
        quatAssign(q, m);

        clearModelCommands();
        trRilRendWall2(rails, 1, wt, testState(wallTbl, 8, asmTbl, dat.base(), 140.0f));
        check(modelCommandCount() == 1, "wallType %d -> 1 emit (got %zu)",
              wt, modelCommandCount());
        if (modelCommandCount() != 1) continue;
        const DALModelCommand& cmd = modelCommandList()[0];
        check(std::fabs(cmd.posX - expectPos.x) < 1e-5f &&
              std::fabs(cmd.posY - expectPos.y) < 1e-5f &&
              std::fabs(cmd.posZ - expectPos.z) < 1e-5f,
              "wallType %d position (got %.4f,%.4f,%.4f want %.4f,%.4f,%.4f)",
              wt, cmd.posX, cmd.posY, cmd.posZ,
              expectPos.x, expectPos.y, expectPos.z);
        check(std::fabs(cmd.quatX - q.x) < 1e-5f &&
              std::fabs(cmd.quatY - q.y) < 1e-5f &&
              std::fabs(cmd.quatZ - q.z) < 1e-5f &&
              std::fabs(cmd.quatW - q.w) < 1e-5f,
              "wallType %d quat (parity flips Z-vector only)", wt);
    }
    printf("[PASS] orientation/position: parity flips Z-vector, anchor always rail[i+1]\n");
}

// ── The model lookup (DAT_HEAD == 0 -> cull) ──
static void test_wall_model_lookup() {
    const int16_t wallTbl[8] = {0, 0, 5, 5, 6, 6, 7, 7};
    const int32_t asmTbl[16] = {0, 0, 0, 0, 0, 0x30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    RAIL_TAG rails[2] = {};
    rails[0].z = 50.0f; rails[1].z = 60.0f;

    // DAT_HEAD for modelID 5 is null -> cull.
    DatDirectory datNull;  // all null (DAT_HEAD == 0)
    clearModelCommands();
    trRilRendWall2(rails, 1, 4, testState(wallTbl, 8, asmTbl, datNull.base(), 140.0f));
    check(modelCommandCount() == 0, "DAT_HEAD == 0 -> cull (got %zu)", modelCommandCount());

    // DAT_HEAD for modelID 5 is non-null -> emit.
    DatDirectory datNon;
    datNon.set(5, 0x20000u);
    clearModelCommands();
    trRilRendWall2(rails, 1, 4, testState(wallTbl, 8, asmTbl, datNon.base(), 140.0f));
    check(modelCommandCount() == 1, "DAT_HEAD != 0 -> emit (got %zu)", modelCommandCount());

    printf("[PASS] model lookup: DAT_HEAD == 0 culls, non-null emits\n");
}

// ── The emit fields (winGroupPtr, modelDataPtr, scale, colour, flags) ──
static void test_wall_emit_fields() {
    const int16_t wallTbl[8] = {0, 0, 5, 5, 6, 6, 7, 7};
    const int32_t asmTbl[16] = {0, 0, 0, 0, 0, 0x30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    DatDirectory dat;
    dat.set(5, 0x20000u);

    RAIL_TAG rails[2] = {};
    rails[0].z = 50.0f; rails[1].z = 60.0f;

    clearModelCommands();
    trRilRendWall2(rails, 1, 4, testState(wallTbl, 8, asmTbl, dat.base(), 140.0f));
    check(modelCommandCount() == 1, "1 emit (got %zu)", modelCommandCount());
    if (modelCommandCount() != 1) return;
    const DALModelCommand& cmd = modelCommandList()[0];
    check(cmd.winGroupPtr == 0xABCD, "winGroupPtr (got 0x%x)", cmd.winGroupPtr);
    check(cmd.modelDataPtr == 0x30000, "modelDataPtr (got 0x%x)", cmd.modelDataPtr);
    check(cmd.scaleX == 1.0f && cmd.scaleY == 1.0f && cmd.scaleZ == 1.0f,
          "scale (1,1,1)");
    // colour = grey 128 * 1/128 = 1.0 (all channels).
    check(cmd.colorR == 1.0f && cmd.colorG == 1.0f &&
          cmd.colorB == 1.0f && cmd.colorA == 1.0f, "colour = grey*1/128 = 1.0");
    check(cmd.flag48 == 0 && cmd.flag4C == 0 && cmd.flag50 == 0 &&
          cmd.flag51 == 1 && cmd.flag52 == 0, "flags (flag51=1, rest 0)");
    printf("[PASS] emit fields: winGroup, model, scale, colour, flags\n");
}

// ── The bounded WALL2 integration (dispatcher -> queue -> emitter) ──
//
// trRilRendSight appends a WALL2 SightDispatch for the bit-14-set entry. The
// test reads the record back from the queue, materializes the contiguous rail
// span (count+1 tags, the same rule the live consumer must follow), and drives
// trRilRendWall2. This locks the seam without wiring the live rend_map
// consumer (the SubRailTable high half is opaque; a guessed consumer would
// fabricate render flags).
static void test_wall_integration() {
    const int16_t wallTbl[8] = {0, 0, 5, 5, 6, 6, 7, 7};
    const int32_t asmTbl[16] = {0, 0, 0, 0, 0, 0x30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    DatDirectory dat;
    dat.set(5, 0x20000u);

    // The rail chain the WALL2 span references (2 segments = 3 tags).
    RAIL_TAG railChain[3] = {};
    railChain[0].z = 40.0f; railChain[1].z = 50.0f; railChain[2].z = 60.0f;

    // The SIGHT_TAG array: one WALL2 entry (bit 14 set, wall_type 4, bit 15
    // terminator). The railTag carries the span's raw record index (here the
    // offset into railChain, which the test resolves directly).
    SIGHT_TAG tags[1] = {};
    tags[0].railTag = 0;          // raw index 0 (into railChain)
    tags[0].subIndex = 2;         // 2 segments (3 tags)
    tags[0].flags = 0x4000u | 4u | 0x8000u;  // bit 14 (wall) + wall_type 4 + bit 15 (terminator)

    // 1. The dispatcher appends the WALL2 record.
    clearSightDispatch();
    trRilRendSight(tags, 1);  // wallRendFlag = 1
    check(sightDispatchCount() == 1, "1 dispatch (got %zu)", sightDispatchCount());
    const SightDispatch& d = sightDispatchList()[0];
    check(d.kind == SightDispatch::WALL2, "kind WALL2 (got %u)", d.kind);
    check(d.railTag == 0, "railTag (got %u)", d.railTag);
    check(d.subIndex == 2, "subIndex (got %d)", d.subIndex);
    check(d.wallType == 4, "wallType (got %u)", d.wallType);

    // 2. Materialize the contiguous span (count+1 tags) from the queue record.
    const int count = d.subIndex;
    const uint32_t offset = d.railTag;
    check(count >= 0 && offset + (uint32_t)count + 1 <= 3, "span in bounds");
    std::vector<RAIL_TAG> span;
    span.resize((size_t)count + 1);
    for (int i = 0; i <= count; ++i) span[i] = railChain[offset + i];

    // 3. Drive the wall emitter with the materialized span.
    WallRenderState st = testState(wallTbl, 8, asmTbl, dat.base(), 140.0f);
    clearModelCommands();
    trRilRendWall2(span.data(), count, d.wallType, st);
    // 2 segments -> 2 emits (each segment is drawable: viewZ 40 and 50 are in
    // the near path).
    check(modelCommandCount() == 2, "2 emits for 2 segments (got %zu)",
          modelCommandCount());
    // Both segments use modelID 5 (wallType 4 -> idx 3 -> modelID 5).
    if (modelCommandCount() == 2) {
        check(modelCommandList()[0].modelDataPtr == 0x30000, "seg0 model");
        check(modelCommandList()[1].modelDataPtr == 0x30000, "seg1 model");
    }

    // 4. The _WallRendFlag = 0 suppresses the wall path (no dispatch).
    clearSightDispatch();
    trRilRendSight(tags, 0);  // wallRendFlag = 0
    check(sightDispatchCount() == 0, "wallRendFlag 0 -> no dispatch (got %zu)",
          sightDispatchCount());

    clearSightDispatch();
    printf("[PASS] WALL2 integration: dispatcher -> queue -> emitter\n");
}

int main() {
    try {
        test_wall_constants();
        test_wall_type_gate();
        test_wall_table_hop();
        test_wall_cull_gates();
        test_wall_alpha();
        test_wall_orientation_position();
        test_wall_model_lookup();
        test_wall_emit_fields();
        test_wall_integration();
    } catch (const std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
    std::printf("gfx_wall_render_test: all passed\n");
    return 0;
}
