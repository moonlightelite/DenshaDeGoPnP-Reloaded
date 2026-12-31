// Locks the procCameraSp (0x1cc128) port against the disassembly.
// The camera-view-changed HUD popup fade driver over the 0x6d45e8 state block:
// mode +0x00 (cmp chain: 3 → reposition+fade-in, 4 → exit, 2 → fade-in,
// 0/1/>4 → idle straight into the epilogue), val +0x04, frame counter +0x08
// (unconditional ++, wraps >0x27 → 0), flag-ptr +0x14 (latch +0x34 == 1; the
// state-3 X-offset lands at flag+0x24), shade ptr +0x18, record 1 +0x1c
// (gated count > 0), record 2 +0x20 (gated count > 1), count +0x24.
// Fade shell: case 3: *(flag+0x24) = checkDisp_navi()==0 ? 0x251 : 0x1ed;
//   val += 8 clamp 0x80.  Case 4: latch → mode 1 AND val = 0 (shared store
//   001cc300); unlatched → val -= 8, floor 0.  Case 2: val += 8 FIRST, then
//   latch → mode 3, clamp 0x80.
// Epilogue (every mode): counter++ wrap; base = round128A(val*gameSpAnim)
//   with the TRUNCATING form (prod<0 ? prod+0x7f : prod)>>7 ≡ prod/128 —
//   locked below with a product of 32 (trunc → 0, (x+0x7f)>>7 → 1);
//   rec1 alpha = round128A(base*0x60)<<24 on +0x30/+0x38/+0x40/+0x48;
//   rec2 alpha = round128A(base*0x40)<<24 on the SAME four words; the rec2
//   odd words +0x34/+0x3c/+0x44/+0x4c are VERBATIM round-trips — the NEON
//   vdup.32 d16,r4 (001cc23a) + vshr.u64 d16,d16,#0x20 (001cc246) block
//   produces lanes {a2<<24, 0}, so the odd-word orrs (001cc25e/66/6c/80) OR
//   with zero (disproving the brief's "all eight words" reading);
//   shadeAlpha(shade, round128A(base*0x40), 1) tail-called only when
//   count > 1 (001cc290 b.w 0x20e364, r1 = the pre-shift 0..0xff value).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// A render record: the 4 quad-vertex colour words live at +0x30..+0x4c.
struct RecRow {
  uint8_t b[0x50];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// The flag struct (cameraSpFlagPtr): +0x24 = icon X-offset (written in state
// 3), +0x34 = the sprite-move completion latch.
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, which is at +0x34 on
// a 32-bit build and at +0x3c on a 64-bit host)
struct FlagStruct {
  alignas(8) uint8_t b[0x40];
  int  tgtX() const { return reinterpret_cast<const SprMoveEntry*>(b)->tgtX; }
  void setO24(int v) { reinterpret_cast<SprMoveEntry*>(b)->tgtX = v; }   // +0x24 = f24 tgtX
  void setFlag(int f) { reinterpret_cast<SprMoveEntry*>(b)->done = f; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// expected colour word after an alpha write: high byte = alpha, low 24 kept.
static int expCol(int32_t orig, int alphaByte) {
  return (orig & 0xffffff) | ((alphaByte & 0xff) << 24);
}

int main() {
  GameState gs;
  static RecRow rec1, rec2;
  static FlagStruct flag;
  static uint8_t shade[0x100];
  static const int rec1Val[4] = {0x11223344, 0x22334455, 0x33445566,
                                 0x44556677};
  static const int rec2Val[4] = {0x55667788, 0x66778899, 0x7788aabb,
                                 0x11ffeedd};

  auto resetG = [&]() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    flag.zero();
    flag.setFlag(0);
    std::memset(shade, 0, sizeof(shade));
    rec1.zero(); rec2.zero();
    for (int k = 0; k < 4; k++) {
      rec1.s32(0x30 + k * 8, rec1Val[k]);
      rec2.s32(0x30 + k * 8, rec2Val[k]);
      // odd words (+0x34/+0x3c/+0x44/+0x4c): distinct pre-image values
      rec1.s32(0x34 + k * 8, rec1Val[k] + 1);
      rec2.s32(0x34 + k * 8, rec2Val[k] + 1);
    }
    gs.camerasp = 0;
    gs.cameraSpVal = 0;
    gs.cameraSpFrameCtr = 0;
    gs.cameraSpFlagPtr = flag.b;
    gs.cameraSpShade = shade;
    gs.cameraSpRec1 = rec1.b;
    gs.cameraSpRec2 = rec2.b;
    gs.cameraSpCount = 2;
    gs.gameSpAnim = 0x80;
  };

  // ── 1. state 2, latch: val += 8 FIRST, then mode 3, clamp 0x80 ──────────
  {
    resetG();
    gs.camerasp = 2; gs.cameraSpVal = 0x79;   // 0x79+8 = 0x81 > 0x80
    flag.setFlag(1);
    procCameraSp();
    CHECK(gs.camerasp == 3, "s2 latch -> mode 3");
    CHECK(gs.cameraSpVal == 0x80, "s2 val clamped 0x80");
  }
  // ── 2. state 2, no latch: stays 2, val += 8 ─────────────────────────────
  {
    resetG();
    gs.camerasp = 2; gs.cameraSpVal = 0x10;
    procCameraSp();
    CHECK(gs.camerasp == 2, "s2 unlatched stays 2");
    CHECK(gs.cameraSpVal == 0x18, "s2 val += 8");
  }
  // ── 3. state 4, latch: mode 1 AND val = 0 ───────────────────────────────
  {
    resetG();
    gs.camerasp = 4; gs.cameraSpVal = 0x40;
    flag.setFlag(1);
    procCameraSp();
    CHECK(gs.camerasp == 1, "s4 latch -> mode 1");
    CHECK(gs.cameraSpVal == 0, "s4 latch zeroes val (shared store 001cc300)");
  }
  {
    resetG();
    gs.camerasp = 4; gs.cameraSpVal = 0x40;
    procCameraSp();
    CHECK(gs.camerasp == 4, "s4 unlatched stays 4");
    CHECK(gs.cameraSpVal == 0x38, "s4 val -= 8");
  }
  {
    resetG();
    gs.camerasp = 4; gs.cameraSpVal = 4;      // 4-8 = -4 → 0
    procCameraSp();
    CHECK(gs.cameraSpVal == 0, "s4 val floor 0 (bmi 001cc300)");
  }
  // ── 5. state 3: X-offset dodge on flag+0x24, every frame ────────────────
  {
    resetG();
    gs.camerasp = 3; gs.cameraSpVal = 0x10;
    gs.optNaviDisp = 0;                       // checkDisp_navi() == false
    flag.setO24(0x123);
    procCameraSp();
    CHECK(flag.tgtX() == 0x251, "s3 navi hidden -> X-offset 0x251");
    CHECK(gs.cameraSpVal == 0x18, "s3 val += 8");
  }
  {
    resetG();
    gs.camerasp = 3; gs.cameraSpVal = 0x10;
    gs.optNaviDisp = 1;                       // checkDisp_navi() == true
    procCameraSp();
    CHECK(flag.tgtX() == 0x1ed, "s3 navi visible -> dodge to 0x1ed");
  }
  // ── 6. state 3: val clamp at 0x80 ───────────────────────────────────────
  {
    resetG();
    gs.camerasp = 3; gs.cameraSpVal = 0x7c;   // +8 = 0x84 > 0x80
    gs.optNaviDisp = 0;
    procCameraSp();
    CHECK(gs.cameraSpVal == 0x80, "s3 val clamp 0x80");
  }
  // ── 7. multipliers: count=1 → rec1 only (0x60); count=2 → rec2 (0x40) ───
  // master=0x80, val=0x80 → base = 0x80*0x80/128 = 0x80;
  // rec1 = 0x80*0x60/128 = 0x60; rec2 = 0x80*0x40/128 = 0x40.
  {
    resetG();
    gs.camerasp = 1; gs.cameraSpVal = 0x80; gs.cameraSpCount = 2;
    procCameraSp();
    CHECK(rec1.g32(0x30) == expCol(rec1Val[0], 0x60), "rec1 +0x30 a1=0x60");
    CHECK(rec1.g32(0x38) == expCol(rec1Val[1], 0x60), "rec1 +0x38 a1=0x60");
    CHECK(rec1.g32(0x40) == expCol(rec1Val[2], 0x60), "rec1 +0x40 a1=0x60");
    CHECK(rec1.g32(0x48) == expCol(rec1Val[3], 0x60), "rec1 +0x48 a1=0x60");
    // rec1 odd words verbatim.
    CHECK(rec1.g32(0x34) == rec1Val[0] + 1, "rec1 +0x34 verbatim");
    CHECK(rec1.g32(0x3c) == rec1Val[1] + 1, "rec1 +0x3c verbatim");
    CHECK(rec1.g32(0x44) == rec1Val[2] + 1, "rec1 +0x44 verbatim");
    CHECK(rec2.g32(0x30) == expCol(rec2Val[0], 0x40), "rec2 +0x30 a2=0x40");
    CHECK(rec2.g32(0x38) == expCol(rec2Val[1], 0x40), "rec2 +0x38 a2=0x40");
    CHECK(rec2.g32(0x40) == expCol(rec2Val[2], 0x40), "rec2 +0x40 a2=0x40");
    CHECK(rec2.g32(0x48) == expCol(rec2Val[3], 0x40), "rec2 +0x48 a2=0x40");
    // rec2 odd words: NEON lane1 = 0, verbatim round-trip (low-24 kept).
    CHECK(rec2.g32(0x34) == rec2Val[0] + 1, "rec2 +0x34 verbatim (lane1=0)");
    CHECK(rec2.g32(0x3c) == rec2Val[1] + 1, "rec2 +0x3c verbatim (lane1=0)");
    CHECK(rec2.g32(0x44) == rec2Val[2] + 1, "rec2 +0x44 verbatim (lane1=0)");
    CHECK(rec2.g32(0x4c) == rec2Val[3] + 1, "rec2 +0x4c verbatim (lane1=0)");
  }
  // ── 8. count=1: rec2 untouched, shadeAlpha NOT called ───────────────────
  {
    resetG();
    gs.camerasp = 1; gs.cameraSpVal = 0x80; gs.cameraSpCount = 1;
    uint8_t shadeBefore[0x100];
    std::memcpy(shadeBefore, shade, sizeof(shade));
    procCameraSp();
    CHECK(rec1.g32(0x30) == expCol(rec1Val[0], 0x60), "count=1 rec1 written");
    CHECK(rec2.g32(0x48) == rec2Val[3], "count=1 rec2 +0x48 untouched");
    CHECK(std::memcmp(shadeBefore, shade, sizeof(shade)) == 0,
          "count=1 shadeAlpha not called (ble 001cc1cc)");
  }
  // ── 9. count=0: no record writes at all; counter still ticks ────────────
  {
    resetG();
    gs.camerasp = 1; gs.cameraSpVal = 0x80; gs.cameraSpCount = 0;
    gs.cameraSpFrameCtr = 5;
    procCameraSp();
    CHECK(rec1.g32(0x30) == rec1Val[0], "count=0 rec1 untouched");
    CHECK(rec2.g32(0x30) == rec2Val[0], "count=0 rec2 untouched");
    CHECK(gs.cameraSpFrameCtr == 6, "count=0 counter still ++ (001cc16a gate "
                                    "is after the counter store)");
  }
  // ── 10. idle mode (0): epilogue still runs (001cc14a loads val) ─────────
  {
    resetG();
    gs.camerasp = 0; gs.cameraSpVal = 0x80; gs.cameraSpCount = 2;
    procCameraSp();
    CHECK(gs.camerasp == 0, "idle mode unchanged");
    CHECK(rec1.g32(0x30) == expCol(rec1Val[0], 0x60), "idle rec1 alpha");
    CHECK(rec2.g32(0x30) == expCol(rec2Val[0], 0x40), "idle rec2 alpha");
  }
  // ── 11. frame counter wraps >0x27 → 0, even in idle modes ───────────────
  {
    resetG();
    gs.camerasp = 1; gs.cameraSpFrameCtr = 0x27;
    procCameraSp();
    CHECK(gs.cameraSpFrameCtr == 0, "counter 0x27 wraps to 0");
    gs.camerasp = 1; gs.cameraSpFrameCtr = 0x26;
    procCameraSp();
    CHECK(gs.cameraSpFrameCtr == 0x27, "counter 0x26 -> 0x27 (no wrap)");
  }
  // ── 12. round128A truncation lock: val*master = 32 → base 0 ─────────────
  // Truncating 32/128 = 0; the (x+0x7f)>>7 rounding form would give 1.
  {
    resetG();
    gs.camerasp = 1; gs.gameSpAnim = 0x20; gs.cameraSpVal = 1;
    gs.cameraSpCount = 2;
    procCameraSp();
    CHECK(rec1.g32(0x30) == expCol(rec1Val[0], 0), "base 32/128 trunc = 0 "
          "(rec1 alpha 0)");
    CHECK(rec2.g32(0x30) == expCol(rec2Val[0], 0), "rec2 alpha 0");
  }
  // ── 13. per-record round also truncating: base*0x60 not a /128 multiple ─
  // base=1 → rec1 p = 0x60 = 96 → 96/128 = 0 (round would give 1).
  {
    resetG();
    gs.camerasp = 1; gs.gameSpAnim = 1; gs.cameraSpVal = 1;
    gs.cameraSpCount = 2;
    procCameraSp();
    CHECK(rec1.g32(0x30) == expCol(rec1Val[0], 0),
          "rec1 0x60/128 trunc = 0");
    CHECK(rec2.g32(0x30) == expCol(rec2Val[0], 0),
          "rec2 0x40/128 trunc = 0");
  }
  // ── 14. shadeAlpha gating: count=2 calls it, count<=1 does not ──────────
  // (The current shadeAlpha stub writes 0xffffffff at +0x4c; the real mode-1
  // gradient port will differ, so only the not-called side is asserted here.
  // The call arguments — r0 = shade ptr, r1 = round128A(base*0x40) pre-shift,
  // r2 = 1 — are pinned by the disassembly at 001cc20e/224/212/290 and the
  // count=2 rec2 checks above.)
  {
    resetG();
    gs.camerasp = 1; gs.cameraSpVal = 0x80; gs.cameraSpCount = 0;
    uint8_t before[0x100];
    std::memcpy(before, shade, sizeof(shade));
    procCameraSp();
    CHECK(std::memcmp(before, shade, sizeof(shade)) == 0,
          "count=0 shadeAlpha not called");
  }

  if (failures) { std::printf("procCameraSp: %d failures\n", failures); return 1; }
  std::printf("procCameraSp: all checks passed\n");
  return 0;
}
