// guide_handover_test.cpp - the guide plates through the game-over Continue's hand-over frames (hl4, 2026-11-14).
//
// Evidence: the original's hold hl3rt2 (Yamanote 01, unpatched shim, GL recorder, `local/research/hud_leftovers3_2026-11-14.md`): the eight plate records (slot 1 = the blinking speed-limit badge,
// slot 2 = the constant ATC plate; 56x95 / 40x32 x 2 / 64x20 each, parked below the window) in EVERY frame of the hand-over, with the alpha bytes of procGuide 0x1cfc38:
//   pr_228 (A, the fade's last frame)   slot 1 g = 4 (the 40-tick blink at its last step: 0x80 - (39 << 7) / 0x28), slot 2 g = 128
//   pr_229 (B, active)                   128 / 128   (the blink wrapped: countdown 0)
//   pr_230, pr_231 (C, D, inactive)      128 / 128   (procGuide does not run: GameTask's active block is skipped)
//   pr_232 (E, outGuideFree 0x1cfb4c then the active tail)  both slots in state 4: fade 0x78 -> g = 120 / 120
//   pr_233 (F, the retry's first tick)   slot 1 g = 112 (state 4 goes on), slot 2 g = 128 (the leg start's priming inGuide(2, ..) and startMapFunc(-1)'s outGuideAll took it back to state 2 / 3)
//   pr_246 (F + 13)                      slot 1 g = 8, gone at F + 14 (alpha byte 0)
// g = (anim * ((blink * fade) >> 7)) >> 7 with anim = gameSpAnim 0x80; the alpha byte of record r is (kGuideAlpha[r] * g) >> 7, the draw alpha byte * 2 / 255 (0.5020 = 0x40 * 2 / 255 at g = 128).
// The host rebuilds the HUD at the seat (main.cpp hudStop / hudStart): the guide's state words and icons are carried across (native_ports.h guideSnapshotTake / guideSnapshotRestore).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/guide_data.h"
#include "gamelogic/native_ports.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                   \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
      ++failures;                                                          \
    } else {                                                               \
      std::printf("PASS %s\n", msg);                                       \
    }                                                                      \
  } while (0)

// the master factor of slot k (what procGuide multiplies the alphatbl entries with)
static int gOf(const GameState& gs, int k) {
  const auto& g = gs.signalGuide;
  int v = (g.blink[k] * g.fade[k]) >> 7;
  return (gs.gameSpAnim * v) >> 7;
}
static int alphaByte(int rec, int g) { return (kGuideAlpha[rec] * g) >> 7; }

