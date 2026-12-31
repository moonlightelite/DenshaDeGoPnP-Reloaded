// tests/gfx_l6_wiring_test.cpp — the L6 integration wiring locks:
//
//  1. The production no-ops forward to the byte-exact bodies with the
//     original's argument sources (verified against the dgf callsites):
//       - DispStationInt()  -> gfx::dispStationInt (state block, slot table,
//         the gameSpMan fetch handle [0x6d4b94]).
//       - procDispConductor() -> gfx::procDispConductor (the condUi block,
//         the menu key, the count 8, the select table, the palettes, the
//         screen-out pointer).
//  2. The menu-boot phase drives the leaf chain: menuLeavesFrame() binds the
//     six landed leaves and runs the 17-slot proc chain once per menu frame
//     (the production caller is the live frame loop's menu phase,
//     main.cpp, which calls dgf::menuLeavesFrame(state)).
//
// The byte-exact bodies themselves are locked by their own tests
// (gfx_station_int_test, the conductor_ui tests, the *_menu tests); this file
// only locks the WIRING — that the no-ops call the bodies and pass the right
// args, and that the chain is actually driven per frame.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "video/movie_menu.h"  // video:: outMovieMenu etc. (native_ports forwarders, pulled via menu_task.h)
#include "gamelogic/menu.h"
#include "graphics/station_int.h"
#include "graphics/conductor_ui.h"
#include "graphics/menu_task.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

// ── Fake seams (plain function pointers — the seams are non-capturing) ─────
static int   nFetch = 0, nDraw = 0, nRect = 0, nTeardown = 0;
static uint32_t fetchHandles[8];
static gfx::StationSpriteDesc lastDesc;

static void* FakeFetch(uint32_t h) {
    if (nFetch < 8) fetchHandles[nFetch] = h;
    ++nFetch;
    return nullptr;
}
static void FakeDraw(uint32_t, void*, const void* d) {
    lastDesc = *static_cast<const gfx::StationSpriteDesc*>(d);
    ++nDraw;
}
static void FakeRect(uint32_t, uint32_t, const void*) { ++nRect; }
static void FakeTeardown() { ++nTeardown; }

static void ResetCounters() { nFetch = nDraw = nRect = nTeardown = 0; }

