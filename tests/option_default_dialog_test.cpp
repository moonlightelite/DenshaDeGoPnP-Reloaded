// option_default_dialog_test.cpp - the "Default initialize" dialog of the Options list (graphics/option_default_dialog.h) against the original as
// read from the decompiles (Ghidra and Binary Ninja agree): cirmenudata row 4 and the tables of the binary, mn_inCircleMenu's build (the group, the
// slots, the offsets, the colours), __choicemenuin's 17 ticks, procChoiceMenu's key rules (left / right with one column, the cancel jump, the decide),
// __show's idle pulse and 24-tick decide pulse, default_choice's two outcomes (Yes resets optiondata, No keeps it) and __choicemenuout's 18 ticks.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/option_default_dialog.h"
#include "gamelogic/menu.h"        // (includes menu_subproc.h at the right place)
#include "gamelogic/options.h"
using namespace dgf;
namespace od = dgf::optdlg;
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
static std::vector<int> bgmVol;

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static gfx::SprAttachSub* sub(int slot) {
    auto* g = static_cast<gfx::SprAttachGroup*>(od::dlg().group);
    return g && g->sub_ptr ? static_cast<gfx::SprAttachSub*>(g->sub_ptr) + slot : nullptr;
}
static int seCount(int code) {
    int n = 0;
    for (int c : se) n += c == code;
    return n;
}