int main() {
  GameState gs;
  std::memset(&gs, 0, sizeof(gs));
  nativeGameSession() = &gs;
  gs.gameSpAnim = 0x80;
  gs.gameSpFlg = 1;
  gs.gameCondition = 0x201;   // the game-over overlay's condition: no pause bit (0x2)
  auto& g = gs.signalGuide;

  // the state of the hold at the frame before A: slot 1 armed (flag 1), icon 12, countdown 38 (A computes blink with 39); slot 2 the ATC plate, icon 38, unarmed, constant
  CHECK(kGuideData[12][0] <= 0 && kGuideData[38][0] <= 0, "the two icons never leave on their own (countdown target word <= 0)");
  g.state[1] = 3; g.flag[1] = 1; g.countdown[1] = 38; g.fade[1] = 128; g.blink[1] = 7; g.targetPtr[1] = const_cast<int32_t*>(kGuideData[12]);
  g.state[2] = 3; g.flag[2] = 0; g.countdown[2] = 0; g.fade[2] = 128; g.blink[2] = 128; g.targetPtr[2] = const_cast<int32_t*>(kGuideData[38]);

  procGuide();   // A: the blink's step 38 -> 39 (the previous call's value); the original shows g = 7 at pr_227
  CHECK(gOf(gs, 1) == 7 && alphaByte(0, 7) == 3 && alphaByte(1, 7) == 5, "pr_227: slot 1 g = 7: plate byte 3 (0.0235), icon bytes 5 (0.0392)");
  procGuide();   // A (pr_228)
  CHECK(gOf(gs, 1) == 4 && alphaByte(1, 4) == 3 && alphaByte(0, 4) == 2, "A (pr_228): slot 1 g = 4: plate byte 2 (0.0157), icon bytes 3 (0.0235)");
  CHECK(gOf(gs, 2) == 128 && alphaByte(0, 128) == 64 && alphaByte(1, 128) == 96, "A: slot 2 constant: plate 0.5020, icons 0.7529");
  procGuide();   // B (active)
  CHECK(gOf(gs, 1) == 128 && gOf(gs, 2) == 128, "B (pr_229): the blink wrapped: both slots at g = 128 (0.5020 / 0.7529)");
  // C and D: GameTask's active block does not run: no procGuide call (main.cpp tailSkip): the words stay
  CHECK(gOf(gs, 1) == 128 && gOf(gs, 2) == 128, "C, D (pr_230, pr_231): unchanged");
  // E: endMapFunc case 1 / 2 completes: outGuideFree 0x1cfb4c, then the active tail
  outGuideFree();
  CHECK(g.state[1] == 4 && g.state[2] == 4 && g.pending[1] == 0 && g.pending[2] == 0, "outGuideFree: slots in state 3 go to state 4, the pending flags clear");
  procGuide();
  CHECK(gOf(gs, 1) == 120 && gOf(gs, 2) == 120, "E (pr_232): both slots at fade 0x78: g = 120 (0.4706 / 0.7059)");
  CHECK(alphaByte(0, 120) == 60 && alphaByte(1, 120) == 90, "E: plate byte 60 (0.4706), icon byte 90 (0.7059)");

  // the seat: the host tears the HUD down and rebuilds it (no sprite pool in this fixture: initGuide's no-pool path, the slots at state 1 / fade 0); the words are carried across
  guideSnapshotTake();
  freeGuide();
  initGuide();
  gs.gameSpAnim = 4;   // hudStop zeroes the master fade, hudStart's onGameSp() ramps it from 0: the first Start frame of the rebuilt HUD reads 4
  gs.gameSpFlg = 1;
  CHECK(g.state[1] == 1 && g.fade[1] == 0, "the rebuilt guide starts at state 1, fade 0 (the cause of the port's missing / different plate records at F .. F + 13 before the carry)");
  CHECK(guideSnapshotRestore(), "the snapshot of the seat is restored once");
  CHECK(!guideSnapshotRestore(), "... and only once");
  CHECK(gs.gameSpAnim == 0x80 && gs.gameSpFlg == 1, "the HUD's master fade is carried across the seat: gameSpAnim 0x80 (the original never resets it in a retry), not the rebuilt HUD's 4");
  CHECK(g.state[1] == 4 && g.state[2] == 4 && g.fade[1] == 120 && g.fade[2] == 120, "restored: both slots in state 4 at fade 120");
  // F: the leg start's priming inGuide(2, gtype) (variant A: pending 0) and startMapFunc(-1)'s outGuideAll, then the active tail
  inGuide(2, 38);
  outGuideAll();
  CHECK(g.state[2] == 2 && g.pending[1] == 1 && g.pending[2] == 1, "F: the priming took slot 2 back to state 2, outGuideAll marked every slot pending");
  procGuide();
  CHECK(gOf(gs, 1) == 112, "F (pr_233): slot 1 g = 112 (0.4392 / 0.6588)");
  CHECK(gOf(gs, 2) == 128, "F (pr_233): slot 2 g = 128 (0.5020 / 0.7529)");
  CHECK(alphaByte(0, 112) == 56 && alphaByte(1, 112) == 84, "F: slot 1 plate byte 56 (0.4392), icon byte 84 (0.6588)");
  for (int t = 1; t <= 13; ++t) procGuide();   // F + 1 .. F + 13: slot 1 loses 8 per tick (pr_246: 0.0314 / 0.0471 = g 8)
  CHECK(gOf(gs, 1) == 8 && alphaByte(0, 8) == 4 && alphaByte(1, 8) == 6, "F + 13 (pr_246): slot 1 g = 8 (plate 0.0314, icon 0.0471)");
  procGuide();
  CHECK(gOf(gs, 1) == 0, "F + 14: slot 1 is gone (alpha 0)");
  CHECK(gOf(gs, 2) == 128, "slot 2 stays constant through the retry intro (pr_248 .. pr_260: 0.5020 / 0.7529)");

  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILURES");
  return failures == 0 ? 0 : 1;
}
