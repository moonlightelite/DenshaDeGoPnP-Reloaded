// Locks the procIntroduction (0x1d00f8) port against the disassembly.
// Covers the intro-text overlay 128-frame linear fade (intro block, 0x6d4a40):
//   - state 2 (fade-in): frame +1/frame, clamped at 0x80, latches state 3.
//   - state 4 (fade-out): frame -2/frame; crossing below 0 sets frame=0,
//     state=1, and the 0x80000000 hidden bit on all 4 text records (+0xc).
//   - states 0/1/3 (and 0): hold the frame (no write-back).
//   - the common epilogue alpha = floor(gameSpAnim*frame/128) (floor, not
//     round — the product is always >= 0), written to the high byte of the 4
//     quad-vertex colour words (+0x30/0x38/0x40/0x48) of all 4 records, RGB
//     (low 24 bits) preserved.
//
// The state block is the Intro struct (mode/frame + rec0..rec3). The 4 records
// are heap-modeled (FakeRec) so the byte offsets are exact. Every offset /
// constant cited below matches src/gamelogic/native_ports.h.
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

// A render record: the epilogue writes the quad colours to +0x30..+0x48 (top
// byte = alpha, low 24 kept); the state-4-exit path ORs 0x80000000 onto +0xc.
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

// The port's epilogue alpha, mirrored: floor(anim*frame/128) (the product is
// always >= 0, so a plain floor; a negative product also yields 0).
static int alphaByte(int anim, int frame) {
  int a = anim * frame;
  int ar = (a >= 0) ? (a >> 7) : 0;
  return ar;  // this is the high byte (<< 24 applied on write)
}

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  auto& in = gs.intro;

  static FakeRec recs[4];
  static int recVal[4] = {0x11223344, 0x22334455, 0x33445566, 0x44556677};
  auto resetI = [&]() {
    std::memset(&in, 0, sizeof(in));
    void** rp[4] = { &in.rec0, &in.rec1, &in.rec2, &in.rec3 };
    for (int i = 0; i < 4; i++) {
      recs[i].zero();
      *rp[i] = recs[i].b;
      for (int k = 0; k < 4; k++) recs[i].s32(0x30 + k * 8, recVal[i] + k);
    }
    gs.gameSpAnim = 0;
  };

  // ── 1. state 0 (hidden): nothing changes, frame 0 -> alpha 0 ────────────
  {
    resetI();
    in.mode = 0;
    in.frame = 0;
    procIntroduction();
    CHECK(in.mode == 0, "s0 mode unchanged");
    CHECK(in.frame == 0, "s0 frame held");
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, 0), "s0 rec0 +0x30 alpha 0");
  }

  // ── 2. state 1 (held): frame held, alpha = floor(anim*frame/128) ────────
  {
    resetI();
    in.mode = 1;
    in.frame = 0x40;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 1, "s1 mode unchanged");
    CHECK(in.frame == 0x40, "s1 frame held");
    int ab = alphaByte(0x80, 0x40);  // floor(0x80*0x40/128) = 0x40
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, ab), "s1 rec0 +0x30");
    CHECK(recs[3].g32(0x48) == expCol(recVal[3] + 3, ab), "s1 rec3 +0x48");
  }

  // ── 3. state 3 (held): same as state 1 (hold) ───────────────────────────
  {
    resetI();
    in.mode = 3;
    in.frame = 0x80;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 3, "s3 mode unchanged");
    CHECK(in.frame == 0x80, "s3 frame held");
    int ab = alphaByte(0x80, 0x80);  // floor(0x80*0x80/128) = 0x80
    CHECK(recs[1].g32(0x30) == expCol(recVal[1] + 0, ab), "s3 rec1 +0x30");
  }

  // ── 4. state 2 (fade-in): frame 0x40 -> 0x41, alpha from 0x41 ───────────
  {
    resetI();
    in.mode = 2;
    in.frame = 0x40;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 2, "s2 mode stays 2 (below 0x80)");
    CHECK(in.frame == 0x41, "s2 frame += 1");
    int ab = alphaByte(0x80, 0x41);
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, ab), "s2 rec0 +0x30");
  }

  // ── 5. state 2 at 0x80: latches state 3, frame 0x80 ─────────────────────
  {
    resetI();
    in.mode = 2;
    in.frame = 0x80;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 3, "s2 at 0x80 -> state 3");
    CHECK(in.frame == 0x80, "s2 at 0x80 frame clamped 0x80");
  }

  // ── 6. state 2 at 0x7f: frame -> 0x80, still state 2 (0x7f+1=0x80 <= 0x80)
  {
    resetI();
    in.mode = 2;
    in.frame = 0x7f;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 2, "s2 at 0x7f stays 2 (0x80 <= 0x80)");
    CHECK(in.frame == 0x80, "s2 at 0x7f frame -> 0x80");
  }

  // ── 7. state 4 (fade-out): frame 0x40 -> 0x3e, alpha from 0x3e ──────────
  {
    resetI();
    in.mode = 4;
    in.frame = 0x40;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 4, "s4 mode stays 4 (>= 0)");
    CHECK(in.frame == 0x3e, "s4 frame -= 2");
    int ab = alphaByte(0x80, 0x3e);
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, ab), "s4 rec0 +0x30");
  }

  // ── 8. state 4 at 1: frame 1-2 < 0 -> state 1, frame 0, hidden bit ──────
  {
    resetI();
    in.mode = 4;
    in.frame = 1;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 1, "s4 below 0 -> state 1");
    CHECK(in.frame == 0, "s4 below 0 frame -> 0");
    for (int i = 0; i < 4; i++)
      CHECK((recs[i].g32(0xc) & 0x80000000) != 0, "s4 hidden bit set");
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, 0), "s4 below-0 alpha 0");
  }

  // ── 9. state 4 at 2: frame 2-2 = 0 (>= 0) -> frame 0, still state 4 ─────
  {
    resetI();
    in.mode = 4;
    in.frame = 2;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    CHECK(in.mode == 4, "s4 at 2 stays 4 (0 >= 0)");
    CHECK(in.frame == 0, "s4 at 2 frame -> 0");
    CHECK((recs[0].g32(0xc) & 0x80000000) == 0, "s4 at 2 no hidden bit");
  }

  // ── 10. all 4 records get the alpha (floor, not round) ──────────────────
  {
    resetI();
    in.mode = 1;
    in.frame = 0x55;
    gs.gameSpAnim = 0x80;
    procIntroduction();
    int ab = alphaByte(0x80, 0x55);  // floor(0x80*0x55/128) = 0x55
    for (int i = 0; i < 4; i++)
      CHECK(recs[i].g32(0x30) == expCol(recVal[i] + 0, ab), "all recs +0x30");
  }

  // ── 11. floor (not round): anim*frame not a multiple of 128 ─────────────
  {
    resetI();
    in.mode = 1;
    in.frame = 0x80;
    gs.gameSpAnim = 100;  // 100*0x80 = 12800; /128 = 100 exactly
    procIntroduction();
    CHECK(alphaByte(100, 0x80) == 100, "100*128/128 = 100");
    // a case where floor differs from round: anim=1, frame=1 -> 1/128 = 0
    resetI();
    in.mode = 1;
    in.frame = 1;
    gs.gameSpAnim = 100;  // 100*1 = 100; floor(100/128) = 0
    procIntroduction();
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, 0), "floor(100/128)=0");
  }

  std::printf(failures == 0 ? "intro_test: all PASS\n"
                            : "intro_test: %d FAIL\n",
              failures);
  return failures ? 1 : 0;
}
