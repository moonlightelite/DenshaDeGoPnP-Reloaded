// The guide port (the ATC/posted-limit icon widget of the original, 0x1cf4b8 initGuide, 0x1cf7e8
// inGuide, 0x1cfc38 procGuide and the slot writers) against the original's behaviour as read from
// the decompiles (BinaryNinja and Ghidra agree): the guidedata table, the state and pending
// transitions, the per-slot arm values (0x1d9 + 0x3c*slot), the record and sub-icon writes and the
// frees. Sprite creation needs the game's sprite pools, so initGuide is checked on its no-pool path;
// the records and attach groups are supplied by this fixture.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/sprite_system.h"
using namespace dgf;

// The original's 32-bit _sprmove offsets (f24 target x, f28 target y, f34 done) on this host: the two output pointers
// (f14/f18) are sizeof(void*) wide, so every offset from f1c on shifts by 2*(sizeof(void*)-4) (SprMoveEntry, native_ports.h).
static constexpr int mvOff(int armOff) { return armOff + 2 * (static_cast<int>(sizeof(void*)) - 4); }

static int failures = 0;
#define CHECK(cond, msg)                                                   \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
      ++failures;                                                          \
    }                                                                      \
  } while (0)

// A mode-0 TXM package: getTxmDatHead(pkg, i) == pkg + 4 + i*0x14; the width and height are the
// shorts at +2 and +4 of each head.
struct TxmPkg {
  int mode;
  char heads[0x100 * 0x14];
  void* head(int i) { return heads + i * 0x14; }
  void setSize(int i, short w, short h) {
    *(short*)((char*)head(i) + 2) = w;
    *(short*)((char*)head(i) + 4) = h;
  }
};

