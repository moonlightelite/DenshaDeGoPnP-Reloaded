// Locks the sortPoly (0x1ae0d0) port against the verified disassembly.
//
// sortPoly walks the global poly buffer (polyBuff -> poly_end, 0x7c-byte
// records) and per non-skipped record: applies the optional 9-vertex base
// fixup (delta != 0), runs the pre-branch scale check (W0 == W1 == 0x1000
// -> dead ALVector2Imp::Assign into the never-read S+0x18 slot), then
// branches on flags bit 12 (4-color) / bit 13 (16-color) to build a
// 0x78-byte DALPrimCommand on the (reused, never re-zeroed) command slot
// and append it via DALPrimAdd, and ALWAYS calls CRsuspend2DMan(win, rec).
// Records with rec[0x04] == 0 or (int32)rec[0x0c] < 0 are skipped
// entirely. DALPrimDrawStart runs first, before any buffer check.
//
// The original's disassembly (392 instructions, 0x1ae0d0-0x1ae5ec, stubs
// at 0x1ae5d6/0x1ae5f0/0x1ae60c) fixes:
//
// * Constants (literal pool, verified with objdump): s18 = 0x3C008081
//   (8421505/2^30, the compiler's fold of 2/255f), s19 = 1/256 exact,
//   d8 = {1/4096, 1/4096} exact, clamp threshold 1.0f (vmov immediate).
// * Per-component color: (float)(int32)byte * s18, then vcmpe vs 1.0f +
//   (vmrs) + it hi -> clamp to 1.0f if > 1.0; the 4-color b3 and the
//   16-color D.b3 use it ls (<= 1.0 keeps the value, else 1.0f).
// * Scale: both W0 and W1 == 0x1000 -> Assign(dst, ALVector2::One)
//   (3 call sites: the dead pre-branch one at S+0x18, and the per-path
//   ones at S+0x20); else (float)(int32)Wi * (1/4096) with NO seam call.
//   The per-path slot S+0x20 is the cmd.scale Assign source; the 16-color
//   fast case RECOMPUTES it (the dead S+0x18 store is never the source).
// * 4-color: A = rec[0x1c] (loaded unconditionally at 0x1ae2e6 in the
//   pre-branch block, fast or normal flow), primType 0, colors at
//   cmd+0x20..+0x2c.
// * 16-color: A/B/C/D = rec[0x1c/0x28/0x34/0x40], primType 2, colors at
//   cmd+0x30..+0x6c (16 x clamp_hi except D.b3 = clamp_ls), and the RAW
//   4 words of ALColor::White (0x7312dc) str.w'd verbatim into
//   cmd+0x20..+0x2c.
// * The command's +0x20 "texPtr" slot is NEVER written: win (rec[0x10])
//   is loaded and immediately overwritten by the *(win + 0x334) screen
//   deref in both paths.
// * Vertices: point[0..7] = low16 of the FIXED rec words at
//   0x14,0x18,0x20,0x24,0x2c,0x30,0x38,0x3c (the 0x28/0x34/0x40 words are
//   color B/C/D, not vertices) - identical slot map in both paths.
//     [0x14] = B0+d, [0x18] = B1+B0, [0x24] = B3+B0, [0x30] = B5+B0,
//     [0x3c] = B0+B7, [0x20] = B2+d, [0x2c] = B4+d, [0x38] = B6+d
//   (the decompiler's "all + delta" is wrong for four of them).
// * Advance: rec += 0x7c; continue only while rec < poly_end (entry
//   guard: polyBuff non-null AND polyBuff < poly_end).
//
// The test drives a 5-record matrix (skipped / 4-color normal / 16-color
// fast / 16-color normal+fixup / 4-color stale-carry) plus the neither-
// bit record, the skip guards, and the null/empty-buffer negative
// controls, and locks the exact seam call sequence + the exact 0x78-byte
// command contents (bit-exact floats).
#include <cstdint>
#include <sys/mman.h>
#include "map_32bit_compat.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "graphics/sort_poly.h"
using namespace dgf;
using namespace dgf::gfx;
namespace sp = dgf::gfx::sortpoly_detail;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── bit-exact float compare ───────────────────────────────────────────────
static uint32_t floatBits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
static void checkFloatBits(const void* p, uint32_t bits, const char* what) {
  uint32_t got = *reinterpret_cast<const uint32_t*>(p);
  CHECK(got == bits, what);
  if (got != bits)
    std::printf("  %s: got 0x%08x want 0x%08x\n", what, got, bits);
}

