// Locks the InitViewVolumeVec (0x195445) port against the disassembly.
//
// InitViewVolumeVec (76 body instructions, 0x195444-0x195537, size 0xf4)
// sets the z component of the four vol* view-direction vectors, normalizes
// them (0x1991e4 -> imp 0x281e78: len = vsqrt(x*x; vmla z; vmla y) —
// t = x*x; t = fmaf(z,z,t); t = fmaf(y,y,t); len == 0 copy-through, else
// inv = 1/len; d = inv*a), crosses each against a fixed local axis
// (0x1991e0 -> imp 0x281d88, 18 insns: per component vmul then vnmls, i.e.
// two roundings: x = round(round(a.z*b.y) - b.z*a.y), etc., with r1 = a and
// r2 = b so dst = b × a — the PS2 reversed-operand order), then copies the
// four nvol* into the nvolvecs block and the 0x40-strided VU0_MEM_work
// slots (0x199168 -> imp 0x281c3c: plain 3-float copy).
//
// The block layout (base volLeft @ 0x6c7f6c, gapless, 0x1d0 bytes): vol
// +0x00..+0x3f, nvol +0x40..+0x7f, invol +0x80..+0xbf, nvolvecs
// +0xc0..+0xff, VU0_MEM_work +0x104 (0x40-strided slots).
//
// The lock here: (a) the exact view-volume block layout (the z-only writes
// to vol*, the untouched x/y, and the untouched bytes beyond +0x1cf);
// (b) exact bit-for-bit output for the exact-axis fixtures (unit z
// directions, both signs — all results are exactly representable, so the
// bits are known without any FP dependency; NOTE the cross z components
// come out -0.0 in the exact IEEE sequence: vmul +0 × -1 = -0 and the
// fused vnmls keeps it, so the locks pin the -0.0 sign bits too);
// (c) a generic fixture (d = 123.456789f, arbitrary directions) checked
// against an INDEPENDENT oracle that restates the confirmed per-component
// operation order (vmul + fused multiply-subtract, two roundings; the
// FMA-order length); (d) the len == 0 copy-through branch; (e) the
// unbound-seam no-op (null base -> the fixture is byte-untouched, no
// fault).
#include <cmath>
#include <initializer_list>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "graphics/init_view_volume_vec.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace {

// The view-volume block: 0x6c7f6c..0x6c813c (0x1d0 bytes); a 0x220-byte
// fixture gives slack beyond the block (the slack must stay untouched).
constexpr std::size_t kBlockBytes = 0x220;
float g_block[kBlockBytes / 4];
uint8_t* g_base = reinterpret_cast<uint8_t*>(g_block);

void fillSentinel() { std::memset(g_block, 0xC3, sizeof(g_block)); }
float* at(std::size_t off) { return reinterpret_cast<float*>(g_base + off); }

namespace iv = ivv_detail;

// ── Independent oracle (restates the disassembly-confirmed op order) ──────
// 0x281e78 normalize: t = x*x; t = fmaf(z,z,t); t = fmaf(y,y,t); len = sqrt.
void oracleNormalize(float* out, float x, float y, float z) {
    float t = x * x;
    t = fmaf(z, z, t);
    t = fmaf(y, y, t);
    const float len = std::sqrt(t);
    if (len == 0.0f) {
        out[0] = x;
        out[1] = y;
        out[2] = z;
        return;
    }
    const float inv = 1.0f / len;
    out[0] = inv * x;
    out[1] = inv * y;
    out[2] = inv * z;
}

// 0x281d88 cross: per component the vmul product (one rounding) then the
// vnmls fused multiply-subtract (one rounding); a = r1, b = r2, dst = b×a.
void oracleCross(float* dst, const float* a, const float* b) {
    float x = a[2] * b[1];
    x = fmaf(-b[2], a[1], x);
    float y = a[0] * b[2];
    y = fmaf(-b[0], a[2], y);
    float z = b[0] * a[1];
    z = fmaf(-a[0], b[1], z);
    dst[0] = x;
    dst[1] = y;
    dst[2] = z;
}

