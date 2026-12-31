// Reaction state machine + alpha ramp (0x1d5ee4 procReaction) port checks.
// Covers the original's case dispatch (state 1..4), schedule-table cycling
// (entry/frame/total/duration/last-flag), txm head loading on entry change,
// the alphatbl[2]/[3] ramp, the target-record arm (navi + fade-out), and the
// epilogue baseAlpha / alpha byte writes. Every offset / constant cited below
// matches src/gamelogic/native_ports.h.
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
// byte = alpha, low 24 bits = RGB preserved); the txm head is stored at +0x50;
// the cond/fade-out arm touches +0x20/+0x24/+0x28/+0x34.
struct FakeRec {
  uint8_t b[0x60];
  int  g32(size_t o) const { return *(const int32_t*)(b + o); }
  void s32(size_t o, int32_t v) { *(int32_t*)(b + o) = v; }
  void zero() { std::memset(b, 0, sizeof(b)); }
};

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;

  static int alphatbl[5] = {0, 0, 0, 0, 0};
  gs.spAlphaTbl = alphatbl;
  gs.gameMode = GameMode::Driver;   // checkDisp_navi() == false
  gs.gameCondition = 0;             // not paused

  // Fake txm package (mode 0 → getTxmDatHead returns pkg + 0x4 + i*0x14).
  static uint8_t txmPkg[0x60];
  std::memset(txmPkg, 0, sizeof(txmPkg));
  gs.gameSpMan = txmPkg;

  // The schedule table (stride 0xc = 3 ints/entry: {txm, duration, total}).
  // The "last flag" check reads the NEXT entry's txm (+0xc); a negative
  // sentinel txm marks the last real entry.
  static int sched[9] = {0, 5, 10,     // entry 0: txm=0, dur=5, total=10
                         1, 5, 10,     // entry 1: txm=1, dur=5, total=10
                        -1, 0, 0};     // sentinel: txm=-1 → entry 1 is last
  gs.reactionSt.tbl = sched;

  static FakeRec rec[4];
  gs.reactionSt.rec1 = rec[0].b;
  gs.reactionSt.rec2 = rec[1].b;
  gs.reactionSt.rec3 = rec[2].b;
  gs.reactionSt.rec4 = rec[3].b;

  // The reaction HUD's move entry (SprMoveEntry): the original's +0x24 / +0x28 / +0x34 are
  // tgtX / tgtY / done (host offsets on a 64-bit build). FakeRec is 0x60 bytes >= sizeof.
  static FakeRec target;
  gs.reactionSt.target = target.b;
  auto* const tmv = reinterpret_cast<SprMoveEntry*>(target.b);

  // Reset the mutable fields to a known baseline before each case.
  auto resetCase = [&]() {
    for (auto& r : rec) r.zero();
    target.zero();
    std::memset(alphatbl, 0, sizeof(alphatbl));
    gs.reactionSt.fade = 0;
    gs.reactionSt.frame = 0;
    gs.reactionSt.entry = 0;
    gs.reactionSt.count = 0;
    gs.gameSpAnim = 0;
  };

  // case 1 (fade out): fade -= 8, no schedule logic.
  resetCase();
  gs.reaction = 1;
  gs.reactionSt.fade = 0x40;
  procReaction();
  CHECK(gs.reactionSt.fade == 0x38, "case1 fade 0x40-8");

  // case 4 (fade out + cond): target+0x34==1 → reaction=1, then fade -= 8.
  resetCase();
  gs.reaction = 4;
  gs.reactionSt.fade = 0x40;
  tmv->done = 1;
  procReaction();
  CHECK(gs.reaction == 1, "case4 cond sets reaction=1");
  CHECK(gs.reactionSt.fade == 0x38, "case4 fade 0x40-8");

  // case 2 (cond + schedule): target+0x34==1 → reaction=3, then schedule
  // (entry 0, frame 1, total 10): navi check (target+0x24=0x259),
  // alphatbl[2]=(frame<<7)/total, frame++, fade += 8.
  resetCase();
  gs.reaction = 2;
  gs.reactionSt.fade = 0x40;
  tmv->done = 1;
  gs.reactionSt.entry = 0;
  gs.reactionSt.frame = 1;
  procReaction();
  CHECK(gs.reaction == 3, "case2 cond sets reaction=3");
  CHECK(tmv->tgtX == 0x259, "case2 navi check target+0x24=0x259");
  CHECK(alphatbl[2] == (1 << 7) / 10, "case2 alphatbl[2] ramp");
  CHECK(gs.reactionSt.frame == 2, "case2 frame++");
  CHECK(gs.reactionSt.fade == 0x48, "case2 fade +=8");

  // case 3 (within entry, frame==0, entry 0): load txm onto rec3, alphatbl[3]=
  // frame(0), rec4+0x20=frame(0), alphatbl[2]=(frame<<7)/total(0), frame++,
  // fade += 8.
  resetCase();
  gs.reaction = 3;
  gs.reactionSt.fade = 0x40;
  gs.reactionSt.entry = 0;
  gs.reactionSt.frame = 0;
  procReaction();
  CHECK(rec[2].g32(0x50) == (int)(uintptr_t)(txmPkg + 0x4 + 0 * 0x14),
        "case3 entry0 frame0 rec3 txm");
  CHECK(alphatbl[3] == 0, "case3 entry0 frame0 alphatbl[3]=frame");
  CHECK(rec[3].g32(0x20) == 0, "case3 entry0 frame0 rec4+0x20=frame");
  CHECK(alphatbl[2] == 0, "case3 entry0 frame0 alphatbl[2]=0");
  CHECK(gs.reactionSt.frame == 1, "case3 entry0 frame0 frame++");
  CHECK(gs.reactionSt.fade == 0x48, "case3 entry0 frame0 fade +=8");

  // case 3 (within entry, frame==0, entry 1): load txm onto rec3 (entry 1) AND
  // rec4 (prev entry 0), rec4+0x20=0x50, alphatbl[2]=[3]=0x80, frame++,
  // fade += 8.
  resetCase();
  gs.reaction = 3;
  gs.reactionSt.fade = 0x40;
  gs.reactionSt.entry = 1;
  gs.reactionSt.frame = 0;
  procReaction();
  CHECK(rec[2].g32(0x50) == (int)(uintptr_t)(txmPkg + 0x4 + 1 * 0x14),
        "case3 entry1 frame0 rec3 txm (entry1)");
  CHECK(rec[3].g32(0x20) == 0x50, "case3 entry1 frame0 rec4+0x20=0x50");
  CHECK(rec[3].g32(0x50) == (int)(uintptr_t)(txmPkg + 0x4 + 0 * 0x14),
        "case3 entry1 frame0 rec4 txm (prev entry0)");
  CHECK(alphatbl[2] == 0x80, "case3 entry1 frame0 alphatbl[2]=0x80");
  CHECK(alphatbl[3] == 0x80, "case3 entry1 frame0 alphatbl[3]=0x80");
  CHECK(gs.reactionSt.frame == 1, "case3 entry1 frame0 frame++");
  CHECK(gs.reactionSt.fade == 0x48, "case3 entry1 frame0 fade +=8");

  // case 3 (entry complete, hold): frame==total, (frame-total)<duration →
  // hold, frame++, fade += 8, entry unchanged.
  resetCase();
  gs.reaction = 3;
  gs.reactionSt.fade = 0x40;
  gs.reactionSt.entry = 0;
  gs.reactionSt.frame = 10;   // == total
  procReaction();
  CHECK(gs.reactionSt.entry == 0, "case3 hold entry unchanged");
  CHECK(gs.reactionSt.frame == 11, "case3 hold frame++");
  CHECK(gs.reactionSt.fade == 0x48, "case3 hold fade +=8");

  // case 3 (entry complete, advance): frame-total >= duration, not the last
  // entry → entry++, frame = -1 → 0 (not paused), fade += 8.
  resetCase();
  gs.reaction = 3;
  gs.reactionSt.fade = 0x40;
  gs.reactionSt.entry = 0;
  gs.reactionSt.frame = 15;   // total(10) + duration(5)
  procReaction();
  CHECK(gs.reactionSt.entry == 1, "case3 advance entry++");
  CHECK(gs.reactionSt.frame == 0, "case3 advance frame -1→0");
  CHECK(gs.reactionSt.fade == 0x48, "case3 advance fade +=8");

  // case 3 (entry complete, last entry, fade out): last flag < 0, reaction in
  // {2,3} → reaction=4, target+0x24=0x31d, +0x28=0xb6, +0x34=0, fade += 8.
  resetCase();
  gs.reaction = 3;
  gs.reactionSt.fade = 0x40;
  gs.reactionSt.entry = 1;    // the last entry (sched[1].last = -1)
  gs.reactionSt.frame = 15;   // total(10) + duration(5)
  procReaction();
  CHECK(gs.reaction == 4, "case3 last fadeout reaction=4");
  CHECK(tmv->tgtX == 0x31d, "case3 last fadeout target+0x24=0x31d");
  CHECK(tmv->tgtY == 0xb6, "case3 last fadeout target+0x28=0xb6");
  CHECK(tmv->done == 0, "case3 last fadeout target+0x34=0");
  CHECK(gs.reactionSt.fade == 0x48, "case3 last fadeout fade +=8");

  // Epilogue: baseAlpha = round(gameSpAnim*fade/128); per-icon alpha =
  // round(alphatbl[i]*baseAlpha/128) written as the alpha byte on rec1's 4
  // colour words (+0x30..+0x48, stride 8), preserving the low-24-bit RGB.
  resetCase();
  gs.reaction = 0;             // no state-machine update (default)
  gs.reactionSt.fade = 0x80;
  gs.gameSpAnim = 128;
  gs.reactionSt.count = 1;
  alphatbl[0] = 0x80;
  rec[0].s32(0x30, 0x00123456);
  procReaction();
  // baseAlpha = round(128 * 0x80 / 128) = 0x80;
  // alpha = round(0x80 * 0x80 / 128) = 0x80.
  CHECK(rec[0].g32(0x30) == 0x80123456, "epilogue rec1 alpha byte");

  if (failures) {
    std::printf("reaction_test: %d FAILURES\n", failures);
    return 1;
  }
  std::printf("reaction_test: all checks passed\n");
  return 0;
}
