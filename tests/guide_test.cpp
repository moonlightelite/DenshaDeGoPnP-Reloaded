// Locks the procGuide (0x1cfc38) port against the disassembly / decompilation.
// Covers the ATC signal-guide 3-slot rotating icon queue (guide, 0x6d4988):
//   - the per-slot state-1..4 fade machine (fade step +/- 8, clamped [0,0x80]).
//   - state 1 (fade-out) / state 4 (fade-out back to 1) and the cond check
//     (targetRec+0x34 == 1 -> state 3 / state 1).
//   - state 2 (fade-in) + the cond check (targetRec+0x34 == 1 -> state 3).
//   - state 3 (active): the not-armed path (blink full 0x80, countdown 0,
//     counter++ pause-gated, arm the target record once *targetPtr <= counter:
//     +0x28=0x1c2, +0x24=0x1d9+slot*0x3c, +0x34=0, state 4) and the armed
//     blink-ramp path (blink = 0x80 - (countdown<<7)/0x28, pause-gated,
//     countdown wraps at 0x28).
//   - the pause gate (GameCondition & 2): when paused the blink ramp and the
//     counter increment are skipped (blink holds, counter frozen).
//   - the common epilogue alpha = round(anim * round(blink*fade/128) / 128),
//     scaled by alphatbl[recIdx], written to the 4 quad-vertex colour words
//     (+0x30/0x38/0x40/0x48) of the 5 records per slot (recs, 0x6d4a00) with
//     the RGB (low 24 bits) preserved and the alpha byte set.
//
// The queue is a 3-slot structure-of-arrays (Guide): each field is a 3-element
// array. The records and the countdown target are heap-modeled (FakeRec /
// static int) so the byte offsets are exact. Every offset / constant cited
// below matches src/gamelogic/native_ports.h.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

// The original's 32-bit _sprmove offsets (f24 target x, f28 target y, f34 done) on this host: the two output pointers
// (f14/f18) are sizeof(void*) wide, so every offset from f1c on shifts by 2*(sizeof(void*)-4) (SprMoveEntry, native_ports.h).
static constexpr int mvOff(int armOff) { return armOff + 2 * (static_cast<int>(sizeof(void*)) - 4); }

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// A render record: the epilogue writes the quad colours to +0x30..+0x48 (top
// byte = alpha, kept; low 24 bits = RGB preserved); state 3 arms +0x24/+0x28/
// +0x34; the cond check reads +0x34.
struct FakeRec {
  uint8_t b[0x60];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// expected colour word after an alpha write: high byte = alpha, low 24 kept.
static int expCol(int32_t orig, int alphaByte) {
  return (orig & 0xffffff) | ((alphaByte & 0xff) << 24);
}

// Mirror of the port's epilogue alpha (so the expected byte is computed the
// same way the original computes it, including the rounding idiom).
static int alphaByte(int anim, int blink, int fade, int tbl) {
  int t1 = blink * fade;
  if (t1 < 0) t1 += 0x7f;
  t1 >>= 7;
  int t2 = anim * t1;
  if (t2 < 0) t2 += 0x7f;
  t2 >>= 7;
  int a = tbl * t2;
  if (a < 0) a += 0x7f;
  a >>= 7;
  return a;
}

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  auto& gq = gs.signalGuide;

  // procGuide's own alpha table: the original's literal at 0x429b30 (64, 96, 96, 96, 96), the same
  // values as kGuideAlpha in native_ports.h. procGuide does not read the generic spAlphaTbl.
  static int alphatbl[5] = {0x40, 0x60, 0x60, 0x60, 0x60};

  static FakeRec recs[3][5];  // 3 slots x 5 records
  static FakeRec targetRec;   // the record an icon arms
  static int targetVal;       // *targetPtr (the countdown target)

  auto resetG = [&]() {
    std::memset(&gq, 0, sizeof(gq));
    for (int s = 0; s < 3; s++)
      for (int r = 0; r < 5; r++) recs[s][r].zero();
    targetRec.zero();
    targetVal = 0;
    gs.gameSpAnim = 0;
    gs.gameCondition = 0;
  };

