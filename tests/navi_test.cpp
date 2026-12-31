// Locks the procNavi (0x1d39ed) port — the navigation-events strip HUD
// driver over the 0x6d4ca0 (navisys) state block.
//   - Fade shell: case 1 latches mode 4 when the widget flag (+0x34) is 1
//     (fallthrough); case 4: fade -= 8 clamp 0; case 2 latches mode 3
//     (fallthrough); case 3: the scroll body — f = *scrollPtr nudged by the
//     inkeyP+0x2c word (bit 2 -> -1.0, bit 3 -> +1.0), p = (int)(f*100.0),
//     idx = p<0 ? 0x12 - ((-p)%W)*0x12/W : (p%W)*0x12/W, stored to
//     strip+0x2c where strip IS widget-array slot[3] (0x6d4ccc); then
//     _put_eventtrigger(&navisys); fade += 8 clamp 0x80. States 0/>4 leave
//     the fade untouched but still run the epilogue.
//   - Epilogue: base = round(gameSpAnim*fade/128); per record alpha =
//     round(alphatbl[i]*base/128) << 24 to the 4 colour words, RGB low 24
//     preserved; gated on count (records 0..count-1 over the 8 slots).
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

struct RecRow {
  uint8_t b[0x50];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

// The widget structure (pointed to by naviWidget): the flag is at +0x34.
// (the HUD's _sprmove entry: SprMoveEntry; the original's +0x34 latch is its done word, which is at +0x34 on
// a 32-bit build and at +0x3c on a 64-bit host)
struct NaviWidget {
  alignas(8) uint8_t b[0x40];
  void  setFlag(int f) { reinterpret_cast<SprMoveEntry*>(b)->done = f; }
  void  zero() { std::memset(b, 0, sizeof(b)); }
};

static int expCol(int32_t orig, int alphaByte) {
  return (orig & 0xffffff) | ((alphaByte & 0xff) << 24);
}
static int alphaByte(int alphatbl, int base) {
  int a = alphatbl * base;
  if (a < 0) a += 0x7f;
  return a >> 7;
}
static int baseAlpha(int anim, int val) {
  int v = anim * val;
  if (v < 0) v += 0x7f;
  return v >> 7;
}

int main() {
  GameState gs;
  static RecRow recs[8];
  static NaviWidget widget;
  static int inkeyBuf[16];
  static float scrollVal = 0.0f;
  static const int recVal[8] = {
      0x71827340, 0x71827341, 0x71827342, 0x71827343,
      0x71827344, 0x71827345, 0x71827346, 0x71827347};
  static int alphatbl[8] = {0x80, 0x40, 0xc0, 0x20, 0x60, 0x30, 0x70, 0xa0};

  auto resetN = [&]() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    widget.zero();
    widget.setFlag(0);
    std::memset(inkeyBuf, 0, sizeof(inkeyBuf));
    for (int i = 0; i < 8; i++) {
      recs[i].zero();
      gs.naviRecords[i] = recs[i].b;
      for (int k = 0; k < 8; k++) recs[i].s32(0x30 + k * 4, recVal[i] + k);
    }
    gs.naviWidget = widget.b;
    gs.naviScrollPtr = &scrollVal;
    gs.inkeyP = inkeyBuf;
    gs.naviWrapCount = 6;
    gs.naviCount = 8;
    gs.spAlphaTbl = alphatbl;
    gs.gameSpAnim = 0;
    gs.navisys = 0;
    gs.naviFade = 0;
    scrollVal = 0.0f;
  };

  // ── 1. state 0: fade untouched, epilogue still runs (alpha 0) ────────────
  {
    resetN();
    gs.navisys = 0;
    procNavi();
    CHECK(gs.navisys == 0, "s0 mode unchanged");
    CHECK(gs.naviFade == 0, "s0 fade unchanged");
    CHECK(recs[0].g32(0x30) == (recVal[0] & 0xffffff), "s0 rec0 alpha 0");
  }

  // ── 2. state 1, flag==1: latches 4, fade -= 8 (clamped 0) ────────────────
  {
    resetN();
    gs.navisys = 1;
    widget.setFlag(1);
    procNavi();
    CHECK(gs.navisys == 4, "s1 flag==1 -> mode 4");
    CHECK(gs.naviFade == 0, "s1 fade -= 8 clamped 0");
  }

  // ── 3. state 1, flag!=1: stays 1 ─────────────────────────────────────────
  {
    resetN();
    gs.navisys = 1;
    procNavi();
    CHECK(gs.navisys == 1, "s1 flag!=1 mode stays 1");
  }

