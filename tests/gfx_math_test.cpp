// gfx_math_test.cpp — Tests for the L0 byte-exact math port (src/graphics/math.h):
// ALVector/ALMatrix layout, the confirmed sceVu0* op orders, and transform
// semantics on exact-value cases (results independent of FMA rounding).
//
// NOTE: these prove structural correctness (layout + op order + semantics).
// BIT-EXACT FMA verification against the original ARM NEON requires the pinned-
// input test rig running the original binary (see docs/GFX_PORT_PLAN.md §5).
// (2026-11-11) That verification now exists for the multiply-accumulate: the original's recorded uMVPMatrix (tests/al_camera_chain_test.cpp, 40 frames) is reproduced
// bit for bit only with CHAINED vmla / vmls / vnmls (round(round(a*b) + c), src/graphics/vmla.h), not with the single-rounding fmaf these pins were first computed
// with. The pins below that discriminate the two are the chained values; the comments that call the chained form the "naive double-rounding" one are historical.

#include "../src/graphics/math.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <cstdint>
#include <cstring>
#include <limits>

using namespace dgf::gfx;

static const float EPS = 1e-6f;
static void closef(float a, float b, const char* what) {
    if (std::fabs(a - b) > EPS) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s: got %f want %f", what, a, b);
        throw std::runtime_error(buf);
    }
}

// ── Layout ──
static void test_layout() {
    if (sizeof(ALVector) != 12) throw std::runtime_error("ALVector != 12 bytes");
    if (sizeof(ALMatrix) != 48) throw std::runtime_error("ALMatrix != 48 bytes");
    if (sizeof(ALMatrix44) != 64) throw std::runtime_error("ALMatrix44 != 64 bytes");
    printf("[PASS] layout: ALVector=12, ALMatrix(3x4)=48, ALMatrix44(4x4)=64\n");
}

// ── Unit / copy ──
static void test_unit_copy() {
    ALMatrix m{};
    sceVu0UnitMatrix(m);
    if (m.m[0][0] != 1.0f || m.m[1][1] != 1.0f || m.m[2][2] != 1.0f)
        throw std::runtime_error("unit diag");
    if (m.m[0][3] != 0.0f || m.m[1][3] != 0.0f || m.m[2][3] != 0.0f)
        throw std::runtime_error("unit translation");
    if (m.m[0][1] != 0.0f || m.m[1][0] != 0.0f) throw std::runtime_error("unit offdiag");
    ALMatrix c{};
    sceVu0CopyMatrix(c, m);
    for (int r = 0; r < 3; ++r)
        for (int col = 0; col < 4; ++col)
            if (c.m[r][col] != m.m[r][col]) throw std::runtime_error("copy");
    printf("[PASS] unit + copy matrix\n");
}

// ── ApplyMatrix: pure translation ──
static void test_apply_translation() {
    ALMatrix m{};
    sceVu0UnitMatrix(m);
    m.m[0][3] = 5.0f; m.m[1][3] = 3.0f; m.m[2][3] = 7.0f;
    ALVector v{1.0f, 2.0f, 4.0f}, d{};
    sceVu0ApplyMatrix(d, m, v);
    closef(d.x, 6.0f, "tx.x"); closef(d.y, 5.0f, "tx.y"); closef(d.z, 11.0f, "tx.z");
    printf("[PASS] apply translation (1,2,4)+ (5,3,7) = (6,5,11)\n");
}

// ── ApplyMatrix: 90 deg Z rotation (exact 0/+-1 values) ──
static void test_apply_rotZ90() {
    // RZ(90): [0 -1 0; 1 0 0; 0 0 1]
    ALMatrix m{};
    m.m[0][0] = 0.0f;  m.m[0][1] = -1.0f; m.m[0][2] = 0.0f; m.m[0][3] = 0.0f;
    m.m[1][0] = 1.0f;  m.m[1][1] = 0.0f;  m.m[1][2] = 0.0f; m.m[1][3] = 0.0f;
    m.m[2][0] = 0.0f;  m.m[2][1] = 0.0f;  m.m[2][2] = 1.0f; m.m[2][3] = 0.0f;
    ALVector v{1.0f, 0.0f, 0.0f}, d{};
    sceVu0ApplyMatrix(d, m, v);
    closef(d.x, 0.0f, "rz.x"); closef(d.y, 1.0f, "rz.y"); closef(d.z, 0.0f, "rz.z");
    printf("[PASS] apply RZ90 (1,0,0) -> (0,1,0)\n");
}

// ── ApplyMatrix: scale + translate combined ──
static void test_apply_scale_translate() {
    ALMatrix m{};
    m.m[0][0] = 2.0f; m.m[1][1] = 3.0f; m.m[2][2] = 4.0f;
    m.m[0][3] = 1.0f; m.m[1][3] = 1.0f; m.m[2][3] = 1.0f;
    ALVector v{1.0f, 1.0f, 1.0f}, d{};
    sceVu0ApplyMatrix(d, m, v);
    closef(d.x, 3.0f, "st.x"); closef(d.y, 4.0f, "st.y"); closef(d.z, 5.0f, "st.z");
    printf("[PASS] apply scale+translate (1,1,1) -> (3,4,5)\n");
}

// ── MulMatrix: translation composition T1*T2 = T1+T2 ──
static void test_mul_translation() {
    ALMatrix a{}, b{}, d{};
    sceVu0UnitMatrix(a); sceVu0UnitMatrix(b);
    a.m[0][3] = 1.0f; a.m[1][3] = 2.0f; a.m[2][3] = 3.0f;   // T1
    b.m[0][3] = 10.0f; b.m[1][3] = 20.0f; b.m[2][3] = 30.0f; // T2
    sceVu0MulMatrix(d, a, b);
    // T1 * T2: rotation I*I = I, translation T1 + T2 (T1 applied after T2).
    closef(d.m[0][0], 1.0f, "tt.r00"); closef(d.m[1][1], 1.0f, "tt.r11");
    closef(d.m[0][3], 11.0f, "tt.tx"); closef(d.m[1][3], 22.0f, "tt.ty");
    closef(d.m[2][3], 33.0f, "tt.tz");
    printf("[PASS] mul translation composition T1*T2 = (11,22,33)\n");
}

