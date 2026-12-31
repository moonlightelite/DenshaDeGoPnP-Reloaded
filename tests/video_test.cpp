// Locks the VIDEO subsystem (moviePlay @ 0x2001f4) against behavioural spin:
// the clean-room host has no .asn/.mp4 assets, so the VideoPlayer state
// machine (sound.h) completes on the next update(). moviePlay's play loop
// advances that state machine through the AALib yield seam (engine::s_alYield,
// the re-abstracted ALYield_ @ 0x733458). Without a bound yield a valid movie
// ID spins forever, so this test:
//   1. proves the VideoPlayer state machine transitions playing -> complete
//      on update() (the only such transition).
//   2. proves moviePlay exits on normal completion: the bound yield advances
//      the player to complete, then IsPlayVideo()==0 breaks the loop, then
//      StopVideo/DestroyVideo reset the player (so it is idle, not playing,
//      and not complete — destroyed).
//   3. proves moviePlay exits on the skip-key path: mninkey[0] & 0x820 (the
//      START/SELECT skip key) breaks the loop on the first iteration, so the
//      player never reaches the second IsPlayVideo check.
//
// The bound yield counts its own calls (yieldCalls) so the skip path (1 call:
// break before the second iteration) is distinguishable from normal
// completion (the player is destroyed after the loop). Every constant matches
// src/video/movie.h + src/sound/sound.h.
#include <cstdint>
#include <cstdio>
#include "video/movie.h"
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

// The bound AALib yield (the clean-room's re-abstracted ALYield_ @ 0x733458):
// advances the VideoPlayer state machine (the only transition playing->complete
// is VideoPlayer::update). Counts its own calls so the test can distinguish
// the skip path (1 call) from normal completion (1 call, then destroyed).
static int yieldCalls = 0;
static void boundYield(int flag) {
  (void)flag;
  ++yieldCalls;
  video::demoPlayer().update();
}

int main() {
  GameState g;
  nativeGameSession() = &g;
  g.mninkey[0] = 0;
  g.save.options.bgmVolume = 0x3fff;  // getBgmVolume — gain numerator scale
  g.soundFadeTarget = 0;              // IntStop sets this to 0x3fff

  // 1. VideoPlayer state machine: idle -> playing -> complete on update().
  {
    VideoPlayer p;
    p.create();
    CHECK(!p.isPlaying() && !p.isComplete(), "fresh player idle");
    p.start();
    CHECK(p.isPlaying() && !p.isComplete(), "started player playing, not complete");
    p.update();  // the only playing -> complete transition
    CHECK(!p.isPlaying() && p.isComplete(), "update() -> complete");
  }

  // 2. moviePlay normal completion: bound yield advances the player to
  //    complete, IsPlayVideo()==0 breaks the loop, Stop/Destroy reset it.
  {
    yieldCalls = 0;
    g.mninkey[0] = 0;  // no skip key
    engine::s_alYield = boundYield;
    video::moviePlay(0xd67);  // entry 0 (East_OP_Take2_1280.mp4, valid name)
    CHECK(yieldCalls == 1,
          "normal completion: exactly one yield advanced the player to complete");
    CHECK(!video::demoPlayer().isPlaying(),
          "normal completion: playback stopped");
    CHECK(!video::demoPlayer().isComplete(),
          "normal completion: player destroyed (idle, not complete)");
    CHECK(g.soundFadeTarget == 0x3fff, "IntStop set the master-volume target");
  }

  // 3. moviePlay skip exit: the skip key (0x820) breaks the loop on the first
  //    iteration (before the second IsPlayVideo check), so the player is
  //    destroyed after exactly one yield.
  {
    yieldCalls = 0;
    g.mninkey[0] = 0x820;  // START/SELECT skip key
    engine::s_alYield = boundYield;
    video::moviePlay(0xd67);
    CHECK(yieldCalls == 1,
          "skip exit: one yield then the skip key broke the loop");
    CHECK(!video::demoPlayer().isPlaying(), "skip exit: playback stopped");
    CHECK(!video::demoPlayer().isComplete(), "skip exit: player destroyed");
  }

  engine::s_alYield = nullptr;  // reset the seam

  if (failures == 0) {
    std::printf("PASS: all video tests passed\n");
    return 0;
  }
  std::printf("FAIL: %d failure(s)\n", failures);
  return 1;
}