static int rdI(const void* rec, int off) {
  int v = 0;
  std::memcpy(&v, static_cast<const char*>(rec) + off, sizeof(v));
  return v;
}
static uint32_t rdU(const void* rec, int off) {
  uint32_t v = 0;
  std::memcpy(&v, static_cast<const char*>(rec) + off, sizeof(v));
  return v;
}
static void wrI(void* rec, int off, int v) {
  std::memcpy(static_cast<char*>(rec) + off, &v, sizeof(v));
}

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  gs.gameSpAnim = 0x80;

  static TxmPkg txmBig;  // spManTxmBig (the frame texture 0x34 of rec0)
  static TxmPkg spMan;   // gameSpMan (the icon textures)
  txmBig.mode = 0;
  spMan.mode = 0;
  for (int i = 0; i < 0x100; i++) {
    txmBig.setSize(i, 10, 20);
    spMan.setSize(i, 10, 20);
  }
  gs.spManTxmBig = &txmBig;
  gs.gameSpMan = &spMan;

  auto& g = gs.signalGuide;
  static unsigned char recs[15][0x60];
  static unsigned char moves[3][0x40];
  static gfx::SprAttachGroup grp[3];
  static gfx::SprAttachSub subs[3][5];
  std::memset(recs, 0, sizeof(recs));
  std::memset(moves, 0, sizeof(moves));
  std::memset(grp, 0, sizeof(grp));
  std::memset(subs, 0, sizeof(subs));
  for (int j = 0; j < 15; j++) g.recs[j] = recs[j];
  for (int k = 0; k < 3; k++) {
    g.targetRec[k] = moves[k];
    grp[k].count = 5;
    grp[k].sub_ptr = subs[k];
    g.attach[k] = &grp[k];
    g.state[k] = 1;
  }

  // -- the table (the original's _ZL9guidedata, 74 entries of 14 words) ---------
  CHECK(kGuideDataCount == 74, "guidedata has 74 entries");
  CHECK(kGuideData[0][0] == -1 && kGuideData[0][1] == 105 && kGuideData[0][6] == 116,
        "guidedata entry 0 matches the original");

  // -- inGuide variant A: a slot in state 1 slides in (state 2, y 0x142) -----------
  inGuide(2, 28);
  const int32_t* lay = kGuideData[28];
  CHECK(g.state[2] == 2, "inGuide variant A: state 2");
  CHECK(g.targetPtr[2] == static_cast<const void*>(lay), "targetPtr is the icon's guidedata entry");
  CHECK(rdI(moves[2], mvOff(0x24)) == 0x251, "arm x = 0x1d9 + 2*0x3c");
  CHECK(rdI(moves[2], mvOff(0x28)) == 0x142, "slide-in y 0x142");
  CHECK(rdI(moves[2], mvOff(0x34)) == 0, "done latch cleared");
  CHECK(g.flag[2] == 1 && g.blink[2] == 0x80, "flag 1 and blink 0x80");
  CHECK(g.counter[2] == 0 && g.countdown[2] == 0, "counter and countdown reset");
  // Slot 2's records: rec1..rec3 take sub-icon textures lay[2], lay[6], lay[10]; rec4 takes lay[1].
  const int subTex[3] = {lay[2], lay[6], lay[10]};
  for (int k = 0; k < 3; k++) {
    const int r = 5 * 2 + 1 + k;
    if (subTex[k] > 0) {
      CHECK(spResolveHandle(rdU(recs[r], 0x50)) == spMan.head(subTex[k]), "sub-icon texture registered");
      CHECK(rdI(recs[r], 0x20) == 10 && rdI(recs[r], 0x24) == 20, "sub-icon size from the head");
      CHECK(rdU(recs[r], 0x0c) == (static_cast<uint32_t>(lay[5 + 4 * k]) | 0x8000u), "flags word");
      CHECK(subs[2][1 + k].dx == lay[3 + 4 * k] && subs[2][1 + k].dy == lay[4 + 4 * k],
            "sub-icon position");
    } else {
      CHECK(rdI(recs[r], 0x20) == 0, "missing sub-icon has width 0");
    }
  }
  if (lay[1] > 0) {
    CHECK(spResolveHandle(rdU(recs[14], 0x50)) == spMan.head(lay[1]), "rec4 takes the fifth texture");
    CHECK(rdI(recs[10], 0x24) == 0x4e, "rec0 height 0x4e (the fifth head is not 0x28 high)");
  } else {
    CHECK(rdI(recs[10], 0x24) == 0x34, "rec0 height 0x34 without a fifth icon");
    CHECK(rdI(recs[14], 0x20) == 0, "rec4 width 0 without a fifth icon");
  }

  // -- a free slot ignores inGuide ---------------------------------------------------
  g.state[0] = 0;
  inGuide(0, 3);
  CHECK(g.state[0] == 0, "inGuide ignores a free slot");

  // -- inGuide variant B: a pending slot goes straight to state 3 at y 0x1c2 ---------
  g.pending[1] = 1;
  g.state[1] = 1;
  inGuide(1, 5);
  CHECK(g.state[1] == 3, "inGuide variant B: state 3");
  CHECK(rdI(moves[1], mvOff(0x28)) == 0x1c2 && rdI(moves[1], mvOff(0x24)) == 0x215, "variant B: y 0x1c2, arm x 0x215");

  // -- flushoffGuide and outGuide ----------------------------------------------------
  flushoffGuide(2);
  CHECK(g.flag[2] == 0, "flushoffGuide clears the active flag");
  CHECK(outGuide(2) == 1 && g.state[2] == 4, "outGuide from state 2 goes to state 4");
  CHECK(rdI(moves[2], mvOff(0x24)) == 0x251 && rdI(moves[2], mvOff(0x28)) == 0x1c2 && rdI(moves[2], mvOff(0x34)) == 0,
        "outGuide arms the slide out");
  CHECK(outGuide(2) == 0, "outGuide from state 4 does nothing");

  // -- outGuideAll / inGuideAll: pending flags, arms and the slide back in -----------
  g.state[0] = 3;
  g.pending[0] = 0;
  g.pending[1] = 0;
  g.pending[2] = 0;
  outGuideAll();
  CHECK(g.pending[0] == 1 && g.pending[1] == 1 && g.pending[2] == 1, "outGuideAll sets the pending flags");
  CHECK(rdI(moves[0], mvOff(0x24)) == 0x1d9 && rdI(moves[0], mvOff(0x28)) == 0x1c2, "outGuideAll arms slot 0 (state 3)");
  CHECK(rdI(moves[1], mvOff(0x24)) == 0x215 && rdI(moves[1], mvOff(0x28)) == 0x1c2, "outGuideAll arms slot 1 (state 3)");
  CHECK(g.state[0] == 3 && g.state[1] == 3, "outGuideAll keeps the states");
  inGuideAll();
  CHECK(g.pending[0] == 0 && g.pending[1] == 0 && g.pending[2] == 0, "inGuideAll clears the pending flags");
  CHECK(g.state[0] == 2 && rdI(moves[0], mvOff(0x28)) == 0x142, "inGuideAll slides slot 0 back in (state 2)");
  CHECK(g.state[1] == 2 && rdI(moves[1], mvOff(0x28)) == 0x142, "inGuideAll slides slot 1 back in (state 2)");
  CHECK(g.state[2] == 4, "a slot in state 4 is not slid back in");

  // -- outGuideFree: states 2..3 go to 4 with their arms; the pending flags clear ----
  g.state[0] = 2;
  g.state[1] = 3;
  g.pending[0] = 1;
  g.pending[1] = 1;
  g.pending[2] = 1;
  outGuideFree();
  CHECK(g.state[0] == 4 && g.state[1] == 4, "outGuideFree: states 2 and 3 go to 4");
  CHECK(rdI(moves[0], mvOff(0x24)) == 0x1d9 && rdI(moves[1], mvOff(0x24)) == 0x215, "outGuideFree arms 0x1d9 and 0x215");
  CHECK(g.pending[0] == 0 && g.pending[1] == 0 && g.pending[2] == 0, "outGuideFree clears the pending flags");

  // -- the retry's HUD rebuild order (main.cpp, DGF_RETRY_GUIDE_OUT): a freshly built guide (state 1, pending 0) that the Start init's outGuideAll already covered in the original
  // takes the priming's inGuide parked (variant B: state 3, y 0x1c2) until mapstart_DoorClose's inGuideAll slides it in; without the outGuideAll the priming slides the plates in at
  // once (variant A: state 2, y 0x142: the port-only plate records of the retry intro, ticks 5 .. 61, original nrc2 pr_238 .. pr_294) ---------------------------------------------------
  g.state[2] = 1; g.pending[2] = 0;
  inGuide(2, 3);
  CHECK(g.state[2] == 2 && rdI(moves[2], mvOff(0x28)) == 0x142, "a fresh guide without outGuideAll: the priming slides the slot in (variant A)");
  g.state[2] = 1; g.pending[2] = 0;
  outGuideAll();
  inGuide(2, 3);
  CHECK(g.state[2] == 3 && g.pending[2] == 1 && rdI(moves[2], mvOff(0x28)) == 0x1c2, "a fresh guide after outGuideAll: the priming parks the slot (variant B, state 3, y 0x1c2)");
  inGuideAll();
  CHECK(g.state[2] == 2 && g.pending[2] == 0 && rdI(moves[2], mvOff(0x28)) == 0x142, "inGuideAll (mapstart_DoorClose) slides the parked slot in");

  // -- procGuide arms slot 2 at 0x251 after the entry's countdown target ---------------
  int armIcon = -1;
  for (int i = 0; i < kGuideDataCount; i++) {
    if (kGuideData[i][0] > 0) {
      armIcon = i;
      break;
    }
  }
  CHECK(armIcon >= 0, "a guidedata entry with a countdown target");
  if (armIcon >= 0) {
    g.targetPtr[2] = const_cast<int32_t*>(kGuideData[armIcon]);
    g.flag[2] = 0;
    g.state[2] = 3;
    g.counter[2] = 0;
    wrI(moves[2], mvOff(0x34), 0);
    const int target = kGuideData[armIcon][0];
    for (int f = 0; f < target - 1; f++) procGuide();
    CHECK(g.state[2] == 3, "procGuide does not arm before the target");
    procGuide();
    CHECK(g.state[2] == 4, "procGuide arms slot 2 at the target");
    CHECK(rdI(moves[2], mvOff(0x24)) == 0x251 && rdI(moves[2], mvOff(0x28)) == 0x1c2 && rdI(moves[2], mvOff(0x34)) == 0,
          "procGuide arms slot 2 with x 0x251");
  }

  // -- freeGuide: the states and the pending flags clear (records are detached first) ---
  for (int k = 0; k < 3; k++) {
    g.attach[k] = nullptr;
    g.targetRec[k] = nullptr;
  }
  for (int j = 0; j < 15; j++) g.recs[j] = nullptr;
  g.state[0] = 2;
  g.pending[1] = 1;
  g.state[2] = 3;
  freeGuide();
  CHECK(g.state[0] == 0 && g.state[1] == 0 && g.state[2] == 0, "freeGuide zeroes the states");
  CHECK(g.pending[0] == 0 && g.pending[1] == 0 && g.pending[2] == 0, "freeGuide zeroes the pending flags");

  // -- initGuide without the game's sprite pools: states 1, no attach groups or records --
  initGuide();
  CHECK(g.state[0] == 1 && g.state[1] == 1 && g.state[2] == 1, "initGuide sets the slots to state 1");
  CHECK(g.attach[0] == nullptr && g.targetRec[0] == nullptr && g.recs[0] == nullptr,
        "no sprite pool: no attach group, move or record");

  if (failures) {
    std::printf("guide_port: %d FAIL\n", failures);
    return 1;
  }
  std::printf("guide_port: all PASS\n");
  return 0;
}
