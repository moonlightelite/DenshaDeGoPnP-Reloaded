// end_hold.h - the hand-over frames of endMapFunc 0x1e7adc case 2 (the game-over Continue, "Yes") and case 1 (the pause menu's "back to the start station"): changeStation(0, N) then
// setGameStatusRetry ... setMainMapMode(0).
//
// The original's nrc2 timeline (hl3 2026-11-14, local/research/hud_leftovers2_2026-11-14.md: L 7710 .. 7715, timeline.csv + rand.log):
//   row 7710  mmm 8  fadeOutMapFunc's last frame: setMainMapMode(4) (draws)
//   row 7711  mmm 4  B  endMapFunc(-1) 0x1e7adc: clearCameraLib, return 0                          one libc draw (_addviewcant): an active frame
//   row 7712  mmm 4  C  endMapFunc(0) waiting                                                      no draw: mainMap() == 0, GameTask 0x1e718c jumps to ttDelayTask(1)
//   row 7713  mmm 4  D  endMapFunc(0) waiting                                                      no draw
//   row 7714  mmm 0  E  setMainMapMode(0) ran in D, initMapFunc 0x1e76c0 -> setMainMapMode(1)       one draw (active)
//   row 7715  mmm 1  F  the retry's first intro tick (sMode 0, sCnt 0, GameCondition 0x104)        one draw
// The pause menu's "back to the start station" (endmode 1: the same changeStation call) has the same rows: hold hl3pb (original, unpatched shim, Yamanote 01), timeline L 7352 .. 7356: mmm 4 x 3, mmm 0, the first intro row.
// The same B / C / D / E / F pattern as the station-result walk's hand-over (station_result.h walkFrameIsActive). The port's End mode counts its frames 1 = B .. 4 = E and makes the seat (the
// host's startDiagramRun: the Start mode's leg init) at the end of E, so that its next frame is F.
#pragma once

namespace dgf {
namespace endhold {

inline constexpr int kSeatFrame = 4;   // E: the frame whose end makes the seat

// The End mode's active-frame result of frame `frame` (1-based): B and E are active (GameViewProc runs: one _addviewcant getRand draw), C and D are not.
// `paused` = the pause menu's "back to the start station" (endmode 1, GameCondition 3): the original's hold hl3pb (the same rows: mmm 4 at L 7352 .. 7354, mmm 0 at 7355, the first intro row 7356)
// has NO libc draw on any of them (rand.log rows 7348 .. 7355 are empty, the first draw is the first intro tick's), so no frame of that path takes the _addviewcant draw.
inline int activeResult(int frame, bool paused = false) { return (!paused && (frame == 1 || frame == kSeatFrame)) ? 1 : 0; }

// Whether frame `frame` (1-based) is one of the two WAITING frames C and D: GameTask 0x1e718c's active block (ttTrainGo .. GameViewProc .. RendMap .. DispFallRain .. drawEffectAll .. procGameSp ..
// procSprMove / procSprAttach / procSprShade) does not run on them, only ttDelayTask(1) (hl4, 2026-11-14: the guide plates of the original's frames at hold hl3rt2 pr_229 .. pr_233 keep the blink
// phase of B through C and D and step once at E; the rows' libc draws agree). The same on the pause restart (hold hl3pb pb_150 .. pb_154: the plates freeze for C and D, step at E).
inline bool waitFrame(int frame) { return frame == 2 || frame == 3; }

// Whether the seat (the host's outcome handling) is due at the end of frame `frame`.
inline bool seatDue(int frame) { return frame >= kSeatFrame; }

}  // namespace endhold
}  // namespace dgf