  // ── 4. state 4: fade -= 8 (0x40 -> 0x38) ─────────────────────────────────
  {
    resetN();
    gs.navisys = 4;
    gs.naviFade = 0x40;
    procNavi();
    CHECK(gs.navisys == 4, "s4 mode unchanged");
    CHECK(gs.naviFade == 0x38, "s4 fade -= 8");
  }

  // ── 5. state 2, flag==1: latches 3, scroll body runs, fade += 8 ──────────
  {
    resetN();
    gs.navisys = 2;
    scrollVal = 0.25f;
    widget.setFlag(1);
    procNavi();
    CHECK(gs.navisys == 3, "s2 flag==1 -> mode 3");
    CHECK(gs.naviFade == 8, "s2 fade += 8");
    CHECK(*(int*)(recs[3].b + 0x2c) == 3, "s2 scroll idx 3 (slot3 strip)");
  }

  // ── 6. state 2, flag!=1: stays 2, scroll still runs ──────────────────────
  {
    resetN();
    gs.navisys = 2;
    scrollVal = 0.25f;
    procNavi();
    CHECK(gs.navisys == 2, "s2 below flag stays 2");
    CHECK(*(int*)(recs[3].b + 0x2c) == 3, "s2 scroll idx written");
  }

  // ── 7. state 3: scroll, no latch ─────────────────────────────────────────
  {
    resetN();
    gs.navisys = 3;
    scrollVal = 0.25f;
    procNavi();
    CHECK(gs.navisys == 3, "s3 mode unchanged");
    CHECK(*(int*)(recs[3].b + 0x2c) == 3, "s3 scroll idx written");
  }

  // ── 8. scroll negative: p=-25 -> mod=1 -> idx=18-18/6=15 ─────────────────
  {
    resetN();
    gs.navisys = 3;
    scrollVal = -0.25f;
    procNavi();
    CHECK(*(int*)(recs[3].b + 0x2c) == 15, "negative scroll idx 15");
  }

  // ── 9. key bit 2: f -= 1.0 (0.25-1 = -0.75 -> p=-75 -> idx 9) ────────────
  {
    resetN();
    gs.navisys = 3;
    scrollVal = 0.25f;
    inkeyBuf[0x2c / 4] = 1 << 2;
    procNavi();
    CHECK(*(int*)(recs[3].b + 0x2c) == 9, "bit2 scroll down idx 9");
  }

  // ── 10. key bit 3: f += 1.0 (0.25+1 = 1.25 -> p=125 -> idx 15) ───────────
  {
    resetN();
    gs.navisys = 3;
    scrollVal = 0.25f;
    inkeyBuf[0x2c / 4] = 1 << 3;
    procNavi();
    CHECK(*(int*)(recs[3].b + 0x2c) == 15, "bit3 scroll up idx 15");
  }

  // ── 11. epilogue: anim 0x80, fade 0x40 -> base 0x40 ──────────────────────
  {
    resetN();
    gs.navisys = 3;
    gs.naviFade = 0x40;
    gs.gameSpAnim = 0x80;
    scrollVal = 0.25f;
    procNavi();
    const int base = baseAlpha(0x80, 0x48);  // state 3 fades +8 before the epilogue
    const int want[5] = {alphaByte(alphatbl[0], base), alphaByte(alphatbl[1], base),
                         alphaByte(alphatbl[2], base), alphaByte(alphatbl[3], base),
                         alphaByte(alphatbl[4], base)};
    for (int i = 0; i < 5; i++)
      CHECK(recs[i].g32(0x30) == expCol(recVal[i], want[i]), "ep rec colour word");
    CHECK(recs[3].g32(0x38) == expCol(recVal[3] + 2, want[3]), "ep strip slot colour too");
    CHECK((recs[0].g32(0x30) & 0xffffff) == (recVal[0] & 0xffffff), "ep RGB low 24 kept");
  }

  // ── 12. count gating: count=2 leaves recs[2..7] untouched ────────────────
  {
    resetN();
    gs.navisys = 3;
    gs.naviFade = 0x40;
    gs.gameSpAnim = 0x80;
    gs.naviCount = 2;
    scrollVal = 0.25f;
    procNavi();
    CHECK(recs[1].g32(0x30) != recVal[1], "count 2 rec1 written");
    CHECK(recs[2].g32(0x30) == recVal[2], "count 2 rec2 untouched");
    CHECK(recs[7].g32(0x30) == recVal[7], "count 2 rec7 untouched");
  }

  std::printf(failures ? "navi_test: %d FAIL\n" : "navi_test: all PASS\n", failures);
  return failures ? 1 : 0;
}
