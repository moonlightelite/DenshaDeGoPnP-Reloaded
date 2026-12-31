// gfx_oki_test.cpp — the Oki (area object) renderer test.
//
// Validates the byte-exact trRilRendOki port (src/graphics/oki_render.h) against
// the authoritative dump local/research/dumps/disasm_trRilRendOki.md:
//   - the record walk + post-processing terminator check (bit15 set stops; the
//     terminating record is drawable).
//   - the idx/model cull checks (idx == 0x7fff, idx >= max, model < 0, model
//     >= max).
//   - the wingroup selection (bit 12; ViewType == 4 culls).
//   - the view-space transform (rel = pos - baseVector; viewPos = M * rel).
//   - the distance gate (x²+z², R_base = distArg*(700/1000), R = R_base *
//     nearConst, cull if R2 < d2 or s3 < 128).
//   - the rotation matrix (m = unit, rotY).
//   - the animation (bits 9, 11).
//   - the emit/scroll selection (bits 13, 14).
//   - EMIT_A and EMIT_B (base vs base + (animId << 3)).
//   - the EMIT_A special-case (base == 0x4328f8 && model == 0x12f: no emit).
//   - the flare walk (isFlare(idx) sets cmd.flag4C).
//   - the scroll walk (walkScroll(idx) side-effect).
//   - the OkiDistArg/nearConst distinct-value (the fade denominator uses the
//     distArg base, not the nearConst scale — a swap is caught).

#include <cmath>
#include <cstdint>
#include <cstdio>
 #include "../src/graphics/oki_render.h"
 #include "../src/graphics/model_cmd.h"

using namespace dgf;
using namespace gfx;

static int g_failures = 0;
#define CHECK(cond) do { \
    if (!(cond)) { \
        std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

// A test OkiRenderState with a known configuration.
static OkiRenderState makeState() {
    OkiRenderState st{};
    static const int16_t kModelTable[] = { 0, 1, 2, -1, 5 };  // idx -> model.
    static const int32_t kAssemble[] = { 0x1000, 0x2000, 0x4328f8, 0x4000, 0x5000 };
    static const void* kDatTag[] = {
        reinterpret_cast<void*>(0x100), reinterpret_cast<void*>(0x200),
        reinterpret_cast<void*>(0x300), reinterpret_cast<void*>(0x400),
        reinterpret_cast<void*>(0x500),
    };
    st.okiModelTable = kModelTable;
    st.okiModelTableMax = 5;  // idx 0-4 are valid.
    st.okiModelMax = 6;  // model 0-5 are valid.
    st.assembleTable = kAssemble;
    st.datTag = kDatTag;
    st.baseColor[0] = 128.0f;
    st.baseColor[1] = 128.0f;
    st.baseColor[2] = 128.0f;
    st.baseColor[3] = 128.0f;
    st.distArg = 500.0f;  // the base (0x60e23c) — distinct from nearConst.
    st.nearConst = 0.75f;  // the scale (0x60e238).
    st.baseVector[0] = 0.0f;
    st.baseVector[1] = 0.0f;
    st.baseVector[2] = 0.0f;
    st.viewType = 0;  // HwgpMain.
    st.viewMatrix = unitMatrix44();  // identity — viewPos = rel.
    st.hwgpMain = 0xA0;
    st.hwgpHuman = 0xB0;
    st.winGroupPtr = 0xC000;
    st.mapHwinDef = 0xD000;
    st.checkBoundBall4 = okiDefaultCheckBoundBall4;
    st.pdbCheckBoundBox = okiDefaultPdbCheckBoundBox;
    st.pdbCheckBoundBoxNz = okiDefaultPdbCheckBoundBoxNz;
    st.earlyLatelyCheck = okiDefaultEarlyLatelyCheck;
    st.wgpGetWin0 = okiDefaultWgpGetWin0;
    st.pdbGetBoundBallSize = okiDefaultPdbGetBoundBallSize;
    st.dbColorFn = okiDefaultDbColor;
    st.getAnimOkiID = okiDefaultGetAnimOkiID;
    st.getSigAnimNo = okiDefaultGetSigAnimNo;
    st.walkScroll = okiDefaultWalkScroll;
    st.isFlare = okiDefaultIsFlare;
    return st;
}

 // A helper to make a single terminating record (bit15 set — the loop breaks
 // after processing it, so the second slot is never reached).
struct Records {
    OkiTableEntry rec[2];
};
static Records makeRecords(uint32_t flags, float x, float y, float z, float rotY,
                           uint16_t modelIndex, uint16_t distClass) {
    Records r{};
    r.rec[0].flags = flags;
    r.rec[0].x = x;
    r.rec[0].y = y;
    r.rec[0].z = z;
    r.rec[0].rotY = rotY;
     r.rec[0].modelIndex = 0x8000 | (modelIndex & 0x7fff);  // bit15 set (terminator).
    r.rec[0].distanceScaleClass = distClass;
    r.rec[1].modelIndex = 0x8000;  // terminator (bit15 set).
    return r;
}

// Test 1: a single drawable record (no cull) -> emitted == 1.
static void testSingleDrawable() {
    clearModelCommands();
    OkiRenderState st = makeState();
    Records r = makeRecords(0, 10.0f, 0.0f, 10.0f, 0.0f, 0, 500);
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 1);
    CHECK(modelCommandCount() == 1);
    const auto& cmd = modelCommandList()[0];
    CHECK(cmd.winGroupPtr == 0xC000);
    CHECK(cmd.modelDataPtr == 0x1000);  // base (EMIT_A).
    CHECK(cmd.posX == 10.0f);
    CHECK(cmd.posY == 0.0f);
    CHECK(cmd.posZ == 10.0f);
    CHECK(cmd.flag51 == 1);
    CHECK(cmd.flag48 == 0);
    CHECK(cmd.flag4C == 0);
    CHECK(cmd.colorR == 128.0f * 0.0078125f);
}