int main() {
    setenv("DGF_RECORD_GHOST", "1", 1);   // the record copy is opt-in (graphics/record_ghost.h): section 9 tests it
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x400);
    initSprAttach(0x40, 0x40);
    initSprMove(0x80);
    initSprShade(0x40);
    CHECK(gs.spBuff && gs.sprattachPool, "pools allocated");
    for (int i = 0; i < 0x800; ++i) heads[i] = Head{0, 40, 16, 0, 0, 0};
    auto& h = optpage::hooks();
    h.fjHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.sePlay = [](int c) { se.push_back(c); };
    h.bgmSetVolume = [](int v) { bgmVol.push_back(v); };

    // ── 1. the data of the binary ──
    {
        const int32_t* r = pd::kCirmenuDefault;
        CHECK(r[0] == 130 && r[1] == 120, "cirmenudata row 4: the group at (130, 120)");
        CHECK(r[2] == 130 && r[3] == 112 && r[4] == 78 && r[5] == 0, "the cursor circle at (130, 112), stepping 78 per item");
        CHECK(r[6] == 2 && r[7] == 1 && r[8] == 0 && r[9] == 1, "2 items, 1 column, first item 0, the cancel key jumps to item 1");
        CHECK(r[10] == 6 && r[11] == 42 && r[12] == 44 && r[13] == 7 && r[14] == 42 && r[15] == 106 && r[16] == -1, "texts: glyph 6 at (42, 44), glyph 7 at (42, 106)");
        CHECK(r[19] == -1 && r[22] == -1 && r[25] == -1 && r[28] == -1, "no optional counter groups");
        CHECK(pd::kCirAlphatbl[0] == 112 && pd::kCirAlphatbl[1] == 96 && pd::kCirAlphatbl[2] == 104 && pd::kCirAlphatbl[3] == 104, "alphatbl: 112, 96, 104, 104");
        CHECK(pd::kCirDisptbl[0] == 104 && pd::kCirDisptbl[31] == 112 && pd::kCirDisptbl[32] == 96, "the 0x42c620 table is alphatbl from slot 2");
        CHECK(pd::kCirRsp[0] == 0x8000 && pd::kCirRsp[1] == 0x28 && pd::kCirRsp[4] == 0x808080 && pd::kCirRsp[8] == 0x1000, "rsp: flags 0x8000, depth 0x28, colour 0x808080, scale 0x1000");
    }

    // ── 2. default_choice(1): mn_inCircleMenu(4, 0, 0) ──
    se.clear();
    gs.save.options = OptionData{};
    od::freeNow();
    CHECK(od::defaultChoice(true) == 0, "default_choice(1) returns 0");
    od::Dialog& d = od::dlg();
    {
        CHECK(d.state == od::kStateOpening && d.subActive && d.circle, "state 2 (opening), the sub process runs");
        CHECK(d.cur == 1 && d.count == 2 && d.columns == 1 && d.jump == 1 && d.latched == 0 && d.frameCnt == 0, "cm[1] = 1: the cursor starts on the second item");
        auto* g = static_cast<gfx::SprAttachGroup*>(d.group);
        CHECK(g && g->count == 0x23 && g->base_x == 130 && g->base_y == 120, "the group: 0x23 slots at (130, 120)");
        for (int n = 0; n < od::kSlots; ++n) {
            const bool want = n <= 3 || n == od::kCursorSlot;
            CHECK((d.spr[n] != nullptr) == want, "sprites in slots 0, 1, 2, 3 and 0x22 only");
        }
        CHECK(sub(0)->dx == 20 && sub(0)->dy == 8 && sub(1)->dx == 20 && sub(1)->dy == 8, "the panels are attached at half their texture size");
        CHECK(sub(2)->dx == 42 && sub(2)->dy == 44 && sub(3)->dx == 42 && sub(3)->dy == 106, "the texts at (42, 44) and (42, 106)");
        CHECK(sub(od::kCursorSlot)->dx == 130 && sub(od::kCursorSlot)->dy == 112, "the circle at the item 0 position until __show moves it");
        CHECK(rdI(d.spr[0], 0x08) == 0x2a && rdI(d.spr[1], 0x08) == 0x2a && rdI(d.spr[2], 0x08) == 0x28 && rdI(d.spr[od::kCursorSlot], 0x08) == 0x29, "depths 0x2a / 0x28 / 0x29");
        CHECK(rdU(d.spr[0], 0x30) == 0x0070715cu && rdU(d.spr[0], 0x38) == 0x004e4e38u && rdU(d.spr[0], 0x40) == 0x004e4e38u && rdU(d.spr[0], 0x48) == 0x00181c0cu,
              "panel 0 colours (alpha kept at 0)");
        CHECK(rdU(d.spr[1], 0x30) == 0x0070715cu && rdU(d.spr[1], 0x48) == 0x00181c0cu, "panel 1 colours");
        CHECK(rdU(d.spr[2], 0x30) == 0x00141414u && rdU(d.spr[3], 0x48) == 0x00141414u, "text colours 0x141414");
        CHECK(rdU(d.spr[od::kCursorSlot], 0x30) == 0x00146478u && rdU(d.spr[od::kCursorSlot], 0x48) == 0x00146478u, "circle colour 0x146478");
    }

    // ── 3. __choicemenuin: 17 ticks (frame 0 runs in the tick of default_choice(1)) ──
    {
        od::procChoiceMenu(0);                                  // F = 0
        CHECK(rdI(d.spr[0], 0x60) == 0x400 && rdI(d.spr[0], 0x5c) == 0x2770 && rdI(d.spr[1], 0x60) == 0x2770 && rdI(d.spr[1], 0x5c) == 0x400, "frame 0: panel 0 scale (0x2770, 0x400), panel 1 swapped");
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 0 && rdU(d.spr[2], 0x30) >> 24 == 0, "frame 0: everything transparent");
        for (int f = 1; f <= 8; ++f) od::procChoiceMenu(0);     // frames 1 .. 8
        CHECK(d.state == od::kStateOpening && d.F == 9, "still opening");
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 7u * 8 && rdU(d.spr[1], 0x30) >> 24 == 6u * 8, "frame 8: alpha 7 f and 6 f");
        CHECK(rdU(d.spr[2], 0x30) >> 24 == 0, "the texts wait until frame 9 ((frame - 8) * 16)");
        od::procChoiceMenu(0);                                  // frame 9
        CHECK(rdU(d.spr[2], 0x30) >> 24 == 104u * 16 / 128 && rdU(d.spr[3], 0x30) >> 24 == 13u, "frame 9: the texts at alphatbl * 16 / 128 = 13");
        for (int f = 10; f <= 15; ++f) od::procChoiceMenu(0);
        CHECK(d.state == od::kStateOpening, "frame 15 does not finish");
        od::procChoiceMenu(0);                                  // frame 16
        CHECK(rdI(d.spr[0], 0x5c) == 0x1000 && rdI(d.spr[0], 0x60) == 0x1000 && rdI(d.spr[1], 0x5c) == 0x1000 && rdI(d.spr[1], 0x60) == 0x1000, "frame 16: both panels at scale 1.0");
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 112u && rdU(d.spr[1], 0x30) >> 24 == 96u && rdU(d.spr[2], 0x30) >> 24 == 104u, "frame 16: alpha 112 / 96 / 104 (alphatbl)");
        CHECK(d.state == od::kStateActive && d.F == 17, "the 17th call completes the opening: state 3");
        CHECK(rdU(d.spr[0], 0x30) == (112u << 24 | 0x70715cu), "alpha 112 over the panel colour");
    }

    // ── 4. the active state: __show's first call plays menuSe(1) (the cursor 1 differs from the remembered 0) and places the circle ──
    {
        CHECK(se.empty(), "no sound so far");
        od::procChoiceMenu(0);
        CHECK(seCount(0x13) == 1, "menuSe(1) = SePlay(0x13) on the first active tick");
        CHECK(sub(od::kCursorSlot)->dx == 130 + 78 && sub(od::kCursorSlot)->dy == 112, "the circle moved to item 1: x = 130 + 78");
        CHECK(rdI(d.spr[od::kCursorSlot], 0x5c) == 0x4000 && rdI(d.spr[od::kCursorSlot], 0x60) == 0 && rdU(d.spr[od::kCursorSlot], 0x30) == 0x00146478u,
              "frame 0 of the idle pulse: scale (4.0, 0), alpha 0");
        CHECK(d.frameCnt == 1 && d.latched == 0, "the frame counter runs");
        for (int i = 0; i < 4; ++i) od::procChoiceMenu(0);      // frameCnt 1 .. 4
        CHECK(rdI(d.spr[od::kCursorSlot], 0x60) == 4 << 8 && rdI(d.spr[od::kCursorSlot], 0x5c) == 0x4000 - 4 * 0x3000 / 10 &&
                  rdU(d.spr[od::kCursorSlot], 0x30) == ((4u * 128 / 10) << 24 | 0x146478u), "frame 4: scale (0x4000 - 4 * 0x3000 / 10, 4 << 8), alpha 4 * 128 / 10");
        for (int i = 0; i < 12; ++i) od::procChoiceMenu(0);
        CHECK(rdI(d.spr[od::kCursorSlot], 0x5c) == 0x1000 && rdI(d.spr[od::kCursorSlot], 0x60) == 0xa00 && rdU(d.spr[od::kCursorSlot], 0x30) == (0x80u << 24 | 0x146478u),
              "frame >= 10: scale (1.0, 0.625), alpha 0x80");
        CHECK(seCount(0x13) == 1, "the pulse plays no further sound");
        // up / down do nothing with one column
        od::procChoiceMenu(0x1000);
        od::procChoiceMenu(0x4000);
        CHECK(d.cur == 1, "up / down do not move a one-column menu");
        // left: item 0, the frame counter restarts, the circle is placed at item 0, menuSe(1)
        od::procChoiceMenu(0x8000);
        CHECK(d.cur == 0 && seCount(0x13) == 2, "left moves to Yes and plays menuSe(1)");
        CHECK(sub(od::kCursorSlot)->dx == 130 && rdI(d.spr[od::kCursorSlot], 0x60) == 0 && d.frameCnt == 1, "the circle restarts its pulse at item 0");
        od::procChoiceMenu(0x8000);
        CHECK(d.cur == 1 && sub(od::kCursorSlot)->dx == 208, "left wraps to the second item");
        od::procChoiceMenu(0x2000);
        CHECK(d.cur == 0, "right wraps to the first item");
        od::procChoiceMenu(0x2000);
        CHECK(d.cur == 1, "right moves to No");
        CHECK(seCount(3) == 0, "the decide sound has not played");
    }

    // ── 5. decide on No (item 1): 24 pulse ticks, then state 4; default_choice(0) returns 1 and nothing is reset ──
    {
        gs.save.options.flag_00 = 0;
        gs.save.options.bgmVolume = 0x1000;
        se.clear();
        od::procChoiceMenu(0x20);
        CHECK(d.latched == 1 && seCount(3) == 1, "decide: menuSe(2) = SePlay(3), latched");
        CHECK(rdU(d.spr[od::kCursorSlot], 0x30) == (0x80u << 24 | 0x787878u) && rdI(d.spr[od::kCursorSlot], 0x5c) == 0x1000 && rdI(d.spr[od::kCursorSlot], 0x60) == 0xa00,
              "decide frame 0: alpha 0x80, scale (1.0, 0.625)");
        CHECK(od::defaultChoice(false) == 0, "default_choice waits while the circle pulses");
        for (int f = 1; f <= 12; ++f) od::procChoiceMenu(0x20);   // keys are not read once latched
        CHECK(rdU(d.spr[od::kCursorSlot], 0x30) == ((0x80u - 12u * 128 / 24) << 24 | 0x787878u) && rdI(d.spr[od::kCursorSlot], 0x5c) == 12 * 0x2000 / 24 + 0x1000,
              "decide frame 12: alpha 0x80 - f * 128 / 24, scale + f * 0x2000 / 24");
        CHECK(d.state == od::kStateActive && seCount(3) == 1, "still active, no second latch");
        for (int f = 13; f <= 23; ++f) od::procChoiceMenu(0);
        CHECK(d.state == od::kStateActive && d.frameCnt == 24, "frame 23 done");
        od::procChoiceMenu(0);                                  // __show at frameCnt 24 returns 1
        CHECK(d.state == od::kStateClosing, "after 24 pulse ticks the menu closes (state 4)");
        CHECK(rdU(d.spr[od::kCursorSlot], 0x30) == (0u << 24 | 0x787878u) && rdI(d.spr[od::kCursorSlot], 0x5c) == 0x3000 && rdI(d.spr[od::kCursorSlot], 0x60) == 0x2a00,
              "the last pulse frame: alpha 0, scale (3.0, 2.625)");
        // the next tick: default_choice(0) first, then procChoiceMenu (__choicemenuout, F = 17)
        const int done = od::defaultChoice(false);
        CHECK(done == 1 && d.result == 1 && !d.subActive, "No: default_choice returns 1");
        CHECK(gs.save.options.flag_00 == 0 && gs.save.options.bgmVolume == 0x1000 && bgmVol.empty(), "No leaves optiondata alone");
        od::procChoiceMenu(0);
        CHECK(d.F == 16 && rdI(d.spr[0], 0x64) == 17 * 0xc0, "__choicemenuout F = 17: the panel's rotation word 17 * 0xc0 (0x1f1968)");
        CHECK(rdI(d.spr[1], 0x5c) == 17 * 0xc0 + 0x400 && rdI(d.spr[1], 0x60) == 17 * -0x177 + 0x2770, "panel 1 scales by F");
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 112u, "alpha only goes down: 7 * 17 = 119 is not below 112");
        od::procChoiceMenu(0);                                  // F = 16
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 112u && rdU(d.spr[2], 0x30) >> 24 == 104u, "F = 16: 112 is not below 112, texts keep 104");
        od::procChoiceMenu(0);                                  // F = 15
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 105u && rdU(d.spr[1], 0x30) >> 24 == 90u, "F = 15: alpha 7 f, 6 f");
        CHECK(rdU(d.spr[2], 0x30) >> 24 == 104u * 112 / 128, "F = 15: the texts 104 * 112 / 128 = 91");
        for (int f = 14; f >= 8; --f) od::procChoiceMenu(0);     // F = 14 .. 8
        CHECK(rdU(d.spr[2], 0x30) >> 24 == 0, "F = 8: the texts are gone");
        CHECK(d.state == od::kStateClosing, "still closing");
        for (int f = 7; f >= 1; --f) od::procChoiceMenu(0);
        CHECK(d.state == od::kStateClosing && d.F == 0, "F = 1 done");
        od::procChoiceMenu(0);                                  // F = 0 -> -1: completes, __free
        CHECK(d.state == od::kStateFree && !d.group && !d.spr[0] && !d.spr[od::kCursorSlot] && d.F == 0, "the 18th call frees the group and the sprites (__free)");
        CHECK(!od::live(), "the dialog is gone");
    }

    // ── 6. Escape on the first item jumps to No; Escape on No chooses it ──
    {
        gs.save.options = OptionData{};
        se.clear();
        od::defaultChoice(true);
        for (int f = 0; f < 17; ++f) od::procChoiceMenu(0);
        od::procChoiceMenu(0);                                  // first active tick
        od::procChoiceMenu(0x8000);                             // item 0
        CHECK(d.cur == 0, "cursor on Yes");
        se.clear();
        od::procChoiceMenu(0x40);
        CHECK(d.cur == 0 && d.latched == 0, "cancel: acts one tick after the key (the original's circle menus see the cancel bit a tick later than the decide bit)");
        od::procChoiceMenu(0);
        CHECK(d.cur == 1 && d.latched == 1 && seCount(3) == 1, "cancel: the cursor jumps to item 1 (the jump target) and chooses it");
        CHECK(sub(od::kCursorSlot)->dx == 208, "the circle sits on No");
        for (int f = 0; f < 24; ++f) od::procChoiceMenu(0);
        CHECK(d.state == od::kStateClosing, "closing");
        CHECK(od::defaultChoice(false) == 1 && d.result == 1, "Escape means No");
        od::freeNow();
    }

    // ── 7. decide on Yes: initOptionData, the BGM volume, Set_Autoflg ──
    {
        gs.save.options = OptionData{};
        gs.save.options.flag_00 = 0;
        gs.save.options.flag_14 = 0;                 // (the doubled bonus of a zeroed teitsuTeisokuEnabled must not come back)
        gs.save.options.bgmVolume = 0x1000;
        gs.save.options.seVolume = 0x0800;
        gs.save.options.dispOffsetX = 7;
        gs.save.options.dispOffsetY = -3;
        gs.save.options.voiceAnnounceDisabled = 1;
        gs.save.options.autosave_enabled = 1;
        gs.save.options.brakeCurveMin = 1;
        gs.save.options.brakeCurveLow = 2;
        gs.save.options.brakeCurveHigh = 3;
        gs.save.options.brakeCurveMax_examThreshold = 4;
        gs.save.options.unk_44 = 5;
        gs.save.options.flag_30 = 0;
        gs.autoSaveFlg = 1;
        se.clear();
        bgmVol.clear();
        od::defaultChoice(true);
        for (int f = 0; f < 17; ++f) od::procChoiceMenu(0);
        od::procChoiceMenu(0);
        od::procChoiceMenu(0x8000);
        CHECK(d.cur == 0, "cursor on Yes");
        od::procChoiceMenu(0x20);
        for (int f = 0; f < 24; ++f) od::procChoiceMenu(0);
        CHECK(d.state == od::kStateClosing && d.latched == 1, "closing");
        CHECK(od::defaultChoice(false) == 1 && d.result == 2, "Yes: default_choice returns 1 with the reset done");
        CHECK(gs.save.options.flag_00 == 1 && gs.save.options.bgmVolume == 0x3000 && gs.save.options.seVolume == 0x3000 && gs.save.options.dispOffsetX == 0,
              "initOptionData: flags 1, volumes 0x3000, the display offset 0");
        CHECK(gs.save.options.flag_14 == 1, "Default -> Yes keeps teitsuTeisokuEnabled (flag_14) at 1");
        // the whole optiondata image against the original's (VMEM yes_after optiondata 6e180c of /code/agent_refs/menus_orig/options0/poll.log, the 0x4c
        // bytes after the Yes branch of default_choice: initOptionData 0x2017bc); the two pad bytes at +0x2e are not written by it
        static const uint8_t kYesAfter[0x4c] = {
            0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x00, 0x30, 0x00, 0x30, 0x00, 0x30, 0x00, 0x30, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x89, 0x00, 0x00, 0x00, 0xd8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00};
        uint8_t img[0x4c];
        std::memcpy(img, &gs.save.options, sizeof(img));
        img[0x2e] = img[0x2f] = 0;
        CHECK(std::memcmp(img, kYesAfter, sizeof(img)) == 0, "the optiondata image equals the original's after the reset (measured)");
        {
            OptionData viaFlow;
            initOptionDataDefaults(viaFlow);          // the flow / headless defaults are the same function
            uint8_t im2[0x4c];
            std::memcpy(im2, &viaFlow, sizeof(im2));
            im2[0x2e] = im2[0x2f] = 0;
            CHECK(std::memcmp(im2, kYesAfter, sizeof(im2)) == 0, "initOptionDataDefaults equals the original's image");
            static GameState g2;
            std::memset(&g2, 0, sizeof(g2));
            MenuSubProcState sp;
            MenuState ms;
            g2.save.options.flag_14 = 0;
            CHECK(subProcDefaultChoice(sp, ms, g2) && g2.save.options.flag_14 == 1 && g2.save.options.brakeCurveHigh == 0x89 && g2.autoSaveFlg == 0,
                  "the clean-room default_choice sub process resets with the same function");
        }
        CHECK(gs.autoSaveFlg == 0, "Set_Autoflg");
        CHECK(bgmVol.size() == 1 && bgmVol[0] == 0x3000, "PcmChangeVolume with the BGM volume");
        CHECK(od::defaultChoice(false) == 0, "the sub process is over");
        od::freeNow();
    }

    // ── 8. the key rules of procChoiceMenu: more columns, the decide with a negative jump target ──
    {
        od::freeNow();
        d.state = od::kStateActive;
        d.count = 5;
        d.columns = 2;
        d.cur = 0;
        d.jump = -1;
        d.latched = 0;
        od::procChoiceMenu(0x4000);
        CHECK(d.cur == 1, "right in a two-column grid");
        od::procChoiceMenu(0x2000);
        CHECK(d.cur == 3, "0x2000 steps one row down inside the column");
        od::procChoiceMenu(0x2000);
        CHECK(d.cur == 1, "the row wraps (item 5 does not exist: the column of the next row is skipped)");
        od::procChoiceMenu(0x8000);
        CHECK(d.cur == 3, "0x8000 steps one row up with the wrap");
        od::procChoiceMenu(0x1000);
        CHECK(d.cur == 2, "0x1000 steps back inside the row");
        od::procChoiceMenu(0x40);
        od::procChoiceMenu(0);
        CHECK(d.latched == 0, "a negative jump target: cancel alone chooses nothing");
        od::procChoiceMenu(0x40 | 0x20);
        CHECK(d.latched == 1, "cancel with decide chooses (the decide bit acts at once)");
        d = od::Dialog{};
    }

    // ── 9. the pre-change copies of the sprites a tick changes (measured in options0: dlgIn_51 .. 67 show every panel twice while it changes, once after) ──
    {
        od::freeNow();
        gs.save.options = OptionData{};
        od::tick(0, true);                                      // tick 0: the build and the open frame F = 0
        CHECK(d.gh[0].have && !d.gh[0].changed, "the tick that builds a sprite shows no copy of it");
        for (int t = 1; t <= 12; ++t) od::tick(0, false);       // ticks 1 .. 12 (F = 1 .. 12)
        CHECK(d.gh[0].rec != nullptr && d.gh[0].changed, "panel 0 has a copy in a changing tick");
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 7u * 12 && rdU(d.gh[0].rec, 0x30) >> 24 == 7u * 11, "tick 12: the sprite has the alpha of F = 12, its copy the alpha before the tick");
        CHECK(rdI(d.gh[0].rec, 0x08) == rdI(d.spr[0], 0x08) + 1, "the copy is drawn under the sprite (depth + 1)");
        CHECK(rdI(d.gh[1].rec, 0x5c) == 11 * 0xc0 + 0x400, "panel 1's copy holds the scale before tick 12");
        for (int t = 13; t <= 16; ++t) od::tick(0, false);      // ticks 13 .. 16: the last open frame is F = 16
        CHECK(rdU(d.spr[0], 0x30) >> 24 == 112u && rdU(d.gh[0].rec, 0x30) >> 24 == 105u, "tick 16, the last change: alpha 112 with its copy 105");
        od::tick(0, false);                                      // tick 17: the panels do not change: no copy
        CHECK(rdU(d.gh[0].rec, 0x30) >> 24 == 0u && rdU(d.spr[0], 0x30) >> 24 == 112u, "tick 17: the copy is hidden, the sprite stays");
        od::freeNow();
        CHECK(!d.gh[0].rec, "the copies go with the dialog");
    }

    std::printf(failures ? "FAILED: %d\n" : "ALL PASSED\n", failures);
    return failures ? 1 : 0;
}
