// buy_dialog_test.cpp - the priced rows' dialogs (graphics/option_default_dialog.h buyQInit / buyQStep / buyInit / buyStep) against the original as read from the decompiles (Ghidra and
// Binary Ninja agree): the cirmenudata rows 0 .. 2 of the binary, mn_inCircleMenu 0x1f2150's counter groups (price +0x4c: label sprites 5 / 6, sign 0xe, digits 7 .. 13 at x + 0x59 - 9 i;
// credits +0x58: sign 0x16, digits 0xf .. 0x15 at x + 0x48 - 12 i; balance +0x64 through __put_credit 0x1f1f20: sign 0x20, digits 0x18 .. 0x1f at x + 0x54 - 12 i; the pulse sprite
// 0x21), the leading-zero rule, __show's 64-tick pulse, and trainbuyq_choice 0x1f0118 / trainbuy_choice 0x1f0064's answers.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/option_default_dialog.h"
#include "gamelogic/menu.h"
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
static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static gfx::SprAttachSub* sub(int slot) {
    auto* g = static_cast<gfx::SprAttachGroup*>(od::dlg().group);
    return g && g->sub_ptr ? static_cast<gfx::SprAttachSub*>(g->sub_ptr) + slot : nullptr;
}
// the digit sprites of one counter: the shown digits from the right (place 0 first); -1 = hidden
static int shownDigit(int slot) {
    void* s = od::dlg().spr[slot];
    if (!s) return -2;
    if (rdI(s, 0x20) == 0) return -1;
    return rdI(s, 0x28) / 0x10;
}

