// Locks the procScoresubj (0x1d6fec) + outScoresubj (0x1d6f7d) port against
// the disassembly / decompilation. Covers:
//   - the early bail (count <= 0 returns).
//   - the per-slot alpha-fade state machine (driven by gameSpAnim):
//       state 1 (fade-out first): cond==1 -> state 4 + finisher; fade out.
//       state 2 (fade-in): decay++; decay>0xb3 -> state 4; cond==1 -> state 3
//           (overrides the 4 - the cond check runs last); fade in.
//       state 3 (fade-in cont.): decay++; decay>0xb3 -> state 4; fade in.
//       state 4 (fade-out): cond==1 -> finisher; fade out.
//       default (0 / >4): no state/fade change; alpha from current fade.
//   - the fade in/out step (+/- 8, clamped to [0,0x80]) and the full-alpha
//     clamp (fade-in past 0x80 uses the precomputed full alpha).
//   - the alpha byte = round(0x6c * round(anim*f/128) / 128), written to the
//     4 quad-vertex colour words (+0x30/0x38/0x40/0x48) of BOTH recA and recB
//     (high byte = alpha, low 24 bits = RGB preserved).
//   - the finisher counter: 24 finishers in one frame clears done24.
//   - outScoresubj: state 2/3 -> 4 across the 24-slot queue.
//
// The queue is a structure-of-arrays (Scoresubj, 0x6d4dcc): each field is a
// 24-element array. The render records (recA/recB) and the cond sub-record
// are heap-modeled (FakeRec/FakeCond) so the byte offsets are exact. Every
// offset / constant cited below matches src/gamelogic/native_ports.h.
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

// A render record: procScoresubj writes the quad colours to +0x30..+0x48
// (top byte = alpha, kept; low 24 bits = RGB preserved).
struct FakeRec {
  uint8_t b[0x60];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// The cond sub-record: the original reads +0x34 (1 => advance/finish).
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, at +0x34 on a
// 32-bit build and at +0x3c on a 64-bit host)
struct FakeCond {
  SprMoveEntry mv;
  FakeCond() { std::memset(&mv, 0, sizeof(mv)); }
};

// expected colour word after an alpha write: high byte = alpha, low 24 kept.
static int expCol(int32_t orig, int alphaByte) {
  return (orig & 0xffffff) | ((alphaByte & 0xff) << 24);
}

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  auto& q = gs.scoresubj;

  static FakeRec recA, recB;
  static FakeCond cond;

  // Reset the whole queue + records to a clean state.
  auto resetQ = [&]() {
    std::memset(&q, 0, sizeof(q));
    recA.zero();
    recB.zero();
    cond.mv.done = 0;
    gs.gameSpAnim = 0;
  };
  // Seed one slot (index 0) with the given state/fade/decay, wiring cond +
  // the two records. The 4 quad colour words are seeded to known values so
  // the RGB-preserve + alpha-set is checkable.
  auto seed0 = [&](int state, int fade, int decay, int condAdv, int anim) {
    resetQ();
    q.count = 1;
    q.state[0] = state;
    q.fade[0] = fade;
    q.decay[0] = decay;
    q.cond[0] = &cond;
    cond.mv.done = condAdv;
    q.recA[0] = recA.b;
    q.recB[0] = recB.b;
    for (int k = 0; k < 4; k++) {
      size_t off = 0x30 + k * 8;
      recA.s32(off, 0x11223344 + k);
      recB.s32(off, 0x55667788 + k);
    }
    gs.gameSpAnim = anim;
  };
  // The alpha byte for anim=128 (the reference anim used in the tests):
  // round(0x6c * f / 128) since round(128*f/128) = f.
  auto alpha128 = [](int f) { return (0x6c * f + 0x7f) >> 7; };

