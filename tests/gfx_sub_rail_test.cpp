// gfx_sub_rail_test.cpp -- Tests for the byte-exact sub-rail model-draw
// emitter (src/graphics/track_render.h): the port of the original's
// trRilRendRailSub @ 0x2063dc.
//
// The emitter is a pure CPU-side walk of a RAIL_TAG chain: it LOD-tier-
// selects each segment (per-rail refinement + the iter-0 / remaining-<=31
// decrements), clamps the run, culls, run-merges consecutive same-type
// rails, looks up the model in the rail-model table (read by BYTE offset --
// near slot 2*(lod + 4*block) when lod < 4 [lsl #1], far slot 8*block + 6 when lod >= 4,
// both far paths sharing the slot; the bounds check always uses the near
// offset), and appends an 84-byte DALModelCommand with the partial/full
// scale factor. The GL consumer (DALModelAdd / modelCommandList) is already
// locked by gfx_model_cmd_test; here we lock the EMITTER's decisions.
//
// Every fixture is designed so that no tag index beyond the chain is ever
// read: a capped run (len == clampedRun) leaves endTag = rail + clampedRun
// one past the merged tags, so the chain carries the terminator at exactly
// that index.
#include "../src/graphics/track_render.h"
#include "../src/graphics/model_cmd.h"
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <stdexcept>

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

// The 4x4 identity view (test-local, mirroring gfx_track_render_test).
static ALMatrix44 identity44() {
    ALMatrix44 m{};
    m.m[0][0] = m.m[1][1] = m.m[2][2] = m.m[3][3] = 1.0f;
    return m;
}

// ── RAIL_TAG: 16 bytes, original field offsets ──
static void test_rail_tag_layout() {
    check(sizeof(RAIL_TAG) == 16, "RAIL_TAG != 16 bytes");
    check(offsetof(RAIL_TAG, x) == 0x00, "RAIL_TAG.x @0x00");
    check(offsetof(RAIL_TAG, y) == 0x04, "RAIL_TAG.y @0x04");
    check(offsetof(RAIL_TAG, z) == 0x08, "RAIL_TAG.z @0x08");
    check(offsetof(RAIL_TAG, cant_deg_q8) == 0x0C, "RAIL_TAG.cant @0x0C");
    check(offsetof(RAIL_TAG, rail_type_flags) == 0x0E, "RAIL_TAG.flags @0x0E");
    printf("[PASS] RAIL_TAG: 16 bytes, all field offsets match the original\n");
}

// ── Model tables: zero-filled, per-case slots planted with distinct values
// so reading the wrong slot (near vs far) is detected. ──
const int SRT_TBL = 2048;
static uint8_t srtTbl[SRT_TBL];
static uint32_t* srtAsm;

static void srtPlant(int off, int16_t v) {
    srtTbl[off] = (uint8_t)(v & 0xFF);
    srtTbl[off + 1] = (uint8_t)((v >> 8) & 0xFF);
}

static void srtReset() {
    memset(srtTbl, 0, sizeof(srtTbl));
    for (int i = 0; i < 65536; ++i) srtAsm[i] = 0x10000u + (uint32_t)i;
    clearModelCommands();
}

// The emitter state for a fixture: identity view, basePos 0, white base
// colour, winGroup 0xABCD, generous disp limit, no clip.
static SubRailRenderState srtState(const RAIL_TAG* rail, int railCount) {
    SubRailRenderState st{};
    st.rail = rail; st.railCount = railCount;
    st.basePos = ALVector{0.0f, 0.0f, 0.0f};
    st.viewType = 0;
    st.viewMatrix = identity44();
    st.modelTable = srtTbl; st.modelTableMax = SRT_TBL;
    st.assembleTable = srtAsm; st.modelMax = 65535;
    st.baseColor[0] = 1.0f; st.baseColor[1] = 1.0f;
    st.baseColor[2] = 1.0f; st.baseColor[3] = 1.0f;
    st.winGroup = 0xABCD;
    st.subRailDispLimit = 1000.0f;
    st.noClip = 0;
    return st;
}

// ── (a) entry guard: an empty chain emits nothing ──
static void test_subrail_guard_empty() {
    srtReset();
    RAIL_TAG r[1] = {};
    r[0].rail_type_flags = 0x0007;
    subRailRendRail(srtState(r, 0), 0);
    check(modelCommandList().size() == 0, "empty chain emits nothing");
    printf("[PASS] sub-rail guard: empty chain\n");
}

