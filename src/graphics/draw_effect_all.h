#pragma once
// ── drawEffectAll (0x1e6394) — the L7 effects dispatcher ────────────────────
// Byte-exact from the 11-instruction body (brief drawEffectAll.md):
//   getDiaStatus() -> [+4] bg env id -> GetBgUnitenv -> the feather/focus
//   no-op pair (both bx lr dead on the ARM port) -> the DispTrainLight
//   TAIL CALL (runs on the caller's frame; the pop.w before b.w is not a
//   return). Whole behavior = DispTrainLight().
// Called per frame by GameTask (0x1e7444) and playDemo — the host loop's
// order is DispFallRain -> drawEffectAll, after the 3D pass.

#include "../gamelogic/game_loop.h"
#include "../gamelogic/native_ports.h"
#include "../render/bg_renderer.h"

namespace dgf {

inline void drawEffectAll(GameState& s) {
    // getDiaStatus()->+4 -> GetBgUnitenv: the env slot read is architecturally
    // visible (the clean-room GetBgUnitenv resolves bgunity/slots), the two
    // ScreenEffect consumes are dead (values discarded).
    (void)GetBgUnitenv(s.diaStatusBgEnvId);
    ScreenEffectDispBufferFeather();   // dead on ARM (bx lr) — 0-arg stub
    ScreenEffectFocusDepth();          // dead on ARM (bx lr) — 0-arg stub
    DispTrainLight();   // the tail call
}

}  // namespace dgf