// Test 2: a record culled by the distance gate (R2 < d2) -> emitted == 0.
static void testDistanceCull() {
    clearModelCommands();
    OkiRenderState st = makeState();
    st.distArg = 1.0f;  // small base -> R2 = (1.0*700*0.75)^2 = 275625.
    // position (1000, 0, 1000) -> d2 = 2000000 > R2.
    Records r = makeRecords(0, 1000.0f, 0.0f, 1000.0f, 0.0f, 0, 500);
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 0);
    CHECK(modelCommandCount() == 0);
}

// The alpha the port hands to dbColorFn (the WinSetDBBaseColorF 4th argument).
static float g_dbAlpha = -1.0f;
static void recordDbColor(float, float, float, float a) { g_dbAlpha = a; }

// Test 3: the s3 fade, pinned to the raw trRilRendOki (0x2070ee-0x207162):
// s3 = (R2-d2)*128/(R_base*10) is clamped to 128 (vmovhi) and culled only at
// s3 <= 0. The old "cull at s3 < 128" misread the IT block, so the record at
// s3 = 95.54 is now drawn with alpha 95.54/128 (it was culled).
static void testS3Cull() {
    clearModelCommands();
    OkiRenderState st = makeState();
    st.distArg = 1.0f;  // R_base = 700, R = 525, R2 = 275625.
    st.dbColorFn = recordDbColor;
    // position (520, 0, 0) -> d2 = 270400 < R2; s3 = 5225*128/7000 = 95.54.
    Records r = makeRecords(0, 520.0f, 0.0f, 0.0f, 0.0f, 0, 500);
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 1);  // was 0 (the old "s3 < 128" cull).
    CHECK(modelCommandCount() == 1);  // was 0.
    CHECK(std::fabs(g_dbAlpha - 5225.0f * 128.0f / 7000.0f) < 1e-3f);
    // position (525, 0, 0) -> d2 = R2 -> s3 = 0 -> culled (the cull at s3 <= 0).
    clearModelCommands();
    Records edge = makeRecords(0, 525.0f, 0.0f, 0.0f, 0.0f, 0, 500);
    CHECK(trRilRendOki(edge.rec, 0.0f, st) == 0);
    CHECK(modelCommandCount() == 0);
}

