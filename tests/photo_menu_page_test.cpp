// photo_menu_page_test.cpp - the museum's photo ring (graphics/photo_menu.h: inPhotoMenu 0x1fb23c, Entry_PhotoMenuSprite 0x1faff4,
// procPhotoMenu 0x1fb2a8, outPhotoMenu 0x1fb764, Photo_Key0..4, set_introphoto_init 0x1f66e0) against the original's behaviour as read from the
// decompiles (Ghidra and Binary Ninja agree): the four plate sprites and the BgPic request of the open, the layout / 22-frame fade-in timeline,
// the next-photograph step (the scan skips the cards without a photograph and wraps), the space-key toggle (states 10 / 9, the latch), the cancel
// and aux exits with the 100-frame close fade (its alpha byte wraps), the gallery cursor jump of set_introphoto_init and the key table.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/intro_menu.h"
#include "graphics/photo_menu.h"
using namespace dgf;
namespace pm = dgf::photomenu;
namespace im = dgf::intromenu;
namespace mvd = dgf::museum_viewer_data;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;
struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head heads[0x800];
static std::vector<int> se, headReq;
static std::vector<std::vector<int>> bgReq;            // com_entryBgPic(slot, id, proc)
static std::vector<std::vector<int>> bgRgb;
static int cancelBg[8], onWord = 0, autoMenu = 0, padInit = 0, padCancel = 0;
static std::vector<int> padEntry;

