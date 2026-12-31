// option_page.h - the Options sub pages of the original (menu types 5 Display option, 6 Sound volume, 7 Controller, 8 Save / Load), ported from
// the original binary (Ghidra and Binary Ninja read side by side for every function below; the Binary Ninja listing of __MM_menuselready is the
// source of the hub, the Ghidra listings of the _putmenu*2 family the source of the page builders).
//
// The pages are MMenu descriptors of subtype 2 (types 5, 6, 8: __MM_menuopen's gate table 0x616860 row 2 = 0x2208ed closespr, 0x220931 open,
// 0x221091 close, 0x22124d nomove, 0x2215a9 move, 0x221b19 decide, 0x221f85 error, 0x221f99 ready, 0x222165 resetform) and of subtype 1 (type 7,
// the Controller page: 0x21facd .. 0x22051d). Their data is the ELF image (gamelogic/option_page_data.h, tools/extract_option_page_data.py).
//
//   0x21914c MMenu_Open        0x219bb0 MMenu_Main       0x219b00 MMenu_Close       0x218db0 __MM_menuopen     0x218df0 __MM_menuintclose
//   0x218e14 __MM_menuselerror 0x218e54 __MM_menuselmove 0x218e94 __MM_menuselnomove 0x218ed4 __MM_menuseldecide 0x218f14 __MM_menuclose
//   0x21921c __MM_menuselready (the hub: keys, cursor, value adjust)    0x219c44 MMenu_Gettop    0x21e4cc MMenu_Incommand   0x21f83c Position_Set
//   0x220930 _putmenuopen2     0x221090 _putmenuclose2   0x22124c _putmenunomove2  0x2215a8 _putmenumove2     0x221b18 _putmenuseldecide2
//   0x221f84 _putmenuselerror2 0x221f98 _putmenuselready2 0x2205d4 Command_Color_2  0x220531 Cursor2_Move      0x21e944 Entrytable_Addrget
//
// The original's _menuwk (0x6f2b14) keeps its 16-bit fields at the original offsets in Wk::raw (the Allmenu_Arrow_* ports read them there);
// the descriptor pointers (+0x20 .. +0x38) are host pointers beside it. Field names (decompile / Ghidra struct):
//   +0x00 type   +0x04 state_a (1 / 2 = the direction of the last cursor move)   +0x06 state_b (1 decided, 2 cancelled, 0xffff MMenu_Close)
//   +0x08 count  +0x0a cursor (sel_index)  +0x0c visible rows (print_rimit)  +0x10 parent  +0x12 last menu type (2 = came from the Options list)
//   +0x14 previous cursor  +0x16 old process state  +0x18 process state (1 open 2 ready 3 decide 4 move 5 error 0xfffe intclose 0xffff close, 0 finished)
//   +0x1a changed flag (MMenu_Main clears it)  +0x1c frame counter (field_28)  +0x3c subtype  +0x40 state function
#pragma once

#include "hud_common.h"
#include "entry_menu_sprites.h"
#include "menu_attach_shadow.h"
#include "../gamelogic/native_ports.h"
#include "allmenu_arrow_enmove.h"
#include "allmenu_arrow_inmove.h"
#include "allmenu_arrow_moveloop.h"
#include "allmenu_arrow_pomove.h"
#include "allmenu_arrow_psmove.h"
#include "allmenu_arrow_stmove.h"
#include "allmenu_attach_enmove.h"
#include "../gamelogic/option_page_data.h"
#include "list_open_proc.h"   // the process-wide rand() stream of the original (listopen::draw)

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

