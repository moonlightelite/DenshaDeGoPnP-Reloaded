// procSpSign_test.cpp — locks the procSpSign (0x1d73b8) port against the
// disassembly. The station-sign widget is a fixed 30-frame (0x1e) linear
// tween (NO shared fade / alphatbl / round-128 — it deviates from the
// procDiatime/procDist/procGSensor shell):
//   state block 0x6d5074: mode spsign (+0x00), tween counter t (+0x04),
//   SePlay selector (+0x08), part pointers A/B/C (+0x0c/+0x10/+0x14).
//   - modes 1/3/other: no-op (cmp r3,#2 beq / cmp r3,#4 bne @0x1d73c6-d0).
//   - state 2 (entrance): A/B colour words +0x30/38/40/48 |=
//     ((t*0x70)/30 + 0x10) << 24, scale +0x5c/+0x60 = (t*0xc00)/30 + 0x400,
//     width +0x64 = t*(-400) + 12000; C colour words +0x1c/28/34/40 |=
//     ((t*0x40)/30) << 24; the "+4" words (+0x34/3c/44/4c) round-trip
//     unchanged. t+1 stored; when t+1 > 0x1e (same call as the t=0x1e frame):
//     SePlay(4) if selector==1, SePlay(0x23) if selector==2, mode = 3.
//   - state 4 (exit): A/B alpha = (0x80 - (t*0x80)/30) << 24, scale =
//     (t*0xc00)/30 + 0x1000, width = (t*0x2000)/30; C alpha = (0x40 -
//     (t*0x40)/30) << 24; t+1 > 0x1e → mode = 1, no SE.
//   - the /30 is the compiler's smull 0x88888889 + (n+high) + asr#4 + sign
//     fix idiom = C truncating division (0x1d73de-0x1d7426, 0x1d7582-0x1d75c6).
//   - no clamp: t simply increments; the completion check is on the
//     incremented value (0x1d7710/0x1d7716, 0x1d7574).
// Pure integer state machine — no GL/audio device involved.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <initializer_list>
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

