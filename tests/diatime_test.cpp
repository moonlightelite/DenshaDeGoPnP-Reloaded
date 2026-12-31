// Locks the procDiatime (0x1ce161) port against the disassembly.
// Covers the draw-time HUD fade driver. State block at 0x6d4890: mode (+0x00),
// val (+0x04), hudPtr (+0x20, a pointer to the clock structure), count (+0x6c).
// The clock structure (pointed to by hudPtr) has the flag at +0x34 and the
// record-array pointer at +0x24 (records at stride 0x48). The fade shell:
//   - case 1: if (flag == 1) mode=4 (fallthrough to case 4).
//   - case 4: val -= 8, clamped at 0.
//   - case 2: if (flag == 1) mode=3; val += 8, clamped at 0x80.
//   - case 3: val += 8, clamped at 0x80.
//   - states 0 / >4: no fade update.
// The epilogue computes base = round(gameSpAnim*val/128) then per record i:
// alpha = round(alphatbl[i]*base/128) << 24, written to the 4 quad-vertex
// colour words (+0x30/0x38/0x40/0x48) of each record, RGB (low 24) kept.
// (gameSpAnim and val are both clamped to 0..0x80, so the products are
// always >= 0 and the round/128 is a plain floor for the test values.)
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

// A render record: 0x48 bytes; the 4 quad-vertex colour words at +0x30..+0x48.
struct RecRow {
  uint8_t b[0x50];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// The clock structure (pointed to by diatimeHudPtr): the flag is at +0x34.
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, which is at +0x34 on
// a 32-bit build and at +0x3c on a 64-bit host)
struct ClockStruct {
  alignas(8) uint8_t b[0x40];
  void  setFlag(int f) { reinterpret_cast<SprMoveEntry*>(b)->done = f; }
  void  zero() { std::memset(b, 0, sizeof(b)); }
};

// expected colour word after an alpha write: high byte = alpha, low 24 kept.
static int expCol(int32_t orig, int alphaByte) {
  return (orig & 0xffffff) | ((alphaByte & 0xff) << 24);
}

// The port's epilogue alpha, mirrored: round/128 of the (>= 0) products.
static int alphaByte(int alphatbl, int base) {
  int a = alphatbl * base;
  if (a < 0) a += 0x7f;
  a >>= 7;
  return a;
}
static int baseAlpha(int anim, int val) {
  int v = anim * val;
  if (v < 0) v += 0x7f;
  v >>= 7;
  return v;
}

int main() {
  GameState gs;
  static RecRow recs[4];
  static ClockStruct clock;
  static const int recVal[4] = {0x11223344, 0x22334455, 0x33445566, 0x44556677};
  static int alphatbl[5] = {0x80, 0x40, 0xc0, 0x20, 0x60};

  auto resetD = [&]() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    clock.zero();
    clock.setFlag(0);
    for (int i = 0; i < 4; i++) {
      recs[i].zero();
      gs.diatimeObjarr[i] = recs[i].b;
      for (int k = 0; k < 4; k++) recs[i].s32(0x30 + k * 8, recVal[i] + k);
    }
    gs.diatimeHudPtr = clock.b;
    gs.diatimeCount = 4;
    gs.spAlphaTbl = alphatbl;
    gs.gameSpAnim = 0;
  };

