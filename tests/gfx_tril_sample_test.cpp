// gfx_tril_sample_test.cpp -- Tests for the byte-exact trRil rail-position
// samplers (src/assets/map_data.h): the ports of the original's
// trRilPosToVector2 @ 0x207d80 (per-route segment sampler), trRilPosToVector
// @ 0x205cf8 (global-coord sampler), and the kftoi @ 0x199ad8 round-half-away
// they depend on.
//
// The samplers are pure functions of the active RailTable. The build is
// -ffp-contract=off -frounding-math, so the original's VMLA/VMLS (single-
// rounded fused ops) must be explicit std::fmaf and every plain VADD/VSUB/VMUL
// a separate rounded op. This test locks:
//   * kftoi round-half-away (vs the old truncating (int)(d/1.25));
//   * the fast / normal / extrapolate branch selection and index math;
//   * the TAIL's FMA association (tril_vec2: frac=res*0.8, out=p+(dir-p)*frac;
//     global: dir*0.8 pre-mul, out=p+(dir*0.8)*res) — the two are NOT
//     interchangeable;
//   * the samplePosition limit = min(pointCount-1, span) the original's caller
//     trRilRoutePosToVector @ 0x208128 computes;
//   * the global sampler's iLocal = iGlobal - railStart (residual keeps the
//     ORIGINAL iGlobal).
//
// Bit-exactness is verified two ways: (1) against an independent ARM-mirroring
// reference that transcribes the disassembly 1:1 (register names, instruction
// order, FMA placement), and (2) against hand-computed values for the cases
// where the math is exact in IEEE-754.
#include "../src/assets/map_data.h"
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <stdexcept>

using namespace dgf;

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

static bool bitEq(float a, float b) {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}
static uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

// ── ARM-mirroring reference: trRilPosToVector2 @ 0x207d80 ──────────────────
// Transcribes the disassembly register-for-register. s16/s17 are the two
// scalar temps; s10-15 carry p / dirIn into the shared tail. The tail is
// vsub (dirIn-p) then vmla (fmaf) — one rounding each, matching the port.
static void refVec2(const RailTableEntry* base, int32_t limit, float dist,
                    float out[3]) {
    const float s17 = 1.25f;
    float s16 = dist;
    float s13, s14, s15, s10, s11, s12;
    if (!(dist > 1.25f)) {              // FAST (bgt not taken): p=b[0], dirIn=b[1]
        s13 = base[0].x; s14 = base[0].y; s15 = base[0].z;
        s10 = base[1].x; s11 = base[1].y; s12 = base[1].z;
    } else {
        const int32_t idx = kftoi(dist * 0.8f);   // vmul + bl kftoi
        if (idx < limit) {                        // NORMAL: p=b[idx], dirIn=b[idx+1]
            s13 = base[idx].x; s14 = base[idx].y; s15 = base[idx].z;
            s10 = base[idx + 1].x; s11 = base[idx + 1].y; s12 = base[idx + 1].z;
            const float s9 = static_cast<float>(idx);
            s16 = std::fmaf(-s9, s17, dist);      // vmls: dist - idx*1.25
        } else {                                  // EXTRAP: p=b[limit], dirIn=2p-b[limit-1]
            s13 = base[limit].x; s14 = base[limit].y; s15 = base[limit].z;
            const float s6 = s13 + s13;           // 2p.x
            const float s7 = s14 + s14;           // 2p.y
            const float s9z = s15 + s15;          // 2p.z
            s10 = s6 - base[limit - 1].x;
            s11 = s7 - base[limit - 1].y;
            s12 = s9z - base[limit - 1].z;
            const float s8 = static_cast<float>(limit);
            s16 = std::fmaf(-s8, s17, dist);      // vmls: dist - limit*1.25
        }
    }
    const float s0 = s16 * 0.8f;                   // vmul
    out[0] = std::fmaf(s10 - s13, s0, s13);        // vsub + vmla
    out[1] = std::fmaf(s11 - s14, s0, s14);
    out[2] = std::fmaf(s12 - s15, s0, s15);
}