// Part struct A/B: colour words at +0x30/38/40/48, round-trip "+4" words at
// +0x34/3c/44/4c, scale +0x5c/+0x60, width +0x64.
struct PartAB {
  uint8_t b[0x70];
  uint32_t u(size_t o) const { return *reinterpret_cast<const uint32_t*>(b + o); }
  void s(size_t o, uint32_t v) { *reinterpret_cast<uint32_t*>(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};
// Part struct C: colour words at +0x1c/+0x28/+0x34/+0x40 (stride 0xc; the
// gap words +0x20/+0x2c/+0x38/+0x3c are untouched).
struct PartC {
  uint8_t b[0x48];
  uint32_t u(size_t o) const { return *reinterpret_cast<const uint32_t*>(b + o); }
  void s(size_t o, uint32_t v) { *reinterpret_cast<uint32_t*>(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// expected colour word after an alpha write: high byte = alpha, low 24 kept.
static uint32_t expCol(uint32_t orig, uint32_t alphaByte) {
  return (orig & 0xffffffu) | (alphaByte << 24);
}

// Independent reimplementation of the tween math (test-side oracle).
static uint32_t aAB2(int t) { return static_cast<uint32_t>((t * 0x70) / 30 + 0x10); }
static uint32_t aC2(int t)  { return static_cast<uint32_t>((t * 0x40) / 30); }
static int scale2(int t)    { return (t * 0xc00) / 30 + 0x400; }
static int width2(int t)    { return t * -400 + 12000; }
static uint32_t aAB4(int t) { return static_cast<uint32_t>(0x80 - (t * 0x80) / 30); }
static uint32_t aC4(int t)  { return static_cast<uint32_t>(0x40 - (t * 0x40) / 30); }
static int scale4(int t)    { return (t * 0xc00) / 30 + 0x1000; }
static int width4(int t)    { return (t * 0x2000) / 30; }

static const uint32_t kRGB[4]    = {0x00112233, 0x00445566, 0x00778899, 0x00aabbcc};
static const uint32_t kRT[4]     = {0x5d5d5d5d, 0x6a6a6a6a, 0x77777777, 0x84848484};
static const uint32_t kCRGB[4]   = {0x00314f6d, 0x008b07cd, 0x00e5c3a1, 0x00123456};
static const uint32_t kCGap[4]   = {0x11111111, 0x22222222, 0x33333333, 0x44444444};

static GameState gs;
static PartAB a, b;
static PartC c;

static void resetParts() {
  a.zero(); b.zero(); c.zero();
  for (int k = 0; k < 4; k++) {
    a.s(0x30 + 8 * k, kRGB[k]);   a.s(0x34 + 8 * k, kRT[k]);
    b.s(0x30 + 8 * k, kRGB[k]);   b.s(0x34 + 8 * k, kRT[k]);
    a.s(0x5c, 0x5555); a.s(0x60, 0x5555); a.s(0x64, 0x6666);
    b.s(0x5c, 0x5555); b.s(0x60, 0x5555); b.s(0x64, 0x6666);
    c.s(0x1c + 0xc * k, kCRGB[k]);
    c.s(0x20 + 0xc * k, kCGap[k]);
  }
}

static void resetGs(int mode, int t, int sel) {
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  resetParts();
  gs.spSign = mode;
  gs.spSignT = t;
  gs.spSignSe = sel;
  gs.spSignA = a.b;
  gs.spSignB = b.b;
  gs.spSignC = c.b;
  spSignSeTrace() = 0;
}
// No-op check: every tracked word still holds its reset value.
static void checkUntouched() {
  for (int k = 0; k < 4; k++) {
    CHECK(a.u(0x30 + 8 * k) == kRGB[k], "noop A colour word held");
    CHECK(b.u(0x30 + 8 * k) == kRGB[k], "noop B colour word held");
    CHECK(a.u(0x34 + 8 * k) == kRT[k], "noop A +4 word held");
    CHECK(b.u(0x34 + 8 * k) == kRT[k], "noop B +4 word held");
    CHECK(c.u(0x1c + 0xc * k) == kCRGB[k], "noop C colour word held");
    CHECK(c.u(0x20 + 0xc * k) == kCGap[k], "noop C gap word held");
  }
  CHECK(a.u(0x5c) == 0x5555 && a.u(0x60) == 0x5555 && a.u(0x64) == 0x6666,
        "noop A scale/width held");
  CHECK(b.u(0x5c) == 0x5555 && b.u(0x60) == 0x5555 && b.u(0x64) == 0x6666,
        "noop B scale/width held");
}

// Full per-frame byte-exact check of the state-2 writes at counter value t.
static void checkFrame2(int t) {
  const uint32_t ab = aAB2(t), cc = aC2(t);
  const int sc = scale2(t), wd = width2(t);
  for (int k = 0; k < 4; k++) {
    CHECK(a.u(0x30 + 8 * k) == expCol(kRGB[k], ab), "s2 A colour word");
    CHECK(b.u(0x30 + 8 * k) == expCol(kRGB[k], ab), "s2 B colour word");
    CHECK(a.u(0x34 + 8 * k) == kRT[k], "s2 A +4 word round-trip");
    CHECK(b.u(0x34 + 8 * k) == kRT[k], "s2 B +4 word round-trip");
    CHECK(c.u(0x1c + 0xc * k) == expCol(kCRGB[k], cc), "s2 C colour word");
    CHECK(c.u(0x20 + 0xc * k) == kCGap[k], "s2 C gap word untouched");
  }
  CHECK(a.u(0x5c) == (uint32_t)sc && a.u(0x60) == (uint32_t)sc, "s2 A scale");
  CHECK(b.u(0x5c) == (uint32_t)sc && b.u(0x60) == (uint32_t)sc, "s2 B scale");
  CHECK(a.u(0x64) == (uint32_t)wd, "s2 A width");
  CHECK(b.u(0x64) == (uint32_t)wd, "s2 B width");
}

// Full per-frame byte-exact check of the state-4 writes at counter value t.
static void checkFrame4(int t) {
  const uint32_t ab = aAB4(t), cc = aC4(t);
  const int sc = scale4(t), wd = width4(t);
  for (int k = 0; k < 4; k++) {
    CHECK(a.u(0x30 + 8 * k) == expCol(kRGB[k], ab), "s4 A colour word");
    CHECK(b.u(0x30 + 8 * k) == expCol(kRGB[k], ab), "s4 B colour word");
    CHECK(a.u(0x34 + 8 * k) == kRT[k], "s4 A +4 word round-trip");
    CHECK(b.u(0x34 + 8 * k) == kRT[k], "s4 B +4 word round-trip");
    CHECK(c.u(0x1c + 0xc * k) == expCol(kCRGB[k], cc), "s4 C colour word");
    CHECK(c.u(0x20 + 0xc * k) == kCGap[k], "s4 C gap word untouched");
  }
  CHECK(a.u(0x5c) == (uint32_t)sc && a.u(0x60) == (uint32_t)sc, "s4 A scale");
  CHECK(b.u(0x5c) == (uint32_t)sc && b.u(0x60) == (uint32_t)sc, "s4 B scale");
  CHECK(a.u(0x64) == (uint32_t)wd, "s4 A width");
  CHECK(b.u(0x64) == (uint32_t)wd, "s4 B width");
}

int main() {
  // ── 1. modes 1 / 3 / 0 / 5: complete no-ops ─────────────────────────────
  for (int m : {1, 3, 0, 5}) {
    resetGs(m, 7, 1);
    procSpSign();
    CHECK(gs.spSign == m, "noop mode unchanged");
    CHECK(gs.spSignT == 7, "noop t unchanged");
    checkUntouched();  // zero writes anywhere
  }

  // ── 2. state 2 (entrance), selector 1: full 31-frame tween, byte-exact ──
  resetGs(2, 0, 1);
  for (int t = 0; t <= 30; t++) {
    CHECK(gs.spSignT == t, "s2 t before call");
    procSpSign();
    checkFrame2(t);
    CHECK(gs.spSignT == t + 1, "s2 t incremented");
    if (t < 30) {
      CHECK(gs.spSign == 2, "s2 still entering");
      CHECK(spSignSeTrace() == 0, "s2 no SE before completion");
    } else {
      // t=0x1e frame renders (alpha 0x80/0x40, scale 0x1000, width 0) and
      // completes in the SAME call (no clamp; check on the incremented t).
      CHECK(aAB2(30) == 0x80 && aC2(30) == 0x40, "s2 final alpha values");
      CHECK(scale2(30) == 0x1000 && width2(30) == 0, "s2 final scale/width");
      CHECK(gs.spSign == 3, "s2 -> 3 at completion");
      CHECK(spSignSeTrace() == 4, "s2 selector 1 -> SePlay(4) once");
    }
    resetParts();  // fresh RGB for the next frame's expectations
  }
  procSpSign();  // mode 3 now: no double-fire, nothing changes
  CHECK(gs.spSign == 3 && spSignSeTrace() == 4, "s2 completed, no double SE");
  CHECK(gs.spSignT == 31, "s2 t frozen after completion");

  // ── 3. state 2 selector 2 -> SePlay(0x23); selector 0 -> silent ─────────
  resetGs(2, 30, 2);
  procSpSign();
  CHECK(gs.spSign == 3 && spSignSeTrace() == 0x23, "s2 selector 2 -> SePlay(0x23)");
  resetGs(2, 30, 0);
  procSpSign();
  CHECK(gs.spSign == 3 && spSignSeTrace() == 0, "s2 selector 0 -> no SE");
  resetGs(2, 30, 7);
  procSpSign();
  CHECK(gs.spSign == 3 && spSignSeTrace() == 0, "s2 selector 7 -> no SE");

  // ── 4. state 2 mid-tween entry (t=17): exact frame math, stays in mode ──
  resetGs(2, 17, 1);
  procSpSign();
  checkFrame2(17);
  CHECK(gs.spSign == 2 && gs.spSignT == 18, "s2 mid-tween continues");

  // ── 5. state 2 with t already past 0x1e: completes immediately ──────────
  resetGs(2, 31, 1);
  procSpSign();
  CHECK(gs.spSign == 3 && gs.spSignT == 32, "s2 t>0x1e completes at once");
  CHECK(spSignSeTrace() == 4, "s2 late entry still fires the SE");

  // ── 6. state 4 (exit): full 31-frame tween, no SE ───────────────────────
  resetGs(4, 0, 1);
  for (int t = 0; t <= 30; t++) {
    procSpSign();
    checkFrame4(t);
    CHECK(gs.spSignT == t + 1, "s4 t incremented");
    if (t < 30) {
      CHECK(gs.spSign == 4, "s4 still exiting");
    } else {
      CHECK(aAB4(30) == 0 && aC4(30) == 0, "s4 final alpha 0");
      CHECK(scale4(30) == 0x1c00 && width4(30) == 0x2000, "s4 final scale/width");
      CHECK(gs.spSign == 1, "s4 -> 1 at completion");
    }
    CHECK(spSignSeTrace() == 0, "s4 never fires an SE");
    resetParts();
  }
  procSpSign();  // mode 1: no-op
  CHECK(gs.spSign == 1 && gs.spSignT == 31, "s4 done, frozen");

  // ── 7. state 4 with t already past 0x1e: completes immediately ──────────
  resetGs(4, 35, 2);
  procSpSign();
  CHECK(gs.spSign == 1 && gs.spSignT == 36, "s4 t>0x1e completes at once");
  CHECK(spSignSeTrace() == 0, "s4 late entry fires no SE");

  // ── 8. harness-safety deviation: null part pointers don't crash ─────────
  // With A null, B and C are still written byte-exactly (the original
  // would have crashed on the A deref).
  resetGs(2, 10, 1);
  gs.spSignA = nullptr;
  procSpSign();
  {
    const uint32_t ab = aAB2(10), cc = aC2(10);
    const int sc = scale2(10), wd = width2(10);
    for (int k = 0; k < 4; k++) {
      CHECK(b.u(0x30 + 8 * k) == expCol(kRGB[k], ab), "s2 null-A B colour");
      CHECK(b.u(0x34 + 8 * k) == kRT[k], "s2 null-A B round-trip");
      CHECK(c.u(0x1c + 0xc * k) == expCol(kCRGB[k], cc), "s2 null-A C colour");
    }
    CHECK(b.u(0x5c) == (uint32_t)sc && b.u(0x64) == (uint32_t)wd,
          "s2 null-A B scale/width");
  }
  CHECK(gs.spSignT == 11 && gs.spSign == 2, "s2 null-A still advances t");
  // With B and C null, A is still written and t still advances.
  resetGs(2, 10, 1);
  gs.spSignB = nullptr; gs.spSignC = nullptr;
  procSpSign();
  {
    const uint32_t ab = aAB2(10);
    CHECK(a.u(0x30) == expCol(kRGB[0], ab), "s2 null-B/C A colour");
    CHECK(a.u(0x5c) == (uint32_t)scale2(10), "s2 null-B/C A scale");
  }
  CHECK(gs.spSignT == 11, "s2 null-B/C still advances t");

  // ── 9. null session guard ────────────────────────────────────────────────
  nativeGameSession() = nullptr;
  procSpSign();  // must not crash
  nativeGameSession() = &gs;

  if (failures == 0) std::printf("procSpSign_test: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