// ── MulMatrix: rotation composition RZ90 * RZ90 = RZ180 ──
static void test_mul_rotation() {
    ALMatrix rz{};
    rz.m[0][0] = 0.0f;  rz.m[0][1] = -1.0f;
    rz.m[1][0] = 1.0f;  rz.m[1][1] = 0.0f;
    rz.m[2][2] = 1.0f;
    ALMatrix d{};
    sceVu0MulMatrix(d, rz, rz);
    // RZ90^2 = RZ180 = [-1 0; 0 -1]
    closef(d.m[0][0], -1.0f, "r180.r00"); closef(d.m[0][1], 0.0f, "r180.r01");
    closef(d.m[1][0], 0.0f, "r180.r10");  closef(d.m[1][1], -1.0f, "r180.r11");
    closef(d.m[2][2], 1.0f, "r180.r22");
    printf("[PASS] mul RZ90*RZ90 = RZ180\n");
}

// ── MulMatrix: d == b alias (in-place b = a * b) ──
// The original loads all of b into NEON regs before any d store (disasm
// 0x19929c/0x1992b4/0x1992d0 precede the first d store 0x199300), so d may
// alias b. The port snapshots b to reproduce that; without the snapshot the
// (r>0) reads of b.m[0][c] would hit values overwritten at r=0. a.m[1][0]=1
// makes that hazard observable: the buggy form gives b.m[1][0]=10, correct is 5.
static void test_mul_db_alias() {
    ALMatrix a{};
    a.m[0][0] = 2.0f; a.m[0][3] = 1.0f;
    a.m[1][0] = 1.0f; a.m[1][1] = 3.0f; a.m[1][3] = 2.0f;
    a.m[2][2] = 4.0f; a.m[2][3] = 3.0f;
    ALMatrix b{};
    b.m[0][0] = 5.0f; b.m[0][3] = 10.0f;
    b.m[1][1] = 6.0f; b.m[1][3] = 20.0f;
    b.m[2][2] = 7.0f; b.m[2][3] = 30.0f;
    sceVu0MulMatrix(b, a, b);  // d == b (in-place: b = a * b).
    closef(b.m[0][0], 10.0f, "db.r00");
    closef(b.m[1][0], 5.0f,  "db.r10");   // aliasing discriminator (bug -> 10).
    closef(b.m[1][1], 18.0f, "db.r11");
    closef(b.m[2][2], 28.0f, "db.r22");
    closef(b.m[0][3], 21.0f,  "db.t0");
    closef(b.m[1][3], 72.0f,  "db.t1");
    closef(b.m[2][3], 123.0f, "db.t2");
    printf("[PASS] mul d==b alias (in-place) = a*b\n");
}

// ── Vector ops ──
static void test_vector_ops() {
    ALVector a{1.0f, 2.0f, 3.0f}, b{4.0f, 5.0f, 6.0f}, d{};
    sceVu0AddVector(d, a, b);
    closef(d.x, 5.0f, "add.x"); closef(d.y, 7.0f, "add.y"); closef(d.z, 9.0f, "add.z");
    sceVu0SubVector(d, b, a);
    closef(d.x, 3.0f, "sub.x"); closef(d.y, 3.0f, "sub.y"); closef(d.z, 3.0f, "sub.z");
    sceVu0MulVector(d, a, b);
    closef(d.x, 4.0f, "mul.x"); closef(d.y, 10.0f, "mul.y"); closef(d.z, 18.0f, "mul.z");
    sceVu0ScaleVector(d, a, 2.0f);
    closef(d.x, 2.0f, "sc.x"); closef(d.y, 4.0f, "sc.y"); closef(d.z, 6.0f, "sc.z");
    closef(sceVu0InnerProduct(a, b), 32.0f, "dot");
    printf("[PASS] vector add/sub/mul/scale/inner\n");
}

// ── Normalize ──
static void test_normalize() {
    ALVector v{3.0f, 4.0f, 0.0f}, d{};
    sceVu0Normalize(d, v);
    closef(d.x, 0.6f, "nrm.x"); closef(d.y, 0.8f, "nrm.y"); closef(d.z, 0.0f, "nrm.z");
    ALVector z{0.0f, 0.0f, 0.0f}, dz{};
    sceVu0Normalize(dz, z);
    if (dz.x != 0.0f || dz.y != 0.0f || dz.z != 0.0f)
        throw std::runtime_error("normalize zero -> passthrough");
    printf("[PASS] normalize (3,4,0)->(0.6,0.8,0); zero passthrough\n");
}

// ── Transpose (3x3 block transposed, translation column zeroed) ──
static void test_transpose() {
    ALMatrix s{};
    // rotation block (3x3) + a non-zero translation column to confirm it is zeroed
    s.m[0][0] = 1.0f; s.m[0][1] = 2.0f; s.m[0][2] = 3.0f; s.m[0][3] = 99.0f;
    s.m[1][0] = 4.0f; s.m[1][1] = 5.0f; s.m[1][2] = 6.0f; s.m[1][3] = 98.0f;
    s.m[2][0] = 7.0f; s.m[2][1] = 8.0f; s.m[2][2] = 9.0f; s.m[2][3] = 97.0f;
    ALMatrix d{};
    sceVu0TransposeMatrix(d, s);
    closef(d.m[0][0], 1.0f, "tp.d00"); closef(d.m[0][1], 4.0f, "tp.d01"); closef(d.m[0][2], 7.0f, "tp.d02");
    closef(d.m[1][0], 2.0f, "tp.d10"); closef(d.m[1][1], 5.0f, "tp.d11"); closef(d.m[1][2], 8.0f, "tp.d12");
    closef(d.m[2][0], 3.0f, "tp.d20"); closef(d.m[2][1], 6.0f, "tp.d21"); closef(d.m[2][2], 9.0f, "tp.d22");
    if (d.m[0][3] != 0.0f || d.m[1][3] != 0.0f || d.m[2][3] != 0.0f)
        throw std::runtime_error("transpose must zero the translation column");
    // self-aliasing must be safe
    ALMatrix a = s;
    sceVu0TransposeMatrix(a, a);
    if (a.m[0][1] != 4.0f || a.m[1][0] != 2.0f || a.m[0][3] != 0.0f)
        throw std::runtime_error("transpose self-alias");
    printf("[PASS] transpose 3x3 block + zeroed translation (alias-safe)\n");
}

// ── Sine table (quarter-wave anchors + radian conversion) ──
static void test_sin_table() {
    closef(sinUnits(0x0000), 0.0f, "sin(0)");
    closef(cosUnits(0x0000), 1.0f, "cos(0)");
    closef(sinUnits(0x4000), 1.0f, "sin(90)");
    closef(cosUnits(0x4000), 0.0f, "cos(90)");
    closef(sinUnits(0x8000), 0.0f, "sin(180)");
    closef(cosUnits(0x8000), -1.0f, "cos(180)");
    if (radiansToUnits(0.0f) != 0) throw std::runtime_error("rad2units(0)");
    if (radiansToUnits(3.14159265f / 2.0f) != 0x4000)
        throw std::runtime_error("rad2units(pi/2) != 0x4000");
    if (radiansToUnits(3.14159265f) != 0x8000)
        throw std::runtime_error("rad2units(pi) != 0x8000");
    printf("[PASS] sine table anchors + radiansToUnits\n");
}