namespace dgf {
namespace optpage {

namespace pd = dgf::option_page_data;
namespace sdr = dgf::gfx::spritedrain;

// -- seams to the host --------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> usHead;          // getTxmDatHead(DAT_006dca74, id): the synthetic head of the US menu pack
    std::function<void(int)> sePlay;           // SePlay (0x20185c)
    std::function<void(int, int)> bgmPlay;     // BgmPlay (0x201855)
    std::function<void(int)> bgmSetVolume;     // BgmSetVolume (0x201a2d)
    std::function<int()> getIsDencon;          // getIsDencon (0x1d3b3d): the connected master controller (0..4)
    std::function<void*(int)> fjHead;          // getTxmDatHead(DAT_006dca7c, id): the synthetic head of the FJ menu pack (the controller picture)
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

// -- the menu work (_menuwk) --------------------------------------------------------------------------------------------
constexpr int kStateOpen = 1, kStateReady = 2, kStateDecide = 3, kStateMove = 4, kStateError = 5;
constexpr int kStateIntClose = 0xfffe, kStateClose = 0xffff;
// the function slots of menuwk+0x40
enum StateFn : int { FnOpen = 0, FnReady, FnDecide, FnMove, FnNoMove, FnError, FnIntClose, FnClose };

struct Wk {
    alignas(4) uint8_t raw[0x48] = {};
    int16_t& at(int off) { return *reinterpret_cast<int16_t*>(raw + off); }
    const int16_t& at(int off) const { return *reinterpret_cast<const int16_t*>(raw + off); }
    int16_t& type() { return at(0x00); }
    int16_t& stateA() { return at(0x04); }
    int16_t& stateB() { return at(0x06); }
    int16_t& count() { return at(0x08); }
    int16_t& cursor() { return at(0x0a); }
    int16_t& visible() { return at(0x0c); }
    int16_t& parent() { return at(0x10); }
    int16_t& lastType() { return at(0x12); }
    int16_t& prevSel() { return at(0x14); }
    int16_t& old24() { return at(0x16); }
    int16_t& proc() { return at(0x18); }
    int16_t& changed() { return at(0x1a); }
    int16_t& frame() { return at(0x1c); }
    int16_t& subtype() { return at(0x3c); }
    // the descriptor pointers of the open menu (MMenu_Open: desc+4 -> +0x28, +8 -> +0x2c, +0xc -> +0x30, +0x10 -> +0x34, +0x14 -> +0x38,
    // +0x18 -> +0x24)
    int16_t* nextId = nullptr;       // +0x28
    int16_t* extra = nullptr;        // +0x2c
    int16_t* item = nullptr;         // +0x30  (-1 = the row cannot be decided)
    int16_t* rowMax = nullptr;       // +0x34  (field_52: choices of a row, 0x15 slider, -1 action row)
    int16_t* vals = nullptr;         // +0x38  (field_56: the live value of each row)
    int16_t* spriteCount = nullptr;  // +0x24  (field_36)
    StateFn fn = FnOpen;             // +0x40
};

// a mutable copy of a descriptor of mdgroup (0x6168d0)
struct Desc {
    int16_t type = 0, parent = 0, count = 0, sel0 = 0, visible = 0, subtype = 0;
    int16_t nextId[16] = {}, rowMax[16] = {}, spriteCount[16] = {}, vals[16] = {}, item[16] = {}, extra[16] = {};
};

// the shared controller-check state: con_states 0x6dcd54 {state, ?, counter, ?}, controler_no, before_conno, al_cnt, control_attach 0x6dccac
struct ConCheck {
    int states[4] = {0, 0, 0, 0};
    int controlerNo = 0;
    int beforeConno = -1;
    int alCnt = 0;
    void* attach = nullptr;                 // control_attach +8 (the picture's group; its sprites are the group's)
    void* move = nullptr;                   // control_attach +0xc
    int crossAlpha = -1;                    // Control_Crossline of this tick (the alpha byte), -1 = none: the host draws the two boxes
    int ucheck = 0;                         // uli_initche (Con_InitCheck hot-swap counter: the keyboard never changes)
};

struct State {
    Wk wk;
    Desc desc[16];
    bool descReady = false;
    int menugid = -1;                // 0x6f2b?? menugid: the open menu (-1 none)
    int oneopen = 0;                 // oneopen_switch
    int opclo = 0;                   // opclo_switch
    int keyinfo = 0, keybuf = 0;     // keyinfo / keybuffercnt: the key buffer of MMenu_Main (a key stays for 9 frames until a state consumes it)
    int chgmode = 0;                 // __MM_menuselready::chgmode
    int moveKind = 0;                // var_2c of the hub: the value written to state_a after a cursor move
    int printRimit = 0;              // the page TU's print_rimit (0x6f59fc for subtype 2, 0x6f5a08 for subtype 1: file statics of their own, written by _putmenuopen2 / _putmenuopen1)
    int coreRimit = 4;               // the menu core TU's print_rimit (0x6f5870): only _putmenuopen0 writes it, so Allmenu_Attach_Enmove (core) reads the visible rows of the LAST LIST open (the Options list, 4) on every page
    int pm[4] = {0, 0, 0, 0};        // pmenufunc0 0x6f5874: {x of row 0, y of row 0, x step, extra row pitch}
    int curAlpha = 0;                // _putmenuselready2::cur_alpha
    int musicWaitcnt = 0;            // __MM_menuselready::music_waitcnt
    int musicAlphabox[8] = {};       // music_alphabox 0x6f5aa8
    void* comaShade[10] = {};        // coma_shade: the shade group of sprite 0 of every row
    bool musicBuilt = false;         // musicname_attach is live
    int handoff = -1;                // the menu id the host has to open (the engine's pages never open the Options list themselves)
    bool open = false;               // a page is live
    int finishedType = -1;           // set when a menu finished (field_24 == 0 with the menu closed): type of the page
    int finishedSel = 0;
    int finishedStateB = 0;
    bool finishedPending = false;
    ConCheck con;                    // the controller picture of the Controller page (procConCheck)
    int randCursor[2] = {0, 0};      // 0x6f59f0 (Allmenu_Arrow_Stmove / Inmove)
    int pomoveY = 0;                 // 0x6f59bc
    int entryTable[32] = {};         // menu_entrytable 0x616918 (8-byte rows {rows, arrows}) for the Allmenu ports that index it by type * 8
    int entryRows[16] = {};          // the rows word of it, indexed by type: the seam of the Allmenu ports that read word(table, type)
};
inline State& st() {
    static State s;
    return s;
}
inline ConCheck& con() { return st().con; }

inline void initDesc() {
    State& s = st();
    if (s.descReady) return;
    s.descReady = true;
    for (int t = 0; t < 16; ++t) {
        const pd::DescRom& r = pd::kDesc[t];
        Desc& d = s.desc[t];
        d = Desc{};
        d.type = r.type; d.parent = r.parent; d.count = r.count; d.sel0 = r.sel0; d.visible = r.visible; d.subtype = r.subtype;
        for (int i = 0; i < 10; ++i) {
            d.nextId[i] = r.nextId[i]; d.rowMax[i] = r.rowMax[i]; d.spriteCount[i] = r.spriteCount[i]; d.vals[i] = r.initVal[i];
        }
    }
    for (int t = 0; t < 16; ++t) {
        s.entryTable[t * 2] = pd::kMenuEntryTable[t][0];
        s.entryTable[t * 2 + 1] = pd::kMenuEntryTable[t][1];
        s.entryRows[t] = pd::kMenuEntryTable[t][0];
    }
}

// -- the original's helpers ---------------------------------------------------------------------------------------------
inline int entryRows(int type) { return type >= 0 && type < 16 ? pd::kMenuEntryTable[type][0] : 0; }
inline int entryArrows(int type) { return type >= 0 && type < 16 ? pd::kMenuEntryTable[type][1] : 0; }

// MMenu_Gettop (0x219c44): the first visible row of the window
inline int gettop(const Wk& w) { return menu_cmd_detail::commandPageTop(w.raw); }

// Entrytable_Addrget (0x21e944): the glyph words of row `row` (stride 0x50 for the types 5 .. 8)
inline const int32_t* rowGlyphs(int type, int row) {
    switch (type) {
    case 5: return row >= 0 && row < 7 ? pd::kEntryCommand5[row] : nullptr;
    case 6: return row >= 0 && row < 7 ? pd::kEntryCommand6[row] : nullptr;
    case 7: return row >= 0 && row < 2 ? pd::kEntryCommand7[row] : nullptr;
    case 8: return row >= 0 && row < 3 ? pd::kEntryCommand8[row] : nullptr;
    default: return nullptr;
    }
}

// the colour / position bank of a row: field_52 == -1 -> 2 (action row), < 0xf -> 0 (choice row), else 1 (slider row)
inline int bankOf(int rowMax) { return rowMax == -1 ? 2 : (rowMax < 0xf ? 0 : 1); }

// the row's sprite group and its sprites (the original's command_attach row: +8 attach, +0xc move, +0x10.. sprites)
inline MenuAttachShadow& rowShadow(int row) { return menuAttachShadow(row * 0x94); }
inline gfx::SprAttachGroup* rowGroup(int row) { return static_cast<gfx::SprAttachGroup*>(rowShadow(row).attach); }
inline gfx::SprAttachSub* rowSub(int row, int slot) {
    auto* g = rowGroup(row);
    if (!g || !g->sub_ptr || slot < 0 || slot >= g->count) return nullptr;
    return static_cast<gfx::SprAttachSub*>(g->sub_ptr) + slot;
}
inline void* rowSprite(int row, int slot) {
    auto* sub = rowSub(row, slot);
    return sub ? sub->obj : nullptr;
}
inline SprMoveEntry* rowMove(int row) { return static_cast<SprMoveEntry*>(rowShadow(row).move); }

// Position_Set (0x21f83c): retarget the row's move (+0x24 / +0x28 = the target, +0x34 = done latch)
inline void positionSet(int row, int x, int y) {
    if (auto* m = rowMove(row)) setSprMoveTo(m, x, y);
}
// MMenu_Incommand (0x21e4cc): move row `row` to slot `slot` of the visible window
inline void incommand(const State& s, int row, int slot, int rimit) {
    if (slot >= rimit) return;
    if (auto* m = rowMove(row)) {
        m->tgtY = slot * (s.pm[3] + 0x38) + s.pm[1];
        m->done = 0;
        m->tgtX = s.pm[0] - s.pm[2] * slot;
    }
}

// the sprites are plain sprite-pool records (entrySprite 0x1b1724); a colour word is r | g << 8 | b << 16 | a << 24
inline void paint(void* spr, uint32_t c) {
    if (!spr) return;
    Paint_Color(static_cast<char*>(spr) + 0x18, c);
}
inline uint32_t alphaWord(int a) { return a < 0x20 ? 0x20000000u : static_cast<uint32_t>(a) << 24; }

inline void* makeSprite(int id, const RegSprite& reg) {
    void* head = hooks().usHead ? hooks().usHead(id) : nullptr;
    if (!head) return nullptr;
    return entrySprite(nullptr, head, &reg);
}

// Free_Attach(control_attach, n): the picture's sprites, its group and its move
inline void freeControl() {
    ConCheck& c = con();
    if (c.move) cancelSprMove(&c.move);
    if (auto* g = static_cast<gfx::SprAttachGroup*>(c.attach)) {
        if (auto* subs = static_cast<gfx::SprAttachSub*>(g->sub_ptr)) {
            for (int i = 0; i < g->count; ++i) cancelSprite(&subs[i].obj);
            std::free(subs);
            g->sub_ptr = nullptr;
        }
        cancelSprAttach(&c.attach);
    }
    c.attach = nullptr;
}

// Free_Sprite (0x21e5ec) of one row: the sprites, the attach group, the move. (Row 0 additionally frees the shade groups and the music names:
// freeAll.) The host-owned sub array of the group goes with it.
inline void freeRow(int row) {
    auto& sh = rowShadow(row);
    if (sh.move) cancelSprMove(&sh.move);
    if (auto* g = static_cast<gfx::SprAttachGroup*>(sh.attach)) {
        if (auto* subs = static_cast<gfx::SprAttachSub*>(g->sub_ptr)) {
            for (int i = 0; i < g->count; ++i) cancelSprite(&subs[i].obj);
            std::free(subs);
            g->sub_ptr = nullptr;
        }
        cancelSprAttach(&sh.attach);
    }
    sh = MenuAttachShadow{};
}

// musicname_attach (0x6f5a10): the eight BGM names of the Sound page
struct MusicNames {
    void* attach = nullptr;
    void* move = nullptr;
    void* spr[8] = {};
};
inline MusicNames& music() {
    static MusicNames m;
    return m;
}
// Free_MusicNameSprite (0x222178)
inline void freeMusicNames() {
    MusicNames& m = music();
    for (void*& p : m.spr) cancelSprite(&p);
    if (m.move) cancelSprMove(&m.move);
    if (auto* g = static_cast<gfx::SprAttachGroup*>(m.attach)) {
        if (g->sub_ptr) {
            std::free(g->sub_ptr);
            g->sub_ptr = nullptr;
        }
        cancelSprAttach(&m.attach);
    }
    m.attach = nullptr;
    st().musicBuilt = false;
}
// the free of the whole page (Free_Sprite(i) for i < rows + arrows; i == 0 also frees the shades, the music names and the arrow trails)
inline void freeAll(int type) {
    State& s = st();
    for (void*& sh : s.comaShade)
        if (sh) cancelSprShade(&sh);
    for (auto& sh : menu_arrow_detail::arrow_shade)
        if (sh) cancelSprShade(&sh);
    freeMusicNames();
    if (type == 7) { freeControl(); con().states[0] = 0; }
    const int n = entryRows(type) + entryArrows(type);
    for (int i = 0; i < n; ++i) freeRow(i);
    menu_arrow_detail::arrow_shade[0] = menu_arrow_detail::arrow_shade[1] = nullptr;
}

// the seams of the Allmenu_* ports: they read the menu's rows / pmenufunc0 / the random cursor words of this engine
inline int gettopSeam(void* wk) { return menu_cmd_detail::commandPageTop(wk); }
inline void bindSeams() {
    State& s = st();
    initDesc();
    namespace aps = allmenu_arrow_psmove_detail;
    namespace ast = allmenu_arrow_stmove_detail;
    namespace ain = allmenuarrowinmove_detail;
    namespace apo = allmenuarrowpomove_detail;
    namespace amv = allmenuarrowmoveloop_detail;
    namespace aen = allmenuarrowenmove_detail;
    namespace aat = allmenu_attach_enmove_detail;
    aps::bindMenuGettop(&gettopSeam);
    ast::bindMenuGettop(&gettopSeam);
    ain::bindMenuGettop(&gettopSeam);
    apo::bindMenuGettop(&gettopSeam);
    amv::bindMenuGettop(&gettopSeam);
    aen::bindMenuGettop(&gettopSeam);
    aat::bindMenuGettop(&gettopSeam);
    aps::p_menuEntrytable = reinterpret_cast<uint8_t*>(s.entryTable);
    ast::p_menuEntrytable = reinterpret_cast<uint8_t*>(s.entryTable);
    // (the Inmove / Pomove / Moveloop / Enmove ports read `word(table, type)`: one int per type, where the original reads [type * 8])
    ain::p_menuEntrytable = s.entryRows;
    apo::p_menuEntrytable = s.entryRows;
    amv::p_menuEntrytable = s.entryRows;
    aen::p_menuEntrytable = s.entryRows;
    aps::p_pmenufunc = s.pm;
    ast::p_pmenufunc = s.pm;
    ain::p_pmenufunc0 = s.pm;
    apo::p_pmenufunc0 = s.pm;
    amv::p_pmenufunc0 = s.pm;
    aen::p_pmenufunc0 = s.pm;
    aat::p_pmenufunc = s.pm;
    // Allmenu_Attach_Enmove (0x21e9fc, core TU) reads 0x6f5870, not the page's own print_rimit: BN lists three file statics named print_rimit (0x6f5870 / 0x6f59fc / 0x6f5a08) and
    // only _putmenuopen0 writes the first. The original's page exits (Escape from the Display / Sound / Save pages) retarget FOUR rows (the Options list's window): the first parked row
    // glides to slot 3's y (723.4 px) while it leaves, the port's three-row loop left it at slot 2 (orig o0x_ ev 1364 .. 1382: the 392x57 clones, 54 + 54 orig-only / port-only records).
    // DGF_PAGE_CORE_RIMIT_LEGACY=1 binds the page's own value again.
    static const bool coreLegacy = std::getenv("DGF_PAGE_CORE_RIMIT_LEGACY") && std::getenv("DGF_PAGE_CORE_RIMIT_LEGACY")[0] == '1';
    aat::p_printRimit = coreLegacy ? &s.printRimit : &s.coreRimit;
    ast::p_randCursor = s.randCursor;
    ain::p_randCursor = s.randCursor;
    apo::p_pomoveY = &s.pomoveY;
    ain::bindRand([]() -> int { return listopen::draw(); });     // libc's rand() of the original (glibc, one stream with the list opens)
}

// -- Command_Color_2 (0x2205d4) -----------------------------------------------------------------------------------------
// The four corner colours of every sprite of every row: the row bank of _T_color_selection2, the selected row at 100 %, the others at 55 %; the
// alpha of the open / close fade is reduced by 5 per step of (0x14 - p2) (p2 == 0: no fade), and an alpha below 0x20 is lifted to 0x20.
inline void commandColor2(Wk& w, int p2) {
    const int fade = p2 != 0 ? 0x14 - p2 : 0;
    const int rows = entryRows(w.type());
    for (int row = 0; row < rows; ++row) {
        const float percent = w.cursor() == row ? 100.0f : 55.0f;
        const float factor = percent * 0.01f;
        const int n = w.spriteCount[row];
        if (n <= 0) continue;
        const int bank = bankOf(w.rowMax[row]);
        for (int slot = 0; slot < n; ++slot) {
            void* spr = rowSprite(row, slot);
            if (!spr) continue;
            const int idx = bank * 9 + slot;
            for (int k = 0; k < 4; ++k) {
                const int32_t* c = pd::kColorSelection2[idx][k];
                const int a = static_cast<int>(factor * static_cast<float>(c[3] + fade * -5));
                const uint32_t word = uint32_t(c[0]) | (uint32_t(c[1]) << 8) | (uint32_t(c[2]) << 16) | alphaWord(a);
                sdr::recStore(spr, 0x30 + k * 8, word);
                sdr::recStore(spr, 0x34 + k * 8, 0);
            }
        }
    }
}

// The choice chip's attach offset (glyph 0x17c): `vals * 100 + (3 - rowMax) * 100 + _T_xyz_selection2[..].x` (Entry_MenuCommandSprite_2 at the build, _putmenuselready2 0x221f98 every frame). The ORIGINAL's chip of the
// Display page's first row (3 choices) sits at 554.3 / 725.7 / 897.1 px and its Left / Right keys (vals - 1 / vals + 1) walk the sequence 554 -> 726 -> 554 -> 897 -> 726 (mlw wv_ ev 2300 .. 2490: the chip INDEX is
// (3 - vals) mod 3, i.e. it runs against the value, Left moves it right), the port's chip walked 554 -> 897 -> 554 -> 726 -> 897 with the formula above. The rows with two choices keep the chip where the build put it
// (b2 ot_ ev 1160 .. 1235: x 605.7 before and after both toggles). Empirical (the mechanism is not found: three original series, five states); DGF_OPT_CHIP_FOLLOW=1 = the formula above for every row in ready, =0 no write.
inline int chipIndex(int rowMax, int val) { return rowMax == 3 ? (3 - val) % 3 : val; }

// -- Cursor2_Move (0x220531) ---------------------------------------------------------------------------------------------
// The slider knobs (sub 4 of the rows with a choice maximum >= 0xf) walk towards x = 84 + value * 14 by 7 per frame (7 + 133 when more than 0x2a away).
// target base: *(_T_xyz_selection2 + 0xa0) = bank 1, slot 4, x.
inline void cursor2Move(Wk& w) {
    const int rows = entryRows(w.type());
    for (int k = 0; k < rows; ++k) {
        if (w.rowMax[k] <= 0xe) continue;
        auto* sub = rowSub(k, 4);
        if (!sub) continue;
        const int target = pd::kXyzSelection2[13][1] + static_cast<int16_t>(w.vals[k]) * 14;
        int val = sub->dx;
        if (target < val) {
            if (target < val - 0x2a) val -= 0x85;
            sub->dx = val - 7;
        } else if (target > val) {
            if (val + 0x2a < target) val += 0x85;
            sub->dx = val + 7;
        }
    }
}

// -- _putmenuopen2 (0x220930) -------------------------------------------------------------------------------------------
// Frame 0 builds the page; every frame (0 .. 0x14) runs Allmenu_Arrow_Stmove and the 0x14 steps of the colour fade; the gate returns 1 at the
// 0x15th call.
inline bool open2(Wk& w) {
    State& s = st();
    OptionData* opt = getOptionData();
    int32_t* o = reinterpret_cast<int32_t*>(opt);
    if (w.frame() == 0) {
        int top = gettop(w);
        s.printRimit = w.visible();
        int top2 = top;                       // local_64
        const int type = w.type();
        int16_t* v = w.vals;
        if (type == 6) {
            v[0] = 0;
            v[1] = static_cast<int16_t>(o ? o[8] : 0);                                   // +0x20 voice announce disabled
            const uint8_t* ob = reinterpret_cast<const uint8_t*>(opt);
            auto u16 = [&](int off) { uint16_t x; std::memcpy(&x, ob + off, 2); return x; };
            if (ob) {
                v[2] = static_cast<int16_t>(u16(0x24) / 0x333);
                v[3] = static_cast<int16_t>(u16(0x2a) / 0x333);
                v[4] = static_cast<int16_t>(u16(0x28) / 0x333);
                v[5] = static_cast<int16_t>(u16(0x26) / 0x333);
                v[6] = static_cast<int16_t>(u16(0x2c) / 0x333);
            }
            if (w.lastType() == 2) { w.cursor() = 0; top = 0; }
            w.lastType() = 6;
            top2 = top;
        } else if (type == 8) {
            const int autosave = o ? o[0x12] : 0;                                          // +0x48
            const bool fresh = w.lastType() == 2;
            if (fresh) { w.cursor() = 0; top = 0; }
            v[2] = static_cast<int16_t>(1 - autosave);
            top2 = top;
            w.lastType() = 8;
        } else if (type == 5) {
            if (o) {
                v[0] = o[0] == 2 ? 1 : (o[0] == 1 ? 0 : 2);
                for (int i = 1; i <= 5; ++i) v[i] = static_cast<int16_t>(1 - o[i]);
            }
            if (w.lastType() == 2) { top2 = 0; w.cursor() = 0; }
            w.lastType() = 5;
            top = top2;
        }
        if (s.printRimit == 2) s.pm[3] = 0x6c;
        else if (s.printRimit == 3) s.pm[3] = 0x2e;
        const int rows = entryRows(w.type());
        s.pm[0] = 0xb4;
        s.pm[2] = 0x46;
        s.pm[1] = 0x74;
        freeAll(w.type());                     // Free_Sprite(i): nothing of an earlier page may remain
        for (int row = 0; row < rows; ++row) {
            RegSprite rs{};
            rs.flags = 0;
            rs.field04 = 0;
            rs.field08 = 0;
            rs.field0c = -100;                 // 0xffffff9c
            rs.field10 = 0;
            rs.field14 = 0;
            rs.cropWidth = 0;
            rs.cropHeight = 0;
            rs.field20 = 0x1000;
            rs.field24 = 0x1000;
            rs.field28 = 0;
            const int t = gettop(w);
            const int n = w.spriteCount[row];
            const int bank = bankOf(w.rowMax[row]);
            void* group;
            if (row < s.printRimit + t) {
                if (row < t) group = entrySprAttachID(-1, -600, -0x38, n);
                else group = entrySprAttachID(-1, 0x2ee, (row - t) * (s.pm[3] + 0x38) + s.pm[1], n);
            } else {
                group = entrySprAttachID(-1, 600, 0x1a4, n);
            }
            auto* g = static_cast<gfx::SprAttachGroup*>(group);
            void* move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.3f) : nullptr;   // 0x3e99999a
            rowShadow(row).attach = group;
            rowShadow(row).move = move;
            const int32_t* glyph = rowGlyphs(type, row);
            if (n > 0 && glyph) {
                rs.field20 = 0x1001;
                rs.field04 = pd::kXyzSelection2[bank * 9][0];
                int xCur = pd::kXyzSelection2[bank * 9][1];                                 // iVar8
                for (int k = 0;; ++k) {
                    const int idx = bank * 9 + k;
                    rs.flags = (uint32_t(glyph[k]) - 0x17cu) > 1u ? 0x8000u : 0x40008000u;
                    rs.field24 = rs.field20;
                    void* spr = makeSprite(glyph[k], rs);
                    const int gl = glyph[k];
                    int x = xCur;
                    if (gl == 0x17c) {
                        x = chipIndex(w.rowMax[row], w.vals[row]) * 100 + (3 - w.rowMax[row]) * 100 + pd::kXyzSelection2[idx][1];
                    } else if (gl < 0x17d) {
                        if (uint32_t(gl - 0x143) < 6u && spr) x = xCur - static_cast<int32_t>(sdr::recLoad(spr, 0x20)) / 2;
                    } else if (gl == 0x17d) {
                        x = w.vals[row] * 0xe + pd::kXyzSelection2[idx][1];
                    }
                    if (spr) setSprAttach(group, k, spr, x, pd::kXyzSelection2[idx][2]);
                    if (n <= k + 1) break;
                    rs.field04 = pd::kXyzSelection2[idx + 1][0];
                    xCur = pd::kXyzSelection2[idx + 1][1];
                    rs.field20 = 0x1000;
                }
            }
        }
        // the two cursor arrows (rows `rows` and `rows + 1`): Entry_MenuArrowSprite(row, x, y, child x, 0x16, which)
        {
            int cx = -0x19;
            for (int a = 0; a < 2; ++a) {
                Entry_MenuArrowSprite(rows + a, s.pm[2] * (top - w.cursor()) + s.pm[0], (s.pm[3] + 0x38) * (w.cursor() - top) + s.pm[1], cx, 0x16, a);
                // the arrow's trail group (the tail of Entry_MenuArrowSprite 0x21e510: Arrow_shade[a] = entrySprShade(sprite, 10), shadeAlpha(shade,
                // 0x80, 0xc)); the host's builder leaves it out (its list rows keep the older no-trail look), the pages build it
                if (void* aspr = rowSprite(rows + a, 0)) {
                    void* sh = reinterpret_cast<void*>(entrySprShade(aspr, 10));
                    menu_arrow_detail::arrow_shade[a] = sh;
                    shadeAlpha(sh, 0x80, 0xc);
                }
                cx += 0x1a9;
            }
        }
        commandColor2(w, 0);
        for (int row = 0; row < rows; ++row) {                    // Entry_Shadow(row, 0x60, 5): the trail group of sprite 0
            void* sh = reinterpret_cast<void*>(entrySprShade(rowSprite(row, 0), 5));
            s.comaShade[row] = sh;
            shadeAlpha(sh, 0x60, 0x60 / 5);
        }
        for (int i = top; i < top + s.printRimit; ++i) incommand(s, i, i - top, s.printRimit);
        for (int i = 0; i < top; ++i) positionSet(i, -600, s.pm[1]);                          // `if (0 < (short)local_64)`
        {
            const int cnt = w.count();
            if (top < cnt - s.printRimit && top + s.printRimit < cnt) {
                int i = cnt - 1;
                bool again;
                do {
                    positionSet(i, 0x2ee, (s.printRimit - 1) * (s.pm[3] + 0x38) + s.pm[1]);
                    again = s.printRimit + top < i;
                    --i;
                } while (again);
            }
        }
        if (type == 6) {                                           // the eight BGM names, musicname_attach
            MusicNames& m = music();
            RegSprite rs{};
            rs.flags = 0x8000;
            rs.field04 = 4;
            rs.field08 = 0;
            rs.field0c = 0;
            rs.field10 = 0;
            rs.field14 = 0;
            rs.cropWidth = 0;
            rs.cropHeight = 0;
            rs.field20 = 0x1000;
            rs.field24 = 0x1000;
            rs.field28 = 0;
            const int t = gettop(w);
            if (t == 0) {
                m.attach = entrySprAttachID(-1, 0x2ee, s.pm[1] + 0x1e, 8);
                auto* g = static_cast<gfx::SprAttachGroup*>(m.attach);
                m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;
                if (m.move) setSprMoveTo(m.move, s.pm[0] + 0x5a, s.pm[1] + 0x1e);
            } else {
                m.attach = entrySprAttachID(-1, -600, s.pm[1] + 0x1e, 8);
                auto* g = static_cast<gfx::SprAttachGroup*>(m.attach);
                m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;
            }
            for (int i = 0; i < 8; ++i) {
                s.musicAlphabox[i] = 0;
                rs.field10 = 0;
                rs.field14 = 0;
                if (i == w.vals[0]) rs.field10 = static_cast<int32_t>((uint32_t(s.musicAlphabox[0]) << 24) | 0x646a56u);
                m.spr[i] = makeSprite(pd::kMusicName[i][0], rs);
                if (m.spr[i]) setSprAttach(m.attach, i, m.spr[i], pd::kMusicName[i][1], 0);
            }
            s.musicBuilt = true;
        }
        Allmenu_Arrow_Inmove(w.raw);
    }
    Allmenu_Arrow_Stmove(w.raw);
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    if (f <= 0x14) commandColor2(w, f);
    return f > 0x14;
}

// -- _putmenuclose2 (0x221090) ------------------------------------------------------------------------------------------
// Frame 0 writes the page's values back into optiondata (the Display booleans are inverted again, the speed meter mapped back 1 -> 2 / 0 -> 1 /
// 2 -> 0), starts the slide-out of the rows and arrows; the sprites are freed at the 0x14th call.
inline bool close2(Wk& w) {
    State& s = st();
    OptionData* opt = getOptionData();
    int32_t* o = reinterpret_cast<int32_t*>(opt);
    uint8_t* ob = reinterpret_cast<uint8_t*>(opt);
    int f = w.frame();
    if (f == 0) {
        const int type = w.type();
        const int16_t* v = w.vals;
        auto put16 = [&](int off, int val) {
            const uint16_t x = static_cast<uint16_t>(val);
            if (ob) std::memcpy(ob + off, &x, 2);
        };
        if (type == 6) {
            if (o) o[8] = v[1];
            put16(0x24, v[2] * 0x333);
            put16(0x2a, v[3] * 0x333);
            put16(0x28, v[4] * 0x333);
            put16(0x26, v[5] * 0x333);
            put16(0x2c, v[6] * 0x333);
            if (hooks().bgmPlay) hooks().bgmPlay(0x1b, 1);
        } else if (type == 8) {
            if (o) o[0x12] = 1 - v[2];
            if (auto* gs = nativeGameSession()) gs->autoSaveFlg = v[2] == 0 ? 1 : 0;       // autoseve_flg
        } else if (type == 5) {
            if (o) {
                o[0] = v[0] == 1 ? 2 : (v[0] == 0 ? 1 : 0);
                for (int i = 1; i <= 5; ++i) o[i] = 1 - v[i];
            }
        }
        Allmenu_Attach_Enmove(w.raw);
        Allmenu_Arrow_Enmove(w.raw);
        if (type == 6) {
            MusicNames& m = music();
            if (m.move) setSprMoveTo(m.move, w.stateB() != 1 ? 0x2ee : -600, s.pm[1] + 0x1e);
        }
        f = w.frame();
    }
    ++f;
    w.frame() = static_cast<int16_t>(f);
    if (f == 0x14) {
        freeAll(w.type());
        return true;
    }
    commandColor2(w, static_cast<int16_t>(f) * -3 + 0x14);
    return false;
}

// -- _putmenunomove2 (0x22124c) / _putmenumove2 (0x2215a8) ---------------------------------------------------------------
inline bool nomove2(Wk& w) {
    if (w.frame() == 0) {
        commandColor2(w, 0);
        Allmenu_Arrow_Psmove(w.raw, 0);
    }
    Allmenu_Arrow_Pomove(w.raw, 100, 0);
    cursor2Move(w);
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    return f > 8;
}

inline bool move2(Wk& w) {
    State& s = st();
    if (w.frame() == 0) {
        int cnt = w.count();
        const int rimit = s.printRimit;
        for (int row = 0; row < cnt; ++row) {
            cnt = w.count();
            if (w.stateA() == 2) {
                const int cur = w.cursor();
                if (cur == cnt - 1) {
                    if (cur - rimit < row) {
                        incommand(s, row, (rimit - cur) + row - 1, rimit);
                    } else if (row < rimit) {
                        positionSet(row, -600, s.pm[1]);
                    } else if (auto* m = rowMove(row)) {                    // the row jumps: curX = -600.0f (0xc4160000), curY = pmenufunc0[1]
                        m->curX = -600.0f;
                        m->curY = static_cast<float>(s.pm[1]);
                    }
                } else {
                    if (row < cur - 1) positionSet(row, -600, s.pm[1]);
                    else if ((6 - w.visible()) + cur < row) positionSet(row, 0x2ee, (rimit - 1) * (s.pm[3] + 0x38) + s.pm[1]);
                    else incommand(s, row, (row - cur) + 1, rimit);
                }
                if (w.type() == 6) {
                    if (music().move) setSprMoveTo(music().move, -600, s.pm[1] + 0x1e);
                }
            } else if (w.stateA() == 1) {
                const int top = gettop(w);
                if (w.cursor() == 0) {
                    if (row < rimit) {
                        incommand(s, row, row, rimit);
                    } else if (row < cnt - rimit) {
                        if (auto* m = rowMove(row)) {                       // curX = 750.0f (0x443b8000), curY = (rimit - 1) * (pm3 + 0x38) + pm1
                            m->curX = 750.0f;
                            m->curY = static_cast<float>((rimit - 1) * (s.pm[3] + 0x38) + s.pm[1]);
                        }
                    } else {
                        positionSet(row, 0x2ee, (rimit - 1) * (s.pm[3] + 0x38) + s.pm[1]);
                    }
                } else {
                    const int cur = w.cursor();
                    if (row < cur - 1) positionSet(row, -600, s.pm[1]);
                    else if (w.visible() - 2 + cur < row) positionSet(row, 0x2ee, (rimit - 1) * (s.pm[3] + 0x38) + s.pm[1]);
                    else incommand(s, row, (row - cur) + 1, rimit);
                }
                if (top == 0 && w.type() == 6 && rimit > 0) {
                    if (auto* m = static_cast<SprMoveEntry*>(music().move)) {
                        m->tgtX = s.pm[0] + 0x5a;
                        m->done = 0;
                        m->tgtY = s.pm[1] + 0x1e;
                    }
                }
            }
        }
        commandColor2(w, 0);
        Allmenu_Arrow_Psmove(w.raw, 0);
    }
    Allmenu_Arrow_Pomove(w.raw, 100, 0);
    cursor2Move(w);
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    return f > 8;
}

// -- _putmenuseldecide2 (0x221b18) --------------------------------------------------------------------------------------
// The decided row flickers (even frames: the table colours at 100 %, odd frames x 1.5) for 0x1f frames; the knob keeps walking.
inline bool decide2(Wk& w) {
    const int sel = w.cursor();
    const int n = w.spriteCount[sel];
    const int f28 = w.frame();
    const int bank = bankOf(w.rowMax[sel]);
    for (int slot = 0; slot < n; ++slot) {
        void* spr = rowSprite(sel, slot);
        if (!spr) continue;
        const int idx = bank * 9 + slot;
        for (int k = 0; k < 4; ++k) {
            const int32_t* c = pd::kColorSelection2[idx][k];
            const int a = (f28 & 1) == 0 ? static_cast<int>(static_cast<float>(c[3])) : static_cast<int>(static_cast<float>(c[3]) * 1.5f);
            const uint32_t word = uint32_t(c[0]) | (uint32_t(c[1]) << 8) | (uint32_t(c[2]) << 16) | alphaWord(a);
            sdr::recStore(spr, 0x30 + k * 8, word);
            sdr::recStore(spr, 0x34 + k * 8, 0);
        }
    }
    cursor2Move(w);
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    return f > 0x1e;
}

// _putmenuselerror2 (0x221f84): a plain 0x1f frame wait
inline bool error2(Wk& w) {
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    return f > 0x1e;
}

// -- _putmenuselready2 (0x221f98) ---------------------------------------------------------------------------------------
// The idle animation: Allmenu_Arrow_Moveloop, the pulsing alpha of the choice chip (glyph 0x17c) / the knob (0x17d) of the selected row, the chip's x
// following the value, the knob walk, and (Sound page) the fade of the selected BGM name.
inline int ready2(Wk& w) {
    State& s = st();
    Allmenu_Arrow_Moveloop(w.raw, 0);
    const int sel = w.cursor();
    const int type = w.type();
    if (w.frame() == 0) s.curAlpha = 0x20;                    // Entrytable_Addrget(sel) + cur_alpha = 0x20
    const int32_t* glyph = rowGlyphs(type, sel);
    const int bank = bankOf(w.rowMax[sel]);
    const int n = w.spriteCount[sel];
    if (n > 0 && glyph) {
        for (int k = 0; k < n; ++k) {
            if (uint32_t(glyph[k]) - 0x17cu < 2u) {
                paint(rowSprite(sel, k), (uint32_t(s.curAlpha) << 24) | 0x808080u);
                s.curAlpha -= 2;
                if (s.curAlpha < 0) s.curAlpha = 0x40;
                if (glyph[k] == 0x17c) {
                    // _putmenuselready2 0x221f98 (both decompilers) writes the chip's attach offset every frame (chipIndex: the original's chip follows the value on the three-choice row only)
                    static const char* chipEnv = std::getenv("DGF_OPT_CHIP_FOLLOW");
                    const bool follow = chipEnv ? chipEnv[0] == '1' : w.rowMax[sel] == 3;
                    if (follow)
                        if (auto* sub = rowSub(sel, k))
                            sub->dx = (chipEnv && chipEnv[0] == '1' ? w.vals[sel] : chipIndex(w.rowMax[sel], w.vals[sel])) * 100 + (3 - w.rowMax[sel]) * 100 + pd::kXyzSelection2[bank * 9 + k][1];
                }
            }
        }
    }
    cursor2Move(w);
    if (type == 6) {
        MusicNames& m = music();
        for (int i = 0; i < 8; ++i) {
            if (w.vals[0] == i) {
                if (s.musicAlphabox[i] < 0x80) {
                    s.musicAlphabox[i] += 4;
                    paint(m.spr[i], (uint32_t(s.musicAlphabox[i]) << 24) | 0x646a56u);
                }
            } else if (s.musicAlphabox[i] > 0) {
                s.musicAlphabox[i] -= 4;
                paint(m.spr[i], 0);
            }
        }
    }
    int f = w.frame() + 1;
    if (f > 0x78) f = 1;
    w.frame() = static_cast<int16_t>(f);
    return 0;
}

// Command_Color_1 (0x21f970): the colours of the Controller page's rows: bank 3 of _T_color_selection2 (the per-row colour bank word), the selected
// row at 100 %, the others at 55 %; (alpha + 5 * (p2 - 0x14)) * percent * 0.01 with the 0x20 floor. (p2 runs up to 0x1e: the alpha ends above the
// table's, i.e. fully opaque.)
inline void commandColor1(Wk& w, int p2) {
    const int fade = p2 != 0 ? 0x14 - p2 : 0;
    const int rows = entryRows(w.type());
    for (int row = 0; row < rows; ++row) {
        const float percent = w.cursor() == row ? 100.0f : 55.0f;
        const int n = w.spriteCount[row];
        if (n <= 0) continue;
        const int bank = row < 2 ? pd::kControlRowBank[row][1] : 3;
        for (int slot = 0; slot < n; ++slot) {
            void* spr = rowSprite(row, slot);
            if (!spr) continue;
            const int idx = bank * 9 + slot;
            for (int k = 0; k < 4; ++k) {
                const int32_t* c = pd::kColorSelection2[idx][k];
                const int a = static_cast<int>(static_cast<float>(c[3] + fade * -5) * percent * 0.01f);
                const uint32_t word = uint32_t(c[0]) | (uint32_t(c[1]) << 8) | (uint32_t(c[2]) << 16) | alphaWord(a);
                Coating_Color(static_cast<char*>(spr) + 0x18, word, k);
            }
        }
    }
}

// _putmenuopen1 (0x21fb10): the same shape as _putmenuopen2; the Con_InitCheck hot-swap guard (a changed getIsDencon() forces MMenu_Open(2) and
// con_states 7) cannot fire for a controller that never changes and is not ported.
inline bool open1(Wk& w) {
    State& s = st();
    OptionData* opt = getOptionData();
    const int32_t* o = reinterpret_cast<const int32_t*>(opt);
    if (w.frame() == 0) {
        int top = gettop(w);
        const int type = w.type();
        int16_t* v = w.vals;
        if (type == 7) {
            if (o) { v[0] = static_cast<int16_t>(o[0x30 / 4]); v[1] = static_cast<int16_t>(o[0x44 / 4]); }
            if (w.lastType() == 2) { top = 0; w.cursor() = 0; }
            w.lastType() = 7;
        }
        // switch (gn_denkon = 2): Set_Contol_no(1); visible 1; cursor 0; print_rimit 1; entryMenuPadPut(0xc)
        con().controlerNo = 1;
        w.visible() = 1;
        w.cursor() = 0;
        s.printRimit = 1;
        con().beforeConno = v[1];                              // Set_Before_No(vals[1])
        // (print_rimit 2 -> pmenufunc0[3] = 0x24, 3 -> 0x2e; 1 leaves it as the previous menu left it)
        s.pm[1] = 0x14a;                                       // gn_denkon != 0
        s.pm[0] = 10;
        s.pm[2] = 0;
        const int rows = entryRows(type);
        freeAll(type);
        for (int row = 0; row < rows; ++row) {
            RegSprite rs{};
            rs.flags = 0;
            rs.field04 = 0;
            rs.field08 = 0;
            rs.field0c = -200;                                 // 0xffffff38
            rs.field10 = 0;
            rs.field14 = 0;
            rs.cropWidth = 0;
            rs.cropHeight = 0;
            rs.field20 = 0x1000;
            rs.field24 = 0x1000;
            rs.field28 = 0;
            const int t = gettop(w);
            const int n = w.spriteCount[row];
            void* group;
            if (row < s.printRimit + t) {
                if (row < t) group = entrySprAttachID(-1, -600, -0x38, n);
                else group = entrySprAttachID(-1, 0x2ee, (row - t) * (s.pm[3] + 0x38) + s.pm[1], n);
            } else {
                group = entrySprAttachID(-1, 600, 0x1a4, n);
            }
            auto* g = static_cast<gfx::SprAttachGroup*>(group);
            void* move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.3f) : nullptr;
            rowShadow(row).attach = group;
            rowShadow(row).move = move;
            const int32_t* glyph = rowGlyphs(type, row);
            const int bankPos = row < 2 ? pd::kControlRowBank[row][0] : 3;
            if (n > 0 && glyph) {
                for (int k = 0; k < n; ++k) {
                    const int idx = bankPos * 9 + k;
                    rs.field04 = pd::kXyzSelection2[idx][0];
                    rs.flags = (uint32_t(glyph[k]) - 0x173u) > 1u ? 0x8000u : 0x40008000u;
                    void* spr = makeSprite(glyph[k], rs);
                    int x = pd::kXyzSelection2[idx][1], y = pd::kXyzSelection2[idx][2];
                    if (glyph[k] == 0x173) {                    // the vibration chip: value * 0x34 + (bank 3, slot k)
                        x = w.vals[row] * 0x34 + pd::kXyzSelection2[27 + k][1];
                        y = pd::kXyzSelection2[27 + k][2];
                    } else if (glyph[k] == 0x174) {            // the chip of the second row: _T_print_control[value] + (bank 4, slot k)
                        const int pv = w.vals[row];
                        x = pd::kPrintControl[pv][0] + pd::kXyzSelection2[36 + k][1];
                        y = pd::kXyzSelection2[36 + k][2] + pd::kPrintControl[pv][1];
                    }
                    if (spr) setSprAttach(group, k, spr, x, y);
                }
            }
        }
        {   // the two cursor arrows (gn_denkon != 0: y offset 0x2a)
            int cx = -0x19;
            for (int a = 0; a < 2; ++a) {
                Entry_MenuArrowSprite(rows + a, s.pm[2] * (top - w.cursor()) + s.pm[0], (s.pm[3] + 0x38) * (w.cursor() - top) + s.pm[1], cx, 0x2a, a);
                if (void* aspr = rowSprite(rows + a, 0)) {
                    void* sh = reinterpret_cast<void*>(entrySprShade(aspr, 10));
                    menu_arrow_detail::arrow_shade[a] = sh;
                    shadeAlpha(sh, 0x80, 0xc);
                }
                cx += 0xfa;
            }
        }
        commandColor1(w, 0);
        for (int row = 0; row < rows; ++row) {
            void* sh = reinterpret_cast<void*>(entrySprShade(rowSprite(row, 0), 5));
            s.comaShade[row] = sh;
            shadeAlpha(sh, 0x60, 0x60 / 5);
        }
        for (int i = top; i < top + s.printRimit; ++i) incommand(s, i, i - top, s.printRimit);
        for (int i = 0; i < top; ++i) positionSet(i, -600, s.pm[1]);
        {
            const int cnt = w.count();
            if (top < cnt - s.printRimit && top + s.printRimit < cnt) {
                int i = cnt - 1;
                bool again;
                do {
                    positionSet(i, 0x2ee, (s.printRimit - 1) * (s.pm[3] + 0x38) + s.pm[1]);
                    again = s.printRimit + top < i;
                    --i;
                } while (again);
            }
        }
        Allmenu_Arrow_Inmove(w.raw);
        con().states[0] = 1;                                   // procConCheck: build the picture
    }
    Allmenu_Arrow_Stmove(w.raw);
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    if (f > 0x1e) return true;
    commandColor1(w, f);
    return false;
}

