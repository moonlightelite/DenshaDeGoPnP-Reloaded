// Locks the ViewComSet (0x1dd0f1) port against the disassembly.
//
// ViewComSet is the outer-view camera keyframe resolver (142 instructions,
// 0x1dd0f0-0x1dd306, literal pool 0x1dd308). It stages the 6 args into the
// camera block @ 0x6d5748, decides the in-segment run distance fVar1 (0.0f on
// the matched path; RilGetRoutePosDistForword in the _RunDir direction
// otherwise), then runs a 24-term single-rounding (vmla -> fmaf) camera lerp
// over the 96-byte VIEW_CTR_CMD record into the camera output words.
//
// The exact behaviour locked here:
//   1.  staging: block+0x00 = a, +0x04 = d, +0x18 = *b, +0x1c = *c
//   2.  matched  : a == *b && *c == d -> fVar1 = 0.0f (no RilGet call)
//   3.  _RunDir>0: fVar1 = RilGet(&0x6d5748, &0x6d5760); <0 -> swapped
//   4.  _RunDir<=0: fVar1 = RilGet(&0x6d5760, &0x6d5748); <0 -> swapped
//   5.  the full lerp output words (independently transcribed below from the
//       disassembly addresses 0x1dd14c-0x1dd2b0)
//
// refLerp() is an INDEPENDENT transcription of the areapos lerp straight from
// the disassembly (each op tagged with its source address) - it does not call
// or copy the port, so it cross-checks the port's register mapping, op order,
// and fmaf rounding.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "graphics/viewcom_set.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Independent lerp reference (from disasm 0x1dd14c-0x1dd2b0) ──────────────
struct CamOut {
  float w16, w17, w18, w19, w20, w22, w23, w24;
  float w27, w33, w38, w39, w40, w42, w43, w44, w46, w47, w12;
  int32_t w26, w32;
};