// ── (b) entry guard: bit 14 on the first tag emits nothing ──
static void test_subrail_guard_bit14() {
    srtReset();
    RAIL_TAG r[1] = {};
    r[0].z = 50.0f;
    r[0].rail_type_flags = 0x4007; // bit 14 + type 7
    subRailRendRail(srtState(r, 1), 0);
    check(modelCommandList().size() == 0, "bit-14 first tag emits nothing");
    printf("[PASS] sub-rail guard: bit 14\n");
}

// ── (c) near-full: d = 50 -> base lod 3, iter-0 decrement -> lod 2,
// run 4, the near slot lod + block*16 ──
// 4 type-7 rails (x = i*0.5, z = 50 + i*0.625) + a type-7 terminator at
// x = 2.0, z = 52. clampedRun = min(4, 5) = 4 = run -> full.
// block = 0 + 7*4 = 28, near off = 2*(2 + 4*28) = 228. scaleZ 1.0,
// flag50 0.
static void test_subrail_near_full() {
    srtReset();
    srtPlant(2 * (2 + 4 * 28), 0x0506);   // near slot @228 -> idx 1286
    srtPlant(28 * 8 + 6, 0x0708);         // far slot @230 -> a different idx
    RAIL_TAG r[5] = {};
    for (int i = 0; i < 4; ++i) {
        r[i].x = i * 0.5f; r[i].y = 0.005f; r[i].z = 50.0f + i * 0.625f;
        r[i].rail_type_flags = 0x0007;
    }
    r[4].x = 2.0f; r[4].y = 0.005f; r[4].z = 52.0f;
    r[4].rail_type_flags = 0x4007; // type 7 + end flag (bit 14: lsls #0x11 at 0x206696 / 0x2066b0)
    subRailRendRail(srtState(r, 5), 0);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 1, "near-full: one command (got %zu)", q.size());
    check(q[0].modelDataPtr == 0x10000u + 1286u,
          "near-full: near slot 2*(lod + 4*block) = 228 (got %p)",
          (const void*)q[0].modelDataPtr);
    check(q[0].scaleZ == 1.0f,
          "near-full: full run, lod < 4 -> scaleZ 1.0 (got %f)", q[0].scaleZ);
    check(q[0].flag50 == 0u, "near-full: flag50 0");
    printf("[PASS] sub-rail near-full: near slot 228, scaleZ 1.0\n");
}

// ── (d) far-full: d = 200 -> lod 5, run 32, the capped merge, the far slot ──
// 33 type-7 tags (x = i*0.5, z = 200 + i*0.625), the last is the
// terminator. remaining = 33 > 32 = run -> clampedRun = 32; the merge walk
// reaches the cap (all same type) -> len 32 = clampedRun -> full, endTag =
// the terminator at index 32. block = 28, far off = 28*8 + 6 = 230.
// factor = 2*(5-3) = 4.0, flag50 1.
static void test_subrail_far_full() {
    srtReset();
    srtPlant(28 * 8 + 6, 0x090A);      // far slot @230 -> idx 2314
    srtPlant(2 * (5 + 4 * 28), 0x0B0C); // near slot @234 -> different idx
    RAIL_TAG r[33] = {};
    for (int i = 0; i < 33; ++i) {
        r[i].x = i * 0.5f; r[i].y = 0.005f; r[i].z = 200.0f + i * 0.625f;
        r[i].rail_type_flags = 0x0007;
    }
    r[32].rail_type_flags = 0x4007; // type 7 + end flag (bit 14: lsls #0x11 at 0x206696 / 0x2066b0)
    subRailRendRail(srtState(r, 33), 0);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 1, "far-full: one command (got %zu)", q.size());
    check(q[0].modelDataPtr == 0x10000u + 2314u,
          "far-full: far slot 8*block + 6 = 230 (got %p)",
          (const void*)q[0].modelDataPtr);
    check(q[0].scaleZ == 4.0f,
          "far-full: lod >= 4 full -> 2*(lod-3) = 4.0 (got %f)", q[0].scaleZ);
    check(q[0].flag50 == 1u, "far-full: flag50 1");
    printf("[PASS] sub-rail far-full: far slot 230, scaleZ 4.0\n");
}

