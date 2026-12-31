// procReplayMenu (0x1fbe08) lock tests — the replay station-range picker.
// Locks the disassembly-verified behaviours: the 2→3→4→5 state shell with the
// 0x33/0x15 counters, the confirm commit write to gameStatus+0x344, the
// cancel frame=key&0x20 quirk + outTitPut skip (cancel bit = 0x40, bit 6 —
// the brief's 0x80 is wrong), the close park/free sequence, direct-mode
// arrow math with both clamps, windowed cursor + repaint column cycling
// (incl. the generic reset loop), the *5 vs *40 schedule-stride split (left
// paths *5, right paths *40), the double InitStatonInt2 on the windowed
// non-repaint path, and the 0x1f breathing wiggle whose ±0x32 float lands
// THROUGH the block's +0xc pointer in the move target.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "../src/graphics/proc_replay_menu.h"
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

// _T_replay_atmovexy (0x42fe50): idx → (x,y) words; _T_replay_arrowmovexy
// (0x42fec0): p → (x1,y1,x2,y2) words.
static int g_atMoveXy[64];
static int g_arrowMoveXy[64];
// schedule mirror (dia->schedPtr14): 5-byte-stride int16 entries; the short
// at byte offset B encodes 100 + B/stride so *5 and *40 reads tell apart.
static uint8_t g_sched[1024];

static void fillTables() {
    for (int idx = 0; idx < 32; ++idx) {
        g_atMoveXy[2 * idx + 0] = 1000 + idx;
        g_atMoveXy[2 * idx + 1] = 2000 + idx;
    }
    for (int p = 0; p < 16; ++p) {
        g_arrowMoveXy[4 * p + 0] = 3000 + p;
        g_arrowMoveXy[4 * p + 1] = 3100 + p;
        g_arrowMoveXy[4 * p + 2] = 3200 + p;
        g_arrowMoveXy[4 * p + 3] = 3300 + p;
    }
    for (int idx = 0; idx < 200; ++idx) {
        int16_t v = static_cast<int16_t>(100 + idx);
        std::memcpy(g_sched + idx * 5, &v, 2);
        std::memset(g_sched + idx * 5 + 2, 0xAA, 3);  // non-key filler
    }
}

static GameState g_s;
static ReplayMenuProcState g_st;

static void clearLogs() {
    dispStationIntCalls()[0] = 0;
    closeStationIntCalls()[0] = 0;
    cancelMenuPadPutCalls()[0] = 0;
    outTitPutCalls()[0] = 0;
    menuSeLog().clear();
    initStatonInt2Log().clear();
    freeShadeLog().clear();
    freeAttachLog().clear();
    positionSetLog().clear();
}

static void reset(int count, int aroPoint, int aroPointMin, int aroPointMax,
                  int cursor, int sik, int start, int end) {
    g_s = GameState{};
    nativeGameSession() = &g_s;
    g_st = ReplayMenuProcState{};
    g_st.bindTargets();
    g_st.state = 3;
    g_st.count = count;
    g_st.aroPoint = aroPoint;
    g_st.aroPointMin = aroPointMin;
    g_st.aroPointMax = aroPointMax;
    g_st.cursor = cursor;
    g_st.sikibetuNo = sik;
    g_st.startReplayno = start;
    g_st.endReplayno = end;
    g_st.diano = 3;
    g_st.atMoveXy = g_atMoveXy;
    g_st.arrowMoveXy = g_arrowMoveXy;
    g_s.schedPtr14 = g_sched;
    clearLogs();
}
static int statusAt344() {
    return *reinterpret_cast<const int*>(
        reinterpret_cast<const char*>(&g_s.gameStatus0) + 0x344);
}
static int schedShortAt(int byteOff) {
    int16_t v;
    std::memcpy(&v, g_sched + byteOff, 2);
    return v;
}
static int lastPairA() { return initStatonInt2Log().back().sta; }
static int lastPairB() { return initStatonInt2Log().back().end; }

