// __MM_menuselready (0x21921d) lock tests — the menuwk+0x40 hub state.
// Locks: the cursor walk (row-1/row+1 with the 0xffff/count wraps + the prev
// stash + the changed flag), the chgmode tail (the state_fn map + the
// nomove twin on the unchanged window), the confirm sentinels (-1 error /
// -3 disable no-op), the per-type confirm closes (6/7, 8 idx 2), the cancel
// parent gate, the L1 value clamps (the normal-1, the underflow-to-max, the
// 0x15 special), and the type-6 volume write-back (val*0x333).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/mmenu.h"
#include "graphics/mmenu_selready.h"
#include "graphics/menu_boot.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/mman.h>
#include "map_32bit_compat.h"
#include <cstddef>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

// The tables live in a MAP_32BIT arena (the disptrain_test pattern): the
// u32 mirror slots hold REAL addresses, lossless under ASLR.
static constexpr size_t kArena = 0x10000;
static int16_t* g_maxtbl = nullptr;
static uint16_t* g_valtbl = nullptr;
static int16_t* g_items = nullptr;
static int16_t* g_nextids = nullptr;
static int32_t* g_desc3 = nullptr;
static void** g_mdgroup = nullptr;
static GameState g_gs;

static bool allocLow() {
    void* region = mmap(nullptr, kArena, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (region == MAP_FAILED) return false;
    std::memset(region, 0, kArena);
    auto* base = static_cast<char*>(region);
    g_maxtbl   = reinterpret_cast<int16_t*>(base + 0x000);
    g_valtbl   = reinterpret_cast<uint16_t*>(base + 0x040);
    g_items    = reinterpret_cast<int16_t*>(base + 0x080);
    g_nextids  = reinterpret_cast<int16_t*>(base + 0x0c0);
    g_desc3    = reinterpret_cast<int32_t*>(base + 0x100);
    g_mdgroup  = reinterpret_cast<void**>(base + 0x180);
    return true;
}

static MMenuWk w;

// Checked u32 slot store: the arena is MAP_32BIT, so the pointers MUST fit;
// a non-zero high half aborts (the layout assumption made explicit).
static uint32_t u32p(const void* p) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    if ((a >> 32) != 0) {
        std::printf("FATAL: the fixture pointer %p exceeds 32 bits\n", p);
        std::exit(2);
    }
    return static_cast<uint32_t>(a);
}

static void resetWk(uint16_t type, int count, int visible, int sel) {
    mmenu() = MMenuState{};               // the singleton (opclo/keyinfo/etc.)
    std::memset(g_maxtbl, 0, 8 * sizeof(*g_maxtbl));
    std::memset(g_valtbl, 0, 8 * sizeof(*g_valtbl));
    std::memset(g_items, 0, 8 * sizeof(*g_items));
    std::memset(g_nextids, 0, 8 * sizeof(*g_nextids));
    std::memset(g_desc3, 0, 12 * sizeof(*g_desc3));
    w = MMenuWk{};
    wk16(w, WK_TYPE) = type;
    wk16(w, WK_SUBTYPE) = 2;                           // the gate-table index
    wk16(w, WK_COUNT) = static_cast<uint16_t>(count);
    wk16(w, WK_PROC) = static_cast<uint16_t>(visible);
    wk16(w, WK_SEL) = static_cast<uint16_t>(sel);      // sel_index = +0x0a
    wk16(w, WK_ROW)   = 0;                               // the +0x04 word (unused by the hub)
    wk32(w, 0x40) = u32p(g_maxtbl);      // view+0x34: the maxtbl (desc+0x10)
    wk32(w, 0x44) = u32p(g_valtbl);      // view+0x38: the valtbl (desc+0x14)
    wk32(w, WK_ITEMPTR) = u32p(g_items);
    // The host-table registration: the hub's value paths deref through
    // menuDescHost — register the fixture arrays for every menu id.
    for (int id = 0; id < 16; ++id) {
        menuDescHost(id).itemPtr = g_items;
        menuDescHost(id).maxPtr = g_maxtbl;
        menuDescHost(id).valPtr = reinterpret_cast<int16_t*>(g_valtbl);
        menuDescHost(id).work2Ptr = nullptr;
        menuDescHost(id).work3Ptr = nullptr;
        menuDescHost(id).work4Ptr = nullptr;
    }
    mmenu().mdgroup = g_mdgroup;
    mmenu().menugid = 3;
    g_mdgroup[3] = g_desc3;
    g_mdgroup[2] = g_desc3;   // type 2
    g_mdgroup[6] = g_desc3;   // type 6
    g_mdgroup[7] = g_desc3;   // type 7
    g_mdgroup[8] = g_desc3;   // type 8
    // desc+4 = the nextid disable table (the -3 sentinel slots).
    *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(g_desc3) + 4) = u32p(g_nextids);
    nativeGameSession() = &g_gs;
    musicWaitcnt() = 0;
    chgmode() = 0;
    mmenu().keyinfo = 0;
}