// Bit-exact 3-float compare (memcmp: -0.0f and +0.0f DO differ, as they
// must for a byte-exact lock).
void checkVec(const char* what, const float* p, float a, float b, float c) {
    uint32_t got[3];
    std::memcpy(got, p, 12);
    uint32_t exp[3];
    const float e[3] = {a, b, c};
    std::memcpy(exp, e, 12);
    if (std::memcmp(got, exp, 12) != 0) {
        std::printf("FAIL %s: got bits %08x %08x %08x, expected (%g, %g, %g)\n",
                    what, got[0], got[1], got[2],
                    (double)a, (double)b, (double)c);
        CHECK(false, what);
    }
}

uint32_t fbits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
void setVol(std::size_t off, float x, float y, float z) {
    at(off)[0] = x;
    at(off)[1] = y;
    at(off)[2] = z;
}

const float kSentinelZ = 9.9f;

}  // namespace

int main() {
    // ── 0. Unbound seam: null base -> no-op, the fixture is byte-untouched,
    // no fault.
    fillSentinel();
    iv::bindViewVolBase(nullptr);
    impl_InitViewVolumeVec(123.456789f);
    CHECK(g_base[0] == 0xC3, "unbound: base untouched");
    for (std::size_t i = 0; i < kBlockBytes; ++i) {
        if (g_base[i] != 0xC3) {
            CHECK(false, "unbound: base untouched (per-byte)");
            break;
        }
    }

    iv::bindViewVolBase(g_block);

    // ── 1. Exact-axis fixture, d = +1: every result is exactly representable.
    fillSentinel();
    setVol(iv::kVolLeftOff, 0.0f, 0.0f, kSentinelZ);
    setVol(iv::kVolRightOff, 0.0f, 0.0f, kSentinelZ);
    setVol(iv::kVolUpOff, 0.0f, 0.0f, kSentinelZ);
    setVol(iv::kVolDownOff, 0.0f, 0.0f, kSentinelZ);
    impl_InitViewVolumeVec(1.0f);

    // z writes: bit-identical 1.0f; x/y untouched (0.0f).
    for (std::size_t off : {iv::kVolLeftOff, iv::kVolRightOff, iv::kVolUpOff,
                            iv::kVolDownOff}) {
        checkVec("vol* (d=1)", at(off), 0.0f, 0.0f, 1.0f);
    }
    // nvol* = normalize((0,0,1)) = (0,0,1) exactly.
    for (std::size_t off : {iv::kNvolLeftOff, iv::kNvolRightOff,
                            iv::kNvolUpOff, iv::kNvolDownOff}) {
        checkVec("nvol* (d=1)", at(off), 0.0f, 0.0f, 1.0f);
    }
    // involLeft/Right = nvol × (0,-1,0) = (1, 0, -0) — the z component is
    // -0.0 in the exact sequence (vmul +0 × -1 = -0; the fused vnmls with a
    // +0 term keeps it). involUp/Down = nvol × (1,0,0) = (0,1,0) — this is
    // what locks the local-axis assignment (left/right use (0,-1,0),
    // up/down use (1,0,0)).
    checkVec("involLeft (d=1)", at(iv::kInvolLeftOff), 1.0f, 0.0f, -0.0f);
    checkVec("involRight (d=1)", at(iv::kInvolRightOff), 1.0f, 0.0f, -0.0f);
    checkVec("involUp (d=1)", at(iv::kInvolUpOff), 0.0f, 1.0f, 0.0f);
    checkVec("involDown (d=1)", at(iv::kInvolDownOff), 0.0f, 1.0f, 0.0f);
    // The eight copies: nvolvecs (+0x00/+0x10/+0x20/+0x30) and
    // VU0_MEM_work (+0x00/+0x40/+0x80/+0xc0) all equal the four nvol*.
    {
        const float nvol[3] = {0.0f, 0.0f, 1.0f};
        for (std::size_t o : {0x00, 0x10, 0x20, 0x30})
            if (std::memcmp(at(iv::kNvolvecsOff + o), nvol, 12) != 0)
                CHECK(false, "nvolvecs copy == nvol* (d=1)");
        const std::size_t vu[4] = {0x00, 0x40, 0x80, 0xc0};
        for (int k = 0; k < 4; ++k)
            if (std::memcmp(at(iv::kVu0WorkOff + vu[k]), nvol, 12) != 0)
                CHECK(false, "VU0_MEM_work copy == nvol* (d=1)");
    }
    // Everything past the block (0x1d0..0x21f fixture slack) is untouched.
    {
        bool slackOk = true;
        for (std::size_t o = 0x1d0; o < kBlockBytes; ++o)
            if (g_base[o] != 0xC3) slackOk = false;
        CHECK(slackOk, "bytes past the block (+0x1d0..) untouched");
    }

    // ── 2. Exact-axis fixture, d = -50 (negative direction; the len/inv
    // roundings land on exact values: len = 50, inv*50 rounds to 1.0).
    fillSentinel();
    setVol(iv::kVolLeftOff, 0.0f, 0.0f, kSentinelZ);
    setVol(iv::kVolRightOff, 0.0f, 0.0f, kSentinelZ);
    setVol(iv::kVolUpOff, 0.0f, 0.0f, kSentinelZ);
    setVol(iv::kVolDownOff, 0.0f, 0.0f, kSentinelZ);
    impl_InitViewVolumeVec(-50.0f);
    checkVec("volLeft (d=-50)", at(iv::kVolLeftOff), 0.0f, 0.0f, -50.0f);
    for (std::size_t off : {iv::kNvolLeftOff, iv::kNvolRightOff,
                            iv::kNvolUpOff, iv::kNvolDownOff}) {
        checkVec("nvol* (d=-50)", at(off), 0.0f, 0.0f, -1.0f);
    }
    // involL/R = nvol × (0,-1,0) with nvol = (0,0,-1) = (-1, -0, -0):
    // x = fmaf(1, -1, +0) = -1; y = fmaf(-0, +0, +0×-1 = -0) = -0;
    // z = +0×-1 = -0 kept by the fused term. involU/D = (0,-1,0).
    checkVec("involLeft (d=-50)", at(iv::kInvolLeftOff), -1.0f, -0.0f, -0.0f);
    checkVec("involRight (d=-50)", at(iv::kInvolRightOff), -1.0f, -0.0f, -0.0f);
    checkVec("involUp (d=-50)", at(iv::kInvolUpOff), 0.0f, -1.0f, 0.0f);
    checkVec("involDown (d=-50)", at(iv::kInvolDownOff), 0.0f, -1.0f, 0.0f);

    // ── 3. Zero-vector fixture: the len == 0 copy-through branch. ─────────
    fillSentinel();
    setVol(iv::kVolLeftOff, 0.0f, 0.0f, 0.0f);
    setVol(iv::kVolRightOff, 0.0f, 0.0f, 0.0f);
    setVol(iv::kVolUpOff, 0.0f, 0.0f, 0.0f);
    setVol(iv::kVolDownOff, 0.0f, 0.0f, 0.0f);
    impl_InitViewVolumeVec(0.0f);
    for (std::size_t off : {iv::kNvolLeftOff, iv::kNvolRightOff,
                            iv::kNvolUpOff, iv::kNvolDownOff}) {
        checkVec("zero branch nvol*", at(off), 0.0f, 0.0f, 0.0f);
    }
    // involL/R cross (0,0,0) against (0,-1,0): z = +0 × -1 = -0 (kept);
    // involU/D cross against (1,0,0): all +0.
    checkVec("zero branch involLeft", at(iv::kInvolLeftOff), 0.0f, 0.0f, -0.0f);
    checkVec("zero branch involRight", at(iv::kInvolRightOff), 0.0f, 0.0f, -0.0f);
    checkVec("zero branch involUp", at(iv::kInvolUpOff), 0.0f, 0.0f, 0.0f);
    checkVec("zero branch involDown", at(iv::kInvolDownOff), 0.0f, 0.0f, 0.0f);
    // The copies ran: nvolvecs holds zeros in each 12-byte vector (the
    // slots are 0x10-strided; the trailing 4 bytes of each slot are not
    // written by this function), not the 0xC3 sentinel.
    bool zeros = true;
    for (int k = 0; k < 4; ++k)
        for (std::size_t i = 0; i < 12; ++i)
            if (g_base[iv::kNvolvecsOff + k * 0x10 + i] != 0x00) zeros = false;
    CHECK(zeros, "zero branch: nvolvecs holds zeros (copy ran)");
    zeros = true;
    for (int k = 0; k < 4; ++k) {
        const std::size_t off = iv::kVu0WorkOff + k * 0x40;
        for (std::size_t i = 0; i < 12; ++i)
            if (g_base[off + i] != 0x00) zeros = false;
    }
    CHECK(zeros, "zero branch: VU0_MEM_work holds zeros (copy ran)");

    // ── 4. Generic fixture vs the independent oracle. d = 123.456789f, ────
    // arbitrary directions; every output vector is compared bit-for-bit.
    {
        const float d = 123.456789f;
        const float axL[3] = {0.6f, -0.8f, d};
        const float axR[3] = {-0.3f, 0.4f, d};
        const float axU[3] = {0.1f, 0.2f, d};
        const float axD[3] = {1.5f, -2.25f, d};

        float nvolL[3], nvolR[3], nvolU[3], nvolD[3];
        oracleNormalize(nvolL, axL[0], axL[1], axL[2]);
        oracleNormalize(nvolR, axR[0], axR[1], axR[2]);
        oracleNormalize(nvolU, axU[0], axU[1], axU[2]);
        oracleNormalize(nvolD, axD[0], axD[1], axD[2]);

        const float negY[3] = {0.0f, -1.0f, 0.0f};
        const float xAxis[3] = {1.0f, 0.0f, 0.0f};
        float involL[3], involR[3], involU[3], involD[3];
        oracleCross(involL, negY, nvolL);
        oracleCross(involR, negY, nvolR);
        oracleCross(involU, xAxis, nvolU);
        oracleCross(involD, xAxis, nvolD);

        fillSentinel();
        setVol(iv::kVolLeftOff, axL[0], axL[1], kSentinelZ);
        setVol(iv::kVolRightOff, axR[0], axR[1], kSentinelZ);
        setVol(iv::kVolUpOff, axU[0], axU[1], kSentinelZ);
        setVol(iv::kVolDownOff, axD[0], axD[1], kSentinelZ);
        impl_InitViewVolumeVec(d);

        // z = d bit-identical; x/y untouched.
        CHECK(fbits(at(iv::kVolLeftOff)[2]) == fbits(d), "volLeft.z == d bits");
        CHECK(fbits(at(iv::kVolRightOff)[2]) == fbits(d), "volRight.z == d bits");
        CHECK(fbits(at(iv::kVolUpOff)[2]) == fbits(d), "volUp.z == d bits");
        CHECK(fbits(at(iv::kVolDownOff)[2]) == fbits(d), "volDown.z == d bits");
        CHECK(fbits(at(iv::kVolLeftOff)[0]) == fbits(axL[0]), "volLeft.x kept");
        CHECK(fbits(at(iv::kVolLeftOff)[1]) == fbits(axL[1]), "volLeft.y kept");
        CHECK(fbits(at(iv::kVolDownOff)[0]) == fbits(axD[0]), "volDown.x kept");
        CHECK(fbits(at(iv::kVolDownOff)[1]) == fbits(axD[1]), "volDown.y kept");

        checkVec("oracle nvolLeft", at(iv::kNvolLeftOff), nvolL[0], nvolL[1], nvolL[2]);
        checkVec("oracle nvolRight", at(iv::kNvolRightOff), nvolR[0], nvolR[1], nvolR[2]);
        checkVec("oracle nvolUp", at(iv::kNvolUpOff), nvolU[0], nvolU[1], nvolU[2]);
        checkVec("oracle nvolDown", at(iv::kNvolDownOff), nvolD[0], nvolD[1], nvolD[2]);
        checkVec("oracle involLeft", at(iv::kInvolLeftOff), involL[0], involL[1], involL[2]);
        checkVec("oracle involRight", at(iv::kInvolRightOff), involR[0], involR[1], involR[2]);
        checkVec("oracle involUp", at(iv::kInvolUpOff), involU[0], involU[1], involU[2]);
        checkVec("oracle involDown", at(iv::kInvolDownOff), involD[0], involD[1], involD[2]);

        // The eight copies equal the nvol* outputs (the port's own memory,
        // so this locks the copy destinations + sources).
        for (int k = 0; k < 4; ++k) {
            if (std::memcmp(at(iv::kNvolvecsOff + k * 0x10),
                            at(iv::kNvolLeftOff + k * 0x10), 12) != 0)
                CHECK(false, "generic: nvolvecs copy == nvol*");
            if (std::memcmp(at(iv::kVu0WorkOff + k * 0x40),
                            at(iv::kNvolLeftOff + k * 0x10), 12) != 0)
                CHECK(false, "generic: VU0_MEM_work copy == nvol*");
        }
    }

    // ── 5. Re-unbind (leave the host state clean for the central test). ──
    ivv_detail::bindViewVolBase(nullptr);

    if (failures == 0) std::printf("init_view_volume_vec_test: all checks passed\n");
    return failures;
}