// _putmenuclose1 (0x2200d0)
inline bool close1(Wk& w) {
    OptionData* opt = getOptionData();
    int32_t* o = reinterpret_cast<int32_t*>(opt);
    int f = w.frame();
    if (f == 0) {
        if (w.type() == 7 && o) { o[0x30 / 4] = w.vals[0]; o[0x44 / 4] = w.vals[1]; }
        con().states[0] = 7;                                   // the picture slides out
        Allmenu_Attach_Enmove(w.raw);
        Allmenu_Arrow_Enmove(w.raw);
        f = w.frame();
    }
    ++f;
    w.frame() = static_cast<int16_t>(f);
    if (f == 0x14) {
        freeAll(w.type());
        return true;
    }
    commandColor1(w, static_cast<int16_t>(f) * -3 + 0x14);
    return false;
}

// _putmenunomove1 (0x220190): returns 1 when the counter is above 8 at entry (ten calls)
inline bool nomove1(Wk& w) {
    if (w.frame() > 8) return true;
    if (w.frame() == 0) {
        commandColor1(w, 0);
        Allmenu_Arrow_Psmove(w.raw, 0);
    }
    Allmenu_Arrow_Pomove(w.raw, 200, 0);
    w.frame() = static_cast<int16_t>(w.frame() + 1);
    return false;
}
// _putmenumove1 (0x2201d8)
inline bool move1(Wk& w) {
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    return f > 8;
}
// _putmenuseldecide1 (0x2201ec): the decided row flickers (even counter: the table colours, odd: x 1.5) for 0x1f calls
inline bool decide1(Wk& w) {
    const int sel = w.cursor();
    const int n = w.spriteCount[sel];
    const int bank = sel < 2 ? pd::kControlRowBank[sel][1] : 3;
    for (int slot = 0; slot < n; ++slot) {
        void* spr = rowSprite(sel, slot);
        if (!spr) continue;
        for (int k = 0; k < 4; ++k) {
            const int32_t* c = pd::kColorSelection2[bank * 9 + slot][k];
            const int a = (w.frame() & 1) == 0 ? static_cast<int>(static_cast<float>(c[3])) : static_cast<int>(static_cast<float>(c[3]) * 1.5f);
            const uint32_t word = uint32_t(c[0]) | (uint32_t(c[1]) << 8) | (uint32_t(c[2]) << 16) | alphaWord(a);
            Coating_Color(static_cast<char*>(spr) + 0x18, word, k);
        }
    }
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    return f >= 0x1f;
}
// _putmenuselerror1 (0x220330)
inline bool error1(Wk& w) {
    const int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    return f > 0x1e;
}
// _putmenuselready1 (0x220344): the pulsing alpha of the vibration chip (glyph 0x173) / the second row's chip (0x174), its position following the
// value (0x173: value * 0x34 + (bank 3 slot k); 0x174: _T_print_control[value] + (bank 4 slot k)), Allmenu_Arrow_Moveloop
inline int ready1(Wk& w) {
    State& s = st();
    Allmenu_Arrow_Moveloop(w.raw, 0);
    const int sel = w.cursor();
    if (w.frame() == 0) s.curAlpha = 0x20;
    const int32_t* glyph = rowGlyphs(w.type(), sel);
    const int n = w.spriteCount[sel];
    if (n > 0 && glyph) {
        for (int k = 0; k < n; ++k) {
            if (glyph[k] == 0x173) {
                if (auto* sub = rowSub(sel, k)) {
                    sub->dx = w.vals[sel] * 0x34 + pd::kXyzSelection2[27 + k][1];
                    sub->dy = pd::kXyzSelection2[27 + k][2];
                }
                paint(rowSprite(sel, k), (uint32_t(s.curAlpha) << 24) | 0x808080u);
                s.curAlpha -= 2;
                if (s.curAlpha < 0) s.curAlpha = 0x40;
            } else if (glyph[k] == 0x174) {
                if (auto* sub = rowSub(sel, k)) {
                    const int pv = w.vals[sel];
                    sub->dx = pd::kPrintControl[pv][0] + pd::kXyzSelection2[36 + k][1];
                    sub->dy = pd::kXyzSelection2[36 + k][2] + pd::kPrintControl[pv][1];
                }
                paint(rowSprite(sel, k), (uint32_t(s.curAlpha) << 24) | 0x808080u);
                s.curAlpha -= 2;
                if (s.curAlpha < 0) s.curAlpha = 0x40;
            }
        }
    }
    int f = w.frame() + 1;
    w.frame() = static_cast<int16_t>(f);
    if (f > 0x78) w.frame() = 1;
    return 0;
}