  // Seed one slot. recs are wired (5 per slot) with known colour words; the
  // targetRec (+0x34 = condAdv) and *targetPtr (= target) are wired too.
  auto seed = [&](int slot, int state, int fade, int blink, int flag,
                  int countdown, int counter, int target, int condAdv,
                  int anim) {
    resetG();
    gq.state[slot] = state;
    gq.fade[slot] = fade;
    gq.blink[slot] = blink;
    gq.flag[slot] = flag;
    gq.countdown[slot] = countdown;
    gq.counter[slot] = counter;
    for (int r = 0; r < 5; r++) {
      gq.recs[slot * 5 + r] = recs[slot][r].b;
      for (int k = 0; k < 4; k++)
        recs[slot][r].s32(0x30 + k * 8, 0x11223344 + r * 1000 + k);
    }
    gq.targetRec[slot] = targetRec.b;
    targetRec.s32(mvOff(0x34), condAdv);
    gq.targetPtr[slot] = &targetVal;
    targetVal = target;
    gs.gameSpAnim = anim;
  };

  // ── 1. default (state 0): nothing changes, no recs -> no writes ─────────
  {
    resetG();
    procGuide();
    CHECK(gq.state[0] == 0, "s0 state unchanged");
    CHECK(gq.fade[0] == 0, "s0 fade held");
  }