  // ── 1. state 0 (hidden): nothing changes, alpha 0 ────────────────────────
  {
    resetD();
    gs.diatime = 0;
    gs.diatimeVal = 0;
    procDiatime();
    CHECK(gs.diatime == 0, "s0 mode unchanged");
    CHECK(gs.diatimeVal == 0, "s0 val held");
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, 0), "s0 rec0 +0x30 alpha 0");
  }

  // ── 2. state 1, flag==1: latches mode 4, val -= 8 (clamped 0) ───────────
  {
    resetD();
    gs.diatime = 1;
    gs.diatimeVal = 0;
    clock.setFlag(1);
    procDiatime();
    CHECK(gs.diatime == 4, "s1 flag==1 -> mode 4");
    CHECK(gs.diatimeVal == 0, "s1 val -= 8 clamped 0");
  }

  // ── 3. state 1, flag!=1: stays mode 1, val -= 8 (clamped 0) ─────────────
  {
    resetD();
    gs.diatime = 1;
    gs.diatimeVal = 0;
    clock.setFlag(0);
    procDiatime();
    CHECK(gs.diatime == 1, "s1 flag!=1 mode stays 1");
    CHECK(gs.diatimeVal == 0, "s1 val -= 8 clamped 0");
  }

  // ── 4. state 4: val -= 8 (0x40 -> 0x38) ──────────────────────────────────
  {
    resetD();
    gs.diatime = 4;
    gs.diatimeVal = 0x40;
    procDiatime();
    CHECK(gs.diatime == 4, "s4 mode unchanged");
    CHECK(gs.diatimeVal == 0x38, "s4 val -= 8");
  }

  // ── 5. state 2, flag==1: latches mode 3, val += 8 ────────────────────────
  {
    resetD();
    gs.diatime = 2;
    gs.diatimeVal = 0x40;
    clock.setFlag(1);
    procDiatime();
    CHECK(gs.diatime == 3, "s2 flag==1 -> mode 3");
    CHECK(gs.diatimeVal == 0x48, "s2 val += 8");
  }

  // ── 6. state 2 at 0x80: val clamped 0x80 ─────────────────────────────────
  {
    resetD();
    gs.diatime = 2;
    gs.diatimeVal = 0x80;
    clock.setFlag(0);
    procDiatime();
    CHECK(gs.diatime == 2, "s2 below flag stays 2");
    CHECK(gs.diatimeVal == 0x80, "s2 val clamped 0x80");
  }

  // ── 7. state 3: val += 8 (0x40 -> 0x48) ──────────────────────────────────
  {
    resetD();
    gs.diatime = 3;
    gs.diatimeVal = 0x40;
    procDiatime();
    CHECK(gs.diatime == 3, "s3 mode unchanged");
    CHECK(gs.diatimeVal == 0x48, "s3 val += 8");
  }

  // ── 8. epilogue alpha: state 3, val 0x80, anim 0x80 -> base 0x80 ─────────
  {
    resetD();
    gs.diatime = 3;
    gs.diatimeVal = 0x80;
    gs.gameSpAnim = 0x80;
    procDiatime();
    int base = baseAlpha(0x80, 0x80);  // floor(0x80*0x80/128) = 0x80
    for (int i = 0; i < 4; i++) {
      int ab = alphaByte(alphatbl[i], base);
      for (int k = 0; k < 4; k++) {
        int got = recs[i].g32(0x30 + k * 8);
        int want = expCol(recVal[i] + k, ab);
        CHECK(got == want, "ep rec colour word");
      }
    }
  }

  // ── 9. epilogue RGB preserved: only the high byte (alpha) changes ────────
  {
    resetD();
    gs.diatime = 3;
    gs.diatimeVal = 0x80;
    gs.gameSpAnim = 0x80;
    procDiatime();
    int ab = alphaByte(alphatbl[0], baseAlpha(0x80, 0x80));
    CHECK((recs[0].g32(0x30) & 0xffffff) == ((recVal[0] + 0) & 0xffffff), "ep RGB low 24 kept");
    CHECK(((recs[0].g32(0x30) >> 24) & 0xff) == (ab & 0xff), "ep alpha high byte");
  }

  // ── 10. count == 0: no record writes ─────────────────────────────────────
  {
    resetD();
    gs.diatime = 3;
    gs.diatimeVal = 0x80;
    gs.gameSpAnim = 0x80;
    gs.diatimeCount = 0;
    int before = recs[0].g32(0x30);
    procDiatime();
    CHECK(recs[0].g32(0x30) == before, "count 0 no record write");
  }

  std::printf(failures ? "diatime_test: %d FAIL\n" : "diatime_test: all PASS\n", failures);
  return failures ? 1 : 0;
}