// -- procConCheck (0x1f2e60) / inConCheck (0x1f2b90) / Control_Crossline (0x1f2dc4): the controller picture of the page ---------------------
// For a controller that is not the analog type 4 (getIsDencon() != 4; the keyboard is 0). The picture group slides in from x 999 to the table's
// position (_t_entry_sprite), fades with the page, two thin teal boxes (the cross lines) frame it; closing (state 7) slides it out. The type 4
// branch (the brake calibration pass / fail indicators) is not ported.
// Control_Crossline(a): the vertical box x 0x19f .. 0x1a0, y 0 .. 0x1a3 and the horizontal box x 0 .. 599, y 0xf2 .. 0xf4, colour a << 24 | 0x7d8c5a
// (the host draws them; depth 0x14 of the static record at 0x6093e8).
inline void controlCrossline(int a) { con().crossAlpha = a & 0xff; }

inline void inConCheck() {
    ConCheck& c = con();
    RegSprite rs{};
    rs.flags = 0x8000;
    rs.field04 = 0;
    rs.field08 = 0;
    rs.field0c = -200;                                         // 0xffffff38
    rs.field10 = static_cast<int32_t>(0x80404040u);
    rs.field14 = 0;
    rs.cropWidth = 0;
    rs.cropHeight = 0;
    rs.field20 = 0x1000;
    rs.field24 = 0x1000;
    rs.field28 = 0;
    if (c.controlerNo == 0) { rs.field10 = 0; rs.field14 = 0; }
    const int no = c.controlerNo & 3;
    const int32_t* es = pd::kEntrySprite[no];
    const int n = es[0];
    c.attach = entrySprAttachID(-1, es[3], es[4], n);
    auto* g = static_cast<gfx::SprAttachGroup*>(c.attach);
    c.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.3f) : nullptr;
    for (int i = 0; i < n; ++i) {
        rs.cropHeight = 0;
        rs.cropWidth = 0;
        if (no == 3) {
            if (i == 3) rs.cropWidth = 10;
            else if (uint32_t(i - 4) < 2u) { rs.cropWidth = 0x24; rs.cropHeight = 0x24; rs.flags |= 0x40000000u; }
        }
        const int32_t* e = pd::kEntryControl[no * 20 + i];
        rs.field04 = e[1];
        void* head = hooks().fjHead ? hooks().fjHead(e[0]) : nullptr;
        void* spr = head ? entrySprite(nullptr, head, &rs) : nullptr;
        if (spr) setSprAttach(c.attach, i, spr, e[2], e[3]);
    }
    if (c.move) setSprMoveTo(c.move, es[1], es[2]);            // Position_Set(control_attach, x, y): the slide-in
    c.beforeConno = hooks().getIsDencon ? hooks().getIsDencon() : 0;
    c.alCnt = 0;
}

