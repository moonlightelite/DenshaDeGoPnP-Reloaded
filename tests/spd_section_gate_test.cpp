// Locks the section gate of the speed-limit announce (event_system.h evControlSpeedLimit -> atsTriggerSectionOk): controlSpeedLimit 0x1be2a8 asks checkTriggerPass 0x1bb5bc, which with the
// next station a STOP only fires an event once _NowSection has reached the event's section (forward: section <= the station the cab stands at). Measured on the original's Chuo 13 first
// stop (capture hrfc13, ATC limit 55 posted, a 50 km/h limit event just behind the stop): no announce row, a steady limit plate and a single limit fan during the whole result; the port
// announced the limit at the stop (the 予告 row, a second fan, a blinking plate) because it fired every event within the 300 m look-ahead.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/event_system.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// One announce attempt: a single limit event (selector 0x39 = 25 km/h) 250 m ahead, inside the 300 m look-ahead, of section `section`; the cab stands at the station id 0, the next station
// (id 1) is a stop (`nextIsPass` false) or a pass. Returns the announced next limit (0 = nothing announced).
static float announce(GameState& gs, int section, bool nextIsPass) {
  gs.evt = EventState{};
  evtsys::EventTag a, end;
  std::memset(&a, 0, sizeof a);
  std::memset(&end, 0, sizeof end);
  a.type = 0x39; a.pos = 250.0f; a.sectionIndexOrUse = section;
  end.sectionIndexOrUse = -1;
  gs.evt.groups[0] = {a, end};
  gs.evt.groupCount[0] = 1;
  gs.evt.cursor[0] = 0;
  gs.evt.built = true;
  gs.train.runDir = 1.0f;
  gs.evPtp = true;
  gs.evStageDir = 1;
  gs.legSeqOffset = 0;
  gs.activeStation = 0;
  gs.runStationSeqKeys = {0, 1};
  gs.runStationSeqMode = {1, nextIsPass ? 0 : 1};
  evtsys::AtsSigState& A = evtsys::atsSigState();
  A = evtsys::AtsSigState{};
  A.chainIds = {0, 1};   // the station IDs are the section numbers (trEvSetEventDist)
  A.meta.section = {section};
  A.metaValid = true;
  gs.gameCondition = 0; gs.runPos = 0.0f; gs.diaDiffTier = 0;
  gs.signalGuide.state[1] = 1;
  initCommonSpeedLim();
  evtsys::evSpdAnnCursor() = -1;
  evtsys::evControlSpeedLimit(&gs);
  return gs.limNext[0];
}

int main() {
  unsetenv("DGF_SPD_SECTION_GATE");
  static GameState gs;
  GameLoop loop(gs);   // registers nativeGameSession
  CHECK(announce(gs, 0, false) == 25.0f, "next station a stop, the event of the cab's own section (0 <= 0): announced");
  CHECK(announce(gs, 1, false) == 0.0f, "next station a stop, the event behind it (section 1 > the cab's station 0): held back, no announce");
  CHECK(announce(gs, 1, true) == 25.0f, "next station a pass: no section gate, the event is announced");
  // an event the ATS meta did not match keeps section 0 (ungated forward)
  CHECK(announce(gs, 0, false) == 25.0f, "section 0: announced again");
  evtsys::atsSigState() = evtsys::AtsSigState{};
  gs.evt = EventState{};
  initCommonSpeedLim();
  if (failures == 0) std::printf("spd_section_gate_test: all ok\n");
  return failures == 0 ? 0 : 1;
}