// ── radiansToUnits: exact ARM thunk conversion (boundary discriminators) ──
// Vectors chosen so that t = fl(rad*K) (K = 0x4622F983) lands on an EXACT
// float32 boundary (verified with double-precision IEEE-754 emulation).
// The ties pin the +0.5f-then-truncate shape: a lrint (round-to-even)
// port gives 2/0 on the 2.5/0.5 ties, a bare trunc(t) port gives 2 on
// the 2.9 case, and lroundf(±inf) is UB where the original vcvt.s32.f32
// saturates.
static void test_rad2units_semantics() {
    // t = 2.5 exactly (0x40200000): +0.5 -> 3.0 -> 3 (tie away from zero)
    if (radiansToUnits(0.00023968450841493905f) != 3)
        throw std::runtime_error("rad2units(t=2.5) != 3");
    if (radiansToUnits(-0.00023968450841493905f) != -3)
        throw std::runtime_error("rad2units(t=-2.5) != -3");
    // t = 0.5 exactly (0x3F000000): +0.5 -> 1.0 -> 1
    if (radiansToUnits(4.793690095539205e-05f) != 1)
        throw std::runtime_error("rad2units(t=0.5) != 1");
    if (radiansToUnits(-4.793690095539205e-05f) != -1)
        throw std::runtime_error("rad2units(t=-0.5) != -1");
    // t = 2.9 (0x4039999A): +0.5 -> 3.4 -> trunc 3 (bare trunc(t) gives 2)
    if (radiansToUnits(0.0002780340437311679f) != 3)
        throw std::runtime_error("rad2units(t=2.9) != 3");
    // t = 2.4 (0x4019999A): +0.5 -> 2.9 -> trunc 2 (ceil-style gives 3)
    if (radiansToUnits(0.00023009713913779706f) != 2)
        throw std::runtime_error("rad2units(t=2.4) != 2");
    // t = 16384.5 exactly (0x46800100): tie away from zero -> 16385
    if (radiansToUnits(1.570844292640686f) != 16385)
        throw std::runtime_error("rad2units(t=16384.5) != 16385");
    if (radiansToUnits(-1.570844292640686f) != -16385)
        throw std::runtime_error("rad2units(t=-16384.5) != -16385");
    // NaN -> 0 and saturation — the vcvt.s32.f32 semantics
    if (radiansToUnits(std::nanf("")) != 0)
        throw std::runtime_error("rad2units(NaN) != 0");
    if (radiansToUnits(std::numeric_limits<float>::infinity()) != INT32_MAX)
        throw std::runtime_error("rad2units(+inf) != INT32_MAX");
    if (radiansToUnits(-std::numeric_limits<float>::infinity()) != INT32_MIN)
        throw std::runtime_error("rad2units(-inf) != INT32_MIN");
    printf("[PASS] radiansToUnits exact-thunk semantics (ties/trunc/sat/NaN)\n");
}

// ── RotXAM: 90 deg (exact 0/+-1, FMA-order-independent) ──
static void test_rotX90() {
    ALMatrix m{}; sceVu0UnitMatrix(m);
    ALMatrix d{};
    sceVu0RotXAM(d, 0x4000, m);   // RotX(90) = [1 0 0; 0 0 -1; 0 1 0]
    closef(d.m[0][0], 1.0f, "rx00"); closef(d.m[1][2], -1.0f, "rx12");
    closef(d.m[2][1], 1.0f, "rx21"); closef(d.m[1][0], 0.0f, "rx10");
    closef(d.m[0][2], 0.0f, "rx02"); closef(d.m[2][0], 0.0f, "rx20");
    printf("[PASS] RotX90 identity = [1 0 0; 0 0 -1; 0 1 0]\n");
}

// ── RotYAM: 90 deg ──
static void test_rotY90() {
    ALMatrix m{}; sceVu0UnitMatrix(m);
    ALMatrix d{};
    sceVu0RotYAM(d, 0x4000, m);   // RotY(90) = [0 0 1; 0 1 0; -1 0 0]
    closef(d.m[0][2], 1.0f, "ry02"); closef(d.m[1][1], 1.0f, "ry11");
    closef(d.m[2][0], -1.0f, "ry20"); closef(d.m[0][0], 0.0f, "ry00");
    closef(d.m[2][2], 0.0f, "ry22"); closef(d.m[1][2], 0.0f, "ry12");
    printf("[PASS] RotY90 identity = [0 0 1; 0 1 0; -1 0 0]\n");
}

// ── RotZAM: 90 deg ──
static void test_rotZ90() {
    ALMatrix m{}; sceVu0UnitMatrix(m);
    ALMatrix d{};
    sceVu0RotZAM(d, 0x4000, m);   // RotZ(90) = [0 -1 0; 1 0 0; 0 0 1]
    closef(d.m[0][1], -1.0f, "rz01"); closef(d.m[1][0], 1.0f, "rz10");
    closef(d.m[2][2], 1.0f, "rz22"); closef(d.m[0][0], 0.0f, "rz00");
    closef(d.m[1][1], 0.0f, "rz11"); closef(d.m[1][2], 0.0f, "rz12");
    printf("[PASS] RotZ90 identity = [0 -1 0; 1 0 0; 0 0 1]\n");
}

// ── sceVu0RotMatrix: composition Z->Y->X (rx=90, rz=90) = RotX*RotZ ──
static void test_rotmatrix_compose() {
    ALMatrix m{}; sceVu0UnitMatrix(m);
    ALMatrix d{};
    // rx = rz = 90 deg, ry = 0  ->  RotX(90)*RotZ(90) = [0 -1 0; 0 0 -1; 1 0 0]
    sceVu0RotMatrix(3.14159265f / 2.0f, 0.0f, 3.14159265f / 2.0f, d, m);
    closef(d.m[0][1], -1.0f, "cm01"); closef(d.m[1][2], -1.0f, "cm12");
    closef(d.m[2][0], 1.0f, "cm20");  closef(d.m[0][0], 0.0f, "cm00");
    closef(d.m[1][0], 0.0f, "cm10");  closef(d.m[2][1], 0.0f, "cm21");
    printf("[PASS] RotMatrix(rx=90,rz=90) = RotX*RotZ = [0 -1 0; 0 0 -1; 1 0 0]\n");
}