inline void conSprPaint(int i, uint32_t word) {
    auto* g = static_cast<gfx::SprAttachGroup*>(con().attach);
    if (!g || !g->sub_ptr || i < 0 || i >= g->count) return;
    paint(static_cast<gfx::SprAttachSub*>(g->sub_ptr)[i].obj, word);
}

// one tick (MenuTask runs it before MMenu_Main)
inline void procConCheck() {
    ConCheck& c = con();
    c.crossAlpha = -1;                                         // the boxes of a tick exist for that tick only (entryFastBox1)
    int* cs = c.states;
    if (cs[0] == 0) return;
    const int dencon = hooks().getIsDencon ? hooks().getIsDencon() : 0;
    if (dencon == 4) return;                                   // not ported: the analog type 4 calibration
    const int no = c.controlerNo & 3;
    const int count = pd::kEntrySprite[no][0];
    switch (cs[0]) {
    case 1:                                                    // build the picture (the first tick after the page opens)
        c.beforeConno = -1;
        freeControl();
        cs[1] = -1;
        inConCheck();
        cs[0] = 2;
        cs[2] = 0;
        return;
    case 2: {                                                  // fade in: 0x19 steps
        const float step = static_cast<float>(cs[2]);
        if (no == 0) {
            // (the Plug and Play picture of the first controller type: not used by the Options page)
            conSprPaint(0, (uint32_t(step * 2.6666667f) << 24) | 0x7d8c5au);
        } else {
            conSprPaint(0, (uint32_t(step * 2.56f) << 24) | 0x7d8c5au);
            for (int i = 1; i < count; ++i) {
                if (i == 3) {
                    conSprPaint(3, uint32_t(cs[2] * 0x5000000) | 0x808080u);
                } else {
                    const uint32_t u = 0x40u / uint32_t(i);
                    const uint32_t a = static_cast<uint32_t>((5.12f / static_cast<float>(i)) * step);
                    conSprPaint(i, (u << 16) | (u << 8) | u | (a << 24));
                }
            }
        }
        controlCrossline(cs[2] * 5);
        if (cs[2] + 1 < 0x19) {
            ++cs[2];
            return;
        }
        cs[0] = 4;
        cs[2] = 0;
        cs[3] = 0;
        return;
    }
    case 4:                                                    // steady
        controlCrossline(0x80);
        return;
    case 7:                                                    // slide out: 0x12 steps
        controlCrossline((0x12 - cs[2]) * 7);
        if (cs[2] == 0 && c.move) setSprMoveTo(c.move, pd::kEntrySprite[no][3], pd::kEntrySprite[no][4]);
        if (cs[2] > 0x11) {
            freeControl();
            cs[0] = 0;
            cs[2] = 0;
            return;
        }
        ++cs[2];
        return;
    default:
        return;
    }
}