int main() {
    if (!allocLow()) {
        std::printf("mmenu_selready_test: the MAP_32BIT arena failed\n");
        return 2;
    }
    // ── 1. cursor-up: row-1, prev, changed, the move state ────────────────
    {
        resetWk(5, 8, 4, 3);
        mmenu().keyinfo = 0x1000;
        mmenuselreadyImpl(w);
        Check(wk16(w, WK_SEL) == 2, "up: sel 3 -> 2");
        Check(wk16(w, 0x20) == 3, "up: prev = the old row (view+0x14 -> mw+0x20)");
        Check(wk16(w, WK_MAINFLAG) == 1, "up: the changed flag (mainflag +0x26)");
        Check(chgmode() == 4, "up: chgmode 4");
    }
    {
        resetWk(5, 8, 4, 0);
        g_maxtbl[0] = 0x15;                   // the L1 ring gate: max >= 1
        mmenu().keyinfo = 0x1000;
        mmenuselreadyImpl(w);
        Check(wk16(w, WK_SEL) == 7, "up: sel 0 wraps to count-1");
    }
    // ── 2. cursor-down: row+1, the last-row wrap to 0 ─────────────────────
    {
        resetWk(5, 8, 4, 3);
        g_maxtbl[3] = 0x15;                   // the ring gate: max >= 1
        mmenu().keyinfo = 0x4000;
        mmenuselreadyImpl(w);
        Check(wk16(w, WK_SEL) == 4, "down: sel 3 -> 4");
    }
    {
        resetWk(5, 8, 4, 7);
        mmenu().keyinfo = 0x4000;
        mmenuselreadyImpl(w);
        Check(wk16(w, WK_SEL) == 0, "down: the last sel wraps to 0");
    }
    // ── 3. the state_fn tail: the nomove twin + the move ──────────────────
    {
        // sel 1, vis 4: clamp(1) = max(0, 1-2+1) = 0 (pre); post sel 0:
        // max(0, -1) = 0 — equal -> nomove.
        resetWk(5, 8, 4, 1);
        g_maxtbl[1] = 0x15;                   // the ring gate: max >= 1
        mmenu().keyinfo = 0x1000;
        mmenuselreadyImpl(w);
        Check(wk32(w, WK_STATE_FN) == 0x218e95,
              "tail: the unchanged window -> __MM_menuselnomove");
    }
    {
        // sel 3, vis 4: clamp(3) = 2 (pre); post sel 2: 1 — moved.
        resetWk(5, 8, 4, 3);
        mmenu().keyinfo = 0x1000;
        mmenuselreadyImpl(w);
        Check(wk32(w, WK_STATE_FN) == 0x218e55,
              "tail: the shifted window -> __MM_menuselmove");
    }
    // ── 4. confirm: the -1 error sentinel ─────────────────────────────────
    {
        resetWk(2, 8, 4, 1);
        g_items[1] = -1;
        mmenu().keyinfo = 0x20;
        mmenuselreadyImpl(w);
        Check(wk32(w, WK_STATE_FN) == 0x218e15, "confirm -1: __MM_menuselerror");
        Check(wk16(w, WK_STATE_B) == 0, "confirm -1: no state_b");
    }
    // ── 5. confirm: the -3 disable no-ops ─────────────────────────────────
    {
        resetWk(2, 8, 4, 2);
        g_items[2] = 5;
        g_nextids[2] = -3;
        mmenu().keyinfo = 0x20;
        mmenuselreadyImpl(w);
        Check(wk16(w, 0x1e) == 0 && wk16(w, WK_MAINFLAG) == 0,
              "confirm -3: the disabled no-op");
    }
    // ── 6. the per-type confirm closes ────────────────────────────────────
    {
        resetWk(6, 8, 4, 2);
        g_items[2] = 5;
        g_nextids[2] = 5;
        mmenu().keyinfo = 0x20;
        mmenuselreadyImpl(w);
        Check(wk32(w, WK_STATE_FN) == 0x218f15, "confirm type 6: __MM_menuclose");
        Check(wk16(w, WK_STATE_B) == 1, "confirm type 6: state_b = 1");
    }
    {
        resetWk(8, 8, 4, 2);
        g_items[2] = 5;
        g_nextids[2] = 5;
        mmenu().keyinfo = 0x20;
        mmenuselreadyImpl(w);
        Check(wk32(w, WK_STATE_FN) == 0x218f15, "confirm type 8 idx 2: close");
    }
    // ── 7. cancel: the parent gate ────────────────────────────────────────
    {
        resetWk(2, 8, 4, 1);
        wk16(w, WK_PARENT) = 4;               // the cancel parent (view+0x10 = mw+0x1c)
        mmenu().keyinfo = 0x40;
        mmenuselreadyImpl(w);
        Check(wk32(w, WK_STATE_FN) == 0x218f15, "cancel: the parent -> __MM_menuclose");
    }
    {
        resetWk(2, 8, 4, 1);
        wk16(w, WK_PARENT) = 0xffff;          // no parent
        mmenu().keyinfo = 0x40;
        mmenuselreadyImpl(w);
        Check(wk32(w, WK_STATE_FN) != 0x218f15, "cancel: no parent -> stay");
    }
    // ── 8. L1: the value-1 clamp + the underflow + the 0x15 special ───────
    {
        resetWk(0, 8, 4, 2);
        g_maxtbl[2] = 5;
        g_valtbl[2] = 3;
        mmenu().keyinfo = 0x8000 | 0x8000;   // L1 + the direction bit 15
        mmenuselreadyImpl(w);
        Check(g_valtbl[2] == 2, "L1 value: 3 -> 2");
    }
    {
        resetWk(0, 8, 4, 2);
        g_maxtbl[2] = 5;
        g_valtbl[2] = 0;                      // the underflow -> the max clamp
        mmenu().keyinfo = 0x8000 | 0x8000;
        mmenuselreadyImpl(w);
        Check(g_valtbl[2] == 4, "L1 value: 0 wraps to the max clamp 5-1");
    }
    {
        resetWk(0, 8, 4, 2);
        g_maxtbl[2] = 0x15;
        g_valtbl[2] = 0x15;
        mmenu().keyinfo = 0x8000 | 0x8000;
        mmenuselreadyImpl(w);
        Check(g_valtbl[2] == 0x14, "L1 value: the 0x15 special -> 0x14");
    }
    // ── 8b. the sound-options music row (type 6, row 0): the BGM preview and the 0x32-frame latch (0x21921c; _T_music_table 0x432920) ──
    {
        resetWk(6, 8, 4, 0);
        g_maxtbl[0] = 7;
        g_valtbl[0] = 3;
        bgmimpl::g_bgmId = -1;
        mmenu().keyinfo = 0x8000 | 0x8000;      // L1: value 3 -> 2, previews table[2] = Bgm0027 (0x1b)
        mmenuselreadyImpl(w);
        Check(g_valtbl[0] == 2 && bgmimpl::g_bgmId == 0x1b && musicWaitcnt() == 0x32,
              "music row L1: value 3 -> 2, BgmPlay(0x1b), latch 0x32");
        bgmimpl::g_bgmId = -1;
        mmenu().keyinfo = 0x8000 | 0x8000;      // inside the latch: swallowed (no change, no new BGM), the latch counts down
        mmenuselreadyImpl(w);
        Check(g_valtbl[0] == 2 && bgmimpl::g_bgmId == -1 && musicWaitcnt() == 0x31 && mmenu().keyinfo == 0,
              "music row: a press inside the latch is swallowed");
        for (int i = 0; i < 0x31; ++i) { mmenu().keyinfo = 0; mmenuselreadyImpl(w); }
        Check(musicWaitcnt() == 0, "music row: the latch runs out after 0x32 hub calls");
        mmenu().keyinfo = 0x2000 | 0x2000;      // R1: value 2 -> 3, previews table[3] = Bgm0028 (0x1c)
        mmenuselreadyImpl(w);
        Check(g_valtbl[0] == 3 && bgmimpl::g_bgmId == 0x1c && musicWaitcnt() == 0x32,
              "music row R1: value 2 -> 3, BgmPlay(0x1c)");
        g_valtbl[0] = 0; musicWaitcnt() = 0;
        mmenu().keyinfo = 0x8000 | 0x8000;      // L1 at value 0 plays 0xd55 and wraps to the last entry (6)
        mmenuselreadyImpl(w);
        Check(g_valtbl[0] == 6 && bgmimpl::g_bgmId == 0xd55, "music row L1 at 0: BgmPlay(0xd55), wraps to 6");
        musicWaitcnt() = 0;
        mmenu().keyinfo = 0x2000 | 0x2000;      // R1 at value 6 plays 0x17 and wraps to 0
        mmenuselreadyImpl(w);
        Check(g_valtbl[0] == 0 && bgmimpl::g_bgmId == 0x17, "music row R1 at 6: BgmPlay(0x17), wraps to 0");
        // any other row is not a preview row
        resetWk(6, 8, 4, 2);
        g_maxtbl[2] = 5; g_valtbl[2] = 3;
        bgmimpl::g_bgmId = -1;
        mmenu().keyinfo = 0x8000 | 0x8000;
        mmenuselreadyImpl(w);
        Check(g_valtbl[2] == 2 && bgmimpl::g_bgmId == -1 && musicWaitcnt() == 0, "type 6 row 2: no preview, no latch");
    }
    // ── 9. the type-6 volume write-back (val*0x333) ───────────────────────
    {
        resetWk(6, 8, 4, 2);
        g_maxtbl[2] = 0x20;
        g_valtbl[2] = 0x10;                    // the L1 decrements to 0x0f
        // The volume write-back reads v[1..6] RELATIVE to &valtbl[sel=2]:
        // v[1]=valtbl[3], v[2]=valtbl[4], v[3]=valtbl[5], v[4]=valtbl[6],
        // v[5]=valtbl[7], v[6]=valtbl[8].
        g_valtbl[3] = 7; g_valtbl[4] = 9; g_valtbl[5] = 3;
        g_valtbl[6] = 1; g_valtbl[7] = 2; g_valtbl[8] = 4;
        nativeGameSession() = &g_gs;
        mmenu().keyinfo = 0x8000 | 0x8000;
        OptionData& o = g_gs.save.options;
        mmenuselreadyImpl(w);
        Check(*reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(&o) + 0x24) ==
              static_cast<uint16_t>(9u * 0x333u),
              "type 6: the volume word (v[2] = valtbl[4] = 9, x0x333)");
        Check(*reinterpret_cast<uint16_t*>(reinterpret_cast<char*>(&o) + 0x2a) ==
              static_cast<uint16_t>(3u * 0x333u),
              "type 6: the second slider word (v[3] = valtbl[5] = 3, x0x333)");
    }

    // ── 10. the five menuwk+0x40 follow-up states (gate 1/0 for each) ─────
    {
        // menuselmove: gate 1 -> the selready loop-back (fn=0x21921d,
        // proc=2, field22=old proc); gate 0 -> the state stays.
        resetWk(5, 8, 4, 2);
        wk16(w, WK_FAMPROC) = 2;
        wk32(w, WK_STATE_FN) = 0x218e55;
        static int gmCalls = 0;
        BindSubtypeGate(2, GATE_MOVE, []() { ++gmCalls; return 1; });
        menuselmoveState(w);
        Check(wk32(w, WK_STATE_FN) == 0x21921d && wk16(w, WK_FAMPROC) == 2 &&
              wk16(w, WK_MAINFLAG) == 1,
              "selmove: gate 1 -> the selready loop-back");
        resetWk(5, 8, 4, 2);
        wk16(w, WK_FAMPROC) = 2;
        wk32(w, WK_STATE_FN) = 0x218e55;
        BindSubtypeGate(2, GATE_MOVE, []() { return 0; });
        menuselmoveState(w);
        Check(wk32(w, WK_STATE_FN) == 0x218e55 && wk16(w, WK_MAINFLAG) == 0,
              "selmove: gate 0 -> the state stays");
    }
    {
        // menuselnomove: the same shape through the nomove gate.
        resetWk(5, 8, 4, 2);
        wk16(w, WK_FAMPROC) = 2;
        wk32(w, WK_STATE_FN) = 0x218e95;
        BindSubtypeGate(2, GATE_NOMOVE, []() { return 1; });
        menuselnomoveState(w);
        Check(wk32(w, WK_STATE_FN) == 0x21921d && wk16(w, WK_FAMPROC) == 2,
              "selnomove: gate 1 -> the selready loop-back");
        BindSubtypeGate(2, GATE_NOMOVE, nullptr);
    }
    {
        // menuselerror: the same shape through the error gate.
        resetWk(5, 8, 4, 2);
        wk16(w, WK_FAMPROC) = 2;
        wk32(w, WK_STATE_FN) = 0x218e15;
        BindSubtypeGate(2, GATE_ERROR, []() { return 1; });
        menuselerrorState(w);
        Check(wk32(w, WK_STATE_FN) == 0x21921d && wk16(w, WK_FAMPROC) == 2,
              "selerror: gate 1 -> the selready loop-back");
        BindSubtypeGate(2, GATE_ERROR, nullptr);
    }
    {
        // menuseldecide: gate 1 -> proc 0xffff + __MM_menuclose (the ONLY
        // forward progression); gate 0 -> stays.
        resetWk(5, 8, 4, 2);
        wk16(w, WK_FAMPROC) = 3;
        wk32(w, WK_STATE_FN) = 0x218ed5;
        BindSubtypeGate(2, GATE_DECIDE, []() { return 1; });
        menuseldecideState(w);
        Check(wk32(w, WK_STATE_FN) == 0x218f15 && wk16(w, WK_FAMPROC) == 0xffff,
              "seldecide: gate 1 -> __MM_menuclose (the forward path)");
        resetWk(5, 8, 4, 2);
        wk16(w, WK_FAMPROC) = 3;
        wk32(w, WK_STATE_FN) = 0x218ed5;
        BindSubtypeGate(2, GATE_DECIDE, []() { return 0; });
        menuseldecideState(w);
        Check(wk32(w, WK_STATE_FN) == 0x218ed5 && wk16(w, WK_MAINFLAG) == 0,
              "seldecide: gate 0 -> the state stays");
        BindSubtypeGate(2, GATE_DECIDE, nullptr);
    }
    {
        // menuintclose: NO gate — unconditional loop-back.
        resetWk(5, 8, 4, 2);
        wk16(w, WK_FAMPROC) = 2;
        wk32(w, WK_STATE_FN) = 0x218df1;
        menuintcloseState(w);
        Check(wk32(w, WK_STATE_FN) == 0x21921d && wk16(w, WK_FAMPROC) == 2,
              "intclose: unconditional -> the selready loop-back");
    }
    // ── 11. the MMenu_Main dispatch: the raw state_fn branches ────────────
    {
        // MMenu_Main dispatches the SINGLETON menuwk() — drive it directly.
        menuwk() = MMenuWk{};
        mmenu().menugid = 3;                  // >= 0 so Main dispatches
        mmenu().opcloSwitch = 0;
        wk16(menuwk(), WK_SUBTYPE) = 2;       // the gate-table index
        BindSubtypeGate(2, GATE_MOVE, []() { return 1; }); // the gate open
        wk16(menuwk(), WK_FAMPROC) = 2;
        wk32(menuwk(), WK_STATE_FN) = 0x218e55;
        mmenuMain();                          // the raw branch at mmenu.h
        Check(wk32(menuwk(), WK_STATE_FN) == 0x21921d,
              "main dispatch: 0x218e55 -> selmoveState -> selready");
        BindSubtypeGate(2, GATE_MOVE, nullptr);
        mmenu().menugid = -1;                 // restore: later mains no-op
    }

    // ── 12. the production route: mmenuOpen -> the cursor walk ────────────
    {
        resetWk(5, 8, 4, 3);
        mmenu().menugid = 3;                  // the booted menu
        g_maxtbl[3] = 0x15;
        mmenu().keyinfo = 0x1000;
        // The mirror +0x08 clamp count = 8 (set by mmenuOpen in production).
        wk16(w, 0x08) = 8;
        wk16(w, 0x0c) = 4;
        mmenuMain();                          // the dispatch: 0x21921d is NOT
                                              // seeded by mmenuOpen — the
                                              // selready runs via the boot's
                                              // explicit call below.
        BindMenuselready(&mmenuselreadyImpl);
        mmenuselreadyImpl(w);                 // the selready state
        Check(wk16(w, WK_SEL) == 2, "fixture L1: sel 3 -> 2 through the unit impl");
        BindMenuselready(nullptr);
    }

    // ── 12. the production route: loadAssets -> mmenuOpen -> selready ─────
    {
        menuBoot().loadAssets();
        mmenu().menugid = 3;
        mmenuOpen(3);
        Check(wk16(menuwk(), WK_TYPE) == 3, "production open: type = 3");
        Check(wk16(menuwk(), WK_COUNT) == 4, "production open: the count (+0x14 = view+0x08) = 4");
        Check(wk32(menuwk(), WK_STATE_FN) == 0x218db1, "production open: state_fn = menuopen");
        BindSubtypeGate(static_cast<short>(wk16(menuwk(), WK_SUBTYPE)),
                        GATE_OPEN, []() { return 1; });
        // The persisted selection: the +0x0a slot as saved by a prior
        // session (the descriptor's +0x22 is only its reset value).
        wk16(menuwk(), WK_SEL) = 3;
        // The cursor-down through the REAL input row (getMenuKey reads
        // nativeGameSession()->mnkey[0] — the production key path).
        nativeGameSession()->mnkey[0] = 0x4000;
        // Bind the seam so the 0x21921d dispatch runs the port (the unbound
        // seam is a deliberate no-op for the un-landed states).
        BindMenuselready(&mmenuselreadyImpl);
        mmenuMain();                          // frame 1: menuopen -> the gate -> selready
        mmenuMain();                          // frame 2: selready (the cursor walk)
        Check(wk16(menuwk(), WK_SEL) == 0, "production: the cursor wrap sel 3 -> 0 (down at count-1)");
        BindMenuselready(nullptr);
    }

    std::printf("mmenu_selready_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
