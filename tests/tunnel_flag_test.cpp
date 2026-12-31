// tunnel_flag_test.cpp - the tunnel flag (setTunnelFlg 0x1b919d, GameState::inTunnel) is set by the sound-group handler of the selectors 0xb4 / 0xb5 (setSideWindSE 0x1bbdd8, Ghidra and Binary
// Ninja read `setTunnelFlg(1)` there and in setFrontSectionSE 0x1bbe60) and cleared by controlRoofEvent 0x1bba94 at 0xb7. Coverage census 2026-11-12: the port never set it, so the Chuo map's
// 8 dark tunnels (0xb5 entries) ran without tunnel resistance and the natural-drive replay of the Chuo 23 hold drifted 128 m from the original's position.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gamelogic/game_loop.h"
#include "gamelogic/event_system.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

int main() {
    GameState st;
    nativeGameSession() = &st;
    evtsys::EventTag tag{};
    st.inTunnel = 0;
    tag.type = 0x8b;   // a side-wind level: no tunnel
    evtsys::setSideWindSE(&tag);
    CHECK(st.inTunnel == 0, "selector 0x8b (a side-wind level) does not set the tunnel flag");
    tag.type = 0xb5;
    evtsys::setSideWindSE(&tag);
    CHECK(st.inTunnel == 1, "selector 0xb5 sets the tunnel flag (setSideWindSE 0x1bbdd8: setTunnelFlg(1))");
    CHECK(gameseNeeds().i(ln::kSideWindR) == 4 && gameseNeeds().i(ln::kSideWindL) == 4, "and the side-wind levels 4 / 4");
    st.inTunnel = 0;
    tag.type = 0xb4;
    evtsys::setSideWindSE(&tag);
    CHECK(st.inTunnel == 1 && gameseNeeds().i(ln::kSideWindR) == 5, "selector 0xb4 sets it too (levels 5 / 5)");
    CHECK(setTunnelFlg(0) == 0 && st.inTunnel == 0, "setTunnelFlg(0) (controlRoofEvent's exit) clears it");

    // A non-stop station pass re-primes the sound and the roof band (eventPassLine 0x1be958 -> changeStation(1) -> initMapStationNext 0x1e7660 -> setEventFuncTblPos 0x1bb72c). Chuo 23 at
    // 6 358.8 m: the nearest 0xb5 behind the pass (a tunnel that ended 230 m before, its 0xb7 is in the roof list, not in the sound list) sets the flag; the roof band's backward scan
    // finds the 0xb6 canopy entry behind the pass and leaves it, then the 0xb7 at 6 373.6 m clears it. Passing behind the 0xb7 clears it at once.
    {
        auto tagAt = [](int type, float pos) {
            evtsys::EventTag t;
            std::memset(static_cast<void*>(&t), 0, sizeof t);
            t.type = type; t.pos = pos; t.sectionIndexOrUse = 0; t.eventDispatchClass = -1; t.eventDispatchId = -1;
            return t;
        };
        evtsys::EventTag end;
        std::memset(static_cast<void*>(&end), 0, sizeof end);
        end.sectionIndexOrUse = -1;
        for (int variant = 0; variant < 3; ++variant) {
            GameState gs2;
            nativeGameSession() = &gs2;
            gs2.evt = EventState{};
            gs2.evt.groups[1] = {tagAt(0xb5, 100.0f), end};
            gs2.evt.groups[2] = {tagAt(0xb6, 300.0f), tagAt(0xb7, 320.0f), end};
            gs2.evt.groupCount[1] = 1;
            gs2.evt.groupCount[2] = 2;
            gs2.evt.cursor[1] = gs2.evt.backCursor[1] = 1;       // the 0xb5 is behind the pass
            gs2.evt.cursor[2] = gs2.evt.backCursor[2] = variant == 0 ? 1 : (variant == 1 ? 2 : 0);   // after the 0xb6 / after the 0xb7 / before the 0xb6
            gs2.evt.monotoneCursor = true;
            gs2.evt.built = true;
            gs2.evFrameOn = true;
            gs2.train.runDir = 1.0f;
            gs2.inTunnel = 0;
            evtsys::passStationPrime(&gs2);
            if (variant == 0) {
                CHECK(gs2.inTunnel == 1, "pass inside the canopy behind a 0xb5 entry: the sound prime sets the flag, the roof scan (0xb6 behind) leaves it");
                CHECK(gs2.evt.roofTop == 1, "and the roof cursor rests on the 0xb7 exit ahead");
            } else if (variant == 1) {
                CHECK(gs2.inTunnel == 0, "pass behind the 0xb7: the roof scan clears the flag");
                CHECK(gs2.evt.roofTop == -1, "and no roof tag is ahead");
            } else {
                CHECK(gs2.inTunnel == 0, "pass before the 0xb6 canopy (no roof tag behind): the roof scan clears the flag");
                CHECK(gs2.evt.roofTop == 0, "and the roof cursor rests on the 0xb6 ahead");
            }
        }
        nativeGameSession() = &st;
    }
    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