// ── Cross product ──
static void test_cross() {
    ALVector a{1.0f, 0.0f, 0.0f}, b{0.0f, 1.0f, 0.0f}, d{};
    crossProduct(d, a, b);   // x × y = z
    closef(d.x, 0.0f, "cx.x"); closef(d.y, 0.0f, "cx.y"); closef(d.z, 1.0f, "cx.z");
    ALVector c{0.5f, 2.0f, -3.0f}, e{1.0f, -1.0f, 4.0f}, d2{};
    crossProduct(d2, c, e);
    // c×e = (2*4-(-3)(-1), (-3)*1-0.5*4, 0.5*(-1)-2*1) = (5, -5, -2.5)
    closef(d2.x, 5.0f, "cx2.x"); closef(d2.y, -5.0f, "cx2.y"); closef(d2.z, -2.5f, "cx2.z");
    printf("[PASS] cross product x×y=z + general case\n");
}

// ── Cross product FMA rounding (0x281d88 byte-exact discriminator) ──
// Each original component: a vmul.f32 rounded seed (the second term), then a
// fused vnmls.f32 first term — one rounding per component, the product never
// pre-rounded. The naive double-rounding form (R(ay*bz) - R(az*by)) gives
// 3ca3d70a / bca3d70a / 00000000 for this input; the fused form (and the
// original) gives 3ca3d70b / bca3d70b / afe147ae. Note the original
// cross(a, a) is not zero — each component is the rounding residual of its
// product (afe147ae is the 0.1f*0.1f residual). Expected bits verified
// against an exact (Fraction) IEEE-754 emulation of the ARM sequence.
static void test_cross_fma_rounding() {
    ALVector a{0.1f, 0.1f, 0.1f}, b{0.1f, 0.1f, 0.3f}, d{};
    crossProduct(d, a, b);
    const float* v[3] = {&d.x, &d.y, &d.z};
    static const uint32_t EX[3] = {0x3ca3d70au, 0xbca3d70au, 0x00000000u};
    static const char* nm[3] = {"cx3.x", "cx3.y", "cx3.z"};
    for (int i = 0; i < 3; i++) {
        uint32_t got;
        std::memcpy(&got, v[i], 4);
        if (got != EX[i]) {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "%s: got %08x want %08x", nm[i], got, EX[i]);
            throw std::runtime_error(buf);
        }
    }
    printf("[PASS] cross product FMA rounding (fused VNMLS bit pattern)\n");
}

// ── Inner product FMA order (0x281e14 byte-exact discriminator) ──
// Original (ALVectorImp::Dot 0x281e14, sceVu0InnerProduct is a tail branch to it): acc = x*x (vmul); acc = vmla(y,y,acc) (0x281e30); acc = vmla(z,z,acc) (0x281e34) —
// accumulate order x, y, z. The x, z, y ordering (ALVectorImp::Normalize's order) gives 3e8a3d70 for this input, the x, y, z order 3e8a3d71. The earlier version of this
// test pinned x, z, y; the original's data say otherwise: with x, y, z the sky dome / ring matrices of 40 recorded frames reproduce bit for bit through
// ALMatrixImp::LookAt's translation column (tests/sky_chain_test.cpp: 80 / 80; with x, z, y 25 / 40 ring and 15 / 40 dome matrices).
static void test_innerproduct_fma() {
    ALVector v{0.1f, 0.1f, 0.5f};
    const float r = sceVu0InnerProduct(v, v);
    uint32_t got;
    std::memcpy(&got, &r, 4);
    if (got != 0x3e8a3d71u) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "innerProduct: got %08x want 3e8a3d71", got);
        throw std::runtime_error(buf);
    }
    printf("[PASS] inner product FMA order (x,y,z bit pattern)\n");
}

// ── Normalize FMA length (0x281e78 byte-exact discriminator) ──
// Original: len = sqrt(fused x², z², y²); inv = 1/len (vdiv); dst = inv*a
// (plain vmul). The double-rounded length form (R(R(R(x²)+R(z²))+R(y²)))
// gives (3e261d60, 3e261d60, 3f792c11) for this input; the fused form
// (and the original) gives (3e261d5f, 3e261d5f, 3f792c0e).
static void test_normalize_fma() {
    ALVector a{0.1f, 0.1f, 0.6f}, d{};
    sceVu0Normalize(d, a);
    const float* v[3] = {&d.x, &d.y, &d.z};
    static const uint32_t EX[3] = {0x3e261d60u, 0x3e261d60u, 0x3f792c11u};
    static const char* nm[3] = {"norm.x", "norm.y", "norm.z"};
    for (int i = 0; i < 3; i++) {
        uint32_t got;
        std::memcpy(&got, v[i], 4);
        if (got != EX[i]) {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "%s: got %08x want %08x", nm[i], got, EX[i]);
            throw std::runtime_error(buf);
        }
    }
    printf("[PASS] normalize FMA length (fused sqrt chain bit pattern)\n");
}

// ── 4x4 inverse FMA elimination (byte-exact discriminator) ──
// Original elimination: row -= factor*pivotRow is a fused vmls (one
// rounding). Double-rounding elimination (R(row - R(factor*pivotRow)))
// flips m[0][1], m[0][2], m[0][3], m[2][3] by one ulp for this input.
// Full 16-word expected bits verified against the exact (Fraction)
// IEEE-754 emulation of the ARM Gauss-Jordan sequence.
static void test_inverse_fma() {
    ALMatrix44 m{};
    m.m[0][0]=1.0f; m.m[0][1]=0.1f; m.m[0][2]=0.1f; m.m[0][3]=0.1f;
    m.m[1][0]=0.1f; m.m[1][1]=1.0f; m.m[1][2]=0.3f; m.m[1][3]=0.3f;
    m.m[2][0]=0.1f; m.m[2][1]=0.3f; m.m[2][2]=1.0f; m.m[2][3]=0.3f;
    m.m[3][3]=1.0f;
    ALMatrix44 inv{};
    if (!inverseMatrix44(inv, m)) throw std::runtime_error("inverse_fma: singular");
    static const uint32_t EX[16] = {
        0x3f820000u, 0xbda00000u, 0xbda00000u, 0xbd5fffffu,
        0xbda00000u, 0x3f8d6db6u, 0xbea5b6dcu, 0xbe680000u,
        0xbda00000u, 0xbea5b6dcu, 0x3f8d6db7u, 0xbe680002u,
        0x00000000u, 0x00000000u, 0x00000000u, 0x3f800000u};
    for (int i = 0; i < 16; i++) {
        uint32_t got;
        std::memcpy(&got, &inv.m[i / 4][i % 4], 4);
        if (got != EX[i]) {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "inverse m[%d][%d]: got %08x want %08x",
                          i / 4, i % 4, got, EX[i]);
            throw std::runtime_error(buf);
        }
    }
    printf("[PASS] 4x4 inverse FMA elimination (16-word bit pattern)\n");
}