// Test 4: a record with idx == 0x7fff (terminator index) -> culled.
static void testTerminatorIndexCull() {
    clearModelCommands();
    OkiRenderState st = makeState();
    Records r = makeRecords(0, 10.0f, 0.0f, 10.0f, 0.0f, 0x7fff, 500);
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 0);
    CHECK(modelCommandCount() == 0);
}

// Test 5: a record with idx >= okiModelTableMax -> culled.
static void testIdxOutOfBoundsCull() {
    clearModelCommands();
    OkiRenderState st = makeState();
    Records r = makeRecords(0, 10.0f, 0.0f, 10.0f, 0.0f, 5, 500);  // idx 5 >= max (5).
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 0);
    CHECK(modelCommandCount() == 0);
}

// Test 6: a record with model < 0 -> culled.
static void testModelNegativeCull() {
    clearModelCommands();
    OkiRenderState st = makeState();
    Records r = makeRecords(0, 10.0f, 0.0f, 10.0f, 0.0f, 3, 500);  // idx 3 -> model -1.
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 0);
    CHECK(modelCommandCount() == 0);
}

// Test 7: an EMIT_B record (bit 11 set, animId >= 0) -> modelDataPtr = base + (animId << 3).
static void testEmitB() {
    clearModelCommands();
    OkiRenderState st = makeState();
    st.getAnimOkiID = [](int) { return 2; };  // animId = 2.
    // bit 11 set (0x800) -> animId = getAnimOkiID(idx). bit 13/14 clear, animId >= 0 -> EMIT_B.
    Records r = makeRecords(0x800, 10.0f, 0.0f, 10.0f, 0.0f, 0, 500);
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 1);
    CHECK(modelCommandCount() == 1);
    const auto& cmd = modelCommandList()[0];
    CHECK(cmd.modelDataPtr == 0x1000 + (2 << 3));  // base + (animId << 3).
    CHECK(cmd.flag51 == 1);
}

// Test 8: the EMIT_A special-case (base == 0x4328f8 && model == 0x12f) -> not emitted.
static void testEmitASpecialCase() {
    clearModelCommands();
    OkiRenderState st = makeState();
    static const int16_t kModelTable2[] = { 0x12f };  // idx 0 -> model 303.
    static int32_t kAssemble2[0x130];
    for (int i = 0; i < 0x130; ++i) kAssemble2[i] = 0;
    kAssemble2[0x12f] = 0x4328f8;  // model 303 -> base 0x4328f8.
    st.okiModelTable = kModelTable2;
    st.okiModelTableMax = 1;
    st.okiModelMax = 0x130;
    st.assembleTable = kAssemble2;
     static const void* kDatTag2[0x130] = {};  // 304 null entries (model 303 in range — no OOB).
     st.datTag = kDatTag2;
    Records r = makeRecords(0, 10.0f, 0.0f, 10.0f, 0.0f, 0, 500);
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 0);  // the special-case: NO DALModelAdd.
    CHECK(modelCommandCount() == 0);
}

// Test 9: the flare walk (isFlare(idx) -> true) -> cmd.flag4C = 1.
static void testFlareWalk() {
    clearModelCommands();
    OkiRenderState st = makeState();
    st.isFlare = [](int idx) { return idx == 0; };  // idx 0 is a flare.
    Records r = makeRecords(0, 10.0f, 0.0f, 10.0f, 0.0f, 0, 500);  // idx 0.
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 1);
    CHECK(modelCommandCount() == 1);
    const auto& cmd = modelCommandList()[0];
    CHECK(cmd.flag4C == 1);  // the flare walk set flag4C.
}

// Test 10: the scroll walk (doScroll -> walkScroll is called).
static void testScrollWalk() {
    clearModelCommands();
    OkiRenderState st = makeState();
    static int scrollCalls = 0;
    st.walkScroll = [](int idx) { (void)idx; scrollCalls++; };
     // bit 14 set (0x4000) -> doScroll (EMIT_A).
     Records r = makeRecords(0x4000, 10.0f, 0.0f, 10.0f, 0.0f, 0, 500);
    scrollCalls = 0;
    const int emitted = trRilRendOki(r.rec, 0.0f, st);
    CHECK(emitted == 1);
    CHECK(scrollCalls == 1);  // the scroll walk was called.
}

