#pragma once
// ── procReplayMenu (0x1fbe08) — the replay station-range picker ─────────────
//
// Byte-exact port of the original Thumb-2 function (728 instructions,
// 431 decompile lines, Ghidra program `dgf`). Dual-handle range selector for
// replaying a recorded run: two arrow markers (replay_atarrow, two 0xb4-byte
// _commandattach blocks at 0x6e2044 / 0x6e20f8) pick the start/end stations
// of a diagram's schedule; the station markers (replay_attach @0x6df424,
// 0xb4-byte stride) sit on the route. Sole caller MenuTask @0x1ef8ac (call
// site 0x1ef8ac); entered via inReplayMenu (0x1fb7b8) <- replay_choice.
//
// State machine (replay_states, r5 = 0x6df3e8):
//   [r5,#0x04] @0x6df3ec state : 2 opening, 3 active, 4 closing, 5 done
//   [r5,#0x08] @0x6df3f0 frame : per-state counter (open 0x33, close 0x15)
//   [r5,#0x0c] @0x6df3f4 exit  : 1 confirm, 2 cancel
//   [r5,#0x18] @0x6df400 cursor: windowed range cursor (decompile "_20_4_")
//   [r5,#0x1c] @0x6df404 count : station count (decompile "_24_4_")
//   (NOTE: the brief placed _20_/_24_ at 0x6df40c/0x6df410 — wrong; the
//    disasm offsets [r5,#0x18]/[r5,#0x1c] are ground truth.)
// Satellites: diano 0x6df3e8, aro_point 0x6df414, aro_point_max 0x6df418,
// aro_point_min 0x6df41c, sikibetu_no 0x6df420, end_replayno 0x6e21d8,
// start_replayno 0x6e21dc (native_globals.h comments say 0x6e11d8/0x6e11dc —
// off by exactly 0x1000), enddia words at 0x6e21e0+0xc4+4i, pass_space words
// at 0x6e21e4+4i, Cursor_Automove()::arr_count 0x6e1348.
//
// Key bits (getMenuKey(0), DISASM-verified — the brief's 0x10000/0x40000 are
// wrong): confirm = 0x20, cancel = bit 6 (0x40 — `lsls r1,r6,#0x19; bmi`:
// bit 6 lands in the sign position; the brief's "bit 7 / 0x80" is wrong),
// left = bit 15 (0x8000, `lsls r2,r6,#0x10; bmi`), right = bit 13 (0x2000,
// `lsls r3,r6,#0x12`).
// Movement mechanism by station count:
//   count > 5  (windowed): only `cursor` moves; when the arrow point sits on
//     a screen edge (aro_point == min on left / == max on right) or the
//     cursor is deep (>1 left / >2 right) the station markers are repainted
//     from _T_replay_atmovexy (base 0x42fd38+0x118 = 0x42fe50; row width 7
//     words, indexed sikibetu_no*7+col, 8 bytes per (x,y)) with a starting
//     column that depends on the cursor (1→col 2, 2→col 1, 0→col 3 on the
//     left; 1→2, 2→1, else→generic col-0 reset loop on the right); otherwise
//     aro_point itself steps and BOTH arrows reposition.
//   count <= 5 (direct): aro_point AND cursor move together, clamped to
//     [aro_point_min, aro_point_max]; both arrows reposition from
//     _T_replay_arrowmovexy (base 0x42fd38+0x188 = 0x42fec0; 5 points per
//     sikibetu_no row, 0x10-byte stride: arrow1 = words +0/+1, arrow2 = +2/+3).
//
// Schedule pair re-derivation (InitStatonInt2(1, diano, a, b)) reads
// sign-extended shorts out of dia->schedule_ptr_14 (GameState::schedPtr14,
// the gameData+0x14 mirror). The original emits the byte offsets per path:
//   - every count==1 path on the RIGHT side (direct-right 0x1fc34a,
//     windowed-right 0x1fc626, shared tail 0x1fc654) strides *40 (lr=0x28);
//   - every count==1 path on the LEFT side (direct 0x1fc032, windowed
//     0x1fc488) strides *5;
//   - cursor==0 → (start_replayno, end_replayno) *5; else
//     (enddia[cursor]+start, start+pass_space[cursor]) *5.
//   ("arrival_minute_05" in the decompile is just the key short of the NEXT
//   5-byte entry: sched+5+i*5 == sched[(i+1)*5] — same address.)
// The windowed non-repaint path emits the pair TWICE (once after the cursor
// step, once inside the shared arrow tail) — the original does too.
//
// Closing: frame 0 parks every marker + both arrows at (600, 0x1b8),
// cancelMenuPadPut, outTitPut unless exit==2, CloseStationInt; frame 0x15
// frees both shade arrays (10 slots) and every attach block (handle at
// block+0xb0), state→5, returns 1 to the caller.
//
// Breathing (every state-3 frame): arr_count++; at 0x1f both arrows wiggle —
// the float (x ∓ 0x32) is vcvt'd and stored THROUGH the block's +0x0c POINTER
// into the move-target object's +0x00 field (the brief's "writes into the
// block's +0xc/+0x188 slots" misread the vstr indirection), then
// Position_Set re-parks both arrows; arr_count resets.
//
// Seams (the riltrain.h pattern): the draw/pad/audio callees are bindable
// function pointers. Position_Set / CloseStationInt / outTitPut /
// DispStationInt default-bind to the LANDED native_ports.h implementations;
// Free_Shade / Free_Attach (landed bodies assume foreign layouts),
// InitStatonInt2 (landed port drops the p==1 args), menuSe (sound.h is not
// reachable from here) and cancelMenuPadPut (unported, ps2-sdk) bind in the
// production wiring. Logs make every emit lockable.