// ── (e) far-partial: the same far slot, the partial scale factor ──
// 2 type-7 rails (z = 200, 200.625) + a type-9 terminator at z = 201.25.
// remaining = 3 < run 32 -> clampedRun = 3; the merge breaks on the type
// change -> len 2, endTag = the terminator -> not full. far off = 230
// (the SAME slot as far-full). factor = (2/32) * 2*(5-3) = 0.25,
// flag50 1.
static void test_subrail_far_partial() {
    srtReset();
    srtPlant(28 * 8 + 6, 0x0D0E);      // far slot @230 -> idx 3342
    srtPlant(2 * (5 + 4 * 28), 0x0F10); // near slot @234 -> different idx
    RAIL_TAG r[3] = {};
    r[0].x = 0.0f; r[0].y = 0.005f; r[0].z = 200.0f;
    r[0].rail_type_flags = 0x0007;
    r[1].x = 0.5f; r[1].y = 0.005f; r[1].z = 200.625f;
    r[1].rail_type_flags = 0x0007;
    r[2].x = 1.0f; r[2].y = 0.005f; r[2].z = 201.25f;
    r[2].rail_type_flags = 0x4009; // type 9 + end flag (bit 14)
    subRailRendRail(srtState(r, 3), 0);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 1, "far-partial: one command (got %zu)", q.size());
    check(q[0].modelDataPtr == 0x10000u + 3342u,
          "far-partial: far slot 8*block + 6 = 230, shared with far-full "
          "(got %p)", (const void*)q[0].modelDataPtr);
    check(q[0].scaleZ == 0.25f,
          "far-partial: (len/run) * 2*(lod-3) = (2/32)*4 = 0.25 (got %f)",
          q[0].scaleZ);
    check(q[0].flag50 == 1u, "far-partial: flag50 1");
    printf("[PASS] sub-rail far-partial: far slot 230, scaleZ 0.25\n");
}

// ── (f) colour: the raw baseColor scaled by 0.0078125 (= 1/128) ──
// baseColor (12800, -300, 7.5, 0) -> (100, -2.34375, 0.05859375, 0),
// all exact in F32.
static void test_subrail_colour() {
    srtReset();
    srtPlant(28 * 8 + 6, 0x0D0E);
    RAIL_TAG r[3] = {};
    r[0].x = 0.0f; r[0].y = 0.005f; r[0].z = 200.0f;
    r[0].rail_type_flags = 0x0007;
    r[1].x = 0.5f; r[1].y = 0.005f; r[1].z = 200.625f;
    r[1].rail_type_flags = 0x0007;
    r[2].x = 1.0f; r[2].y = 0.005f; r[2].z = 201.25f;
    r[2].rail_type_flags = 0x4009;
    SubRailRenderState st = srtState(r, 3);
    st.baseColor[0] = 12800.0f; st.baseColor[1] = -300.0f;
    st.baseColor[2] = 7.5f;     st.baseColor[3] = 0.0f;
    subRailRendRail(st, 0);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 1, "colour: one command (got %zu)", q.size());
    const float c[4] = {q[0].colorR, q[0].colorG, q[0].colorB, q[0].colorA};
    const float want[4] = {100.0f, -2.34375f, 0.05859375f, 0.0f};
    bool colOk = true;
    for (int i = 0; i < 4; ++i)
        if (c[i] != want[i]) colOk = false;
    check(colOk,
          "colour: *0.0078125 -> (100, -2.34375, 0.05859375, 0) "
          "(got %f %f %f %f)", c[0], c[1], c[2], c[3]);
    printf("[PASS] sub-rail colour: baseColor * 0.0078125\n");
}

// ── (g) three-command sequence: types 1, 2, 3, all far-partial ──
// t0,t1 type 1 (z = 200, 200.625); t2,t3 type 2 (z = 201.25, 201.875);
// t4,t5 type 3 (z = 202.5, 203.125); t6 a type-4 terminator (z = 203.75).
// Every segment: d > 83.75 -> lod 5, run 32 (the first cascade branch);
// each run ends at its type change (len 2 < clampedRun -> partial).
// Far slots (8*block + 6, block = 4*type): type 1 -> 38; type 2 -> 70; type 3 -> 102.
// scaleZ 0.25 each, flag50 1 each.
static void test_subrail_three_commands() {
    srtReset();
    srtPlant(4 * 8 + 6, 0x1112);        // @38 -> idx 4370
    srtPlant(8 * 8 + 6, 0x1314);        // @70 -> idx 4884
    srtPlant(12 * 8 + 6, 0x1516);       // @102 -> idx 5398
    RAIL_TAG r[7] = {};
    const int types[6] = {1, 1, 2, 2, 3, 3};
    for (int i = 0; i < 6; ++i) {
        r[i].x = i * 0.5f; r[i].y = 0.005f; r[i].z = 200.0f + i * 0.625f;
        r[i].rail_type_flags = (uint16_t)types[i];
    }
    r[6].x = 3.0f; r[6].y = 0.005f; r[6].z = 203.75f;
    r[6].rail_type_flags = 0x4004; // type 4 + end flag (bit 14)
    subRailRendRail(srtState(r, 7), 0);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 3, "three types -> three commands (got %zu)", q.size());
    const uint32_t wantPtr[3] = {0x10000u + 4370u, 0x10000u + 4884u,
                                 0x10000u + 5398u};
    bool ptrOk = true;
    for (int i = 0; i < 3; ++i)
        if (q[i].modelDataPtr != wantPtr[i]) ptrOk = false;
    check(ptrOk,
          "three commands: far slots 38 / 70 / 102 in chain order "
          "(got %p %p %p)", (const void*)q[0].modelDataPtr,
          (const void*)q[1].modelDataPtr, (const void*)q[2].modelDataPtr);
    bool scaleOk = true, flagOk = true;
    for (int i = 0; i < 3; ++i) {
        if (q[i].scaleZ != 0.25f) scaleOk = false;
        if (q[i].flag50 != 1u) flagOk = false;
    }
    check(scaleOk, "three commands: scaleZ 0.25 each");
    check(flagOk, "three commands: flag50 1 each");
    printf("[PASS] sub-rail three commands: chain order + per-type slots\n");
}

