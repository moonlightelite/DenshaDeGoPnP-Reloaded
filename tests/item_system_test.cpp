// Locks the ENJOY-MODE item runtime (gamelogic/item_system.h) and the two HUD effects it drives (graphics/kira_star.h, the item panel's
// state functions in graphics/hud_gameitem.h) against the original's disassembly 0x1c5b50..0x1c5ee0, 0x1d02f8..0x1d0790, 0x1d7748..0x1d7de0.
//
// Every number asserted here was read from the ELF:
//   * the funcItem table 0x425f48 = {SpeedChange 0x1c5c30, BrakeUp 0x1c5be8, JustTime 0x1c5ba4, WScore 0x1c5b50, Rescue 0x1c5b7c},
//     item_kazu 0x425f30 = {5,5,5,5,5} (the word before it, 0x425f2c, is 0x175);
//   * call counts to "finished": SpeedChange / BrakeUp 3601 (counter > 0xe10), JustTime / WScore 1801 (counter > 0x708), Rescue 1;
//   * controlItem: gated on dia_status+0x20 == 1; key bit 0 tries slot A, else bit 1 slot B; a slot starts when idle, count > 0 and the OTHER
//     slot does not RUN the same item; SePlay(0x57), count - 1, status(slot, 1); a running slot's funcItem is called in the same frame; its 1 ->
//     SePlay(0xc), useItem = 0, status(slot, 0);
//   * initItem zeroes the run state and the slots' status and ends both stars, but not the dia_status counts or the effects.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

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

static std::vector<int> seLog;
static void recordSe(int code) { seLog.push_back(code); }
static int countSe(int code) {
  int n = 0;
  for (int c : seLog)
    if (c == code) ++n;
  return n;
}

// A fake sprite record (the 0x78-byte __sortsprite record; only the words the effects touch).
struct Rec {
  alignas(8) uint8_t b[0x78];
  void zero() { std::memset(b, 0, sizeof(b)); }
  uint32_t u(uint32_t off) const { uint32_t v; std::memcpy(&v, b + off, 4); return v; }
  int32_t i(uint32_t off) const { return static_cast<int32_t>(u(off)); }
  void set(uint32_t off, uint32_t v) { std::memcpy(b + off, &v, 4); }
};

static GameState* G = nullptr;

// One controlItem call with the given play-key word (bit 0 = slot A, bit 1 = slot B).
static void frame(int key) {
  G->playKeyJust = key;
  controlItem();
}

// A fresh Enjoy run: flag 1, slot A = itemA, slot B = itemB, counts from item_kazu (setItem).
static void freshRun(int itemA, int itemB, int flag = 1) {
  std::memset(static_cast<void*>(G), 0, sizeof(*G));
  nativeGameSession() = G;
  G->diaStatus20 = flag;
  G->itemSlotA = -1;
  G->itemSlotB = -1;
  setItem(0, itemA);
  setItem(1, itemB);
  G->maxLife = 100;
  G->score.life = 50;
  G->kiraStarInst[0].mode = 1;  // idle (initKiraStar's end state)
  G->kiraStarInst[1].mode = 1;
  seLog.clear();
}