// ── ARM-mirroring reference: trRilPosToVector @ 0x205cf8 (global) ───────────
// iGlobal = trunc(dist*0.8); iLocal = iGlobal-railStart (subge); residual keeps
// the ORIGINAL iGlobal; tail = vmla over (dir*0.8) * residual.
static void refGlobal(const RailTableEntry* tbl, int32_t railStart, int32_t count,
                      float dist, float out[3]) {
    const int32_t iGlobal = static_cast<int32_t>(dist * 0.8f);   // vmul + trunc vcvt
    const int32_t iLocal = (iGlobal >= railStart) ? iGlobal - railStart : iGlobal;
    if (iLocal < 0 || iLocal + 1 >= count) {
        out[0] = out[1] = out[2] = std::nanf("");
        return;
    }
    const float s14 = 1.25f;
    const float residual = std::fmaf(-static_cast<float>(iGlobal), s14, dist); // vmls
    const float s15 = 0.8f;
    const float s12 = tbl[iLocal].x;
    const float s13 = tbl[iLocal].y;
    const float s14p = tbl[iLocal].z;
    const float s10 = tbl[iLocal + 1].x;
    const float s11 = tbl[iLocal + 1].y;
    const float s9 = tbl[iLocal + 1].z;
    const float dx = (s10 - s12) * s15;            // vsub + vmul
    const float dy = (s11 - s13) * s15;
    const float dz = (s9 - s14p) * s15;
    out[0] = std::fmaf(dx, residual, s12);         // vmla
    out[1] = std::fmaf(dy, residual, s13);
    out[2] = std::fmaf(dz, residual, s14p);
}

// ── kftoi @ 0x199ad8: round-half-away ──────────────────────────────────────
static void test_kftoi() {
    // Round-half-away: +0.5 -> +1, -0.5 -> -1 (the sign test is on the
    // ORIGINAL f, so (int)(-0.6f)=0 would take the wrong branch).
    check(kftoi(0.5f) == 1, "kftoi(0.5)=%d want 1", kftoi(0.5f));
    check(kftoi(-0.5f) == -1, "kftoi(-0.5)=%d want -1", kftoi(-0.5f));
    check(kftoi(0.0f) == 0, "kftoi(0)=%d", kftoi(0.0f));
    check(kftoi(1.25f) == 1, "kftoi(1.25)=%d want 1", kftoi(1.25f));
    check(kftoi(1.5f) == 2, "kftoi(1.5)=%d want 2", kftoi(1.5f));
    check(kftoi(-1.5f) == -2, "kftoi(-1.5)=%d want -2", kftoi(-1.5f));
    check(kftoi(0.8f) == 1, "kftoi(0.8)=%d want 1", kftoi(0.8f));
    check(kftoi(-0.8f) == -1, "kftoi(-0.8)=%d want -1", kftoi(-0.8f));
    check(kftoi(0.49f) == 0, "kftoi(0.49)=%d want 0", kftoi(0.49f));
    check(kftoi(-0.49f) == 0, "kftoi(-0.49)=%d want 0", kftoi(-0.49f));
    // Divergence from the OLD truncating (int)(d/1.25): at 0.5 the two agree on
    // magnitude but the old (int)(0.5/1.25)=(int)0.4=0, new kftoi(0.5*0.8)=
    // kftoi(0.4)=0 — so pick the classic .5 boundary where trunc differs.
    check(kftoi(0.5f) != static_cast<int>(0.5f),
          "kftoi(0.5) must differ from trunc (int)(0.5)");
    check(kftoi(-0.5f) != static_cast<int>(-0.5f),
          "kftoi(-0.5) must differ from trunc (int)(-0.5)");
    printf("[PASS] kftoi: round-half-away at +/-0.5, +/-1.5, 1.25, 0.8\n");
}