  // ── 2. state 1 (fade-out): fade 0x80 -> 0x78, alpha = fade ──────────────
  {
    seed(0, 1, 0x80, 128, 0, 0, 0, 0, 0, 128);
    procGuide();
    CHECK(gq.state[0] == 1, "s1 state stays 1");
    CHECK(gq.fade[0] == 0x78, "s1 fade -= 8");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, alphaByte(128, 128, 0x78, alphatbl[0])), "s1 rec0 +0x30");
    CHECK(recs[0][4].g32(0x48) == expCol(0x11223344 + 4000 + 3, alphaByte(128, 128, 0x78, alphatbl[4])), "s1 rec4 +0x48");
  }

  // ── 3. state 1 clamps to 0: fade 3 -> 0, alpha 0 ────────────────────────
  {
    seed(0, 1, 3, 128, 0, 0, 0, 0, 0, 128);
    procGuide();
    CHECK(gq.fade[0] == 0, "s1 fade clamps to 0");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, 0), "s1 clamp alpha 0");
  }

  // ── 4. state 2 (fade-in): fade 0x78 -> 0x80, cond 0 -> state stays 2 ────
  {
    seed(0, 2, 0x78, 128, 0, 0, 0, 0, 0, 128);
    procGuide();
    CHECK(gq.state[0] == 2, "s2 state stays 2 (cond 0)");
    CHECK(gq.fade[0] == 0x80, "s2 fade += 8");
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, alphaByte(128, 128, 0x80, alphatbl[0])), "s2 rec0 +0x30");
  }

  // ── 5. state 2 clamps at 0x80: fade 0x80 -> 0x80 ────────────────────────
  {
    seed(0, 2, 0x80, 128, 0, 0, 0, 0, 0, 128);
    procGuide();
    CHECK(gq.fade[0] == 0x80, "s2 fade clamps at 0x80");
  }

  // ── 6. state 2 cond advance: targetRec+0x34 == 1 -> state 3 ─────────────
  {
    seed(0, 2, 0x78, 128, 0, 0, 0, 0, 1, 128);
    procGuide();
    CHECK(gq.state[0] == 3, "s2 cond1 -> state 3");
  }

  // ── 7. state 3 not armed, target reached: arm the record, state 4 ───────
  {
    seed(0, 3, 0x40, 0, 0, 0, 5, 5, 0, 128);
    procGuide();
    CHECK(gq.state[0] == 4, "s3 not-armed target<=counter -> state 4");
    CHECK(gq.counter[0] == 6, "s3 counter++ (not paused)");
    CHECK(gq.blink[0] == 0x80, "s3 not-armed blink full");
    CHECK(gq.countdown[0] == 0, "s3 not-armed countdown 0");
    CHECK(gq.fade[0] == 0x48, "s3 fade += 8");
    CHECK(targetRec.g32(mvOff(0x28)) == 0x1c2, "s3 arm +0x28 = 0x1c2");
    CHECK(targetRec.g32(mvOff(0x24)) == 0x1d9, "s3 arm +0x24 = 0x1d9 (slot 0)");
    CHECK(targetRec.g32(mvOff(0x34)) == 0, "s3 arm +0x34 = 0");
  }

  // ── 8. state 3 not armed, target not yet reached: no arm, state stays 3 ─
  {
    seed(0, 3, 0x40, 0, 0, 0, 3, 10, 0, 128);  // target 10 > counter 3(+1)=4
    procGuide();
    CHECK(gq.state[0] == 3, "s3 not-armed target>counter -> state stays 3");
    CHECK(gq.counter[0] == 4, "s3 counter++ toward target");
    CHECK(targetRec.g32(mvOff(0x28)) == 0, "s3 no arm +0x28");
  }

  // ── 9. state 3 not armed, paused: counter frozen, no arm ────────────────
  {
    seed(0, 3, 0x40, 0, 0, 0, 5, 5, 0, 128);
    gs.gameCondition = 2;  // PAUSE
    procGuide();
    CHECK(gq.counter[0] == 5, "s3 paused counter frozen");
    // target 5 <= counter 5 still arms (the check isn't pause-gated)
    CHECK(gq.state[0] == 4, "s3 paused still arms when target<=counter");
  }

  // ── 10. state 3 armed (blink ramp): blink = 0x80 - (cd<<7)/0x28 ─────────
  {
    seed(0, 3, 0x40, 0, 1, 10, 0, 0, 0, 128);  // cd 10 -> blink 0x80-32=0x60
    procGuide();
    CHECK(gq.blink[0] == 0x60, "s3 armed blink ramp (cd10 -> 0x60)");
    CHECK(gq.countdown[0] == 11, "s3 armed countdown++");
    CHECK(gq.fade[0] == 0x48, "s3 armed fade += 8");
    // alpha uses the computed blink (0x60) * fade (0x48)
    int ab = alphaByte(128, 0x60, 0x48, alphatbl[0]);
    CHECK(recs[0][0].g32(0x30) == expCol(0x11223344, ab), "s3 armed rec0 alpha");
  }

  // ── 11. state 3 armed, countdown wraps at 0x28 ──────────────────────────
  {
    seed(0, 3, 0x40, 0, 1, 0x27, 0, 0, 0, 128);  // cd 39 -> blink 4, wraps to 0
    procGuide();
    CHECK(gq.blink[0] == 4, "s3 armed blink ramp (cd39 -> 4)");
    CHECK(gq.countdown[0] == 0, "s3 armed countdown wraps 0x28 -> 0");
  }

  // ── 12. state 3 armed, paused: blink holds (no ramp) ────────────────────
  {
    seed(0, 3, 0x40, 0x55, 1, 10, 0, 0, 0, 128);
    gs.gameCondition = 2;  // PAUSE
    procGuide();
    CHECK(gq.blink[0] == 0x55, "s3 armed paused blink holds");
    CHECK(gq.countdown[0] == 11, "s3 armed paused countdown still ++");
  }

  // ── 13. state 4 (fade-out): fade 0x40 -> 0x38, cond 1 -> state 1 ────────
  {
    seed(0, 4, 0x40, 128, 0, 0, 0, 0, 1, 128);
    procGuide();
    CHECK(gq.state[0] == 1, "s4 cond1 -> state 1");
    CHECK(gq.fade[0] == 0x38, "s4 fade -= 8");
  }

  // ── 14. state 4 clamps to 0 ─────────────────────────────────────────────
  {
    seed(0, 4, 3, 128, 0, 0, 0, 0, 0, 128);
    procGuide();
    CHECK(gq.fade[0] == 0, "s4 fade clamps to 0");
  }

  // ── 15. armVal per slot: slot 1 arms +0x24 = 0x1d9 + 0x3c ───────────────
  {
    seed(1, 3, 0x40, 0, 0, 0, 5, 5, 0, 128);
    procGuide();
    CHECK(gq.state[1] == 4, "s1 slot1 arms");
    CHECK(targetRec.g32(mvOff(0x24)) == 0x1d9 + 0x3c, "s3 arm +0x24 = 0x215 (slot 1)");
  }

  // ── 16. all 5 records per slot get the alpha (rec idx 0..4) ─────────────
  {
    seed(0, 1, 0x80, 128, 0, 0, 0, 0, 0, 128);  // fade -> 0x78, alpha per record from alphatbl[r]
    procGuide();
    for (int r = 0; r < 5; r++)
      CHECK(recs[0][r].g32(0x30 + 0) ==
            expCol(0x11223344 + r * 1000 + 0, alphaByte(128, 128, 0x78, alphatbl[r])), "s1 rec[r] +0x30");
  }

  std::printf(failures == 0 ? "guide_test: all PASS\n"
                            : "guide_test: %d FAIL\n",
              failures);
  return failures ? 1 : 0;
}