int main() {
    fillTables();
    // 1. State 0 / unknown state: immediate 0, no side effects.
    {
        reset(5, 2, 0, 4, 2, 0, 10, 12);
        g_st.state = 0;
        Check(procReplayMenu(g_s, g_st) == 0, "state 0 returns 0");
        Check(dispStationIntCalls()[0] == 0, "state 0: no DispStationInt");
        g_st.state = 7;
        Check(procReplayMenu(g_s, g_st) == 0, "unknown state returns 0");
    }

    // 2. Opening: state 2 runs 0x33 frames (DispStationInt each), then → 3.
    {
        reset(5, 2, 0, 4, 2, 0, 10, 12);
        g_st.state = 2;
        g_st.frame = 0;
        bool stayed = true;
        for (int i = 0; i < 50; ++i) stayed = stayed && procReplayMenu(g_s, g_st) == 0;
        Check(stayed, "opening: 50 frames return 0");
        Check(g_st.state == 2 && g_st.frame == 50, "opening: state 2 held, frame 50");
        Check(dispStationIntCalls()[0] == 50, "opening: DispStationInt each frame");
        Check(procReplayMenu(g_s, g_st) == 0, "opening: 51st returns 0");
        Check(g_st.state == 3 && g_st.frame == 51, "opening: state 3 at frame 0x33");
    }

    // 3. Confirm (bit 0x20): commit write start+cursor → status+0x344,
    //    exit 1, menuSe(2), state 4 with frame 0.
    {
        reset(5, 2, 0, 4, 3, 0, 10, 12);
        g_s.mnkey[0] = 0x20;
        Check(procReplayMenu(g_s, g_st) == 0, "confirm: breathe return 0");
        Check(g_st.state == 4 && g_st.frame == 0, "confirm: state 4, frame 0");
        Check(statusAt344() == 13, "confirm: *(status+0x344) = start+cursor");
        Check(g_st.exitReason == 1, "confirm: exit reason 1");
        Check(menuSeLog().size() == 1 && menuSeLog()[0].id == 2, "confirm: menuSe(2)");
    }

    // 4. Cancel (bit 0x40): exit 2, frame = key&0x20 (= 0 always — confirm
    //    is tested first, so the cancel path never sees bit 0x20 set),
    //    menuSe(3), NO commit write. Confirm WINS over cancel.
    {
        reset(5, 2, 0, 4, 3, 0, 10, 12);
        g_s.mnkey[0] = 0x40;
        procReplayMenu(g_s, g_st);
        Check(g_st.state == 4 && g_st.exitReason == 2, "cancel: state 4, exit 2");
        Check(g_st.frame == 0, "cancel: frame = key&0x20 = 0");
        Check(statusAt344() == 0, "cancel: no commit write");
        Check(menuSeLog().size() == 1 && menuSeLog()[0].id == 3, "cancel: menuSe(3)");
        reset(5, 2, 0, 4, 3, 0, 10, 12);
        g_s.mnkey[0] = 0x60;   // cancel + confirm bits together
        procReplayMenu(g_s, g_st);
        Check(g_st.exitReason == 1 && g_st.frame == 0 && statusAt344() == 13,
              "confirm wins over cancel (ands #0x20 tested first)");
        reset(5, 2, 0, 4, 3, 0, 10, 12);
        g_s.mnkey[0] = 0xc0;   // cancel + left bits: cancel path, frame = key&0x20
        procReplayMenu(g_s, g_st);
        Check(g_st.exitReason == 2 && g_st.frame == 0,
              "cancel path always stores frame = key&0x20 = 0");
    }

    // 5. Close, exit 1: frame 0 parks every marker + both arrows at
    //    (600,0x1b8), outTitPut, CloseStationInt; frame 0x15 frees shades
    //    (10) + all attach handles; state 5, return 1.
    {
        reset(3, 2, 0, 4, 2, 0, 10, 12);
        g_st.state = 4;
        g_st.frame = 0;
        g_st.exitReason = 1;
        for (int i = 0; i < 3; ++i) { g_st.attachTarget[i] = ReplayMoveTarget{}; *g_st.attach[i].handle() = 0x111 + i; }
        g_st.arrowTarget[0] = ReplayMoveTarget{}; *g_st.arrow[0].handle() = 0x77;
        g_st.arrowTarget[1] = ReplayMoveTarget{}; *g_st.arrow[1].handle() = 0x88;
        clearLogs();
        int r = procReplayMenu(g_s, g_st);
        Check(r == 0 && g_st.frame == 1, "close: first frame returns 0, frame 1");
        Check(cancelMenuPadPutCalls()[0] == 1, "close: cancelMenuPadPut");
        Check(outTitPutCalls()[0] == 1, "close: outTitPut (exit != 2)");
        Check(closeStationIntCalls()[0] == 1, "close: CloseStationInt");
        bool parked = positionSetLog().size() == 5;
        for (int i = 0; i < 3 && parked; ++i)
            parked = g_st.attachTarget[i].posX()[0] == 600 && g_st.attachTarget[i].posY()[0] == 0x1b8;
        parked = parked && g_st.arrowTarget[0].posX()[0] == 600 && g_st.arrowTarget[0].posY()[0] == 0x1b8;
        parked = parked && g_st.arrowTarget[1].posX()[0] == 600 && g_st.arrowTarget[1].posY()[0] == 0x1b8;
        Check(parked, "close: 5 park emits at (600,0x1b8)");
        clearLogs();
        for (int i = 0; i < 19; ++i)
            if (procReplayMenu(g_s, g_st) != 0) { Check(false, "close: frames 1..19 return 0"); break; }
        Check(g_st.frame == 20, "close: frame 20 after 19 more calls");
        Check(freeShadeLog().empty() && freeAttachLog().empty(), "close: no frees before 0x15");
        r = procReplayMenu(g_s, g_st);
        Check(r == 1, "close: frame 0x15 returns 1");
        Check(g_st.state == 5 && g_st.frame == 0, "close: state 5, frame reset");
        Check(freeShadeLog().size() == 2 &&
              freeShadeLog()[0].count == 10 && freeShadeLog()[1].count == 10 &&
              freeShadeLog()[0].list == g_st.replayShade &&
              freeShadeLog()[1].list == g_st.rearrowShade,
              "close: Free_Shade(replay_shade,10) + (rearrow_shade,10)");
        Check(freeAttachLog().size() == 5, "close: 3 markers + 2 arrows freed");
        if (freeAttachLog().size() == 5) {
            Check(freeAttachLog()[0].handle == 0x111 && freeAttachLog()[1].handle == 0x112 &&
                  freeAttachLog()[2].handle == 0x113,
                  "close: marker handles read from +0xb0");
            Check(freeAttachLog()[3].handle == 0x77 && freeAttachLog()[4].handle == 0x88,
                  "close: arrow handles 0x77/0x88");
        }
    }

    // 6. Close, exit 2 (cancel): outTitPut skipped.
    {
        reset(3, 2, 0, 4, 2, 0, 10, 12);
        g_st.state = 4;
        g_st.frame = 0;
        g_st.exitReason = 2;
        procReplayMenu(g_s, g_st);
        Check(outTitPutCalls()[0] == 0, "close exit 2: outTitPut skipped");
        Check(cancelMenuPadPutCalls()[0] == 1, "close exit 2: cancelMenuPadPut still runs");
    }

    // 7. Direct-mode LEFT (count<=5): aro_point+cursor both decrement,
    //    arrows reposition from row sik*5+aro_point, station pair via
    //    enddia/pass_space at the POST-decrement cursor (*5), the left
    //    count==1 quirk, the min clamp.
    {
        reset(5, 2, 0, 4, 4, 0, 10, 12);
        g_st.enddia[3] = 7;    // cursor after decrement is 3
        g_st.passSpace[3] = 3;
        g_s.mnkey[0] = 0x8000;
        Check(procReplayMenu(g_s, g_st) == 0, "direct left: returns 0");
        Check(g_st.aroPoint == 1 && g_st.cursor == 3, "direct left: aro_point+cursor stepped");
        Check(menuSeLog().size() == 1 && menuSeLog()[0].id == 1, "direct left: menuSe(1)");
        const int p = 0 * 5 + 1;
        Check(positionSetLog().size() == 2 &&
              positionSetLog()[0].block == (void*)&g_st.arrow[0] &&
              positionSetLog()[0].x == g_arrowMoveXy[4 * p + 0] &&
              positionSetLog()[0].y == g_arrowMoveXy[4 * p + 1] &&
              positionSetLog()[1].block == (void*)&g_st.arrow[1] &&
              positionSetLog()[1].x == g_arrowMoveXy[4 * p + 2] &&
              positionSetLog()[1].y == g_arrowMoveXy[4 * p + 3],
              "direct left: both arrows from arrowmovexy row (x1,y1,x2,y2)");
        Check(initStatonInt2Log().size() == 1, "direct left: one station pair");
        Check(lastPairA() == schedShortAt(17 * 5) && lastPairB() == schedShortAt(13 * 5),
              "direct left: pair (start+enddia[c])*5, (start+pass_space[c])*5");
        Check(dispStationIntCalls()[0] == 1, "direct left: DispStationInt runs in state 3");

        reset(5, 0, 0, 4, 4, 0, 10, 12);
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(g_st.aroPoint == 0 && initStatonInt2Log().empty() && menuSeLog().empty(),
              "direct left: aro_point==min clamps (no move, no SE, no pair)");

        reset(1, 0, -1, 1, 0, 0, 10, 12);   // count==1: the LEFT *5 stride pair
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(initStatonInt2Log().size() == 1 &&
              lastPairA() == schedShortAt(9 * 5) && lastPairB() == schedShortAt(10 * 5),
              "direct left count==1: *5 pair (start+cursor, start+cursor+1)");
    }

    // 8. Direct-mode RIGHT: mirror of left, and the count==1 *40 stride quirk.
    {
        reset(5, 2, 0, 4, 4, 0, 10, 12);
        g_st.enddia[5] = 7;    // cursor after increment is 5
        g_st.passSpace[5] = 3;
        g_s.mnkey[0] = 0x2000;
        procReplayMenu(g_s, g_st);
        Check(g_st.aroPoint == 3 && g_st.cursor == 5, "direct right: aro_point+cursor stepped");
        Check(menuSeLog().size() == 1 && menuSeLog()[0].id == 1, "direct right: menuSe(1)");
        Check(positionSetLog().size() == 2 &&
              positionSetLog()[0].x == g_arrowMoveXy[4 * 3 + 0] &&
              positionSetLog()[1].x == g_arrowMoveXy[4 * 3 + 2],
              "direct right: arrows from row sik*5+aro_point");
        Check(initStatonInt2Log().size() == 1 &&
              lastPairA() == schedShortAt(17 * 5) && lastPairB() == schedShortAt(13 * 5),
              "direct right: pair via enddia/pass_space *5");

        reset(5, 4, 0, 4, 4, 0, 10, 12);
        g_s.mnkey[0] = 0x2000;
        procReplayMenu(g_s, g_st);
        Check(g_st.aroPoint == 4 && initStatonInt2Log().empty() && menuSeLog().empty(),
              "direct right: aro_point==max clamps");

        reset(1, 0, -1, 1, 0, 0, 10, 12);   // count==1: the RIGHT *40 stride quirk
        g_s.mnkey[0] = 0x2000;
        procReplayMenu(g_s, g_st);
        Check(initStatonInt2Log().size() == 1 &&
              lastPairA() == schedShortAt(11 * 40) && lastPairB() == schedShortAt(12 * 40),
              "direct right count==1: *40 pair (start+cursor, start+cursor+1)");
    }

    // 9. Windowed LEFT (count>5): cursor-only move; non-repaint also steps
    //    aro_point and emits the pair TWICE (post-step + shared tail).
    {
        reset(8, 2, 0, 4, 2, 1, 10, 12);
        g_st.enddia[1] = 7;
        g_st.passSpace[1] = 3;
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(g_st.cursor == 1 && g_st.aroPoint == 1, "windowed left: cursor+aro_point stepped");
        Check(initStatonInt2Log().size() == 2 &&
              initStatonInt2Log()[0].sta == schedShortAt(17 * 5) &&
              initStatonInt2Log()[0].end == schedShortAt(13 * 5) &&
              lastPairA() == schedShortAt(17 * 5) && lastPairB() == schedShortAt(13 * 5),
              "windowed left non-repaint: pair emitted twice (enddia/pass)");
        Check(positionSetLog().size() == 2 &&
              positionSetLog()[0].x == g_arrowMoveXy[4 * 6 + 0] &&
              positionSetLog()[1].x == g_arrowMoveXy[4 * 6 + 2],
              "windowed left non-repaint: arrows at row sik*5+aro_point");

        // cursor==0 tail: (start, end) — also twice.
        reset(8, 2, 0, 4, 1, 1, 10, 12);
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(g_st.cursor == 0, "windowed left: cursor reached 0");
        Check(initStatonInt2Log().size() == 2 &&
              initStatonInt2Log()[0].sta == schedShortAt(10 * 5) &&
              initStatonInt2Log()[0].end == schedShortAt(12 * 5),
              "windowed left cursor==0: (start,end) pair twice");

        // Clamp at cursor 0.
        reset(8, 2, 0, 4, 0, 1, 10, 12);
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(g_st.cursor == 0 && initStatonInt2Log().empty() && menuSeLog().empty(),
              "windowed left: cursor 0 clamps");
    }

    // 10. Windowed repaint columns: cursor==2 → col 1, cursor==0 → col 3,
    //     cursor>=3 → generic reset loop (col resets while cursor-3 > i).
    {
        // cursor 3→2, aro_point==min → repaint, col starts 1.
        reset(8, 0, 0, 4, 3, 1, 10, 12);
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(positionSetLog().size() == 8, "repaint col1: 8 marker emits");
        if (positionSetLog().size() == 8) {
            Check(positionSetLog()[0].block == (void*)&g_st.attach[0] &&
                  positionSetLog()[0].x == 1000 + 8 && positionSetLog()[0].y == 2000 + 8,
                  "repaint col1: first marker at sik*7+1");
            Check(positionSetLog()[5].x == 1000 + 13, "repaint col1: column clamps at 6");
        }
        Check(initStatonInt2Log().size() == 1, "repaint: no second pair (repaint path)");

        // cursor 1→0, aro_point==min → col starts 3.
        reset(8, 0, 0, 4, 1, 1, 10, 12);
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(positionSetLog().size() == 8 && positionSetLog()[0].x == 1000 + 10,
              "repaint col3: first marker at sik*7+3");

        // cursor 5→4, aro_point!=min → generic loop: col resets while 4-3 > i
        // (stations 0 and 1 share column 0), then climbs with the 6 clamp.
        reset(8, 2, 0, 4, 5, 1, 10, 12);
        g_s.mnkey[0] = 0x8000;
        procReplayMenu(g_s, g_st);
        Check(positionSetLog().size() == 8, "repaint generic: 8 emits");
        if (positionSetLog().size() == 8) {
            Check(positionSetLog()[0].x == 1000 + 7 && positionSetLog()[1].x == 1000 + 7,
                  "repaint generic: col resets while cursor-3 > i");
            Check(positionSetLog()[2].x == 1000 + 8 && positionSetLog()[6].x == 1000 + 12 &&
                  positionSetLog()[7].x == 1000 + 13,
                  "repaint generic: col climbs 1..6 and clamps");
        }

        // Windowed RIGHT: cursor 2→3, aro_point==max → generic (3-3=0 never
        // resets); cursor 1→2 with aro_point==max → col-1 loop; cursor 0→1
        // with aro_point==max → col-2 loop.
        reset(8, 4, 0, 4, 2, 1, 10, 12);
        g_s.mnkey[0] = 0x2000;
        procReplayMenu(g_s, g_st);
        Check(positionSetLog().size() == 8 && positionSetLog()[0].x == 1000 + 7 &&
              positionSetLog()[1].x == 1000 + 8,
              "repaint right generic: col climbs from 0, no reset");
        Check(initStatonInt2Log().size() == 1, "repaint right: single pair");

        reset(8, 4, 0, 4, 1, 1, 10, 12);
        g_s.mnkey[0] = 0x2000;
        procReplayMenu(g_s, g_st);
        Check(positionSetLog().size() == 8 && positionSetLog()[0].x == 1000 + 8,
              "repaint right col1: starts at sik*7+1");

        reset(8, 4, 0, 4, 0, 1, 10, 12);
        g_s.mnkey[0] = 0x2000;
        procReplayMenu(g_s, g_st);
        Check(positionSetLog().size() == 8 && positionSetLog()[0].x == 1000 + 9,
              "repaint right col2: starts at sik*7+2");

        // cursor==count-1 clamp on the right.
        reset(8, 4, 0, 4, 7, 1, 10, 12);
        g_s.mnkey[0] = 0x2000;
        procReplayMenu(g_s, g_st);
        Check(g_st.cursor == 7 && initStatonInt2Log().empty() && menuSeLog().empty(),
              "windowed right: cursor==count-1 clamps");
    }

    // 11. Breathing: arr_count++ reaching 0x1f wiggles (cmp #0x1e; ble);
    //     the ±0x32 floats land THROUGH the +0xc pointer in the move target
    //     and both arrows re-park at the arrowmovexy row.
    {
        reset(5, 2, 0, 4, 2, 1, 10, 12);   // p = 5+2 = 7
        g_s.mnkey[0] = 0;
        g_st.arrCount = 0x1d;
        clearLogs();
        Check(procReplayMenu(g_s, g_st) == 0, "breathe: returns 0");
        Check(g_st.arrCount == 0x1e, "breathe: counter 0x1e without wiggle");
        Check(positionSetLog().empty(), "breathe: no emits below 0x1f");
        g_st.arrCount = 0x1e;
        Check(procReplayMenu(g_s, g_st) == 0, "breathe: wiggle frame returns 0");
        Check(g_st.arrCount == 0, "breathe: counter reset");
        Check(positionSetLog().size() == 2 &&
              positionSetLog()[0].x == g_arrowMoveXy[4 * 7 + 0] &&
              positionSetLog()[0].y == g_arrowMoveXy[4 * 7 + 1] &&
              positionSetLog()[1].x == g_arrowMoveXy[4 * 7 + 2] &&
              positionSetLog()[1].y == g_arrowMoveXy[4 * 7 + 3],
              "breathe: arrows parked at arrowmovexy row");
        Check(g_st.arrowTarget[0].wiggleX()[0] == static_cast<float>(g_arrowMoveXy[28] - 0x32),
              "breathe: arrow1 target float = x1-0x32");
        Check(g_st.arrowTarget[1].wiggleX()[0] == static_cast<float>(g_arrowMoveXy[30] + 0x32),
              "breathe: arrow2 target float = x2+0x32");
    }

    // 12. No key: DispStationInt + breathe counter only.
    {
        reset(5, 2, 0, 4, 2, 0, 10, 12);
        g_s.mnkey[0] = 0;
        g_st.arrCount = 5;
        procReplayMenu(g_s, g_st);
        Check(dispStationIntCalls()[0] == 1 && g_st.arrCount == 6 &&
              initStatonInt2Log().empty() && positionSetLog().empty(),
              "no key: DispStationInt + arr_count++ only");
    }

    std::printf("%d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
// REGISTER: add_executable(dgf_replay_menu_test tests/replay_menu_test.cpp) + gfx_fp_flags + link dgf_gamelogic + add_test