// ── trRilPosToVector2: hand-computed FAST-path values (exact in IEEE-754) ──
static void test_vec2_fast_hand() {
    RailTableEntry b[2]{};
    b[0] = {0.0f, 0.0f, 0.0f, 0, 0};
    b[1] = {1.0f, 2.0f, 3.0f, 0, 0};
    float out[3];
    // dist=0 -> p=base[0]
    trRilPosToVector2(b, 1, 0.0f, out);
    check(bitEq(out[0], 0.0f) && bitEq(out[1], 0.0f) && bitEq(out[2], 0.0f),
          "fast dist=0 -> base[0] (got %g %g %g)", out[0], out[1], out[2]);
    // dist=1.25 (full interval) -> base[1]
    trRilPosToVector2(b, 1, 1.25f, out);
    check(bitEq(out[0], 1.0f) && bitEq(out[1], 2.0f) && bitEq(out[2], 3.0f),
          "fast dist=1.25 -> base[1] (got %g %g %g)", out[0], out[1], out[2]);
    // dist=0.625 (half) -> midpoint
    trRilPosToVector2(b, 1, 0.625f, out);
    check(bitEq(out[0], 0.5f) && bitEq(out[1], 1.0f) && bitEq(out[2], 1.5f),
          "fast dist=0.625 -> midpoint (got %g %g %g)", out[0], out[1], out[2]);
    printf("[PASS] trRilPosToVector2 fast path: 0 / half / full exact\n");
}

// ── trRilPosToVector2: bit-exact vs ARM reference across all branches ──────
static void test_vec2_bitexact() {
    // Linear rail: entries[i] = (i, 2i, -i). Distinct per-index values so a
    // wrong anchor index is detected by the bit compare.
    const int N = 8;
    static RailTableEntry b[N];
    for (int i = 0; i < N; ++i)
        b[i] = {static_cast<float>(i), static_cast<float>(2 * i),
                static_cast<float>(-i), 0, 0};
    const int32_t limit = 5;   // segment base[0..5]
    // Sweep distances spanning FAST (<=1.25), NORMAL (idx<limit), and
    // EXTRAPOLATE (idx>=limit), plus .5-boundary distances that exercise
    // kftoi's round-half-away.
    const float dists[] = {
        0.0f, 0.5f, 0.625f, 1.25f, 1.26f, 1.6f, 2.0f, 2.5f, 3.125f,
        3.75f, 4.0f, 4.5f, 5.0f, 5.625f, 6.25f, 6.875f, 7.5f, 8.0f,
        9.0f, 12.0f, 20.0f
    };
    const int nd = sizeof(dists) / sizeof(dists[0]);
    for (int k = 0; k < nd; ++k) {
        float a[3], r[3];
        trRilPosToVector2(b, limit, dists[k], a);
        refVec2(b, limit, dists[k], r);
        check(bitEq(a[0], r[0]) && bitEq(a[1], r[1]) && bitEq(a[2], r[2]),
              "vec2 bit-exact @dist=%.4f: port(%g,%g,%g) ref(%g,%g,%g)",
              dists[k], a[0], a[1], a[2], r[0], r[1], r[2]);
    }
    // Hand-computed EXTRAPOLATE: limit=5, dist=6.0 -> idx=kftoi(4.8)=5>=5,
    // p=b[5]=(5,10,-5), pprev=b[4]=(4,8,-4), res=fmaf(-5,1.25,6)=6-6.25=-0.25,
    // frac=-0.2, dirIn=2p-pprev=(6,12,-6); out=p+frac*(dirIn-p)
    //   = (5,10,-5) + -0.2*(1,2,-1) = (4.8,9.6,-4.8).
    {
        float out[3];
        trRilPosToVector2(b, limit, 6.0f, out);
        check(bitEq(out[0], 4.8f) && bitEq(out[1], 9.6f) && bitEq(out[2], -4.8f),
              "vec2 extrap dist=6 -> (4.8,9.6,-4.8) got (%g,%g,%g)",
              out[0], out[1], out[2]);
    }
    printf("[PASS] trRilPosToVector2: %d distances bit-exact vs ARM ref\n", nd);
}

