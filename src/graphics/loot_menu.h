// loot_menu.h - the route-select page of the original ("Normal Mode / Route select", mn_lootmenu.cpp, the menu task's SubProc 5),
// ported from the original binary (Ghidra and Binary Ninja read side by side for every function below).
//
//   0x1f7cf0 inLootMenu     0x1f9214 procLootMenu   0x1f9108 outLootMenu    0x1f7810 Push_LRkey_Proc
//   0x1fa534 set_train_states   0x1fa590 Destroy_Lootmenu   0x1f0bc8 loot_play (the confirm / cancel dispatch, the host's)
//   0x1f0790 Get_CopyGameStates (the chip -> game_status words, see copyGameStates)
//
// The page opens when a diagram row of the line list is confirmed (MMenu type 0xb..0xf, item available) and shows the train model, the
// route map, the From/To, rank and hi-score text and one chip per route section ("sub-track": the legs between the diagram's
// boundary stations, plus a last chip for the whole route once the diagram has been cleared). Left / Right move the chip cursor,
// the decide key confirms (the chosen chip becomes game_status+0x340 = the section of the run), the cancel key returns to the list.
//
// State words (the original's loot_states block, 0x60b580; the page's other globals are listed at the State members):
//   +0x00 0x60b580  st      0 idle / 2 opening (20 frames) / 3 active / 4 closing / 5 done (loot_play(0) then dispatches)
//   +0x04 0x60b584  cnt     the frame counter of the state
//   +0x08 0x60b588  cmax    the highest chip index (the legs + the whole-route chip)
//   +0x0c 0x60b58c  chip    the chip cursor
//   +0x10 0x60b590  conf    1 confirmed, 2 cancelled
//   +0x14 0x60b594  hiscore the diagram's best score (player data +4)
//   +0x18 0x60b598  rinfo   the Normal / Enjoy flag (1 = "Normal Mode": title 9 + message 3, the .data default; 0 = "Enjoy Mode": title 10 + message 2,
//                           which the confirm answers with the item choice), toggled by the KEY_S bit
//   +0x24 0x60b5a4  sel     written by MenuTask (the confirmed row)       +0x28 0x60b5a8  the conductor flag
//   +0x2c 0x60b5ac  jig     the denied-chip jiggle counter (0x1e frames)
//
// Assets (all through getTxmDatHead): DAT_006dca74 = the US menu pack (CD file 0x15, menu_mem_us.dat) for every sprite of the page.
// The train-name plate (group 4 sprites 0 / 1, the lootrain_states id 291 .. 322 of set_train_states) is not the pack's page: __init_fj's
// ReplaceUsMenuTexture (0x21401c) rebinds those 32 heads to children of Data/OptionMenu.atx ("E231系500番台" for slot 305), see
// graphics/menu_alias_atlas.h.
#pragma once

