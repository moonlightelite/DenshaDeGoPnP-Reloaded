// Locks the __update_drawtime (0x1cdb49) port — the HH:MM:SS dual-clock
// render over the 0x6d4890 diatime state block.
//   - Clock A (current time, +0x14): recomputed only when the update flag
//     (+0x10) is 1; digits of time % 86400 → digit*0x18 into record +0x28 of
//     diatimeObjarr[3..8] (0x6d48c0..0x6d48d4, hour-tens..sec-ones); the flag
//     then clears. Clock A records' colour words are NOT touched.
//   - Clock B (scheduled arrival, *(int*)+0x18): always recomputed into
//     diatimeObjarr[12..17] (0x6d48e4..0x6d48f8).
//   - Colour pass over diatimeObjarr[9..17] (0x6d48d8..0x6d48f8): rgb =
//     getJudgeTimeColor(sched - time) → the 0x5bc690 table (rgb = t2<<16 |
//     t1<<8 | t0), unless getUseItemNow(0)==2 or (1)==2 (time-freeze item) →
//     the neutral 0x686868 triple. Per 4-word group: +0x30/+0x38/+0x40/+0x48
//     = (w & 0xff000000) | rgb; the odd words +0x34/... = w & 0xff000000
//     (RGB zeroed).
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

int main() {
  GameState gs;
  static RecRow recs[18];
  static int itemBuf[16];
  static const int recVal[18] = {
      0x71827340, 0x71827341, 0x71827342, 0x71827343, 0x71827344, 0x71827345,
      0x71827346, 0x71827347, 0x71827348, 0x71827349, 0x7182734a, 0x7182734b,
      0x7182734c, 0x7182734d, 0x7182734e, 0x7182734f, 0x71827350, 0x71827351};
  static int schedTime = 0;

  auto resetT = [&](bool itemTwo) {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    std::memset(itemBuf, 0, sizeof(itemBuf));
    for (int i = 0; i < 18; i++) {
      recs[i].zero();
      gs.diatimeObjarr[i] = recs[i].b;
      for (int k = 0; k < 8; k++) recs[i].s32(0x30 + k * 4, recVal[i] + k);
    }
    gs.diatimeClockFlag = 0;
    gs.diatimeTime = 0;
    gs.diatimeSchedPtr = nullptr;
    // getUseItemNow(0) == 2: slot A holds item 2 (funcItemJustTime, the time-stop item) and runs (useItem[0] == 1, 0x6d4268). The idle state is
    // the zeroed block: getUseItemNow answers -1 (useItem[slot] != 1), never an item index.
    gs.itemSlotA = 2;
    gs.itemSlotB = 2;
    gs.useItem[0] = itemTwo ? 1 : 0;
    gs.useItem[1] = 0;
  };

  // ── 1. clock A recompute on flag==1 (3661 s = 01:01:01) ──────────────────
  {
    resetT(false);
    gs.diatimeClockFlag = 1;
    gs.diatimeTime = 3661;
    __update_drawtime(nullptr);
    const int want[6] = {0, 0x18, 0, 0x18, 0, 0x18};
    for (int i = 0; i < 6; i++)
      CHECK(*(int*)(recs[3 + i].b + 0x28) == want[i], "clock A digit glyph");
    CHECK(gs.diatimeClockFlag == 0, "clock A flag cleared");
    CHECK(recs[3].g32(0x30) == recVal[3], "clock A colour words untouched");
    CHECK(recs[12].g32(0x28) == 0, "no clock B without schedPtr");
  }

  // ── 2. clock A skipped when flag==0 ──────────────────────────────────────
  {
    resetT(false);
    gs.diatimeClockFlag = 0;
    gs.diatimeTime = 3661;
    __update_drawtime(nullptr);
    for (int i = 0; i < 6; i++)
      CHECK(*(int*)(recs[3 + i].b + 0x28) == 0, "clock A skipped");
    CHECK(gs.diatimeClockFlag == 0, "flag stays 0");
  }

  // ── 3. clock B digits always (86399 s = 23:59:59) ────────────────────────
  {
    resetT(false);
    schedTime = 86399;
    gs.diatimeSchedPtr = &schedTime;
    __update_drawtime(nullptr);
    const int want[6] = {0x30, 0x48, 0x78, 0xD8, 0x78, 0xD8};
    for (int i = 0; i < 6; i++)
      CHECK(*(int*)(recs[12 + i].b + 0x28) == want[i], "clock B digit glyph");
  }

  // ── 4. judged colour path (sched == time → colour 0 = 0xA69C40) ──────────
  {
    resetT(false);
    schedTime = 3661;
    gs.diatimeTime = 3661;
    gs.diatimeSchedPtr = &schedTime;
    __update_drawtime(nullptr);
    for (int i = 9; i <= 17; i++) {
      CHECK(recs[i].g32(0x30) == ((recVal[i] & 0xff000000) | 0xA69C40),
            "judged +0x30 alpha|rgb");
      CHECK(recs[i].g32(0x34) == (recVal[i] & 0xff000000),
            "judged +0x34 RGB zeroed");
      CHECK(recs[i].g32(0x38) == ((recVal[i] & 0xff000000) | 0xA69C40),
            "judged +0x38 alpha|rgb");
      CHECK(recs[i].g32(0x48) == ((recVal[i] & 0xff000000) | 0xA69C40),
            "judged +0x48 alpha|rgb");
    }
    CHECK(recs[3].g32(0x30) == recVal[3], "colour pass excludes clock A recs");
    CHECK(recs[8].g32(0x30) == recVal[8], "colour pass excludes objarr[8]");
  }

  // ── 5. neutral colour path (getUseItemNow(0) == 2 → 0x686868) ────────────
  {
    resetT(true);
    schedTime = 3661;
    gs.diatimeTime = 3661;
    gs.diatimeSchedPtr = &schedTime;
    __update_drawtime(nullptr);
    for (int i = 9; i <= 17; i++) {
      CHECK(recs[i].g32(0x30) == ((recVal[i] & 0xff000000) | 0x686868),
            "neutral +0x30 alpha|rgb");
      CHECK(recs[i].g32(0x34) == (recVal[i] & 0xff000000),
            "neutral +0x34 RGB zeroed");
    }
  }

  // ── 6. null schedPtr: no clock B digits, no colour pass ──────────────────
  {
    resetT(false);
    __update_drawtime(nullptr);
    CHECK(recs[12].g32(0x28) == 0, "no clock B digits");
    CHECK(recs[9].g32(0x30) == recVal[9], "no colour pass");
  }

  // ── 7. both clocks in one call (flag==1 and sched set) ───────────────────
  {
    resetT(false);
    gs.diatimeClockFlag = 1;
    gs.diatimeTime = 3661;
    schedTime = 3661;
    gs.diatimeSchedPtr = &schedTime;
    __update_drawtime(nullptr);
    CHECK(*(int*)(recs[3].b + 0x28) == 0, "clock A hour-tens");
    CHECK(*(int*)(recs[8].b + 0x28) == 0x18, "clock A sec-ones");
    CHECK(*(int*)(recs[12].b + 0x28) == 0, "clock B hour-tens");
    CHECK(*(int*)(recs[17].b + 0x28) == 0x18, "clock B sec-ones");
    CHECK(gs.diatimeClockFlag == 0, "flag cleared after both clocks");
    CHECK(recs[9].g32(0x30) == ((recVal[9] & 0xff000000) | 0xA69C40),
          "colour pass still applies");
  }

  std::printf(failures ? "drawtime_test: %d FAIL\n" : "drawtime_test: all PASS\n",
              failures);
  return failures ? 1 : 0;
}