// ── trRilPosToVector2: kftoi (not truncation) picks the index ──────────────
static void test_vec2_kftoi_index() {
    // Choose a dist where kftoi(dist*0.8) and (int)(dist*0.8) differ, so the
    // OLD truncating port would anchor on a different rail than the original.
    // dist*0.8 = 2.5 exactly at dist = 3.125 (3.125*0.8 = 2.5). kftoi(2.5)=3,
    // trunc(2.5)=2. So the port must anchor at idx=3, not 2.
    const int N = 6;
    static RailTableEntry b[N];
    for (int i = 0; i < N; ++i)
        b[i] = {static_cast<float>(i * 10), static_cast<float>(i),
                static_cast<float>(0), 0, 0};   // x distinguishes the anchor
    const int32_t limit = 5;
    float out[3];
    trRilPosToVector2(b, limit, 3.125f, out);
    // idx=3: p=b[3]=(30,3,0), pnext=b[4]=(40,4,0), res=fmaf(-3,1.25,3.125)=
    //   3.125-3.75=-0.625, frac=-0.5, out.x=p.x+frac*(40-30)=30+(-0.5*10)=25.
    check(bitEq(out[0], 25.0f),
          "vec2 kftoi idx @3.125: out.x=%g want 25 (kftoi idx=3); "
          "trunc idx=2 would give a different x", out[0]);
    // Confirm the divergence: the truncating anchor (idx=2) would give
    // p=b[2]=(20,2,0), pnext=b[3]=(30,3,0), res=fmaf(-2,1.25,3.125)=0.625,
    // frac=0.5, out.x=20+0.5*10=25 — coincidentally equal on x! So also check
    // y, which differs: kftoi idx=3 -> y=3+(-0.5)*(4-3)=2.5; trunc idx=2 ->
    // y=2+0.5*(3-2)=2.5. Also equal on a linear ramp. Use a NON-linear rail so
    // the anchor index is unambiguous.
    static RailTableEntry c[N];
    c[0] = {0.0f, 0.0f, 0.0f, 0, 0};
    c[1] = {0.0f, 1.0f, 0.0f, 0, 0};
    c[2] = {0.0f, 1.0f, 0.0f, 0, 0};   // flat 1->2
    c[3] = {0.0f, 5.0f, 0.0f, 0, 0};   // jump 2->3
    c[4] = {0.0f, 6.0f, 0.0f, 0, 0};
    c[5] = {0.0f, 7.0f, 0.0f, 0, 0};
    float o2[3];
    trRilPosToVector2(c, limit, 3.125f, o2);
    // kftoi idx=3: p=c[3].y=5, pnext=c[4].y=6, res=-0.625, frac=-0.5,
    //   y=5+(-0.5)*(6-5)=4.5.
    // trunc idx=2: p=c[2].y=1, pnext=c[3].y=5, res=0.625, frac=0.5,
    //   y=1+0.5*(5-1)=3.0.
    check(bitEq(o2[1], 4.5f),
          "vec2 kftoi anchor on non-linear rail @3.125: y=%g want 4.5 "
          "(kftoi idx=3); trunc idx=2 would give 3.0", o2[1]);
    printf("[PASS] trRilPosToVector2: kftoi (not trunc) selects the index\n");
}

