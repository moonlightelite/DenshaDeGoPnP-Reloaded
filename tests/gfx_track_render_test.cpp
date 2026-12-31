// gfx_track_render_test.cpp — Tests for the byte-exact track (rail) model-draw
// emitter (src/graphics/track_render.h): the port of the original's
// trRilRendRail @ 0x205de4.
//
// The emitter is a pure CPU-side walk of a RAIL_TAG chain: it LOD-tier-selects
// each segment by view distance, merges consecutive same-type rails, computes
// the orientation + position + Z-scale, looks up the model in the rail-model
// table (read by BYTE offset), and appends an 84-byte DALModelCommand. The
// GL-consumer (DALModelAdd / modelCommandList) is already locked by
// gfx_model_cmd_test; here we lock the EMITTER's decisions (tier, group size,
// model index, scale, flags) against the decompile + ARM disassembly.

#include "../src/graphics/track_render.h"
#include "../src/graphics/model_cmd.h"
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include "low4gb_fixture.h"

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

// ── LOD constants: the threshold table (2 sets x 5) + the per-tier table ──
static void test_lod_constants() {
    check(kRailTierThreshold[0][0] == 18.75f, "thr0[0]");
    check(kRailTierThreshold[0][1] == 28.75f, "thr0[1]");
    check(kRailTierThreshold[0][2] == 43.75f, "thr0[2]");
    check(kRailTierThreshold[0][3] == 63.75f, "thr0[3]");
    check(kRailTierThreshold[0][4] == 83.75f, "thr0[4]");
    check(kRailTierThreshold[1][2] == 58.75f, "thr1[2]");
    check(kRailTierThreshold[1][3] == 203.75f, "thr1[3]");
    check(kRailTierThreshold[1][4] == 183.75f, "thr1[4]");
    check(kRailTier[0].segLen == 0.625f && kRailTier[0].runMax == 1 && kRailTier[0].tierStride == 1 && kRailTier[0].upperBound == 1.0f, "tier0");
    check(kRailTier[1].segLen == 1.25f && kRailTier[1].runMax == 1 && kRailTier[1].tierStride == 2 && kRailTier[1].upperBound == 2.0f, "tier1");
    check(kRailTier[2].segLen == 2.5f && kRailTier[2].runMax == 3 && kRailTier[2].tierStride == 4 && kRailTier[2].upperBound == 4.0f, "tier2");
    check(kRailTier[3].segLen == 5.0f && kRailTier[3].runMax == 7 && kRailTier[3].tierStride == 8 && kRailTier[3].upperBound == 8.0f, "tier3");
    check(kRailTier[4].segLen == 10.0f && kRailTier[4].runMax == 15 && kRailTier[4].tierStride == 16 && kRailTier[4].upperBound == 16.0f, "tier4");
    check(kRailTier[5].segLen == 20.0f && kRailTier[5].runMax == 31 && kRailTier[5].tierStride == 32 && kRailTier[5].upperBound == 32.0f, "tier5");
    printf("[PASS] LOD constants: threshold table + per-tier table match the original\n");
}

static ALMatrix44 identity44() {
    ALMatrix44 m{};
    m.m[0][0] = m.m[1][1] = m.m[2][2] = m.m[3][3] = 1.0f;
    return m;
}

static void setBaseColor(float* c, float v) { c[0] = c[1] = c[2] = c[3] = v; }

static int16_t tableInt16(const uint8_t* t, size_t off) {
    return static_cast<int16_t>(static_cast<uint16_t>(t[off] | (t[off + 1] << 8)));
}

