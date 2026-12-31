// procModelMenu (0x1fa964) lock tests — the 3D train-model turntable inspector.
// Locks the brief's 8 behaviours (plus the decompile surprises): the state-0
// gate BEFORE the pad swap, the con_check_no one-shot pad prompt (0x12 vs
// 0x13 per controller type), the two-slot checkTrainReady gate, the sparse
// _T_train_model cycle scans with wrap (prev stays in state 3, next re-enters
// the state-1 block → state 2), free→set_init_uflg(idx+1)→attach release,
// the command-5 latch/sub protocol (state 10 in, state 9 out, pad prompt
// re-issue), exit reasons 7/8 (exitReason 1/2, menuSe 3/2 → state 6), the
// state-6 completion (proc_time reset, state 8, BOTH slots freed), the fade
// alpha laws + transitions, and the 0x4c _regpoly record layout (0x1000 flag,
// 0xf0/0x1b8/600 geometry, FOUR alpha copies at +0x10/+0x1c/+0x28/+0x34).
//
// Harness notes (grounded in the landed callees):
//  * _TP_model_at[4] is 0 in these tests: Free_Attach(attach, n) walks n
//    sprite-handle slots at _commandattach+0x10.. (non-recursive, matching
//    the original); with the harness's slot area zeroed nothing is canceled.
//  * The _commandattach harness fills only the +8 (sprattach) slot and leaves
//    +0xc (sprmove) null — 8-byte pointers at both 4-byte-strided slots
//    overlap their tails in the 64-bit port (the 32-bit original had true
//    4-byte slots); same one-slot pattern as photo_menu_test. With the landed
//    Entry_ModelMenuSprite stub not re-attaching, the cycle tail's
//    Position_Set is (faithfully) a no-op; it writes for cmd 7/8 and state 1
//    where the move pointer is intact and untouched by Free_Attach.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/proc_model_menu.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

// ── Harness ──────────────────────────────────────────────────────────────────
static std::vector<int> g_padPut;      // entryMenuPadPut skins
static int g_initPuts = 0;
static int g_cancelPuts = 0;
static std::vector<RegPoly> g_boxes;   // captured entryFastBox1 records
static int g_keyCalls = 0;

static void seamEntryPadPut(int skin) { g_padPut.push_back(skin); }
static void seamInitPut() { ++g_initPuts; }
static void seamCancelPut() { ++g_cancelPuts; }
static void seamFastBox1(void*, const void* rec) {
    RegPoly r; std::memcpy(&r, rec, sizeof(r)); g_boxes.push_back(r);
}

// Environment mirrors (44-model table; sparse "has model" flags).
static int g_TP_model_at[8];
static uint8_t g_TP_model_sp[2 * 0x18];
static int g_T_train_model[0x2c];
static uint8_t g_T_color_modelsel[0x30];
static void* g_handles[8];
static uint8_t g_sprites[8][0x40];      // Paint_Color targets
static uint8_t g_attObj[0x20];          // the sprattach object (freed marker)
// Train-ready table: 2 rows x 0x2ac; row+0x8 in-use flag, +0x294 = 2 (ready),
// freeTrainModel clears *(void**)(base + 0x29c + i*sizeof(void*)) — the
// port's mirror keeps the two slots pointer-adjacent (4-byte stride on
// 32-bit, 8-byte on 64-bit), so the harness must index with sizeof(void*).
static uint8_t g_trainTbl[3 * 0x2ac];

static void resetSeams() {
    g_padPut.clear(); g_initPuts = 0; g_cancelPuts = 0;
    g_boxes.clear(); g_keyCalls = 0;
    BindEntryMenuPadPut(&seamEntryPadPut);
    BindInitMenuPadPut(&seamInitPut);
    BindModelPadCancel(&seamCancelPut);
    BindEntryFastBox1(&seamFastBox1);
    for (int i = 0; i < 5; ++i) BindModelKeyproc(i, static_cast<ModelKeyprocFn>(nullptr));
}

