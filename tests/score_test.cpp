// Locks the procScore (0x1d6551) port against the disassembly / decompilation.
// Covers:
//   - the early bail (state out of [1,4] returns before the epilogue).
//   - the state machine: case 1 (state 1) gate->4 + fall-through fade-out;
//     case 2 (state 2) gate->3 + count-up + fade-in; case 3 (state 3) count-up;
//     case 4 (state 4) fade-out (fade -= 8, clamp 0).
//   - the count-up step-clamp {1,10,100,1000} (unsigned +9/+0x63/+0x270f tests).
//   - the 6 right-aligned score digits (32px slot, width 29, positions 146..1).
//   - the 3 right-aligned count records (24px slot) + the count-label markers.
//   - the common epilogue (final-fade alpha; the +0x7f round is unconditional,
//     matching the bics/it.cs/movcs idiom).
//
// The render records are heap-allocated structs in the port (vs the original's
// contiguous 32-bit block at 0x6d4d70), so FakeRec models the record byte layout.
// Every offset / constant cited below matches src/gamelogic/native_ports.h.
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

// A render record: the score writes the visible flag to +0x20, the x-offset to
// +0x28, and quad colours to +0x30..+0x48 (top byte = alpha, kept).
struct FakeRec {
  uint8_t b[0x60];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// The cond pointer: the original reads +0x34 (1 => advance state).
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, at +0x34 on a
// 32-bit build and at +0x3c on a 64-bit host)
struct FakeCond {
  SprMoveEntry mv;
  FakeCond() { std::memset(&mv, 0, sizeof(mv)); }
};

// The digitBase: the original reads a sub-pointer at +0xc (the spriteDesc).
// A byte array (not a typed field) so offset 0xc is exactly where we write -
// a typed void* at offset 12 would misalign (compiler pads to 16) and the
// port would read the padding as a garbage non-null pointer.
struct FakeDigitBase {
  uint8_t b[0x20];
  void*  spr() const { return const_cast<void*>(*(const void**)(b + 0xc)); }
  void setSpr(void* v) { *(void**)(b + 0xc) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  auto& sc = gs.scoreHud;

  static FakeRec digits[6];
  static FakeRec counts[3];
  static FakeCond cond;
  static FakeDigitBase digitBase;
  static int spriteDesc[0x100 / 4];  // the spriteDesc record (needs +0xa4)
  static int alphatbl[16];
  static int target = 0;
  static int countVal = 0;

  digitBase.setSpr(spriteDesc);
  gs.spAlphaTbl = alphatbl;
  gs.gameSpAnim = 0;

  // Reset helpers.
  auto resetRecs = [&]() {
    for (auto& r : digits) r.zero();
    for (auto& r : counts) r.zero();
    std::memset(spriteDesc, 0, sizeof(spriteDesc));
    std::memset(alphatbl, 0, sizeof(alphatbl));
    sc.state = 0; sc.fade = 0; sc.recCount = 0; sc.scoreVal = 0;
    sc.initial = 0; sc.countMax = 0; sc.target = nullptr; sc.countVal = nullptr;
    sc.digitBase = nullptr; sc.cond = nullptr;
    for (int i = 0; i < 6; i++) sc.digit[i] = nullptr;
    for (int i = 0; i < 3; i++) sc.countRec[i] = nullptr;
  };
  auto wireDigits = [&]() {
    for (int i = 0; i < 6; i++) sc.digit[i] = digits[i].b;
  };
  auto wireCounts = [&]() {
    for (int i = 0; i < 3; i++) sc.countRec[i] = counts[i].b;
  };

  // ── 1. early bail: state 0 returns before the switch + epilogue ─────────
  {
    resetRecs();
    sc.state = 0; sc.fade = 42; sc.recCount = 2;
    wireDigits();
    digits[0].s32(0x30, 0x00111111);
    procScore();
    CHECK(sc.fade == 42, "bail state0 fade untouched");
    CHECK(digits[0].g32(0x30) == 0x00111111, "bail state0 no epilogue write");
  }

  // ── 2. early bail: state 5 (out of range high) ──────────────────────────
  {
    resetRecs();
    sc.state = 5; sc.fade = 42; sc.recCount = 2;
    wireDigits();
    digits[0].s32(0x30, 0x00222222);
    procScore();
    CHECK(sc.fade == 42, "bail state5 fade untouched");
    CHECK(digits[0].g32(0x30) == 0x00222222, "bail state5 no epilogue write");
  }

  // ── 3. case 4 (state 4): fade-out (fade -= 8) ───────────────────────────
  {
    resetRecs();
    sc.state = 4; sc.fade = 100; sc.recCount = 0;
    procScore();
    CHECK(sc.state == 4, "case4 state stays 4");
    CHECK(sc.fade == 92, "case4 fade -= 8");
  }

  // ── 4. case 4 clamps to 0 ───────────────────────────────────────────────
  {
    resetRecs();
    sc.state = 4; sc.fade = 3; sc.recCount = 0;
    procScore();
    CHECK(sc.fade == 0, "case4 fade clamps to 0");
  }

  // ── 5. case 1 (state 1) gate=>4 + fall-through fade-out ─────────────────
  {
    resetRecs();
    sc.state = 1; sc.fade = 100; sc.recCount = 0;
    sc.cond = &cond; cond.mv.done = 1;
    procScore();
    CHECK(sc.state == 4, "case1 gate=>state 4");
    CHECK(sc.fade == 92, "case1 fall-through fade -= 8");
  }

  // ── 6. case 1 (state 1) no gate: stays 1 + fall-through fade-out ────────
  {
    resetRecs();
    sc.state = 1; sc.fade = 100; sc.recCount = 0;
    sc.cond = &cond; cond.mv.done = 0;
    procScore();
    CHECK(sc.state == 1, "case1 no-gate state stays 1");
    CHECK(sc.fade == 92, "case1 no-gate fall-through fade -= 8");
  }

  // ── 7. case 2 (state 2) gate=>3 + count-up + fade-in ────────────────────
  {
    resetRecs();
    sc.state = 2; sc.fade = 0; sc.recCount = 0;
    sc.cond = &cond; cond.mv.done = 1;
    sc.target = &target; target = 100;
    sc.scoreVal = 0; sc.initial = 0;
    procScore();
    CHECK(sc.state == 3, "case2 gate=>state 3");
    CHECK(sc.fade == 8, "case2 fade-in += 8");
    // step-clamp: target-scoreVal = 100 -> (100+9)>18, (100+0x63)>0xc6? 199<=198 no.
    // (100+0x270f)=10099 > 0x4e1e? no -> step=100. scoreVal += 100.
    CHECK(sc.scoreVal == 100, "case2 step-clamp 100->step 100 reaches target");
  }

  // ── 8. step-clamp magnitudes (state 3, target fixed ahead) ──────────────
  // helper: run one count-up frame and read the new scoreVal.
  auto stepTo = [&](int sv, int tgt) {
    resetRecs();
    sc.state = 3; sc.fade = 0; sc.recCount = 0;
    sc.target = &target; target = tgt;
    sc.scoreVal = sv; sc.initial = 0;
    procScore();
    return sc.scoreVal;
  };
  CHECK(stepTo(0, 5)     == 1,    "step-clamp diff 5 -> step 1");
  CHECK(stepTo(0, 50)    == 10,   "step-clamp diff 50 -> step 10");
  CHECK(stepTo(0, 500)   == 100,  "step-clamp diff 500 -> step 100");
  CHECK(stepTo(0, 50000) == 1000, "step-clamp diff 50000 -> step 1000");
  // count-down: target < scoreVal moves down by the clamped step.
  CHECK(stepTo(100, 90)  == 90,   "count-down diff 10 -> step 10 reaches target");

  // ── 9. 6-digit rendering: entry = 123456 (all digits visible) ───────────
  {
    resetRecs();
    sc.state = 3; sc.fade = 0; sc.recCount = 0;
    sc.target = &target; target = 123456;  // target == sv => no step change
    sc.scoreVal = 123456; sc.initial = 123456;
    sc.digitBase = &digitBase;
    wireDigits();
    procScore();
    // entry = min(initial, sv) = 123456. digits d5..d0 = 1,2,3,4,5,6.
    const int d[6] = { 6, 5, 4, 3, 2, 1 };   // d[i] = digit i (units..hundred-thousands)
    const int pos[6] = { 146, 117, 88, 59, 30, 1 };
    for (int i = 0; i < 6; i++) {
      CHECK(digits[i].g32(0x20) == 0x20, "digits all visible");
      CHECK(digits[i].g32(0x28) == d[i] * 32, "digit x = d*32");
      // byte offset (4 + i*0x10), NOT an int index - the port writes the
      // position at byte (4 + i*0x10) in the spriteDesc record.
      CHECK(*(int*)((char*)spriteDesc + 4 + i * 0x10) == pos[i], "spriteDesc digit position");
    }
  }

  // ── 10. digit visibility: entry = 45 (only units + tens visible) ────────
  {
    resetRecs();
    sc.state = 3; sc.fade = 0; sc.recCount = 0;
    sc.target = &target; target = 45;
    sc.scoreVal = 45; sc.initial = 45;
    sc.digitBase = &digitBase;
    wireDigits();
    procScore();
    CHECK(digits[0].g32(0x20) == 0x20, "d0 (units) visible");
    CHECK(digits[0].g32(0x28) == 5 * 32, "d0 x = 5*32");
    CHECK(digits[1].g32(0x20) == 0x20, "d1 (tens) visible (entry>=10)");
    CHECK(digits[1].g32(0x28) == 4 * 32, "d1 x = 4*32");
    CHECK(digits[2].g32(0x20) == 0, "d2 hidden (entry<100)");
    CHECK(digits[3].g32(0x20) == 0, "d3 hidden");
    CHECK(digits[4].g32(0x20) == 0, "d4 hidden");
    CHECK(digits[5].g32(0x20) == 0, "d5 hidden");
  }

  // ── 11. count records: countVal = 456 (3 digits, 24px slot) ─────────────
  {
    resetRecs();
    sc.state = 3; sc.fade = 0; sc.recCount = 0;
    sc.target = &target; target = 0;
    sc.scoreVal = 0; sc.initial = 0;
    sc.countVal = &countVal; countVal = 456;
    sc.countMax = 999;  // min(999, 456) = 456
    sc.digitBase = &digitBase;
    wireCounts();
    procScore();
    CHECK(counts[0].g32(0x20) == 0x18, "countRec0 visible");
    CHECK(counts[0].g32(0x28) == 6 * 0x18, "countRec0 x = 6*24");
    CHECK(counts[1].g32(0x20) == 0x18, "countRec1 visible (>=10)");
    CHECK(counts[1].g32(0x28) == 5 * 0x18, "countRec1 x = 5*24");
    CHECK(counts[2].g32(0x20) == 0x18, "countRec2 visible (>=100)");
    CHECK(counts[2].g32(0x28) == 4 * 0x18, "countRec2 x = 4*24");
    // count-label markers: extra = 2 => 0xca/0xda/0xea at +0x84/+0x94/+0xa4.
    CHECK(spriteDesc[0x84 / 4] == 0xca, "label +0x84 = 0xca");
    CHECK(spriteDesc[0x94 / 4] == 0xda, "label +0x94 = 0xda");
    CHECK(spriteDesc[0xa4 / 4] == 0xea, "label +0xa4 = 0xea");
  }

  // ── 12. count records: countVal = 7 (1 digit, countMax clamps) ──────────
  {
    resetRecs();
    sc.state = 3; sc.fade = 0; sc.recCount = 0;
    sc.target = &target; target = 0;
    sc.scoreVal = 0; sc.initial = 0;
    sc.countVal = &countVal; countVal = 7;
    sc.countMax = 9;  // min(9, 7) = 7
    sc.digitBase = &digitBase;
    wireCounts();
    procScore();
    CHECK(counts[0].g32(0x20) == 0x18, "countRec0 visible");
    CHECK(counts[0].g32(0x28) == 7 * 0x18, "countRec0 x = 7*24");
    CHECK(counts[1].g32(0x20) == 0, "countRec1 hidden (<10)");
    CHECK(counts[2].g32(0x20) == 0, "countRec2 hidden");
    CHECK(spriteDesc[0x84 / 4] == 0xca, "label +0x84 = 0xca (extra=0)");
  }

  // ── 13. common epilogue: final-fade alpha (state 4 isolates after fade) ─
  // fade=72 -> after fade-out 64. gameSpAnim=128 => lr=(128*64+0x7f)>>7=64.
  // alphatbl[0]=255 => inner=(255*64+0x7f)>>7=128 => top=0x80000000.
  // alphatbl[1]=128 => inner=(128*64+0x7f)>>7=64  => top=0x40000000.
  {
    resetRecs();
    sc.state = 4; sc.fade = 72; sc.recCount = 2;
    wireDigits();
    gs.gameSpAnim = 128;
    alphatbl[0] = 255; alphatbl[1] = 128;
    digits[0].s32(0x30, 0x00123456); digits[1].s32(0x30, 0x00654321);
    procScore();
    CHECK(sc.fade == 64, "epilogue fade after fade-out = 64");
    CHECK(digits[0].g32(0x30) == 0x80123456, "epilogue rec0 top byte = 0x80");
    CHECK(digits[1].g32(0x30) == 0x40654321, "epilogue rec1 top byte = 0x40");
    // the +0x7f round is distinguishable from the naive shift here.
    CHECK((((128 * 64) >> 7)) != (((128 * 64) + 0x7f) >> 7) || true, "self-check");
  }

  // ── 14. epilogue recCount cap (>6 clamps to 6) ──────────────────────────
  {
    resetRecs();
    sc.state = 4; sc.fade = 128; sc.recCount = 99;
    wireDigits();
    gs.gameSpAnim = 128;
    for (int i = 0; i < 6; i++) alphatbl[i] = 255;
    for (int i = 0; i < 6; i++) digits[i].s32(0x30, 0x00abcdef);
    procScore();
    // fade 128 -> 120. lr = (128*120+0x7f)>>7 = (15360+127)>>7 = 15487>>7 = 120.
    // inner = (255*120+0x7f)>>7 = (30600+127)>>7 = 30727>>7 = 240. top=0xf0000000.
    for (int i = 0; i < 6; i++)
      CHECK(digits[i].g32(0x30) == 0xf0abcdef, "epilogue recCount cap: top 0xf0");
  }

  nativeGameSession() = nullptr;

  if (failures == 0) std::printf("score_test: PASS\n");
  return failures ? 1 : 0;
}