#include "../gamelogic/libc_rand.h"   // the original's libc rand() stream (one stream with the list opens, the menu photograph ...)
#include "hud_common.h"
#include "../gamelogic/loot_menu_data.h"
#include "../gamelogic/native_ports.h"
#include "../gamelogic/route_menu_data.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {
namespace lootmenu {

using hudsp::RI;
using hudsp::RU;
using hudsp::WI;
using hudsp::WU;
namespace ld = dgf::loot_menu_data;

// -- seams to the host --------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> usHead;          // getTxmDatHead(DAT_006dca74, id)
    std::function<void(int)> sePlay;           // SePlay (0x20185c): SE code -> the audio path
    std::function<void(int)> inTitPut;         // inTitPut(n): the title banner (titputdata row n)
    std::function<void(int)> entryExplainMsg;  // entryExplainMsg(n): the bottom message strip
    std::function<void()> cancelExplainMsg;
    std::function<void()> queueLecture;        // queueLecture(): the lecture hand-off (only the tutorial row; no visual)
    std::function<void()> initMenuPadPut;      // the pad prompt family (no visual on the keyboard / Pi shim runs)
    std::function<void(int)> entryMenuPadPut;
    std::function<void()> cancelMenuPadPut;
    // The 3D train model of the page (initMenuTrainModel 0x1fedb5 / inMenuTrainModel 0x1fef3d / exitMenuTrainModel 0x1fef51 /
    // exitMenuTrainModel_nofree 0x1fef65 / checkMenuTrainModelStatus 0x1feda1): the host owns the model clock (mntrainmodel).
    std::function<void(int)> modelInit;        // initMenuTrainModel(...) for the diagram glo_dia_no (stenflg != 1)
    std::function<void()> modelReenter;        // inMenuTrainModel() (stenflg == 1)
    std::function<void(bool)> modelExit;       // exitMenuTrainModel (false) / exitMenuTrainModel_nofree (true)
    std::function<bool()> modelBusy;           // checkMenuTrainModelStatus() != 0
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

// menuSe (0x20a890): SePlay(2) for id 0, 0x13 for 1, 3 for 2, 7 for 3, 8 for 4, 4 for 5, 0xf for 7, 0xc for 8 and 9.
inline void menuSe(int id) {
    static const int kSe[10] = {2, 0x13, 3, 7, 8, 4, 0, 0xf, 0xc, 0xc};
    if (id < 0 || id > 9 || kSe[id] == 0) return;
    if (hooks().sePlay) hooks().sePlay(kSe[id]);
}

// -- the host inputs of one page (MMenu_GetCurMenuWork + Get_TrainNo + getPlayerData + the Tablemenu_Create tables) -------------
struct Env {
    int menuType = 0xb;                  // menuwk[0]: 0xb..0xe the line menus, 0xf the conductor menu
    int menuSel = 0;                     // menuwk[5] (+0xa): the confirmed row
    int trainNo = 0;                     // Get_TrainNo(): 0 Yamanote, 1 Chuo, 2 Osaka, 3 Tokaido
    const int32_t* pointStation = nullptr;   // _T_loot_pointstation (0x616998): 5 blocks of 0x1e0 bytes, 0x18 per row {count, station glyphs}
    const int32_t* entryName = nullptr;      // _T_loot_entryname (0x6172f8): 5 blocks of 0x190 bytes, 0x14 per row
    const int32_t* player = nullptr;         // getPlayerData(): word 0 = credits, diagram d at byte 4 + 0x4c * d
    const int16_t* starCount = nullptr;      // menuwk+0x2c: the per-row star counts (permit words)
    int menuKey = 0;                     // getMenuKey(0) of this frame (procLootMenu)
};
inline Env& env() {
    static Env e;
    return e;
}

// -- the state ------------------------------------------------------------------------------------------------------------------
// _commandattach (0x54 bytes): +8 the attach group, +0xc its slowdown move, +0x10.. the sprites, +0x50 the sprite count.
struct Attach {
    void* attach = nullptr;
    void* move = nullptr;
    void* spr[16] = {};
    int count = 0;
};

constexpr int kMaxGroups = 13;           // _T_loot_atentry rows
constexpr int kChipRows = 5;             // name_flg / nameen_flg: 5 chips x 10 map labels
constexpr int kMapLabels = 10;

struct State {
    // loot_states
    int st = 0, cnt = 0, cmax = 0, chip = 0, conf = 0, hiscore = 0, w1c = 0, sel = 0, conductor = 0, jig = 0;
    int rinfo = 1;                       // 0x60b598: the .data image holds 1 (ELF word at 0x60b598): "Normal Mode" (title 9 / message 3) until the KEY_S bit toggles it
    int attachMax = 0;                   // loot_attach_max 0x60b5b0
    int gloDiaNo = 0;                    // glo_dia_no 0x6df100
    int stenflg = 0;                     // 0x6df250: 1 while the train model of the page exists
    int arrowFlg[2] = {0, 0};            // 0x6defd8
    int alphaDisCnt = 0;                 // 0x6de9e8: the map-label fade after a chip move
    int sourceCounter = 0;               // Loot_Sourcemove()::source_counter 0x6df264
    // Train_Line_Proc(int)::cource_cnt (0x6df25c) / Train_Cpoint_Proc(int)::cpoint_cnt (0x6df260) are function statics (procLootMenu 0x1f9215; Binary Ninja: the image words are 0, next to source_counter 0x6df264): they start at 0, so the FIRST evaluation of the first visit (counter 1: no
    // reset) finds 0 - 2 < 1 and sets 0x80 instead of stepping 0x80 -> 0x7e; every later visit starts from the 0x80 the page's exit left (the cancel / confirm keys zero the counter and the same pass
    // resets both). Hold msa2 rs_ ev 3604 .. 3928: the map points' glow (16x16 / 16x20 / 32x64 records of the chip's stations) was one step ahead for the whole first visit (alpha 0.486 against 0.502,
    // size 48.86 against 48.19 px); rs2_ (second visit) matched. DGF_LOOT_PULSE_INIT_LEGACY=1 starts at 0x80.
    static int pulseInit() {
        static const int v = std::getenv("DGF_LOOT_PULSE_INIT_LEGACY") ? 0x80 : 0;
        return v;
    }
    int courceCnt = pulseInit();         // Train_Line_Proc(int)::cource_cnt
    int cpointCnt = pulseInit();         // Train_Cpoint_Proc(int)::cpoint_cnt
    int retX = 0, retY = 0;              // Push_Key_Proc()::ret_x / ret_y
    int lootTest[8] = {};                // 0x6df168: the per-chip map-line masks
    int nameFlg[kChipRows][kMapLabels] = {};      // 0x6df188
    int nameenFlg[kChipRows][kMapLabels] = {};    // 0x6df038
    int lootrain[10] = {};               // lootrain_states 0x6df108 (set_train_states)
    int spentry[kMaxGroups][100] = {};   // _T_loot_spentry 0x60b5b8: written at run time, persistent like the original's .data
    bool spentryReady = false;
    Attach attach[kMaxGroups];           // loot_attach 0x6dea40
    Attach arrow[2];                     // loot_arrow 0x6def2c
    Attach map, mapname, mappoint, mappoint2;   // 0x6de9ec, 0x6dee84, 0x6deed8, 0x6defe0
    void* shade[5] = {};                 // loot_shade 0x6df148
    void* arrShade[2] = {};              // loot_arrshade 0x6df160
    void* mapShade[1] = {};              // loot_mapshade 0x6df180
    // game_status words the page writes (Get_CopyGameStates / inLootMenu)
    int gsMode = 0;                      // game_status[0]   (the GameGo mode: 1 begin+freeze, 2 retry, 0)
    int gsTrainNo = 0, gsDia = 0;        // +0x338 (judgment train), +0x33c (the global diagram)
    int gsChip = -1;                     // +0x340: the chosen section (-1 = the whole route)
    bool opened = false;                 // a page is live (between inLootMenu and the free in state 4)
};
inline State& state() {
    static State s;
    return s;
}

inline void ensureSpentry() {
    State& s = state();
    if (s.spentryReady) return;
    for (int g = 0; g < kMaxGroups; ++g)
        for (int i = 0; i < 100; ++i) s.spentry[g][i] = ld::kSpEntryInit[g][i];
    s.spentryReady = true;
}

// The page's sprites are plain sprite-pool records (entrySprite 0x1b1724); a colour word is r | g << 8 | b << 16 | a << 24.
inline void* sprAt(const Attach& a, int j) { return j >= 0 && j < 16 ? a.spr[j] : nullptr; }

// Coating_Color(spr + 0x18, c, k) of the original (0x21f804): corner k, the odd word zeroed.
inline void coat(void* spr, uint32_t c, int k) {
    if (!spr) return;
    Coating_Color(static_cast<char*>(spr) + 0x18, c, k);
}
inline void paint(void* spr, uint32_t c) {
    if (!spr) return;
    Paint_Color(static_cast<char*>(spr) + 0x18, c);
}
// _T_color_lootsel row r: {r, g, b, a}
inline const int32_t* colorRow(int r) { return ld::kColorLootsel[r]; }
inline uint32_t rgbWord(const int32_t* c, uint32_t a) {
    return uint32_t(c[0]) | (uint32_t(c[1]) << 8) | (uint32_t(c[2]) << 16) | a;
}

inline RegSprite baseReg() {
    RegSprite r{};
    r.flags = 0x8000;
    r.field04 = 0;
    r.field08 = -100;                    // 0xffffff9c
    r.field0c = -100;
    r.field10 = 0;
    r.field14 = 0;
    r.cropWidth = 0;
    r.cropHeight = 0;
    r.field20 = 0x1001;
    r.field24 = 0x1001;
    r.field28 = 0;
    return r;
}

inline void* makeSprite(int id, const RegSprite& reg) {
    void* head = hooks().usHead ? hooks().usHead(id) : nullptr;
    if (!head) return nullptr;
    return entrySprite(nullptr, head, &reg);
}

// entrySprAttachID(-1, x, y, n) + entrySprMoveSlowdown(group, group + 4, *group, group[1], 0.2): the group waits at its start
// position (the target is the start) until Position_Set retargets it.
inline void newAttach(Attach& a, int x, int y, int count) {
    a.count = count;
    for (void*& p : a.spr) p = nullptr;
    a.attach = entrySprAttachID(-1, x, y, count);
    auto* g = static_cast<dgf::gfx::SprAttachGroup*>(a.attach);
    a.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;   // 0x3e4ccccd
}
inline void attachSprite(Attach& a, int j, void* spr, int dx, int dy) {
    if (j >= 0 && j < 16) a.spr[j] = spr;
    if (spr) setSprAttach(a.attach, j, spr, dx, dy);
}
// Position_Set (0x21f83c): retarget the group's move.
inline void positionSet(Attach& a, int x, int y) {
    if (a.move) setSprMoveTo(a.move, x, y);
}
// Free_Attach (0x21f87c): cancelSprite on every sprite slot, then cancelSprAttach + cancelSprMove (the port also frees the
// host-owned sub array of the group).
inline void freeAttach(Attach& a, int n) {
    for (int j = 0; j < n && j < 16; ++j)
        if (a.spr[j]) cancelSprite(&a.spr[j]);
    if (a.attach) {
        auto* g = static_cast<dgf::gfx::SprAttachGroup*>(a.attach);
        if (g->sub_ptr) {
            std::free(g->sub_ptr);
            g->sub_ptr = nullptr;
        }
        cancelSprAttach(&a.attach);
    }
    if (a.move) cancelSprMove(&a.move);
}
// Entry_Shadow (0x21f848): shade group of sprite `sprIdx` into list[idx], alpha p5 with the ramp p5 / p6.
inline void entryShadow(Attach& a, int idx, int sprIdx, void** list, int p5, int p6) {
    void* sh = reinterpret_cast<void*>(entrySprShade(sprAt(a, sprIdx), p6));
    list[idx] = sh;
    shadeAlpha(sh, p5, p5 / p6);
}
// Free_Shade (0x21f8b4)
inline void freeShade(void** list, int n) {
    for (int i = 0; i < n; ++i)
        if (list[i]) cancelSprShade(&list[i]);
}

// set_train_states (0x1fa534, called by __MM_menuclose when the row is confirmed): the text glyph words of the page from
// _T_loot_entryname[line][row].
inline void setTrainStates(const int32_t* entryName, int line, int row) {
    State& s = state();
    if (!entryName) return;
    const int32_t* n = entryName + (line * 0x190 + row * 0x14) / 4;
    s.lootrain[0] = s.lootrain[1] = n[2];
    s.lootrain[6] = s.lootrain[7] = n[0];
    s.lootrain[2] = s.lootrain[3] = n[3];
    s.lootrain[4] = s.lootrain[5] = n[4];
    s.lootrain[8] = s.lootrain[9] = n[1];
}

// the player record word (getPlayerData() + dia * 0x4c + off)
inline int playerWord(int dia, int off) {
    const Env& e = env();
    return e.player ? e.player[(dia * 0x4c + off) / 4] : 0;
}
// _T_loot_pointstation word: byte offset from the table base
inline int pointWord(int byteOff) {
    const Env& e = env();
    return e.pointStation ? e.pointStation[byteOff / 4] : 0;
}
// DGF_DiagramMetadata +0x28 (boundary_2_28) of a diagram: the word 10 of the 18-word metadata record (-1 = at most two boundaries).
inline int routeBoundary2(int dia) {
    return dia >= 0 && dia < 78 ? route_menu_data::kMetadata[dia][10] : -1;
}

// -- inLootMenu (0x1f7cf0) ------------------------------------------------------------------------------------------------------
// Builds the page: the 13 attach groups (0-7 the labels and texts, 8+ the chips), the two edge arrows, the route map, the map labels
// and points, then starts the train model and the title / message. Leaves loot_states = 2 (opening) and cnt = 0.
inline void inLootMenu() {
    State& s = state();
    const Env& e = env();
    ensureSpentry();
    int(&sp)[kMaxGroups][100] = s.spentry;
    const int type = e.menuType;
    const int sel = e.menuSel;
    const int trainNo = e.trainNo;                 // Get_TrainNo()

    // the global diagram of the row (glo_dia_no, 0x1f7d02..)
    int glo = s.gloDiaNo;
    switch (type) {
    case 0xb: glo = sel; break;
    case 0xc: {
        int u = 4;
        if (sel < 4) u = (sel != 3 && sel != 2) ? (sel == 1 ? 1 : 0) : sel;
        glo = u + sel + 0xb;
        break;
    }
    case 0xd: glo = sel + 0x1e; break;
    case 0xe: glo = sel + 0x2b; break;
    case 0xf: glo = sel + 0x3d; break;
    default: break;
    }
    s.gloDiaNo = glo;
    const int count = (type == 0xf) ? pointWord(sel * 0x18 + 0x780) : pointWord(trainNo * 0x1e0 + sel * 0x18);   // iVar9
    s.arrowFlg[0] = s.arrowFlg[1] = 0;
    s.jig = 0;
    s.chip = 0;
    s.cnt = 1;
    s.cmax = count - 2;                            // DAT_0060b588
    s.attachMax = count + 7;                       // loot_attach_max
    sp[4][5] = sel + 0x1b4;                        // _T_loot_spentry._1620_4_ (overwritten by lootrain_states for sprites 0 / 1)
    s.st = 2;                                      // loot_states = 2
    s.hiscore = playerWord(glo, 4);                // DAT_0060b594

    // the chips: station glyphs and colours into the _T_loot_spentry groups 8.. (one per leg of the diagram)
    {
        const int tn = (type == 0xf) ? 4 : trainNo;
        const int off = tn * 0x1e0 + sel * 0x18;
        int legs;
        if (pointWord(off) < 2) {
            legs = 0;
        } else {
            legs = pointWord(off) - 1;
            sp[8][5] = pointWord(off + 4);         // _T_loot_spentry._3220_4_
            sp[8][15] = pointWord(off + 8);        // ._3260_4_
            sp[8][4] = playerWord(glo, 0x30) == 1 ? 0xd : 0xe;     // ._3216_4_
            if (legs > 1) {
                sp[9][15] = pointWord(off + 0xc);  // ._3660_4_
                sp[9][4] = playerWord(glo, 0x34) == 1 ? 0xd : 0xe; // ._3616_4_
                sp[9][5] = sp[8][15];              // ._3620_4_
                if (legs > 2) {
                    sp[10][15] = pointWord(off + 0x10);            // ._4060_4_
                    sp[10][4] = playerWord(glo, 0x38) == 1 ? 0xd : 0xe;   // ._4016_4_
                    sp[10][5] = sp[9][15];         // ._4020_4_
                    if (legs > 3) {
                        sp[11][15] = pointWord(off + 0x14);        // ._4460_4_
                        sp[11][5] = sp[10][15];    // ._4420_4_
                        sp[11][4] = playerWord(glo, 0x3c) == 1 ? 0xd : 0xe;   // ._4416_4_
                    }
                }
            }
        }
        if (s.cmax < 1) {
            if (s.cmax == 0) sp[8][4] = playerWord(glo, 0x44) == 1 ? 0xc : 0xe;
        } else {
            // the last chip = the whole route (first - last station); locked (colour 0xf) while the diagram is not cleared
            const int avail = playerWord(glo, 0x48);
            const int g = legs + 8;
            const int last = pointWord(tn * 0x1e0 + sel * 0x18 + (legs + 1) * 4);
            ++s.attachMax;
            if (g < kMaxGroups) {
                sp[g][5] = pointWord(tn * 0x1e0 + sel * 0x18 + 4);
                sp[g][15] = last;
                if (avail == 0) sp[g][4] = playerWord(glo, 0x44) == 1 ? 0xc : 0xe;
                else if (avail == 1) sp[g][4] = 0xf;
            }
        }
    }
    if (s.attachMax > kMaxGroups) s.attachMax = kMaxGroups;

    // the attach groups
    for (int i = 0; i < s.attachMax; ++i) {
        const int32_t* at = ld::kAtEntry[i];
        int cnt = at[4];
        int xoff = 0;
        if (i == 6) {
            cnt = (e.starCount ? int(e.starCount[sel]) : 0) << 1;     // the star count of the row (permit word) x 2 (star + shadow)
        } else if (i == 7) {
            // the hi-score figures (units first, each with its shadow), left aligned by dropping the leading zeros
            const int hi = s.hiscore;
            const int d1 = hi / 10, d2 = d1 / 10, d3 = d2 / 10, d4 = d3 / 10, d5 = d4 / 10;
            sp[7][10] = sp[7][15] = hi % 10 + 8;
            sp[7][20] = sp[7][25] = d1 % 10 + 8;
            sp[7][30] = sp[7][35] = d2 % 10 + 8;
            sp[7][40] = sp[7][45] = d3 % 10 + 8;
            sp[7][50] = sp[7][55] = d4 % 10 + 8;
            sp[7][60] = sp[7][65] = d5 % 10 + 8;
            if (hi / 100000 == 0) {
                if (hi / 10000 == 0) {
                    if (hi / 1000 == 0) {
                        if (hi / 100 == 0) {
                            if (d1 == 0) { cnt -= 10; xoff = -0x46; }
                            else { cnt -= 8; xoff = -0x38; }
                        } else { cnt -= 6; xoff = -0x2a; }
                    } else { cnt -= 4; xoff = -0x1c; }
                } else { cnt -= 2; xoff = -0xe; }
            }
        }
        Attach& a = s.attach[i];
        newAttach(a, at[2], at[3], cnt);
        a.count = cnt;
        RegSprite reg = baseReg();
        for (int j = 0; j < cnt && j < 16; ++j) {
            int id;
            if (i == 4) id = (j < 2) ? s.lootrain[j] : sp[4][j * 5];
            else if (i == 5) id = (j < 8) ? s.lootrain[2 + j] : sp[5][j * 5];
            else id = sp[i][j * 5];
            reg.field04 = sp[i][j * 5 + 1];
            void* spr = makeSprite(id, reg);
            attachSprite(a, j, spr, sp[i][j * 5 + 2] + xoff, sp[i][j * 5 + 3]);
        }
        if (i > 7) {
            // the chip background: the four corner colours of its colour index, alpha 0x80; the shade group behind it
            const int ci = sp[i][4];
            for (int k = 0; k < 4; ++k) coat(a.spr[0], rgbWord(colorRow(ci * 4 + k), 0x80000000u), k);
            entryShadow(a, i - 8, 0, s.shade, 0x40, 5);
        }
    }

    // the two edge arrows (_T_loot_atarrow / _T_loot_sparrow): the teal corner colours 0x40ffdc00 / 0x40502a00
    for (int k = 0; k < 2; ++k) {
        Attach& a = s.arrow[k];
        const int32_t* at = ld::kAtArrow[k];
        newAttach(a, at[2], at[3], at[4]);
        a.count = at[4];
        if (a.count > 0) {
            RegSprite reg = baseReg();
            reg.field10 = static_cast<int32_t>(0x80808000u);
            reg.field04 = ld::kSpArrow[k][1];
            void* spr = makeSprite(ld::kSpArrow[k][0], reg);
            a.spr[0] = spr;
            if (spr) {
                WU(spr, 0x30, 0x40ffdc00u); WU(spr, 0x34, 0);
                WU(spr, 0x38, 0x40ffdc00u); WU(spr, 0x3c, 0);
                WU(spr, 0x40, 0x40502a00u); WU(spr, 0x44, 0);
                WU(spr, 0x48, 0x40502a00u); WU(spr, 0x4c, 0);
                setSprAttach(a.attach, 0, spr, 0, 0);
            }
        }
        if (k == 0) entryShadow(a, 0, 0, s.arrShade, 0x40, 5);
    }
    if (s.cmax > 1) {
        positionSet(s.arrow[1], 0x208, 0x162);
        s.arrowFlg[1] = 1;
    }
    entryShadow(s.arrow[1], 1, 0, s.arrShade, 0x40, 5);

    // the per-chip map-line masks (_T_loot_mapstation); the whole-route chip takes their union
    for (int k = 0; k < 5; ++k) s.lootTest[k] = 0;
    if (s.cmax >= 0) {
        const int row = (type == 0xf) ? 80 + sel : sel + trainNo * 20;
        const int32_t* ms = ld::kMapStation[row];
        uint32_t u = uint32_t(ms[0]);
        s.lootTest[0] = ms[0];
        if (s.cmax > 0) {
            s.lootTest[1] = ms[1];
            u |= uint32_t(ms[1]);
            if (s.cmax > 1) {
                s.lootTest[2] = ms[2];
                u |= uint32_t(ms[2]);
                if (s.cmax > 2) {
                    s.lootTest[3] = ms[3];
                    u |= uint32_t(ms[3]);
                }
            }
            s.lootTest[s.cmax + 1] = int(u);
            s.cmax = s.cmax + 1;
        }
    }

    // the route map (_T_loot_atmap / _T_loot_spmap): sprite 0 = the base map (0x404040), the others = the line sections (hidden until painted)
    {
        const int32_t* am = ld::kAtMap[trainNo];
        newAttach(s.map, am[2], am[3], am[4]);
        s.map.count = am[4];
        RegSprite reg = baseReg();
        for (int j = 0; j < s.map.count && j < 16; ++j) {
            const int32_t* sm = &ld::kSpMap[trainNo][j * 5];
            reg.field04 = sm[1];
            reg.field10 = j == 0 ? static_cast<int32_t>(0x80404040u) : 0;
            void* spr = makeSprite(sm[0], reg);
            attachSprite(s.map, j, spr, sm[2], sm[3]);
        }
        positionSet(s.map, am[0], am[1]);
        entryShadow(s.map, 0, 0, s.mapShade, 0x60, 3);
    }

    // which map labels (name_flg) and points (nameen_flg) belong to each chip
    {
        std::memset(s.nameFlg, 0, sizeof(s.nameFlg));
        std::memset(s.nameenFlg, 0, sizeof(s.nameenFlg));
        const int T = trainNo;                     // uVar14
        const int rowT = (type == 0xf) ? 4 : trainNo;
        const int M = rowT * 100 + sel * 5;        // the _T_loot_mapname word base of the row
        auto mapname = [&](int idx) { return idx >= 0 && idx < 500 ? ld::kMapName[idx / 5][idx % 5] : 0; };
        auto setName = [&](int c, int label) {
            if (c >= 0 && c < kChipRows && label >= 0 && label < kMapLabels) s.nameFlg[c][label] = 1;
        };
        for (int c = 0; c <= s.cmax && c < kChipRows; ++c) {
            const uint32_t mask = uint32_t(s.lootTest[c]);
            int* en = s.nameenFlg[c];
            if (mask == 0 && c != 0) {
                for (int k = 0; k < kMapLabels; ++k) s.nameFlg[c][k] = en[k] = 1;
            } else if (T == 1) {                   // Chuo
                for (int b = 0; b < 9; ++b) {
                    if (!(mask & (1u << b))) continue;
                    en[b] = 1; en[b + 1] = 1;
                    if (b == 7 || b == 8) {
                        for (int k = 5; k <= 8; ++k) s.nameFlg[c][k] = 1;
                        en[1] = 1;
                        if (b == 8) { en[7] = 0; break; }
                    }
                }
            } else if (T == 0 || T == 2) {         // Yamanote / Osaka (the loop lines)
                for (int b = 0; b < 9; ++b) {
                    if (!(mask & (1u << b))) continue;
                    en[b] = 1; en[b + 1] = 1;
                    if (b == 5) { en[0] = 1; en[6] = 0; }
                    else if (b == 8) break;
                }
            } else if (T == 3) {                   // Tokaido
                for (int b = 0; b < 9; ++b) {
                    if (!(mask & (1u << b))) continue;
                    en[b] = 1; en[b + 1] = 1;
                    if (b == 7) { en[0] = 1; en[8] = 0; }
                    else if (b == 8) break;
                }
            } else {                               // any other train number: the plain scan
                for (int b = 0; b < 9; ++b) {
                    if (!(mask & (1u << b))) continue;
                    en[b] = 1; en[b + 1] = 1;
                    if (b == 8) break;
                }
            }
            // the two end stations of the chip's section get their labels
            setName(c, mapname(M + c));
            setName(c, mapname(M + c + 1));
            const bool special = type == 0xf ? sel == 1 : type == 0xc;
            if (special) {
                if (en[0] == 1) en[8] = 1;
                if (type != 0xf && sel == 0) {     // Chuo row 0: the head words of both tables are rewritten
                    s.nameFlg[0][0] = 1; s.nameFlg[0][1] = 0; s.nameFlg[0][2] = 0; s.nameFlg[0][3] = 0;
                    s.nameFlg[0][4] = s.nameFlg[0][5] = s.nameFlg[0][6] = s.nameFlg[0][7] = 0;
                    s.nameenFlg[0][0] = 1; s.nameenFlg[0][1] = 0; s.nameenFlg[0][7] = 0;
                }
            }
        }
        const int top = s.cmax > 0 ? s.cmax : 0;
        if (top != 0 && top < kChipRows) {         // the whole-route chip: its first and last station only
            std::memset(s.nameFlg[top], 0, sizeof(s.nameFlg[top]));
            setName(top, mapname(M));
            setName(top, mapname(M + top));
        }
    }

    // the map labels (_T_loot_spmapname / _T_loot_atmapname) and the map points (_T_loot_spmappoint): the static dots (mappoint) and
    // the pulsing rings (mappoint2) share one sprite list
    {
        const int32_t* an = ld::kAtMapName[trainNo];
        newAttach(s.mapname, an[2], an[3], an[4]);
        s.mapname.count = an[4];
        RegSprite reg = baseReg();
        for (int j = 0; j < s.mapname.count && j < 16; ++j) {
            const int32_t* sm = &ld::kSpMapName[trainNo][j * 5];
            reg.field04 = sm[1];
            void* spr = makeSprite(sm[0], reg);
            attachSprite(s.mapname, j, spr, sm[2], sm[3]);
        }
        positionSet(s.mapname, an[0], an[1]);
        for (Attach* a : {&s.mappoint, &s.mappoint2}) {
            RegSprite pr = baseReg();
            pr.cropWidth = 8;
            pr.cropHeight = 8;
            newAttach(*a, an[2], an[3], an[4]);
            a->count = an[4];
            for (int j = 0; j < a->count && j < 16; ++j) {
                const int32_t* sm = &ld::kSpMapPoint[trainNo][j * 5];
                pr.field04 = sm[1];
                void* spr = makeSprite(sm[0], pr);
                attachSprite(*a, j, spr, sm[2], sm[3]);
            }
            positionSet(*a, an[0], an[1]);
        }
    }

    // the 3D train model (stenflg == 1: the model of the previous page is still alive)
    if (s.stenflg == 1) {
        if (hooks().modelReenter) hooks().modelReenter();
    } else {
        if (hooks().modelInit) hooks().modelInit(glo);
    }
    s.stenflg = 1;
    if (type == 0xf || sel == 0) s.rinfo = 1;
    if (hooks().initMenuPadPut) hooks().initMenuPadPut();
    if (type != 0xf && sel == 0) {
        if (hooks().inTitPut) hooks().inTitPut(9);
        if (hooks().entryExplainMsg) hooks().entryExplainMsg(0xe);
    } else if (s.rinfo != 0) {
        if (hooks().inTitPut) hooks().inTitPut(9);
        if (hooks().entryExplainMsg) hooks().entryExplainMsg(type == 0xf ? 1 : 3);
    } else {
        if (hooks().inTitPut) hooks().inTitPut(10);
        if (hooks().entryExplainMsg) hooks().entryExplainMsg(2);
    }
    const int boundary2 = routeBoundary2(glo);
    // loot_states+0x24 / +0x28, written by MenuTask (0x1ef81c) before loot_play: the line lists store the row (and a 0 conductor flag),
    // the conductor list sets the conductor flag
    if (type == 0xf) s.conductor = 1;
    else { s.sel = sel; s.conductor = 0; }
    if (type == 0xf) {
        if (hooks().entryMenuPadPut) hooks().entryMenuPadPut(boundary2 == -1 ? 2 : 0x15);
        if (hooks().queueLecture) hooks().queueLecture();
    } else {
        s.conductor = 0;                           // DAT_0060b5a8
        if (hooks().entryMenuPadPut) hooks().entryMenuPadPut(boundary2 != -1 ? 7 : (sel != 0 ? 8 : 2));
        if (sel == 0 && hooks().queueLecture) hooks().queueLecture();
    }
    s.cnt = 0;
    s.opened = true;
}

// -- Push_LRkey_Proc (0x1f7810): the chip cursor moved ----------------------------------------------------------------------------
// Slides the chip strip (three chips visible at x = 97 / 237 / 377, the others parked at 600 or -300), blanks the map, retargets the
// two edge arrows and re-lights the points of the new chip.
inline void pushLRkeyProc(uint32_t key) {
    State& s = state();
    const int attachMax = s.attachMax;
    const int dir = (key & 0x8000u) ? -1 : ((key & 0x2000u) == 0 ? -1 : 1);
    s.alphaDisCnt = 1;
    s.chip += dir;
    const int c = s.chip, m = s.cmax;
    int w;                                         // iVar6: the first visible chip
    if (c < 2) w = 0;
    else if (c == m) w = c - 2;
    else w = c - 1;
    auto setX = [&](int g, int x) {
        if (auto* mv = static_cast<dgf::SprMoveEntry*>(s.attach[g].move)) {
            mv->tgtX = x;
            mv->done = 0;
        }
    };
    if (attachMax > 8) {
        const int lim = m + 5;
        if (w == 0) {
            int x = 0x61;
            for (int g = 8; g < attachMax; ++g) { setX(g, g < 0xb ? x : 600); x += 0x8c; }
        } else if (w == m - 2) {
            int x = (2 - m) * 0x8c + 0x61;
            for (int g = 8; g < attachMax; ++g) { setX(g, lim < g ? x : -300); x += 0x8c; }   // 0xfffffed4
        } else {
            int x = w * -0x8c + 0x61;
            for (int g = 8; g < attachMax; ++g) {
                if (w + 7 < g) setX(g, (w + 10 < g) ? 600 : x);
                else setX(g, -300);
                x += 0x8c;
            }
        }
    }
    for (int k = 1; k < s.map.count; ++k) paint(s.map.spr[k], 0);
    for (int k = 0; k < s.mapname.count; ++k) paint(s.mapname.spr[k], 0);
    for (int k = 0; k < s.mappoint.count; ++k) paint(s.mappoint.spr[k], 0);

    // the edge arrows (0x1f7946 .. 0x1f7982): the left one shows once chips are scrolled off to the left, the right one while chips
    // are off to the right
    const bool leftKey = (key & 0x2000u) == 0;
    bool done = false;
    if (leftKey) {
        if (c != 0) {
            if (c < 2 || ((c == m ? c - 2 : c - 1) == 0)) {
                positionSet(s.arrow[0], -0x28, 0x162);
                s.arrowFlg[0] = 0;
            }
            const int v6 = c < 2 ? 2 : (m != c ? c + 1 : m);
            if (v6 < m) {
                positionSet(s.arrow[1], 0x208, 0x162);
                s.arrowFlg[1] = 1;
            }
        } else {
            if (m == 0 || m - 2 != 0) done = true;           // 0x1f797c
            else {
                positionSet(s.arrow[1], 0x26c, 0x162);
                s.arrowFlg[1] = 0;
                done = true;
            }
        }
    }
    if (!done) {
        if (c == m) {
            // nothing: the last chip leaves both arrows as they are
        } else if (c < 2) {
            if (m - 2 == 0) {
                positionSet(s.arrow[1], 0x26c, 0x162);
                s.arrowFlg[1] = 0;
            }
        } else {
            positionSet(s.arrow[0], 0x26, 0x162);
            s.arrowFlg[0] = 1;
            if (m - 2 == c - 1) {
                positionSet(s.arrow[1], 0x26c, 0x162);
                s.arrowFlg[1] = 0;
            }
        }
    }
    // the ring points of the new chip
    for (int k = 0; k < s.mappoint2.count; ++k) paint(s.mappoint2.spr[k], 0);
    for (int k = 0; k < s.mappoint2.count && k < kMapLabels; ++k)
        if (c >= 0 && c < kChipRows && s.nameenFlg[c][k] == 1) paint(s.mappoint2.spr[k], 0x80808080u);
}

// -- outLootMenu (0x1f9108): park everything off screen ------------------------------------------------------------------------------
inline void outLootMenu() {
    State& s = state();
    const int t = env().trainNo;
    for (int i = 0; i < s.attachMax; ++i) {
        const int x = i < 8 ? ld::kAtEntry[i][2] : -0x1b8 + 0x96 * i;
        const int y = i < 8 ? ld::kAtEntry[i][3] : 0x16c;
        positionSet(s.attach[i], x, y);
    }
    if (s.arrowFlg[0] == 1) positionSet(s.arrow[0], -0x28, 0x162);
    if (s.arrowFlg[1] == 1) positionSet(s.arrow[1], 0x26c, 0x162);
    positionSet(s.map, ld::kAtMap[t][2], ld::kAtMap[t][3]);
    const int bx = ld::kAtMapName[t][2], by = ld::kAtMapName[t][3];
    positionSet(s.mapname, bx, by);
    positionSet(s.mappoint, bx, by);
    positionSet(s.mappoint2, bx, by);
}

// Destroy_Lootmenu (0x1fa590) and the free of procLootMenu state 4: every sprite, group, shade of the page.
inline void freePage() {
    State& s = state();
    freeShade(s.shade, 5);
    freeShade(s.arrShade, 2);
    freeShade(s.mapShade, 1);
    freeAttach(s.mappoint2, s.mapname.count);
    freeAttach(s.mappoint, s.mapname.count);
    freeAttach(s.mapname, s.mapname.count);
    freeAttach(s.map, s.map.count);
    for (int i = 0; i < s.attachMax; ++i) {
        if (i < 2) freeAttach(s.arrow[i], s.arrow[i].count);
        freeAttach(s.attach[i], s.attach[i].count);
    }
    s.opened = false;
}

// -- procLootMenu (0x1f9214): the per-frame proc (returns 1 on the frame the page has been freed) ------------------------------
inline int procLootMenu() {
    State& s = state();
    const Env& e = env();
    if (s.st == 0) return 0;
    const int type = e.menuType, sel = e.menuSel;

    // the label colour ramp shared by the map labels / points: the colour row of index 0 with the alpha lowered by 5 per frame left
    auto rampLabels = [&](const Attach& a, int (*flags)[kMapLabels], int behind) {
        for (int i = 0; i < a.count; ++i) {
            if (i < kMapLabels && flags[s.chip][i] == 1) {
                for (int k = 0; k < 4; ++k) {
                    const int32_t* c = colorRow(k);
                    const float f = static_cast<float>(c[3] + behind * -5);
                    uint32_t aw = 0x20000000u;
                    if (0x1f < static_cast<int>(f)) aw = static_cast<uint32_t>(static_cast<int>(f)) << 24;
                    coat(a.spr[i], (uint32_t(c[2]) << 16) | (uint32_t(c[1]) << 8) | uint32_t(c[0]) | aw, k);
                }
            }
        }
    };
    // the chip recolour after a move: 0.8 of the colour, the cursor's chip 1.5 (float -> truncated)
    auto recolorChips = [&]() {
        for (int g = 8; g < s.attachMax; ++g) {
            const int ci = s.spentry[g][4];
            const float scale = (g == s.chip + 8) ? 1.5f : 0.79999995f;
            for (int k = 0; k < 4; ++k) {
                const int32_t* c = colorRow(ci * 4 + k);
                const uint64_t r = static_cast<uint64_t>(static_cast<float>(c[0]) * scale);
                const uint64_t gg = static_cast<uint64_t>(static_cast<float>(c[1]) * scale);
                const uint64_t b = static_cast<uint64_t>(static_cast<float>(c[2]) * scale);
                coat(s.attach[g].spr[0], uint32_t(r) | 0x80000000u | (uint32_t(gg) << 8) | (uint32_t(b) << 16), k);
            }
        }
    };

    if (s.st == 3) {
        if (s.alphaDisCnt != 0) {
            rampLabels(s.mapname, s.nameFlg, 0x14 - s.alphaDisCnt);
            ++s.alphaDisCnt;
            if (s.alphaDisCnt > 0x13) s.alphaDisCnt = 0;
        }
        const uint32_t key = uint32_t(e.menuKey);
        bool to9340 = false;
        if (s.jig < 1) {
            if (key & 0x20u) {                       // decide
                if (playerWord(s.gloDiaNo, 0x48) == 0 || s.chip != s.cmax || s.chip < 2) {
                    menuSe(2);
                    s.st = 4;
                    s.cnt = 0;
                    s.conf = 1;
                    if (hooks().cancelExplainMsg) hooks().cancelExplainMsg();
                } else {
                    menuSe(4);                       // the locked whole-route chip: refuse and jiggle
                    s.jig = 0x1e;
                }
            } else if (key & 0x40u) {                // cancel
                menuSe(3);
                s.st = 4;
                s.conf = 2;
                s.cnt = static_cast<int>(key & 0x20u);
                if (hooks().cancelExplainMsg) hooks().cancelExplainMsg();
                // CancelDiaDecisionGameData() (the sound-effect queue of the diagram, no visual)
            } else if (key & 0x8000u) {              // left
                if (s.chip >= 1) {
                    menuSe(1);
                    pushLRkeyProc(key);
                    s.cnt = 0;
                    if (s.attachMax > 8) recolorChips();
                    else to9340 = true;
                }
            } else if (key & 0x2000u) {              // right
                if (s.chip < s.cmax) {
                    menuSe(1);
                    pushLRkeyProc(key);
                    s.cnt = 0;
                    if (s.attachMax < 9) to9340 = true;
                    else recolorChips();
                }
            } else if ((key << 0x1b) & 0x80000000u) {   // the KEY_S bit (0x10): the route-info panel toggle
                if (type != 0xf && sel != 0) {
                    menuSe(1);
                    if (s.rinfo == 0) {
                        s.rinfo = 1;
                        if (hooks().entryExplainMsg) hooks().entryExplainMsg(3);
                        if (hooks().inTitPut) hooks().inTitPut(9);
                    } else {
                        s.rinfo = 0;
                        if (hooks().entryExplainMsg) hooks().entryExplainMsg(2);
                        if (hooks().inTitPut) hooks().inTitPut(10);
                    }
                }
            }
        } else {
            // the refused chip jiggles for 0x1e frames: +-1 on the group origin from its resting position
            Attach& cg = s.attach[s.cmax + 8];
            auto* g = static_cast<dgf::gfx::SprAttachGroup*>(cg.attach);
            if (g) {
                if (s.jig == 0x1e) {
                    s.retX = g->base_x;
                    s.retY = g->base_y;
                    coat(cg.spr[0], 0x80505aa2u, 0);
                    coat(cg.spr[0], 0x800f1933u, 1);
                    coat(cg.spr[0], 0x80505aa2u, 2);
                    coat(cg.spr[0], 0x800f1933u, 3);
                    if (s.cmax < 5 && s.shade[s.cmax]) cancelSprShade(&s.shade[s.cmax]);
                } else {
                    g->base_x = s.retX;
                    g->base_y = s.retY;
                }
                switch (libcrand::stream().next() % 9) {           // the NEON lane adds of 0x1f9380..: (-1,+1) (0,+1) (+1,+1) (-1,0) - (+1,0) (-1,-1) (0,-1) (+1,-1)
                case 0: g->base_x -= 1; g->base_y += 1; break;
                case 1: g->base_y += 1; break;
                case 2: g->base_x += 1; g->base_y += 1; break;
                case 3: g->base_x -= 1; break;
                case 5: g->base_x += 1; break;
                case 6: g->base_x -= 1; g->base_y -= 1; break;
                case 7: g->base_y -= 1; break;
                case 8: g->base_x += 1; g->base_y -= 1; break;
                default: break;
                }
            }
            if (--s.jig < 1) {
                if (g) {
                    g->base_x = s.retX;
                    g->base_y = s.retY;
                }
                s.jig = 0;
                const int ci = s.spentry[s.cmax + 8][4];
                for (int k = 0; k < 4; ++k) coat(cg.spr[0], rgbWord(colorRow(ci * 4 + k), 0x80000000u), k);
                if (s.cmax < 5) {
                    s.shade[s.cmax] = reinterpret_cast<void*>(entrySprShade(cg.spr[0], 5));
                    shadeAlpha(s.shade[s.cmax], 0x40, 0xc);
                }
            }
        }
        // LAB_001f9336 / LAB_001f9340: the line sections pulse with cource_cnt (the alpha of the lit sections)
        if (to9340) s.courceCnt = 0x80;
        else if (s.cnt == 0 || (s.courceCnt -= 2) < 1) s.courceCnt = 0x80;
        for (int b = 0; b < 9; ++b)
            if ((s.lootTest[s.chip] >> b) & 1)
                paint(s.map.spr[b + 1], (uint32_t(s.courceCnt) << 24) | 0x808080u);
        // the map points of the chip pulse: a growing ring (scale 0x1000 + (0x80 - cpoint_cnt) * 0x32) that fades out
        if (s.cnt == 0 || (s.cpointCnt -= 2) < 1) s.cpointCnt = 0x80;
        for (int i = 0; i < s.mappoint.count; ++i) {
            if (i < kMapLabels && s.nameenFlg[s.chip][i] == 1) {
                void* sp = s.mappoint.spr[i];
                if (!sp) continue;
                const int sc = (0x80 - s.cpointCnt) * 0x32 + 0x1000;
                WI(sp, 0x5c, sc);
                WI(sp, 0x60, sc);
                WI(sp, 0x54, RI(sp, 0x20) / 2);
                WI(sp, 0x58, RI(sp, 0x24) / 2);
                paint(sp, (uint32_t(s.cpointCnt) << 24) | 0x808080u);
            }
        }
        // Loot_Sourcemove: the striped bars of group 3 scroll (source offsets of sprites 0 / 1 / 4 / 5 and the y offsets of the
        // attach slots 2 / 3)
        {
            Attach& a3 = s.attach[3];
            int v1, v2, v3;
            if (s.sourceCounter + 2 < 200) {
                v1 = 0xc6 - s.sourceCounter;
                v2 = 0xee - s.sourceCounter;
                v3 = 0x10c - s.sourceCounter;
                s.sourceCounter += 2;
            } else {
                v3 = 0x10e;
                v2 = 0xf0;
                v1 = 200;
                s.sourceCounter = 0;
            }
            const int ctr = s.sourceCounter;
            if (a3.spr[0]) { WI(a3.spr[0], 0x2c, ctr); WI(a3.spr[0], 0x24, v1); }
            if (a3.spr[1]) { WI(a3.spr[1], 0x2c, ctr); WI(a3.spr[1], 0x24, v1); }
            const int w = ctr < 0x28 ? ctr + 0xa0 : ctr - 0x28;
            auto* g = static_cast<dgf::gfx::SprAttachGroup*>(a3.attach);
            if (g && g->sub_ptr && g->count > 3) {
                auto* subs = static_cast<dgf::gfx::SprAttachSub*>(g->sub_ptr);
                subs[2].dy = v2;
                subs[3].dy = v3;
            }
            if (a3.spr[4]) { WI(a3.spr[4], 0x24, 0x28); WI(a3.spr[4], 0x2c, w); }
            if (a3.spr[5]) { WI(a3.spr[5], 0x24, 0x28); WI(a3.spr[5], 0x2c, w); }
        }
        // the edge arrows blink every 20 frames: they jump in from x 58 / 500 and ease out
        if (s.cnt == (s.cnt / 0x14) * 0x14) {
            if (s.arrowFlg[0] == 1) {
                positionSet(s.arrow[0], -0xc, 0x162);
                if (s.arrow[0].move) static_cast<dgf::SprMoveEntry*>(s.arrow[0].move)->curX = 58.0f;       // 0x42680000
            }
            if (s.arrowFlg[1] == 1) {
                positionSet(s.arrow[1], 0x23a, 0x162);
                if (s.arrow[1].move) static_cast<dgf::SprMoveEntry*>(s.arrow[1].move)->curX = 500.0f;      // 0x43fa0000
            }
        }
    } else if (s.st == 4) {
        if (s.cnt == 1) {
            outLootMenu();
            if (hooks().cancelMenuPadPut) hooks().cancelMenuPadPut();
            if (s.conf == 1) {
                if (hooks().modelExit) hooks().modelExit(true);         // exitMenuTrainModel_nofree
            } else {
                if (hooks().modelExit) hooks().modelExit(false);        // exitMenuTrainModel
                s.stenflg = 0;
            }
        }
        if (!(hooks().modelBusy && hooks().modelBusy())) {
            freePage();
            s.st = 5;
            s.cnt = 0;
            return 1;
        }
    } else if (s.st == 2) {
        // the opening: the groups slide in on their own frames, the colours ramp up over 20 frames
        const int mx = s.attachMax;
        if (mx > 0) {
            static const int kAt[13][3] = {{5, 0x154, 0x120}, {10, 0x140, 0x138}, {0xf, 0x130, 0x152}, {1, 0x20, 0x156}, {0xf, 0x1c, 0x136},
                                           {5, 400, 0x118}, {10, 0x186, 0x134}, {0xf, 0x17e, 0x14e}, {1, 0x61, 0x16c}, {1, 0xed, 0x16c},
                                           {1, 0x179, 0x16c}, {1, 600, 0x16c}, {1, 600, 0x16c}};
            for (int g = 0; g < mx && g < 13; ++g)
                if (s.cnt == kAt[g][0]) positionSet(s.attach[g], kAt[g][1], kAt[g][2]);
        }
        if (s.cnt < 0x14) {
            int behind = 0x14 - s.cnt;
            if (s.cnt == 0) behind = 0;
            const float ramp = static_cast<float>(0x14 - behind);       // fVar24
            for (int g = 0; g < mx; ++g) {
                const Attach& a = s.attach[g];
                const bool chipGroup = g >= 8;
                for (int j = 0; j < a.count; ++j) {
                    void* spr = a.spr[j];
                    const int ci = s.spentry[g][j * 5 + 4];
                    float fscale = 0.79999995f;
                    bool bg = false;                      // the chip background gradient (sprite 0 of a chip group)
                    if (g == s.chip + 8) {
                        fscale = 1.5f;
                        if (j == 0) bg = chipGroup;
                        else fscale = 0.79999995f;
                    } else if (j == 0 && chipGroup) {
                        bg = true;
                    }
                    if (bg) {
                        const float f = ramp * 0.05f * fscale;
                        for (int k = 0; k < 4; ++k) {
                            const int32_t* c = colorRow(ci * 4 + k);
                            const uint64_t r = static_cast<uint64_t>(f * static_cast<float>(c[0]));
                            const uint64_t gg = static_cast<uint64_t>(f * static_cast<float>(c[1]));
                            const uint64_t b = static_cast<uint64_t>(f * static_cast<float>(c[2]));
                            coat(spr, uint32_t(r) | 0x80000000u | (uint32_t(gg) << 8) | (uint32_t(b) << 16), k);
                        }
                        continue;
                    }
                    if (chipGroup && j == 4) continue;      // the chip's shine sprite keeps its (hidden) colour
                    if (chipGroup && (j == 1 || j == 3)) {  // the two station names of a chip: dark
                        for (int k = 0; k < 4; ++k) {
                            coat(a.spr[1], 0x80202020u, k);
                            coat(a.spr[3], 0x80202020u, k);
                        }
                        continue;
                    }
                    for (int k = 0; k < 4; ++k) {           // the colour row of the sprite, its alpha ramped in
                        const int32_t* c = colorRow(ci * 4 + k);
                        const float f = static_cast<float>(c[3] + behind * -5) * fscale;
                        uint32_t aw = 0x20000000u;
                        if (0x1f < static_cast<int>(f)) aw = static_cast<uint32_t>(static_cast<int>(f)) << 24;
                        coat(spr, (uint32_t(c[2]) << 16) | (uint32_t(c[1]) << 8) | uint32_t(c[0]) | aw, k);
                    }
                }
            }
            // the route map: the lit sections fade in with the frame (alpha = frame * 6.4)
            const uint64_t ma = static_cast<uint64_t>(ramp * 6.4f);
            for (int b = 0; b < 9; ++b)
                if ((s.lootTest[s.chip] >> b) & 1)
                    paint(s.map.spr[b + 1], (uint32_t(ma) << 24) | 0x808080u);
            behind = s.cnt == 0 ? 0 : 0x14 - s.cnt;
            rampLabels(s.mapname, s.nameFlg, behind);
            rampLabels(s.mappoint, s.nameenFlg, behind);
        } else {
            s.st = 3;
            s.cnt = 0;
            s.w1c = 0;                               // DAT_0060b59c
            if (s.mappoint2.count < 1) {
                s.st = 3;
                s.cnt = 1;
                return 0;
            }
            for (int k = 0; k < s.mappoint2.count && k < kMapLabels; ++k)
                if (s.nameenFlg[s.chip][k] == 1) paint(s.mappoint2.spr[k], 0x80808080u);
        }
    }
    ++s.cnt;
    if (s.cnt >= 0xc9) s.cnt = 1;
    return 0;
}

}  // namespace lootmenu
}  // namespace dgf
