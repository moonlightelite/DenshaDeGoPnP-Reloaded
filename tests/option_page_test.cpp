// option_page_test.cpp - the Options sub pages (graphics/option_page.h: MMenu types 5 Display / 6 Sound / 8 Save-Load, subtype 2) against the
// original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree): the descriptor data, _putmenuopen2's build (rows, sprite
// counts, the choice chip and label positions, the slider knob, the Command_Color_2 fade), the 0x15-call open, the hub of __MM_menuselready
// (cursor move and wrap, the value adjust rules by choice maximum, the optiondata write-back, the key buffer), _putmenuclose2's write-back and
// slide-out, and the close into the next menu (-1 finishes, 2 hands back to the Options list).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/option_page.h"
using namespace dgf;
namespace op = dgf::optpage;
namespace pd = dgf::option_page_data;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head heads[0x800];

static std::vector<int> se;
static std::vector<std::pair<int, int>> bgm;
static std::vector<int> bgmVol;

static uint8_t g_commandAttach[24 * 0x94];
static uint8_t g_spriteMax[24 * 4];
static int g_grid[4];
static int g_rimit;
static uint64_t g_addr0;

static void bindAll() {
    // the sprite-layer seams Entry_MenuArrowSprite (the cursor arrows) goes through, as the renderer binds them (bindMenuSpritePath)
    namespace cdm = menu_cmd_detail;
    namespace ed = entry_detail;
    cdm::command_attach = g_commandAttach;
    cdm::sprite_max = g_spriteMax;
    cdm::pmenufunc0 = reinterpret_cast<uint8_t*>(g_grid);
    cdm::print_rimit = reinterpret_cast<uint8_t*>(&g_rimit);
    cdm::addr_0 = reinterpret_cast<uint8_t*>(&g_addr0);
    ed::s_attachId = dgf::entrySprAttachID;
    ed::s_setAttach = [](void* grp, int slot, void* spr, int dx, int dy) { (void)dgf::setSprAttach(grp, slot, spr, dx, dy); };
    ed::s_entrySprite = [](void* win, void* tex, const void* reg) -> void* { return dgf::entrySprite(win, tex, static_cast<const dgf::RegSprite*>(reg)); };
    ed::s_sprShade = [](void* spr, int idx) -> uintptr_t { return dgf::entrySprShade(spr, idx); };
    ed::s_alpha = [](void* sh, int a, int m) { dgf::shadeAlpha(sh, a, m); };
    ed::s_moveSlowdown = [](void* x, void* y, int tx, int ty, float f) -> void* { return dgf::entrySprMoveSlowdown(x, y, tx, ty, f); };
    ed::s_getTxm = [](void*, int glyph) -> void* { return glyph >= 0 && glyph < 0x800 ? &heads[glyph] : nullptr; };
    auto& h = op::hooks();
    h.usHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.sePlay = [](int c) { se.push_back(c); };
    h.bgmPlay = [](int id, int loop) { bgm.push_back({id, loop}); };
    h.bgmSetVolume = [](int v) { bgmVol.push_back(v); };
    h.getIsDencon = []() { return 0; };
}

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static void resetEngine() {
    op::st() = op::State{};
    op::music() = op::MusicNames{};
    for (int r = 0; r < 0x40; ++r) menuAttachShadow(r * 0x94) = MenuAttachShadow{};
    op::initDesc();
}

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x400);
    initSprAttach(0x40, 0x40);
    initSprMove(0x80);
    initSprShade(0x40);
    CHECK(gs.spBuff && gs.sprattachPool && gs.sprmove, "pools allocated");
    for (int i = 0; i < 0x800; ++i) heads[i] = Head{0, 40, 16, 0, 0, 0};
    bindAll();

    // the default optiondata (initOptionData 0x2017bc): the six display flags 1, the volumes 0x3000, autosave off
    auto defaults = [] {
        gs.save.options = OptionData{};
        auto& o = gs.save.options;
        o.flag_00 = o.flag_04 = o.flag_08 = o.flag_0c = o.flag_10 = o.flag_14 = 1;
        o.flag_30 = 1;
    };
    auto tick = [](int key = 0) { op::mmenuMain(key); };
    auto openPage = [&](int type) {
        resetEngine();
        op::bindSeams();
        defaults();
        se.clear(); bgm.clear(); bgmVol.clear();
        op::mmenuOpen(type);
        op::st().wk.lastType() = 2;     // MMenu_Open from the Options list
    };
    auto sprOf = [](int row, int slot) { return op::rowSprite(row, slot); };
    auto subDx = [](int row, int slot) { auto* s = op::rowSub(row, slot); return s ? s->dx : -99999; };
    auto subDy = [](int row, int slot) { auto* s = op::rowSub(row, slot); return s ? s->dy : -99999; };
    auto word = [](void* spr, int k) { return spr ? rdU(spr, 0x30 + k * 8) : 0u; };

    // ── 1. the descriptors (mdgroup 0x6168d0) ──
    CHECK(pd::kDesc[5].type == 5 && pd::kDesc[5].parent == 2 && pd::kDesc[5].count == 6 && pd::kDesc[5].visible == 3 && pd::kDesc[5].subtype == 2,
          "Display: type 5, parent 2, 6 rows, 3 visible, subtype 2");
    CHECK(pd::kDesc[6].count == 7 && pd::kDesc[6].visible == 3 && pd::kDesc[7].subtype == 1 && pd::kDesc[8].count == 3, "Sound 7 rows, Controller subtype 1, Save/Load 3 rows");
    CHECK(pd::kDesc[2].nextId[0] == 5 && pd::kDesc[2].nextId[3] == 8 && pd::kDesc[2].nextId[4] == -1, "the Options list opens {5, 6, 7, 8, -1}");
    CHECK(pd::kDesc[8].nextId[0] == -1 && pd::kDesc[8].nextId[2] == 2, "Save/Load: the data rows finish, the autosave row returns to the list");
    CHECK(pd::kMenuEntryTable[5][0] == 6 && pd::kMenuEntryTable[6][0] == 7 && pd::kMenuEntryTable[8][0] == 3 && pd::kMenuEntryTable[5][1] == 2, "menu_entrytable rows / arrows");

    // ── 2. the Display page: _putmenuopen2 frame 0 ──
    openPage(5);
    {
        op::Wk& w = op::st().wk;
        CHECK(w.type() == 5 && w.count() == 6 && w.visible() == 3 && w.cursor() == 0 && w.fn == op::FnOpen, "MMenu_Open(5) seeds the menu work");
        tick();
        CHECK(w.vals[0] == 0 && w.vals[1] == 0 && w.vals[5] == 0, "values from optiondata: speed meter flag 1 -> 0 (normal), booleans 1 - flag");
        CHECK(op::st().printRimit == 3 && op::st().pm[0] == 0xb4 && op::st().pm[1] == 0x74 && op::st().pm[2] == 0x46 && op::st().pm[3] == 0x2e, "pmenufunc0 {0xb4, 0x74, 0x46, 0x2e}");
        const int expectCount[6] = {8, 7, 7, 7, 7, 7};
        for (int r = 0; r < 6; ++r) {
            auto* g = op::rowGroup(r);
            CHECK(g && g->count == expectCount[r], "row sprite counts 8 / 7 x 5");
        }
        // the visible window: rows 0..2 slide to {180 - 70 k, 116 + 102 k}; the rows below park at x = 0x2ee
        CHECK(op::rowMove(0)->tgtX == 180 && op::rowMove(0)->tgtY == 116, "row 0 target (180, 116)");
        CHECK(op::rowMove(1)->tgtX == 110 && op::rowMove(1)->tgtY == 218, "row 1 target (110, 218)");
        CHECK(op::rowMove(2)->tgtX == 40 && op::rowMove(2)->tgtY == 320, "row 2 target (40, 320)");
        CHECK(op::rowMove(3)->tgtX == 0x2ee && op::rowMove(5)->tgtX == 0x2ee && op::rowMove(5)->tgtY == 320, "rows 3..5 wait at the right edge");
        // the choice chip (glyph 0x17c, slot 4): x = value * 100 + (3 - choices) * 100 + 70, y 30
        CHECK(subDx(0, 4) == 70 && subDy(0, 4) == 30, "speed meter chip at value 0 (3 choices): x 70");
        CHECK(subDx(1, 4) == 170 && subDy(1, 4) == 30, "distance meter chip at value 0 (2 choices): x 170");
        // the labels are centred: x - width / 2 (heads are 40 wide), y 32
        CHECK(subDx(0, 5) == 325 - 20 && subDx(0, 6) == 221 - 20 && subDx(0, 7) == 120 - 20 && subDy(0, 5) == 32, "labels centred on 325 / 221 / 120");
        CHECK(subDx(0, 2) == 78 && subDy(0, 2) == 6 && subDx(0, 3) == 4 && subDy(0, 3) == 4, "title (78, 6) and icon (4, 4) of the choice bank");
        // the colours of frame 1 of the fade: alpha 128 - 5 * 19 = 33 at 100 %, below 0x20 at 55 % -> 0x20
        CHECK(word(sprOf(0, 0), 0) == (92u | 113u << 8 | 112u << 16 | 33u << 24), "row 0 plate corner 0 (selected, fade step 1)");
        CHECK(word(sprOf(1, 0), 0) == (92u | 113u << 8 | 112u << 16 | 0x20000000u), "row 1 plate (55 %): alpha lifted to 0x20");
        CHECK(w.frame() == 1, "frame counter 1 after the first call");
        for (int i = 2; i <= 20; ++i) tick();
        CHECK(w.fn == op::FnOpen && word(sprOf(0, 0), 0) == (92u | 113u << 8 | 112u << 16 | 128u << 24), "call 20: the fade is complete (alpha 128)");
        tick();
        CHECK(w.fn == op::FnReady && w.proc() == 2 && w.frame() == 0, "the 21st call returns 1: __MM_menuopen hands over to the ready state");
    }

    // ── 3. the hub on the Display page ──
    {
        op::Wk& w = op::st().wk;
        se.clear();
        tick(0x4000);                                           // down: row 0 -> 1, the window does not shift: nomove
        CHECK(w.cursor() == 1 && w.fn == op::FnNoMove, "down moves the cursor (window unchanged: nomove)");
        CHECK(w.proc() == 4, "the hub tail writes the move process state 4");
        CHECK(!se.empty() && se[0] == 2, "cursor move: menuSe(0) = SePlay(2)");
        // the key buffer: a key pressed 2 ticks later is consumed when the page is ready again (nomove lasts 9 calls)
        tick();
        tick(0x4000);
        for (int i = 0; i < 6; ++i) tick();
        CHECK(w.fn == op::FnNoMove && w.cursor() == 1, "nomove still running at tick 9");
        tick();
        CHECK(w.fn == op::FnReady, "ready again");
        tick();
        CHECK(w.cursor() == 2 && w.fn == op::FnMove, "the buffered key moves the cursor (window shifts: move)");
        // finish the move, then the value adjust on row 2 (G sensor, 2 choices): right 0 -> 1 -> wraps to 0
        for (int i = 0; i < 12 && w.fn != op::FnReady; ++i) tick();
        CHECK(w.fn == op::FnReady, "back in ready");
        tick(0x2000);
        CHECK(w.vals[2] == 1 && gs.save.options.flag_08 == 1, "right: value 1; optiondata word 2 receives the raw value");
        tick(0x2000);
        CHECK(w.vals[2] == 0, "right again: wraps to 0 (max 2 <= 9)");
        tick(0x8000);
        CHECK(w.vals[2] == 1, "left at 0: wraps to max - 1 (max 2 <= 9)");
    }

    // ── 4. cancel: close2 writes the values back (Display: speed meter 1 -> flag 2, booleans inverted again), 20 calls, then the parent ──
    {
        op::Wk& w = op::st().wk;
        // the previous section left the cursor on row 2 (G sensor) with value 1
        tick(0x2000);                                          // value 1 -> 0 (wrap)
        for (int i = 0; i < 12 && w.fn != op::FnReady; ++i) tick();
        tick(0x40);                                            // cancel
        CHECK(w.fn == op::FnClose && w.stateB() == 2, "cancel: the close state, state_b 2");
        CHECK(!se.empty() && se.back() == 7, "cancel: menuSe(3) = SePlay(7)");
        w.vals[0] = 1;                                         // the speed meter row says the second choice -> flag 2 on close
        w.vals[1] = 1;                                         // distance meter off -> flag_04 = 1 - 1 = 0
        for (int i = 0; i < 19; ++i) tick();
        CHECK(op::st().handoff < 0 && op::st().menugid == 5, "19 close calls: the page is still up");
        tick();
        CHECK(gs.save.options.flag_00 == 2 && gs.save.options.flag_04 == 0 && gs.save.options.flag_08 == 1, "close: flag_00 2, distance meter off, the others 1");
        CHECK(op::st().handoff == 2 && !op::st().open, "the 20th call frees the page and hands over to the Options list (parent 2)");
        CHECK(op::rowGroup(0) == nullptr && op::rowGroup(6) == nullptr, "every row and arrow group is freed");
    }

    // ── 5. decide on a Display row closes into the list with the value kept; the list's cursor is the decided row ──
    openPage(5);
    {
        op::Wk& w = op::st().wk;
        for (int i = 0; i < 21; ++i) tick();
        tick(0x2000);                                          // speed meter: 0 -> 1
        tick(0x20);                                            // decide on row 0
        CHECK(w.fn == op::FnClose && w.stateB() == 1 && op::st().desc[5].sel0 == 0, "decide on a Display row: close state, state_b 1");
        CHECK(se.back() == 7, "decide on a Display row plays menuSe(3)");
        for (int i = 0; i < 20; ++i) tick();
        CHECK(op::st().handoff == 2 && gs.save.options.flag_00 == 2, "closes into the list; 2 is stored");
    }

    // ── 6. the Sound page: 7 rows, sliders wrap 20 <-> 0, the volumes are stored x 0x333, BgmSetVolume follows ──
    openPage(6);
    {
        op::Wk& w = op::st().wk;
        gs.save.options.bgmVolume = 0x3000;                    // 15 steps
        for (int i = 0; i < 21; ++i) tick();
        CHECK(w.vals[2] == 0x3000 / 0x333 && w.vals[1] == 0, "Sound: BGM volume row = 0x3000 / 0x333 = 15, voice row 0");
        tick(0x4000); for (int i = 0; i < 12; ++i) tick();     // down to the voice row
        tick(0x4000); for (int i = 0; i < 12; ++i) tick();     // down to the BGM volume row (a slider: max 21)
        CHECK(w.cursor() == 2 && w.rowMax[2] == 21, "cursor on the BGM volume slider (max 0x15)");
        tick(0x2000);
        CHECK(w.vals[2] == 16 && !bgmVol.empty() && bgmVol.back() == 16 * 0x333, "right: 16, BgmSetVolume(16 * 0x333)");
        w.vals[2] = 20;
        tick(0x2000);
        CHECK(w.vals[2] == 0, "slider at 20: right wraps to 0 (value 0x14 -> 0xffff + 1)");
        tick(0x8000);
        CHECK(w.vals[2] == 0x14, "slider at 0: left wraps to 20 (max 0x15)");
        w.vals[2] = 3;
        tick(0x8000);
        CHECK(w.vals[2] == 2, "left: 2");
        // the BGM listen row: right plays the next track (_T_music_table), music_waitcnt 0x32 blocks the next key for 50 ticks
        w.cursor() = 0;
        bgm.clear();
        tick(0x2000);
        CHECK(w.vals[0] == 1 && bgm.size() == 1 && bgm[0].first == pd::kMusicTable[1] && bgm[0].second == 1, "BGM listen: right plays _T_music_table[1]");
        tick(0x2000);
        CHECK(w.vals[0] == 1 && bgm.size() == 1, "music_waitcnt != 0: the next key is swallowed");
        // leaving the page restores the menu music: BgmPlay(0x1b, 1) at the close; the volumes are stored x 0x333
        w.vals[2] = 10;
        tick(0x40);
        for (int i = 0; i < 20; ++i) tick();
        CHECK(!bgm.empty() && bgm.back().first == 0x1b && bgm.back().second == 1, "close: BgmPlay(0x1b, 1)");
        uint16_t bv = 0;
        std::memcpy(&bv, reinterpret_cast<uint8_t*>(&gs.save.options) + 0x24, 2);
        CHECK(bv == 10 * 0x333 && op::st().handoff == 2, "close: BGM volume stored as 10 * 0x333, back to the list");
    }

    // ── 7. the Save / Load page: the data rows finish the menu (MenuTask sub process 17), the autosave row returns ──
    openPage(8);
    {
        op::Wk& w = op::st().wk;
        gs.save.options.autosave_enabled = 0;
        for (int i = 0; i < 21; ++i) tick();
        CHECK(w.vals[2] == 1, "Save/Load: autosave off -> value 1 (the second choice highlighted)");
        tick(0x20);                                            // decide on row 0 (Data load)
        CHECK(w.fn == op::FnDecide && w.stateB() == 1 && se.back() == 3, "decide on a data row: the decide state, menuSe(2) = SePlay(3)");
        for (int i = 0; i < 31; ++i) tick();
        CHECK(w.fn == op::FnClose, "31 decide calls (0x1f), then the close state");
        for (int i = 0; i < 20; ++i) tick();
        int type = -1, sel = -1, sb = -1;
        CHECK(op::takeFinished(type, sel, sb) && type == 8 && sel == 0 && sb == 1, "Data load row: the menu finishes (field_24 == 0)");
        CHECK(op::st().handoff < 0, "no hand over to the list: MenuTask runs the sub process");
    }
    openPage(8);
    {
        op::Wk& w = op::st().wk;
        for (int i = 0; i < 21; ++i) tick();
        tick(0x4000); for (int i = 0; i < 10; ++i) tick();
        tick(0x4000); for (int i = 0; i < 10; ++i) tick();
        CHECK(w.cursor() == 2, "cursor on the autosave row");
        tick(0x8000);
        CHECK(w.vals[2] == 0 && gs.save.options.autosave_enabled == 0, "left: value 0, the raw value goes to +0x48 until the close fixes it");
        tick(0x20);
        CHECK(w.fn == op::FnClose && se.back() == 7, "decide on the autosave row closes (menuSe(3))");
        for (int i = 0; i < 20; ++i) tick();
        CHECK(gs.save.options.autosave_enabled == 1 && gs.autoSaveFlg == 1 && op::st().handoff == 2, "close: autosave_enabled = 1 - value = 1, autoseve_flg 1, back to the list");
    }

    // ── 8. the Controller page (subtype 1, type 7): one visible row at the bottom left, the controller picture of procConCheck ──
    openPage(7);
    {
        op::hooks().fjHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
        op::Wk& w = op::st().wk;
        gs.save.options.flag_30 = 2;
        gs.save.options.unk_44 = 1;
        auto tickC = [&](int key = 0) { op::procConCheck(); op::mmenuMain(key); };
        tickC();
        CHECK(w.vals[0] == 2 && w.vals[1] == 1, "values from optiondata +0x30 / +0x44");
        CHECK(w.visible() == 1 && w.cursor() == 0 && op::st().printRimit == 1, "gn_denkon 2: one visible row, cursor 0");
        CHECK(op::st().pm[0] == 10 && op::st().pm[1] == 0x14a && op::st().pm[2] == 0, "grid x 10, y 0x14a, no x step");
        CHECK(op::con().controlerNo == 1 && op::con().states[0] == 1, "Set_Contol_no(1), con_states 1");
        CHECK(op::rowMove(0)->tgtX == 10 && op::rowMove(0)->tgtY == 0x14a, "row 0 slides to (10, 0x14a)");
        CHECK(op::rowMove(1)->tgtX == 0x2ee, "row 1 waits at the right edge");
        auto* chipSub = op::rowSub(0, 5);                       // glyph 0x173
        CHECK(chipSub && chipSub->dx == 2 * 0x34 + pd::kXyzSelection2[27 + 5][1] && chipSub->dy == pd::kXyzSelection2[27 + 5][2],
              "vibration chip x = value * 0x34 + (bank 3, slot 5)");
        CHECK(op::rowGroup(2) && op::rowGroup(3), "the two cursor arrows (rows 2 and 3)");
        // procConCheck: tick 2 builds the picture (state 1), 25 ticks fade it in (state 2), then state 4
        tickC();
        CHECK(op::con().states[0] == 2 && op::con().attach, "state 1 built the picture group");
        auto* pg = static_cast<gfx::SprAttachGroup*>(op::con().attach);
        CHECK(pg && pg->count == 4, "controller 1: 4 sprites (ellipse, picture, shadow copy, caption)");
        CHECK(rdI(op::con().move, offsetof(SprMoveEntry, tgtX)) == 200 && rdI(op::con().move, offsetof(SprMoveEntry, tgtY)) == 84, "the picture slides to (200, 84)");
        tickC();                                                // fade step 0
        CHECK(op::con().crossAlpha == 0, "cross lines at step 0: alpha 0");
        for (int i = 1; i <= 10; ++i) tickC();
        CHECK(op::con().crossAlpha == 50, "cross lines at step 10: alpha 50 (5 per step)");
        for (int i = 0; i < 20; ++i) tickC();
        CHECK(op::con().states[0] == 4 && op::con().crossAlpha == 0x80, "state 4: the cross lines at 0x80");
        {
            auto* sub = static_cast<gfx::SprAttachSub*>(pg->sub_ptr);
            const uint32_t w0 = rdU(sub[0].obj, 0x30);
            CHECK(w0 == ((uint32_t(24 * 2.56f) << 24) | 0x7d8c5au), "the ellipse is painted teal with alpha 24 * 2.56 at the last fade step");
            CHECK(rdU(sub[3].obj, 0x30) == (24u * 0x5000000u | 0x808080u), "the caption alpha 5 * step");
            CHECK(rdU(sub[1].obj, 0x30) >> 24 == uint32_t(5.12f * 24), "the picture alpha 5.12 * step");
        }
        // finish the page's 31-call open (the fade of Command_Color_1 overshoots the table alpha), then a value change and the close
        for (int i = 0; i < 12; ++i) tickC();
        CHECK(w.fn == op::FnReady, "the page is ready after 31 open calls");
        tickC(0x2000);
        CHECK(w.vals[0] == 3, "right: 2 -> 3");
        tickC(0x40);
        for (int i = 0; i < 12; ++i) tickC();
        for (int i = 0; i < 25; ++i) tickC();
        CHECK(op::st().handoff == 2, "cancel: the page hands back to the list");
        CHECK(gs.save.options.flag_30 == 3, "close: vibration strength written to +0x30");
        CHECK(op::con().states[0] == 0 && op::con().attach == nullptr, "the picture slid out and was freed (con_states 0)");
    }

    std::printf("%s: %d failure(s)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
