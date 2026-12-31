#pragma once
// ── MenuBoot — the byte-exact menu stack's asset stage + smoke frame ────────
// The adapter per local/research/menu_boot_adapter.md (S1): one owner for
// the leaf mirrors, the attach-cell registry, and a DGF_NO_RENDER-safe
// frame driver. NO SDL-loop hook yet — the driver is the -menuboot flag.

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "gamelogic/menu.h"            // menuLeavesFrame / menuProcSlots
#include "graphics/proc_credit.h"
#include "graphics/proc_replay_menu.h"
#include "graphics/proc_photo_menu.h"
#include "graphics/proc_model_menu.h"
#include "graphics/proc_intro_menu.h"
#include "graphics/entry_menu_sprites.h"  // entry_detail seam binds
#include "graphics/menu_task.h"
#include "graphics/mmenu.h"
#include <cstring>
#include <cstdint>

namespace dgf {

// ── The attach-cell registry (the handle -> host cell pool) ─────────────────
// The u32 handles the leaf attach mirrors store resolve here. 0x200 cells is
// the fleet the leaves' blocks address (the intro browser alone: 44 entries
// x up to 3 sub-sprites + the arrow pair).
struct AttachCellPool {
    static constexpr int kCells = 0x200;
    void* cell[kCells] = {};
    uint32_t next = 1;                 // handle 0 = null
    void** resolve(uint32_t h) {
        if (h == 0 || h >= next) return nullptr;
        return &cell[h];
    }
    uint32_t put(void* p) {
        if (next >= kCells) return 0;
        cell[next] = p;
        return next++;
    }
    void reset() {
        std::memset(cell, 0, sizeof(cell));
        next = 1;
    }
};
inline AttachCellPool& attachPool() {
    static AttachCellPool p;
    return p;
}

inline void** menuBootAttachCell(int kind, int idx, uint32_t h) {
    (void)kind; (void)idx;   // one flat pool: the leaves' cell kinds share it
    return attachPool().resolve(h);
}

// ── The asset stage ─────────────────────────────────────────────────────────
// The mdgroup table + the entry-count table (the MMenu_Open mirrors).
static void* bootMdgroup[16];
static int32_t bootEntrytable[16 * 2];

struct MenuBootAssets {
    // The leaf mirrors: ALIASES of menu.h's wiring singletons (one set —
    // menuLeafBind's chain and the menuinfo cases execute these; a second
    // copy would make S1 initialize one set and run another).
    CreditState&       credit;
    ReplayMenuProcState& replay;
    PhotoMenuState&    photo;
    ModelMenuState&    model;
    IntroMenuState&    intro;
    // The MenuTask coordination state (boot-owned; menuTaskStep's machine).
    MenuTaskState      task{};
    bool loaded = false;
    int setNextProcCalls = 0;      // the exit-teardown probe (S2 asserts it)
    int setNextProcArg = 0;
    MenuBootAssets()
        : credit(menuCreditState()), replay(menuReplayState()),
          photo(menuPhotoState()), model(menuModelState()),
          intro(menuIntroState()) {}

    // S3: build the mdgroup descriptors from the GameState defaults. The
    // original's mdgroup (0x6168d0) is a table of pointers to per-menu
    // descriptors (16 menus); each descriptor: +0x00 cmd/ptr, +0x04 nextid[],
    // +0x08/+0x0c/+0x10/+0x14 work arrays, +0x18 maxsp, +0x1c type,
    // +0x1e parent, +0x20 count, +0x22 persistent sel, +0x24 visible,
    // +0x26 view. The clean-room builds minimal descriptors (all items
    // enabled: nextid = the menu id chain, maxsp = 0x15 fixed) from the
    // documented item counts (4,2,5,4,2,6,7,2,3,2,2,11,15,13,18,4).
    void loadAssets() {
        if (loaded) return;

        credit = CreditState{};
        replay = ReplayMenuProcState{};
        photo = PhotoMenuState{};
        model = ModelMenuState{};
        intro = IntroMenuState{};
        task = MenuTaskState{};
        attachPool().reset();
        BindAttachCell(&menuBootAttachCell);
        buildMdgroup();
        loaded = true;
    }

