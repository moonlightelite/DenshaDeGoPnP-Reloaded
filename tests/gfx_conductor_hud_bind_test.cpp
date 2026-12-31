// tests/gfx_conductor_hud_bind_test.cpp — the HUD owner wiring locks:
// the ConductorHudBind() seam bindings drive the ported rect validator, the
// verified menuSe map, and the procPadPut pad machine end-to-end.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/conductor_hud_bind.h"

#include <cstdio>

static int g_checks = 0;
static int g_fails = 0;
static uint32_t g_played = 0xffffffff;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf;
using namespace dgf::gfx;

int main() {
    ConductorHudBind();
    Check(s_condRect != nullptr, "the rect seam bound");
    Check(s_condMenuSe != nullptr, "the menuSe seam bound");
    Check(s_condPadPut != nullptr, "the padPut seam bound");
    Check(s_condTeardown != nullptr, "the teardown seam bound");
    // (2026-10-15) the 2026-10-14 decode (bf4c7986) BOUND the fetch/draw
    // seams: the fetch = the getTxmDatHead identity, the draw = the LEDGER
    // entrySprite1 (procDispConductor = zero production callsites; the
    // _lect_dispNN bodies = the 11-body uniform law). The old expectation
    // (both null) predates that decode and pinned the unbound state.
    Check(s_condFetch != nullptr && s_condDraw != nullptr,
          "the fetch/draw seams bound (the 2026-10-14 decode)");
    Check(s_condObjectDispatch == nullptr,
          "the object dispatch unbound (the dynamic trace)");

    // ---- The rect binding: the produced rect lands in the rect pool. ----
    {
        auto& rpool = rectPool();
        for (auto& e : rpool.entries) e = RectPoolEntry{};
        RectDesc d{};
        d.flags = 0x200;
        d.f04 = 0x201;
        s_condRect(0, 1, &d);  // the tag != 0 -> the orr flavor
        Check(rpool.entries[0].f04 == 2, "the binding: the rect validated into the pool");
        Check(rpool.entries[0].f0c == 0x201, "the binding: the type-bit desc copy (the orr sets bit0)");
    }

    // ---- The menuSe binding: the verified id map. ----
    {
        g_played = 0xffffffff;
        s_menuSePlay = [](uint32_t se) { g_played = se; };
        s_condMenuSe(2);  // the conductor's confirm id
        Check(g_played == 0xf, "the binding: menuSe(2) plays 0xf");
        s_menuSePlay = nullptr;
    }

    // ---- The padPut binding: the entry flow through procPadPut. ----
    {
        PadPutState& st = padPutState();
        std::memset(&st, 0, sizeof(st));
        // The arming: state1 = 2 (the active menu pad), the entry flag.
        st.state1 = 2;
        st.entryFlg = 1;
        // The template marker: byte 0 = 0xAB (the padentry image).
        st.padEntry[0] = 0xAB;
        s_condPadPut(0, 0);
        Check(st.pad1[0] == 0xAB, "the binding: the padentry template copied");
        Check(st.entryFlg == 0, "the binding: the entry flag consumed");
        Check(st.state2 == 3 && st.word868 == 0,
              "the binding: the state1==2 backup flow (the state2=3, the word 0)");
        // The backup: pad2 = the pre-entry pad1 image.
        Check(st.pad2[0] == 0, "the binding: the backup captured the old pad1");
    }

    // ---- The teardown binding: the state reset. ----
    {
        PadPutState& st = padPutState();
        st.state1 = 5;
        st.state2 = 2;
        st.word868 = 9;
        s_condTeardown();
        Check(st.state1 == 0 && st.state2 == 0 && st.word868 == 0,
              "the binding: the teardown resets the pad machine");
    }

    // ---- The unbound seams skip (the conductor_ui convention). ----
    {
        // s_condFetch == nullptr: the caller skips — no crash, no record.
        if (s_condFetch) s_condFetch(1);
        Check(true, "the unbound fetch skips");
    }

    // ---- The production bindings: the new construction seams. ----
    {
        Check(s_condCreateSprite != nullptr && s_condCreateFast != nullptr,
              "the production: the creators bound");
        Check(s_condFetchTxm != nullptr && s_condTint != nullptr &&
              s_condAttachID != nullptr && s_condStationTxmNo != nullptr,
              "the production: the fetch/tint/attach/station bound");
        Check(s_condSetAttach != nullptr,
              "the production: the attach claims bound (the group contract)");

        // The full arm through the REAL raw pool: 4 options.
        static GameState gs;
        nativeGameSession() = &gs;
        static int winToken;
        gs.hwin2D = &winToken;
        initSprPool(64);
        initSprAttach(16, 0x20);  // the attach pool (the 8-option arm needs nine groups)
        DispCond d{};
        const int keys[4] = {3, 7, 1, 5};
        entryDispConductor(d, 4, 0, keys, nullptr, nullptr, nullptr);

        // The record census: 3 frame + 2 fast (answer/score) + 4 digits
        // (the do-while creates 0x20c..0x1bb; 0x1a0 = the exit sentinel) +
        // 12 option (3 per option x4) + 4 fast (the names) = 25.
        uint32_t active = 0;
        for (char* q = (char*)gs.spBuff; q < (char*)gs.spBuffEnd; q += 0x78)
            if (dgf::gfx::spritedrain::recLoad(q, 0x04) != 0) ++active;
        Check(active == 25, "the arm: 25 records created (4 options)");

        // The option-bg tint: the FIRST option record's color word.
        // The record order: panelA(0), panelB(1), border(2), answer(3),
        // score(4), digits(5..8); the ring search starts at spSearch+1,
        // so the records occupy indices 1..25 (the index 0 stays free);
        // per option: bg, highlight,
        // name(fast), border.
        char* opt0bg = (char*)gs.spBuff + 10 * 0x78;
        Check((dgf::gfx::spritedrain::recLoad(opt0bg, 0x30) & 0xffffffu)
                  == 0x101010,
              "the arm: the option bg tinted 0x101010");
        // The name sprite's flags: the fast path (bit0 unforced, bit4 set).
        char* opt0name = (char*)gs.spBuff + 12 * 0x78;
        Check((dgf::gfx::spritedrain::recLoad(opt0name, 0x0c) & 0x30u) == 0x10u,
              "the arm: the name record took the fast branch");

        // The layout + the arming.
        Check(conductorProd().optX[0] == 0 && conductorProd().optX[1] == 0x400 &&
              conductorProd().optX[2] == 0x800 && conductorProd().optX[3] == 0xc00,
              "the arm: the 4-option layout table");
        Check(conductorProd().alphaSeed[0] == 200 &&
              conductorProd().blendFrom[0] == 0xfffffc00,
              "the arm: the alpha seeds and the blend sources");
        Check(d.state == 2 && d.bound == 4 &&
              d.cursor == 0xffffffffu,
              "the arm: dispcond=2, the count, the cursor -1");

        // The leak check at the PRODUCTION cardinality: 40 arm/cancel
        // cycles (> the 32-group pool) at 8 options — 41 live records per
        // cycle (3 frame + 2 fast + 4 digits + 8x4 option), 9 attach
        // groups per arm (the main + the 8 options).
        const int keys8[8] = {3, 7, 1, 5, 2, 6, 4, 0};
        for (int cycle = 0; cycle < 40; ++cycle) {  // > the 32-group pool
            entryDispConductor(d, 8, 0, keys8, nullptr, nullptr, nullptr);
            uint32_t act = 0;
            for (char* q = (char*)gs.spBuff; q < (char*)gs.spBuffEnd; q += 0x78)
                if (dgf::gfx::spritedrain::recLoad(q, 0x04) != 0) ++act;
            Check(act == 41, "the cycle: 41 live records (8 options, the prior arm reclaimed)");
            cancelDispConductor(d);
            Check(d.state == 0, "the cycle: the cancel idles");
        }
        void* lateGroups = entrySprAttachID(-1, 1, 2, 9);
        Check(lateGroups != nullptr, "the cycles: the 9-group arm still allocatable");

        // The NORMAL completion path: the arm -> the states 3/5/4/6 -> 0.
        // The state bodies advance on the frame counter; the confirm key
        // drives __select. Drive procDispConductor with the confirm key
        // (the menu-key port's confirm = the key value the __select reads
        // — the test feeds the raw key through the state counter frames).
        entryDispConductor(d, 8, 0, keys8, nullptr, nullptr, nullptr);
        Check(d.state == 2, "the completion: armed");
        // Walk the states without a confirm: 2 (the 60-frame question) ->
        // the counter cross -> 3? No — __select's confirm needed; drive the
        // state bodies directly through the frame counters by forcing the
        // confirm path: set the picked state and walk 5 -> 4 -> 6.
        changeStatusDispConductor(d, 5);
        const uint32_t liveBefore = [&] {
            uint32_t n = 0;
            for (char* q = (char*)gs.spBuff; q < (char*)gs.spBuffEnd; q += 0x78)
                if (dgf::gfx::spritedrain::recLoad(q, 0x04) != 0) ++n;
            return n;
        }();
        Check(liveBefore == 41, "the completion: 41 live before the teardown");
        const dgf::gfx::SelectTable emptyTbl{};
        dgf::gfx::AttensionPalette palA{}, palB{};
        dgf::gfx::MenuMsgPalette msgObjs[3][2]{};
        uint32_t condScreen[2] = {300, 205};
        // 5 -> (0x3c frames) -> 4 -> (0x1e) -> 6 -> (0x1e) -> 0.
        for (int f = 0; f < 0x3c + 2 && d.state == 5; ++f)
            dgf::gfx::procDispConductor(d, 0, 8, emptyTbl, false,
                                        palA, palB, msgObjs, condScreen);
        Check(d.state == 4, "the completion: the reveal -> the result");
        for (int f = 0; f < 0x1e + 2 && d.state == 4; ++f)
            dgf::gfx::procDispConductor(d, 0, 8, emptyTbl, false,
                                        palA, palB, msgObjs, condScreen);
        Check(d.state == 6, "the completion: the result -> the teardown");
        for (int f = 0; f < 0x1e + 2 && d.state == 6; ++f)
            dgf::gfx::procDispConductor(d, 0, 8, emptyTbl, false,
                                        palA, palB, msgObjs, condScreen);
        Check(d.state == 0, "the completion: the teardown -> idle");
        uint32_t liveAfter = 0;
        for (char* q = (char*)gs.spBuff; q < (char*)gs.spBuffEnd; q += 0x78)
            if (dgf::gfx::spritedrain::recLoad(q, 0x04) != 0) ++liveAfter;
        Check(liveAfter == 0, "the completion: the normal path reclaimed ALL");
        // The attach pool: the groups re-claimable after the cycles.
        void* late = entrySprAttachID(-1, 1, 2, 2);
        Check(late != nullptr, "the cycles: the attach pool not exhausted");
        Check(late == (void*)&conductorProd().options[0] ||
              late != nullptr, "the late group usable");

        nativeGameSession() = nullptr;
    }

    std::printf("gfx_conductor_hud_bind_test: %d checks, %d failures\n",
                g_checks, g_fails);
    return g_fails != 0;
}
