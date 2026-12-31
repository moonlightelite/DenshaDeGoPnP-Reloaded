// tests/gfx_pdb_checkbound_test.cpp
//
// Verifies the REAL frustum cull (src/graphics/train_l4_impl.h:
// pdbCheckBoundReal, the port of PdbCheckBound 0x1a99c8) against the Ghidra
// decompile:
//   * part 1 (o.z <= ballSize): boxType 1/2 -> 0; boxType 0/other -> the
//     (shipped no-op) Vu0mic_CheckBoundBox3 -> 0;
//   * part 2 (o.z > ballSize): the screen-rectangle test
//     [1148..2948] x [1790..2306] at radius r = ballSize * screenScale / o.z
//     (fully outside -> 0xffffffff, fully inside -> 0, straddling -> the
//     near/far box tests, all stubs -> 0 / fall through);
//   * the view matrix is really used (the 4x4-thunk FMA order on the top 3
//     rows) and the screen scale is the REAL ScreenState::proj (not a
//     constant);
//   * the seam dispatch (unbound -> documented 0 fallback; bound -> the real
//     cull).
//
// The camera / screen fixtures are bound through the same seams the port
// uses (wgpGetCamera / winScreenPtr / winResolveScreen), exactly as the host
// does (train_l4_impl.h:bindL4Seams).

#include "../src/graphics/train_l4_impl.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "low4gb_fixture.h"

using namespace dgf::gfx;

static int g_checks = 0;
static int g_fails = 0;

static void eq(int got, int want, const char* what) {
    ++g_checks;
    if (got != want) {
        ++g_fails;
        std::fprintf(stderr, "FAIL: %s: got 0x%x want 0x%x\n", what,
                     static_cast<unsigned>(got), static_cast<unsigned>(want));
    }
}
static void okf(bool cond, const char* fmt, ...) {
    ++g_checks;
    if (cond) return;
    ++g_fails;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "FAIL: ");
    std::vfprintf(stderr, fmt, ap);
    std::fprintf(stderr, "\n");
    va_end(ap);
}
// The 32-bit pointer value of p; aborts when the address does not fit 32 bits (the fixtures are
// lowAlloc() memory, tests/low4gb_fixture.h).
using lowfx::u32;

// ── The fixtures ────────────────────────────────────────────────────────────
CameraMatrices g_cam{};
const CameraMatrices* fixtureCamFn(uint32_t) { return &g_cam; }
uint32_t fixtureScreenPtrFn(uint32_t) { return 0x1; }
ScreenState g_screen{};
ScreenState* fixtureResolveFn(uint32_t t) {
    return t == 0x1 ? &g_screen : nullptr;
}

// A world matrix = identity 3x3 + the translation (x, y, z).
static ALMatrix worldTrans(float x, float y, float z) {
    ALMatrix m{};
    m.m[0][0] = 1.0f; m.m[1][1] = 1.0f; m.m[2][2] = 1.0f;
    m.m[0][3] = x; m.m[1][3] = y; m.m[2][3] = z;
    return m;
}

// The DAT fixture: 8-byte header ("dAT\0" + count) + one (ptr,size) pair.
struct DatFixture {
    uint8_t header[8];
    Db2Pair pairs[1];
};

