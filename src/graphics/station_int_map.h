// station_int_map.h - the ROUTE-MAP panel of the original (the line outline with the station names and dots), ported from
// the original binary (Ghidra and Binary Ninja read side by side):
//
//   0x1d80a4 InitStationInt   0x1d7e04 InitStatonInt2   0x1d8218 DispStationInt
//   0x1d7de0 OpenStationInt (StIntDispMode = 1)   0x1d7df0 CloseStationInt (mode 3 when > 1)
//   0x1a1350 getStnameToAllSt_Route_direct (the range of a route, dia_status+0x08)
//
// The panel is a per-frame sprite list: the outline of the line family (RouteTxmNo[line] at RouteXPos / RouteYPos) and one item
// per station dot and per station name (mapspif[line], 0x1c-byte items, graphics/station_int_data.h). Its modes
// (stationIntMode, 0x6d5498): 0 = the departure intro (the items appear one after the other), 1 = plain, 2 = the game-over
// prompt (GameCondition bit 9: the map is drawn 0x5a units higher and the stretch from the leg's start to its end pulses),
// 3 = a leg range given by InitStatonInt2(0, ...). StIntDispMode (0x6d5494): 0 off, 1 opening (0x34 frames of letterbox bars and
// a fade), 2 open, 3 closing. The sprites are the transient entryFastSprite1 ledger (cancelled every frame by cancelEntry1) and
// the two black bars are entryFastBox1 boxes, so the panel rides the same frame chain as the HUD.
//
// Host mapping: StIntDispMode / stationIntMode / routeDispCnt / dispEndFlg are the session fields (game_loop.h); the other
// globals (0x6d549c..0x6d54c4) live in State below. The schedule of the current diagram (schedule_ptr_14 records: key at +0,
// mode at +2, -1 terminated) is the run's authored station sequence (runStationSeqKeys / runStationSeqMode); stationStat+8
// (the station the leg started at) is GameState::activeStation. The panel is only drawn after InitStationInt ran (State::ready): the
// departure intro (startMapFunc 0x1e9968: InitStationInt at its -1 init, OpenStationInt after fadeInMap(0), CloseStationInt at the
// mode-2 exit; main.cpp / departure.h) and the game-over prompt (gm_over.h) start it.
#pragma once