static CamOut refLerp(const float* cm, float fVar1, float tto, float vmm,
                      int32_t runDir, float e, int32_t aWord, float d) {
  CamOut o{};
  float s0 = tto < 0 ? -tto : tto;  // 0x1dd14c vldr s0,[r4,#0x34]; 0x1dd154 absf
  float s1 = 1.0f / e;              // 0x1dd158 vmov s1,1.0f; 0x1dd160 vdiv s1,s1,s16
  float s14 = cm[0];                // 0x1dd15c
  float s18 = cm[2];                // 0x1dd164
  float s12 = fVar1;                // 0x1dd16c vldr s12,[r4,#0x30] (= fVar1, stored)
  float s13 = cm[4];                // 0x1dd170
  s18 = s18 - s14;                  // 0x1dd174
  float s16 = cm[12];               // 0x1dd178
  s0 = s12 - s0;                    // 0x1dd17c
  float s20 = cm[5];                // 0x1dd180
  s18 = s18 * vmm;                  // 0x1dd184
  float s19 = cm[6];                // 0x1dd188
  s14 = s14 * vmm;                  // 0x1dd18c
  float s2 = cm[13];                // 0x1dd190
  float s3 = cm[14];                // 0x1dd194
  s16 = s16 - s13;                  // 0x1dd198
  s18 = s18 * s1;                   // 0x1dd19c
  float s17 = cm[1];                // 0x1dd1a0
  float s7 = (float)runDir;         // 0x1dd1a4 vldr s7,[r6]; 0x1dd1d0 vcvt
  float s4 = cm[3];                 // 0x1dd1a8
  s14 = std::fmaf(s0, s18, s14);    // 0x1dd1ac
  s2 = s2 - s20;                    // 0x1dd1b0
  s3 = s3 - s19;                    // 0x1dd1b4
  float s8 = d;                     // 0x1dd1b8 vldr s8,[r4,#4]
  s16 = s16 * s1;                   // 0x1dd1bc
  s2 = s2 * s1;                     // 0x1dd1c0
  s3 = s3 * s1;                     // 0x1dd1c4
  float s6 = cm[8];                 // 0x1dd1c8
  float s10 = cm[9];                // 0x1dd1cc
  s4 = s4 - s17;                    // 0x1dd1d4
  float s5 = cm[16];                // 0x1dd1d8
  float s9 = cm[17];                // 0x1dd1dc
  float s21 = s8;                   // 0x1dd1e0 vmov s21,s8
  s13 = std::fmaf(s0, s16, s13);    // 0x1dd1e4
  s21 = std::fmaf(s14, s7, s21);    // 0x1dd1e8
  s20 = std::fmaf(s0, s2, s20);     // 0x1dd1ec
  s19 = std::fmaf(s0, s3, s19);     // 0x1dd1f0
  s4 = s4 * vmm;                    // 0x1dd1f4
  s5 = s5 - s6;                     // 0x1dd1f8
  s9 = s9 - s10;                    // 0x1dd1fc
  int32_t r3 = aWord;               // 0x1dd200 ldr r3,[r4,#0]
  s4 = s4 * s1;                     // 0x1dd202
  s5 = s5 * s1;                     // 0x1dd206
  s9 = s9 * s1;                     // 0x1dd20a
  s12 = cm[10];                     // 0x1dd20e
  float s11 = cm[18];               // 0x1dd212
  // store batch 1 (0x1dd216-0x1dd24a)
  o.w16 = s18;                      // +0x40
  o.w27 = s21;                      // +0x6c
  float s15 = s17 * vmm;            // 0x1dd21e vmul s15,s17,s15
  o.w17 = s4;                       // +0x44
  o.w38 = s13;                      // +0x98
  o.w18 = s16;                      // +0x48
  o.w39 = s20;                      // +0x9c
  o.w19 = s2;                       // +0x4c
  o.w40 = s19;                      // +0xa0
  o.w20 = s3;                       // +0x50
  o.w22 = s5;                       // +0x58
  o.w12 = s0;                       // +0x30 (corrected AreaPos)
  o.w23 = s9;                       // +0x5c
  o.w26 = r3;                       // +0x68
  // reloads (0x1dd24c-0x1dd258)
  s13 = cm[20];
  s14 = cm[22];
  s3 = cm[21];
  s2 = cm[23];
  s11 = s11 - s12;                  // 0x1dd25c
  s15 = std::fmaf(s0, s4, s15);     // 0x1dd260
  s3 = s3 - s13;                    // 0x1dd264
  s4 = s2 - s14;                    // 0x1dd268
  s11 = s11 * s1;                   // 0x1dd26c
  s6 = std::fmaf(s0, s5, s6);       // 0x1dd270
  s5 = s1 * s3;                     // 0x1dd274 vmul s5,s1,s3
  s1 = s1 * s4;                     // 0x1dd278
  s8 = std::fmaf(s15, s7, s8);      // 0x1dd27c
  s10 = std::fmaf(s0, s9, s10);     // 0x1dd280
  s12 = std::fmaf(s0, s11, s12);    // 0x1dd284
  s13 = std::fmaf(s5, s0, s13);     // 0x1dd288
  s14 = std::fmaf(s1, s0, s14);     // 0x1dd28c
  // store batch 2 (0x1dd294-0x1dd2b0)
  o.w24 = s11;                      // +0x60
  o.w33 = s8;                       // +0x84
  o.w42 = s6;                       // +0xa8
  o.w43 = s10;                      // +0xac
  o.w44 = s12;                      // +0xb0
  o.w32 = r3;                       // +0x80
  o.w46 = s13;                      // +0xb8 _CameraScale
  o.w47 = s14;                      // +0xbc _CameraRoll
  return o;
}

// ── Seams / fixtures ─────────────────────────────────────────────────────────
static uint32_t g_blk[48];  // 0x6d5748
static int32_t g_runDir = 1;
static int g_rilCalls = 0;
static const void* g_lastRilA = nullptr;
static const void* g_lastRilB = nullptr;
static float g_rilVal = 3.5f;

static float f_abs(float x) { return x < 0 ? -x : x; }
static float f_ril(const void* a, const void* b) {
  ++g_rilCalls;
  g_lastRilA = a;
  g_lastRilB = b;
  return g_rilVal;
}