// ── Tier selection + model index + Z-scale + flags, one rail per tier ──
//
// Identity view, base at origin, viewType 0 -> d = |rail.z|. Six rails, each a
// DIFFERENT type (so no run-merging; every group is size 1), placed so each
// falls in a distinct tier. The model table is a byte array read at byte
// offsets: near = tier (type 0, bit12 0 -> iVar4 = tier), far = 6 (type 0).
// The assemble table maps model index i -> pointer (0x10000 + i) so the
// emitted modelDataPtr reveals the model index the emitter chose.
static void test_tier_model_scale() {
    const int N = 6;
    RAIL_TAG rails[N + 1] = {};  // +1: zero sentinel so the last group's rail+1 read is in-bounds
    const float zs[N] = { 10.0f, 25.0f, 40.0f, 60.0f, 70.0f, 100.0f };
    for (int i = 0; i < N; ++i) {
        rails[i].z = zs[i];
        rails[i].rail_type_flags = (uint16_t)i;  // type i (bit12 clear), all distinct
    }
    const int TBL = 256;
    uint8_t tbl[TBL] = {};
    for (int i = 0; i < TBL; ++i) tbl[i] = static_cast<uint8_t>(i & 0x7F);  // <0x80: int16 stays positive
    const int ASM = 65536;
    uint32_t* asmTbl = new uint32_t[ASM];
    for (int i = 0; i < ASM; ++i) asmTbl[i] = 0x10000u + (uint32_t)i;

    TrackRenderState st{};
    st.rail = rails; st.railCount = N;
    st.basePos = ALVector{0, 0, 0}; st.viewType = 0; st.viewMatrix = identity44();
    st.modelTable = tbl; st.modelTableMax = TBL;
    st.assembleTable = asmTbl; st.modelMax = 65535;
    setBaseColor(st.baseColor, 1.0f); st.winGroup = 0xABCD;

    clearModelCommands();
    trackRendRail(st);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == (size_t)N, "one command per (non-merged) rail (got %zu)", q.size());

    for (int i = 0; i < N; ++i) {
        const DALModelCommand& c = q[i];
        const int tier = i;  // rail i is in tier i by construction
        const int iVar8 = tier * 4;         // type == tier (bit12 clear), iVar8 = type*4
        const int iVar4 = tier + iVar8 * 4; // near element index (read at 2*iVar4)
        const size_t off = (tier < 4) ? (size_t)(2 * iVar4) : (size_t)(iVar8 * 8 + 6);
        const int16_t expectIdx = tableInt16(tbl, off);
        check(c.modelDataPtr == 0x10000u + (uint32_t)expectIdx,
              "model index for tier %d (byte offset %zu)", tier, off);
        const float factor = [&] {
            if (tier < 4) return 1.0f / kRailTier[tier].upperBound;  // partial, group 1
            return 2.0f * (1.0f / kRailTier[tier].upperBound) * (float)(tier - 3);
        }();
        check(std::fabs(c.scaleX - 1.0f) < 1e-5f && std::fabs(c.scaleY - 1.0f) < 1e-5f,
              "scale.x/y ~= 1 (tier %d: %a %a)", tier, c.scaleX, c.scaleY);
        check(std::fabs(c.scaleZ - factor) < 1e-5f,
              "scale.z ~= factor (tier %d: %a vs %a)", tier, c.scaleZ, factor);
        check(c.flag50 == (factor == 1.0f ? 0u : 1u), "flag50 (tier %d)", tier);
        check(c.flag51 == 1u && c.flag48 == 0u && c.flag4C == 0u && c.flag52 == 0u, "flags (tier %d)", tier);
        check(c.winGroupPtr == 0xABCD, "winGroupPtr (tier %d)", tier);
        check(c.colorR == 0.0078125f && c.colorA == 0.0078125f, "color *1/128 (tier %d)", tier);
    }
    delete[] asmTbl;
    printf("[PASS] tier selection + byte-offset model index + Z-scale + flags (6 tiers)\n");
}