  // ── 1. early bail: count 0 returns, nothing touched ─────────────────────
  {
    resetQ();
    recA.s32(0x30, 0x00111111);
    procScoresubj();
    CHECK(recA.g32(0x30) == 0x00111111, "bail count0 no write");
  }

  // ── 2. state 2 (fade-in), anim=128, fade 0 -> fade 8, alpha 7 ──────────
  {
    seed0(2, 0, 0, 0, 128);
    procScoresubj();
    CHECK(q.decay[0] == 1, "s2 decay++");
    CHECK(q.state[0] == 2, "s2 state stays 2 (decay<=0xb3, cond 0)");
    CHECK(q.fade[0] == 8, "s2 fade += 8");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 7), "s2 recA +0x30 alpha 7");
    CHECK(recB.g32(0x48) == expCol(0x5566778b, 7), "s2 recB +0x48 alpha 7");
    CHECK(recA.g32(0x34) == 0, "s2 +0x34 (adjacent word) written back unchanged");
  }

  // ── 3. state 2, fade 0x78 (120) -> f=0x80 (not clamped), alpha 108 ─────
  {
    seed0(2, 0x78, 0, 0, 128);
    procScoresubj();
    CHECK(q.fade[0] == 0x80, "s2 fade 120->128");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 108), "s2 fade120 alpha 108");
  }

  // ── 4. state 2, fade 0x80 (128) -> f=136 clamps to 0x80, full alpha ────
  {
    seed0(2, 0x80, 0, 0, 128);
    procScoresubj();
    CHECK(q.fade[0] == 0x80, "s2 fade clamps to 0x80");
    // full alpha for anim=128 = round(0x6c*128/128) = 108 (same as f=0x80).
    CHECK(recA.g32(0x30) == expCol(0x11223344, 108), "s2 full alpha 108");
  }

  // ── 5. state 3, decay 0xb3 -> decay 180 > 0xb3 -> state 4; fade in ─────
  {
    seed0(3, 0, 0xb3, 0, 128);
    procScoresubj();
    CHECK(q.decay[0] == 0xb4, "s3 decay++ past 0xb3");
    CHECK(q.state[0] == 4, "s3 state -> 4 (decay>0xb3)");
    CHECK(q.fade[0] == 8, "s3 fade += 8");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 7), "s3 alpha 7");
  }

  // ── 6. state 3, decay 0 -> state stays 3; fade in ───────────────────────
  {
    seed0(3, 0, 0, 0, 128);
    procScoresubj();
    CHECK(q.decay[0] == 1, "s3 decay++");
    CHECK(q.state[0] == 3, "s3 state stays 3 (decay<=0xb3)");
    CHECK(q.fade[0] == 8, "s3 fade += 8");
  }

  // ── 7. state 2, cond 1 -> state 3 (fade-in hold) ────────────────────────
  {
    seed0(2, 0, 0, 1, 128);
    procScoresubj();
    CHECK(q.state[0] == 3, "s2 cond1 -> state 3");
    CHECK(q.fade[0] == 8, "s2 cond1 fade += 8");
  }

  // ── 8. state 2, decay 0xb3 AND cond 1 -> state 3 (cond overrides the 4) ─
  {
    seed0(2, 0, 0xb3, 1, 128);
    procScoresubj();
    CHECK(q.decay[0] == 0xb4, "s2 decay++ past 0xb3");
    CHECK(q.state[0] == 3, "s2 cond overrides decay->4 with state 3");
  }

  // ── 9. state 1, cond 1 -> state 4 + finisher; fade out (64->56) ────────
  {
    seed0(1, 64, 0, 1, 128);
    procScoresubj();
    CHECK(q.state[0] == 4, "s1 cond1 -> state 4");
    CHECK(q.fade[0] == 56, "s1 fade -= 8");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 48), "s1 alpha 48");
  }

  // ── 10. state 1, cond 0 -> state stays 1; fade out ──────────────────────
  {
    seed0(1, 64, 0, 0, 128);
    procScoresubj();
    CHECK(q.state[0] == 1, "s1 cond0 state stays 1");
    CHECK(q.fade[0] == 56, "s1 fade -= 8");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 48), "s1 alpha 48");
  }

  // ── 11. state 4, cond 1, fade 4 -> clamps to 0, alpha 0; finisher ──────
  {
    seed0(4, 4, 0, 1, 128);
    procScoresubj();
    CHECK(q.state[0] == 4, "s4 state stays 4");
    CHECK(q.fade[0] == 0, "s4 fade clamps to 0");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 0), "s4 alpha 0");
  }

  // ── 12. state 4, cond 0, fade 64 -> fade out (no finisher) ─────────────
  {
    seed0(4, 64, 0, 0, 128);
    procScoresubj();
    CHECK(q.fade[0] == 56, "s4 fade -= 8");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 48), "s4 alpha 48");
  }

  // ── 13. default (state 0): no change, alpha from current fade (64->54) ─
  {
    seed0(0, 64, 0, 0, 128);
    procScoresubj();
    CHECK(q.state[0] == 0, "def state stays 0");
    CHECK(q.fade[0] == 64, "def fade untouched");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 54), "def alpha 54");
  }

  // ── 14. default (state 5, out of range): same as state 0 ───────────────
  {
    seed0(5, 64, 0, 0, 128);
    procScoresubj();
    CHECK(q.state[0] == 5, "def state stays 5");
    CHECK(q.fade[0] == 64, "def fade untouched (state5)");
    CHECK(recA.g32(0x30) == expCol(0x11223344, 54), "def alpha 54 (state5)");
  }

  // ── 15. anim dependence: anim=64, state 2, fade 0 -> alpha 4 ───────────
  {
    seed0(2, 0, 0, 0, 64);
    procScoresubj();
    // step1 = round(64*8/128) = 4; alpha = round(0x6c*4/128) = round(432/128) = 4.
    CHECK(recA.g32(0x30) == expCol(0x11223344, 4), "anim64 alpha 4");
  }

  // ── 16. 24 finishers (all state 4 cond 1 fade 0) clears done24 ─────────
  {
    resetQ();
    q.count = 24;
    q.done24 = 1;
    for (int i = 0; i < 24; i++) {
      q.state[i] = 4;
      q.fade[i] = 0;
      q.cond[i] = &cond;
      q.recA[i] = recA.b;
      q.recB[i] = recB.b;
    }
    cond.mv.done = 1;
    procScoresubj();
    CHECK(q.done24 == 0, "24 finishers clear done24");
  }

  // ── 17. <24 finishers does NOT clear done24 ─────────────────────────────
  {
    resetQ();
    q.count = 23;
    q.done24 = 1;
    for (int i = 0; i < 23; i++) {
      q.state[i] = 4;
      q.fade[i] = 0;
      q.cond[i] = &cond;
      q.recA[i] = recA.b;
      q.recB[i] = recB.b;
    }
    cond.mv.done = 1;
    procScoresubj();
    CHECK(q.done24 == 1, "23 finishers keep done24");
  }

  // ── 18. outScoresubj: state 2/3 -> 4 across the queue ──────────────────
  {
    resetQ();
    q.state[0] = 2;
    q.state[1] = 3;
    q.state[2] = 4;
    q.state[3] = 1;
    q.state[4] = 0;
    q.state[23] = 3;
    outScoresubj();
    CHECK(q.state[0] == 4, "out 2->4");
    CHECK(q.state[1] == 4, "out 3->4");
    CHECK(q.state[2] == 4, "out 4 stays 4");
    CHECK(q.state[3] == 1, "out 1 stays 1");
    CHECK(q.state[4] == 0, "out 0 stays 0");
    CHECK(q.state[23] == 4, "out slot23 3->4");
  }

  if (failures == 0) std::printf("scoresubj_test: PASS\n");
  return failures == 0 ? 0 : 1;
}