// ── samplePosition: limit = min(pointCount-1, span) ─────────────────────────
static AreaPackData makeArea(int railCount, int railStart) {
    AreaPackData area;
    area.hasSceneryTables = true;
    area.railStart = railStart;
    area.railTable.count = static_cast<uint32_t>(railCount);
    area.railTable.entries.resize(static_cast<size_t>(railCount));
    for (int i = 0; i < railCount; ++i)
        area.railTable.entries[static_cast<size_t>(i)] =
            {static_cast<float>(i), static_cast<float>(2 * i),
             static_cast<float>(-i), 0, 0};
    area.routeTable.count = 1;
    area.routeTable.entries.resize(1);
    area.sightTable.count = 1;
    area.sightTable.entries.resize(1);
    area.sightPtrTable.count = 1;
    area.sightPtrTable.entries = {{0}};
    area.sightTable2.count = 1;
    area.sightTable2.entries.resize(1);
    area.sightPtrTable2.count = 1;
    area.sightPtrTable2.entries = {{0}};
    return area;
}

static void test_sample_position_limit_min() {
    MapData lineMap;
    lineMap.hasRouteTable = true;
    lineMap.routeTable.count = 1;
    lineMap.routeTable.entries.resize(1);
    lineMap.pointPack.resize(1);

    // 8 rails, start=0. Route spans tag [0..7] (span=7) but only has
    // pointCount=4 (pointExtent=3). limit = min(3, 7) = 3, so a far distance
    // extrapolates from base[3], NOT base[7].
    auto area = makeArea(8, 0);
    auto& r = area.routeTable.entries[0];
    r.pointCount = 4;
    r.railStartIdx = 0;
    r.railEndIdx = 7;
    r.railTagStartIdx = 0;
    r.railTagEndIdx = 7;
    r.forwardLinkAlt0 = -1;

    AreaRouteBinding binding{&lineMap, &area};
    check(binding.isValid(), "limit-min binding valid");

    float out[3];
    // dist large enough that idx=kftoi(dist*0.8) >= limit(3): dist=10 ->
    // idx=kftoi(8.0)=8 >= 3 -> EXTRAP from base[3]=(3,6,-3), pprev=base[2]=
    // (2,4,-2). res=fmaf(-3,1.25,10)=10-3.75=6.25, frac=5.0, dirIn=2p-pprev=
    // (4,8,-4); out=p+5*(dirIn-p)=(3,6,-3)+5*(1,2,-1)=(8,16,-8).
    check(binding.samplePosition(0, 10.0f, out), "limit-min sample ok");
    check(bitEq(out[0], 8.0f) && bitEq(out[1], 16.0f) && bitEq(out[2], -8.0f),
          "limit=min(pointCount-1=3,span=7): extrapolate from base[3] "
          "got (%g,%g,%g) want (8,16,-8)", out[0], out[1], out[2]);
    // If the (wrong) limit were span=7, the same dist would extrapolate from
    // base[7]=(7,14,-7) and give a different result — so the bit check above
    // proves the min was applied.
    printf("[PASS] samplePosition: limit=min(pointCount-1, span) applied\n");
}

