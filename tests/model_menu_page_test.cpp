// model_menu_page_test.cpp - the museum's model ring (graphics/model_menu.h: inModelMenu 0x1fa8f4, Entry_ModelMenuSprite 0x1fa6dc, procModelMenu
// 0x1fa964, outModelMenu 0x1faee8, Model_Key0..4) against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree): the
// plates and the viewer reload request of the open, the layout / 21-frame fade-in with the clearing curtain, the input gate on both train slots, the
// next-model step (the scan skips the cards without a model, the trains are freed and reloaded), the space-key toggle, the cancel / aux exits with the
// closing curtain, the gallery cursor jump and the key table.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/intro_menu.h"
#include "graphics/model_menu.h"
using namespace dgf;
namespace mm = dgf::modelmenu;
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
static std::vector<int> se, headReq, uflg, curtains, freed;
static int turntableCalls = 0, padInit = 0, padCancel = 0;
static std::vector<int> padEntry;
static int ready[2] = {1, 1};

static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static void bind() {
    auto& h = mm::hooks();
    h.usHead = [](int id) -> void* { headReq.push_back(id); return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.sePlay = [](int c) { se.push_back(c); };
    h.initMenuPadPut = [] { ++padInit; };
    h.entryMenuPadPut = [](int n) { padEntry.push_back(n); };
    h.cancelMenuPadPut = [] { ++padCancel; };
    h.curtain = [](uint32_t w) { curtains.push_back(int(w >> 24)); };
    h.turntable = [] { ++turntableCalls; };
    h.trainReady = [](int slot) { return ready[slot]; };
    h.freeTrainModel = [](int slot) { freed.push_back(slot); };
    h.setInitUflg = [](int n) { uflg.push_back(n); };
}

static void open(int card, int dencon = 0) {
    im::state().photono = card;
    mm::env() = mm::Env{};
    mm::env().dencon = dencon;
    se.clear();
    headReq.clear();
    uflg.clear();
    curtains.clear();
    freed.clear();
    padEntry.clear();
    turntableCalls = padInit = padCancel = 0;
    mm::inModelMenu();
}
static void tick(uint32_t key = 0) {
    mm::env().keyP = key;
    mm::env().keyF = key;
    mm::procModelMenu();
}
static void untilState(int st, int maxTicks = 300) {
    int g = 0;
    while (mm::state().st != st && g++ < maxTicks) tick();
}
static uint32_t plateWord(int i) { return rdU(mm::state().attach.spr[i], 0x30); }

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

    // -- 1. the open: card 4, the four plates, the viewer reload request --
    open(4);
    mm::State& s = mm::state();
    CHECK(s.opened && s.st == 1 && s.index == 4 && s.zoomSub == 0 && s.latch == 0, "opened: state 1 on the gallery's card");
    CHECK(uflg.size() == 1 && uflg[0] == 5, "set_init_uflg(card + 1)");
    CHECK(padInit == 1 && padEntry.size() == 1 && padEntry[0] == 0x12, "initMenuPadPut + entryMenuPadPut(0x12) on the keyboard");
    CHECK(s.conCheckNo == 0, "con_check_no = getIsDencon()");
    CHECK(s.attach.attach && s.attach.count == 4, "the group of four sprites");
    CHECK(headReq.size() == 4 && headReq[0] == mvd::kTrainModel[4] && headReq[1] == mvd::kTrainModel[4] && headReq[2] == 344 && headReq[3] == 344,
          "textures: the card's plate twice, then texture 344 twice");
    CHECK(plateWord(0) == 0x20404040u && plateWord(1) == 0x20404040u && plateWord(2) == 0x80808080u && plateWord(3) == 0x80808080u,
          "the creation colour words: 0x20404040 for the plate sprites, 0x80808080 for texture 344");
    {
        const auto* g = static_cast<const gfx::SprAttachGroup*>(s.attach.attach);
        CHECK(g->base_x == 760 && g->base_y == 350, "the group parks at (760, 350)");
        const auto* sp = static_cast<const char*>(s.attach.spr[0]);
        CHECK(rdU(sp, 0x08) == 250, "depth 250");
    }

    // -- 2. layout, then the 21-frame fade-in with the clearing curtain, the turntable runs every tick --
    tick();
    CHECK(s.st == 2 && turntableCalls == 1, "state 2 after the layout tick; procLibTrainModel ran");
    {
        auto* mv = static_cast<SprMoveEntry*>(s.attach.move);
        CHECK(mv && mv->tgtX == 420 && mv->tgtY == 350, "the group slides to (420, 350)");
    }
    curtains.clear();
    tick();   // t = 0
    CHECK(curtains.size() == 1 && curtains[0] == (0x14 * 6), "curtain alpha (0x14 - 0) * 6 = 120");
    CHECK((plateWord(0) >> 24) == 0 && (plateWord(0) & 0xffffff) == 0x808080, "plate alpha 0 at t = 0, palette 0 (128, 128, 128)");
    CHECK((plateWord(1) & 0xffffff) == 0x404040, "the shadow plate takes palette 1 (64, 64, 64)");
    tick();   // t = 1
    CHECK(curtains.back() == 0x13 * 6 && (plateWord(0) >> 24) == 6, "t = 1: curtain 114, plates 6");
    untilState(3);
    CHECK(s.st == 3 && s.procTime == 0, "state 3 after the fade (21 ticks: t = 0 .. 20)");
    CHECK(curtains.size() == 21 && curtains.back() == 0, "the last curtain alpha is 0");
    CHECK((plateWord(0) >> 24) == 120, "the last painted alpha is 20 * 6 = 120");

    // -- 3. the gate: input waits for both train slots --
    ready[1] = 0;
    uflg.clear();
    tick(0x20);
    CHECK(s.index == 4 && uflg.empty(), "slot 1 not ready: the decide key is ignored");
    ready[0] = 0;
    ready[1] = 1;
    tick(0x20);
    CHECK(s.index == 4, "slot 0 not ready: ignored");
    ready[0] = 1;

    // -- 4. the decide key: the next model; the trains are freed and reloaded, the plates slide in again --
    se.clear();
    tick(0x20);
    CHECK(s.index == 5 && s.st == 2, "decide: card 5, state 2 (a fresh fade-in)");
    CHECK(se.size() == 1 && se[0] == 3, "menuSe(2) = SePlay(3)");
    CHECK(freed.size() == 2 && freed[0] == 0 && freed[1] == 1, "freeTrainModel(0), (1)");
    CHECK(uflg.size() == 1 && uflg[0] == 6, "set_init_uflg(6)");
    CHECK(s.attach.attach != nullptr && s.attach.spr[0] != nullptr, "the plates are rebuilt");
    untilState(3);
    // the scan skips the cards without a model: 6 -> 7 (none) -> 8
    tick(0x20);
    CHECK(s.index == 6, "card 6");
    untilState(3);
    tick(0x20);
    CHECK(s.index == 8, "card 7 has no model: the scan goes on to 8");
    untilState(3);
    s.index = 0x2b;
    tick(0x20);
    CHECK(s.index == 0, "past the last card: the scan wraps to card 0");
    untilState(3);
    CHECK(mm::scanPrev(0) == 0x2b && mm::scanPrev(8) == 6 && mm::scanNext(6) == 8 && mm::scanNext(0x2b) == 0, "scans");

    // -- 5. the space key: states 10 (21 ticks) and 9 (20 ticks), no curtain, the latch --
    s.index = 4;
    curtains.clear();
    tick(0x100);
    CHECK(s.latch == 1 && s.zoomSub == 1 && s.st == 10 && padCancel >= 1, "space: latch 1, zoomed, state 10");
    tick();
    CHECK((plateWord(0) >> 24) == 120 && curtains.empty(), "state 10 paints (0x14 - t) * 6: 120 at t = 0, and draws no curtain");
    untilState(3);
    CHECK(s.st == 3 && s.latch == 1 && (plateWord(0) >> 24) == 0, "state 3 again, the plates hidden (alpha 0), latch 1");
    tick(0x20);
    CHECK(plateWord(0) == 0 && plateWord(1) == 0 && plateWord(2) == 0 && plateWord(3) == 0, "a step while zoomed: the colour words stay 0 (inherited)");
    untilState(3);
    curtains.clear();
    tick(0x100);
    CHECK(s.latch == 0 && s.zoomSub == 0 && s.st == 9, "space again: latch 0, state 9");
    CHECK(padInit >= 1 && !padEntry.empty() && padEntry.back() == 0x12, "initMenuPadPut + entryMenuPadPut(0x12)");
    tick();
    CHECK((plateWord(0) >> 24) == 0 && curtains.empty(), "state 9 paints t * 6, no curtain");
    untilState(3);
    CHECK(s.st == 3 && s.latch == 0, "back in state 3");

    // -- 6. cancel: state 6 for 20 frames, the curtain closing (t * 6), then the hand-off; the gallery cursor jumps to the card --
    s.index = 13;
    se.clear();
    freed.clear();
    tick(0x40);
    CHECK(s.st == 6 && s.exitReason == 1, "cancel: state 6, reason 1");
    CHECK(se.size() == 1 && se[0] == 7, "menuSe(3) = SePlay(7)");
    {
        auto* mv = static_cast<SprMoveEntry*>(s.attach.move);
        CHECK(mv && mv->tgtX == 760 && mv->tgtY == 350, "the plates slide out to (760, 350)");
        const im::State& g = im::state();
        CHECK(g.photono == 13 && g.row == 3 && g.col == 1 && g.scroll == 1, "set_introphoto_init(13)");
    }
    curtains.clear();
    tick();   // t = 0
    CHECK(curtains.back() == 0 && (plateWord(0) >> 24) == 120, "t = 0: curtain 0, plates (0x14 - 0) * 6");
    tick();   // t = 1
    CHECK(curtains.back() == 6 && (plateWord(0) >> 24) == 114, "t = 1: curtain 6, plates 114");
    int ticks6 = 2;
    while (s.st == 6 && ticks6 < 100) { tick(); ++ticks6; }
    CHECK(s.st == 8 && ticks6 == 20, "state 8 after 20 ticks of the exit fade");
    CHECK(curtains.back() == 19 * 6, "the last curtain is 19 * 6 = 114");
    CHECK(freed.size() == 2, "the trains are freed at the end of the fade");
    freed.clear();
    CHECK(mm::pollHandoff() == 1 && !s.opened && s.st == 0 && s.attach.attach == nullptr, "model_train: outModelMenu, reason 1 -> introduction_train(1)");
    CHECK(freed.size() == 2, "outModelMenu frees both slots");

    // -- 7. the aux key: reason 2 --
    open(0x1c);
    untilState(3);
    se.clear();
    tick(0x80);
    CHECK(s.st == 6 && s.exitReason == 2 && se.size() == 1 && se[0] == 3, "aux: reason 2, menuSe(2)");
    CHECK(im::state().photono == 0x1c && im::state().row == 7 && im::state().scroll == 5, "set_introphoto_init(28)");
    untilState(8);
    CHECK(mm::pollHandoff() == 2, "model_train: reason 2 -> photo_train(1)");

    // -- 8. the pad prompt follows the controller type --
    open(2, 2);
    CHECK(padEntry.size() == 1 && padEntry[0] == 0x13, "a master controller: entryMenuPadPut(0x13)");
    untilState(3);
    mm::env().dencon = 0;
    padEntry.clear();
    tick();
    CHECK(s.conCheckNo == 0 && padEntry.size() == 1 && padEntry[0] == 0x12, "con_check_no changes: entryMenuPadPut(0x12)");

    // -- 9. the key table of Model_Key0..4 --
    CHECK(mm::modelKey(0, 0x100, 0) == 5 && mm::modelKey(0, 0x20, 0) == 2 && mm::modelKey(0, 0x40, 0) == 7 && mm::modelKey(0, 0x80, 0) == 8 &&
              mm::modelKey(0, 0, 0) == 0,
          "Model_Key0: space / decide / cancel / aux");
    CHECK(mm::modelKey(0, 0x60, 0) == 2 && mm::modelKey(0, 0xe0, 0) == 2 && mm::modelKey(0, 0x1000, 0) == 0, "Model_Key0 order: decide before cancel; the arrows do nothing");
    CHECK(mm::modelKey(1, 0x100, 0) == 0, "Model_Key1 returns 0");
    CHECK(mm::modelKey(2, 0x60, 0) == 7 && mm::modelKey(2, 0xe0, 0) == 7 && mm::modelKey(2, 0xa0, 0) == 8 && mm::modelKey(2, 0, 0x20) == 2 &&
              mm::modelKey(3, 0xa0, 0) == 8,
          "Model_Key2 / 3: cancel before aux before decide");
    CHECK(mm::modelKey(4, 0x4, 0) == 8 && mm::modelKey(4, 0x20, 0) == 2 && mm::modelKey(4, 0, 0x40) == 2 && mm::modelKey(4, 0x100, 0) == 5, "Model_Key4");

    // -- 10. Destroy: a forced screen change frees the page and both trains --
    open(2);
    freed.clear();
    mm::freePage();
    CHECK(!mm::state().opened && mm::state().st == 0 && freed.size() == 2, "freePage");

    std::printf(failures ? "model_menu_page_test: %d FAILED\n" : "model_menu_page_test: all passed\n", failures);
    return failures ? 1 : 0;
}