static void runToActive() {
    for (int i = 0; i < 40 && od::dlg().state != od::kStateActive; ++i) od::procChoiceMenu(0);
}
// the decide key, then the ticks until the dialog is closing (the 24-tick __show pulse)
static void decide(int cursorKey = 0) {
    od::procChoiceMenu(cursorKey);
    od::procChoiceMenu(0x20);
    for (int i = 0; i < 40 && od::dlg().state != od::kStateClosing; ++i) od::procChoiceMenu(0);
}

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initSprPool(0x400);
    initSprAttach(0x40, 0x40);
    initSprMove(0x80);
    initSprShade(0x40);
    for (int i = 0; i < 0x800; ++i) heads[i] = Head{0, 40, 16, 0, 0, 0};
    auto& h = optpage::hooks();
    h.fjHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
    h.sePlay = [](int) {};

    // ── 1. the rows of the binary (cirmenudata 0x609148 + 0x7c n) and the __put_credit register (0x609118) ──
    {
        const int32_t* r0 = pd::kCirmenuRows[0];
        CHECK(r0[2] == 130 && r0[3] == 126 && r0[4] == 78 && r0[6] == 2 && r0[8] == 0 && r0[9] == 1, "row 0 (buy?): two items, the cursor starts on item 0, the cancel key jumps to item 1");
        CHECK(r0[10] == 2 && r0[13] == 7 && r0[16] == -1, "row 0 texts: glyph 2 (42, 30), glyph 7 (42, 120)");
        CHECK(r0[19] == 13 && r0[20] == 120 && r0[21] == 48, "row 0 price group: glyph 13 at (120, 48)");
        CHECK(r0[22] == 12 && r0[23] == 32 && r0[24] == 78, "row 0 credits group: glyph 12 at (32, 78)");
        CHECK(r0[25] == 12 && r0[26] == 214 && r0[27] == 78, "row 0 balance group: glyph 12 at (214, 78)");
        CHECK(r0[28] == 12 && r0[29] == 148 && r0[30] == 86, "row 0 pulse sprite: glyph 12 at (148, 86)");
        const int32_t* r1 = pd::kCirmenuRows[1];
        CHECK(r1[2] == 167 && r1[3] == 111 && r1[6] == 1 && r1[9] == 0 && r1[10] == 4 && r1[13] == 9 && r1[19] == -1 && r1[28] == -1, "row 1 (start?): one item, no counter groups");
        const int32_t* r2 = pd::kCirmenuRows[2];
        CHECK(r2[2] == 167 && r2[3] == 126 && r2[6] == 1 && r2[10] == 3 && r2[13] == 9 && r2[19] == 13 && r2[28] == 12, "row 2 (not enough credits): one item, the counter groups of row 0");
        CHECK(std::memcmp(pd::kCirmenuRows[4], pd::kCirmenuDefault, sizeof(pd::kCirmenuDefault)) == 0, "row 4 = the Default initialize row");
        CHECK(pd::kPutCreditRsp[0] == 0x8000 && pd::kPutCreditRsp[1] == 0x28 && pd::kPutCreditRsp[4] == 0x808080 && pd::kPutCreditRsp[8] == 0x1000 && pd::kPutCreditRsp[9] == 0x1000,
              "__put_credit::rsp: flags 0x8000, depth 0x28, colour 0x808080, scale 0x1000");
    }

    // ── 2. trainbuyq_choice(1) with 25 000 credits to pay and none held: mn_inCircleMenu(2, 25000, 0) ──
    od::freeNow();
    od::buyQInit(25000, 0);
    od::Dialog& d = od::dlg();
    {
        CHECK(d.rowIdx == 2 && d.state == od::kStateOpening && d.subActive && d.count == 1 && d.jump == 0 && d.cur == 0, "row 2 for cost > credits, one item, state opening");
        CHECK(d.spr[0] && d.spr[1] && d.spr[2] && d.spr[3] && !d.spr[4], "panels and the two texts (slots 2 / 3)");
        CHECK(d.spr[5] && d.spr[6] && !d.spr[0xe], "the price group: the label sprites 5 / 6, no sign for a positive price");
        CHECK(sub(5)->dx == 120 && sub(5)->dy == 48 && sub(6)->dx == 220 && sub(6)->dy == 48, "labels at (120, 48) and (x + 100, 48)");
        CHECK(rdI(d.spr[5], 0x20) == 0x20 && rdI(d.spr[5], 0x28) == 0xa0 && rdI(d.spr[6], 0x20) == 0x10 && rdI(d.spr[6], 0x28) == 0xc0, "label frames 0xa0 / 0xc0, flags 0x20 / 0x10");
        CHECK(rdU(d.spr[5], 0x30) == 0x141414u && rdU(d.spr[7], 0x48) == 0x141414u, "price colours 0x141414");
        // 25 000: places 0 .. 6 = 0 0 0 5 2 (hidden) (hidden); the zeros inside the number stay visible, the leading ones go
        const int want[7] = {0, 0, 0, 5, 2, -1, -1};
        for (int i = 0; i < 7; ++i) CHECK(shownDigit(7 + i) == want[i], "price digit");
        CHECK(sub(7)->dx == 120 + 0x59 && sub(8)->dx == 120 + 0x59 - 9 && sub(13)->dx == 120 + 0x59 - 54 && sub(7)->dy == 48, "price digits at x + 0x59 - 9 i");
        // credits 0: place 0 shows the 0, the rest is hidden
        CHECK(shownDigit(0xf) == 0 && shownDigit(0x10) == -1 && shownDigit(0x15) == -1, "credits 0: one zero");
        CHECK(sub(0xf)->dx == 32 + 0x48 && sub(0x10)->dx == 32 + 0x48 - 12 && sub(0xf)->dy == 78, "credit digits at x + 0x48 - 12 i");
        CHECK(rdU(d.spr[0xf], 0x30) == 0x96c8u, "credit colour 0x96c8");
        // balance 0 - 25000 = -25000: the sign (slot 0x20) and eight digits (0x18 ..)
        CHECK(d.spr[0x20] && rdI(d.spr[0x20], 0x28) == 0xa0 && rdI(d.spr[0x20], 0x20) == 0x10 && sub(0x20)->dx == 214, "balance sign");
        const int wantBal[8] = {0, 0, 0, 5, 2, -1, -1, -1};
        for (int i = 0; i < 8; ++i) CHECK(shownDigit(0x18 + i) == wantBal[i], "balance digit");
        CHECK(sub(0x18)->dx == 214 + 0x54 && sub(0x19)->dx == 214 + 0x54 - 12, "balance digits at x + 0x54 - 12 i");
        CHECK(rdU(d.spr[0x18], 0x30) == (0x1eu << 16 | 0xc8u | 0x3cu << 8), "negative balance colour 0x1e3cc8");
        CHECK(d.spr[od::kExtraSlot] && rdI(d.spr[od::kExtraSlot], 0x20) == 0x30 && rdI(d.spr[od::kExtraSlot], 0x28) == 0xb0 && sub(od::kExtraSlot)->dx == 148 && sub(od::kExtraSlot)->dy == 86,
              "the pulse sprite at (148, 86), frame 0xb0");
        CHECK(rdU(d.spr[od::kExtraSlot], 0x30) == 0x96c8u, "pulse colour 0x96c8");
        CHECK(d.spr[od::kCursorSlot] && sub(od::kCursorSlot)->dx == 167 && sub(od::kCursorSlot)->dy == 126, "the circle at (167, 126)");
        CHECK(rdI(d.spr[7], 0x08) == 0x28, "depth 0x28 of the digit sprites");
    }

    // ── 3. the pulse: __show's 64-tick loop (active state only) ──
    runToActive();
    CHECK(d.state == od::kStateActive, "the dialog is active after the open animation");
    {
        const int zero = d.cnt2;                      // zeroed when __choicemenuin finished: 0 (the first __show call of the active state is F = 0)
        CHECK(zero == 0, "the pulse counter starts at 0");
        od::procChoiceMenu(0);                        // __show, F = 0
        CHECK(rdU(d.spr[od::kExtraSlot], 0x30) >> 24 == 0u && sub(od::kExtraSlot)->dx == 148 - 8 && rdI(d.spr[od::kExtraSlot], 0x60) == 0x20 * 0x80, "F = 0: alpha 0, x 140, scale word 0x1000");
        for (int f = 1; f < 0x10; ++f) od::procChoiceMenu(0);
        od::procChoiceMenu(0);                        // F = 0x10
        CHECK(rdU(d.spr[od::kExtraSlot], 0x30) >> 24 == 0x40u && sub(od::kExtraSlot)->dx == 148 - 8 + (0x10 * 12 >> 5) && rdI(d.spr[od::kExtraSlot], 0x60) == 0x30 * 0x80, "F = 0x10: alpha 0x40, x 146");
        for (int f = 0x11; f < 0x20; ++f) od::procChoiceMenu(0);
        od::procChoiceMenu(0);                        // F = 0x20
        CHECK(rdU(d.spr[od::kExtraSlot], 0x30) >> 24 == 0x80u && sub(od::kExtraSlot)->dx == 148 + 4 && rdI(d.spr[od::kExtraSlot], 0x60) == 0x40 * 0x80, "F = 0x20: alpha 0x80, x 152, scale word 0x2000");
        for (int f = 0x21; f < 0x3f; ++f) od::procChoiceMenu(0);
        od::procChoiceMenu(0);                        // F = 0x3f
        CHECK(rdU(d.spr[od::kExtraSlot], 0x30) >> 24 == 4u && sub(od::kExtraSlot)->dx == 148 + 4 + ((0x3f - 0x20) * 3 >> 3), "F = 0x3f: alpha 4");
        od::procChoiceMenu(0);                        // the counter wrapped to 0
        CHECK(rdU(d.spr[od::kExtraSlot], 0x30) >> 24 == 0u, "the loop restarts");
    }

    // ── 4. trainbuyq_choice(0): the not-enough-credits answer = outCredit + the list again ──
    CHECK(od::buyQStep(25000, 0) == od::BuyEvent::None, "no answer before the decide");
    decide();
    CHECK(d.state == od::kStateClosing && d.latched == 1, "the decide closes the dialog");
    CHECK(od::buyQStep(25000, 0) == od::BuyEvent::BackCredit, "cost > credits: the not-enough-credits message answered = Back with outCredit");
    CHECK(!d.subActive, "the sub process returned");
    for (int i = 0; i < 30 && od::live(); ++i) od::procChoiceMenu(0);
    CHECK(!od::live(), "the dialog frees itself after its 18 close ticks");

    // ── 5. the buy question (row 0): Yes buys, No goes back without outCredit ──
    od::freeNow();
    od::buyQInit(25000, 30000);
    CHECK(d.rowIdx == 0 && d.count == 2 && d.cur == 0 && d.jump == 1, "cost <= credits: row 0");
    CHECK(!d.spr[0xe] && shownDigit(0xf) == 0 && shownDigit(0xf + 1) == 0 && shownDigit(0xf + 4) == 3 && shownDigit(0xf + 5) == -1, "credits 30 000: 0 0 0 0 3");
    CHECK(!d.spr[0x20] && shownDigit(0x18 + 3) == 5 && shownDigit(0x18 + 4) == -1 && rdU(d.spr[0x18], 0x30) == (0x96u << 8 | 0xc8u), "balance +5000 in the positive colour 0x96c8");
    runToActive();
    decide();
    CHECK(d.owner == 2 && od::liveOwner(2) && !od::liveOwner(1), "the dialog belongs to the priced rows' sub process");
    CHECK(od::defaultChoice(false) == 0 && d.subActive && d.state == od::kStateClosing && d.result == 0, "default_choice(0) leaves a buy dialog alone (one circle menu object serves both hosts)");
    CHECK(od::buyQStep(25000, 30000) == od::BuyEvent::Bought, "Yes with cost <= credits: bought");
    od::buyInit();                                  // trainbuy_choice(1): mn_inCircleMenu(1, 0, 0) frees the closing dialog at once
    CHECK(d.rowIdx == 1 && d.state == od::kStateOpening && d.count == 1 && !d.spr[5] && !d.spr[od::kExtraSlot] && d.subActive, "trainbuy_choice(1): row 1, no counter groups");
    CHECK(od::buyStep() == od::BuyEvent::None, "the start question has not been answered");
    runToActive();
    decide();
    CHECK(d.state == od::kStateClosing, "decided");
    CHECK(od::buyStep() == od::BuyEvent::Start, "trainbuy_choice(0) at state 4: outCredit + loot_play(1)");
    for (int i = 0; i < 30 && od::live(); ++i) od::procChoiceMenu(0);
    CHECK(!od::live(), "frees itself");

    od::freeNow();
    od::buyQInit(25000, 30000);
    runToActive();
    od::procChoiceMenu(0x2000);                      // Right: item 1 (No)
    CHECK(d.cur == 1, "Right moves the cursor to No");
    decide();
    CHECK(od::buyQStep(25000, 30000) == od::BuyEvent::Back, "No: back to the list (no outCredit)");

    // the cancel key jumps to item 1 (No) and decides
    od::freeNow();
    od::buyQInit(25000, 30000);
    runToActive();
    od::procChoiceMenu(0x40);
    CHECK(d.latched == 0, "the cancel bit acts one tick after the key");
    for (int i = 0; i < 40 && d.state != od::kStateClosing; ++i) od::procChoiceMenu(0);
    CHECK(d.cur == 1 && od::buyQStep(25000, 30000) == od::BuyEvent::Back, "Escape = No");

    // a negative number prints its sign and digits of |value|
    od::freeNow();
    od::inCircleMenu(0, -1234, -56);
    CHECK(d.spr[0xe] && d.spr[0x16] && rdI(d.spr[0xe], 0x28) == 0xa0 && sub(0xe)->dx == 120 + 0x23 && sub(0x16)->dx == 32, "signs of a negative price and negative credits");
    CHECK(shownDigit(7) == 4 && shownDigit(8) == 3 && shownDigit(9) == 2 && shownDigit(10) == 1 && shownDigit(11) == -1, "price |-1234|");
    CHECK(shownDigit(0xf) == 6 && shownDigit(0x10) == 5 && shownDigit(0x11) == -1, "credits |-56|");
    od::freeNow();

    if (failures == 0) std::printf("buy_dialog_test: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