static void bindSeams() {
  namespace v = viewcom_set_detail;
  v::bindBlock(g_blk);
  v::bindRunDir(&g_runDir);
  v::bindAbsf(f_abs);
  v::bindRilGetRoutePosDistForword(f_ril);
}

static void resetBlk() {
  for (int i = 0; i < 48; ++i) g_blk[i] = 0;
}

// Verify the camera output words against the reference.
static void checkCam(const CamOut& o) {
  namespace v = viewcom_set_detail;
  CHECK(v::blkF(g_blk, 16) == o.w16, "w16 +0x40");
  CHECK(v::blkF(g_blk, 17) == o.w17, "w17 +0x44");
  CHECK(v::blkF(g_blk, 18) == o.w18, "w18 +0x48");
  CHECK(v::blkF(g_blk, 19) == o.w19, "w19 +0x4c");
  CHECK(v::blkF(g_blk, 20) == o.w20, "w20 +0x50");
  CHECK(v::blkF(g_blk, 22) == o.w22, "w22 +0x58");
  CHECK(v::blkF(g_blk, 23) == o.w23, "w23 +0x5c");
  CHECK(v::blkF(g_blk, 24) == o.w24, "w24 +0x60");
  CHECK(v::blkF(g_blk, 27) == o.w27, "w27 +0x6c");
  CHECK(v::blkF(g_blk, 33) == o.w33, "w33 +0x84");
  CHECK(v::blkF(g_blk, 38) == o.w38, "w38 +0x98");
  CHECK(v::blkF(g_blk, 39) == o.w39, "w39 +0x9c");
  CHECK(v::blkF(g_blk, 40) == o.w40, "w40 +0xa0");
  CHECK(v::blkF(g_blk, 42) == o.w42, "w42 +0xa8");
  CHECK(v::blkF(g_blk, 43) == o.w43, "w43 +0xac");
  CHECK(v::blkF(g_blk, 44) == o.w44, "w44 +0xb0");
  CHECK(v::blkF(g_blk, 46) == o.w46, "w46 +0xb8 scale");
  CHECK(v::blkF(g_blk, 47) == o.w47, "w47 +0xbc roll");
  CHECK(v::blkF(g_blk, 12) == o.w12, "w12 +0x30 AreaPos");
  CHECK(v::blkI(g_blk, 26) == o.w26, "w26 +0x68");
  CHECK(v::blkI(g_blk, 32) == o.w32, "w32 +0x80");
}

// Fill the cmd record with distinct, non-pathological values.
static float g_cm[24];
static void fillCmd() {
  for (int i = 0; i < 24; ++i)
    g_cm[i] = (float)(0.25f * i) + ((i % 3) - 1) * 0.5f;
}

