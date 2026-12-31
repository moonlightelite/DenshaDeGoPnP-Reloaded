// mmenu.h lock tests — the MMenu family core (0x219144..0x219bb0).
// Locks: GetCurMenuWork identity, Open's descriptor copy + the oneopen gate +
// the state_fn seed (0x218db1), Close's gate + the 0xffff fields + the
// 0x218f15 swap, Init's seed (0x21921d), Main's key-repeat law + the
// state-fn dispatch, and __MM_menuopen's transition (the five writes + the
// state_fn swap on callback 1; the no-op otherwise).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/mmenu.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

// The mdgroup descriptor table (menu id -> descriptor*).
static int32_t g_desc3[12] = {};
static int32_t g_desc5[12] = {};
static void* g_mdgroup[8] = {};
static int32_t g_entrytable[8] = {};

static void resetAll() {
    menuwk() = MMenuWk{};
    mmenu() = MMenuState{};
    if (auto* s = nativeGameSession()) s->mnkey[0] = 0;
    std::memset(g_desc3, 0, sizeof(g_desc3));
    std::memset(g_desc5, 0, sizeof(g_desc5));
    std::memset(g_mdgroup, 0, sizeof(g_mdgroup));
    std::memset(g_entrytable, 0, sizeof(g_entrytable));
    // The host-table registration: menuDescHost(3) populated from the
    // fixture (the item/max/val/work arrays overlap the desc words — the
    // same convention as the boot's loader).
    menuDescHost(3).itemPtr = reinterpret_cast<int16_t*>(g_desc3);
    menuDescHost(3).maxPtr = reinterpret_cast<int16_t*>(g_desc3) + 2;
    menuDescHost(3).valPtr = reinterpret_cast<int16_t*>(g_desc3) + 4;
    menuDescHost(3).work2Ptr = nullptr;
    menuDescHost(3).work3Ptr = nullptr;
    menuDescHost(3).work4Ptr = nullptr;
    // Descriptor for menu 3 (the decompile's byte map):
    // +0x1c type, +0x1e parent, +0x20 count, +0x22 sel, +0x24 visible, +0x26 view.
    g_desc3[0] = 0xA1; g_desc3[1] = 0xB2; g_desc3[2] = 0xC3; g_desc3[3] = 0xD4;
    g_desc3[4] = 0xE5; g_desc3[5] = 0xF6; g_desc3[6] = 0x07;
    g_desc3[7] = 0x1111;                                          // +0x18..1b? word 7 = byte 0x1c
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(g_desc3) + 0x1e) = 0x2222;
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(g_desc3) + 0x20) = 0x3333;
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(g_desc3) + 0x22) = 0x4444;
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(g_desc3) + 0x24) = 0x5555;
    *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(g_desc3) + 0x26) = 0x6666;
    g_desc5[0] = 0x999;
    g_mdgroup[3] = g_desc3;
    g_mdgroup[5] = g_desc5;
    mmenu().mdgroup = g_mdgroup;
    mmenu().menuEntrytable = g_entrytable;
}

