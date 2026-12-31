// game_result_test.cpp - the "Get Credit" result screen (graphics/game_result.h: getcredit_play 0x1f05dc, initGameResult
// 0x1fc758, inGameResult 0x1fce78, outGameResult 0x1fce98, procGameResult 0x1fceb4, freeGameResult 0x1fd24c) against the
// original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree) and the disassembly of procGameResult: the
// award arithmetic, the row / digit sprite setup, the reveal timeline (row r at 0x10 * r, the last row at 0x68, the credit at
// +0x32), the highlight band alpha, the key rules (menu key mask 0x60 once the credit was added, else 0x3e9 frames), the
// slide-out and the secret popup.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/game_result.h"
#include "graphics/grade_stage_proc.h"
#include "graphics/hud_gamesp.h"
using namespace dgf;
namespace gr = dgf::gameresult;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

static GameState gs;

// Synthetic TXM heads: u16 width at +2, u16 height at +4 (the layout entrySprite reads); one head per pack id.
struct Head {
    uint16_t pad0, width, height, pad1;
    uint32_t pad2, pad3;
};
static Head fjHeads[0x200];
static Head usHeads[0x200];

static int rdI(const void* rec, int off) { int v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }
static uint32_t rdU(const void* rec, int off) { uint32_t v = 0; std::memcpy(&v, static_cast<const char*>(rec) + off, 4); return v; }

static std::vector<int> seCodes;
static int countSe(int code) {
    int n = 0;
    for (int c : seCodes) n += (c == code);
    return n;
}

static void bindHooks() {
    gr::hooks().fjHead = [](int id) -> void* { return id >= 0 && id < 0x200 ? &fjHeads[id] : nullptr; };
    gr::hooks().usHead = [](int id) -> void* { return id >= 0 && id < 0x200 ? &usHeads[id] : nullptr; };
    gr::hooks().sePlay = [](int c) { seCodes.push_back(c); };
}

static void setTopNeeds(int stations, int score, int secret, int retries, int damage) {
    gr::TopNeeds& t = gr::topNeeds();
    t.w[0] = 1; t.w[1] = 1; t.w[2] = stations; t.w[3] = score; t.w[4] = secret; t.w[5] = retries; t.w[6] = damage;
}

// The poly record of the n-th box slot (stride 0x7c).
static const char* boxSlot(int n) { return static_cast<const char*>(gs.polyBuff) + n * 0x7c; }
static int activeBoxes() {
    int n = 0;
    for (const char* p = static_cast<const char*>(gs.polyBuff); p < static_cast<const char*>(gs.polyBuffEnd); p += 0x7c)
        if (rdI(p, 0x04) != 0) ++n;
    return n;
}
static const char* firstActiveBox() {
    for (const char* p = static_cast<const char*>(gs.polyBuff); p < static_cast<const char*>(gs.polyBuffEnd); p += 0x7c)
        if (rdI(p, 0x04) != 0) return p;
    return nullptr;
}

// The record behind ledger slot i: the ledger holds the low 32 bits of the record address (the 64-bit host convention of
// hudsp::cancelEntry1), rebuilt from the pool base.
static void* ledgerRec(int i) {
    const uint32_t h = static_cast<const uint32_t*>(gs.entry1)[i * 2];
    if (h == 0) return nullptr;
    void* rec = spResolveHandle(h);
    if (rec) return rec;
    const uintptr_t base = reinterpret_cast<uintptr_t>(gs.spBuff);
    const uintptr_t size = reinterpret_cast<uintptr_t>(gs.spBuffEnd) - base;
    const uint32_t off = h - static_cast<uint32_t>(base);
    return off < size && off % 0x78 == 0 ? static_cast<char*>(gs.spBuff) + off : nullptr;
}

// One frame of the driver: procGameResult, then the end-of-frame cancel of the one-frame ledger records (what the menu loop does
// after the drain).
static int frame() {
    const int r = gr::procGameResult();
    hudsp::cancelEntry1();
    return r;
}