// ── seam recording fixtures ───────────────────────────────────────────────
static int g_drawStartN = 0;
static void f_drawStart() { ++g_drawStartN; }

struct AssignCall {
  float* dst;
  const float* src;
};
static AssignCall g_assignCalls[16];
static int g_assignN = 0;
static void f_assign(float* dst, const float* src) {
  if (g_assignN < 16) g_assignCalls[g_assignN] = {dst, src};
  ++g_assignN;
  dst[0] = src[0];
  dst[1] = src[1];
}

static const size_t kCmdSize = 0x78;
static unsigned char g_cmds[16][kCmdSize];
static int g_addN = 0;
static void f_add(const DALPrimCommand* cmd) {
  if (g_addN < 16) std::memcpy(g_cmds[g_addN], cmd, kCmdSize);
  ++g_addN;
}

struct CrCall {
  void* win;      // (H_WIN*) rec[0x10] as pointer
  const void* rec;
};
static CrCall g_crCalls[16];
static int g_crN = 0;
static void f_cr(void* win, const void* rec) {
  if (g_crN < 16) g_crCalls[g_crN] = {win, rec};
  ++g_crN;
}

// ── global fixtures ───────────────────────────────────────────────────────
static uint8_t g_records[8 * 0x7c];
static uint8_t* g_polyBuff = g_records;
static const uint8_t* g_polyEnd = g_records;
// ALColor::White fixture - a distinctive pattern (NOT the real value; the
// port copies whatever words the bound slot holds, verbatim).
static const float g_white[4] = {0.5f, 0.25f, 1.0f, 3.14159265f};
// ALVector2::One fixture - the real value.
static const float g_one[2] = {1.0f, 1.0f};
// Window fixture: *(win + 0x334) = 0xDEADBEEF. mmap'd into the lower 2GB
// (MAP_32BIT) so the 32-bit win word round-trips on a 64-bit host.
static uint32_t* g_winObj = nullptr;
static uint32_t winAddr() {
  const uintptr_t a = reinterpret_cast<uintptr_t>(g_winObj);
#ifdef __LP64__
  CHECK(a < 0x80000000u, "win fixture must fit in 32 bits");
#endif
  return (uint32_t)a;
}

// Command field offsets (the port's cmd is a DALPrimCommand: +0x20 is the
// 4-color color4 / 16-color White region, +0x30 the color[16] region).
static const size_t o_screen = 0x00, o_point = 0x04, o_primType = 0x14,
                   o_scale = 0x18, o_c4 = 0x20, o_color = 0x30,
                   o_prio = 0x70, o_rot = 0x74;

// Record word access (0x7c bytes = 31 words).
struct Rec { uint32_t w[31]; };
static Rec& recAt(int i) { return *reinterpret_cast<Rec*>(&g_records[i * 0x7c]); }

static void resetCounters() {
  g_drawStartN = 0;
  g_assignN = 0;
  g_addN = 0;
  g_crN = 0;
}
static void bindAll() {
  sp::bindDalPrimDrawStart(f_drawStart);
  sp::bindALVector2Assign(f_assign);
  sp::bindDalPrimAdd(f_add);
  sp::bindCrSuspend2DMan(f_cr);
  sp::bindPolyBuff(&g_polyBuff);
  sp::bindPolyEnd(&g_polyEnd);
  sp::bindALColorWhite(g_white);
  sp::bindALVector2One(g_one);
}

// Expected color component: the original's exact op sequence
// (float)(int32)byte * s18, then the it-hi / it-ls clamp.
static float expColor(uint32_t byte, bool ls) {
  const float f = (float)(int32_t)byte * sp::kColorScale;
  return ls ? (f <= 1.0f ? f : 1.0f) : (f > 1.0f ? 1.0f : f);
}