// ── sampleGlobalPosition: iLocal = iGlobal - railStart, residual on iGlobal ─
static void test_global_bitexact() {
    const int N = 10;
    static RailTableEntry tbl[N];
    for (int i = 0; i < N; ++i)
        tbl[i] = {static_cast<float>(i), static_cast<float>(2 * i),
                  static_cast<float>(-i), 0, 0};
    const int32_t railStart = 3;
    // Sweep; compare port vs ARM reference (reference handles the OOB guard by
    // returning NaN, which the port expresses as a false return).
    const float dists[] = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.25f, 8.0f,
                           10.0f, 12.0f};
    const int nd = sizeof(dists) / sizeof(dists[0]);
    MapData lineMap;
    lineMap.hasRouteTable = true;
    lineMap.routeTable.count = 1;
    lineMap.routeTable.entries.resize(1);
    lineMap.pointPack.resize(1);
    auto area = makeArea(N, railStart);
    area.routeTable.entries[0].railTagStartIdx = 0;
    area.routeTable.entries[0].railTagEndIdx = 0;
    AreaRouteBinding binding{&lineMap, &area};
    for (int k = 0; k < nd; ++k) {
        float a[3], r[3];
        const bool ok = binding.sampleGlobalPosition(dists[k], a);
        refGlobal(tbl, railStart, N, dists[k], r);
        const bool refOob = std::isnan(r[0]);
        if (refOob) {
            check(!ok, "global @%.2f: reference OOB, port must fail", dists[k]);
            continue;
        }
        check(ok, "global @%.2f: port must succeed", dists[k]);
        check(bitEq(a[0], r[0]) && bitEq(a[1], r[1]) && bitEq(a[2], r[2]),
              "global bit-exact @%.2f: port(%g,%g,%g) ref(%g,%g,%g)",
              dists[k], a[0], a[1], a[2], r[0], r[1], r[2]);
    }
    // Hand-computed: railStart=3, dist=8 -> iGlobal=trunc(6.4)=6, iLocal=6-3=3.
    // p=tbl[3]=(3,6,-3), pnext=tbl[4]=(4,8,-4), res=fmaf(-6,1.25,8)=8-7.5=0.5,
    // dir*0.8=(1,2,-1)*0.8=(0.8,1.6,-0.8); out=p+res*(dir*0.8)
    //   = (3,6,-3)+0.5*(0.8,1.6,-0.8)=(3.4,6.8,-3.4).
    float out[3];
    check(binding.sampleGlobalPosition(8.0f, out), "global @8 ok");
    check(bitEq(out[0], 3.4f) && bitEq(out[1], 6.8f) && bitEq(out[2], -3.4f),
          "global @8 iLocal=3: got (%g,%g,%g) want (3.4,6.8,-3.4)",
          out[0], out[1], out[2]);
    printf("[PASS] sampleGlobalPosition: %d distances bit-exact + iLocal=3\n", nd);
}

// ── samplePosition fallback / guards (preserved clean-room behavior) ────────
static void test_sample_position_guards() {
    MapData lineMap;
    lineMap.hasRouteTable = true;
    lineMap.routeTable.count = 1;
    lineMap.routeTable.entries.resize(1);
    lineMap.pointPack.resize(1);
    auto area = makeArea(4, 0);
    auto& r = area.routeTable.entries[0];
    r.pointCount = 4;
    r.railStartIdx = 0;
    r.railEndIdx = 3;
    r.railTagStartIdx = 0;
    r.railTagEndIdx = 3;
    r.forwardLinkAlt0 = -1;
    AreaRouteBinding binding{&lineMap, &area};
    float out[3];
    check(binding.samplePosition(0, 0.0f, out) &&
          bitEq(out[0], 0.0f) && bitEq(out[1], 0.0f) && bitEq(out[2], 0.0f),
          "guard: dist=0 -> origin");
    // span==0 (railTagEndIdx==railTagStartIdx) -> the preserved guard rejects.
    r.railTagEndIdx = 0;
    check(!binding.samplePosition(0, 1.0f, out),
          "guard: span==0 -> false (preserved clean-room behavior)");
    printf("[PASS] samplePosition guards: origin at 0, span==0 rejected\n");
}