#include <cstdint>
#include <cstddef>
#include <vector>

#include "../gamelogic/game_loop.h"     // GameState, schedPtr14, mnkey
#include "../gamelogic/native_ports.h"  // getGameStatus, getMenuKey, getGameData_direct,
                                        // Position_Set, CloseStationInt, outTitPut, DispStationInt

namespace dgf {

// ── Mirrors of the original's raw state blocks ──────────────────────────────

// _commandattach (0xb4 bytes). The port only touches +0x0c (pointer to the
// move-target object consumed by Position_Set and the wiggle) and +0xb0 (the
// attach handle freed by Free_Attach).
struct ReplayCommandAttach {
    uint8_t raw[0xb4] = {};
    static_assert(sizeof(raw) == 0xb4, "commandattach stride");
    void** moveTarget() { return reinterpret_cast<void**>(raw + 0x0c); }
    int*   handle()     { return reinterpret_cast<int*>(raw + 0xb0); }
};

// The object *_commandattach+0xc points at: a SprMoveEntry (the _sprmove entry).
// The wiggle stores the ±0x32 float at +0x00 (curX); Position_Set (landed) writes
// the target x / y ints and zeroes the done latch — the original's +0x24 / +0x28 /
// +0x34 (f24 / f28 / f34), which sit at those offsets on a 32-bit build and at
// +8 on a 64-bit host (the entry's two output pointers widen), so the accessors
// use the SprMoveEntry field offsets.
struct ReplayMoveTarget {
    alignas(8) uint8_t raw[sizeof(SprMoveEntry)] = {};
    float* wiggleX() { return reinterpret_cast<float*>(raw + offsetof(SprMoveEntry, curX)); }
    int*   posX()    { return reinterpret_cast<int*>(raw + offsetof(SprMoveEntry, tgtX)); }
    int*   posY()    { return reinterpret_cast<int*>(raw + offsetof(SprMoveEntry, tgtY)); }
    int*   moveZ()   { return reinterpret_cast<int*>(raw + offsetof(SprMoveEntry, done)); }
};

// All procReplayMenu mirrors. Names follow the original globals; everything
// here folds into GameState later (see the port report).
struct ReplayMenuProcState {
    // replay_states block (0x6df3ec..)
    int state = 0;       // 0x6df3ec: 2 opening / 3 active / 4 closing / 5 done
    int frame = 0;       // 0x6df3f0
    int exitReason = 0;  // 0x6df3f4: 1 confirm, 2 cancel
    int cursor = 0;      // 0x6df400 (windowed range cursor)
    int count = 0;       // 0x6df404 (station count)
    // satellites
    int diano = 0;           // 0x6df3e8 replay_diano
    int sikibetuNo = 0;      // 0x6df420 route-kind index
    int aroPoint = 0;        // 0x6df414
    int aroPointMax = 0;     // 0x6df418
    int aroPointMin = 0;     // 0x6df41c
    int startReplayno = 0;   // 0x6e21dc
    int endReplayno = 0;     // 0x6e21d8
    int arrCount = 0;        // 0x6e1348 Cursor_Automove()::arr_count
    // enddia words at 0x6e21e0+0xc4+4i (this array IS the +0xc4-indexed
    // section) and pass_space words at 0x6e21e4+4i.
    int enddia[0x40] = {};
    int passSpace[0x40] = {};
    // ROM tables (0x42fe50 / 0x42fec0 in the original; supplied by the host)
    const int* atMoveXy = nullptr;     // idx=sik*7+col → (x,y) word pair
    const int* arrowMoveXy = nullptr;  // p=sik*5+point → (x1,y1,x2,y2) words
    // attach blocks: replay_attach (one per station) + the two arrow blocks
    static constexpr int kMaxStations = 16;  // shades carry 10 slots
    ReplayCommandAttach attach[kMaxStations];
    ReplayCommandAttach arrow[2];            // replay_atarrow 0x6e2044/0x6e20f8
    ReplayMoveTarget   attachTarget[kMaxStations];
    ReplayMoveTarget   arrowTarget[2];
    // shade arrays (Free_Shade(replay_shade,10) / (rearrow_shade,10))
    void* replayShade[10] = {};
    void* rearrowShade[10] = {};