int main() {
    // ── The 32-bit-mapped DAT region (the datPtr is a 32-bit address) ──────
    const size_t REGION = 0x4000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host

    auto* dat = reinterpret_cast<DatFixture*>(region);
    dat->header[0] = 'd'; dat->header[1] = 'A'; dat->header[2] = 'T';
    dat->header[3] = 0;
    std::memcpy(dat->header + 4, "\x01\x00\x00\x00", 4);  // count = 1
    dat->pairs[0] = {0, 0};  // the bound-box word (the stubs ignore it)
    const uint32_t datPtr = u32(dat);

    // The ball size is the DAT entry count.
    const uint32_t ballSize = 10;

    auto makeHeader = [&](int boxType) -> const dgf::DatHeader* {
        auto* h = reinterpret_cast<dgf::DatHeader*>(dat);
        h->magic = static_cast<uint32_t>(boxType);
        h->entryCount = ballSize;
        return h;
    };

    // The identity camera (the default fixture).
    g_cam = FallbackCamera();
    g_screen.proj = 480.0f;  // the WinAlloc image value (camera_host.h)
    BindWgpGetCamera(&fixtureCamFn);
    BindWinScreenPtr(&fixtureScreenPtrFn);
    s_winResolveScreen = &fixtureResolveFn;
    BindPdbCheckBound(&pdbCheckBoundReal);

    // ── Part 1 (o.z <= ballSize): the ball test ────────────────────────────
    // v.z = 5 <= 10 = ballSize; identity view -> o.z = 5.
    {
        eq(pdbCheckBound(0, worldTrans(2000, 2000, 5),
                         u32(makeHeader(1))), 0, "part1 boxType1 -> 0");
        eq(pdbCheckBound(0, worldTrans(2000, 2000, 5),
                         u32(makeHeader(2))), 0, "part1 boxType2 -> 0");
        eq(pdbCheckBound(0, worldTrans(2000, 2000, 5),
                         u32(makeHeader(0))), 0, "part1 boxType0 (stub) -> 0");
        eq(pdbCheckBound(0, worldTrans(2000, 2000, 5),
                         u32(makeHeader(5))), 0, "part1 boxType5 (stub) -> 0");
    }

    // ── Part 2 (o.z > ballSize): the screen-rectangle test ─────────────────
    // o.z = 50 > 10; r = 10 * 480 / 50 = 96; screenPos = v (identity proj).
    {
        // Fully inside [1148..2948] x [1790..2306] at r = 96:
        // 1148 <= 2000-96, 2000+96 <= 2948, 1790 <= 2000-96, 2096 <= 2306.
        eq(pdbCheckBound(0, worldTrans(2000, 2000, 50),
                         u32(makeHeader(0))), 0, "part2 inside -> 0");
        // Fully outside (each edge):
        eq(pdbCheckBound(0, worldTrans(-1000, 2000, 50),
                         u32(makeHeader(0))), 0xffffffff, "part2 out left");
        eq(pdbCheckBound(0, worldTrans(4000, 2000, 50),
                         u32(makeHeader(0))), 0xffffffff, "part2 out right");
        eq(pdbCheckBound(0, worldTrans(2000, 3000, 50),
                         u32(makeHeader(0))), 0xffffffff, "part2 out top");
        eq(pdbCheckBound(0, worldTrans(2000, 500, 50),
                         u32(makeHeader(0))), 0xffffffff, "part2 out bottom");
    }

    // ── Part 2 straddling: the near/far box tests (stubs) ──────────────────
    // z = 50 (near: <= 100): x = 2880, r = 96 -> x-r = 2784 (not > 2948),
    // x+r = 2976 (> 2948, not fully inside) -> straddle.
    {
        eq(pdbCheckBound(0, worldTrans(2880, 2000, 50),
                         u32(makeHeader(0))), 0,
           "part2 straddle near boxType0 (stub) -> 0");
        eq(pdbCheckBound(0, worldTrans(2880, 2000, 50),
                         u32(makeHeader(1))), 0,
           "part2 straddle near boxType1 (fall through) -> 0");
        eq(pdbCheckBound(0, worldTrans(2880, 2000, 50),
                         u32(makeHeader(2))), 0,
           "part2 straddle near boxType2 (fall through) -> 0");
    }
    // z = 150 (far: > 100): x = 2930, r = 32 -> x-r = 2898, x+r = 2962
    // -> straddle.
    {
        eq(pdbCheckBound(0, worldTrans(2930, 2000, 150),
                         u32(makeHeader(1))), 0,
           "part2 straddle far boxType1 (Floor stub) -> 0");
        eq(pdbCheckBound(0, worldTrans(2930, 2000, 150),
                         u32(makeHeader(0))), 0,
           "part2 straddle far boxType0 (3_nz stub) -> 0");
        eq(pdbCheckBound(0, worldTrans(2930, 2000, 150),
                         u32(makeHeader(2))), 0,
           "part2 straddle far boxType2 (fall through) -> 0");
    }

    // ── The view matrix is really used (the 4x4-thunk FMA order) ───────────
    // A z-rotating view (rows = the basis) + a scaled z row:
    //   r0 = (cos30, sin30, 0, 0)
    //   r1 = (-sin30, cos30, 0, 0)
    //   r2 = (0, 0, 3, 0)
    // v = (100, 50, 5): o.z = dgf::vmlaf(50, 0, dgf::vmlaf(100, 0, 100*0)) ... = 15
    // (> 10 -> part 2; r = 10*480/15 = 320; screenPos = (100,50):
    // 320+100 = 420 < 1148 -> 0xffffffff). With the identity view the same
    // v gives o.z = 5 (part 1 -> 0) - the two cases must disagree.
    {
        const float c30 = std::cos(0.5235987755982988f);  // 30 deg
        const float s30 = std::sin(0.5235987755982988f);
        ALMatrix vrot{};
        vrot.m[0][0] = c30; vrot.m[0][1] = s30; vrot.m[0][2] = 0.0f;
        vrot.m[1][0] = -s30; vrot.m[1][1] = c30; vrot.m[1][2] = 0.0f;
        vrot.m[2][2] = 3.0f;

        // The reference o (the ported sceVu0ApplyMatrix44 op order):
        const ALVector v{100.0f, 50.0f, 5.0f};
        auto refRow = [&](int r) {
            float acc = v.x * vrot.m[r][0];
            acc = dgf::vmlaf(v.y, vrot.m[r][1], acc);
            acc = dgf::vmlaf(v.z, vrot.m[r][2], acc);
            return acc + vrot.m[r][3];
        };
        const float ozRef = refRow(2);
        okf(ozRef == 15.0f, "reference o.z == 15 (got %f)", ozRef);

        CameraMatrices saved = g_cam;
        g_cam.view = vrot;
        eq(pdbCheckBound(0, worldTrans(100, 50, 5), u32(makeHeader(0))),
           0xffffffff, "rotating view -> part 2 -> 0xffffffff");
        g_cam.view = saved.view;  // back to identity
        eq(pdbCheckBound(0, worldTrans(100, 50, 5), u32(makeHeader(0))),
           0, "identity view -> part 1 -> 0");

        // A view translation moves the origin (o.z = 5 + 200 = 205 -> part 2,
        // r = 10*480/205, x = 500: r + 500 < 1148 -> 0xffffffff).
        ALMatrix vt{};
        vt.m[0][0] = 1.0f; vt.m[1][1] = 1.0f; vt.m[2][2] = 1.0f;
        vt.m[2][3] = 200.0f;
        g_cam.view = vt;
        eq(pdbCheckBound(0, worldTrans(500, 2000, 5), u32(makeHeader(0))),
           0xffffffff, "view translation -> part 2 -> 0xffffffff");
        g_cam.view = saved.view;
        eq(pdbCheckBound(0, worldTrans(500, 2000, 5), u32(makeHeader(0))),
           0, "identity view same v -> part 1 -> 0");
    }

    // ── The screen scale is the REAL ScreenState::proj ─────────────────────
    // v = (1080, 2000, 50): r = 10*scale/50.
    //   scale 480 -> r = 96: r+x = 1176 (>= 1148), x-r = 984 (< 1148):
    //   straddle -> near (z = 50 <= 100) -> stub -> 0.
    //   scale 240 -> r = 48: r+x = 1128 (< 1148) -> 0xffffffff.
    {
        g_screen.proj = 480.0f;
        eq(pdbCheckBound(0, worldTrans(1080, 2000, 50), u32(makeHeader(0))),
           0, "scale 480 -> straddle -> 0");
        g_screen.proj = 240.0f;
        eq(pdbCheckBound(0, worldTrans(1080, 2000, 50), u32(makeHeader(0))),
           0xffffffff, "scale 240 -> out left -> 0xffffffff");
        g_screen.proj = 480.0f;
    }

    // ── The unbound-screen fallback (null ScreenState -> documented 0) ─────
    {
        s_winResolveScreen = nullptr;  // token resolves to null
        eq(pdbCheckBound(0, worldTrans(-1000, 2000, 50),
                         u32(makeHeader(0))), 0,
           "null screen -> documented in-bounds 0");
        s_winResolveScreen = &fixtureResolveFn;
    }

    // ── The seam dispatch (unbound -> documented 0 fallback) ───────────────
    {
        s_pdbCheckBound = nullptr;
        eq(pdbCheckBound(0, worldTrans(-1000, 2000, 50),
                         u32(makeHeader(0))), 0,
           "unbound seam -> documented 0");
        s_pdbCheckBound = &pdbCheckBoundReal;
        eq(pdbCheckBound(0, worldTrans(-1000, 2000, 50),
                         u32(makeHeader(0))), 0xffffffff,
           "bound seam -> the real cull");
    }

    lowfx::lowFree(region, REGION);

    if (g_fails == 0)
        std::printf("ALL OK (pdb_checkbound: %d checks)\n", g_checks);
    return g_fails == 0 ? 0 : 1;
}