static void resetWorld(GameState& s, ModelMenuState& st) {
    s = GameState{};
    nativeGameSession() = &s;
    std::memset(g_trainTbl, 0, sizeof(g_trainTbl));
    std::memset(g_TP_model_sp, 0, sizeof(g_TP_model_sp));
    std::memset(g_T_train_model, 0, sizeof(g_T_train_model));
    std::memset(g_T_color_modelsel, 0, sizeof(g_T_color_modelsel));
    std::memset(g_sprites, 0, sizeof(g_sprites));
    std::memset(g_TP_model_at, 0, sizeof(g_TP_model_at));
    g_TP_model_sp[1 * 0x18 + 0x14] = 2;   // sprite 1: type 2
    g_TP_model_at[0] = 10; g_TP_model_at[1] = 20; g_TP_model_at[2] = 30;
    g_TP_model_at[3] = 40; g_TP_model_at[4] = 0;   // 0: see Free_Attach note above
    g_TP_model_sp[0 * 0x18 + 0x14] = 1;   // sprite 0: type 1
    std::memset(g_attObj, 0, sizeof(g_attObj));
    // per-type ramp: type1 @ 0x10 -> c0=0x11 c4=0x22 c8=0x33; type2 @ 0x20 -> 0x44/0x55/0x66
    g_T_color_modelsel[0x10] = 0x11; g_T_color_modelsel[0x14] = 0x22; g_T_color_modelsel[0x18] = 0x33;
    g_T_color_modelsel[0x20] = 0x44; g_T_color_modelsel[0x24] = 0x55; g_T_color_modelsel[0x28] = 0x66;
    for (int i = 0; i < 8; ++i) g_handles[i] = g_sprites[i];
    s.trainReadyTbl = g_trainTbl;
    s.controllerType = 0;
    st = ModelMenuState{};
    st.TP_model_at = g_TP_model_at;
    st.TP_model_sp = g_TP_model_sp;
    st.T_train_model = g_T_train_model;
    st.T_color_modelsel = g_T_color_modelsel;
    st.spriteHandles = g_handles;
    st.spriteCount = 2;
    resetSeams();
}

static void makeTrainReady(int row, bool ready) {
    uint8_t* r = g_trainTbl + row * 0x2ac;
    *reinterpret_cast<int*>(r + 0x8) = ready ? 1 : 0;
    *reinterpret_cast<int*>(r + 0x294) = ready ? 2 : 0;
    *reinterpret_cast<void**>(g_trainTbl + 0x29c + row * sizeof(void*)) = ready ? g_sprites[row] : nullptr;
}
static bool slotsFreed() {
    return *reinterpret_cast<void**>(g_trainTbl + 0x29c) == nullptr &&
           *reinterpret_cast<void**>(g_trainTbl + 0x29c + sizeof(void*)) == nullptr;
}