// -- the states of the menu work (MMenu_Main's state function) ----------------------------------------------------------
// the gate table (0x616860, 9 words per subtype): subtype 1 (the Controller page) and 2 (the other pages); subtype 0 is the host's list
struct Gates {
    bool (*open)(Wk&) = nullptr;
    bool (*close)(Wk&) = nullptr;
    bool (*nomove)(Wk&) = nullptr;
    bool (*move)(Wk&) = nullptr;
    bool (*decide)(Wk&) = nullptr;
    bool (*error)(Wk&) = nullptr;
    int (*ready)(Wk&) = nullptr;
};
inline Gates& gates(int subtype) {
    static Gates g[3];
    static bool init = false;
    if (!init) {
        init = true;
        g[1] = Gates{&open1, &close1, &nomove1, &move1, &decide1, &error1, &ready1};
        g[2] = Gates{&open2, &close2, &nomove2, &move2, &decide2, &error2, &ready2};
    }
    return g[subtype < 0 || subtype > 2 ? 0 : subtype];
}

// MMenu_Open (0x21914c) for the menus of the engine
inline void mmenuOpen(int id) {
    State& s = st();
    initDesc();
    Wk& w = s.wk;
    s.menugid = id;
    Desc& d = s.desc[id];
    w.nextId = d.nextId;
    w.extra = d.extra;
    w.item = d.item;
    w.rowMax = d.rowMax;
    w.vals = d.vals;
    w.spriteCount = d.spriteCount;
    const int16_t prevProc = w.proc();
    w.type() = d.type;
    w.parent() = d.parent;
    w.count() = d.count;
    w.cursor() = d.sel0;
    w.visible() = d.visible;
    w.subtype() = d.subtype;
    w.old24() = prevProc;
    w.changed() = 1;
    w.proc() = 1;
    w.frame() = 0;
    w.stateA() = 0;
    w.fn = FnOpen;
    s.oneopen = 1;
    s.opclo = 1;
    s.open = true;
    s.handoff = -1;
    s.finishedPending = false;
}