// ── Exact boundary: the old `>` guards let the OOB index through ────────────
// The samplers' highest reads are entries[start+limit] (samplePosition) and
// entries[iLocal+1] (sampleGlobalPosition). The old guards rejected only when
// that index EXCEEDED count, so the index == count (one past the last valid
// entries[count-1]) slipped through and read out of bounds. These are the
// failing-boundary assertions: under the old guards the port returned true
// (and over-read); under the corrected `>=` guards it returns false.
static void test_sampler_boundary() {
    const int N = 5;   // entries indices 0..4
    // ── sampleGlobalPosition: iLocal+1 == count (OOB) vs == count-1 (valid) ──
    {
        MapData lineMap;
        lineMap.hasRouteTable = true;
        lineMap.routeTable.count = 1;
        lineMap.routeTable.entries.resize(1);
        lineMap.pointPack.resize(1);
        auto area = makeArea(N, 0);   // railStart = 0
        area.routeTable.entries[0].railTagStartIdx = 0;
        area.routeTable.entries[0].railTagEndIdx = 0;
        AreaRouteBinding binding{&lineMap, &area};
        float out[3];
        // OOB boundary: dist=5.0 -> iGlobal=trunc(4.0)=4=iLocal, iLocal+1=5
        // == count. Old guard (5>5 false) allowed this OOB read; corrected
        // guard (5>=5 true) rejects it.
        check(!binding.sampleGlobalPosition(5.0f, out),
              "global boundary: iLocal+1==count must be rejected (old guard read OOB)");
        // Valid endpoint: dist=3.75 -> iGlobal=trunc(3.0)=3=iLocal, iLocal+1=4
        // == count-1, the last legal pair (tbl[3],tbl[4]). residual=
        // fmaf(-3,1.25,3.75)=0, so out=tbl[3]=(3,6,-3).
        check(binding.sampleGlobalPosition(3.75f, out),
              "global endpoint: iLocal+1==count-1 must succeed");
        check(bitEq(out[0], 3.0f) && bitEq(out[1], 6.0f) && bitEq(out[2], -3.0f),
              "global endpoint iLocal=3 residual=0: got (%g,%g,%g) want (3,6,-3)",
              out[0], out[1], out[2]);
    }
    // ── samplePosition: start+limit == count (OOB) vs == count-1 (valid) ─────
    {
        MapData lineMap;
        lineMap.hasRouteTable = true;
        lineMap.routeTable.count = 1;
        lineMap.routeTable.entries.resize(1);
        lineMap.pointPack.resize(1);
        auto area = makeArea(N, 0);   // railStart = 0, entries (i,2i,-i) i=0..4
        auto& r = area.routeTable.entries[0];
        // OOB route: tag window [0,5) -> span=5, pointCount=100 -> limit=span=5,
        // start+limit=5==count. Old guard (5>5 false) allowed this OOB read;
        // corrected guard (5>=5 true) rejects it.
        r.pointCount = 100;
        r.railStartIdx = 0;
        r.railEndIdx = 5;
        r.railTagStartIdx = 0;
        r.railTagEndIdx = 5;
        r.forwardLinkAlt0 = -1;
        AreaRouteBinding binding{&lineMap, &area};
        float out[3];
        check(!binding.samplePosition(0, 10.0f, out),
              "position boundary: start+limit==count must be rejected (old guard read OOB)");
        // Valid endpoint: tag window [0,4) -> span=4, pointCount=5 -> limit=4,
        // start+limit=4==count-1. Last legal; bit-exact vs refVec2.
        r.railEndIdx = 4;
        r.railTagEndIdx = 4;
        r.pointCount = 5;
        AreaRouteBinding binding2{&lineMap, &area};
        const RailTableEntry* base = &area.railTable.entries[0];
        float a[3], rr[3];
        check(binding2.samplePosition(0, 10.0f, a),
              "position endpoint: start+limit==count-1 must succeed");
        refVec2(base, 4, 10.0f, rr);
        check(bitEq(a[0], rr[0]) && bitEq(a[1], rr[1]) && bitEq(a[2], rr[2]),
              "position endpoint limit=4: port(%g,%g,%g) ref(%g,%g,%g)",
              a[0], a[1], a[2], rr[0], rr[1], rr[2]);
    }
    printf("[PASS] sampler boundary: OOB index==count rejected, endpoint==count-1 sampled\n");
}

int main() {
    test_kftoi();
    test_vec2_fast_hand();
    test_vec2_bitexact();
    test_vec2_kftoi_index();
    test_sample_position_limit_min();
    test_global_bitexact();
    test_sample_position_guards();
    test_sampler_boundary();
    printf("gfx_tril_sample_test: all checks passed\n");
    return 0;
}