int main() {
    // ── 1. GetCurMenuWork identity ────────────────────────────────────────
    Check(mmenuGetCurMenuWork() == &menuwk(), "GetCurMenuWork: the singleton");

    // ── 2. Open: the descriptor copy + the seed ───────────────────────────
    {
        resetAll();
        mmenuOpen(3);
        MMenuWk& w = menuwk();
        Check(wk16(w, WK_TYPE) == 0x1111, "open: type @+0x00 = desc+0x1c");
        Check(wk16(w, WK_PARENT) == 0x2222, "open: parent @+0x1c survives");
        Check(wk16(w, WK_COUNT) == 0x3333, "open: count @+0x14 = desc+0x20");
        Check(wk16(w, WK_SEL) == 0x4444, "open: the cursor seed (+0x16 = view+0x0a) = desc+0x22");
                Check(wk16(w, WK_SUBTYPE) == 0x6666, "open: subtype @+0x48 = desc+0x26");
        // The mirror pointer words stay zero (the builder leaves them for
        // the host table); the FUNCTIONAL pointers live in menuDescHost.
        Check(wk32(w, WK_ITEMPTR) == 0u, "open: the mirror word zeroed");
        Check(menuDescHost(3).itemPtr != nullptr &&
              menuDescHost(3).maxPtr != nullptr &&
              menuDescHost(3).valPtr != nullptr,
              "open: the host table populated");
        // The [6] slot (desc+0x18 = maxsp) lives at +0x30 (WK_MAXTBL, locked above).
        Check(wk16(w, WK_PROC) == 0x5555 && wk16(w, WK_MAINFLAG) == 1 &&
              wk16(w, WK_ROW) == 0 && wk16(w, 0x24) == 1,
              "open: the open tail");
        Check(wk32(w, WK_STATE_FN) == 0x218db1, "open: state_fn = __MM_menuopen");
        Check(mmenu().menugid == 3 && mmenu().oneopenSwitch == 1 &&
              mmenu().opcloSwitch == 1, "open: gid + the switches");
    }
    {
        // mdgroup unbound: Open is a safe no-op seed (no descriptor deref).
        resetAll();
        mmenu().mdgroup = nullptr;
        mmenuOpen(3);
        Check(mmenu().menugid == 3 && wk32(menuwk(), WK_STATE_FN) == 0,
              "open unbound mdgroup: gid set, no deref, no seed");
    }
    // ── 3. Close: the gate + the swap ─────────────────────────────────────
    {
        resetAll();
        mmenu().opcloSwitch = 1;
        mmenuClose();
        Check(wk16(menuwk(), WK_PROC) == 0 && wk32(menuwk(), WK_STATE_FN) == 0,
              "close: opclo_switch 1 gates out");
        resetAll();
        mmenu().opcloSwitch = 0;
        wk32(menuwk(), WK_STATE_FN) = 0x21921d;
        mmenuClose();
        MMenuWk& w = menuwk();
        Check(wk16(w, WK_STATE_B) == 0xffff && wk16(w, WK_FAMPROC) == 0xffff &&
              wk16(w, WK_MAINFLAG) == 1 && wk16(w, WK_PARENT) == 0 && wk16(w, WK_ROW) == 0,
              "close: the 0xffff fields + the resets");
        Check(wk16(w, WK_FIELD22) == 0, "close: field22 = the old process state (0)");
        Check(wk32(w, WK_STATE_FN) == 0x218f15, "close: state_fn = __MM_menuclose");
        Check(mmenu().opcloSwitch == 1, "close: the switch set");
        // state_fn already 0x218f15: no re-close.
        wk16(w, WK_STATE_B) = 0;
        mmenuClose();
        Check(wk16(w, WK_STATE_B) == 0, "close: the 0x218f15 guard");
    }
    // ── 4. Init: the seed without the open side effects ───────────────────
    {
        resetAll();
        mmenu().oneopenSwitch = 0;
        mmenuInit(5);
        MMenuWk& w = menuwk();
        Check(wk16(w, WK_TYPE) == 0 && wk16(w, WK_PROC) == 0 && wk16(w, WK_MAINFLAG) == 0,
              "init: no open-style writes (desc5 zeros)");
        Check(wk32(w, WK_STATE_FN) == 0x21921d, "init: state_fn = __MM_menuselready");
    }
    // ── 5. Main: the key-repeat law + the dispatch ────────────────────────
    {
        resetAll();
        Check(mmenuMain() == -1, "main: menugid -1 -> -1");
        // A key frame.
        static GameState gs{};
        nativeGameSession() = &gs;
        gs.mnkey[0] = 5;
        mmenu().menugid = 3;
        mmenuMain();
        Check(mmenu().keybuffercnt == 9 && mmenu().keyinfo == 5,
              "main: key -> buffer 9, info 5");
        // Two keyless frames: 9 -> 8 -> 7 (info stays).
        gs.mnkey[0] = 0;
        mmenuMain();
        mmenuMain();
        Check(mmenu().keybuffercnt == 7 && mmenu().keyinfo == 5,
              "main: the keyless decay 9->7");
        // Drive to zero: info clears.
        mmenu().keybuffercnt = 1;
        mmenuMain();
        Check(mmenu().keybuffercnt == 0 && mmenu().keyinfo == 0,
              "main: zero cross clears keyinfo");
    }
    // ── 6. __MM_menuopen: the transition ──────────────────────────────────
    {
        resetAll();
        mmenu().menugid = 3;
        MMenuWk& w = menuwk();
        wk16(w, WK_FAMPROC) = 7;
        wk16(w, WK_SUBTYPE) = 3;
        wk16(w, 0x14) = 0x7777;
        wk32(w, WK_STATE_FN) = 0x218db1;
        // Callback != 1: nothing.
        BindSubtypeGate(3, GATE_OPEN, []() { return 0; });
        mmMenuOpenState(w);
        Check(wk16(w, WK_MAINFLAG) == 0 && wk32(w, WK_STATE_FN) == 0x218db1,
              "menuopen: callback 0 -> no transition");
        // Callback == 1: the five writes + the swap.
        BindSubtypeGate(3, GATE_OPEN, []() { return 1; });
        mmMenuOpenState(w);
        Check(wk16(w, WK_MAINFLAG) == 1, "menuopen: the changed flag");
        Check(wk32(w, WK_STATE_FN) == 0x21921d, "menuopen: chained to __MM_menuselready");
        Check(wk16(w, WK_FIELD22) == 7, "menuopen: field22 = the old process state");
        Check(wk16(w, WK_FAMPROC) == 2, "menuopen: family proc (+0x24) = 2");
        Check(wk16(w, 0x28) == 0 && wk16(w, 0x10) == 0,
              "menuopen: field28/state_a zeroed (view+0x1c/+0x04)");
        BindSubtypeGate(3, GATE_OPEN, nullptr);
    }
    // ── 7. Main dispatches through state_fn ───────────────────────────────
    {
        resetAll();
        static GameState gs{};
        nativeGameSession() = &gs;
        mmenu().menugid = 3;
        wk32(menuwk(), WK_STATE_FN) = 0x21921d;
        static int selreadyHits = 0;
        BindMenuselready([](MMenuWk&) { ++selreadyHits; });
        mmenuMain();
        Check(selreadyHits == 1, "main: the menuselready state fn called");
        BindMenuselready(nullptr);
    }

    std::printf("mmenu_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