// __MM_menuselready tail (0x219c..): mode -> the next state
inline int clampTop(const Wk& w) {                     // MMenu_Gettop semantics of the hub (r11_5 / r2_30)
    return menu_cmd_detail::commandPageTop(w.raw);
}
inline void hubTail(Wk& w, int mode, int preClamp) {
    const int16_t old = w.proc();
    w.proc() = static_cast<int16_t>(mode);
    w.old24() = old;
    w.changed() = 1;
    w.frame() = 0;
    w.stateA() = 0;
    switch (static_cast<uint16_t>(mode)) {
    case 1: w.fn = FnOpen; break;
    case 2: w.fn = FnReady; break;
    case 3: w.fn = FnDecide; break;
    case 4: w.fn = FnMove; break;
    case 5: w.fn = FnError; break;
    case 0xfffe: w.fn = FnIntClose; break;
    case 0xffff: w.fn = FnClose; break;
    default: break;
    }
    if (mode == 4) {
        w.stateA() = static_cast<int16_t>(st().moveKind);
        if (preClamp == clampTop(w)) w.fn = FnNoMove;
    }
}

// the Sound page's BGM listen row: _T_music_table
inline int musicId(int index) {
    return index >= 0 && index < 8 ? pd::kMusicTable[index] : 0;
}