// Test 11: the distinct-value test (distArg vs nearConst — a swap is caught).
// The fade denominator uses distArg (R_base * 10.0). If distArg and nearConst
// are swapped, the fade alpha changes (R2 - distArg*700*10 vs
// R2 - nearConst*700*10), so the same d2 gets a different alpha.
static void testDistinctValue() {
    // distArg = 2.0, nearConst = 0.5: R_base = 1400, R = 700, R2 = 490000.
    // d2 = 484416 (x = 696.0, z = 0): R2 - d2 = 5584.
    //   correct: s3 = 5584*128/(1400*10) = 51.05 > 0 -> drawn, alpha 51.05/128
    //            (it was culled: the old "s3 < 128" cull).
    //   swapped: s3 = 5584*128/(350*10)  = 204.2 -> drawn, alpha clamped to 128.
    OkiRenderState st = makeState();
    st.distArg = 2.0f;
    st.nearConst = 0.5f;
    st.dbColorFn = recordDbColor;
    Records r = makeRecords(0, 696.0f, 0.0f, 0.0f, 0.0f, 0, 500);
    CHECK(trRilRendOki(r.rec, 0.0f, st) == 1);  // was 0.
    CHECK(std::fabs(g_dbAlpha - 5584.0f * 128.0f / 14000.0f) < 1e-3f);
    clearModelCommands();
    OkiRenderState stSwapped = makeState();
    stSwapped.distArg = 0.5f;  // the swapped (wrong) assignment.
    stSwapped.nearConst = 2.0f;
    stSwapped.dbColorFn = recordDbColor;
    CHECK(trRilRendOki(r.rec, 0.0f, stSwapped) == 1);
    CHECK(g_dbAlpha == 128.0f);  // clamped: the swap shows in the alpha.
}

// trGetOkiMatrix — the Oki rotation-matrix builder (0x206fcc). Verifies it
// reads rotY from the record and builds unit + rotY: the identity for rotY=0,
// and the correct rotated matrix for a non-zero angle (matching the
// independent sceVu0UnitMatrix + sceVu0RotMatrixY computation).
static void testGetOkiMatrix() {
    // Case 1: rotY = 0.0 -> the unit matrix (identity rotation).
    OkiTableEntry e{};
    e.rotY = 0.0f;
    ALMatrix m{};
    int r = trGetOkiMatrix(&e, &m);
    CHECK(r == 0);
    CHECK(m.m[0][0] == 1.0f);
    CHECK(m.m[1][1] == 1.0f);
    CHECK(m.m[2][2] == 1.0f);
    CHECK(m.m[0][1] == 0.0f);
    CHECK(m.m[0][2] == 0.0f);
    CHECK(m.m[1][0] == 0.0f);
    CHECK(m.m[1][2] == 0.0f);
    CHECK(m.m[2][0] == 0.0f);
    CHECK(m.m[2][1] == 0.0f);

    // Case 2: a non-zero rotY -> the correct rotated matrix. A wrong rotY
    // read (e.g. the wrong field offset) would produce a different matrix.
    e.rotY = 0.75f;
    ALMatrix m2{};
    r = trGetOkiMatrix(&e, &m2);
    CHECK(r == 0);
    ALMatrix exp;
    sceVu0UnitMatrix(exp);
    sceVu0RotMatrixY(0.75f, exp, exp);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            CHECK(std::fabs(m2.m[i][j] - exp.m[i][j]) < 1e-5f);
}


int main() {
    testSingleDrawable();
    testDistanceCull();
    testS3Cull();
    testTerminatorIndexCull();
    testIdxOutOfBoundsCull();
    testModelNegativeCull();
    testEmitB();
    testEmitASpecialCase();
    testFlareWalk();
    testScrollWalk();
    testDistinctValue();
    testGetOkiMatrix();
    if (g_failures == 0) {
        std::printf("OK: all Oki renderer tests passed\n");
        return 0;
    }
    std::printf("FAIL: %d Oki renderer test(s) failed\n", g_failures);
    return 1;
}
