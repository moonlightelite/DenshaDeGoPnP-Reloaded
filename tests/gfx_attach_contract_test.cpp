// tests/gfx_attach_contract_test.cpp — the attach group/slot contract locks:
// entrySprAttachID allocates a GROUP of `count` sub-entries; setSprAttach
// claims the slots with FULL host pointers (no truncation); procSprAttach
// applies the base+delta positions to the objects; the reset/cancel paths.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/sprite_system.h"

#include <cstdio>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf;
using namespace dgf::gfx;

int main() {
    static GameState gs;
    nativeGameSession() = &gs;

    // ---- The setup: the pool of 4 groups. ----
    initSprAttach(4, 0x10);
    Check(gs.sprattachPool != nullptr, "the pool allocated");

    // The fake sprite objects (the widened records with the +0x18/+0x1c
    // position words procSprAttach writes).
    static uint32_t objA[32] = {};
    static uint32_t objB[32] = {};
    static uint32_t objC[32] = {};

    // ---- The group allocation: 3 slots (the conductor's shape). ----
    void* attach = entrySprAttachID(-1, 0x120, 0x110, 3);
    Check(attach != nullptr, "the group allocated");
    auto* g = static_cast<SprAttachGroup*>(attach);
    Check(g->base_x == 0x120 && g->base_y == 0x110, "the group base set");
    Check(g->count == 3, "the group capacity = 3");
    Check(g->sub_ptr != nullptr, "the sub array allocated");

    // ---- The slot claims: the FULL pointers round-trip. ----
    Check(setSprAttach(attach, 0, objA, -0x30, -0xf) == 0, "the slot 0 claim");
    Check(setSprAttach(attach, 1, objB, -0x40, -0xf) == 1, "the slot 1 claim");
    Check(setSprAttach(attach, 2, objC, -0x2c, -0xd) == 2, "the slot 2 claim");
    // The double-claim rejected.
    Check(setSprAttach(attach, 0, objA, 1, 1) == -1, "the double-claim rejected");
    // The out-of-range rejected.
    Check(setSprAttach(attach, 3, objA, 0, 0) == -1, "the out-of-range rejected");

    // The pointer fidelity: the 64-bit host address survives (the
    // truncation hazard this unit fixes).
    auto* subs = static_cast<SprAttachSub*>(g->sub_ptr);
    Check(subs[0].obj == objA, "the slot 0 obj = the full pointer");
    Check(subs[1].obj == objB, "the slot 1 obj = the full pointer");
    Check(subs[2].obj == objC, "the slot 2 obj = the full pointer");

    // ---- procSprAttach: the base+delta applied to the objects. ----
    procSprAttach();
    Check(objA[0x18 / 4] == (uint32_t)(0x120 - 0x30), "the objA +0x18 = base+dx");
    Check(objA[0x1c / 4] == (uint32_t)(0x110 - 0x0f), "the objA +0x1c = base+dy");
    Check(objB[0x18 / 4] == (uint32_t)(0x120 - 0x40), "the objB +0x18");
    Check(objC[0x18 / 4] == (uint32_t)(0x120 - 0x2c), "the objC +0x18");

    // ---- The second group + the pool isolation. ----
    void* attach2 = entrySprAttachID(-1, 1, 2, 2);
    Check(attach2 != nullptr && attach2 != attach, "the second group distinct");
    Check(setSprAttach(attach2, 0, objA, 5, 6) == 0, "the second group's slot claim");
    Check(g->count == 3, "the first group untouched");

    // ---- The reset: the slot cleared, re-claimable. ----
    resetSprAttach(attach2, 0);
    Check(setSprAttach(attach2, 0, objB, 7, 8) == 0, "the reset slot re-claimed");

    nativeGameSession() = nullptr;
    std::printf("gfx_attach_contract_test: %d checks, %d failures\n",
                g_checks, g_fails);
    return g_fails != 0;
}