int main() {
    std::memset(&gs, 0, sizeof(gs));
    nativeGameSession() = &gs;
    initPoly(0x20);
    initSprPool(0x200);
    initSprAttach(0x20, 0x20);
    initSprMove(0x40);
    CHECK(gs.polyBuff && gs.spBuff && gs.sprattachPool && gs.sprmove, "pools allocated");
    for (int i = 0; i < 0x200; ++i) {
        fjHeads[i] = Head{0, 32, 16, 0, 0, 0};
        usHeads[i] = Head{0, 64, 40, 0, 0, 0};
    }
    // distinct widths so the digit / label texture choices can be told apart
    for (int d = 0; d < 10; ++d) fjHeads[0xf3 + d].width = static_cast<uint16_t>(20 + d);
    for (int d = 0; d < 10; ++d) fjHeads[0xe9 + d].width = static_cast<uint16_t>(10 + d);
    bindHooks();

    // ── 1. initGameResult: the awards (MenuTopNeeds -> 0x6e1384..0x6e1394) ──
    setTopNeeds(11, 1234567, 0, 0, 0);
    CHECK(gr::initGameResult(), "all sprites created");
    gr::State& s = gr::state();
    CHECK(s.resultput == 1 && s.cnt == 0 && s.flag == 0, "built: resultput 1, counter 0, flag 0");
    CHECK(s.stations == 11 && s.award[0] == 11000, "stations * 1000");
    CHECK(s.award[1] == 1234567, "score");
    CHECK(s.award[2] == 20000, "no-damage bonus when [6] == 0");
    CHECK(s.award[3] == 5000, "condition bonus when [5] == 0");
    CHECK(s.award[4] == 11000 + 1234567 + 20000 + 5000, "total");
    CHECK(gr::topNeeds().w[4] == 0, "topneeds[4] cleared");
    CHECK(s.secret == 0, "secret flag copied");

    // ── 2. the structure: attach groups, moves, panels, digits ──
    const int slots[5] = {11, 8, 8, 8, 9};
    for (int r = 0; r < 5; ++r) {
        auto* g = static_cast<gfx::SprAttachGroup*>(s.attach[r]);
        CHECK(g != nullptr, "attach group");
        if (!g) continue;
        CHECK(g->count == slots[r], "attach slot count (0xb, 8, 8, 8, 9)");
        CHECK(g->base_x == 0x352 - 0x28 * r && g->base_y == 0x8c + 0x32 * r, "group start position");
        auto* mv = static_cast<SprMoveEntry*>(s.move[r]);
        CHECK(mv != nullptr && mv->tgtX == g->base_x && mv->tgtY == g->base_y && mv->factor > 0.199f && mv->factor < 0.201f,
              "slowdown 0.2 towards the start (the row waits)");
        auto* subs = static_cast<gfx::SprAttachSub*>(g->sub_ptr);
        CHECK(subs[7].obj == s.spr[r * 8 + 7] && subs[7].dx == 0 && subs[7].dy == 0, "panel in slot 7 at the origin");
        CHECK(rdI(s.spr[r * 8 + 7], 0x20) == 32, "panel width from its head");
        for (int j = 0; j < 7; ++j) {
            CHECK(subs[j].obj == s.spr[r * 8 + j] && subs[j].dx == 300 - 0x12 * j && subs[j].dy == 0, "digit slot offsets");
        }
        // colours: panel 0x706436 (row 4: 0x107884), digits 0x706454 (row 4: 0x107884); alpha 0x80 kept, odd words zero
        const uint32_t panelC = r == 4 ? 0x107884u : 0x706436u;
        const uint32_t digitC = r == 4 ? 0x107884u : 0x706454u;
        CHECK(rdU(s.spr[r * 8 + 7], 0x30) == (0x80000000u | panelC) && rdU(s.spr[r * 8 + 7], 0x48) == (0x80000000u | panelC) &&
                  rdU(s.spr[r * 8 + 7], 0x34) == 0 && rdU(s.spr[r * 8 + 7], 0x4c) == 0, "panel colour words");
        CHECK(rdU(s.spr[r * 8], 0x30) == (0x80000000u | digitC) && rdU(s.spr[r * 8], 0x3c) == 0, "digit colour words");
    }
    CHECK(static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(s.attach[4])->sub_ptr)[8].obj == s.spr[40] &&
              static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(s.attach[4])->sub_ptr)[8].dx == 0x14c,
          "row 4: the 0xe7 label in slot 8 at x 0x14c");
    {
        auto* subs = static_cast<gfx::SprAttachSub*>(static_cast<gfx::SprAttachGroup*>(s.attach[0])->sub_ptr);
        CHECK(subs[8].obj == s.spr[41] && subs[8].dx == 0xb9 && subs[8].dy == 0x14, "row 0 slot 8: the units digit at (0xb9, 0x14)");
        CHECK(subs[9].obj == s.spr[42] && subs[9].dx == 0xad && subs[9].dy == 0x14, "row 0 slot 9: the tens digit at (0xad, 0x14)");
        CHECK(subs[10].obj == s.spr[43] && subs[10].dx == 0xf0 && subs[10].dy == 0x14, "row 0 slot 10: the x1000 label at (0xf0, 0x14)");
    }
    // the digit textures: 1234567 -> units 7 ... millions 1; every digit shown (the value is 7 digits)
    {
        int v = 1234567;
        for (int j = 0; j < 7; ++j) {
            CHECK(rdI(s.spr[8 + j], 0x20) == 20 + v % 10, "row 1 digit width = head 0xf3 + digit");
            CHECK(rdU(s.spr[8 + j], 0x50) == spRegisterHandle(&fjHeads[0xf3 + v % 10]), "row 1 digit texture handle");
            v /= 10;
        }
    }
    // row 0 = 11000: units 0 shown (j == 0), the remaining digits 0,0,0,1,1 -> j 1..2 are zero digits of a non-zero remainder
    // (shown), digit 3 = 1, digit 4 = 1, digits 5, 6 hidden (remaining value 0)
    CHECK(rdI(s.spr[0], 0x20) == 20 && rdI(s.spr[1], 0x20) == 20 && rdI(s.spr[2], 0x20) == 20, "11000: zero digits below the leading ones");
    CHECK(rdI(s.spr[3], 0x20) == 21 && rdI(s.spr[4], 0x20) == 21, "11000: two ones");
    CHECK(rdI(s.spr[5], 0x20) == 0 && rdI(s.spr[6], 0x20) == 0, "11000: leading zeros hidden");
    // stations 11: the small digits 0xe9 + 1 (both)
    CHECK(rdI(s.spr[41], 0x20) == 11 && rdI(s.spr[42], 0x20) == 11, "stations 11: two small digits of value 1");

    // ── 3. a zero award shows only the units digit; stations 7 hide the tens digit ──
    gr::freeGameResult();
    CHECK(s.resultput == 0 && s.cnt == 0, "freeGameResult: state 0, counter 0");
    for (int r = 0; r < 5; ++r) CHECK(s.attach[r] == nullptr && s.move[r] == nullptr, "freeGameResult cancels groups and moves");
    for (int i = 0; i < 44; ++i) CHECK(s.spr[i] == nullptr, "freeGameResult cancels the sprites");
    setTopNeeds(7, 0, 0, 1, 1);
    CHECK(gr::initGameResult(), "rebuilt");
    CHECK(s.award[2] == 0 && s.award[3] == 0 && s.award[4] == 7000, "retried and damaged: no bonus rows, total = 7000");
    CHECK(rdI(s.spr[8], 0x20) == 20 && rdI(s.spr[9], 0x20) == 0, "score 0: the units digit only");
    CHECK(rdI(s.spr[41], 0x20) == 17 && rdI(s.spr[42], 0x20) == 0, "stations 7: no tens digit");
    gr::freeGameResult();

    // ── 4. inGameResult / outGameResult states ──
    gr::inGameResult();
    CHECK(s.resultput == 0, "inGameResult ignores state 0");
    setTopNeeds(11, 1234567, 0, 0, 0);
    gr::initGameResult();
    s.cnt = 5;
    gr::inGameResult();
    CHECK(s.resultput == 2 && s.cnt == 0, "inGameResult: 1 -> 2, counter 0");
    gr::outGameResult();
    CHECK(s.resultput == 4 && s.cnt == 0, "outGameResult: 2 -> 4");
    gr::outGameResult();
    CHECK(s.resultput == 4, "outGameResult leaves 4");
    s.resultput = 2;

    // ── 5. the count-up timeline ──
    seCodes.clear();
    gs.mnkey[0] = 0;
    // frame 0: row 0 slides in to (0xfa, 0x8c) (menuSe(6): no sound) and its band starts at alpha 0x80
    CHECK(frame() == 0, "frame 0 running");
    {
        auto* mv0 = static_cast<SprMoveEntry*>(s.move[0]);
        CHECK(mv0->tgtX == 0xfa && mv0->tgtY == 0x8c && mv0->done == 0, "row 0 retargeted to (0xfa, 0x8c)");
        CHECK(seCodes.empty(), "the row SE (menuSe 6) is silent");
        CHECK(s.cnt == 1, "counter 1");
    }
    // The band of frame 0 was cancelled by the frame helper; re-run one frame to look at the box record itself.
    s.cnt = 0;
    gr::procGameResult();
    {
        const char* b = firstActiveBox();
        CHECK(b != nullptr, "band box created");
        if (b) {
            CHECK(rdI(b, 0x08) == 0x51, "band depth 0x51");
            CHECK(rdI(b, 0x14) == 0 && rdI(b, 0x18) == 0x91, "band v0 = (0, 0x91)");
            CHECK(rdI(b, 0x20) == 599 && rdI(b, 0x24) == 0x91, "band v1 = (599, 0x91)");
            CHECK(rdI(b, 0x2c) == 0 && rdI(b, 0x30) == 0x9f, "band v2 = (0, 0x9f)");
            CHECK(rdI(b, 0x38) == 599 && rdI(b, 0x3c) == 0x9f, "band v3 = (599, 0x9f)");
            CHECK(rdU(b, 0x1c) == 0x80000000u && rdU(b, 0x34) == 0x80000000u, "left colours: alpha 0x80, black");
            CHECK(rdU(b, 0x28) == (0x80000000u | 0xffeedeu) && rdU(b, 0x40) == (0x80000000u | 0xffeedeu), "right colours: 0x80 | 0xffeede");
            CHECK((rdU(b, 0x0c) & 0x2000u) != 0, "per-vertex colour flag");
        }
    }
    hudsp::cancelEntry1();
    CHECK(activeBoxes() == 0, "the end-of-frame cancel frees the band");
    s.cnt = 1;
    // frames 1..: the decompile fades the alpha ((0x3c - t) * 0x80) / 0x3c but the original's frames show an opaque band
    // (game_result.h): alpha 0x80 at every t
    s.cnt = 10;
    gr::procGameResult();
    {
        const char* b = firstActiveBox();
        // at cnt 10 row 0 (t 10) has a band; row 1 (t -6) not yet
        CHECK(b != nullptr, "band at cnt 10");
        if (b) CHECK((rdU(b, 0x1c) >> 24) == 0x80, "opaque band at t = 10 (measured on the original)");
    }
    hudsp::cancelEntry1();
    // row 1 reveals at cnt 0x10, row 2 at 0x20, row 3 at 0x30, row 4 at 0x68
    const int revealCnt[5] = {0, 0x10, 0x20, 0x30, 0x68};
    for (int r = 1; r < 5; ++r) {
        s.cnt = revealCnt[r];
        auto* mv = static_cast<SprMoveEntry*>(s.move[r]);
        mv->tgtX = 0; mv->tgtY = 0;
        frame();
        CHECK(mv->tgtX == 0xfa - 0x28 * r && mv->tgtY == 0x8c + 0x32 * r, "row reveal target (0xfa - 0x28 r, 0x8c + 0x32 r)");
    }
    // the band colours: rows 0-3 cream 0xffeede, row 4 0xaff8ff
    s.cnt = 0x68 + 3;
    gr::procGameResult();
    {
        // find the row-4 band: y0 = 0x91 + 4 * 0x32
        bool found = false;
        for (const char* p = static_cast<const char*>(gs.polyBuff); p < static_cast<const char*>(gs.polyBuffEnd); p += 0x7c) {
            if (rdI(p, 0x04) != 0 && rdI(p, 0x18) == 0x91 + 4 * 0x32) {
                found = true;
                CHECK(rdU(p, 0x28) == (0x80000000u | 0xaff8ffu), "row 4 band colour 0xaff8ff");
            }
        }
        CHECK(found, "row 4 band exists at t = 3");
    }
    hudsp::cancelEntry1();
    // the band lasts 61 frames (t = 0 .. 0x3c, measured: a band is on screen at label cnt 60 and gone at 61)
    for (int cnt : {0x3c, 0x3d}) {
        s.cnt = cnt;
        gr::procGameResult();
        bool row0 = false;
        for (const char* p = static_cast<const char*>(gs.polyBuff); p < static_cast<const char*>(gs.polyBuffEnd); p += 0x7c)
            if (rdI(p, 0x04) != 0 && rdI(p, 0x18) == 0x91) row0 = true;
        CHECK(row0 == (cnt == 0x3c), "row 0 band at t = 0x3c, none at t = 0x3d");
        hudsp::cancelEntry1();
    }

    // ── 6. the credit: row 4, t == 0x32, i.e. cnt == 0x68 + 0x32 = 0x9a ──
    seCodes.clear();
    gs.save.credits = 1000;
    s.cnt = 0x99;
    frame();
    CHECK(gs.save.credits == 1000 && s.flag == 0, "not credited before cnt 0x9a");
    CHECK(frame() == 0, "frame at cnt 0x9a");
    CHECK(gs.save.credits == 1000 + s.award[4] && s.flag == 1, "the total is credited once at cnt 0x9a");
    CHECK(countSe(4) == 1, "menuSe(5) = SePlay(4)");
    s.cnt = 0x9b;
    frame();
    CHECK(gs.save.credits == 1000 + s.award[4], "no second credit");

    // ── 7. keys: only after the credit; mask 0x60 ──
    s.cnt = 0x9b;
    gs.mnkey[0] = 0x800;       // not a decide / cancel bit
    CHECK(frame() == 0 && s.resultput == 2, "other keys do nothing");
    gs.mnkey[0] = 0x20;        // decide
    CHECK(frame() == 0 && s.resultput == 4 && s.cnt == 0, "decide after the credit starts the slide-out");
    gs.mnkey[0] = 0;
    // a key before the credit does nothing
    s.resultput = 2; s.cnt = 0x50; s.flag = 0;
    gs.mnkey[0] = 0x40;
    CHECK(frame() == 0 && s.resultput == 2 && s.cnt == 0x51, "no skip before the total was credited");
    gs.mnkey[0] = 0;
    // 1000 frames without a key
    s.resultput = 2; s.cnt = 0x3e7; s.flag = 1;
    CHECK(frame() == 0 && s.resultput == 2 && s.cnt == 0x3e8, "cnt 0x3e8 still counting");
    CHECK(frame() == 0 && s.resultput == 4 && s.cnt == 0, "cnt > 0x3e8 -> slide-out");

    // ── 8. the slide-out (state 4) without a secret ──
    s.resultput = 4; s.cnt = 0;
    const int outTgt[5][2] = {{0x352, 0x8c}, {0x32a, 0xbe}, {0x302, 0xf0}, {0x2da, 0x122}, {0x2b2, 0x154}};
    for (int r = 0; r < 5; ++r) {
        auto* mv = static_cast<SprMoveEntry*>(s.move[r]);
        mv->tgtX = 0; mv->tgtY = 0;
    }
    int ret = 0, frames = 0;
    while (ret == 0 && frames < 200) {
        const int cntBefore = s.cnt;
        ret = frame();
        ++frames;
        for (int r = 0; r < 5; ++r) {
            auto* mv = static_cast<SprMoveEntry*>(s.move[r]);
            if (cntBefore == 8 * r) CHECK(mv->tgtX == outTgt[r][0] && mv->tgtY == outTgt[r][1], "slide-out target of the row");
            if (cntBefore < 8 * r) CHECK(mv->tgtX == 0, "row not yet moving");
        }
    }
    CHECK(ret == 1 && frames == 0x51, "state 4 returns 1 when the counter passes 0x50 (81st frame)");
    CHECK(s.resultput == 0, "resultput 0 on return");
    gr::freeGameResult();

    // ── 9. the secret popup: topneeds[4] != 0 ──
    seCodes.clear();
    setTopNeeds(3, 500, 1, 0, 0);
    gr::initGameResult();
    CHECK(s.secret == 1, "secret copied");
    s.resultput = 4; s.cnt = 0;
    for (int i = 0; i < 4; ++i) { frame(); }
    CHECK(countSe(0xc) == 1, "menuSe(8) = SePlay(0xc), once at the first frame");
    // frame 1 (cnt 1): one one-frame sprite (0xfd) scaled 0x3000 - (1 << 13) * 0x66666667 >> 35
    s.resultput = 4; s.cnt = 0;
    gr::procGameResult();    // cnt -> 1: the 0xfd sprite exists until the cancel
    {
        // the ledger holds the sprite; find it by its x position 0x136 (the +0x18 word) and y 200
        bool found = false;
        for (int i = 0; i < gs.entry1cnt; ++i) {
            void* rec = ledgerRec(i);
            if (!rec) continue;
            if (rdI(rec, 0x18) == 0x136 && rdI(rec, 0x1c) == 200) {
                found = true;
                const int expect = 0x3000 - static_cast<int>((static_cast<int64_t>(1 << 13) * 0x66666667LL) >> 35);
                CHECK(rdI(rec, 0x5c) == expect, "popup scale at frame 1");
                CHECK(rdU(rec, 0x30) == 0x80107884u, "popup colour 0x80107884");
            }
        }
        CHECK(found, "the 0xfd popup sprite exists");
    }
    hudsp::cancelEntry1();
    // the popup scale reaches 0x1000 at cnt 0x14 and stays
    s.cnt = 0x13;
    gr::procGameResult();
    {
        bool ok = false;
        for (int i = 0; i < gs.entry1cnt; ++i) {
            void* rec = ledgerRec(i);
            if (rec && rdI(rec, 0x18) == 0x136) ok = rdI(rec, 0x5c) == 0x1000;
        }
        CHECK(ok, "scale 0x1000 at cnt 0x14");
    }
    hudsp::cancelEntry1();
    // the exit: cnt > 0x64 and (key or cnt > 0x12c)
    s.resultput = 4; s.cnt = 0x64; gs.mnkey[0] = 0;
    CHECK(frame() == 0, "cnt 0x65: still waiting (no key)");
    s.cnt = 0x12b;
    CHECK(frame() == 0 && s.resultput == 4, "cnt 0x12c: waiting");
    CHECK(frame() == 1 && s.resultput == 0, "cnt 0x12d: done");
    s.resultput = 4; s.cnt = 0x70; gs.mnkey[0] = 0x20;
    CHECK(frame() == 1, "a decide key ends the popup after cnt 0x64");
    s.resultput = 4; s.cnt = 0x20; gs.mnkey[0] = 0x20;
    CHECK(frame() == 0, "the popup ignores keys before cnt 0x65");
    gs.mnkey[0] = 0;
    gr::freeGameResult();

    // ── 10. getcredit_play: waits for the pack, builds once, runs, exits through MMenu_Open / the save path ──
    int inits = 0, exits = 0;
    gr::playHooks().onInit = [&] { ++inits; };
    gr::playHooks().onExit = [&] { ++exits; };
    setTopNeeds(2, 100, 0, 0, 0);
    gr::getCreditPlayEnter();
    CHECK(gr::getCreditPlay(false, 0) == gr::PlayResult::Running && inits == 0 && s.resultput == 0, "pack not ready: nothing built");
    CHECK(gr::getCreditPlay(true, 0) == gr::PlayResult::Running && inits == 1 && s.resultput == 2 && gr::play().initFrame,
          "pack ready: built once, state 2, procGameResult ran in the same call");
    CHECK(s.cnt == 1, "first procGameResult ran (counter 1)");
    CHECK(gr::getCreditPlay(true, 0) == gr::PlayResult::Running && inits == 1 && !gr::play().initFrame, "not built twice");
    // run to the end: the credit, a key, the slide-out
    gr::PlayResult res = gr::PlayResult::Running;
    int guard = 0;
    while (res == gr::PlayResult::Running && guard++ < 3000) {
        gs.mnkey[0] = (s.flag == 1) ? 0x20 : 0;
        res = gr::getCreditPlay(true, 0);
        hudsp::cancelEntry1();
    }
    CHECK(res == gr::PlayResult::OpenMenu && exits == 1, "autosave off: the menu opens again (MMenu_Open), cancelExplainMsg ran");
    CHECK(s.resultput == 0, "freed");
    // autosave on: the save path
    setTopNeeds(2, 100, 0, 0, 0);
    gr::getCreditPlayEnter();
    res = gr::PlayResult::Running;
    guard = 0;
    while (res == gr::PlayResult::Running && guard++ < 3000) {
        gs.mnkey[0] = (s.flag == 1) ? 0x20 : 0;
        res = gr::getCreditPlay(true, 1);
        hudsp::cancelEntry1();
    }
    CHECK(res == gr::PlayResult::SaveLoad, "autosave on: subprocess 0x11 (saveload_choice)");

    // ── 11. stageInfoResult / checkDamage (0x1c4108 / 0x1cbe08): the damage flag of MenuTopNeeds[6] ──
    {
        gs.score.totalBonus = 4321;
        gs.score.chainCount = 17;
        for (int i = 0; i < 42; ++i) gs.score.bonusAccum[i] = i;            // sum 861
        for (int k = 0; k < 16; ++k) gs.score.penaltyAccum[k] = 0;
        stageInfoResult();
        CHECK(gs.gradeStgChainTotal == 861, "chain total = the sum of the 42 bonus words (score+0x18 .. +0xbc)");
        CHECK(gs.gradeStgMannerPenaltyTotal == 0 && checkDamage() == 0, "no penalties: damage 0");
        gs.score.penaltyAccum[0] = -30;
        gs.score.penaltyAccum[14] = -5;
        gs.score.penaltyAccum[15] = -100;      // score+0xfc is not part of the manner sum
        stageInfoResult();
        CHECK(gs.gradeStgSubjC0 == -30 && gs.gradeStgSubjF8 == -5, "subject copies c0 .. f8");
        CHECK(gs.gradeStgMannerPenaltyTotal == -35, "manner sum = the 15 words c0 .. f8");
        CHECK(checkDamage() == -35, "checkDamage sums the history written by stageInfoResult");
        gs.score.penaltyAccum[1] = -5000;
        stageInfoResult();
        CHECK(gs.gradeStgMannerPenaltyTotal == -999, "the manner sum is floored at -999");
        CHECK(checkDamage() == -999, "checkDamage reads the floored history");
        // MenuTopNeeds of a run that ended at its last station: [6] = retries ? 1 : checkDamage()
        gr::setTopNeedsRunEnd(10, 4321, 0, checkDamage(), 1);
        const gr::TopNeeds& tn = gr::topNeeds();
        CHECK(tn.w[0] == 1 && tn.w[1] == 1 && tn.w[2] == 10 && tn.w[3] == 4321 && tn.w[4] == 1 && tn.w[5] == 0 && tn.w[6] == -999,
              "run-end topneeds: damaged run keeps the checkDamage value");
        gr::setTopNeedsRunEnd(10, 4321, 2, checkDamage(), 0);
        CHECK(tn.w[5] == 2 && tn.w[6] == 1 && tn.w[4] == 0, "a retried run forces [6] = 1");
        gr::setTopNeedsNo(3, 77);
        CHECK(tn.w[0] == 1 && tn.w[1] == 1 && tn.w[2] == 3 && tn.w[3] == 77 && tn.w[4] == 0 && tn.w[5] == 1 && tn.w[6] == 1,
              "the No path writes {1, 1, stations, score, 0, 1, 1}");
    }

    // ── 12. every stop writes its own slot of the per-station histories (station_status+0x14 = getStopStationNo, 0x210c1c) ──
    {
        resetStageHistory();
        for (int k = 0; k < 16; ++k) gs.score.penaltyAccum[k] = 0;
        stageInfoResult(0);                    // stop 0 clean: slot 0 written, the next call writes slot 1
        gs.score.penaltyAccum[2] = -20;
        stageInfoResult(1);                    // stop 1: -20 in slot 1
        CHECK(checkDamage() == -20, "two stops: the damage of stop 1 is kept next to the clean stop 0");
        gs.score.penaltyAccum[2] = 0;
        stageInfoResult(2);                    // stop 2 clean again: the earlier damage must still count
        CHECK(checkDamage() == -20, "a later clean stop does not erase an earlier stop's damage");
        gs.score.penaltyAccum[3] = -7;
        stageInfoResult(3);
        CHECK(checkDamage() == -27, "checkDamage sums all the slots");
        resetStageHistory();
        CHECK(checkDamage() == 0, "a new run starts with clean histories");
    }

    if (failures == 0) std::printf("game_result_test: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