// ── View-order pin (B3): the row-2 chained multiply-add sequence decides the tier ──
//
// The seed order of the 4x4 transform (Transform3_44, 0x282124) is
// t = rel.y * m[2][1]; t = vmla(rel.x, m[2][0], t); t += m[2][3]; t = vmla(rel.z, m[2][2], t) with CHAINED multiply-accumulates (round(round(a*b) + c), src/graphics/vmla.h).
// (Until 2026-11-11 the vmla was a single-rounding fmaf and these constants, found by search, made an x-first and a y-first seed order disagree by 2 ulps at the
// 28.75 threshold. Chained, the two orders are the same sum round(round(y*m21) + round(x*m20)) and cannot disagree; the constants now pin the chained value:)
// d = |round(round(round(26.185198 * 0.6464113) + round(28.294046 * 0.8170241)) - 11.2933235)| = 28.750004 > 28.75 -> tier 2 (near byte offset 4, partial scale 1/4);
// the single-rounding sequence gave 28.75 exactly (tier 1).
static void test_view_order_pin() {
    RAIL_TAG rails[2] = {};
    rails[0].x = 28.29404640197754f;   // rel = rail - basePos (basePos = 0)
    rails[0].y = 26.185197830200195f;
    rails[0].z = 0.0f;
    rails[0].rail_type_flags = 0x0000; // type 0
    // Sentinel: railCount is 1, so the emitter never processes rails[1] --
    // it is only read as the group's endRail (orientation endpoint).
    rails[1].x = 29.29404640197754f;
    rails[1].y = 27.185197830200195f;
    rails[1].z = 0.625f;
    rails[1].rail_type_flags = 0x0005; // type 5

    const int TBL = 256;
    uint8_t tbl[TBL] = {};
    // int16 @2 = 0x3401 (the tier-1 near slot, lsl #1: the single-rounding sequence),
    // int16 @4 = 0x1234 (the tier-2 near slot: the chained sequence).
    tbl[2] = 0x01; tbl[3] = 0x34;
    tbl[4] = 0x34; tbl[5] = 0x12;
    const int ASM = 65536;
    uint32_t* asmTbl = new uint32_t[ASM];
    for (int i = 0; i < ASM; ++i) asmTbl[i] = 0x10000u + (uint32_t)i;

    TrackRenderState st{};
    st.rail = rails; st.railCount = 1;
    st.basePos = ALVector{0, 0, 0}; st.viewType = 0;
    st.viewMatrix = identity44();
    st.viewMatrix.m[2][0] = 0.8170241117477417f;
    st.viewMatrix.m[2][1] = 0.6464112997055054f;
    st.viewMatrix.m[2][2] = 1.0f;
    st.viewMatrix.m[2][3] = -11.293323516845703f;
    st.modelTable = tbl; st.modelTableMax = TBL;
    st.assembleTable = asmTbl; st.modelMax = 65535;
    setBaseColor(st.baseColor, 1.0f); st.winGroup = 0xABCD;

    clearModelCommands();
    trackRendRail(st);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 1, "one group (got %zu)", q.size());
    check(q[0].modelDataPtr == 0x10000u + 0x1234u,
          "view-order pin: d = 28.750004 (chained vmla) -> tier 2, near byte offset 4 "
          "(got %p)", (const void*)q[0].modelDataPtr);
    check(std::fabs(q[0].scaleZ - 0.25f) < 1e-5f,
          "view-order pin: tier-2 partial scale ~= 1/4 (got %f)", q[0].scaleZ);
    check(q[0].flag50 == 1u, "view-order pin: flag50 (0.25 != 1)");
    // The single-rounding fmaf sequence (DGF_VMLA_FUSED=1) would emit modelDataPtr 0x10000+0x3401 and scaleZ 0.5 (tier 1).
    delete[] asmTbl;
    printf("[PASS] view-order pin: the row-2 chained multiply-add sequence is tier-decisive (28.75 straddle)\n");
}