// ── (i) lod 0 never decrements (0x206724 `cmp r4,#3; bhi` is unsigned): a span whose first
// record is within the lod-0 distance emits one run-1 segment per record at near slot
// 2*(0 + 4*block). The earlier port took lod to -1 (run 2^31, the chain tail as one invalid
// segment) and drew nothing. ──
static void test_subrail_lod0_no_decrement() {
    srtReset();
    srtPlant(2 * (0 + 4 * 28), 0x0509);   // near slot @224 -> idx 1289
    RAIL_TAG r[5] = {};
    for (int i = 0; i < 4; ++i) {
        r[i].x = i * 0.5f; r[i].y = 0.005f; r[i].z = 1.0f + i * 0.625f;
        r[i].rail_type_flags = 0x0007;
    }
    r[4].x = 2.0f; r[4].y = 0.005f; r[4].z = 3.5f;
    r[4].rail_type_flags = 0x4007;
    subRailRendRail(srtState(r, 5), 0);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 4, "lod0: one run-1 command per record (got %zu)", q.size());
    for (size_t i = 0; i < q.size(); ++i)
        check(q[i].modelDataPtr == 0x10000u + 1289u, "lod0: near slot 224 (got %p)",
              (const void*)q[i].modelDataPtr);
    printf("[PASS] sub-rail lod 0 does not decrement to -1\n");
}

// ── the walk's end flag is bit 14 (0x4000), not bit 15: `ldrh r2, [r4, #0xe]; lsls r2, r2, #0x11; bmi` at 0x206696 (the end tag of a run) and `ldrh r3, [r5, #0xe]; lsls r1, r3, #0x11; bpl`
// at 0x2066b0 (the next run's first record); Ghidra `rail_type_flags << 0x11 < 0` and Binary Ninja agree. 8 type-7 records (a 9th as the readable end tag) at d = 50 (base lod 3, iter-0 decrement -> lod 2, run 4):
// r[4] carries bit 15 only: the walk goes on (a second run of 4 from r[4]); r[4] with bit 14 ends it after the first run. (The shipped data has bit 15 on the first record of a span only.) ──
static void test_subrail_end_flag_bit14() {
    for (int variant = 0; variant < 2; ++variant) {
        srtReset();
        srtPlant(2 * (2 + 4 * 28), 0x0506);
        RAIL_TAG r[9] = {};
        for (int i = 0; i < 9; ++i) {
            r[i].x = i * 0.5f; r[i].y = 0.005f; r[i].z = 50.0f + i * 0.625f;
            r[i].rail_type_flags = 0x0007;
        }
        r[4].rail_type_flags = variant == 0 ? 0x8007 : 0x4007;
        subRailRendRail(srtState(r, 8), 0);   // 8 records: two runs of 4
        const size_t n = modelCommandList().size();
        if (variant == 0) check(n == 2, "bit 15 on the end tag does not end the walk: two runs (got %zu)", n);
        else check(n == 1, "bit 14 on the end tag ends the walk after the first run (got %zu)", n);
    }
    printf("[PASS] sub-rail end flag: bit 14 ends the walk, bit 15 does not\n");
}

int main() {
    srtAsm = new uint32_t[65536];
    test_rail_tag_layout();
    test_subrail_guard_empty();
    test_subrail_guard_bit14();
    test_subrail_near_full();
    test_subrail_far_full();
    test_subrail_far_partial();
    test_subrail_colour();
    test_subrail_three_commands();
    test_subrail_lod0_no_decrement();
    test_subrail_end_flag_bit14();
    delete[] srtAsm;
    printf("gfx_sub_rail_test: all checks passed\n");
    return 0;
}
