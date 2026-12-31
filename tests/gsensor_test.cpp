// Locks the procGSensor (0x1cf2a5) port against the disassembly.
// Covers the G-sensor shock-gauge HUD fade driver — the diatime/dist fade
// shell over the 0x6d4958 state block: mode (+0x00), val (+0x04), a live
// shock-value float pointer (+0x0c), a gauge structure pointer (+0x1c, flag
// at +0x34), three record pointers (+0x20/+0x24/+0x28), count (+0x2c). The
// fade shell (the compiler merged case 1+4 and case 2+3; the latches are
// no-ops on re-entry):
//   - case 1: if (flag == 1) mode=4 (fallthrough).
//   - case 4: val -= 8, clamped at 0.
//   - case 2: if (flag == 1) mode=3 (fallthrough).
//   - case 3: val += 8, clamped at 0x80; __update_shockgauge(rec, *shock).
//   - states 0 / >4: no fade update.
// The entry loads *shockPtr before the dispatch; the call passes it as the
// float argument (stubbed seam, not observable here).
// Epilogue: base = round(gameSpAnim*val/128); the three records use constant
// multipliers (verified in the disassembly: add.w r10,r12,r12,lsl#1; lsl#5 =
// base*0x60; lsl.w r12,r12,#0x7 = base*0x80): rec0 = round(base*0x60/128),
// rec1 = round(base*0x80/128), rec2 = rec0's alpha (CSE of the identical
// rounding), each << 24 written to the 4 quad-vertex colour words
// (+0x30/0x38/0x40/0x48), RGB (low 24) kept; gated rec0 if count>0, rec1 if
// count>1, rec2 if count>2.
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

// The gauge structure (pointed to by gsensorHudPtr): the flag is at +0x34.
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, which is at +0x34 on
// a 32-bit build and at +0x3c on a 64-bit host)
struct GaugeStruct {
  alignas(8) uint8_t b[0x40];
  void  setFlag(int f) { reinterpret_cast<SprMoveEntry*>(b)->done = f; }
  void  zero() { std::memset(b, 0, sizeof(b)); }
};

// expected colour word after an alpha write: high byte = alpha, low 24 kept.
static int expCol(int32_t orig, int alphaByte) {
  return (orig & 0xffffff) | ((alphaByte & 0xff) << 24);
}

// The port's epilogue alpha for one record: round(base*mult/128) — for the
// reachable domain all products are >= 0, so a plain floor.
static int alphaByte(int base, int mult) {
  int p = base * mult;
  if (p < 0) p += 0x7f;
  return p >> 7;
}
static int baseAlpha(int anim, int val) {
  int v = anim * val;
  if (v < 0) v += 0x7f;
  v >>= 7;
  return v;
}