// ── Run-merging: same-type rails merge up to the tier stride ──
//
// 32 identical rails (type 0) at large z (tier 5, stride 32, runMax 31) followed
// by one type-1 rail. The first group walks the run to the cap (runMax 31) ->
// full tier (group 32, far-full Z-scale 2*(5-3)=4). The type-1 rail is a lone
// partial group (group 1, Z-scale 2*(1/32)*(5-3)=0.125). Exactly 2 commands.
static void test_run_merge() {
    const int N = 33;
    RAIL_TAG* rails = new RAIL_TAG[N + 1]();  // +1: the endRail read of the lone group ending at the table end
    for (int i = 0; i < N; ++i) {
        rails[i].z = 100.0f + i;
        rails[i].rail_type_flags = (i < 32) ? 0 : 1;  // 32 type-0, then 1 type-1
    }
    const int TBL = 64;
    uint8_t tbl[TBL] = {};
    for (int i = 0; i < TBL; ++i) tbl[i] = static_cast<uint8_t>(0x20 + i);
    const int ASM = 65536;
    uint32_t* asmTbl = new uint32_t[ASM];
    for (int i = 0; i < ASM; ++i) asmTbl[i] = 0x20000u + (uint32_t)i;

    TrackRenderState st{};
    st.rail = rails; st.railCount = N;
    st.basePos = ALVector{0, 0, 0}; st.viewType = 0; st.viewMatrix = identity44();
    st.modelTable = tbl; st.modelTableMax = TBL;
    st.assembleTable = asmTbl; st.modelMax = 65535;
    setBaseColor(st.baseColor, 1.0f); st.winGroup = 1;

    clearModelCommands();
    trackRendRail(st);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 2, "two groups: full-tier (32) + lone (got %zu)", q.size());
    check(q[0].scaleZ == 4.0f, "first group full-tier far scale (got %f)", q[0].scaleZ);
    check(q[0].flag50 == 1u, "first group flag50");
    check(q[1].scaleZ == 0.125f, "second group lone partial far scale (got %f)", q[1].scaleZ);
    check(q[1].flag50 == 1u, "second group flag50 (factor 0.125 != 1)");
    delete[] rails; delete[] asmTbl;
    printf("[PASS] run-merging: full-tier (stride 32) + lone partial group\n");
}

// ── The run walk is not bounded by the window ──
//
// trRilRendRail compares the types of the records AFTER the window without looking at the
// count (BinaryNinja + Ghidra, 0x205e86..0x205eba); only the outer loop stops at the window.
// 40 identical type-0 rails at tier 5, window of 20: with the table readable past the window
// (railAvailable = 40) the first group walks to the cap and is a FULL 32-record run (far-full
// scale 2*(5-3) = 4); without it (railAvailable = 0, the host-safe default) the walk is cut at
// the window: a partial group of 20 (far-partial scale 2*(20/32)*(5-3) = 2.5).
static void test_run_walk_past_window() {
    const int N = 40;
    RAIL_TAG* rails = new RAIL_TAG[N + 1]();   // +1: the endRail read of a group ending at the table end
    for (int i = 0; i < N; ++i) {
        rails[i].z = 100.0f + i;
        rails[i].rail_type_flags = 0;
    }
    const int TBL = 64;
    uint8_t tbl[TBL] = {};
    for (int i = 0; i < TBL; ++i) tbl[i] = static_cast<uint8_t>(0x20 + i);
    const int ASM = 65536;
    uint32_t* asmTbl = new uint32_t[ASM];
    for (int i = 0; i < ASM; ++i) asmTbl[i] = 0x20000u + (uint32_t)i;

    TrackRenderState st{};
    st.rail = rails; st.railCount = 20;
    st.basePos = ALVector{0, 0, 0}; st.viewType = 0; st.viewMatrix = identity44();
    st.modelTable = tbl; st.modelTableMax = TBL;
    st.assembleTable = asmTbl; st.modelMax = 65535;
    setBaseColor(st.baseColor, 1.0f); st.winGroup = 1;

    st.railAvailable = N;
    clearModelCommands();
    trackRendRail(st);
    const std::vector<DALModelCommand>& q = modelCommandList();
    check(q.size() == 1, "walk past the window: one group (got %zu)", q.size());
    if (q.size() == 1) check(q[0].scaleZ == 4.0f, "walk past the window: full-tier run (got %f)", q[0].scaleZ);

    st.railAvailable = 0;
    clearModelCommands();
    trackRendRail(st);
    const std::vector<DALModelCommand>& q2 = modelCommandList();
    check(q2.size() == 1, "host-safe window bound: one group (got %zu)", q2.size());
    if (q2.size() == 1)
        check(std::fabs(q2[0].scaleZ - 2.5f) < 1e-5f, "host-safe window bound: partial run of 20 (got %f)", q2[0].scaleZ);
    delete[] rails; delete[] asmTbl;
    printf("[PASS] run walk past the window (railAvailable) + host-safe window bound\n");
}