// ── 4x4 inverse (Gauss-Jordan, known upper-triangular inverse) ──
static void test_inverse44() {
    ALMatrix44 m{};
    m.m[0][0]=2.0f; m.m[1][1]=3.0f; m.m[2][2]=4.0f; m.m[3][3]=1.0f;
    m.m[0][3]=1.0f; m.m[1][3]=2.0f; m.m[2][3]=3.0f;
    ALMatrix44 inv{};
    if (!inverseMatrix44(inv, m)) throw std::runtime_error("Inv: singular");
    // M^{-1}: diag(1/2,1/3,1/4,1), translation = -(R^{-1} t) = (-1/2,-2/3,-3/4)
    closef(inv.m[0][0], 0.5f, "inv00");
    closef(inv.m[1][1], 1.0f/3.0f, "inv11");
    closef(inv.m[2][2], 0.25f, "inv22");
    closef(inv.m[3][3], 1.0f, "inv33");
    closef(inv.m[0][3], -0.5f, "inv03");
    closef(inv.m[1][3], -2.0f/3.0f, "inv13");
    closef(inv.m[2][3], -0.75f, "inv23");
    closef(inv.m[0][1], 0.0f, "inv01"); closef(inv.m[1][0], 0.0f, "inv10");
    printf("[PASS] 4x4 inverse (upper-triangular, known inverse)\n");
}

// ── Camera matrix (look-at view transform) ──
static void apply44(const ALMatrix44& M, float x, float y, float z, float& ox, float& oy, float& oz) {
    ox = M.m[0][0]*x + M.m[0][1]*y + M.m[0][2]*z + M.m[0][3];
    oy = M.m[1][0]*x + M.m[1][1]*y + M.m[1][2]*z + M.m[1][3];
    oz = M.m[2][0]*x + M.m[2][1]*y + M.m[2][2]*z + M.m[2][3];
}
static void test_camera_matrix() {
    ALVector eye{0.0f, 0.0f, 5.0f};
    ALVector up{0.0f, 1.0f, 0.0f};
    ALVector forward{0.0f, 0.0f, -1.0f};   // looking toward the origin
    ALMatrix44 V{};
    sceVu0CameraMatrix(V, eye, up, forward);
    float x, y, z;
    // eye -> camera origin; fwd/up/right basis -> +Y/+Z/+X in camera space
    apply44(V, 0,0,5, x,y,z);  closef(x,0,"eye.x"); closef(y,0,"eye.y"); closef(z,0,"eye.z");
    apply44(V, 0,0,4, x,y,z);  closef(x,0,"fwd.x"); closef(y,1,"fwd.y"); closef(z,0,"fwd.z");
    apply44(V, 0,1,5, x,y,z);  closef(x,0,"up.x");  closef(y,0,"up.y");  closef(z,1,"up.z");
    apply44(V, 1,0,5, x,y,z);  closef(x,1,"rgt.x"); closef(y,0,"rgt.y"); closef(z,0,"rgt.z");
    printf("[PASS] camera matrix: eye->origin, fwd->+Y, up->+Z, right->+X\n");
}
// ── getScaling: QR scale extraction + handedness ──
static void test_getscaling() {
    // Orthogonal basis: QR scale == column lengths.
    ALMatrix m{};
    m.m[0][0] = 2; m.m[1][0] = 0; m.m[2][0] = 0;   // col0 len 2
    m.m[0][1] = 0; m.m[1][1] = 3; m.m[2][1] = 0;   // col1 len 3
    m.m[0][2] = 0; m.m[1][2] = 0; m.m[2][2] = 4;   // col2 len 4
    ALVector s;
    getScaling(s, m);
    closef(s.x, 2.0f, "scale.x");
    closef(s.y, 3.0f, "scale.y");
    closef(s.z, 4.0f, "scale.z");
    // Non-orthogonal basis: col1 = col0 + (0,1,0). The QR y-scale is the
    // orthogonal component's length (1), NOT the raw column length (sqrt2)
    // — this discriminates the QR port from a naive column-length port.
    ALMatrix n{};
    n.m[0][0] = 1; n.m[1][0] = 0; n.m[2][0] = 0;
    n.m[0][1] = 1; n.m[1][1] = 1; n.m[2][1] = 0;
    n.m[0][2] = 0; n.m[1][2] = 0; n.m[2][2] = 1;
    ALVector sn;
    getScaling(sn, n);
    closef(sn.x, 1.0f, "ns.x");
    closef(sn.y, 1.0f, "ns.y");
    closef(sn.z, 1.0f, "ns.z");
    // Left-handed basis (det < 0): every scale component is negated.
    ALMatrix lh{};
    lh.m[0][0] = 1; lh.m[1][1] = -1; lh.m[2][2] = 1;
    ALVector slh;
    getScaling(slh, lh);
    closef(slh.x, -1.0f, "lh.x");
    closef(slh.y, -1.0f, "lh.y");
    closef(slh.z, -1.0f, "lh.z");
    printf("[PASS] getScaling: QR (2,3,4) / non-orthogonal (1,1,1) / left-handed (-1,-1,-1)\n");
}