int main() {
  namespace v = viewcom_set_detail;
  bindSeams();
  fillCmd();

  const float tto = 0.375f;   // block+0x34 TrainTopOffset
  const float vmm = 1.25f;    // block+0x38 ViewMacroMul
  const float d = 1.5f;       // arg d
  const float e = 4.0f;       // arg e
  const int32_t a = 7;        // arg a (routeID value)

  // Phase 1: matched path (a == *b && *c == d) -> fVar1 = 0.0f, no RilGet.
  {
    resetBlk();
    v::blkF(g_blk, 13) = tto;
    v::blkF(g_blk, 14) = vmm;
    g_rilCalls = 0;
    const int32_t bVal = 7;      // == a
    const float cVal = d;        // == d
    impl_ViewComSet(g_cm, a, &bVal, &cVal, d, e);
    CHECK(v::blkI(g_blk, 0) == a, "P1: staged a (block+0x00)");
    CHECK(v::blkF(g_blk, 1) == d, "P1: staged d (block+0x04)");
    CHECK(v::blkI(g_blk, 6) == bVal, "P1: staged *b (block+0x18)");
    CHECK(v::blkF(g_blk, 7) == cVal, "P1: staged *c (block+0x1c)");
    CHECK(g_rilCalls == 0, "P1: no RilGet on matched path");
    checkCam(refLerp(g_cm, 0.0f, tto, vmm, g_runDir, e, a, d));
  }

  // Phase 2: not matched, _RunDir > 0 -> fVar1 = RilGet(&0x6d5748, &0x6d5760).
  {
    resetBlk();
    v::blkF(g_blk, 13) = tto;
    v::blkF(g_blk, 14) = vmm;
    g_runDir = 1;
    g_rilVal = 3.5f;
    g_rilCalls = 0;
    const int32_t bVal = 8;      // != a -> not matched
    const float cVal = d;
    impl_ViewComSet(g_cm, a, &bVal, &cVal, d, e);
    CHECK(g_rilCalls == 1, "P2: one RilGet call");
    CHECK(g_lastRilA == (const void*)0x6d5748, "P2: ril arg a = &0x6d5748");
    CHECK(g_lastRilB == (const void*)0x6d5760, "P2: ril arg b = &0x6d5760");
    checkCam(refLerp(g_cm, 3.5f, tto, vmm, 1, e, a, d));
  }

  // Phase 3: not matched, _RunDir < 0 -> fVar1 = RilGet(&0x6d5760, &0x6d5748).
  {
    resetBlk();
    v::blkF(g_blk, 13) = tto;
    v::blkF(g_blk, 14) = vmm;
    g_runDir = -1;
    g_rilVal = 2.25f;  // >= 0 -> no retry; locks the _RunDir<0 first-call args
    g_rilCalls = 0;
    const int32_t bVal = 8;
    const float cVal = d;
    impl_ViewComSet(g_cm, a, &bVal, &cVal, d, e);
    CHECK(g_rilCalls == 1, "P3: one RilGet call");
    CHECK(g_lastRilA == (const void*)0x6d5760, "P3: ril arg a = &0x6d5760");
    CHECK(g_lastRilB == (const void*)0x6d5748, "P3: ril arg b = &0x6d5748");
    checkCam(refLerp(g_cm, 2.25f, tto, vmm, -1, e, a, d));
  }

  // Phase 4: not matched, _RunDir > 0, first RilGet < 0 -> swapped retry.
  {
    resetBlk();
    v::blkF(g_blk, 13) = tto;
    v::blkF(g_blk, 14) = vmm;
    g_runDir = 1;
    g_rilVal = -1.0f;  // < 0 -> retry with swapped args
    g_rilCalls = 0;
    const int32_t bVal = 8;
    const float cVal = d;
    impl_ViewComSet(g_cm, a, &bVal, &cVal, d, e);
    CHECK(g_rilCalls == 2, "P4: two RilGet calls (retry)");
    CHECK(g_lastRilA == (const void*)0x6d5760, "P4: retry arg a = &0x6d5760");
    CHECK(g_lastRilB == (const void*)0x6d5748, "P4: retry arg b = &0x6d5748");
    checkCam(refLerp(g_cm, -1.0f, tto, vmm, 1, e, a, d));
  }

  // Phase 5: matched path with negative TTO (absf matters).
  {
    resetBlk();
    v::blkF(g_blk, 13) = -0.625f;
    v::blkF(g_blk, 14) = vmm;
    g_runDir = 0;
    g_rilCalls = 0;
    const int32_t bVal = 7;
    const float cVal = d;
    impl_ViewComSet(g_cm, a, &bVal, &cVal, d, e);
    CHECK(g_rilCalls == 0, "P5: no RilGet on matched path");
    checkCam(refLerp(g_cm, 0.0f, -0.625f, vmm, 0, e, a, d));
  }

  // Phase 6: RilGet seam unbound -> fVar1 = 0.0f fallback, no crash.
  {
    resetBlk();
    v::blkF(g_blk, 13) = tto;
    v::blkF(g_blk, 14) = vmm;
    v::s_rilGetRoutePosDistForword = nullptr;
    g_runDir = 1;
    const int32_t bVal = 8;
    const float cVal = d;
    impl_ViewComSet(g_cm, a, &bVal, &cVal, d, e);
    checkCam(refLerp(g_cm, 0.0f, tto, vmm, 1, e, a, d));
    v::bindRilGetRoutePosDistForword(f_ril);  // restore
  }

  if (failures == 0) std::printf("viewcom_set: all checks passed\n");
  return failures;
}