// ── Model-index bounds: an out-of-range model index emits no command ──
static void test_model_bounds() {
    RAIL_TAG rail{0, 0, 10, 0, 0};
    uint8_t tbl[8] = {0xFF, 0xFF, 0, 0, 0, 0, 0, 0};  // int16@0 = 0xFFFF = -1
    TrackRenderState st{};
    st.rail = &rail; st.railCount = 1;
    st.basePos = ALVector{0, 0, 0}; st.viewType = 0; st.viewMatrix = identity44();
    st.modelTable = tbl; st.modelTableMax = 8;
    st.assembleTable = nullptr; st.modelMax = 100;
    setBaseColor(st.baseColor, 1.0f); st.winGroup = 1;
    clearModelCommands();
    trackRendRail(st);
    check(modelCommandCount() == 0, "out-of-range model index emits nothing");
    printf("[PASS] model-index bounds: negative index clamps (no command)\n");
}


// ── trRil*Model leaves (0x2074e8/0x207514/0x207584/0x2075dc) ───────────────
// These are the rail-family MODEL leaves that bind the original's process
// globals (HwgpMain, _RailModelDatHead, _OkiModelDatHead,
// _SectionTextureDatHead, _SystemTime, _SysCount) and funnel into the
// tdb_render.h PdbRend* family. The PdbRend*/TdbRend* logic is already
// locked by gfx_tdb_render_test; here we lock the WRAPPER dispatch:
//   trRilRendRailModel   -> PdbRendModel0_R (DB2_R, [1]/[3]/[7])
//   trRilRendWallModel   -> flag!=0x80 ? PdbRendModelA : PdbRendModel
//   trRilRendWallModel2  -> flag!=0x80 ? PdbRendA : PdbRend   (direct tag)
//   trRilRendOkiModel    -> same as trRilRendWallModel
static void test_ril_model_leaves() {
    const size_t REGION = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host
    using lowfx::u32;  // aborts when an address does not fit 32 bits
    auto writeU16LE = [](uint8_t* p, uint16_t v) {
        p[0] = static_cast<uint8_t>(v); p[1] = static_cast<uint8_t>(v >> 8);
    };
    auto rawBase = [&](int pass) -> uint8_t* { return region + (pass + 1) * 0x1000; };
    std::memset(region, 0xAB, 0x20000);
    // 3 passes, each count=1 with a DISTINCT texture (texIdx pass-1) and
    // per-pass uv — each pass transmits its own TXM (no cross-pass dedup).
    // Header sizes: p1 b0=2 even -> 0x90, p2 b0=3 odd -> 0x10, p3 b0=0 even -> 0x90.
    const uint16_t uvOx[4] = {0, 0x1122, 0x5566, 0x99aa};
    const uint16_t uvOy[4] = {0, 0x3344, 0x7788, 0xbbcc};
    const uint8_t b0[4] = {0, 0x02, 0x03, 0x00};
    for (int pass = 1; pass <= 3; ++pass) {
        rawBase(pass)[0] = b0[pass]; rawBase(pass)[1] = 0x01;
        writeU16LE(rawBase(pass) + 2, static_cast<uint16_t>(pass - 1));  // texIdx
        writeU16LE(rawBase(pass) + 4, uvOx[pass]);
        writeU16LE(rawBase(pass) + 6, uvOy[pass]);
    }
    // A DAT container: 8-byte header ("dAT\0"+count) + (ptr,size) pairs in
    // the original's 8-byte layout (uint32_t ptr + uint32_t size). Mirrors
    // the tdb test's DatContainer (test-local, not in the headers).
    struct DatC {
        uint8_t header[8];
        Db2Pair pairs[8];
    };
    static_assert(sizeof(DatC::header) == 8, "DAT header is 8 bytes");
    auto asDat = [](void* p) -> DatC* { return reinterpret_cast<DatC*>(p); };
    // passTable (DAT): pairs[1..3] -> raw pass buffers.
    DatC* passTable = asDat(region + 0x20000 - 0x100);
    std::memset(passTable, 0, sizeof(*passTable));
    passTable->header[0] = 'd'; passTable->header[1] = 'A';
    passTable->header[2] = 'T'; passTable->header[3] = 0;
    for (int pass = 1; pass <= 3; ++pass)
        passTable->pairs[pass] = {u32(rawBase(pass)), 0x40};
    // modelTable (DAT): pairs[0] -> passTable.
    DatC* modelTable = asDat(region + 0x20000 - 0x200);
    std::memset(modelTable, 0, sizeof(*modelTable));
    modelTable->header[0] = 'd'; modelTable->header[1] = 'A';
    modelTable->header[2] = 'T'; modelTable->header[3] = 0;
    modelTable->pairs[0] = {u32(passTable), 0x100};
    // 3 distinct TXM records (one per texIdx) + the texture pass table.
    auto txmAt = [&](int i) -> uint8_t* { return region + 0x1000 + i * 0x40; };
    for (int i = 0; i < 3; ++i) {
        uint8_t* t = txmAt(i);
        std::memset(t, 0xAB, 0x40);
        t[0] = 0x4c; t[1] = 0xff; t[9] = 0;  // valid format, stamp 0
    }
    DatC* texTable = asDat(region + 0x20000 - 0x300);
    std::memset(texTable, 0, sizeof(*texTable));
    texTable->header[0] = 'd'; texTable->header[1] = 'A';
    texTable->header[2] = 'T'; texTable->header[3] = 0;
    for (int i = 0; i < 3; ++i)
        texTable->pairs[i] = {u32(txmAt(i)), 0};  // size = cache slot (0)

    static uint32_t winArray[16];
    for (int i = 0; i < 16; ++i) winArray[i] = 0x200 + i;
    WinGroup wg{winArray};
    ALMatrix mat{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) mat.m[r][c] = 10.0f * r + c + 0.25f;

    const uint32_t expHdr[4] = {0, 0x90, 0x10, 0x90};

    auto resetTex = [&]() {
        for (int i = 0; i < 3; ++i) {
            txmAt(i)[9] = 0;
            texTable->pairs[i].size = 0;
        }
    };

    // (a) trRilRendRailModel -> PdbRendModel0_R: DB2_R, [1]/[3]/[7], no texture.
    resetTex();
    clearDb2Commands(); clearTxmTrans();
    trRilRendRailModel(wg, mat, 0, modelTable);
    check(db2CommandCount() == 3, "railModel: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = db2CommandList()[pass - 1];
            check(c.variant == DB2_R, "railModel: DB2_R (got %u)", c.variant);
            check(c.win == expWin[pass], "railModel: win (got 0x%x)", c.win);
            check(c.data == rawBase(pass) + expHdr[pass],
                  "railModel: data (header 0x%x)", expHdr[pass]);
        }
        check(txmTransCount() == 0, "railModel: no texture (got %zu)", txmTransCount());
    }

    // (b) trRilRendWallModel flag=0x80 -> PdbRendModel (textured, base windows):
    //     DB2_BASE [1]/[3]/[7] + one texture packet per pass (stamp mismatch).
    resetTex();
    clearDb2Commands(); clearTxmTrans();
    trRilRendWallModel(wg, mat, 0, 0x80, modelTable, texTable, 1, 9);
    check(db2CommandCount() == 3, "wallModel 0x80: 3 commands (got %zu)", db2CommandCount());
    check(txmTransCount() == 3, "wallModel 0x80: 3 txm packets (got %zu)", txmTransCount());
    if (db2CommandCount() == 3 && txmTransCount() == 3) {
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass) {
            const Db2Command& c = db2CommandList()[pass - 1];
            check(c.variant == DB2_BASE, "wallModel 0x80: variant (got %u)", c.variant);
            check(c.win == expWin[pass], "wallModel 0x80: win (got 0x%x)", c.win);
            check(txmTransList()[pass - 1].win == winArray[0],
                  "wallModel 0x80: texWin = win[0]");
            check(txmTransList()[pass - 1].uvOx == uvOx[pass],
                  "wallModel 0x80: uvOx (got %x)", txmTransList()[pass - 1].uvOx);
        }
        for (int i = 0; i < 3; ++i)
            check(texTable->pairs[i].size == 9,
                  "wallModel 0x80: cache slot %d = _SysCount", i);
    }

    // (c) trRilRendWallModel flag=0 -> PdbRendModelA: all passes to [5].
    resetTex();
    clearDb2Commands(); clearTxmTrans();
    trRilRendWallModel(wg, mat, 0, 0, modelTable, texTable, 1, 9);
    check(db2CommandCount() == 3, "wallModel 0: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == winArray[5],
                  "wallModel 0: win[5] (got 0x%x)", db2CommandList()[pass - 1].win);
        check(txmTransCount() == 3, "wallModel 0: 3 txm packets (got %zu)", txmTransCount());
    }

    // (d) trRilRendWallModel2 flag=0x80 -> PdbRend (DIRECT tag): [1]/[3]/[7].
    resetTex();
    clearDb2Commands(); clearTxmTrans();
    trRilRendWallModel2(wg, mat, passTable, 0x80, texTable, 1, 9);
    check(db2CommandCount() == 3, "wallModel2 0x80: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == expWin[pass],
                  "wallModel2 0x80: win (got 0x%x)", db2CommandList()[pass - 1].win);
        check(txmTransCount() == 3, "wallModel2 0x80: 3 txm packets (got %zu)", txmTransCount());
    }
    // (e) trRilRendWallModel2 flag=0 -> PdbRendA: all passes to [5].
    resetTex();
    clearDb2Commands(); clearTxmTrans();
    trRilRendWallModel2(wg, mat, passTable, 0, texTable, 1, 9);
    check(db2CommandCount() == 3, "wallModel2 0: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == winArray[5],
                  "wallModel2 0: win[5] (got 0x%x)", db2CommandList()[pass - 1].win);
    }

    // (f) trRilRendOkiModel: identical dispatch to trRilRendWallModel.
    resetTex();
    clearDb2Commands(); clearTxmTrans();
    trRilRendOkiModel(wg, mat, 0, 0x80, modelTable, texTable, 1, 9);
    check(db2CommandCount() == 3, "okiModel 0x80: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        const uint32_t expWin[4] = {0, winArray[1], winArray[3], winArray[7]};
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == expWin[pass],
                  "okiModel 0x80: win (got 0x%x)", db2CommandList()[pass - 1].win);
    }
    resetTex();
    clearDb2Commands(); clearTxmTrans();
    trRilRendOkiModel(wg, mat, 0, 1, modelTable, texTable, 1, 9);
    check(db2CommandCount() == 3, "okiModel 1: 3 commands (got %zu)", db2CommandCount());
    if (db2CommandCount() == 3) {
        for (int pass = 1; pass <= 3; ++pass)
            check(db2CommandList()[pass - 1].win == winArray[5],
                  "okiModel 1: win[5] (got 0x%x)", db2CommandList()[pass - 1].win);
    }

    lowfx::lowFree(region, REGION);
    printf("[PASS] trRil*Model leaves: dispatch + texture transmission\n");
}

int main() {
    test_rail_tag_layout();
    test_lod_constants();
    test_tier_model_scale();
    test_view_order_pin();
    test_run_merge();
    test_run_walk_past_window();
    test_model_bounds();
    test_ril_model_leaves();
    printf("gfx_track_render_test: all checks passed\n");
    return 0;
}