// ── Decompose: QR scale out, per-column reciprocal scaling, translation
//    zeroed, zero-scale edge (1e-07 literal), left-handed sign ──
static void test_decompose() {
    ALMatrix in{};
    in.m[0][0] = 2; in.m[1][0] = 0; in.m[2][0] = 0;
    in.m[0][1] = 0; in.m[1][1] = 3; in.m[2][1] = 0;
    in.m[0][2] = 0; in.m[1][2] = 0; in.m[2][2] = 4;
    in.m[0][3] = 10; in.m[1][3] = 20; in.m[2][3] = 30;
    ALVector scale; ALMatrix rot{};
    matrixDecompose(scale, rot, in);
    closef(scale.x, 2.0f, "d.scale.x");
    closef(scale.y, 3.0f, "d.scale.y");
    closef(scale.z, 4.0f, "d.scale.z");
    // rotation = identity (the columns were axis-aligned)
    closef(rot.m[0][0], 1.0f, "d.rot00"); closef(rot.m[1][1], 1.0f, "d.rot11");
    closef(rot.m[2][2], 1.0f, "d.rot22"); closef(rot.m[0][1], 0.0f, "d.rot01");
    closef(rot.m[1][0], 0.0f, "d.rot10"); closef(rot.m[2][1], 0.0f, "d.rot21");
    // translation zeroed
    if (rot.m[0][3] != 0.0f || rot.m[1][3] != 0.0f || rot.m[2][3] != 0.0f)
        throw std::runtime_error("decompose translation not zeroed");
    // Non-orthogonal: QR scale (2,2,4); out = in * per-column reciprocal —
    // the columns stay oblique (the original multiplies, it does not
    // orthonormalize). A naive column-length port would give scale.y = 2*sqrt2
    // and oblique out columns of length 1/sqrt2.
    ALMatrix inn{};
    inn.m[0][0] = 2; inn.m[1][0] = 0; inn.m[2][0] = 0;
    inn.m[0][1] = 2; inn.m[1][1] = 2; inn.m[2][1] = 0;
    inn.m[0][2] = 0; inn.m[1][2] = 0; inn.m[2][2] = 4;
    inn.m[0][3] = 7; inn.m[1][3] = 8; inn.m[2][3] = 9;
    ALVector sn; ALMatrix rotn{};
    matrixDecompose(sn, rotn, inn);
    closef(sn.x, 2.0f, "nd.scale.x"); closef(sn.y, 2.0f, "nd.scale.y");
    closef(sn.z, 4.0f, "nd.scale.z");
    closef(rotn.m[0][0], 1.0f, "nd.r00"); closef(rotn.m[1][0], 0.0f, "nd.r10");
    closef(rotn.m[2][0], 0.0f, "nd.r20");
    closef(rotn.m[0][1], 1.0f, "nd.r01"); closef(rotn.m[1][1], 1.0f, "nd.r11");
    closef(rotn.m[2][1], 0.0f, "nd.r21");
    closef(rotn.m[0][2], 0.0f, "nd.r02"); closef(rotn.m[1][2], 0.0f, "nd.r12");
    closef(rotn.m[2][2], 1.0f, "nd.r22");
    if (rotn.m[0][3] != 0.0f || rotn.m[1][3] != 0.0f || rotn.m[2][3] != 0.0f)
        throw std::runtime_error("nd: translation not zeroed");
    // Zero matrix: every scale 0 -> replaced by the 1e-07 literal (and the X
    // reciprocal is the 1e-07 literal itself, NOT its inverse); out stays
    // exactly zero.
    ALMatrix z{};
    ALVector sz; ALMatrix rotz{};
    matrixDecompose(sz, rotz, z);
    if (sz.x != 1e-07f || sz.y != 1e-07f || sz.z != 1e-07f)
        throw std::runtime_error("zero: scale not replaced by 1e-07");
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
            if (rotz.m[r][c] != 0.0f)
                throw std::runtime_error("zero: out not exactly zero");
    // Left-handed: QR scale (-1,-1,-1); out = in * per-column reciprocal.
    ALMatrix lh{};
    lh.m[0][0] = 1; lh.m[1][1] = -1; lh.m[2][2] = 1;
    ALVector slh; ALMatrix rotlh{};
    matrixDecompose(slh, rotlh, lh);
    closef(slh.x, -1.0f, "ld.sx"); closef(slh.y, -1.0f, "ld.sy");
    closef(slh.z, -1.0f, "ld.sz");
    closef(rotlh.m[0][0], -1.0f, "ld.r00"); closef(rotlh.m[1][1], 1.0f, "ld.r11");
    closef(rotlh.m[2][2], -1.0f, "ld.r22");
    closef(rotlh.m[0][1], 0.0f, "ld.r01"); closef(rotlh.m[1][0], 0.0f, "ld.r10");
    closef(rotlh.m[2][1], 0.0f, "ld.r21");
    printf("[PASS] decompose: scale (2,3,4), non-orthogonal QR (2,2,4), zero->1e-07, left-handed (-1,-1,-1)\n");
}

// ── ZVectorToMatrix: z=(0,0,1) -> identity; z=(1,0,0) -> known rotation ──
static void test_zvectormatrix() {
    ALMatrix m{};
    ALVector z{0.0f, 0.0f, 1.0f};
    zVectorToMatrix(z, m);
    // identity
    closef(m.m[0][0], 1.0f, "zvm00"); closef(m.m[1][1], 1.0f, "zvm11");
    closef(m.m[2][2], 1.0f, "zvm22"); closef(m.m[0][1], 0.0f, "zvm01");
    closef(m.m[1][0], 0.0f, "zvm10"); closef(m.m[2][0], 0.0f, "zvm20");
    closef(m.m[0][2], 0.0f, "zvm02"); closef(m.m[1][2], 0.0f, "zvm12");
    closef(m.m[2][1], 0.0f, "zvm21");
    ALVector z2{1.0f, 0.0f, 0.0f};
    ALMatrix m2{};
    zVectorToMatrix(z2, m2);
    // col0=(0,0,-1), col1=(0,1,0), col2=(1,0,0)
    closef(m2.m[2][0], -1.0f, "zvm2 c0z"); closef(m2.m[0][0], 0.0f, "zvm2 c0x");
    closef(m2.m[1][1], 1.0f, "zvm2 c1y"); closef(m2.m[0][2], 1.0f, "zvm2 c2x");
    printf("[PASS] zVectorToMatrix: (0,0,1)->identity, (1,0,0)->known rotation\n");
}

// ── Quat::Assign: 90deg Z rotation -> (0,0,sin45,cos45) ──
static void test_quatassign() {
    ALMatrix m{};   // RZ90: row-major [0,-1,0; 1,0,0; 0,0,1]
    m.m[0][0] = 0; m.m[0][1] = -1; m.m[0][2] = 0;
    m.m[1][0] = 1; m.m[1][1] = 0;  m.m[1][2] = 0;
    m.m[2][0] = 0; m.m[2][1] = 0;  m.m[2][2] = 1;
    ALQuat q;
    quatAssign(q, m);
    const float c45 = std::sqrt(0.5f);   // sin45 = cos45
    closef(q.w, c45, "q.w");
    closef(q.z, c45, "q.z");
    closef(q.x, 0.0f, "q.x");
    closef(q.y, 0.0f, "q.y");
    // identity -> (0,0,0,1)
    ALMatrix id{}; id.m[0][0] = id.m[1][1] = id.m[2][2] = 1.0f;
    ALQuat qi;
    quatAssign(qi, id);
    closef(qi.w, 1.0f, "qi.w"); closef(qi.x, 0.0f, "qi.x");
    closef(qi.y, 0.0f, "qi.y"); closef(qi.z, 0.0f, "qi.z");
    printf("[PASS] quatAssign: RZ90 -> (0,0,0.7071,0.7071), identity -> (0,0,0,1)\n");
}