int main() {
  static GameState gs;
  G = &gs;
  nativeGameSession() = &gs;
  item::hooks().sePlay = &recordSe;

  // ── 1. setItem (0x1c5c78) ────────────────────────────────────────────────────────────────────────────────────────────────────
  {
    freshRun(2, 3);
    CHECK(gs.itemSlotA == 2 && gs.itemSlotACount == 5, "setItem(0, 2): slot A index and item_kazu count");
    CHECK(gs.itemSlotB == 3 && gs.itemSlotBCount == 5, "setItem(1, 3): slot B index and item_kazu count");
    gs.itemSlotACount = 1;
    gs.itemSlotBCount = 0;
    setItem(0, -1);  // endMapFunc's retry refresh: both counts back from item_kazu, whatever the slot argument
    CHECK(gs.itemSlotACount == 5 && gs.itemSlotBCount == 5, "setItem(-1) refreshes both counts");
    CHECK(gs.itemSlotA == 2 && gs.itemSlotB == 3, "setItem(-1) keeps the indices");
    gs.itemSlotACount = 0;
    gs.itemSlotBCount = 0;
    setItem(1, -1);
    CHECK(gs.itemSlotACount == 5 && gs.itemSlotBCount == 5, "setItem(1, -1) refreshes both counts too");
    setItem(5, 4);  // any non-zero slot argument is slot B
    CHECK(gs.itemSlotB == 4 && gs.itemSlotA == 2, "setItem(non-zero slot) writes slot B");
    gs.itemSlotA = -1;
    gs.itemSlotB = -1;
    setItem(0, -1);
    CHECK(gs.itemSlotACount == 0x175 && gs.itemSlotBCount == 0x175, "index -1 reads the word before item_kazu (0x425f2c = 0x175)");
  }

  // ── 2. getUseItemNow (0x1c5d08) / whichUseItemNow (0x1c5d34) ─────────────────────────────────────────────────────────────────
  {
    freshRun(2, 3);
    CHECK(getUseItemNow(0) == -1 && getUseItemNow(1) == -1, "getUseItemNow: idle slots answer -1");
    gs.useItem[0] = 1;
    CHECK(getUseItemNow(0) == 2 && getUseItemNow(1) == -1, "getUseItemNow(0) = item index of the running slot A");
    gs.useItem[1] = 1;
    CHECK(getUseItemNow(1) == 3, "getUseItemNow(1) = item index of the running slot B");
    gs.useItem[0] = 2;  // only the value 1 counts as running
    CHECK(getUseItemNow(0) == -1, "getUseItemNow: useItem != 1 is not running");
    gs.itemSlotA = 3;
    gs.itemSlotB = 3;
    gs.useItem[0] = 1;
    gs.useItem[1] = 1;
    CHECK(getUseItemNow(5) == 3, "getUseItemNow: any non-zero argument reads slot B");
    // whichUseItemNow: -1 none / 0 slot A / 1 slot B (B is tested last and wins)
    freshRun(2, 3);
    CHECK(whichUseItemNow(2) == -1 && whichUseItemNow(3) == -1 && whichUseItemNow(0) == -1, "whichUseItemNow: nothing runs -> -1");
    gs.useItem[0] = 1;
    CHECK(whichUseItemNow(2) == 0, "whichUseItemNow: slot A runs the item -> 0");
    CHECK(whichUseItemNow(3) == -1, "whichUseItemNow: slot B's item idle -> -1");
    gs.useItem[1] = 1;
    CHECK(whichUseItemNow(3) == 1, "whichUseItemNow: slot B runs the item -> 1");
    gs.itemSlotA = 3;  // both slots on the same item (controlItem refuses it, the function still answers B)
    CHECK(whichUseItemNow(3) == 1, "whichUseItemNow: B wins when both slots hold the item");
    gs.useItem[1] = 0;
    CHECK(whichUseItemNow(3) == 0, "whichUseItemNow: only A runs the shared item -> 0");
    CHECK(checkItemWScore() == 0, "checkItemWScore idle");
    gs.itemWScore = 1;
    CHECK(checkItemWScore() == 1, "checkItemWScore reads datItem+0x18");
  }

  // ── 3. controlItem is gated on the Enjoy flag (dia_status+0x20 == 1) ─────────────────────────────────────────────────────────
  {
    freshRun(0, 1, /*flag=*/0);
    frame(3);
    CHECK(gs.useItem[0] == 0 && gs.useItem[1] == 0, "flag 0: no item starts");
    CHECK(gs.itemSlotACount == 5 && gs.itemSlotBCount == 5, "flag 0: counts untouched");
    CHECK(seLog.empty(), "flag 0: no sound");
    CHECK(gs.train.acceleUp == 0 && gs.emergencyBrakeMode == 0, "flag 0: no effect");
    freshRun(0, 1, /*flag=*/2);  // only the value 1 is Enjoy
    frame(1);
    CHECK(gs.useItem[0] == 0, "flag 2: not Enjoy");
    // a flag-0 run with an item already marked running does not advance it either
    freshRun(0, 1, 0);
    gs.useItem[0] = 1;
    frame(0);
    CHECK(gs.itemAccelCount == 0, "flag 0: a marked-running slot is not called");
  }

  // ── 4. slot A: start, the same-frame funcItem call, the exact finishing call ─────────────────────────────────────────────────
  {
    freshRun(0, 1);
    frame(0);
    CHECK(gs.useItem[0] == 0 && seLog.empty(), "no key: nothing happens");
    frame(1);
    CHECK(gs.useItem[0] == 1, "key bit 0 starts slot A");
    CHECK(gs.itemSlotACount == 4, "the start spends one use");
    CHECK(seLog.size() == 1 && seLog[0] == 0x57, "start sound SePlay(0x57)");
    CHECK(gs.gameItemSlotFlag[0] == 1 && gs.gameItemSlotTimer[0] == 0, "changeGameItemStatus(0, 1): status 1, timer 0");
    CHECK(gs.train.acceleUp == 1, "funcItemSpeedChange's first call (same frame): setAcceleUp(1)");
    CHECK(gs.itemAccelCount == 1, "the counter is 1 after the start frame");
    CHECK(gs.kiraStarInst[0].mode == 2 && gs.kiraStarInst[0].kind == 3 && gs.kiraStarInst[0].durationLimit == -1,
          "inKiraStar(0, 3, -1): speed-change star, runs until outKiraStar");
    CHECK(gs.kiraStarInst[1].mode == 1, "slot B's star untouched");
    CHECK(getUseItemNow(0) == 0, "getUseItemNow(0) = item index 0 while it runs");
    // call 2 .. 3600: still running (the counter reaches 3600); call 3601 finishes
    for (int n = 2; n <= 3600; ++n) frame(0);
    CHECK(gs.useItem[0] == 1 && gs.itemAccelCount == 3600, "after 3600 calls the item still runs (counter 3600)");
    CHECK(gs.train.acceleUp == 1, "AcceleUp stays set");
    CHECK(countSe(0xc) == 0, "no end sound yet");
    frame(0);  // call 3601: counter 3601 > 0xe10
    CHECK(gs.useItem[0] == 0 && gs.itemAccelCount == 0, "call 3601 finishes: useItem 0, counter 0");
    CHECK(gs.train.acceleUp == 0, "setAcceleUp(0) at the end");
    CHECK(seLog.size() == 2 && seLog[1] == 0xc, "end sound SePlay(0xc)");
    CHECK(gs.gameItemSlotFlag[0] == 0 && gs.gameItemSlotTimer[0] == 0, "changeGameItemStatus(0, 0)");
    CHECK(gs.kiraStarInst[0].mode == 4, "outKiraStar(0): the star drains");
    CHECK(getUseItemNow(0) == -1, "getUseItemNow(0) = -1 again");
    CHECK(gs.itemSlotACount == 4, "the count is not given back");
  }

  // ── 5. slot B: key bit 1, BrakeUp (EmergencyBrakeMode), 3601 calls ──────────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    frame(2);
    CHECK(gs.useItem[1] == 1 && gs.useItem[0] == 0, "key bit 1 starts slot B");
    CHECK(gs.itemSlotBCount == 4 && gs.itemSlotACount == 5, "slot B's count is spent, slot A's is not");
    CHECK(gs.emergencyBrakeMode == 1, "funcItemBrakeUp: setEmergencyBrake(1)");
    CHECK(gs.itemBrakeCount == 1, "brake counter 1");
    CHECK(gs.gameItemSlotFlag[1] == 1 && gs.gameItemSlotFlag[0] == 0, "status of slot B only");
    CHECK(gs.kiraStarInst[1].mode == 2 && gs.kiraStarInst[1].kind == 4, "inKiraStar(1, 4, -1)");
    for (int n = 2; n <= 3600; ++n) frame(0);
    CHECK(gs.useItem[1] == 1 && gs.emergencyBrakeMode == 1, "still running after 3600 calls");
    frame(0);
    CHECK(gs.useItem[1] == 0 && gs.emergencyBrakeMode == 0 && gs.itemBrakeCount == 0, "call 3601 ends BrakeUp");
    CHECK(gs.kiraStarInst[1].mode == 4, "outKiraStar(1)");
  }

  // ── 6. both keys in one frame: only slot A is considered (if / else-if) ──────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    frame(3);
    CHECK(gs.useItem[0] == 1 && gs.useItem[1] == 0, "keys A+B together: only A starts");
    CHECK(gs.itemSlotBCount == 5, "B untouched");
    frame(2);
    CHECK(gs.useItem[1] == 1, "B starts on its own key");
  }

  // ── 7. the same item in both slots: the second start is refused while the first RUNS ────────────────────────────────────────
  {
    freshRun(2, 2);
    frame(1);
    CHECK(gs.useItem[0] == 1, "A starts item 2");
    seLog.clear();
    frame(2);
    CHECK(gs.useItem[1] == 0 && gs.itemSlotBCount == 5 && seLog.empty(), "B refused: A runs the same item (no use spent, no sound)");
    // finish A (1801 calls: the start frame was call 1)
    for (int n = 2; n <= 1801; ++n) frame(0);
    CHECK(gs.useItem[0] == 0, "A is over after 1801 calls");
    frame(2);
    CHECK(gs.useItem[1] == 1, "B may start once A is over");
    seLog.clear();
    frame(1);
    CHECK(gs.useItem[0] == 0 && gs.itemSlotACount == 4 && seLog.empty(), "A refused in turn while B runs the same item");
  }

  // ── 8. a different item in the other slot does not block ─────────────────────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    frame(1);
    frame(2);
    CHECK(gs.useItem[0] == 1 && gs.useItem[1] == 1, "two different items run together");
    CHECK(gs.itemAccelCount == 2 && gs.itemBrakeCount == 1, "A has had two calls, B one");
    CHECK(countSe(0x57) == 2, "two start sounds");
  }

  // ── 9. count exhaustion and re-pressing a running slot ──────────────────────────────────────────────────────────────────────
  {
    freshRun(4, 4);  // Rescue: starts and ends in one frame
    gs.itemSlotACount = 2;
    gs.score.life = 10;
    frame(1);
    CHECK(gs.itemSlotACount == 1 && gs.score.life == 60, "Rescue #1: count 2 -> 1, life +50");
    frame(1);
    CHECK(gs.itemSlotACount == 0 && gs.score.life == 100, "Rescue #2: count 1 -> 0, life capped at maxLife");
    seLog.clear();
    frame(1);
    CHECK(gs.itemSlotACount == 0 && seLog.empty(), "count 0: the key does nothing");
    freshRun(0, 1);
    gs.itemSlotACount = 1;
    frame(1);
    CHECK(gs.itemSlotACount == 0 && gs.useItem[0] == 1, "the last use starts");
    seLog.clear();
    frame(1);  // pressed again while running
    CHECK(gs.itemSlotACount == 0 && seLog.empty() && gs.itemAccelCount == 2, "re-press while running: refused, the item just advances");
  }

  // ── 10. Rescue (funcItemRescue 0x1c5b7c): one call, start and end sounds in the same frame ───────────────────────────────────
  {
    freshRun(4, 0);
    gs.score.life = 30;
    frame(1);
    CHECK(gs.score.life == 80, "life += 0x32");
    CHECK(gs.useItem[0] == 0, "Rescue is over in the frame it starts");
    CHECK(seLog.size() == 2 && seLog[0] == 0x57 && seLog[1] == 0xc, "SePlay(0x57) then SePlay(0xc) in one frame");
    CHECK(gs.gameItemSlotFlag[0] == 0, "status back to 0");
    CHECK(gs.kiraStarInst[0].mode == 2 && gs.kiraStarInst[0].kind == 1, "inKiraStar(0, 1, 50): the rescue star");
    CHECK(gs.kiraStarInst[0].durationLimit == 50, "the star's duration is the life amount 0x32");
    // the cap compares with >= (equality keeps maxLife)
    freshRun(4, 0);
    gs.score.life = 50;
    frame(1);
    CHECK(gs.score.life == 100, "50 + 50 == maxLife -> 100");
    freshRun(4, 0);
    gs.score.life = 99;
    frame(1);
    CHECK(gs.score.life == 100, "99 + 50 capped at 100");
    freshRun(4, 0);
    gs.maxLife = 60;
    gs.score.life = 5;
    frame(1);
    CHECK(gs.score.life == 55, "5 + 50 below a maxLife of 60");
    // a handler called alone
    freshRun(4, 0);
    gs.score.life = 10;
    CHECK(funcItemRescue(1) == 1 && gs.score.life == 60 && gs.kiraStarInst[1].kind == 1, "funcItemRescue(1) answers 1 and starts star 1");
  }

  // ── 11. JustTime (funcItemJustTime 0x1c5ba4): StopTimeCtl / MoveTimeCtl, 1801 calls, endItemJustTime ───────────────────────────
  {
    freshRun(2, 0);
    frame(1);
    CHECK(gs.timeCtlMode == 1, "first call: StopTimeCtl (TimeCtlMode 1)");
    CHECK(gs.itemJustTime == 1, "counter 1");
    CHECK(gs.kiraStarInst[0].kind == 2 && gs.kiraStarInst[0].mode == 2, "inKiraStar(0, 2, -1)");
    for (int n = 2; n <= 1800; ++n) frame(0);
    CHECK(gs.useItem[0] == 1 && gs.itemJustTime == 1800 && gs.timeCtlMode == 1, "after 1800 calls: counter 1800, clock still stopped");
    frame(0);
    CHECK(gs.useItem[0] == 0 && gs.itemJustTime == 0 && gs.timeCtlMode == 0, "call 1801: MoveTimeCtl, item over");
    CHECK(gs.kiraStarInst[0].mode == 4, "outKiraStar(0)");
    // endItemJustTime: only with the Enjoy flag and a running counter
    freshRun(2, 0);
    endItemJustTime();
    CHECK(gs.itemJustTime == 0, "endItemJustTime with the counter idle: nothing");
    frame(1);
    for (int n = 0; n < 10; ++n) frame(0);
    CHECK(gs.itemJustTime == 11, "counter 11");
    endItemJustTime();
    CHECK(gs.itemJustTime == 0x708, "endItemJustTime: counter -> 0x708");
    frame(0);  // the next call: 0x709 > 0x708 -> finished
    CHECK(gs.useItem[0] == 0 && gs.timeCtlMode == 0 && gs.itemJustTime == 0, "the next call ends the item (MoveTimeCtl)");
    freshRun(2, 0);
    frame(1);
    gs.diaStatus20 = 0;
    endItemJustTime();
    CHECK(gs.itemJustTime == 1, "endItemJustTime with the flag 0: nothing");
  }

  // ── 12. WScore (funcItemWScore 0x1c5b50): the flag up from call 1 to call 1801 ───────────────────────────────────────────────
  {
    freshRun(3, 0);
    CHECK(checkItemWScore() == 0, "no double score before");
    frame(1);
    CHECK(checkItemWScore() == 1 && gs.itemWCount == 1, "call 1: flag up, counter 1");
    CHECK(gs.useItem[0] == 1, "the item runs after its first call");
    CHECK(gs.kiraStarInst[0].mode == 1 && gs.kiraStarInst[1].mode == 1, "funcItemWScore starts no star");
    for (int n = 2; n <= 1800; ++n) {
      frame(0);
      if (n == 900) CHECK(checkItemWScore() == 1 && gs.itemWCount == 900, "flag up in the middle");
    }
    CHECK(checkItemWScore() == 1 && gs.itemWCount == 1800 && gs.useItem[0] == 1, "call 1800: still up");
    frame(0);
    CHECK(checkItemWScore() == 0 && gs.itemWCount == 0 && gs.useItem[0] == 0, "call 1801: flag down, item over");
    CHECK(seLog.size() == 2 && seLog[1] == 0xc, "end sound");
    // the handler directly: first call answers 0
    freshRun(3, 0);
    CHECK(funcItemWScore(0) == 0 && gs.itemWScore == 1 && gs.itemWCount == 1, "funcItemWScore first call answers 0");
  }

  // ── 13. two items run, one ends first (A's funcItem is called before B's; each ends on its own) ─────────────────────────────────
  {
    freshRun(2, 0);  // A = JustTime (1801 calls), B = SpeedChange (3601 calls)
    frame(1);
    frame(2);
    for (int n = 0; n < 1799; ++n) frame(0);  // A has had 1 + 1 + 1799 = 1801 calls
    CHECK(gs.useItem[0] == 0 && gs.useItem[1] == 1, "A is over after its 1801st call, B runs on");
    CHECK(gs.itemAccelCount == 1800, "B has had 1800 calls");
    CHECK(gs.timeCtlMode == 0 && gs.train.acceleUp == 1, "A's MoveTimeCtl done, B's AcceleUp still set");
  }

  // ── 14. initItem (0x1c5cc4) ─────────────────────────────────────────────────────────────────────────────────────────────────────
  {
    freshRun(0, 2);
    frame(3);  // A key only; then B
    frame(2);
    for (int n = 0; n < 5; ++n) frame(0);
    CHECK(gs.useItem[0] == 1 && gs.useItem[1] == 1, "both run");
    gs.itemWScore = 1;
    gs.itemWCount = 9;
    gs.itemBrakeCount = 3;
    const int countA = gs.itemSlotACount, countB = gs.itemSlotBCount;
    const int idxA = gs.itemSlotA, idxB = gs.itemSlotB;
    initItem();
    CHECK(gs.useItem[0] == 0 && gs.useItem[1] == 0, "useItem cleared");
    CHECK(gs.itemAccelCount == 0 && gs.itemBrakeCount == 0 && gs.itemJustTime == 0 && gs.itemWScore == 0 && gs.itemWCount == 0,
          "every counter and the double-score flag cleared");
    CHECK(gs.gameItemSlotFlag[0] == 0 && gs.gameItemSlotFlag[1] == 0 && gs.gameItemSlotTimer[0] == 0 && gs.gameItemSlotTimer[1] == 0,
          "both slots' status 0");
    CHECK(gs.kiraStarInst[0].mode == 4 && gs.kiraStarInst[1].mode == 4, "both stars drain");
    CHECK(gs.itemSlotACount == countA && gs.itemSlotBCount == countB && gs.itemSlotA == idxA && gs.itemSlotB == idxB,
          "the dia_status counts and indices are kept");
    CHECK(gs.train.acceleUp == 1 && gs.timeCtlMode == 1, "the effects (AcceleUp, TimeCtlMode) are NOT undone by initItem");
    // after initItem the slot can start again (a fresh start of A: counter 0 -> first-call init)
    seLog.clear();
    gs.kiraStarInst[0].mode = 1;
    frame(1);
    CHECK(gs.useItem[0] == 1 && gs.itemAccelCount == 1 && gs.kiraStarInst[0].mode == 2, "a new start after initItem");
  }

  // ── 15. getUseItemNow on the idle block is never 0 by accident ───────────────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    CHECK(getUseItemNow(0) != 0 && getUseItemNow(1) != 0, "idle slots do not look like item 0");
  }

  // ═══ the star effect (graphics/kira_star.h) ═══════════════════════════════════════════════════════════════════════════════════
  // ── 16. inKiraStar / outKiraStar state machine and the spot table ───────────────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    KiraStar& B = gs.kiraStarInst[0];
    B.mode = 0;
    inKiraStar(0, 3, -1);
    CHECK(B.mode == 0, "inKiraStar from mode 0 (not built): ignored");
    B.mode = 1;
    for (int i = 0; i < 24; ++i) { B.alpha[i] = 9; B.spawned[i] = 7; }
    inKiraStar(0, 3, 77);
    CHECK(B.mode == 2 && B.kind == 3 && B.durationLimit == 77 && B.durationCnt == 0, "inKiraStar(0, 3, 77): mode 2, kind, duration");
    CHECK(B.originX == 12 && B.originY == 320 && B.spreadX == 40 && B.spreadY == 40, "spot row of kind 3 (0x429f78)");
    bool cleared = true;
    for (int i = 0; i < 24; ++i) cleared = cleared && B.alpha[i] == 0 && B.spawned[i] == 0;
    CHECK(cleared, "alpha[] and the ages are cleared");
    inKiraStar(0, 4, 5);
    CHECK(B.kind == 3 && B.durationLimit == 77, "inKiraStar while spawning: ignored");
    outKiraStar(0);
    CHECK(B.mode == 4, "outKiraStar: 2 -> 4");
    B.durationCnt = 3;
    inKiraStar(0, 1, 50);
    CHECK(B.mode == 2 && B.kind == 1 && B.durationCnt == 0, "inKiraStar from draining (4) restarts");
    CHECK(B.originX == 565 && B.originY == 66 && B.spreadX == 100 && B.spreadY == 20, "spot row of kind 1");
    B.mode = 3;
    outKiraStar(0);
    CHECK(B.mode == 4, "outKiraStar: 3 -> 4");
    outKiraStar(0);
    CHECK(B.mode == 4, "outKiraStar on 4 stays");
    B.mode = 1;
    outKiraStar(0);
    CHECK(B.mode == 1, "outKiraStar on idle: nothing");
    inKiraStar(1, 0, 10);
    CHECK(gs.kiraStarInst[1].mode == 2 && gs.kiraStarInst[1].originX == 47 && gs.kiraStarInst[1].originY == 36, "instance 1, kind 0");
    inKiraStar(1, 5, 10);  // ignored (spawning), but check the kind-5 row through a fresh instance
    gs.kiraStarInst[1].mode = 1;
    inKiraStar(1, 5, 10);
    CHECK(gs.kiraStarInst[1].originX == 300 && gs.kiraStarInst[1].spreadY == 105, "spot row of kind 5 (0x429f90)");
  }

  // ── 17. __drawstar (0x1d7748): one star's frame, exact arithmetic ────────────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    static Rec rec;
    rec.zero();
    KiraStar B;  // standalone instance
    B.originX = 0;
    B.originY = 0;
    B.kind = 3;  // size 4096, rgb (32, 64, 128)
    B.sprite[0] = rec.b;
    B.spawned[0] = 1;
    B.fx[0] = 100.0f;
    B.fy[0] = -40.0f;
    rec.set(0x18, 100u);
    rec.set(0x1c, static_cast<uint32_t>(-40));
    rec.set(0x30, 0xff000000u);
    rec.set(0x34, 0x12345678u);  // the odd word must survive
    const int n = __drawstar(&B);
    CHECK(n == 1 && B.spawnGate == 1, "one live star counted (+0x18)");
    CHECK(B.spawned[0] == 2, "age 1 -> 2");
    CHECK(B.alpha[0] == (15 - 1) * 8, "alpha = (15 - age) * 8 = 112");
    CHECK(B.fx[0] == 105.0f && B.fy[0] == -42.0f, "float position creeps 5% toward the spot");
    CHECK(rec.i(0x18) == 105 && rec.i(0x1c) == -42, "the sprite takes the truncated floats");
    CHECK(rec.i(0x60) == 4096 - (4096 * 2) / 16 && rec.i(0x5c) == rec.i(0x60), "scale = size - size * age' / 16");
    CHECK(rec.u(0x30) == (0xff000000u | (128u << 16) | (64u << 8) | 32u), "colour = rgb row of the kind, alpha byte kept");
    CHECK(rec.u(0x38) == (128u << 16 | 64u << 8 | 32u) && rec.u(0x40) == rec.u(0x38) && rec.u(0x48) == rec.u(0x38), "all four quad words");
    CHECK(rec.u(0x34) == 0x12345678u, "odd words untouched");
    // age 15 -> alpha 0 and age 16 still moves; the 17th call frees the slot
    B.spawned[0] = 15;
    __drawstar(&B);
    CHECK(B.spawned[0] == 16 && B.alpha[0] == 0, "age 15: alpha (15-15)*8 = 0, age 16");
    const int before = rec.i(0x18);
    const int n2 = __drawstar(&B);
    CHECK(n2 == 0 && B.spawned[0] == 0, "age 16 -> 17 > 16: the slot is freed, not counted");
    CHECK(rec.i(0x18) == before, "a freed slot is not moved");
    CHECK(B.alpha[0] == 0, "alpha left as it was");
    // a free slot (age 0) and a missing sprite are skipped
    B.spawned[1] = 0;
    B.spawned[2] = 5;
    B.sprite[2] = nullptr;
    CHECK(__drawstar(&B) == 0 && B.spawned[2] == 5, "age 0 and null sprites are skipped");
    // kind 5: random pastel (0x7f - rand(0x40) per channel)
    B.kind = 5;
    B.spawned[0] = 3;
    rec.set(0x30, 0);
    __drawstar(&B);
    const uint32_t c = rec.u(0x30);
    const uint32_t r = c & 0xff, g = (c >> 8) & 0xff, bl = (c >> 16) & 0xff;
    CHECK(r >= 0x40 && r <= 0x7f && g >= 0x40 && g <= 0x7f && bl >= 0x40 && bl <= 0x7f, "kind 5: channels in 0x40..0x7f");
  }

  // ── 18. procKiraStar (0x1d7c08) ────────────────────────────────────────────────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    static Rec recs[24];
    KiraStar& B = gs.kiraStarInst[0];
    for (int i = 0; i < 24; ++i) {
      recs[i].zero();
      recs[i].set(0x30, 0x00aabbcc);
      recs[i].set(0x38, 0x00aabbcc);
      recs[i].set(0x40, 0x00aabbcc);
      recs[i].set(0x48, 0x00aabbcc);
      B.sprite[i] = recs[i].b;
    }
    gs.gameSpAnim = 0x80;
    // epilogue: alpha * gameSpAnim / 128 into the top bytes, every mode
    B.alpha[0] = 0x40;
    B.alpha[1] = 0x80;
    procKiraStar();
    CHECK((recs[0].u(0x30) >> 24) == 0x40 && (recs[0].u(0x48) >> 24) == 0x40, "epilogue alpha 0x40 * 0x80 / 128");
    CHECK((recs[1].u(0x38) >> 24) == 0x80, "epilogue alpha 0x80");
    CHECK((recs[0].u(0x30) & 0xffffff) == 0xaabbcc, "RGB kept");
    gs.gameSpAnim = 0x40;
    procKiraStar();
    CHECK((recs[1].u(0x30) >> 24) == 0x40, "gameSpAnim 0x40 halves it");
    gs.gameSpAnim = 0x80;
    // duration: limit 3, counter counts the modes 2/3 frames, then mode 4, then the stars drain to mode 1
    B.mode = 1;
    inKiraStar(0, 2, 3);
    for (int f = 1; f <= 2; ++f) {
      procKiraStar();
      CHECK(B.mode == 2 && B.durationCnt == f, "spawning frame: counter counts");
    }
    procKiraStar();
    CHECK(B.mode == 4 && B.durationCnt == 3, "limit reached: draining");
    // with live stars the drain continues; freeze them by hand to be deterministic
    for (int f = 0; f < 40; ++f) procKiraStar();
    CHECK(B.mode == 1, "all stars played out: idle (1)");
    // pause (GameCondition bit 1) freezes modes 2/3 but not the drain
    B.mode = 1;
    inKiraStar(0, 2, 3);
    gs.gameCondition = 2;
    for (int f = 0; f < 5; ++f) procKiraStar();
    CHECK(B.mode == 2 && B.durationCnt == 0, "paused: no spawn, no counting");
    gs.gameCondition = 0;
    // a negative limit never counts
    B.mode = 1;
    inKiraStar(0, 2, -1);
    for (int f = 0; f < 50; ++f) procKiraStar();
    CHECK(B.mode == 2 && B.durationCnt == 0, "limit -1: runs until outKiraStar, the counter stays 0");
    outKiraStar(0);
    gs.gameCondition = 2;
    B.spawned[0] = 1;
    B.fx[0] = 5.0f; B.fy[0] = 5.0f;
    recs[0].set(0x18, 5u); recs[0].set(0x1c, 5u);
    procKiraStar();
    CHECK(B.spawned[0] == 2, "the drain runs during the pause");
    gs.gameCondition = 0;
    // spawning: with enough frames something spawns within the spot ± spread, with the kind's scale and alpha 0x80 on its spawn frame
    B.mode = 1;
    for (int i = 0; i < 24; ++i) { B.spawned[i] = 0; B.alpha[i] = 0; }
    inKiraStar(0, 3, -1);
    bool any = false, inRange = true;
    for (int f = 0; f < 200 && !any; ++f) {
      procKiraStar();
      for (int i = 0; i < 24; ++i) {
        if (B.spawned[i] != 0) {
          any = true;
          const int x = recs[i].i(0x18), y = recs[i].i(0x1c);
          inRange = inRange && x >= 12 - 40 && x < 12 + 40 + 40 && y >= 320 - 40 && y < 320 + 40 + 40;
        }
      }
    }
    CHECK(any, "stars spawn while spawning");
    CHECK(inRange, "spawn positions around the spot of the kind");
  }

  // ── 19. the item panel's state functions (graphics/hud_gameitem.h) ─────────────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    static SprMoveEntry move;
    std::memset(&move, 0, sizeof(move));
    gs.gameItemFlagPtr = &move;
    gs.gameItemMode = 0;
    inGameItem();
    CHECK(gs.gameItemMode == 0, "inGameItem on mode 0 (not built): ignored");
    gs.gameItemMode = 1;
    gs.gameItemTimer60 = 33;
    int tbl[16];
    for (int i = 0; i < 16; ++i) tbl[i] = 100 + i;
    gs.gameItemAlphaTbl = tbl;
    move.done = 1;
    inGameItem();
    CHECK(gs.gameItemMode == 2, "inGameItem: hidden -> sliding in");
    CHECK(move.tgtX == 240 && move.tgtY == 20 && move.done == 0, "the panel slides to (240, 20)");
    CHECK(gs.gameItemTimer60 == 0 && tbl[9] == 0 && tbl[2] == 0 && tbl[3] == 103, "timer60 and the two scratch words cleared");
    inGameItem();
    CHECK(gs.gameItemMode == 2, "inGameItem while sliding in: ignored");
    gs.gameItemMode = 3;
    outGameItem();
    CHECK(gs.gameItemMode == 4 && move.tgtX == 240 && move.tgtY == -180 && move.done == 0, "outGameItem: out to (240, -180)");
    outGameItem();
    CHECK(gs.gameItemMode == 4, "outGameItem on 4: ignored");
    inGameItem();
    CHECK(gs.gameItemMode == 2 && move.tgtY == 20, "inGameItem from sliding out (4) is allowed");
    gs.gameItemMode = 1;
    outGameItem();
    CHECK(gs.gameItemMode == 1, "outGameItem on hidden: ignored");
    // changeGameItemStatus resets the slot timer
    gs.gameItemSlotTimer[1] = 77;
    changeGameItemStatus(1, 1);
    CHECK(gs.gameItemSlotFlag[1] == 1 && gs.gameItemSlotTimer[1] == 0 && gs.gameItemSlotFlag[0] == 0, "changeGameItemStatus(1, 1)");
    // setGameItem
    int ca = 3, cb = 4;
    setGameItem(2, &ca, 3, &cb);
    CHECK(gs.gameItemA == 2 && gs.gameItemC == 3 && gs.gameItemSlotValPtr[0] == &ca && gs.gameItemSlotValPtr[1] == &cb, "setGameItem");
    gs.gameItemAlphaTbl = nullptr;
  }

  // ── 20. the item panel built on a real sprite pool (initGameItem 0x1d03b8 .. procGameItem 0x1d0790) ──────────────────────────
  {
    freshRun(2, 0);  // slot A = JustTime (2), slot B = SpeedChange (0)
    initSprPool(64);
    initSprAttach(4, 0x10);
    initSprMove(8);
    static uint8_t pkgSmall[0x100 * 0x14 + 8];  // gamespman: the icons 0xab + item index
    static uint8_t pkgBig[0x100 * 0x14 + 8];    // DAT_006d4b98: the panel parts 0x37..0x3a
    std::memset(pkgSmall, 0, sizeof(pkgSmall));
    std::memset(pkgBig, 0, sizeof(pkgBig));
    auto headOf = [](uint8_t* pkg, int id) { return reinterpret_cast<uint16_t*>(pkg + 4 + id * 0x14); };
    for (int id = 0x37; id <= 0x3a; ++id) { headOf(pkgBig, id)[1] = 100; headOf(pkgBig, id)[2] = 50; }
    for (int id = 0xab; id <= 0xaf; ++id) { headOf(pkgSmall, id)[1] = 40; headOf(pkgSmall, id)[2] = 40; }
    gs.gameSpMan = pkgSmall;
    gs.spManTxmBig = pkgBig;
    gs.gameItemAlphaTbl = nullptr;
    const int kBefore[16] = {0x40, 0x60, 0x70, 0x80, 0x70, 0x70, 0x60, 0x40, 0x60, 0x70, 0x80, 0x70, 0x70, 0x60, 0x11a, 0};
    std::memcpy(gs.gameItemAlpha, kBefore, sizeof(kBefore));  // the .data image of the alphatbl 0x5bd850
    setGameItem(gs.itemSlotA, &gs.itemSlotACount, gs.itemSlotB, &gs.itemSlotBCount);
    initGameItem();
    CHECK(gs.gameItemMode == 1 && gs.gameItemVal == 0 && gs.gameItemCount == 14, "initGameItem: hidden, fade 0, 14 sprites");
    CHECK(gs.gameItemRec == gs.gameItemSprites, "the sprite array is the record array of the proc");
    bool allBuilt = true;
    for (int i = 0; i < 14; ++i) allBuilt = allBuilt && gs.gameItemSprites[i] != nullptr;
    CHECK(allBuilt, "all 14 sprites exist");
    auto* grp = static_cast<dgf::gfx::SprAttachGroup*>(gs.gameItemAttach);
    CHECK(grp && grp->base_x == 240 && grp->base_y == -180 && grp->count == 14, "attach group: base (240, -180), 14 entries");
    CHECK(gs.gameItemFlagPtr != nullptr, "the slowdown move exists");
    // depth (+0x08), per slot: 0x44 0x42 0x42 0x41 0x43 0x43 0x41
    const int depth[7] = {0x44, 0x42, 0x42, 0x41, 0x43, 0x43, 0x41};
    bool depthOk = true;
    for (int i = 0; i < 14; ++i) depthOk = depthOk && hudsp::RI(gs.gameItemSprites[i], 0x08) == depth[i % 7];
    CHECK(depthOk, "sprite depths 44 42 42 41 43 43 41 in both slots");
    CHECK((hudsp::RU(gs.gameItemSprites[1], 0x0c) & 0x40000000u) != 0, "sprite 1 (glow) is additive (flags bit 30)");
    CHECK((hudsp::RU(gs.gameItemSprites[4], 0x0c) & 0x8000u) != 0, "sprite 4 (icon) has flags 0x8000");
    CHECK((hudsp::RU(gs.gameItemSprites[0], 0x0c) & 0x30u) == 0x10u, "sprite 0 is a fast (non-crop) sprite");
    CHECK(hudsp::RI(gs.gameItemSprites[2], 0x28) == 160 && hudsp::RI(gs.gameItemSprites[2], 0x20) == 0x28, "slot A label strip: u 160, w 40");
    CHECK(hudsp::RI(gs.gameItemSprites[9], 0x28) == 200 && hudsp::RI(gs.gameItemSprites[9], 0x20) == 0x30, "slot B label strip: u 200, w 48");
    CHECK(hudsp::RI(gs.gameItemSprites[4], 0x20) == 0x28 && hudsp::RI(gs.gameItemSprites[5], 0x20) == 0x28, "icon width 40");
    CHECK(hudsp::RI(gs.gameItemSprites[6], 0x20) == 0x10 && hudsp::RI(gs.gameItemSprites[13], 0x20) == 0x10, "counter cell width 16");
    CHECK(hudsp::RU(gs.gameItemSprites[4], 0x30) == 0x808080u && hudsp::RU(gs.gameItemSprites[4], 0x38) == 0x6a6a6au &&
              hudsp::RU(gs.gameItemSprites[4], 0x40) == 0x6a6a6au && hudsp::RU(gs.gameItemSprites[4], 0x48) == 0x555555u &&
              hudsp::RU(gs.gameItemSprites[5], 0x48) == 0x555555u,
          "icon vertex colours 808080 6a6a6a 6a6a6a 555555");
    CHECK(gs.gameItemSlotRec[0] == gs.gameItemSprites[4] && gs.gameItemSlotRec[1] == gs.gameItemSprites[11], "slot records = sprites 4 / 11");
    CHECK(gs.gameItemCntRec[0] == gs.gameItemSprites[6] && gs.gameItemCntRec[1] == gs.gameItemSprites[13], "counter records = sprites 6 / 13");
    CHECK(hudsp::RU(gs.gameItemSprites[6], 0x28) == 5u << 4, "counter cell = count << 4 (5 uses)");
    CHECK(hudsp::RU(gs.gameItemSprites[6], 0x30) == 0x6c6040u && hudsp::RU(gs.gameItemSprites[6], 0x34) == 0u, "counter colour 6c6040 (> 1 use), odd words cleared");
    CHECK(gs.gameItemAlpha[3] == 0 && gs.gameItemAlpha[10] == 0, "flash words cleared by initGameItem");
    // the freshly built panel is invisible and hidden; slide it in
    inGameItem();
    CHECK(gs.gameItemMode == 2, "inGameItem: sliding in");
    gs.gameSpAnim = 0x80;
    gs.gameCondition = 0;
    for (int f = 0; f < 120; ++f) { procGameItem(); dgf::gfx::procSprMove(); dgf::gfx::procSprAttach(); }
    CHECK(gs.gameItemMode == 3 && gs.gameItemVal == 0x80, "the panel is in (mode 3, fade 0x80)");
    CHECK(grp->base_x == 240 && grp->base_y == 20, "the group reached (240, 20)");
    CHECK(hudsp::RI(gs.gameItemSprites[0], 0x18) == 240 && hudsp::RI(gs.gameItemSprites[0], 0x1c) == 20, "slot A frame at (240, 20)");
    CHECK(hudsp::RI(gs.gameItemSprites[4], 0x18) == 240 + 0x1c && hudsp::RI(gs.gameItemSprites[4], 0x1c) == 20 + 0x1a, "slot A icon at (+0x1c, +0x1a)");
    CHECK(hudsp::RI(gs.gameItemSprites[7], 0x18) == 240 + 0x35 && hudsp::RI(gs.gameItemSprites[11], 0x18) == 240 + 0x35 + 0x1c,
          "slot B parts 0x35 to the right");
    CHECK(hudsp::RI(gs.gameItemSprites[9], 0x18) == 240 + 0x35 + 0xf && hudsp::RI(gs.gameItemSprites[9], 0x1c) == 20 + 0x32, "slot B label at (+0x44, +0x32)");
    CHECK(hudsp::RI(gs.gameItemSprites[13], 0x18) == 240 + 0x35 + 0x22 && hudsp::RI(gs.gameItemSprites[13], 0x1c) == 20 + 0x1c, "slot B counter at (+0x57, +0x1c)");
    CHECK(hudsp::RI(gs.gameItemSprites[1], 0x18) == 240 + 0x11 && hudsp::RI(gs.gameItemSprites[1], 0x1c) == 20 + 0x14, "glow at (+0x11, +0x14)");
    // the alpha of the idle panel: base 0x80 * the table (the scale words [2] and [9] are cleared: the label strips never show)
    auto alphaOf = [&](int i) { return hudsp::RU(gs.gameItemSprites[i], 0x30) >> 24; };
    CHECK(alphaOf(0) == 0x40 && alphaOf(1) == 0x60 && alphaOf(5) == 0x70 && alphaOf(6) == 0x60, "idle alpha of slot A parts = the table");
    CHECK(alphaOf(2) == 0 && alphaOf(9) == 0, "the label strips stay invisible (their table words are cleared every frame)");
    CHECK(alphaOf(3) == 0 && alphaOf(10) == 0, "no start flash while idle");
    CHECK(alphaOf(4) == 0x80 && alphaOf(11) == 0x80, "the ripple icon is at its full pulse while idle");
    // start slot A (JustTime): the ripple pulses, the counter follows the count, the flash counts down
    gs.playKeyJust = 1;
    controlItem();
    gs.playKeyJust = 0;
    CHECK(gs.useItem[0] == 1 && gs.itemSlotACount == 4 && gs.gameItemSlotFlag[0] == 1, "slot A running");
    procGameItem();
    CHECK(hudsp::RU(gs.gameItemSprites[6], 0x28) == 4u << 4, "the counter shows the 4 uses left");
    CHECK(gs.gameItemSlotTimer[0] == 1, "slot timer advanced");
    CHECK(hudsp::RI(gs.gameItemSprites[4], 0x5c) == 0x1000 && hudsp::RI(gs.gameItemSprites[4], 0x60) == 0x1000, "ripple scale at timer 0");
    CHECK(gs.gameItemAlpha[3] == (0x20 - 0) * 4, "start flash word at timer 0: (0x20 - 0) * 4");
    for (int f = 0; f < 29; ++f) procGameItem();  // the timer is 1 after the first call, 30 after these
    procGameItem();                               // this call reads timer 30
    CHECK(hudsp::RI(gs.gameItemSprites[4], 0x5c) == (30 * 0xa00) / 60 + 0x1000, "ripple scale at timer 30");
    CHECK(gs.gameItemAlpha[4] == 0x80 - (30 * 0x80) / 60, "ripple pulse at timer 30");
    // pause freezes the slot timer
    gs.gameCondition = 2;
    const int t0 = gs.gameItemSlotTimer[0];
    procGameItem();
    procGameItem();
    CHECK(gs.gameItemSlotTimer[0] == t0, "paused: the slot timer is frozen");
    gs.gameCondition = 0;
    // the last use: the counter goes yellow (1 use) then red (0 uses)
    gs.itemSlotBCount = 1;
    procGameItem();
    CHECK((hudsp::RU(gs.gameItemSprites[13], 0x30) & 0xffffffu) == 0x2c6464u && hudsp::RU(gs.gameItemSprites[13], 0x28) == 1u << 4,
          "one use left: counter 2c6464 (the alpha byte keeps its own value)");
    gs.itemSlotBCount = 0;
    procGameItem();
    CHECK((hudsp::RU(gs.gameItemSprites[13], 0x30) & 0xffffffu) == 0x202464u && hudsp::RU(gs.gameItemSprites[13], 0x28) == 0u,
          "no use left: counter 202464");
    // outGameItem / freeGameItem
    outGameItem();
    CHECK(gs.gameItemMode == 4, "outGameItem");
    for (int f = 0; f < 120; ++f) { procGameItem(); dgf::gfx::procSprMove(); dgf::gfx::procSprAttach(); }
    CHECK(gs.gameItemVal == 0 && grp->base_y == -180, "the panel is gone (fade 0, back at y = -180)");
    freeGameItem();
    CHECK(gs.gameItemMode == 0 && gs.gameItemSprites[0] == nullptr && gs.gameItemSprites[13] == nullptr && gs.gameItemAttach == nullptr,
          "freeGameItem: mode 0, sprites and group cancelled");
  }

  // ── 21. the star pools built on a real sprite pool (initKiraStar 0x1d78cc) ────────────────────────────────────────────────────
  {
    freshRun(0, 1);
    initSprPool(128);
    static uint8_t pkgBig2[0x100 * 0x14 + 8];
    std::memset(pkgBig2, 0, sizeof(pkgBig2));
    reinterpret_cast<uint16_t*>(pkgBig2 + 4 + 0x2d * 0x14)[1] = 32;
    reinterpret_cast<uint16_t*>(pkgBig2 + 4 + 0x2d * 0x14)[2] = 32;
    gs.spManTxmBig = pkgBig2;
    initKiraStar();
    bool all = true, additive = true, hidden = true;
    for (int n = 0; n < 2; ++n) {
      all = all && gs.kiraStarInst[n].mode == 1;
      for (int i = 0; i < 24; ++i) {
        void* sp = gs.kiraStarInst[n].sprite[i];
        all = all && sp != nullptr;
        if (sp) {
          additive = additive && (hudsp::RU(sp, 0x0c) & 0x40000000u) != 0 && hudsp::RI(sp, 0x08) == 0x3c;
          hidden = hidden && (hudsp::RU(sp, 0x30) >> 24) == 0 && gs.kiraStarInst[n].alpha[i] == 0;
        }
      }
    }
    CHECK(all, "initKiraStar: both pools of 24 star sprites exist, idle (mode 1)");
    CHECK(additive, "star sprites are additive (flags bit 30), depth 0x3c");
    CHECK(hidden, "star sprites start invisible (alpha 0)");
    inKiraStar(0, 5, 0x5a);  // the exact-stop burst of judgeStopLine: kind 5, 90 frames
    gs.gameSpAnim = 0x80;
    int seen = 0;
    for (int f = 0; f < 200; ++f) {
      procKiraStar();
      for (int i = 0; i < 24; ++i) seen += gs.kiraStarInst[0].spawned[i] != 0 ? 1 : 0;
    }
    CHECK(seen > 0, "stars were alive during the burst");
    CHECK(gs.kiraStarInst[0].mode == 1, "the burst has played out (mode 1 again)");
    freeKiraStar();
    CHECK(gs.kiraStarInst[0].mode == 0 && gs.kiraStarInst[0].sprite[0] == nullptr && gs.kiraStarInst[1].sprite[23] == nullptr, "freeKiraStar");
  }

  item::hooks().sePlay = nullptr;
  if (failures == 0) std::printf("item_system_test: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