// -- __MM_menuselready (0x21921c): the hub ------------------------------------------------------------------------------
inline void hub(Wk& w) {
    State& s = st();
    const int type = w.type();
    s.chgmode = 0;
    const int count = w.count();
    const int mn = std::min<int>(w.visible(), count);          // r6 / r3_2
    const int pre = clampTop(w);                                // r11_5
    const int subtype = w.subtype();
    if (gates(subtype).ready) gates(subtype).ready(w);
    if (s.chgmode != 0) {
        hubTail(w, s.chgmode, pre);
        return;
    }
    if (s.musicWaitcnt) --s.musicWaitcnt;
    int key = s.keyinfo;
    const int idx0 = w.cursor();
    OptionData* opt = getOptionData();
    int32_t* o = reinterpret_cast<int32_t*>(opt);
    uint8_t* ob = reinterpret_cast<uint8_t*>(opt);
    auto put16 = [&](int off, int val) {
        const uint16_t x = static_cast<uint16_t>(val);
        if (ob) std::memcpy(ob + off, &x, 2);
    };
    (void)idx0;
    // the value adjust shared by the left and right keys: the write back of the row values into optiondata
    auto valueWriteBack = [&]() {
        const int16_t* v = w.vals;
        if (type == 6) {
            if (o) o[8] = v[1];
            const int v2 = v[2] * 0x333;
            put16(0x24, v2);
            put16(0x2a, v[3] * 0x333);
            put16(0x28, v[4] * 0x333);
            put16(0x26, v[5] * 0x333);
            put16(0x2c, v[6] * 0x333);
            if (hooks().bgmSetVolume) hooks().bgmSetVolume(v2);
        } else if (type == 8) {
            if (o) o[0x12] = v[2];
        } else if (type == 5) {
            if (o) {
                o[0] = v[0];
                for (int i = 1; i <= 5; ++i) o[i] = v[i];
            }
        }
    };
    bool moved = false;
    if (mn > 1) {
        if (key & 0x1000) {                                     // cursor up
            s.chgmode = 4;
            w.prevSel() = w.cursor();
            menuSe(0);
            int c = w.cursor() - 1;
            if (static_cast<int16_t>(c) < 0) { c = w.count() - 1; s.moveKind = 2; }
            else s.moveKind = 1;
            w.cursor() = static_cast<int16_t>(c);
            s.keyinfo = 0;
            key = 0;
            moved = true;
        } else if ((key & 0x4000) != 0) {                       // cursor down (keyinfo << 0x11 < 0)
            s.chgmode = 4;
            w.prevSel() = w.cursor();
            menuSe(0);
            int c = w.cursor() + 1;
            if (w.count() <= c) { c = 0; s.moveKind = 1; }
            else s.moveKind = 2;
            w.cursor() = static_cast<int16_t>(c);
            s.keyinfo = 0;
            key = 0;
            moved = true;
        }
    }
    if (!moved) {
        const int sel = w.cursor();
        if (key & 0x8000) {                                      // left
            if (w.rowMax[sel] <= 0) {
                goto afterAdjust;                                // rings of the line menus (types 10..14): not on these pages
            }
            {
                bool consume = false;
                if (type == 6 && sel == 0 && s.musicWaitcnt == 0) {                 // the BGM listen row: preview the previous track
                    const int v = w.vals[sel];
                    const int id = v > 0 ? musicId(v - 1) : 0xd55;
                    if (hooks().bgmPlay) hooks().bgmPlay(id, 1);
                    s.musicWaitcnt = 0x32;
                    w.changed() = 1;
                } else {
                    w.changed() = 1;
                    if (s.musicWaitcnt != 0x32 && type == 6 && sel == 0) consume = true;
                }
                if (!consume) {
                    const bool dencon4 = hooks().getIsDencon ? hooks().getIsDencon() == 4 : false;
                    // `if (!con_states || getIsDencon() != 4) menuSe(1)`: con_states is the controller page's state word
                    if (s.con.states[0] == 0 || !dencon4) menuSe(1);
                    int16_t* v = w.vals;
                    const int16_t mx = w.rowMax[sel];
                    if (v[sel] != 0) {
                        v[sel] = static_cast<int16_t>(v[sel] - 1);
                    } else if (mx != 0x15) {
                        v[sel] = static_cast<int16_t>(mx > 9 ? 0 : mx - 1);
                    } else {
                        v[sel] = 0x14;                          // 0x15 - 1
                    }
                    valueWriteBack();
                }
                s.keyinfo = 0;
                key = 0;
            }
        } else if (key & 0x2000) {                               // right
            if (w.rowMax[sel] <= 0) {
                goto afterAdjust;
            }
            {
                bool consume = false;
                if (type == 6 && sel == 0 && s.musicWaitcnt == 0) {                 // the BGM listen row: preview the next track
                    const int v = w.vals[sel];
                    const int id = v <= 5 ? musicId(v + 1) : 0x17;
                    if (hooks().bgmPlay) hooks().bgmPlay(id, 1);
                    s.musicWaitcnt = 0x32;
                    w.changed() = 1;
                } else {
                    w.changed() = 1;
                    if (s.musicWaitcnt != 0x32 && type == 6 && sel == 0) consume = true;
                }
                if (!consume) {
                    const bool dencon4 = hooks().getIsDencon ? hooks().getIsDencon() == 4 : false;
                    if (s.con.states[0] == 0 || !dencon4) menuSe(1);
                    int16_t* v = w.vals;
                    const int16_t mx = w.rowMax[sel];
                    if (v[sel] == 0x14) v[sel] = static_cast<int16_t>(-1);
                    const int nv = static_cast<int16_t>(v[sel] + 1);
                    v[sel] = static_cast<int16_t>(nv);
                    if (nv >= mx) v[sel] = static_cast<int16_t>(mx > 9 ? mx - 1 : 0);
                    valueWriteBack();
                }
                s.keyinfo = 0;
                key = 0;
            }
        }
    }
afterAdjust:
    if (!moved) {
        if (key & 0x40) {                                        // cancel
            menuSe(3);
            if (w.parent() == -1) return;
            s.chgmode = -1;
            s.desc[s.menugid].sel0 = w.cursor();                 // *(mdgroup[menugid] + 0x22) = cursor
            w.stateB() = 2;
        } else if ((key & 0x20) != 0) {                          // decide
            const int type2 = w.type();
            if (type2 == 7 && getIsDencon() == 4) return;
            const int sel = w.cursor();
            if (w.item[sel] == -1) {
                menuSe(4);
                s.chgmode = 5;
            } else {
                const int next = w.nextId[sel];
                if (next == -3) return;                          // disabled
                s.chgmode = 3;
                s.desc[s.menugid].sel0 = static_cast<int16_t>(sel);
                w.stateB() = 1;
                if (type2 == 5) {
                    if (sel != 6) { s.chgmode = -1; menuSe(3); }
                    else menuSe(2);
                } else if (type2 == 6 || type2 == 7) {
                    s.chgmode = -1;
                    menuSe(3);
                } else if (type2 == 8) {
                    if (sel == 2) { s.chgmode = -1; menuSe(3); }
                    else menuSe(2);
                } else {
                    menuSe(2);
                }
            }
        }
    }
    if (s.chgmode == 0) return;
    hubTail(w, s.chgmode, pre);
}

// -- __MM_menuclose (0x218f14): decide / cancel -> the next menu ---------------------------------------------------------
// Returns true when the menu is closed (finished or handed on). state_b 2 (cancel): the parent; state_b 1: the row's next menu id (-1: the
// menu finishes: field_24 = 0 and MenuTask runs the sub process of the type).
inline void mmenuClose(Wk& w) {
    State& s = st();
    Gates& g = gates(w.subtype());
    if (g.close && !g.close(w)) return;
    const int type = w.type();
    const int sel = w.cursor();
    int next;
    const int sb = static_cast<uint16_t>(w.stateB());
    if (sb == 2) {
        const int parent = s.desc[type].parent;
        if (parent == -3) {                                      // the title return
            w.old24() = w.proc();
            w.changed() = 1;
            s.menugid = -1;
            w.proc() = 0;
            w.frame() = 0;
            w.stateA() = 0;
            s.oneopen = 0;
            s.finishedPending = true;
            s.finishedType = type; s.finishedSel = sel; s.finishedStateB = 2;
            return;
        }
        next = parent;
    } else {
        const int n = w.nextId[sel];
        if (n == -1) {
            if (sb == 1) {                                       // the menu finishes
                w.old24() = w.proc();
                w.changed() = 1;
                w.proc() = 0;
                w.frame() = 0;
                w.stateA() = 0;
                s.oneopen = 0;
                s.menugid = -1;
                s.finishedPending = true;
                s.finishedType = type; s.finishedSel = sel; s.finishedStateB = sb;
                return;
            }
            next = s.menugid;                                    // reopen the same menu
        } else if (sb != 1) {
            next = s.menugid;
        } else {
            next = n;
        }
    }
    // the inline MMenu_Open of `next`
    if (next >= 5 && next <= 8) {
        const int16_t lastType = w.lastType();
        const int16_t keepB = w.stateB();
        mmenuOpen(next);
        w.lastType() = lastType;
        w.stateB() = keepB;
        return;
    }
    // a menu the host drives (the Options list): hand over
    s.handoff = next;
    s.menugid = -1;
    s.open = false;
    w.old24() = w.proc();
}

// MMenu_Main (0x219bb0), called once per logic tick after the page procs (MenuTask order) with the menu key word of the tick
inline void mmenuMain(int key) {
    State& s = st();
    s.opclo = 0;
    if (s.menugid < 0) return;
    Wk& w = s.wk;
    if (w.changed() != 0) w.changed() = 0;
    if (key != 0) {
        s.keyinfo = key;
        s.keybuf = 9;
    } else if (s.keybuf != 0) {
        const int c = s.keybuf--;
        if (c == 1) s.keyinfo = 0;
    }
    Gates& g = gates(w.subtype());
    switch (w.fn) {
    case FnOpen:                                                  // __MM_menuopen (0x218db0)
        if (g.open && g.open(w)) {
            w.changed() = 1;
            w.fn = FnReady;
            w.old24() = w.proc();
            w.proc() = 2;
            w.frame() = 0;
            w.stateA() = 0;
        }
        break;
    case FnReady:
        hub(w);
        break;
    case FnMove:                                                  // __MM_menuselmove (0x218e54): the move gate, then ready
        if (g.move && g.move(w)) {
            w.changed() = 1; w.fn = FnReady; w.old24() = w.proc(); w.proc() = 2; w.frame() = 0; w.stateA() = 0;
        }
        break;
    case FnNoMove:                                                // __MM_menuselnomove (0x218e94)
        if (g.nomove && g.nomove(w)) {
            w.changed() = 1; w.fn = FnReady; w.old24() = w.proc(); w.proc() = 2; w.frame() = 0; w.stateA() = 0;
        }
        break;
    case FnError:                                                 // __MM_menuselerror (0x218e14)
        if (g.error && g.error(w)) {
            w.changed() = 1; w.fn = FnReady; w.old24() = w.proc(); w.proc() = 2; w.frame() = 0; w.stateA() = 0;
        }
        break;
    case FnDecide:                                                // __MM_menuseldecide (0x218ed4): the decide gate, then the close state
        if (g.decide && g.decide(w)) {
            w.changed() = 1; w.fn = FnClose; w.old24() = w.proc(); w.proc() = 0xffff; w.frame() = 0; w.stateA() = 0;
        }
        break;
    case FnIntClose:                                              // __MM_menuintclose (0x218df0): no gate
        w.changed() = 1; w.fn = FnReady; w.old24() = w.proc(); w.proc() = 2; w.frame() = 0; w.stateA() = 0;
        break;
    case FnClose:
        mmenuClose(w);
        break;
    }
}

// MenuTask (0x1ef81c) sees a finished menu (field_24 == 0 with the changed flag set): the host reads it once
inline bool takeFinished(int& type, int& sel, int& stateB) {
    State& s = st();
    if (!s.finishedPending) return false;
    s.finishedPending = false;
    type = s.finishedType;
    sel = s.finishedSel;
    stateB = s.finishedStateB;
    return true;
}

}  // namespace optpage
}  // namespace dgf