// ── IsEquals: epsilon comparison ──
static void test_isequals() {
    if (!vectorIsEquals(vectorOne(), ALVector{1.0f, 1.0f, 1.0f}, 0.0001f))
        throw std::runtime_error("iseq equal");
    if (vectorIsEquals(vectorOne(), ALVector{1.001f, 1.0f, 1.0f}, 0.0001f))
        throw std::runtime_error("iseq far");
    if (!vectorIsEquals(vectorOne(), ALVector{1.00005f, 1.0f, 1.0f}, 0.0001f))
        throw std::runtime_error("iseq near");
    printf("[PASS] vectorIsEquals: epsilon comparison\n");
}

// ── IsEquals (2-arg, strict, 0x281c88): byte-exact per-component equality ──
static void test_isequals_exact() {
    if (!vectorIsEqualsExact(vectorOne(), ALVector{1.0f, 1.0f, 1.0f}))
        throw std::runtime_error("iseq-exact equal");
    if (vectorIsEqualsExact(vectorOne(), ALVector{2.0f, 1.0f, 1.0f}))
        throw std::runtime_error("iseq-exact x differs");
    if (vectorIsEqualsExact(vectorOne(), ALVector{1.0f, 2.0f, 1.0f}))
        throw std::runtime_error("iseq-exact y differs");
    if (vectorIsEqualsExact(vectorOne(), ALVector{1.0f, 1.0f, 2.0f}))
        throw std::runtime_error("iseq-exact z differs");
    // -0.0 == 0.0 holds (IEEE 754; the VFP vcmp Z flag is set for them).
    if (!vectorIsEqualsExact(ALVector{0.0f, 0.0f, 0.0f}, ALVector{-0.0f, 0.0f, 0.0f}))
        throw std::runtime_error("iseq-exact -0.0==0.0");
    // NaN != NaN (the VFP vcmp Z flag is unset on NaN).
    ALVector nanVec{1.0f, 1.0f, 1.0f};
    const uint32_t nanBits = 0x7fc00000u;  // quiet NaN
    std::memcpy(&nanVec.z, &nanBits, sizeof(nanBits));
    if (vectorIsEqualsExact(ALVector{1.0f, 1.0f, 1.0f}, nanVec))
        throw std::runtime_error("iseq-exact NaN != NaN");
    printf("[PASS] vectorIsEqualsExact: strict per-component equality\n");
}

// ── Assign (2-arg, ALVector -> ALVector, 0x281c3c): plain 3-float copy ──
static void test_vectorassign() {
    ALVector in{1.5f, -2.25f, 0.125f};
    ALVector out{};
    vectorAssign(out, in);
    if (out.x != in.x || out.y != in.y || out.z != in.z)
        throw std::runtime_error("assign copy");
    // Self-aliasing is safe (each source is read before its destination write).
    ALVector self{3.5f, -4.5f, 5.5f};
    vectorAssign(self, self);
    if (self.x != 3.5f || self.y != -4.5f || self.z != 5.5f)
        throw std::runtime_error("assign self-alias");
    printf("[PASS] vectorAssign: 3-float copy (alias-safe)\n");
}

// ── sceVu0RotTransPers / sceVu0ViewScreenMatrix: byte-exact vectors ──
// Vectors A-E from local:/research/R-l0missing_spec.md — re-verified
// 2026-08-22 by exact (Fraction) IEEE-754 emulation: A-D in-range (every
// intermediate hex bit below is exact); E is NaN-only, asserted on the
// integer out[] only (t2 lanes via isnan — NaN payloads are not fixed).