static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static void bind() {
    auto& h = pm::hooks();
    h.usHead = [](int id) -> void* { headReq.push_back(id); return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.sePlay = [](int c) { se.push_back(c); };
    h.entryBgPic = [](int slot, int id, int proc) { bgReq.push_back({slot, id, proc}); };
    h.setBgPicRGB = [](int r, int g, int b) { bgRgb.push_back({r, g, b}); };
    h.cancelBgPic = [](int slot) { if (slot >= 0 && slot < 8) ++cancelBg[slot]; };
    h.onBgWord = [] { ++onWord; };
    h.autoBgPicMenu = [] { ++autoMenu; };
    h.initMenuPadPut = [] { ++padInit; };
    h.entryMenuPadPut = [](int n) { padEntry.push_back(n); };
    h.cancelMenuPadPut = [] { ++padCancel; };
}

static void open(int card) {
    im::State& g = im::state();
    g.photono = card;
    pm::env() = pm::Env{};
    se.clear();
    headReq.clear();
    bgReq.clear();
    bgRgb.clear();
    padInit = padCancel = 0;
    padEntry.clear();
    pm::inPhotoMenu();
}
static void tick(uint32_t key = 0) {
    pm::env().keyP = key;
    pm::env().keyF = key;
    pm::procPhotoMenu();
}
static void untilState(int st, int maxTicks = 300) {
    int g = 0;
    while (pm::state().st != st && g++ < maxTicks) tick();
}
// the alpha byte painted on the plates (word +0x30 of sprite 0), r | g << 8 | b << 16 | a << 24
static uint32_t plateWord(int i) { return rdU(pm::state().attach.spr[i], 0x30); }

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x400);
    initSprAttach(0x80, 0x40);
    initSprMove(0x100);
    initSprShade(0x40);
    CHECK(gs.spBuff && gs.sprattachPool && gs.sprmove, "pools allocated");
    for (int i = 0; i < 0x800; ++i) heads[i] = Head{0, 40, 16, 0, 0, 0};
    bind();

    // -- 1. the open: card 4, the four plates, the BgPic request --
    open(4);
    pm::State& s = pm::state();
    CHECK(s.opened && s.st == 1 && s.index == 4 && s.zoomSub == 0 && s.latch == 0, "opened: state 1 on the gallery's card");
    CHECK(bgReq.size() == 1 && bgReq[0][0] == 2 && bgReq[0][1] == mvd::kPhotoImage[4] && bgReq[0][2] == 0, "com_entryBgPic(2, _T_photo_image[card], 0)");
    CHECK(bgRgb.size() == 1 && bgRgb[0][0] == 0x80 && bgRgb[0][1] == 0x80 && bgRgb[0][2] == 0x80, "com_setBgPicRGB(0x80, 0x80, 0x80)");
    CHECK(padInit == 1 && padEntry.size() == 1 && padEntry[0] == 0x11, "initMenuPadPut + entryMenuPadPut(0x11)");
    CHECK(s.attach.attach && s.attach.count == 4, "the group of four sprites");
    CHECK(headReq.size() == 4 && headReq[0] == mvd::kTrainPhoto[4] && headReq[1] == mvd::kTrainPhoto[4] && headReq[2] == 344 && headReq[3] == 344,
          "textures: the card's plate twice (text and shadow), then texture 344 twice");
    for (int i = 0; i < 4; ++i) CHECK(s.attach.spr[i] != nullptr, "sprite built");
    // creation colours (latch != 1): 0x80808080 for the front sprites, 0x60404040 / 0x30404040 for the shadows (i = 1, 3)
    CHECK(plateWord(0) == 0x80808080u && plateWord(1) == 0x60404040u && plateWord(2) == 0x80808080u && plateWord(3) == 0x30404040u,
          "the creation colour words");
    {
        const auto* g = static_cast<const gfx::SprAttachGroup*>(s.attach.attach);
        CHECK(g->base_x == 760 && g->base_y == 350, "the group parks at (760, 350)");
    }

    // -- 2. layout, then the 22-frame fade-in --
    tick();
    CHECK(s.st == 2, "state 2 after the layout tick");
    {
        auto* mv = static_cast<SprMoveEntry*>(s.attach.move);
        CHECK(mv && mv->tgtX == 450 && mv->tgtY == 350, "the group slides to (450, 350)");
    }
    tick();   // first fade tick: t = 0 -> alpha 0
    CHECK((plateWord(0) >> 24) == 0 && (plateWord(0) & 0xffffff) == 0x808080, "fade tick 0: palette 0 (128, 128, 128), alpha 0");
    CHECK((plateWord(1) & 0xffffff) == 0x404040, "the shadow sprite uses palette 1 (64, 64, 64)");
    tick();
    CHECK((plateWord(0) >> 24) == 6, "fade tick 1: alpha 6");
    untilState(3);
    CHECK(s.st == 3 && s.procTime == 0, "state 3 after the fade");
    CHECK((plateWord(0) >> 24) == 126, "the last painted alpha is 21 * 6 = 126 (state 2 runs 22 ticks)");

    // -- 3. the decide key: the next photograph (card 5), the plates slide in again --
    se.clear();
    bgReq.clear();
    bgRgb.clear();
    tick(0x20);
    CHECK(s.index == 5 && s.st == 2, "decide: card 5, state 2 (a fresh fade-in)");
    CHECK(se.size() == 1 && se[0] == 3, "menuSe(2) = SePlay(3)");
    CHECK(bgReq.size() == 1 && bgReq[0][1] == mvd::kPhotoImage[5] && bgRgb.size() == 1, "the next photograph is requested on slot 2");
    CHECK(s.attach.attach != nullptr && s.attach.spr[0] != nullptr, "the plates are rebuilt");
    {
        const auto* g = static_cast<const gfx::SprAttachGroup*>(s.attach.attach);
        CHECK(g->base_x == 760 && g->base_y == 350, "rebuilt at the park position");
        auto* mv = static_cast<SprMoveEntry*>(s.attach.move);
        CHECK(mv && mv->tgtX == 450, "and moving in");
    }
    untilState(3);
    // the scan skips the cards without a photograph: 6 -> 7 (none) -> 8
    tick(0x20);
    CHECK(s.index == 6, "card 6");
    untilState(3);
    tick(0x20);
    CHECK(s.index == 8, "card 7 has no photograph: the scan goes on to 8");
    untilState(3);
    // wrap: from the last card with a photo the scan runs past 0x2b to 0 (unconditionally: card 0 is taken without a check)
    s.index = 0x2b;
    tick(0x20);
    CHECK(s.index == 0, "past the last card: the scan wraps to card 0");
    untilState(3);
    CHECK(pm::scanPrev(0) == 0x2b && pm::scanPrev(8) == 6 && pm::scanNext(6) == 8 && pm::scanNext(0x2b) == 0, "scans");
    // -- 4. the space key: states 10 (21 ticks) and 9 (20 ticks), the latch --
    s.index = 4;
    tick(0x100);
    CHECK(s.latch == 1 && s.zoomSub == 1 && s.st == 10, "space: latch 1, zoomed, state 10");
    CHECK(padCancel >= 1, "cancelMenuPadPut");
    tick();
    CHECK((plateWord(0) >> 24) == uint32_t((0x14 - 0) * 6), "state 10 paints (0x14 - t) * 6: 120 at t = 0");
    untilState(3);
    CHECK(s.st == 3 && s.procTime == 0 && s.latch == 1, "state 3 again, the latch stays 1 (the plates hidden)");
    CHECK((plateWord(0) >> 24) == 0, "the last state-10 paint is t = 20: (0x14 - 20) * 6 = 0 (21 ticks)");
    // a step while zoomed: the colour words are inherited, not rewritten (the latch is 1): the first sprite gets 0
    tick(0x20);
    CHECK(s.latch == 1 && s.index == 5, "a step while zoomed");
    CHECK(plateWord(0) == 0 && plateWord(1) == 0 && plateWord(2) == 0 && plateWord(3) == 0, "latch 1: the creation colour words stay 0 (inherited)");
    untilState(3);
    tick(0x100);   // the second press: back
    CHECK(s.latch == 0 && s.zoomSub == 0 && s.st == 9, "space again: latch 0, state 9");
    CHECK(padInit >= 1 && !padEntry.empty() && padEntry.back() == 0x11, "initMenuPadPut + entryMenuPadPut(0x11)");
    tick();
    CHECK((plateWord(0) >> 24) == 0, "state 9 paints t * 6: 0 at t = 0");
    untilState(3);
    CHECK(s.st == 3 && s.latch == 0, "back in state 3");

    // -- 5. cancel: state 6 for 100 frames, the alpha byte wraps; the gallery cursor jumps to the card --
    s.index = 13;
    onWord = autoMenu = 0;
    cancelBg[2] = 0;
    se.clear();
    tick(0x40);
    CHECK(s.st == 6 && s.exitReason == 1, "cancel: state 6, reason 1");
    CHECK(se.size() == 1 && se[0] == 7, "menuSe(3) = SePlay(7)");
    CHECK(cancelBg[2] == 1 && onWord == 1 && autoMenu == 1, "com_cancelBgPic(2), onBgWord, _com_autobgpic_menu");
    {
        auto* mv = static_cast<SprMoveEntry*>(s.attach.move);
        CHECK(mv && mv->tgtX == 760 && mv->tgtY == 350, "the plates slide out to (760, 350)");
        const im::State& g = im::state();
        CHECK(g.photono == 13 && g.row == 3 && g.col == 1 && g.scroll == 1 && g.prevScroll == 1, "set_introphoto_init(13): row 3, col 1, scroll row 1");
    }
    tick();   // t = 0: (100 - 0) * 6 = 600 -> 0x258 -> the byte 0x58
    CHECK((plateWord(0) >> 24) == 0x58, "state 6 at t = 0: the alpha byte wraps (600 mod 256 = 88)");
    tick();   // t = 1: 99 * 6 = 594 -> 0x252 -> 0x52
    CHECK((plateWord(0) >> 24) == 0x52, "t = 1: 594 mod 256 = 82");
    int ticks6 = 2;
    while (s.st == 6 && ticks6 < 300) { tick(); ++ticks6; }
    CHECK(s.st == 8 && ticks6 == 100, "state 8 after 100 ticks of the close fade");
    CHECK(pm::pollHandoff() == 1 && !s.opened && s.st == 0 && s.attach.attach == nullptr, "photo_train: outPhotoMenu, reason 1 -> introduction_train(1)");

    // -- 6. the aux key: reason 2, no BgWord restart --
    open(0x1c);
    untilState(3);
    onWord = autoMenu = 0;
    cancelBg[2] = 0;
    se.clear();
    tick(0x80);
    CHECK(s.st == 6 && s.exitReason == 2 && cancelBg[2] == 1 && onWord == 0 && autoMenu == 0, "aux: reason 2, the slot is cancelled, no BgWord / menu photo restart");
    CHECK(se.size() == 1 && se[0] == 3, "menuSe(2) = SePlay(3)");
    CHECK(im::state().photono == 0x1c && im::state().row == 7 && im::state().col == 0 && im::state().scroll == (0x1c - 12) / 4 + 1,
          "set_introphoto_init(28): row 7, col 0, scroll row 5");
    untilState(8);
    CHECK(pm::pollHandoff() == 2, "photo_train: reason 2 -> model_train(1)");

    // -- 7. set_introphoto_init --
    {
        struct Case { int p, row, col, scroll; };
        const Case cases[] = {{0, 0, 0, 0}, {11, 2, 3, 0}, {12, 3, 0, 1}, {15, 3, 3, 1}, {16, 4, 0, 2}, {43, 10, 3, 8}};
        for (const Case& c : cases) {
            pm::setIntroPhotoInit(c.p);
            const im::State& g = im::state();
            char msg[64];
            std::snprintf(msg, sizeof msg, "set_introphoto_init(%d)", c.p);
            CHECK(g.photono == c.p && g.row == c.row && g.col == c.col && g.scroll == c.scroll && g.prevScroll == c.scroll, msg);
        }
    }

    // -- 8. the key table of Photo_Key0..4 --
    CHECK(pm::photoKey(0, 0x100, 0) == 5 && pm::photoKey(0, 0x40, 0) == 7 && pm::photoKey(0, 0x20, 0) == 2 && pm::photoKey(0, 0x80, 0) == 8 &&
              pm::photoKey(0, 0, 0) == 0,
          "Photo_Key0: space / cancel / decide / aux");
    CHECK(pm::photoKey(0, 0x1000, 0) == 0 && pm::photoKey(0, 0x8000, 0) == 0 && pm::photoKey(0, 0x800, 0) == 0, "the direction keys and Enter-level do nothing");
    CHECK(pm::photoKey(0, 0x60, 0) == 7 && pm::photoKey(0, 0x120, 0) == 5 && pm::photoKey(0, 0xa0, 0) == 2, "Photo_Key0 order: space, cancel, decide, aux");
    CHECK(pm::photoKey(1, 0x100, 0) == 0, "Photo_Key1 returns 0");
    CHECK(pm::photoKey(2, 0xe0, 0) == 8 && pm::photoKey(2, 0x60, 0) == 7 && pm::photoKey(2, 0, 0x20) == 2 && pm::photoKey(2, 0, 0) == 0, "Photo_Key2: aux before cancel before decide");
    CHECK(pm::photoKey(3, 0xe0, 0) == 7 && pm::photoKey(3, 0xa0, 0) == 2 && pm::photoKey(3, 0x80, 0) == 8 && pm::photoKey(3, 0, 0x20) == 2, "Photo_Key3");
    CHECK(pm::photoKey(4, 0x4, 0) == 8 && pm::photoKey(4, 0x8, 0) == 8 && pm::photoKey(4, 0x20, 0) == 2 && pm::photoKey(4, 0, 0x40) == 2 &&
              pm::photoKey(4, 0x100, 0x40) == 5,
          "Photo_Key4: the shoulder buttons are the aux command");

    // -- 9. Destroy_Photomenu / a forced screen change frees the page --
    open(2);
    pm::freePage();
    CHECK(!pm::state().opened && pm::state().st == 0 && pm::state().attach.attach == nullptr, "freePage");

    std::printf(failures ? "photo_menu_page_test: %d FAILED\n" : "photo_menu_page_test: all passed\n", failures);
    return failures ? 1 : 0;
}