int main() {
    // ── 1. State-0 returns BEFORE the controller check: no pad swap, no
    //      con_check_no update even when the controller type changed.
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        s.controllerType = 2;   // differs from conCheckNo 0
        procModelMenu(s, st);
        Check(g_padPut.empty(), "state 0: no pad prompt issued");
        Check(st.conCheckNo == 0, "state 0: con_check_no untouched");
        Check(g_boxes.empty(), "state 0: no backdrop submitted");
    }
    // ── 1b. The con_check_no one-shot: first sight of a controller type
    //      issues the prompt exactly once; a change re-issues with the other skin.
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        s.controllerType = 1;
        procModelMenu(s, st);   // first frame: dencon 1 != cached 0 -> 0x12
        Check(g_padPut.size() == 1 && g_padPut[0] == 0x12, "pad swap: dencon 1 -> 0x12 once");
        procModelMenu(s, st);   // cached now -> no prompt
        Check(g_padPut.size() == 1, "pad swap: no repeat while cached");
        s.controllerType = 3;
        procModelMenu(s, st);   // change -> 0x13
        Check(g_padPut.size() == 2 && g_padPut[1] == 0x13, "pad swap: dencon 3 -> 0x13 on change");
        Check(st.conCheckNo == 3, "pad swap: con_check_no tracks dencon");
    }

    // ── 2. State 3 blocks ALL input until both slots are ready.
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        BindModelKeyproc(0, []() { ++g_keyCalls; return 1; });
        makeTrainReady(0, true); makeTrainReady(1, false);
        procModelMenu(s, st);
        Check(g_keyCalls == 0, "gate: keyproc NOT called while slot 1 unready");
        Check(st.state == 3 && st.index == 0, "gate: no state change while unready");
        makeTrainReady(1, true);
        procModelMenu(s, st);
        Check(g_keyCalls == 1, "gate: keyproc called once both slots ready");
    }
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        BindModelKeyproc(0, []() { ++g_keyCalls; return 1; });
        makeTrainReady(0, false); makeTrainReady(1, true);
        procModelMenu(s, st);
        Check(g_keyCalls == 0, "gate: keyproc NOT called while slot 0 unready");
        Check(st.state == 3, "gate: slot-0 block leaves state 3");
    }

    // ── 2b. State 1 (the reposition block): Position_Set(at[0],at[1]) then
    //      state = 2 — also what the command-2 tail jumps into.
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 1;
        char cmd[0x40] = {};
        alignas(8) static char tgt1[0x100];   // a SprMoveEntry: Position_Set writes tgtX / tgtY / done (the original's +0x24 / +0x28 / +0x34)
        std::memset(tgt1, 0, sizeof(tgt1));
        *reinterpret_cast<int*>(tgt1 + offsetof(SprMoveEntry, done)) = 0x5a5a;   // sentinel: the done clear must be a real store
        *reinterpret_cast<void**>(cmd + 0xc) = tgt1;
        st.model_attach = cmd;
        procModelMenu(s, st);
        Check(*reinterpret_cast<int*>(tgt1 + offsetof(SprMoveEntry, tgtX)) == 10 &&
              *reinterpret_cast<int*>(tgt1 + offsetof(SprMoveEntry, tgtY)) == 20 &&
              *reinterpret_cast<int*>(tgt1 + offsetof(SprMoveEntry, done)) == 0,
              "state 1: Position_Set(at[0], at[1]) writes +0x24/+0x28, zeroes +0x34");
        Check(st.state == 2, "state 1: opens the fade-in (state = 2)");
    }

    // ── 3. Cycle-prev: sparse backward scan with wrap; free both slots, then
    //      set_init_uflg(idx+1); attach released (cancelSprMove nulls the move
    //      pointer); Position_Set no-ops without a re-attach (stubbed
    //      Entry_ModelMenuSprite); state STAYS 3 for prev.
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        g_T_train_model[5] = 1; g_T_train_model[2] = 1;      // sparse flags (no wrap)
        st.index = 5;
        // _commandattach: the +8 slot carries the sprattach pointer; +0x0c
        // stays null. (Storing 8-byte pointers at BOTH +8 and +0xc overlaps
        // their tails in the 64-bit port — the 32-bit original had 4-byte
        // slots; the photo_menu_test harness uses the same one-slot pattern.
        // cancelSprAttach nulls the +8 qword before cancelSprMove reads +0xc,
        // so the sequencing stays safe.)
        char cmd[0x40] = {};
        st.model_attach = cmd;
        void* ap = g_attObj;
        std::memcpy(cmd + 8, &ap, sizeof(void*));
        g_attObj[0] = 0x34;                            // base_x sentinel (cancel preserves +0)
        *reinterpret_cast<int*>(g_attObj + 8) = 0x4141; // attach count at +8 (cancel zeroes it)
        BindModelKeyproc(0, []() { ++g_keyCalls; return 1; });
        procModelMenu(s, st);
        Check(slotsFreed(), "cycle-prev: freeTrainModel(0)+(1) both applied");
        Check(st.index == 2, "cycle-prev: sparse backward scan 5 -> 2 (stops at flag)");
        Check(s.trainUno == 3 && s.initUflg == 0, "cycle-prev: set_init_uflg(idx+1) after free");
        Check(*reinterpret_cast<void**>(cmd + 8) == nullptr &&
              *reinterpret_cast<int*>(g_attObj + 8) == 0 && g_attObj[0] == 0x34,
              "cycle-prev: Free_Attach zeroed count@+8, nulled slot, preserved base_x (0x20d914)");
        Check(st.state == 3, "cycle-prev: state stays 3 (prev does NOT re-fade)");
        Check(g_cancelPuts == 0 && g_initPuts == 0, "cycle-prev: no pad-put side effects");
    }
    // 3b. Cycle-next: same scan forward, then jumps into the state-1 block
    //     (Position_Set(at[0],at[1]) — no-op with the nulled move pointer —
    //     AND state = 2; the re-fade asymmetry vs prev).
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        g_T_train_model[5] = 1; g_T_train_model[0x20] = 1;
        st.index = 5;
        BindModelKeyproc(0, []() { return 2; });
        procModelMenu(s, st);
        Check(st.index == 0x20, "cycle-next: sparse forward scan 5 -> 0x20");
        Check(s.trainUno == 0x21, "cycle-next: set_init_uflg(idx+1)");
        Check(st.state == 2, "cycle-next: jumps into the state-1 block -> state 2");
        Check(slotsFreed(), "cycle-next: both slots freed before reload");
    }
    // 3c. Wraps: next from 0x2b wraps to 0 (flag present); prev from 0 wraps
    //     to 0x2b and breaks there even without a flag.
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        g_T_train_model[0] = 1;
        st.index = 0x2b;
        BindModelKeyproc(0, []() { return 2; });
        procModelMenu(s, st);
        Check(st.index == 0, "wrap-next: 0x2b -> 0");
        Check(s.trainUno == 1, "wrap-next: set_init_uflg(0+1)");
    }
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        st.index = 0;
        BindModelKeyproc(0, []() { return 1; });
        procModelMenu(s, st);
        Check(st.index == 0x2b, "wrap-prev: 0 -> 0x2b (breaks on wrap)");
        Check(s.trainUno == 0x2c, "wrap-prev: set_init_uflg(0x2b+1)");
    }

    // ── 4. Command-5 latch protocol: press -> latch=1, sub=1, state=10,
    //      cancelMenuPadPut; release -> latch=0, sub=0, state=9,
    //      initMenuPadPut + pad prompt re-issued per dencon; early return.
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        BindModelKeyproc(0, []() { return 5; });
        procModelMenu(s, st);
        Check(st.latch == 1 && st.sub == 1 && st.state == 10,
              "cmd5 press: latch=1, sub=1, state=10");
        Check(g_cancelPuts == 1, "cmd5 press: cancelMenuPadPut");
        // The PRESS frame only sets state=10 (and cancelMenuPadPut) — the
        // state-10 body runs on the NEXT frame: pulse alpha (0x14-t)*0x6000000,
        // NO backdrop. Loop i=0 paints handle[1] with sprite 0's type-1 ramp.
        procModelMenu(s, st);   // state-10 frame, t = 0 -> 1
        Check(*reinterpret_cast<uint32_t*>(g_sprites[1] + 0x30) ==
                  ((0x14u * 0x6000000u) | (0x33u << 16) | (0x22u << 8) | 0x11u),
              "state 10: pulse alpha (0x14-t)*0x6000000 with type-1 ramp");
        Check(*reinterpret_cast<uint32_t*>(g_sprites[2] + 0x30) ==
                  ((0x14u * 0x6000000u) | (0x66u << 16) | (0x55u << 8) | 0x44u),
              "state 10: handle[2] painted with sprite 1's type-2 ramp");
        // tail: proc_time++; transition only when > 0x14.
        st.procTime = 0x13;
        procModelMenu(s, st);
        Check(st.state == 10 && st.procTime == 0x14, "state 10: 0x13 -> 0x14 stays");
        st.procTime = 0x14;
        procModelMenu(s, st);
        Check(st.state == 3 && st.procTime == 0, "state 10: 0x14 -> tail -> state 3, t=0");
        // release path (latch still 1 from the press)
        procModelMenu(s, st);
        Check(st.latch == 0 && st.sub == 0 && st.state == 9,
              "cmd5 release: latch=0, sub=0, state=9");
        Check(g_initPuts == 1, "cmd5 release: initMenuPadPut");
        Check(g_padPut.size() == 1 && g_padPut[0] == 0x12,
              "cmd5 release: pad prompt re-issued per dencon (0x12)");
        Check(st.procTime == 0, "cmd5 release: early return, proc_time untouched");
        // return fade (state 9): pulse only, alpha t*0x6000000; transition at
        // proc_time + 1 >= 0x14 (decompile `proc_time + 1 < 0x14`).
        st.procTime = 0x12;
        procModelMenu(s, st);
        Check(st.state == 9 && st.procTime == 0x13, "state 9: 0x12 -> 0x13 stays");
        Check(*reinterpret_cast<uint32_t*>(g_sprites[1] + 0x30) ==
                  ((0x12u * 0x6000000u) | (0x33u << 16) | (0x22u << 8) | 0x11u),
              "state 9: pulse alpha t*0x6000000");
        procModelMenu(s, st);
        Check(st.state == 3 && st.procTime == 0,
              "state 9: t=0x13 -> transition (0x13+1 not < 0x14), t reset to 0");
    }
    {
        // un-zoom with latch set but sub != 1: latch cleared, no state change.
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        st.latch = 1; st.sub = 0;
        BindModelKeyproc(0, []() { return 5; });
        procModelMenu(s, st);
        Check(st.latch == 0 && st.sub == 0 && st.state == 3,
              "cmd5 release with sub 0: latch cleared, state unchanged");
        Check(g_initPuts == 1, "cmd5 release with sub 0: initMenuPadPut still issued");
    }

    // ── 5. Exit reasons 7/8: exitReason 1 vs 2, Position_Set(at[2],at[3]),
    //      both -> state 6, cancelMenuPadPut. (menuSe 3 vs 2 is called but
    //      the landed AudioMixer sink is not observable headlessly.)
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3; st.index = 7;
        makeTrainReady(0, true); makeTrainReady(1, true);
        char cmd[0x40] = {};
        alignas(8) static char tgt3[0x100];   // a SprMoveEntry
        std::memset(tgt3, 0, sizeof(tgt3));
        *reinterpret_cast<int*>(tgt3 + offsetof(SprMoveEntry, done)) = 0x5a5a;   // sentinel
        *reinterpret_cast<void**>(cmd + 0xc) = tgt3;
        st.model_attach = cmd;
        BindModelKeyproc(0, []() { return 7; });
        procModelMenu(s, st);
        Check(st.exitReason == 1 && st.state == 6, "cmd7: exitReason=1, state=6");
        Check(*reinterpret_cast<int*>(tgt3 + offsetof(SprMoveEntry, tgtX)) == 30 &&
              *reinterpret_cast<int*>(tgt3 + offsetof(SprMoveEntry, tgtY)) == 40 &&
              *reinterpret_cast<int*>(tgt3 + offsetof(SprMoveEntry, done)) == 0,
              "cmd7: Position_Set(at[2], at[3])");
        Check(s.introPhoto54 == 7 % 4 && s.introPhoto50 == s.introPhoto4c,
              "cmd7: set_introphoto_init(idx)");
        Check(g_cancelPuts == 1, "cmd7: cancelMenuPadPut");
    }
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 3;
        makeTrainReady(0, true); makeTrainReady(1, true);
        BindModelKeyproc(0, []() { return 8; });
        procModelMenu(s, st);
        Check(st.exitReason == 2 && st.state == 6, "cmd8: exitReason=2, state=6");
        Check(g_cancelPuts == 1, "cmd8: cancelMenuPadPut");
    }

    // ── 6. State-6 completion: proc_time > 0x13 -> proc_time=0, state=8,
    //      BOTH slots freed (rows null).
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 6;
        makeTrainReady(0, true); makeTrainReady(1, true);
        st.procTime = 0x12;
        procModelMenu(s, st);
        Check(st.procTime == 0x13 && st.state == 6 && !slotsFreed(),
              "state 6: 0x12 -> 0x13 stays, slots intact");
        procModelMenu(s, st);
        Check(st.procTime == 0 && st.state == 8 && slotsFreed(),
              "state 6: 0x13 -> completion: t=0, state=8, both slots freed");
    }

    // ── 7+8. Fade alpha laws + the 0x4c _regpoly record (decompile layout:
    //     w[0]=0x1000, w[1]=0xf0, alpha copies w[4]/w[7]/w[10]/w[13],
    //     600 at w[5]/w[11], 0x1b8 at w[9]/w[12], everything else 0).
    {
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 2;
        st.latch = 0;
        st.procTime = 5;
        procModelMenu(s, st);
        Check(g_boxes.size() == 1, "state 2: one backdrop per frame");
        const RegPoly& r = g_boxes[0];
        Check(r.w[0] == 0x1000, "regpoly: 0x1000 flag at +0x00");
        Check(r.w[1] == 0xf0, "regpoly: 0xf0 at +0x04");
        Check(r.w[5] == 600 && r.w[11] == 600, "regpoly: 600 at +0x14/+0x2c");
        Check(r.w[9] == 0x1b8 && r.w[12] == 0x1b8, "regpoly: 0x1b8 at +0x24/+0x30");
        const uint32_t a = static_cast<uint32_t>(0x14 - 5) * 0x6000000u;
        Check(r.w[4] == a && r.w[7] == a && r.w[10] == a && r.w[13] == a,
              "regpoly: fade alpha (0x14-t)*0x6000000 copied to +0x10/+0x1c/+0x28/+0x34");
        uint32_t stray = 0;
        for (int i = 0; i < 19; ++i)
            if (i != 0 && i != 1 && i != 4 && i != 5 && i != 7 && i != 9 &&
                i != 10 && i != 11 && i != 12 && i != 13 && r.w[i] != 0) stray = 1;
        Check(stray == 0, "regpoly: all other words zero (memset)");
        // state 2 highlight alpha is t*0x6000000 (sprite 0's type-1 ramp -> handle[1]).
        Check(*reinterpret_cast<uint32_t*>(g_sprites[1] + 0x30) ==
                  ((5u * 0x6000000u) | (0x33u << 16) | (0x22u << 8) | 0x11u),
              "state 2: pulse alpha t*0x6000000 with type-1 ramp");
        // handle[0] is NOT painted (loop reads handles[i+1]).
        Check(*reinterpret_cast<uint32_t*>(g_sprites[0] + 0x30) == 0,
              "pulse: handle[0] untouched (loop reads handle[i+1])");
        // state 2 tail: t++; > 0x14 transitions.
        st.procTime = 0x14;
        g_boxes.clear();
        procModelMenu(s, st);
        Check(st.state == 3 && st.procTime == 0, "state 2: 0x14 -> tail -> state 3");
    }
    {
        // state 6 mirrored: backdrop alpha t*0x6000000, pulse (0x14-t)*0x6000000.
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 6;
        st.procTime = 5;
        procModelMenu(s, st);
        Check(g_boxes.size() == 1, "state 6: one backdrop per frame");
        Check(g_boxes[0].w[4] == 5u * 0x6000000u, "state 6: backdrop alpha t*0x6000000 (grows)");
        Check(*reinterpret_cast<uint32_t*>(g_sprites[1] + 0x30) ==
                  (((0x14u - 5u) * 0x6000000u) | (0x33u << 16) | (0x22u << 8) | 0x11u),
              "state 6: pulse alpha (0x14-t)*0x6000000 (shrinks)");
    }
    {
        // Latch guard: state 2/6 skip the pulse entirely while latch == 1.
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 2; st.latch = 1; st.procTime = 3;
        procModelMenu(s, st);
        Check(*reinterpret_cast<uint32_t*>(g_sprites[1] + 0x30) == 0,
              "latch guard: state 2 pulse skipped while latch == 1");
        Check(g_boxes.size() == 1, "latch guard: backdrop still submitted");
        st.state = 6; st.latch = 1;
        g_boxes.clear();
        procModelMenu(s, st);
        Check(*reinterpret_cast<uint32_t*>(g_sprites[1] + 0x30) == 0,
              "latch guard: state 6 pulse skipped while latch == 1");
        Check(g_boxes.size() == 1, "latch guard: state 6 backdrop still submitted");
    }
    {
        // spriteCount 0: no Paint_Color, but fades still run.
        GameState s; ModelMenuState st; resetWorld(s, st);
        st.state = 9; st.spriteCount = 0; st.procTime = 1;
        procModelMenu(s, st);
        Check(*reinterpret_cast<uint32_t*>(g_sprites[1] + 0x30) == 0,
              "count 0: no pulse writes");
        Check(st.procTime == 2, "count 0: fade tail still advances");
        Check(g_boxes.empty(), "state 9: no backdrop ever");
    }

    std::printf("model_menu_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}

// REGISTER: add_executable(dgf_model_menu_test tests/model_menu_test.cpp) + gfx_fp_flags + link dgf_gamelogic + add_test