#include "hud_common.h"
#include "station_int_data.h"
#include "../gamelogic/stage_data.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dgf {
namespace stint {

struct State {
    int maxDisp = 0;        // MaxDispStation 0x6d549c: the number of stops in the displayed range
    int startStation = 0;   // 0x6d54a0: schedule index of the range start
    int endStation = 0;     // 0x6d54a4: schedule index of the range end
    int mapCnt = 0;         // stIntMapCnt 0x6d54a8: the item reveal / pulse clock
    int openCnt = 0;        // OpenCnt 0x6d54ac: the open / close clock (0x34 frames)
    int nowStation = 0;     // 0x6d54b8: ordinal of the current stop
    int nextStation = 0;    // 0x6d54bc: ordinal of the next stop
    int dispLine = 0;       // DispLineNo 0x6d54c0: the line family (0 Yamanote .. 3 Tokaido)
    int dispDia = 0;        // DispDiaNo 0x6d54c4
    bool ready = false;     // InitStationInt has run (host flag)
    MapItem items[4][72] = {};   // mapspif[line]: the original mutates its .data arrays in place, so they persist
    bool itemsInit = false;
};
inline State& st() {
    static State s;
    return s;
}

inline const MapItem* imageItems(int line) {
    switch (line) {
        case 0: return kItems0;
        case 1: return kItems1;
        case 2: return kItems2;
        default: return kItems3;
    }
}

inline void ensureItems() {
    State& m = st();
    if (m.itemsInit) return;
    m.itemsInit = true;
    for (int l = 0; l < kLineCount; ++l)
        for (int i = 0; i < kItemCount[l]; ++i) m.items[l][i] = imageItems(l)[i];
}

// -- the schedule of the current diagram (schedule_ptr_14) -------------------------------------------------
struct Sched {
    int n = 0;
    int key(int i) const { return (i >= 0 && i < n) ? s->runStationSeqKeys[static_cast<size_t>(i)] : -1; }
    int mode(int i) const {
        if (i < 0 || i >= n) return 0;
        return static_cast<size_t>(i) < s->runStationSeqMode.size() ? s->runStationSeqMode[static_cast<size_t>(i)] : 1;
    }
    GameState* s = nullptr;
};
inline Sched sched(GameState& s) {
    Sched r;
    r.s = &s;
    r.n = static_cast<int>(s.runStationSeqKeys.size());
    return r;
}

// -- 0x1d7e04 InitStatonInt2(p, dia, a, b): the displayed range [a .. b] (station keys) and the item ordinals / textures -----
inline void initStatonInt2(GameState& gs, int p, int dia, int a, int b) {
    State& m = st();
    ensureItems();
    if (p == 0) gs.stationIntMode = 3;
    int local[64];
    for (int& v : local) v = 100;
    const int tblIdx = (dia >= 0 && dia < kDiagramCount) ? kMapinfStationTbl[dia] : 0;   // mapinf_station_tbl[dia] (all 0 in the image)
    m.maxDisp = 0;
    m.startStation = 0;
    m.endStation = 0;
    m.mapCnt = 0;
    m.openCnt = 0;
    gs.dispEndFlg = 0;
    gs.routeDispCnt = 0;
    const Sched sc = sched(gs);
    int maxDisp = 0, startStation = 0;
    bool found = false;
    int i = 0;
    for (;; ++i) {
        if (i >= sc.n) { i = sc.n > 0 ? sc.n - 1 : 0; break; }   // the original runs into the terminator; stay on the last record
        const int key = sc.key(i);
        bool common = false;
        if (key == a) {
            found = true;
            startStation = i;
            common = true;
        } else if (found) {
            common = true;
        }
        if (common) {
            if (key >= 0 && key < 64 && local[key] == 100) local[key] = maxDisp;
            if (sc.mode(i) == 1) ++maxDisp;
        }
        if (key == b && i != 0) break;      // the range end (`cmp r2,lr; beq` + `i != 0`)
    }
    m.startStation = startStation;
    m.maxDisp = maxDisp;
    m.endStation = i;
    if (p != 2) {
        m.nowStation = i;
        m.nextStation = i;
    }
    const int line = (dia >= 0 && dia < kDiagramCount) ? dgf::diagramLineId(dia) : 0;
    const int lineIdx = (line >= 0 && line < kLineCount) ? line : 0;
    m.dispDia = dia;
    m.dispLine = lineIdx;
    const int stuset = (dia >= 0 && dia < kDiagramCount) ? kStusetblno[dia] : 0;
    MapItem* it = m.items[lineIdx];
    const int itemCount = kItemCount[lineIdx];
    const int mode = gs.stationIntMode;
    for (int k = 0; k < itemCount; ++k) {
        MapItem& item = it[k];
        const int tex = item.tex;
        const bool dotOrMark = (static_cast<uint32_t>(tex - 0x2e0) <= 1u) || (static_cast<uint32_t>(tex - 0x303) <= 3u);
        const int key = stuset ? item.key1 : item.key0;
        const int kslot = (key >= 0 && key < 64) ? key : 63;
        if (!dotOrMark) {
            // a station name label
            if (mode == 3) {
                if (key == a) item.ord = (a != b) ? 100 : maxDisp - 1;
                else item.ord = local[kslot];
            } else {
                if (key == sc.key(tblIdx) && a == b) {
                    item.ord = (sc.key(0) != sc.key(maxDisp - 1)) ? 100 : maxDisp - 1;
                } else if (key == sc.key(startStation)) {
                    item.ord = 100;
                } else {
                    item.ord = local[kslot];
                }
            }
        } else {
            // a station dot or the start / end marker: ordinal from the range, texture from the stop's grade byte
            item.ord = local[kslot];
            if (item.ord != 100) {
                int idx = 0;
                for (int j = 0; j < sc.n; ++j) {
                    if (sc.key(j) == key && j != 0) { idx = j; break; }
                }
                // (a leg run's schedule starts at row legSeqOffset of the diagram's full table: the grade bytes are the diagram's)
                const int row = idx + gs.legSeqOffset;
                const int grade = (dia >= 0 && dia < 78 && row >= 0 && row < 36) ? gs.save.diagrams[dia].station_grade[row] : 0;
                switch (grade) {
                    case 0:
                    case 1:
                        item.tex = lineIdx == 0 ? 0x303 : lineIdx == 1 ? 0x304 : lineIdx == 2 ? 0x305 : 0x306;
                        break;
                    case 2: item.tex = 0x2e0; break;
                    case 3: item.tex = 0x2e1; break;
                    default: break;
                }
            }
        }
    }
    if (p != 1) gs.stIntDispMode = 0;
}

// -- 0x1a1350 getStnameToAllSt_Route_direct(dia, route, &prev, &next): the schedule indices of a route's two ends ------------
// Ghidra and Binary Ninja agree. The route's ends are the station keys in the metadata slots `route` and `route + 1`
// (kDiagramRouteBoundary, metadata +0x20 + route * 4). A key that repeats in the slot list (the Yamanote loops start and end at
// Osaki) is resolved to its n-th occurrence in the schedule, n = the earlier slots holding the same key (the slot walk stops at the
// first -1 slot or at the slot itself; at most slots 0..4). route -1 = the whole diagram: prev 0, next -1, true. A missing key or
// an end not found before the terminator gives -1 (prev) / -1 and false (next); the result is true when both ends resolved.
// The port walks the run's schedule (Sched: runStationSeqKeys = schedule_ptr_14's keys); native_ports.h keeps its own stub of
// this function for getStopStationNo, whose schedule pointer is not the record array.
template <class SchedT>
inline int routeEndIndex(const int* bnd, int route, const SchedT& sc) {
    const int key = bnd[route];                          // *(meta + (route + 8) * 4)
    if (key < 0) return -1;
    int dup = 0;                                         // the earlier slots holding the same key
    for (int j = 0; j < 5; ++j) {                        // slots +0x20 .. +0x30 (slots 1..4: 0x1a13a4 .. 0x1a13c8 / 0x1a143a .. 0x1a1458)
        if (bnd[j] == -1) break;
        if (bnd[j] == key) {
            if (route <= j) break;
            ++dup;
        }
    }
    for (int i = 0; i < sc.n; ++i) {                     // the key walk, -1 at the terminator
        if (sc.key(i) != key) continue;
        if (dup == 0) return i;
        --dup;
    }
    return -1;
}
template <class SchedT>
inline bool getStnameToAllStRoute(int dia, int route, const SchedT& sc, int* prev, int* next) {
    if (route == -1) {
        *prev = 0;
        *next = -1;
        return true;
    }
    // host guard: the original indexes the metadata words directly (route 0..4 reach slot route + 1 <= 5)
    if (dia < 0 || dia >= dgf::kDiagramCount || route < 0 || route > 4) {
        *prev = -1;
        *next = -1;
        return false;
    }
    const int* bnd = dgf::kDiagramRouteBoundary[dia];
    *prev = routeEndIndex(bnd, route, sc);
    *next = routeEndIndex(bnd, route + 1, sc);
    if (*next < 0) return false;
    return *prev != -1;
}

// -- the run's dia_status+0x08 (0x6d3638) -------------------------------------------------------------------------------------
// Get_CopyGameStates 0x1f0790: 0x6d3638 = (loot_states+8 == loot_states+0xc) ? -1 : loot_states+0xc. The route menu writes them:
// inLootMenu 0x1f7cf0 sets +0xc (the cursor) = 0 (0x1f7d76) and +8 = _T_loot_pointstation[row].count - 2 (0x1f7db0); the count is
// written by Tableset_Statin_Yam 0x222380 / _Chu / _Osa / _Tok / _Con (Tablemenu_Create) as the index of the diagram's first -1
// metadata slot (the ELF's static count words are the pre-Tablemenu_Create defaults). Push_LRkey_Proc 0x1f7810 moves the cursor;
// the port has no route menu, so the cursor stays 0: route 0, or -1 (the whole diagram) when the diagram has a single route.
// Original readout at the Osaki start of Yamanote 01 (orig_intro_in2_shots.log): dia04 = 1, dia08 = 0.
inline int defaultDiaRoute(int dia) {
    if (dia < 0 || dia >= dgf::kDiagramCount) return -1;
    int count = 0;
    while (count < 6 && dgf::kDiagramRouteBoundary[dia][count] != -1) ++count;
    const int lootMax = count - 2;                       // loot_states+8
    const int lootCursor = 0;                            // loot_states+0xc
    return lootMax == lootCursor ? -1 : lootCursor;
}

// -- 0x1d80a4 InitStationInt ------------------------------------------------------------------------------------
// stationIntMode: 2 when GameCondition bit 9 (the game-over bit) is set, else (stationStat+8 != 0). The displayed range is the
// route of getDiaStatus()+8 (gs.diaStatus08): -1 = the whole diagram (the first schedule key .. the last one), else the route's
// two ends from getStnameToAllSt_Route_direct (call at 0x1d811e) - Yamanote 01 route 0 = schedule 0 .. 10, 11 stops. nowStation
// counts the stops (schedule mode 1, not the range's first record) from the range start up to and including the leg's start
// station, nextStation = nowStation + 1; with a route, a leg that starts on the route's first key is shown as the first leg (mode 0).
// `departureIntro` = the call of startMapFunc(-1): the departure intro never runs under the game-over condition. In the original the
// retry has cleared GameCondition bit 9 by then (original retry frames, gameover_runs/go2 after_030..after_110: the plain panel with
// letterbox bars and the one-by-one reveal), while the port's copy of the condition word still holds the bit on the first frame of the
// retried run (the Start entry runs inside the host's retry handler), so the intro ignores it.
inline void initStationInt(GameState& gs, bool departureIntro = false) {
    State& m = st();
    const Sched sc = sched(gs);
    m.nowStation = 0;
    m.nextStation = 0;
    const int last = sc.n >= 2 ? sc.n - 1 : 0;           // the terminator walk of the original
    gs.stationIntMode = (!departureIntro && (gs.gameCondition & GameCond::GAME_OVER)) ? 2 : (gs.activeStation != 0 ? 1 : 0);
    const int cur = gs.activeStation;                    // stationStat+8
    const int dia = gs.diagramIndex >= 0 ? gs.diagramIndex : 0;
    int a = 0, b = 0;
    int rs = -1, re = -1;
    if (gs.diaStatus08 != -1) getStnameToAllStRoute(dia, gs.diaStatus08, sc, &rs, &re);
    if (gs.diaStatus08 != -1 && rs >= 0 && re >= 0) {
        // 0x1d8118 .. 0x1d8182: the range of the route (the nowStation walk 0x1d8148 .. 0x1d8162, the mode-0 test 0x1d81f0)
        a = sc.key(rs);
        b = sc.key(re);
        // The original walks on until the first stop after the leg's start (no terminator check); the port stops at the
        // schedule's end (host guard: the original's route run ends at the route's end, GetEndStationMax = re + 1).
        for (int idx = rs; idx < sc.n; ++idx) {
            if (idx <= cur) {
                if (sc.mode(idx) == 1 && idx != rs) ++m.nowStation;
            } else if (sc.mode(idx) == 1) {
                break;
            }
        }
        m.nextStation = m.nowStation + 1;
        if (sc.key(cur) == a && gs.stationIntMode != 2) gs.stationIntMode = 0;
    } else {
        // getDiaStatus()+8 == -1 (and the host fallback when the route's ends are not in the schedule)
        a = sc.key(0);
        b = sc.key(last);
        if (cur >= 0) {
            for (int idx = 0; idx <= cur && idx < sc.n; ++idx) {
                if (sc.mode(idx) == 1 && idx != 0) ++m.nowStation;
            }
        }
        m.nextStation = m.nowStation + 1;
    }
    initStatonInt2(gs, 2, dia, a, b);
    m.ready = true;
}

// -- 0x1d8218 DispStationInt ---------------------------------------------------------------------------------
// The RegSprite the panel passes to entryFastSprite1 (MapDisp()::rsp at 0x5be468: flags 0x8000, depth, x, y, colour lo / hi,
// crop -999 / -999 (the fast path ignores it), scale 0x1000, rotation 0).
inline void drawSprite(int texId, int depth, int x, int y, uint32_t colLo, uint32_t colHi) {
    RegSprite sp{};
    sp.flags = 0x8000u;
    sp.field04 = depth;
    sp.field08 = x;
    sp.field0c = y;
    sp.field10 = static_cast<int32_t>(colLo);
    sp.field14 = static_cast<int32_t>(colHi);
    sp.cropWidth = -999;
    sp.cropHeight = -999;
    sp.field20 = 0x1000;
    sp.field24 = 0x1000;
    sp.field28 = 0;
    entryFastSprite1(nullptr, hudsp::headMem(texId), &sp);
}

// BlackMaskTopBottom()::rp (0x6d54c8): two black bars, flags 0x1000, depth 0x28, x -0x4b .. 0x2a2, colour alpha 0x80.
inline void blackBars(int topEnd, int bottomStart) {
    uint32_t poly[19] = {};
    poly[0] = 0x1000;
    poly[1] = 0x28;
    poly[2] = 0xffffffb5u;
    poly[3] = 0;
    poly[4] = 0x80000000u;
    poly[5] = 0x2a2;
    poly[6] = 0;
    poly[7] = 0x80000000u;
    poly[8] = 0xffffffb5u;
    poly[9] = static_cast<uint32_t>(topEnd);
    poly[10] = 0x80000000u;
    poly[11] = 0x2a2;
    poly[12] = static_cast<uint32_t>(topEnd);
    poly[13] = 0x80000000u;
    entryFastBox1(nullptr, poly);
    poly[3] = static_cast<uint32_t>(bottomStart);
    poly[6] = static_cast<uint32_t>(bottomStart);
    poly[9] = 0x1a5;
    poly[12] = 0x1a5;
    entryFastBox1(nullptr, poly);
}

inline void bars(GameState& gs, int mode, int openCnt) {
    int r2, r8;
    if (mode == 2) {
        r8 = 0x156;
        r2 = 0x4f;
    } else if (mode == 1) {
        int v = openCnt * 3;
        if (v >= 0x50) v = 0x50;
        r2 = v - 1;
        r8 = 0x1a6 - v;
    } else {
        int v = 0x50 - openCnt * 6;
        if (v < 0) v = 0;
        r2 = v - 1;
        r8 = 0x1a6 - v;
    }
    (void)gs;
    blackBars(r2, r8);
}

// The triangle wave of the pulsing items: 0 .. 0x80 .. 0 over 60 counts of the clock.
inline int pulse(int clock) {
    const int r = clock % 0x3c;
    int v = (r << 8) / 0x3c;
    if (v > 0x80) v = 0x100 - v;
    return v;
}

inline void dispStationInt(GameState& gs) {
    State& m = st();
    int& mode = gs.stIntDispMode;
    if (mode == 0 || !m.ready) return;
    bool drawMap = false;
    uint32_t colLo = 0, colHi = 0;
    if (mode == 2) {
        colLo = 0x80646464u;
        colHi = 0;
        drawMap = true;
    } else {
        const int openOld = m.openCnt;
        m.openCnt = openOld + 1;
        if (openOld + 1 == 0x34) {
            const bool wasOpening = (mode == 1);
            if (wasOpening) mode = 2;
            m.openCnt = 0;
            if (!wasOpening) {
                mode = 0;
                return;
            }
            colLo = 0x80646464u;
            colHi = 0;
            drawMap = true;
        } else if (mode != 1) {
            const int a = (0xf - openOld) << 3;                  // closing: fades out over 15 counts
            if (a > 0) {
                colLo = (static_cast<uint32_t>(a) << 24) | 0x646464u;
                colHi = static_cast<uint32_t>(a) >> 8;
                drawMap = true;
            }
        } else if (openOld + 1 > 0x14) {
            const int a = (openOld - 0x13) << 2;                 // opening: fades in after count 0x14
            if (a <= 0x80) {
                colLo = (static_cast<uint32_t>(a) << 24) | 0x646464u;
                colHi = static_cast<uint32_t>(a) >> 8;
            } else {
                colLo = 0x80646464u;
                colHi = 0;
            }
            drawMap = true;
        }
    }
    if (drawMap) {
        const int line = m.dispLine;
        int y0 = kRouteYPos[line];
        if (gs.stationIntMode == 2) y0 -= 0x5a;
        const int x0 = kRouteXPos[line];
        drawSprite(kRouteTxmNo[line], 0x28, x0, y0, colLo, colHi);
        if (mode == 2) {
            m.mapCnt += 1;
            const int imode = gs.stationIntMode;
            int cur = 0;
            if (imode == 0) {
                if (m.mapCnt >= (m.maxDisp + 8) * 0x1e - 2) {
                    m.mapCnt = -1;
                    gs.dispEndFlg += 1;
                    bars(gs, mode, m.openCnt);
                    return;
                }
                cur = m.mapCnt / 0x1e;
            }
            const MapItem* it = m.items[line];
            const int count = kItemCount[line];
            for (int k = 0; k < count; ++k) {
                const MapItem& item = it[k];
                const int ord = item.ord;
                bool draw = false;
                uint32_t lo = 0x80808080u, hi = 0;
                if (imode == 0) {
                    if (ord <= cur && ord <= m.maxDisp) {
                        draw = true;
                        if (m.maxDisp < cur) {
                            const int v = pulse(m.mapCnt - m.maxDisp * 0x1e);
                            lo = (static_cast<uint32_t>(v) << 24) | 0x808080u;
                            hi = static_cast<uint32_t>(v) >> 8;
                        } else if (ord != cur) {
                            lo = 0x80808080u;
                        } else {
                            const int v = ((m.mapCnt % 0x1e) * 0x80) / 0x1e;
                            lo = (static_cast<uint32_t>(v) << 24) | 0x808080u;
                            hi = static_cast<uint32_t>(v) >> 8;
                        }
                    }
                } else if (imode == 3) {
                    if (ord <= m.nextStation) {
                        draw = true;
                        const int v = pulse(m.mapCnt);
                        lo = (static_cast<uint32_t>(v) << 24) | 0x808080u;
                        hi = static_cast<uint32_t>(v) >> 8;
                    }
                } else if (ord <= m.nextStation) {
                    draw = true;
                    if (m.nowStation < ord) {
                        const int v = pulse(m.mapCnt);
                        lo = (static_cast<uint32_t>(v) << 24) | 0x808080u;
                        hi = static_cast<uint32_t>(v) >> 8;
                    }
                }
                if (!draw) continue;
                const int tex = item.tex;
                const bool dot = (static_cast<uint32_t>(tex - 0x303) <= 3u) || (static_cast<uint32_t>(tex - 0x2e0) <= 1u);
                const int variant = dot ? 2 : 0;
                drawSprite(tex, 0x28 - item.trim, item.x + x0 - variant, item.y + y0 - variant, lo, hi);
            }
        }
    }
    // 0x1d8314: the letterbox bars while the panel opens or closes (not in the modes 2 / 3 of the prompt)
    if (static_cast<unsigned>(gs.stationIntMode - 2) < 2u) return;
    bars(gs, mode, m.openCnt);
}

}  // namespace stint
}  // namespace dgf