    // Wire every block's +0xc to its move-target object (the host does this
    // once at menu open, mirroring the original's attach creation).
    void bindTargets() {
        for (int i = 0; i < kMaxStations; ++i) *attach[i].moveTarget() = &attachTarget[i];
        for (int i = 0; i < 2; ++i) *arrow[i].moveTarget() = &arrowTarget[i];
    }
};

// ── Seams ───────────────────────────────────────────────────────────────────
// DispStationInt (0x1d8219; landed stub native_ports.h) — default = landed.
using DispStationIntFn = void (*)();
inline DispStationIntFn s_dispStationInt = &DispStationInt;
inline void BindDispStationInt(DispStationIntFn f) { s_dispStationInt = f; }
inline int (&dispStationIntCalls())[1] { static int c[1] = {0}; return c; }
inline void callDispStationInt() { ++dispStationIntCalls()[0]; if (s_dispStationInt) s_dispStationInt(); }

// CloseStationInt (0x1d7df1; landed) — default = landed.
using CloseStationIntFn = void (*)();
inline CloseStationIntFn s_closeStationInt = &CloseStationInt;
inline void BindCloseStationInt(CloseStationIntFn f) { s_closeStationInt = f; }
inline int (&closeStationIntCalls())[1] { static int c[1] = {0}; return c; }
inline void callCloseStationInt() { ++closeStationIntCalls()[0]; if (s_closeStationInt) s_closeStationInt(); }

// cancelMenuPadPut (ps2-sdk; UNPORTED anywhere) — bind in production.
using CancelMenuPadPutFn = void (*)();
inline CancelMenuPadPutFn s_cancelMenuPadPut = nullptr;
inline void BindCancelMenuPadPut(CancelMenuPadPutFn f) { s_cancelMenuPadPut = f; }
inline int (&cancelMenuPadPutCalls())[1] { static int c[1] = {0}; return c; }
inline void callCancelMenuPadPut() { ++cancelMenuPadPutCalls()[0]; if (s_cancelMenuPadPut) s_cancelMenuPadPut(); }

// outTitPut (0x1fe771; landed) — default = landed.
using OutTitPutFn = void (*)();
inline OutTitPutFn s_outTitPut = &outTitPut;
inline void BindOutTitPut(OutTitPutFn f) { s_outTitPut = f; }
inline int (&outTitPutCalls())[1] { static int c[1] = {0}; return c; }
inline void callOutTitPut() { ++outTitPutCalls()[0]; if (s_outTitPut) s_outTitPut(); }

// menuSe (ported, src/sound/sound.h:255) — bind dgf::menuSe in production.
using MenuSeFn = void (*)(int);
inline MenuSeFn s_menuSe = nullptr;
inline void BindMenuSe(MenuSeFn f) { s_menuSe = f; }
struct MenuSeCall { int id = 0; };
inline std::vector<MenuSeCall>& menuSeLog() { static std::vector<MenuSeCall> v; return v; }
inline void callMenuSe(int id) { menuSeLog().push_back({id}); if (s_menuSe) s_menuSe(id); }

// InitStatonInt2 (0x1d7e05; landed port only handles p!=1, dropping the
// station pair this screen exists to drive) — bind the full port when it
// lands; tests record the args.
using InitStatonInt2Fn = void (*)(int, int, int, int);
inline InitStatonInt2Fn s_initStatonInt2 = nullptr;
inline void BindInitStatonInt2(InitStatonInt2Fn f) { s_initStatonInt2 = f; }
struct InitStatonInt2Call { int p; int diano; int sta; int end; };
inline std::vector<InitStatonInt2Call>& initStatonInt2Log() { static std::vector<InitStatonInt2Call> v; return v; }
inline void callInitStatonInt2(int p, int diano, int sta, int end) {
    initStatonInt2Log().push_back({p, diano, sta, end});
    if (s_initStatonInt2) s_initStatonInt2(p, diano, sta, end);
}

// Free_Shade (0x17ce7d) / Free_Attach (0x21f87d) — the landed ports assume
// foreign slot layouts, so they stay unbound here; the args are the contract.
using FreeShadeFn = void (*)(void**, int);
inline FreeShadeFn s_freeShade = nullptr;
inline void BindFreeShade(FreeShadeFn f) { s_freeShade = f; }
struct FreeShadeCall { void** list; int count; };
inline std::vector<FreeShadeCall>& freeShadeLog() { static std::vector<FreeShadeCall> v; return v; }
inline void callFreeShade(void** list, int n) { freeShadeLog().push_back({list, n}); if (s_freeShade) s_freeShade(list, n); }

using FreeAttachFn = void (*)(void*, int);
inline FreeAttachFn s_freeAttach = nullptr;
inline void BindFreeAttach(FreeAttachFn f) { s_freeAttach = f; }
struct FreeAttachCall { void* block; int handle; };
inline std::vector<FreeAttachCall>& freeAttachLog() { static std::vector<FreeAttachCall> v; return v; }
inline void callFreeAttach(void* block, int handle) {
    freeAttachLog().push_back({block, handle});
    if (s_freeAttach) s_freeAttach(block, handle);
}

// Position_Set (0x21f83d; landed, operates on the mirrored blocks) —
// default = landed.
using PositionSetFn = void (*)(void*, int, int);
inline PositionSetFn s_positionSet = &Position_Set;
inline void BindPositionSet(PositionSetFn f) { s_positionSet = f; }
struct PositionSetCall { void* block; int x; int y; };
inline std::vector<PositionSetCall>& positionSetLog() { static std::vector<PositionSetCall> v; return v; }
inline void callPositionSet(void* block, int x, int y) {
    positionSetLog().push_back({block, x, y});
    if (s_positionSet) s_positionSet(block, x, y);
}

// ── Internals (disassembly order preserved) ─────────────────────────────────

// ldrsh: sign-extended halfword at sched+byteOff.
inline int replaySchedShort(const unsigned char* sched, int byteOff) {
    int16_t v;
    __builtin_memcpy(&v, sched + byteOff, 2);
    return v;
}

// InitStatonInt2(1, diano, sched[offA], sched[offB]) — byte offsets computed
// by the caller exactly as the ARM does.
inline void replayEmitPair(GameState* dia, const ReplayMenuProcState& st, int offA, int offB) {
    const unsigned char* sched =
        dia ? static_cast<const unsigned char*>(dia->schedPtr14) : nullptr;
    callInitStatonInt2(1, st.diano, replaySchedShort(sched, offA), replaySchedShort(sched, offB));
}

// The window repaint loop (fixed starting column variant: cursor==1 → col 2,
// cursor==2 → col 1, cursor==0 → col 3). Idx uses the pre-increment column;
// the column then clamps at 6.
inline void replayRepaintLoop(ReplayMenuProcState& st, int col) {
    if (st.count <= 0) return;
    for (int i = 0; i < st.count; ++i) {
        const int idx = st.sikibetuNo * 7 + col;
        const int x = st.atMoveXy[idx * 2 + 0];
        const int y = st.atMoveXy[idx * 2 + 1];
        ++col;
        if (col > 5) col = 6;
        callPositionSet(&st.attach[i], x, y);
    }
}

// The generic repaint loop (left cursor>=3 / right repaint fallback): col
// starts at 0 and RESETS to 0 while `cursor-3 > i`, else clamps at 6.
inline void replayRepaintLoopReset(ReplayMenuProcState& st) {
    if (st.count <= 0) return;
    int col = 0;
    for (int i = 0; i < st.count; ++i) {
        const int idx = st.sikibetuNo * 7 + col;
        const int x = st.atMoveXy[idx * 2 + 0];
        const int y = st.atMoveXy[idx * 2 + 1];
        ++col;
        callPositionSet(&st.attach[i], x, y);
        if (st.cursor - 3 > i) col = 0;
        else if (col > 5) col = 6;
    }
}

// Repaint dispatch: left picks col by cursor (1→2, 2→1, 0→3, else generic);
// right (1→2, 2→1, else generic). `left` selects the cursor==0 column-3 case.
inline void replayRepaint(ReplayMenuProcState& st, bool left) {
    if (st.cursor == 1) replayRepaintLoop(st, 2);
    else if (st.cursor == 2) replayRepaintLoop(st, 1);
    else if (left && st.cursor == 0) replayRepaintLoop(st, 3);
    else replayRepaintLoopReset(st);
}

// Shared arrow reposition + station-pair tail (LAB_001fc576). The count==1
// path strides *40 (0x1fc654) — the RIGHT-side quirk.
inline void replaySharedArrowTail(GameState* dia, ReplayMenuProcState& st) {
    int p = st.sikibetuNo * 5 + st.aroPoint;
    callPositionSet(&st.arrow[0], st.arrowMoveXy[p * 4 + 0], st.arrowMoveXy[p * 4 + 1]);
    p = st.sikibetuNo * 5 + st.aroPoint;  // re-read (0x1fc588)
    callPositionSet(&st.arrow[1], st.arrowMoveXy[p * 4 + 2], st.arrowMoveXy[p * 4 + 3]);
    if (st.count == 1) {
        replayEmitPair(dia, st, (st.startReplayno + st.cursor) * 40,
                       (st.startReplayno + st.cursor + 1) * 40);
    } else if (st.cursor == 0) {
        replayEmitPair(dia, st, st.startReplayno * 5, st.endReplayno * 5);
    } else {
        replayEmitPair(dia, st, (st.startReplayno + st.enddia[st.cursor]) * 5,
                       (st.startReplayno + st.passSpace[st.cursor]) * 5);
    }
}

// The common left-side tail (0x1fc008): count==1 → *5 stride pair; cursor==0
// → (start, end); else (enddia, pass_space). Shared by direct-left and
// direct-right fall-through.
inline void replayCommonTail(GameState* dia, ReplayMenuProcState& st) {
    if (st.count == 1) {
        replayEmitPair(dia, st, (st.startReplayno + st.cursor) * 5,
                       (st.startReplayno + st.cursor + 1) * 5);
    } else if (st.cursor == 0) {
        replayEmitPair(dia, st, st.startReplayno * 5, st.endReplayno * 5);
    } else {
        replayEmitPair(dia, st, (st.startReplayno + st.enddia[st.cursor]) * 5,
                       (st.startReplayno + st.passSpace[st.cursor]) * 5);
    }
}

// Both arrows reposition from _T_replay_arrowmovexy row p (0x10-byte stride:
// arrow1 = +0x188/+0x18c words, arrow2 = +0x190/+0x194).
inline void replayArrowsToRow(ReplayMenuProcState& st, int p) {
    callPositionSet(&st.arrow[0], st.arrowMoveXy[p * 4 + 0], st.arrowMoveXy[p * 4 + 1]);
    callPositionSet(&st.arrow[1], st.arrowMoveXy[p * 4 + 2], st.arrowMoveXy[p * 4 + 3]);
}

// The breathing tail (LAB_001fbe76): arr_count++ wraps at 0x1f, then both
// arrows wiggle (±0x32 float through the +0xc pointer) and re-park.
inline int replayBreathe(ReplayMenuProcState& st) {
    ++st.arrCount;
    if (st.arrCount < 0x1f) return 0;
    const int p = st.sikibetuNo * 5 + st.aroPoint;
    const int x1 = st.arrowMoveXy[p * 4 + 0];
    const int y1 = st.arrowMoveXy[p * 4 + 1];
    if (*st.arrow[0].moveTarget() != nullptr)
        *static_cast<float*>(*st.arrow[0].moveTarget()) = static_cast<float>(x1 - 0x32);  // vcvt.f32.s32
    callPositionSet(&st.arrow[0], x1, y1);
    const int x2 = st.arrowMoveXy[p * 4 + 2];
    const int y2 = st.arrowMoveXy[p * 4 + 3];
    if (*st.arrow[1].moveTarget() != nullptr)
        *static_cast<float*>(*st.arrow[1].moveTarget()) = static_cast<float>(x2 + 0x32);
    callPositionSet(&st.arrow[1], x2, y2);
    st.arrCount = 0;
    return 0;
}

// ── The port ────────────────────────────────────────────────────────────────
// Returns 0 while the screen runs, 1 on the close-complete frame (the
// MenuTask completion signal). `s` is the session anchor: getGameStatus /
// getMenuKey / getGameData_direct resolve to it in the single-session port.
inline int procReplayMenu(GameState& s, ReplayMenuProcState& st) {
    (void)&s;
    if (st.state == 0) return 0;
    if (st.state != 3) {
        if (st.state == 4) {
            if (st.frame == 0) {
                callCancelMenuPadPut();               // 0x1efd9c
                if (st.exitReason != 2) callOutTitPut();
                if (st.count > 0) {
                    for (int i = 0; i < st.count; ++i)
                        callPositionSet(&st.attach[i], 600, 0x1b8);  // park offscreen
                }
                callPositionSet(&st.arrow[0], 600, 0x1b8);
                callPositionSet(&st.arrow[1], 600, 0x1b8);
                callCloseStationInt();                // 0x1d7df0
            }
            ++st.frame;                               // 0x1fbf22
            if (st.frame < 0x15) return 0;
            callFreeShade(st.replayShade, 10);        // 0x1fbf34
            callFreeShade(st.rearrowShade, 10);
            if (st.count > 0) {
                for (int i = 0; i < st.count; ++i)
                    callFreeAttach(&st.attach[i], *st.attach[i].handle());
            }
            callFreeAttach(&st.arrow[0], *st.arrow[0].handle());
            callFreeAttach(&st.arrow[1], *st.arrow[1].handle());
            st.state = 5;
            st.frame = 0;
            return 1;
        }
        if (st.state != 2) return 0;
        callDispStationInt();                         // 0x1fbf02
        ++st.frame;
        if (st.frame < 0x33) return 0;
        st.state = 3;
        return 0;
    }

    // state 3 — active selection
    callDispStationInt();                             // 0x1fbe2a
    int* status = getGameStatus();                    // r8
    const int key = getMenuKey(0);                    // r6
    GameState* dia = getGameData_direct(st.diano);    // r7

    if ((key & 0x20) != 0) {                          // confirm (0x1fc0aa)
        st.state = 4;
        st.frame = 0;
        if (status)
            *reinterpret_cast<int*>(reinterpret_cast<char*>(status) + 0x344) =
                st.startReplayno + st.cursor;         // the commit write
        st.exitReason = 1;
        callMenuSe(2);
        return replayBreathe(st);
    }
    if ((key << 25) < 0) {                            // cancel, bit 0x40 (0x1fc0d2)
        st.frame = key & 0x20;                        // the quirk: frame = key&0x20
        st.state = 4;
        st.exitReason = 2;
        callMenuSe(3);
        return replayBreathe(st);
    }

    if ((key << 16) < 0) {                            // LEFT, bit 0x8000 (0x1fbf92)
        if (st.count > 5) {                           // windowed (0x1fc0ec)
            if (st.cursor >= 1) {
                --st.cursor;
                callMenuSe(1);
                if (st.count == 1) {                  // dead at count>5 (0x1fc488)
                    replayEmitPair(dia, st, (st.startReplayno + st.cursor) * 5,
                                   (st.startReplayno + st.cursor + 1) * 5);
                } else if (st.cursor == 0) {
                    replayEmitPair(dia, st, st.startReplayno * 5, st.endReplayno * 5);
                } else {
                    replayEmitPair(dia, st, (st.startReplayno + st.enddia[st.cursor]) * 5,
                                   (st.startReplayno + st.passSpace[st.cursor]) * 5);
                }
                if (st.aroPointMin == st.aroPoint || 1 < st.cursor) {
                    replayRepaint(st, /*left=*/true);
                } else {
                    --st.aroPoint;                    // 0x1fc574
                    replaySharedArrowTail(dia, st);
                }
            }
            return replayBreathe(st);
        }
        if (st.aroPoint > st.aroPointMin) {           // direct (0x1fbf9a)
            --st.aroPoint;
            --st.cursor;
            callMenuSe(1);
            replayArrowsToRow(st, st.sikibetuNo * 5 + st.aroPoint);
            replayCommonTail(dia, st);                // 0x1fc000 (count==1 → *5)
        }
        return replayBreathe(st);
    }

    if ((key << 18) < 0) {                            // RIGHT, bit 0x2000 (0x1fbe5c)
        if (st.count > 5) {                           // windowed (0x1fc1cc)
            if (st.cursor < st.count - 1) {
                ++st.cursor;
                callMenuSe(1);
                if (st.count == 1) {                  // dead at count>5 (0x1fc626, *40)
                    replayEmitPair(dia, st, (st.startReplayno + st.cursor) * 40,
                                   (st.startReplayno + st.cursor + 1) * 40);
                } else if (st.cursor == 0) {
                    replayEmitPair(dia, st, st.startReplayno * 5, st.endReplayno * 5);
                } else {
                    replayEmitPair(dia, st, (st.startReplayno + st.enddia[st.cursor]) * 5,
                                   (st.startReplayno + st.passSpace[st.cursor]) * 5);
                }
                if (st.aroPointMax == st.aroPoint || 2 < st.cursor) {
                    replayRepaint(st, /*left=*/false);
                } else {
                    ++st.aroPoint;                    // 0x1fc5d8
                    replaySharedArrowTail(dia, st);
                }
            }
            return replayBreathe(st);
        }
        if (st.aroPoint < st.aroPointMax) {           // direct (0x1fbe64)
            ++st.aroPoint;
            ++st.cursor;
            callMenuSe(1);
            replayArrowsToRow(st, st.sikibetuNo * 5 + st.aroPoint);
            if (st.count == 1) {                      // 0x1fc34a: the *40 quirk
                replayEmitPair(dia, st, (st.startReplayno + st.cursor) * 40,
                               (st.startReplayno + st.cursor + 1) * 40);
            } else {
                replayCommonTail(dia, st);            // 0x1fc008
            }
        }
        return replayBreathe(st);
    }

    return replayBreathe(st);                         // no key: breathe only
}

}  // namespace dgf