int main() {
  GameState gs;
  static RecRow recs[3];
  static GaugeStruct gauge;
  static const int recVal[3] = {0x11223344, 0x22334455, 0x33445566};
  static float shock = 1.25f;

  auto resetG = [&]() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    gauge.zero();
    gauge.setFlag(0);
    for (int i = 0; i < 3; i++) {
      recs[i].zero();
      gs.gsensorRec[i] = recs[i].b;
      for (int k = 0; k < 4; k++) recs[i].s32(0x30 + k * 8, recVal[i] + k);
    }
    gs.gsensorHudPtr = gauge.b;
    gs.gsensorShockPtr = &shock;
    gs.gsensorCount = 3;
    gs.gameSpAnim = 0;
  };

  // ── 1. state 0 (hidden): nothing changes, alpha 0 ────────────────────────
  {
    resetG();
    gs.gsensorDisp = 0;
    gs.gsensorVal = 0;
    procGSensor();
    CHECK(gs.gsensorDisp == 0, "s0 mode unchanged");
    CHECK(gs.gsensorVal == 0, "s0 val held");
    CHECK(recs[0].g32(0x30) == expCol(recVal[0] + 0, 0), "s0 rec0 +0x30 alpha 0");
  }

  // ── 2. state 1, flag==1: latches mode 4, val -= 8 (clamped 0) ───────────
  {
    resetG();
    gs.gsensorDisp = 1;
    gs.gsensorVal = 0;
    gauge.setFlag(1);
    procGSensor();
    CHECK(gs.gsensorDisp == 4, "s1 flag==1 -> mode 4");
    CHECK(gs.gsensorVal == 0, "s1 val -= 8 clamped 0");
  }

  // ── 3. state 1, flag!=1: stays mode 1, val -= 8 (clamped 0) ─────────────
  {
    resetG();
    gs.gsensorDisp = 1;
    gs.gsensorVal = 0;
    gauge.setFlag(0);
    procGSensor();
    CHECK(gs.gsensorDisp == 1, "s1 flag!=1 mode stays 1");
    CHECK(gs.gsensorVal == 0, "s1 val -= 8 clamped 0");
  }

  // ── 4. state 4: val -= 8 (0x40 -> 0x38) ──────────────────────────────────
  {
    resetG();
    gs.gsensorDisp = 4;
    gs.gsensorVal = 0x40;
    procGSensor();
    CHECK(gs.gsensorDisp == 4, "s4 mode unchanged");
    CHECK(gs.gsensorVal == 0x38, "s4 val -= 8");
  }

  // ── 5. state 2, flag==1: latches mode 3, val += 8 (falls into case 3) ────
  {
    resetG();
    gs.gsensorDisp = 2;
    gs.gsensorVal = 0x40;
    gauge.setFlag(1);
    procGSensor();
    CHECK(gs.gsensorDisp == 3, "s2 flag==1 -> mode 3");
    CHECK(gs.gsensorVal == 0x48, "s2 val += 8 (case-3 body)");
  }

  // ── 6. state 2, flag!=1: stays 2, val still += 8 (case-3 body) ───────────
  {
    resetG();
    gs.gsensorDisp = 2;
    gs.gsensorVal = 0x40;
    gauge.setFlag(0);
    procGSensor();
    CHECK(gs.gsensorDisp == 2, "s2 below flag stays 2");
    CHECK(gs.gsensorVal == 0x48, "s2 val += 8");
  }

  // ── 7. state 3: val += 8 (0x40 -> 0x48) ──────────────────────────────────
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x40;
    procGSensor();
    CHECK(gs.gsensorDisp == 3, "s3 mode unchanged");
    CHECK(gs.gsensorVal == 0x48, "s3 val += 8");
  }

  // ── 8. state 2/3 val clamp at 0x80 ───────────────────────────────────────
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x80;
    procGSensor();
    CHECK(gs.gsensorVal == 0x80, "s3 val clamped 0x80");
  }

  // ── 9. epilogue alphas: anim 0x80, val 0x80 -> base 0x80 ────────────────
  // rec0 = round(base*0x60/128) = 0x60; rec1 = round(base*0x80/128) = 0x80;
  // rec2 = rec0's alpha (0x60).
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x80;
    gs.gameSpAnim = 0x80;
    procGSensor();
    int base = baseAlpha(0x80, 0x80);  // 0x80
    int a0 = alphaByte(base, 0x60);
    int a1 = alphaByte(base, 0x80);
    for (int k = 0; k < 4; k++) {
      CHECK(recs[0].g32(0x30 + k * 8) == expCol(recVal[0] + k, a0), "ep rec0 *0x60");
      CHECK(recs[1].g32(0x30 + k * 8) == expCol(recVal[1] + k, a1), "ep rec1 *0x80");
      CHECK(recs[2].g32(0x30 + k * 8) == expCol(recVal[2] + k, a0), "ep rec2 == rec0");
    }
  }

  // ── 10. epilogue RGB preserved: only the high byte (alpha) changes ───────
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x80;
    gs.gameSpAnim = 0x80;
    procGSensor();
    int a0 = alphaByte(baseAlpha(0x80, 0x80), 0x60);
    CHECK((recs[0].g32(0x30) & 0xffffff) == ((recVal[0] + 0) & 0xffffff), "ep RGB low 24 kept");
    CHECK(((recs[0].g32(0x30) >> 24) & 0xff) == (a0 & 0xff), "ep rec0 alpha high byte");
  }

  // ── 11. count gating: count=2 leaves rec2 untouched ──────────────────────
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x80;
    gs.gameSpAnim = 0x80;
    gs.gsensorCount = 2;
    int before2 = recs[2].g32(0x30);
    procGSensor();
    CHECK(recs[2].g32(0x30) == before2, "count 2 rec2 untouched");
    CHECK(recs[1].g32(0x30) != recVal[1], "count 2 rec1 written");
  }

  // ── 12. count gating: count=1 leaves rec1/rec2 untouched ─────────────────
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x80;
    gs.gameSpAnim = 0x80;
    gs.gsensorCount = 1;
    int before1 = recs[1].g32(0x30);
    int before2 = recs[2].g32(0x30);
    procGSensor();
    CHECK(recs[1].g32(0x30) == before1, "count 1 rec1 untouched");
    CHECK(recs[2].g32(0x30) == before2, "count 1 rec2 untouched");
  }

  // ── 13. count == 0: no record writes ─────────────────────────────────────
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x80;
    gs.gameSpAnim = 0x80;
    gs.gsensorCount = 0;
    int before = recs[0].g32(0x30);
    procGSensor();
    CHECK(recs[0].g32(0x30) == before, "count 0 no record write");
  }

  // ── 14. count > 3: capped at the 3 record slots ──────────────────────────
  {
    resetG();
    gs.gsensorDisp = 3;
    gs.gsensorVal = 0x80;
    gs.gameSpAnim = 0x80;
    gs.gsensorCount = 5;
    procGSensor();
    int a0 = alphaByte(baseAlpha(0x80, 0x80), 0x60);
    CHECK((recs[2].g32(0x30) >> 24 & 0xff) == (a0 & 0xff), "count 5 still 3 records");
  }

  std::printf(failures ? "gsensor_test: %d FAIL\n" : "gsensor_test: all PASS\n", failures);
  return failures ? 1 : 0;
}