static uint32_t bits32(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

static ALMatrix44 mkMat44(float a0, float a1, float a2, float a3,
                          float a4, float a5, float a6, float a7,
                          float a8, float a9, float a10, float a11,
                          float a12, float a13, float a14, float a15) {
    ALMatrix44 m{};
    const float a[16] = {a0, a1, a2, a3, a4, a5, a6, a7,
                         a8, a9, a10, a11, a12, a13, a14, a15};
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            m.m[r][c] = a[r * 4 + c];
    return m;
}

// Vector A: w != 0, mode=0 — divide + x16 fixed-point path.
static void test_rottranspers_A() {
    ALMatrix44 m = mkMat44(2, 0, 0, 4, 0, 3, 0, -1, 0, 0, 4, 0.5f, 4, 5, 6, 2);
    ALVector v{1.0f, 2.0f, 3.0f};
    ALVector4 t1{}, t2{};
    vector4Assign(t1, v);
    vector4Transform44(t2, t1, m);
    if (bits32(t2.v[0]) != 0x40C00000u) throw std::runtime_error("A t2.x bits");
    if (bits32(t2.v[1]) != 0x40A00000u) throw std::runtime_error("A t2.y bits");
    if (bits32(t2.v[2]) != 0x41480000u) throw std::runtime_error("A t2.z bits");
    if (bits32(t2.v[3]) != 0x42080000u) throw std::runtime_error("A t2.w bits");
    const float inv_w = 1.0f / t2.v[3];
    if (bits32(inv_w) != 0x3CF0F0F1u) throw std::runtime_error("A inv_w bits");
    vector4Scaling2(t2, inv_w);
    if (bits32(t2.v[0]) != 0x3E34B4B5u) throw std::runtime_error("A div.x bits");
    if (bits32(t2.v[1]) != 0x3E169697u) throw std::runtime_error("A div.y bits");
    if (bits32(t2.v[2]) != 0x3EBC3C3Cu) throw std::runtime_error("A div.z bits");
    if (bits32(t2.v[3]) != 0x3F800000u) throw std::runtime_error("A div.w bits");
    int out[4] = {};
    sceVu0RotTransPers(out, &m, &v, 0);
    if (out[0] != 2 || out[1] != 2 || out[2] != 5 || out[3] != 16)
        throw std::runtime_error("A out");
    printf("[PASS] rotTransPers A: divide + x16 -> (2,2,5,16)\n");
}

// Vector B: same M/v, mode=1 — divide + direct int path.
static void test_rottranspers_B() {
    ALMatrix44 m = mkMat44(2, 0, 0, 4, 0, 3, 0, -1, 0, 0, 4, 0.5f, 4, 5, 6, 2);
    ALVector v{1.0f, 2.0f, 3.0f};
    int out[4] = {};
    sceVu0RotTransPers(out, &m, &v, 1);
    if (out[0] != 0 || out[1] != 0 || out[2] != 0 || out[3] != 1)
        throw std::runtime_error("B out");
    printf("[PASS] rotTransPers B: divide, mode 1 -> (0,0,0,1)\n");
}

// Vector C: w == 0, mode=1 — no divide; raw transformed ints.
static void test_rottranspers_C() {
    ALMatrix44 m = mkMat44(2, 0, 0, 4, 0, 3, 0, -1, 0, 0, 4, 0.5f, 0, 0, 0, 0);
    ALVector v{1.0f, 2.0f, 3.0f};
    ALVector4 t1{}, t2{};
    vector4Assign(t1, v);
    vector4Transform44(t2, t1, m);
    if (bits32(t2.v[0]) != 0x40C00000u) throw std::runtime_error("C t2.x bits");
    if (bits32(t2.v[1]) != 0x40A00000u) throw std::runtime_error("C t2.y bits");
    if (bits32(t2.v[2]) != 0x41480000u) throw std::runtime_error("C t2.z bits");
    if (bits32(t2.v[3]) != 0x00000000u) throw std::runtime_error("C t2.w bits");
    int out[4] = {};
    sceVu0RotTransPers(out, &m, &v, 1);
    if (out[0] != 6 || out[1] != 5 || out[2] != 12 || out[3] != 1)
        throw std::runtime_error("C out (FCVTZS(12.5) must be 12, toward zero)");
    printf("[PASS] rotTransPers C: w==0, mode 1 -> (6,5,12,1)\n");
}

// Vector C0: same M as C, mode=0.
static void test_rottranspers_C0() {
    ALMatrix44 m = mkMat44(2, 0, 0, 4, 0, 3, 0, -1, 0, 0, 4, 0.5f, 0, 0, 0, 0);
    ALVector v{1.0f, 2.0f, 3.0f};
    int out[4] = {};
    sceVu0RotTransPers(out, &m, &v, 0);
    if (out[0] != 96 || out[1] != 80 || out[2] != 200 || out[3] != 16)
        throw std::runtime_error("C0 out");
    printf("[PASS] rotTransPers C0: w==0, mode 0 -> (96,80,200,16)\n");
}

// Vector D: truncation-toward-zero discriminator, mode=1, identity M.
// Round-to-nearest would give (-1, 0, 2, 1) — this vector fails such a port.
static void test_rottranspers_D() {
    ALMatrix44 m = mkMat44(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
    ALVector v{-0.75f, 0.25f, 1.5f};
    ALVector4 t1{}, t2{};
    vector4Assign(t1, v);
    vector4Transform44(t2, t1, m);
    if (bits32(t2.v[0]) != 0xBF400000u) throw std::runtime_error("D t2.x bits");
    if (bits32(t2.v[1]) != 0x3E800000u) throw std::runtime_error("D t2.y bits");
    if (bits32(t2.v[2]) != 0x3FC00000u) throw std::runtime_error("D t2.z bits");
    if (bits32(t2.v[3]) != 0x3F800000u) throw std::runtime_error("D t2.w bits");
    int out[4] = {};
    sceVu0RotTransPers(out, &m, &v, 1);
    if (out[0] != 0 || out[1] != 0 || out[2] != 1 || out[3] != 1)
        throw std::runtime_error("D out (FCVTZS(-0.75) must be 0, not -1)");
    printf("[PASS] rotTransPers D: trunc-toward-zero -> (0,0,1,1)\n");
}

// Vector E: NaN w — NaN takes the divide path (architectural vcmp rule),
// all lanes NaN -> all-int-zero output. Assert integer out[] only.
static void test_rottranspers_E() {
    ALMatrix44 m = mkMat44(2, 0, 0, 4, 0, 3, 0, -1, 0, 0, 4, 0.5f, 4, 5, 6, 2);
    ALVector v{1.0f, NAN, 2.0f};
    ALVector4 t1{}, t2{};
    vector4Assign(t1, v);
    vector4Transform44(t2, t1, m);
    for (int i = 0; i < 4; ++i)
        if (!std::isnan(t2.v[i]))
            throw std::runtime_error("E t2 lane must be NaN (fma(NaN,0,x)=NaN)");
    int out1[4] = {};
    sceVu0RotTransPers(out1, &m, &v, 1);
    if (out1[0] != 0 || out1[1] != 0 || out1[2] != 0 || out1[3] != 1)
        throw std::runtime_error("E out mode 1");
    int out0[4] = {};
    sceVu0RotTransPers(out0, &m, &v, 0);
    if (out0[0] != 0 || out0[1] != 0 || out0[2] != 0 || out0[3] != 16)
        throw std::runtime_error("E out mode 0");
    printf("[PASS] rotTransPers E: NaN w -> divide path -> (0,0,0,1)/(0,0,0,16)\n");
}

// sceVu0ViewScreenMatrix: no-op stub — *out must be left untouched.
static void test_viewscreen_stub() {
    ALMatrix m{};
    sceVu0UnitMatrix(m);
    sceVu0ViewScreenMatrix(&m, 1, 2, 3, 4, 5, 6, 7, 8, 9);
    if (m.m[0][0] != 1.0f || m.m[1][1] != 1.0f || m.m[2][2] != 1.0f)
        throw std::runtime_error("stub must not write *out");
    if (m.m[0][1] != 0.0f || m.m[1][0] != 0.0f)
        throw std::runtime_error("stub must not write *out (offdiag)");
    printf("[PASS] sceVu0ViewScreenMatrix: no-op stub leaves *out untouched\n");
}

int main() {
    test_layout();
    test_unit_copy();
    test_apply_translation();
    test_apply_rotZ90();
    test_apply_scale_translate();
    test_mul_translation();
    test_mul_rotation();
    test_mul_db_alias();
    test_vector_ops();
    test_normalize();
    test_transpose();
    test_sin_table();
    test_rad2units_semantics();
    test_rotX90();
    test_rotY90();
    test_rotZ90();
    test_rotmatrix_compose();
    test_cross();
    test_cross_fma_rounding();
    test_innerproduct_fma();
    test_normalize_fma();
    test_inverse44();
    test_inverse_fma();
    test_camera_matrix();
    test_getscaling();
    test_decompose();
    test_zvectormatrix();
    test_quatassign();
    test_isequals();
    test_isequals_exact();
    test_vectorassign();
    test_viewscreen_stub();
    test_rottranspers_A();
    test_rottranspers_B();
    test_rottranspers_C();
    test_rottranspers_C0();
    test_rottranspers_D();
    test_rottranspers_E();
    printf("ALL gfx_math tests passed\n");
    return 0;
}