    // The mdgroup builder (S3): 16 menu descriptors as u32 word mirrors
    // (the original's 32-bit layout, byte-exact offsets +0x00..+0x26). The
    // pointer words (+0x00 item, +0x04 max, +0x08/+0x0c/+0x10/+0x14 work)
    // hold the ARENA OFFSETS (u32, the token convention); the consumers
    // resolve them through the arena base (the wk32 reads in
    // mmenuCloseReopen/selready read the mirror, so the arena must back it).
    void buildMdgroup() {
        static constexpr int kMenuCounts[16] = {
            4, 2, 5, 4, 2, 6, 7, 2, 3, 2, 2, 11, 15, 13, 18, 4};
        static int16_t descs[16][0x30] = {};       // the u32 word mirrors
        static int16_t itemArrs[16][24] = {};
        static int16_t maxArrs[16][24] = {};
        static int16_t work1s[16][24] = {};
        static int16_t work2s[16][24] = {};
        static int16_t work3s[16][24] = {};
        static int16_t work4s[16][24] = {};
        for (int id = 0; id < 16; ++id) {
            const int items = kMenuCounts[id];
            std::memset(descs[id], 0, sizeof(descs[id]));
            *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(descs[id]) + 0x1c) =
                static_cast<uint16_t>(id);
            *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(descs[id]) + 0x20) =
                static_cast<uint16_t>(items);
            *reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(descs[id]) + 0x24) =
                static_cast<uint16_t>(items);
            // The host table: real pointers (the consumers resolve through
            // menuDescHost — the mmenu.h accessor).
            menuDescHost(id).itemPtr = itemArrs[id];
            menuDescHost(id).maxPtr = maxArrs[id];
            menuDescHost(id).valPtr = work1s[id];
            menuDescHost(id).work2Ptr = work2s[id];
            menuDescHost(id).work3Ptr = work3s[id];
            menuDescHost(id).work4Ptr = work4s[id];
        }
        MMenuState& mm = mmenu();
        for (int id = 0; id < 16; ++id)
            bootMdgroup[id] = descs[id];
        mm.mdgroup = bootMdgroup;
        mm.menuEntrytable = bootEntrytable;
    }
};

// The singleton the flag driver and (later) the frame loop share.
inline MenuBootAssets& menuBoot() {
    static MenuBootAssets b;
    return b;
}

// ── The S1 smoke frame ──────────────────────────────────────────────────────
// One menu frame, in the original's MenuTask order (adapter design §2.2):
//   1. the menuwk state machine step (mmenuMain — the state_fn dispatch),
//   2. the menuinfo step (menuTaskStep: the 3/4/5 machine; 5 runs the
//      exit-fade teardown and returns 1),
//   3. the 17-proc draw chain (menuLeavesFrame — the bound leaves).
// Returns menuTaskStep's result (1 = the exit teardown ran).
inline int menuBootFrame(GameState& s) {
    MenuBootAssets& b = menuBoot();
    b.loadAssets();
    // The teardown probe (bound once the singleton is complete): setNextProc
    // fires ONLY from the exit fade's teardown (the S2 gate — nothing drives
    // menuinfo to 5 in S1).
    static bool probeBound = false;
    if (!probeBound) {
        probeBound = true;
        // The state_fn dispatch seams (the follow-up states; unbound = the
        // state stays, matching the binary's own no-op-less behaviour).
        BindMenuselready(&mmenuselreadyImpl);   // the hub state
        BindMenuselclose(&mmenucloseState);   // the real close state
        // The move/nomove/error/decide/intclose states are dispatched
        // directly (their bodies landed in mmenu.h); the per-subtype gate
        // table defaults to closed (unbound = 0), matching the binary's
        // gate-fail behaviour until the subtype gates are registered.
        // The exit-teardown probe: setNextProc fires ONLY from the exit
        // fade's teardown (the S1 gate per adapter design §2.3/§3).
        mtSeams.setNextProc = [](int v) {
            ++menuBoot().setNextProcCalls;
            menuBoot().setNextProcArg = v;
            return v;
        };
        // The deterministic subproc gate (the smoke drives 3 -> 4 -> 5;
        // the gate returns 1 = "the subproc finished", its result in
        // MenuTaskState::subResult set by the driver).
        mtSeams.subProcReal = [](int, int) { return 1; };
        // The Entry menu-sprite producer seams (the menu builds its live
        // sprites via these) -> the real native_ports.h targets.
        entry_detail::bindSprShade(entrySprShade);
        entry_detail::bindAlpha(shadeAlpha);
    }
    MMenu_Main();                      // 1. the menuwk+0x40 state machine
    const int r = menuTaskStep(s, b.task);   // 2. the menuinfo machine
    menuLeavesFrame(s);                // 3. the draw chain
    return r;
}

}  // namespace dgf