int main() {
    static GameState gs;
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;

    // ── 1. DispStationInt no-op -> gfx::dispStationInt ─────────────────────
    // state=2 is the draw path (pool colour 0x80646464 -> fetch + draw -> the
    // rect passes). The fetch handle MUST be gameSpMan (the original reads
    // [0x6d4b94] directly); the body runs with st.state = s->stIntDispMode.
    {
        ResetCounters();
        gfx::s_stationFetch = FakeFetch;
        gfx::s_stationDraw = FakeDraw;
        gfx::s_stationRect = FakeRect;

        gs.stIntDispMode = 2;                        // the draw path
        gs.gameSpMan = reinterpret_cast<void*>(0x0DEADBEEu);
        const int modeBefore = gs.stIntDispMode;
        DispStationInt();

        Check(nFetch == 1, "DispStationInt: the body's fetch seam ran (no-op forwards to the body)");
        Check(fetchHandles[0] == 0x0DEADBEEu,
              "DispStationInt: the fetch handle == gameSpMan (the 0x6d4b94 source)");
        Check(nDraw == 1, "DispStationInt: the body's draw seam ran");
        Check(lastDesc.color[0] == 0x80646464u,
              "DispStationInt: the draw used the state-2 pool colour (st.state = s->stIntDispMode)");
        Check(lastDesc.f04 == 0x28u, "DispStationInt: the draw f04 = 0x28 (the body's draw path)");
        Check(nRect >= 2, "DispStationInt: the rect passes ran (the state-2 tail -> stationWalk)");
        Check(gs.stIntDispMode == modeBefore,
              "DispStationInt: state 2 persists (no 1->2->0 transition from state 2)");
        gfx::s_stationFetch = nullptr;
        gfx::s_stationDraw = nullptr;
        gfx::s_stationRect = nullptr;
    }

    // ── 2. procDispConductor no-op -> gfx::procDispConductor ───────────────
    // state=6 (the teardown): counter 0x1d -> +1 = 0x1e -> the teardown seam
    // runs + the state clears to 0. Proves the no-op feeds s->condUi (arg #1)
    // to the body and the body's state transition persists back.
    {
        ResetCounters();
        gfx::s_condTeardown = FakeTeardown;
        gs.condUi.state = 6;
        gs.condUi.counter = 0x1d;
        procDispConductor();
        Check(nTeardown == 1,
              "procDispConductor: the body's teardown seam ran (no-op forwards to the body)");
        Check(gs.condUi.state == 0,
              "procDispConductor: the body's state-6 -> 0 transition persisted to s->condUi");
        Check(gs.condUi.counter == 0x1e,
              "procDispConductor: the body's counter reached 0x1e (the teardown threshold)");
        gfx::s_condTeardown = nullptr;
    }

    // ── 2b. procDispConductor no-op is inert when the conductor is idle ────
    // state 0 -> the no-op's gate (state != 0) skips the body entirely.
    {
        ResetCounters();
        gfx::s_condTeardown = FakeTeardown;
        gs.condUi.state = 0;
        gs.condUi.counter = 0x1d;
        procDispConductor();
        Check(nTeardown == 0,
              "procDispConductor: idle (state 0) skips the body (the no-op's gate)");
        Check(gs.condUi.counter == 0x1d,
              "procDispConductor: idle leaves the block untouched");
        gfx::s_condTeardown = nullptr;
    }

    // ── 3. The menu-boot phase drives the leaf chain ───────────────────────
    // menuLeavesFrame binds the six landed leaves (Credit/LoadPut/Replay/
    // Intro/Photo/Model) and runs the 17-slot proc chain. The leaves
    // self-gate (each early-returns on the zeroed session), so this is inert
    // until a leaf's state is armed — but the chain still runs the slots
    // (the calls counters advance), which is what the live frame loop relies
    {
        auto& slots = menuProcSlots();
        // The first frame drives menuLeafBind (the one-time slot binding)
        // AND runs the chain.
        menuLeavesFrame(gs);

        // The six landed leaves are bound by menuLeafBind (idempotent).
        Check(slots[MP_Credit].fn != nullptr, "menuLeavesFrame: the Credit leaf is bound");
        Check(slots[MP_LoadPut].fn != nullptr, "menuLeavesFrame: the LoadPut leaf is bound");
        Check(slots[MP_Replay].fn != nullptr, "menuLeavesFrame: the Replay leaf is bound");
        Check(slots[MP_Intro].fn != nullptr, "menuLeavesFrame: the Intro leaf is bound");
        Check(slots[MP_Photo].fn != nullptr, "menuLeavesFrame: the Photo leaf is bound");
        Check(slots[MP_Model].fn != nullptr, "menuLeavesFrame: the Model leaf is bound");
        // The not-yet-ported family members stay unbound (skipped by the chain).
        Check(slots[MP_Saveload].fn == nullptr, "menuLeavesFrame: the unported Saveload slot stays unbound");
        Check(slots[MP_Movie].fn == nullptr, "menuLeavesFrame: the unported Movie slot stays unbound");

        const int creditBefore = slots[MP_Credit].calls;
        const int modelBefore = slots[MP_Model].calls;
        const int movieBefore = slots[MP_Movie].calls;
        menuLeavesFrame(gs);
        Check(slots[MP_Credit].calls == creditBefore + 1,
              "menuLeavesFrame: the bound Credit leaf ran once this frame");
        Check(slots[MP_Model].calls == modelBefore + 1,
              "menuLeavesFrame: the bound Model leaf ran once this frame");
        Check(slots[MP_Movie].calls == movieBefore,
              "menuLeavesFrame: the unbound Movie slot is skipped (no call)");

        // The leaves self-gated: the zeroed session leaves their states idle
        // (procCredit gates on gs.creditput, the others on their state==0).
        Check(gs.creditput == 0,
              "menuLeavesFrame: the Credit leaf self-gated (gs.creditput == 0)");
    }

    // ── 4. null-session guards: the no-ops return early, no crash ──────────
    nativeGameSession() = nullptr;
    DispStationInt();
    procDispConductor();
    nativeGameSession() = &gs;
    Check(true, "null session: the wired no-ops return early without crashing");

    if (g_fails == 0) std::printf("gfx_l6_wiring_test: %d checks passed\n", g_checks);
    else std::printf("gfx_l6_wiring_test: %d/%d checks FAILED\n", g_fails, g_checks);
    return g_fails == 0 ? 0 : 1;
}