int main() {
  // Win fixture in the lower 2GB (the MAP_32BIT arena pattern - the
  // original's win word is 32 bits and the port dereferences it).
  void* region = mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
  if (region == MAP_FAILED) {
    std::printf("sort_poly_test: the MAP_32BIT arena failed\n");
    return 2;
  }
  g_winObj = static_cast<uint32_t*>(region);
  g_winObj[0x334 / 4] = 0xDEADBEEF;
  bindAll();

  // ── T0: lock the literal-pool constants bit-exactly ──────────────────
  CHECK(floatBits(sp::kColorScale) == 0x3C008081, "kColorScale bits");
  CHECK(floatBits(sp::kPriorityScale) == 0x3B800000, "kPriorityScale bits");
  CHECK(floatBits(sp::kVec2Scale) == 0x39800000, "kVec2Scale bits");
  // Key clamp/scale products (independently computed):
  CHECK(floatBits(expColor(0, false)) == 0x00000000, "color 0");
  CHECK(floatBits(expColor(64, false)) == 0x3F008081, "color 64");
  CHECK(floatBits(expColor(127, false)) == 0x3F7EFF00, "color 127");
  CHECK(floatBits(expColor(128, false)) == 0x3F800000, "color 128 hi-clamp");
  CHECK(floatBits(expColor(255, false)) == 0x3F800000, "color 255 hi-clamp");
  CHECK(floatBits(expColor(255, true)) == 0x3F800000, "color 255 ls-clamp");
  CHECK(floatBits(expColor(127, true)) == 0x3F7EFF00, "color 127 ls-keep");
  CHECK(floatBits((float)(int32_t)0x14 * sp::kVec2Scale) == 0x3BA00000,
        "scale 0x14");
  CHECK(floatBits((float)(int32_t)0x2A * sp::kVec2Scale) == 0x3C280000,
        "scale 0x2A");
  CHECK(floatBits((float)(int32_t)0x0800 * sp::kVec2Scale) == 0x3F000000,
        "scale 0x0800");
  CHECK(floatBits((float)(int32_t)0x1000 * sp::kVec2Scale) == 0x3F800000,
        "scale 0x1000 (exactly 1.0 - the fast-path fold)");
  CHECK(floatBits((float)(int32_t)0x0400 * sp::kVec2Scale) == 0x3E800000,
        "scale 0x0400");
  CHECK(floatBits((float)(int32_t)0x0600 * sp::kVec2Scale) == 0x3EC00000,
        "scale 0x0600");

  // ── T1: the 5-record matrix ──────────────────────────────────────────
  // R0: skipped (enabled == 0) - even though flags carry bit12 and the
  //     delta is non-zero (nothing may run, the record unmutated).
  {
    Rec& r = recAt(0);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 0;                 // enabled = 0
    r.w[3] = 0x1000;            // bit12 set (would be 4-color if enabled)
    r.w[4] = winAddr();
    r.w[22] = 0x100;            // delta (must NOT be applied)
    r.w[23] = 0x11111111;       // B0
  }
  // R1: 4-color, normal scale (W0=0x14, W1=0x2A), clamp mix.
  {
    Rec& r = recAt(1);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;                 // enabled
    r.w[2] = 0xFFFFFFE0;        // prio = -32 -> -0.125f (0xBE000000)
    r.w[3] = 0x1000;            // bit12 -> 4-color
    r.w[4] = winAddr();
    r.w[5] = 0xFFFF1234;        // v0 (low16 -> 0x1234)
    r.w[6] = 0x00005678;        // v1
    r.w[7] = 0xFF804000;        // A: b0=0, b1=64, b2=128, b3=255
    r.w[8] = 0xFFFF9ABC;        // v2
    r.w[9] = 0x0000DEF0;        // v3
    r.w[11] = 0xFFFF1111;       // v4
    r.w[12] = 0x00002222;       // v5
    r.w[14] = 0xFFFF3333;       // v6
    r.w[15] = 0x00004444;       // v7
    r.w[19] = 0x14;             // W0
    r.w[20] = 0x2A;             // W1
    r.w[21] = 0x5;              // rot -> 0x50
  }
  // R2: 16-color, FAST scale (W0 = W1 = 0x1000 -> 3 Assign calls).
  {
    Rec& r = recAt(2);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;
    r.w[2] = 0x100;             // prio = 256 -> 1.0f
    r.w[3] = 0x2000;            // bit13 -> 16-color
    r.w[4] = winAddr();
    r.w[5] = 0x10001; r.w[6] = 0x20002; r.w[8] = 0x30003;
    r.w[9] = 0x40004; r.w[11] = 0x50005; r.w[12] = 0x60006;
    r.w[14] = 0x70007; r.w[15] = 0x80008;
    r.w[7] = 0x00804000;        // A: 0, 64, 128, 0
    r.w[10] = 0xFF00FFFF;       // B: 255, 255, 0, 255 (LE byte order)
    r.w[13] = 0x80808080;       // C: 128 x4
    r.w[16] = 0x7F7F7F7F;       // D: 127 x4
    r.w[19] = 0x1000;           // W0
    r.w[20] = 0x1000;           // W1
    r.w[21] = 0;
  }
  // R3: 16-color, normal scale (W0=0x0800, W1=0x1000 - W1 alone must NOT
  //     fast-path) + the delta fixup (delta = 0x10000).
  {
    Rec& r = recAt(3);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;
    r.w[2] = 0x10000;           // prio = 65536 -> 256.0f
    r.w[3] = 0x2000;
    r.w[4] = winAddr();
    r.w[7] = 0x11223344;        // A: 68, 51, 34, 17
    r.w[10] = 0x55667788;       // B: 136, 119, 102, 85
    r.w[13] = 0x99AABBCC;       // C: 204, 187, 170, 153
    r.w[16] = 0x0F1E2D3C;       // D: 60, 45, 30, 15
    r.w[19] = 0x0800;           // W0 -> 0.5
    r.w[20] = 0x1000;           // W1 -> 1.0 (both must match to fast-path)
    r.w[21] = 0x12345678;       // rot -> 0x23456780
    r.w[22] = 0x00010000;       // delta
    r.w[23] = 0x6D001234;       // B0
    r.w[24] = 0x6D005678;       // B1
    r.w[25] = 0x6D009ABC;       // B2
    r.w[26] = 0x6D00DEF0;       // B3
    r.w[27] = 0x6D001111;       // B4
    r.w[28] = 0x6D002222;       // B5
    r.w[29] = 0x6D003333;       // B6
    r.w[30] = 0x6D004444;       // B7
  }
  // R4: 4-color, normal scale - the stale-carry check: its unwritten
  //     color[16] region must equal R3's 16 colors (the reused, never
  //     re-zeroed command slot).
  {
    Rec& r = recAt(4);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;
    r.w[2] = 0x80000000;        // prio = INT32_MIN -> -8388608.0f
    r.w[3] = 0x1000;
    r.w[4] = winAddr();
    r.w[5] = 0xAAAA0001; r.w[6] = 0xAAAA0002; r.w[8] = 0xAAAA0003;
    r.w[9] = 0xAAAA0004; r.w[11] = 0xAAAA0005; r.w[12] = 0xAAAA0006;
    r.w[14] = 0xAAAA0007; r.w[15] = 0xAAAA0008;
    r.w[7] = 0x7F804000;        // A: 0, 64, 128, 127
    r.w[19] = 0x0400;           // W0 -> 0.25
    r.w[20] = 0x0600;           // W1 -> 0.375
    r.w[21] = 0xDEADBEEF;       // rot -> 0xEADBEEF0
  }

  resetCounters();
  g_polyBuff = g_records;
  g_polyEnd = g_records + 5 * 0x7c;
  impl_sortPoly();

  // -- global call sequence ------------------------------------------------
  CHECK(g_drawStartN == 1, "DrawStart once, first");
  // R0: nothing. R1: 1 Assign (cmd.scale). R2: 3 Assigns (dead, vec2,
  // cmd.scale). R3: 1 Assign (cmd.scale). R4: 1 Assign (cmd.scale).
  CHECK(g_assignN == 6, "Assign count 6");
  CHECK(g_addN == 4, "DALPrimAdd count 4 (R0 skipped)");
  CHECK(g_crN == 4, "CRsuspend count 4 (R0 skipped)");
  // Assign srcs (indices: 0=R1 cmd.scale, 1..3=R2 dead/vec2/cmd.scale,
  // 4=R3 cmd.scale, 5=R4 cmd.scale): the fast-path ones come from
  // ALVector2::One, the cmd.scale ones from the impl's vec2 slots.
  CHECK(g_assignCalls[0].src != g_one, "R1 Assign src is the computed vec2");
  CHECK(g_assignCalls[1].src == g_one, "R2 dead Assign src = One");
  // R2's three: [dead <- One], [vec2 <- One], [cmd.scale <- vec2].
  CHECK(g_assignCalls[2].src == g_one, "R2 vec2 Assign src = One");
  CHECK(g_assignCalls[3].src != g_one, "R2 cmd.scale Assign src = vec2");
  CHECK(g_assignCalls[1].dst != g_assignCalls[2].dst,
        "dead slot != vec2 slot");
  CHECK(g_assignCalls[2].dst != g_assignCalls[3].dst,
        "vec2 slot != cmd.scale slot");
  // CRsuspend args: win pointer + record address, in order.
  for (int i = 0; i < 4; ++i) {
    const int recIdx = i + 1;  // R0 skipped
    CHECK(g_crCalls[i].win == (void*)winAddr(), "CR win arg");
    CHECK(g_crCalls[i].rec == g_records + recIdx * 0x7c, "CR rec arg");
  }

  // -- R1 command (4-color normal) -----------------------------------------
  {
    const unsigned char* c = g_cmds[0];
    checkFloatBits(c + o_screen, 0xDEADBEEF, "R1 screen");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_primType) == 0,
          "R1 primType 0");
    checkFloatBits(c + o_scale, 0x3BA00000, "R1 scale[0]");
    checkFloatBits(c + o_scale + 4, 0x3C280000, "R1 scale[1]");
    checkFloatBits(c + o_c4, 0x00000000, "R1 c4[0] (b0=0)");
    checkFloatBits(c + o_c4 + 4, 0x3F008081, "R1 c4[1] (b1=64)");
    checkFloatBits(c + o_c4 + 8, 0x3F800000, "R1 c4[2] (b2=128 hi-clamp)");
    checkFloatBits(c + o_c4 + 12, 0x3F800000, "R1 c4[3] (b3=255 ls-clamp)");
    const uint16_t expPts[8] = {0x1234, 0x5678, 0x9ABC, 0xDEF0,
                                0x1111, 0x2222, 0x3333, 0x4444};
    for (int i = 0; i < 8; ++i)
      CHECK(*reinterpret_cast<const uint16_t*>(c + o_point + 2 * i) ==
                expPts[i],
            "R1 vertex");
    checkFloatBits(c + o_prio, 0xBE000000, "R1 drawPriority");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_rot) == 0x50, "R1 rotation");
    // First record of the call: unwritten color[16] region is zero
    // (documented deviation from the original's stack garbage).
    for (int i = 0; i < 16; ++i)
      checkFloatBits(c + o_color + 4 * i, 0x00000000, "R1 stale zero");
  }

  // -- R2 command (16-color fast) ------------------------------------------
  {
    const unsigned char* c = g_cmds[1];
    checkFloatBits(c + o_screen, 0xDEADBEEF, "R2 screen");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_primType) == 2,
          "R2 primType 2");
    checkFloatBits(c + o_scale, 0x3F800000, "R2 scale[0] (fast One)");
    checkFloatBits(c + o_scale + 4, 0x3F800000, "R2 scale[1] (fast One)");
    // c4 region = RAW White fixture words (verbatim, no float ops).
    CHECK(std::memcmp(c + o_c4, g_white, 16) == 0, "R2 c4 = White words");
    // 16 colors: A(0,64,128,0) B(255,255,0,255) C(128x4) D(127x4).
    // Little-endian byte order: b0 = LSB of each word.
    const uint32_t bytes[16] = {0, 64, 128, 0, 255, 255, 0, 255,
                                128, 128, 128, 128, 127, 127, 127, 127};
    for (int i = 0; i < 16; ++i) {
      const float e = expColor(bytes[i], i == 15);
      checkFloatBits(c + o_color + 4 * i, floatBits(e), "R2 color");
    }
    // Spot-lock the key bits explicitly.
    checkFloatBits(c + o_color + 4 * 1, 0x3F008081, "R2 color[1] = 64*s18");
    checkFloatBits(c + o_color + 4 * 2, 0x3F800000, "R2 color[2] = 128->1.0");
    checkFloatBits(c + o_color + 4 * 12, 0x3F7EFF00, "R2 color[12] = 127*s18");
    checkFloatBits(c + o_color + 4 * 15, 0x3F7EFF00,
                   "R2 color[15] = 127*s18 (ls keeps < 1.0)");
    const uint16_t expPts[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    for (int i = 0; i < 8; ++i)
      CHECK(*reinterpret_cast<const uint16_t*>(c + o_point + 2 * i) ==
                expPts[i],
            "R2 vertex");
    checkFloatBits(c + o_prio, 0x3F800000, "R2 drawPriority");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_rot) == 0, "R2 rotation");
  }
  // -- R3 command (16-color normal + fixup) --------------------------------
  {
    const unsigned char* c = g_cmds[2];
    checkFloatBits(c + o_screen, 0xDEADBEEF, "R3 screen");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_primType) == 2,
          "R3 primType 2");
    checkFloatBits(c + o_scale, 0x3F000000, "R3 scale[0] (0x0800 -> 0.5)");
    checkFloatBits(c + o_scale + 4, 0x3F800000,
                   "R3 scale[1] (0x1000 -> 1.0, normal path)");
    CHECK(std::memcmp(c + o_c4, g_white, 16) == 0, "R3 c4 = White words");
    const uint32_t bytes[16] = {68, 51, 34, 17,   136, 119, 102, 85,
                                204, 187, 170, 153, 60, 45, 30, 15};
    for (int i = 0; i < 16; ++i) {
      const float e = expColor(bytes[i], i == 15);
      checkFloatBits(c + o_color + 4 * i, floatBits(e), "R3 color");
    }
    // 136*s18 > 1.0 -> clamped; its neighbors are not.
    checkFloatBits(c + o_color + 4 * 4, 0x3F800000, "R3 color[4] clamped");
    checkFloatBits(c + o_color + 4 * 5, floatBits(expColor(119, false)),
                   "R3 color[5] unclamped");
    // Vertices come from the FIXED record words:
    //  [0x14]=B0+d, [0x18]=B1+B0, [0x20]=B2+d, [0x24]=B3+B0, [0x2c]=B4+d,
    //  [0x30]=B5+B0, [0x38]=B6+d, [0x3c]=B0+B7
    const uint16_t expPts[8] = {0x1234, 0x68AC, 0x9ABC, 0xF124,
                                0x1111, 0x3456, 0x3333, 0x5678};
    for (int i = 0; i < 8; ++i)
      CHECK(*reinterpret_cast<const uint16_t*>(c + o_point + 2 * i) ==
                expPts[i],
            "R3 fixed vertex");
    checkFloatBits(c + o_prio, 0x43800000, "R3 drawPriority");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_rot) == 0x23456780,
          "R3 rotation (<< 4)");
  }
  // The fixup mutated the record IN PLACE (exact 8 stores, 32-bit).
  {
    Rec& r = recAt(3);
    const uint32_t exp[8] = {0x6D011234, 0xDA0068AC, 0x6D019ABC, 0xDA00F124,
                             0x6D011111, 0xDA003456, 0x6D013333, 0xDA005678};
    const size_t off[8] = {0x14, 0x18, 0x20, 0x24, 0x2c, 0x30, 0x38, 0x3c};
    for (int i = 0; i < 8; ++i)
      CHECK(r.w[off[i] / 4] == exp[i], "R3 fixup store");
    // The color words and bases are untouched.
    CHECK(r.w[7] == 0x11223344 && r.w[10] == 0x55667788 &&
              r.w[13] == 0x99AABBCC && r.w[16] == 0x0F1E2D3C,
          "R3 color words untouched");
    CHECK(r.w[23] == 0x6D001234 && r.w[30] == 0x6D004444,
          "R3 base words untouched");
  }

  // -- R4 command (4-color, stale carry) ------------------------------------
  {
    const unsigned char* c = g_cmds[3];
    checkFloatBits(c + o_screen, 0xDEADBEEF, "R4 screen");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_primType) == 0,
          "R4 primType 0");
    checkFloatBits(c + o_scale, 0x3E800000, "R4 scale[0] (0.25)");
    checkFloatBits(c + o_scale + 4, 0x3EC00000, "R4 scale[1] (0.375)");
    checkFloatBits(c + o_c4, 0x00000000, "R4 c4[0]");
    checkFloatBits(c + o_c4 + 4, 0x3F008081, "R4 c4[1] (64)");
    checkFloatBits(c + o_c4 + 8, 0x3F800000, "R4 c4[2] (128 hi-clamp)");
    checkFloatBits(c + o_c4 + 12, 0x3F7EFF00, "R4 c4[3] (127 ls-keep)");
    const uint16_t expPts[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    for (int i = 0; i < 8; ++i)
      CHECK(*reinterpret_cast<const uint16_t*>(c + o_point + 2 * i) ==
                expPts[i],
            "R4 vertex");
    checkFloatBits(c + o_prio, 0xCB000000, "R4 drawPriority (INT32_MIN/256)");
    CHECK(*reinterpret_cast<const int32_t*>(c + o_rot) == 0xEADBEEF0,
          "R4 rotation");
    // STALE CARRY: the unwritten color[16] region of this 4-color command
    // is R3's 16 colors (the reused slot was never re-zeroed - the
    // original's observable behavior).
    CHECK(std::memcmp(c + o_color, g_cmds[2] + o_color, 64) == 0,
          "R4 color[16] stale == R3's 16 colors");
  }

  // ── T2: neither-bit record (bit12/bit13 clear) + dead Assign + fixup ──
  {
    Rec& r = recAt(0);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;                 // enabled
    r.w[3] = 0x100;             // neither bit12 nor bit13
    r.w[4] = winAddr();
    r.w[19] = 0x1000;           // W0
    r.w[20] = 0x1000;           // W1 -> pre-branch dead Assign fires
    r.w[22] = 0x100;            // delta -> fixup runs
    r.w[23] = 0x50000001;       // B0
    r.w[24] = 0x50000002;       // B1
    r.w[30] = 0x50000008;       // B7
  }
  resetCounters();
  g_polyBuff = g_records;       // just the one record
  g_polyEnd = g_records + 0x7c;
  impl_sortPoly();
  CHECK(g_drawStartN == 1, "T2 DrawStart");
  CHECK(g_assignN == 1, "T2 exactly the dead Assign");
  CHECK(g_assignCalls[0].src == g_one, "T2 dead Assign src = One");
  CHECK(g_addN == 0, "T2 NO DALPrimAdd (neither bit)");
  CHECK(g_crN == 1, "T2 CRsuspend still runs");
  CHECK(g_crCalls[0].win == (void*)winAddr() && g_crCalls[0].rec == g_records,
        "T2 CR args");
  CHECK(recAt(0).w[0x14 / 4] == 0x50000101, "T2 fixup [0x14] = B0 + delta");
  CHECK(recAt(0).w[0x18 / 4] == 0xA0000003, "T2 fixup [0x18] = B1 + B0");
  CHECK(recAt(0).w[0x3c / 4] == 0xA0000009, "T2 fixup [0x3c] = B0 + B7");

  // ── T3: skip guards - the fixup must NOT run for skipped records ──────
  {
    Rec& r0 = recAt(0);
    std::memset(&r0, 0, sizeof(r0));
    r0.w[1] = 0;                // enabled = 0 (skip)
    r0.w[3] = 0x1000;
    r0.w[22] = 0x200;           // delta present
    r0.w[23] = 0x40000001;
    Rec& r1 = recAt(1);
    std::memset(&r1, 0, sizeof(r1));
    r1.w[1] = 1;
    r1.w[3] = 0x80000000;       // (int32) flags < 0 (skip)
    r1.w[22] = 0x200;
    r1.w[23] = 0x40000001;
  }
  resetCounters();
  g_polyBuff = g_records;
  g_polyEnd = g_records + 2 * 0x7c;
  impl_sortPoly();
  CHECK(g_drawStartN == 1, "T3 DrawStart");
  CHECK(g_assignN == 0, "T3 no Assign");
  CHECK(g_addN == 0, "T3 no Add");
  CHECK(g_crN == 0, "T3 no CRsuspend for skipped records");
  CHECK(recAt(0).w[0x14 / 4] == 0, "T3 R0 fixup skipped");
  CHECK(recAt(1).w[0x14 / 4] == 0, "T3 R1 fixup skipped");

  // ── T4: negative controls - empty and null buffers ─────────────────────
  {
    resetCounters();
    g_polyBuff = g_records;
    g_polyEnd = g_records;      // polyBuff == poly_end (empty)
    impl_sortPoly();
    CHECK(g_drawStartN == 1, "T4a empty: DrawStart only");
    CHECK(g_assignN == 0 && g_addN == 0 && g_crN == 0, "T4a no other calls");

    resetCounters();
    g_polyBuff = nullptr;       // null polyBuff
    impl_sortPoly();
    CHECK(g_drawStartN == 1, "T4b null: DrawStart only");
    CHECK(g_assignN == 0 && g_addN == 0 && g_crN == 0, "T4b no other calls");

    resetCounters();
    sp::bindPolyEnd(nullptr);   // unbound polyEnd slot
    g_polyBuff = g_records;
    impl_sortPoly();
    CHECK(g_drawStartN == 1, "T4c unbound polyEnd: DrawStart only");
    CHECK(g_assignN == 0 && g_addN == 0 && g_crN == 0, "T4c no other calls");
    bindAll();                  // restore
  }

  // ── T5: null-guarded seam - unbound DALPrimAdd is skipped, others run ─
  {
    Rec& r = recAt(0);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;
    r.w[3] = 0x1000;            // 4-color
    r.w[4] = winAddr();
    r.w[7] = 0x10203040;
    r.w[19] = 0x0800;
    r.w[20] = 0x1000;
    resetCounters();
    sp::bindDalPrimAdd(nullptr);
    g_polyBuff = g_records;
    g_polyEnd = g_records + 0x7c;
    impl_sortPoly();
    CHECK(g_drawStartN == 1, "T5 DrawStart");
    CHECK(g_addN == 0, "T5 unbound Add skipped");
    CHECK(g_assignN == 1, "T5 cmd.scale Assign still runs");
    CHECK(g_crN == 1, "T5 CRsuspend still runs");
    sp::bindDalPrimAdd(f_add);  // restore
  }

  // ── T6: the fast path requires BOTH words (W0 alone / W1 alone) ────────
  {
    Rec& r = recAt(0);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;
    r.w[3] = 0x1000;            // 4-color
    r.w[4] = winAddr();
    r.w[19] = 0x1000;           // W0 fast, W1 normal -> NO Assign,
    r.w[20] = 0x0800;           // computed vec2 {1.0, 0.5}
    resetCounters();
    g_polyBuff = g_records;
    g_polyEnd = g_records + 0x7c;
    impl_sortPoly();
    CHECK(g_assignN == 1, "T6 only the cmd.scale Assign (W0 alone != fast)");
    CHECK(g_assignCalls[0].src != g_one, "T6 src = computed vec2");
    CHECK(floatBits(*reinterpret_cast<const float*>(g_cmds[0] + o_scale)) ==
              0x3F800000,
          "T6 scale[0] = 1.0 (computed)");
    CHECK(floatBits(*reinterpret_cast<const float*>(g_cmds[0] + o_scale + 4)) ==
              0x3F000000,
          "T6 scale[1] = 0.5 (computed)");
  }

  // ── T7: 4-color FAST path - same 3-Assign shape as the 16-color fast ─
  {
    Rec& r = recAt(0);
    std::memset(&r, 0, sizeof(r));
    r.w[1] = 1;
    r.w[3] = 0x1000;            // 4-color
    r.w[4] = winAddr();
    r.w[7] = 0x10203040;
    r.w[19] = 0x1000;           // W0 = W1 = 0x1000 -> fast
    r.w[20] = 0x1000;
    resetCounters();
    g_polyBuff = g_records;
    g_polyEnd = g_records + 0x7c;
    impl_sortPoly();
    CHECK(g_assignN == 3, "T7 4-color fast: dead + vec2 + cmd.scale");
    CHECK(g_assignCalls[0].src == g_one, "T7 dead src = One");
    CHECK(g_assignCalls[1].src == g_one, "T7 vec2 src = One");
    CHECK(g_assignCalls[2].src != g_one, "T7 cmd.scale src = vec2");
    CHECK(floatBits(*reinterpret_cast<const float*>(g_cmds[0] + o_scale)) ==
              0x3F800000,
          "T7 scale[0] = 1.0 (fast One)");
    CHECK(floatBits(*reinterpret_cast<const float*>(g_cmds[0] + o_scale + 4)) ==
              0x3F800000,
          "T7 scale[1] = 1.0 (fast One)");
    checkFloatBits(g_cmds[0] + o_c4, floatBits(expColor(0x40, false)),
                   "T7 c4[0] (b0=0x40)");
    checkFloatBits(g_cmds[0] + o_c4 + 4, floatBits(expColor(0x30, false)),
                   "T7 c4[1] (b1=0x30)");
    checkFloatBits(g_cmds[0] + o_c4 + 8, floatBits(expColor(0x20, false)),
                   "T7 c4[2] (b2=0x20)");
    checkFloatBits(g_cmds[0] + o_c4 + 12, floatBits(expColor(0x10, true)),
                   "T7 c4[3] (b3=0x10, ls)");
    CHECK(g_addN == 1 && g_crN == 1, "T7 Add + CRsuspend run");
  }

  if (failures == 0) std::printf("PASS sort_poly_test\n");
  return failures ? 1 : 0;
}
