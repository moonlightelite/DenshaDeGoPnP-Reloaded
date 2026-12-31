// exam_menu_test.cpp - the Start Check state machine (graphics/exam_menu.h: inExamMenu 0x1f4120, procExamMenu 0x1f417c) for every controller
// type getIsDencon() 1..4 against the original as read from the decompiles (Ghidra and Binary Ninja agree) and the Thumb disassembly:
// the table rows (type - 2; type 1 = the zero row in front of the table), the 20-frame fade in / fade out alpha formulas, the cross line
// alpha, the slide-in (0, 0) / slide-out (600, 210) targets, the per-type pass test (2: N and B9, 3: N and B8, 4: N and Maxbrake_Exam <= brake,
// 1: never), the pulse step (exproc_alpha / the static exp_alpha_add) and the coating of the pulsing sprites, and the rebuild / leave when
// the controller type changes in state 3.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "graphics/exam_menu.h"

namespace em = dgf::exam_menu;
namespace emd = dgf::exam_menu_data;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)

struct Rec : em::Hooks {
    struct Ev { char kind; int a, b; uint32_t w; };
    std::vector<Ev> ev;
    void freeAttach(int count) override { ev.push_back({'F', count, 0, 0}); }
    void entrySprites(int type) override { ev.push_back({'E', type, 0, 0}); }
    void positionSet(int x, int y) override { ev.push_back({'P', x, y, 0}); }
    void paint(int sprite, uint32_t word) override { ev.push_back({'p', sprite, 0, word}); }
    void coat(int sprite, uint32_t word, int corner) override { ev.push_back({'c', sprite, corner, word}); }
    void crossline(uint32_t word) override { ev.push_back({'X', 0, 0, word}); }
    void menuSe(int id) override { ev.push_back({'S', id, 0, 0}); }
    int count(char k) const { int n = 0; for (const auto& e : ev) n += e.kind == k; return n; }
    const Ev* first(char k) const { for (const auto& e : ev) if (e.kind == k) return &e; return nullptr; }
    void clear() { ev.clear(); }
};

static void openAt(em::Machine& m, Rec& r, int type, uint32_t maxbrake = 0xd8) {
    m = em::Machine{};
    r.clear();
    m.enter(type, maxbrake, r);
}
// advance through state 1 and the 20 frames of state 2 (both host hooks recorded)
static void toSteady(em::Machine& m, Rec& r, int type) {
    em::Inputs in; in.type = type;
    for (int i = 0; i < 1 + 20 && m.state != 3; ++i) m.step(in, r);
}

static void tables() {
    // _T_exam_attrain 0x609434: type 1 reads the zero row in front of the table
    CHECK(em::spriteCount(1) == 0 && em::spriteCount(2) == 5 && em::spriteCount(3) == 5 && em::spriteCount(4) == 6, "sprite counts per type");
    CHECK(em::attachRow(2)[2] == 600 && em::attachRow(2)[3] == 210 && em::attachRow(2)[0] == 0 && em::attachRow(2)[1] == 0, "slide targets of type 2");
    CHECK(em::attachRow(1)[2] == 0 && em::attachRow(1)[3] == 0, "type 1 reads the zero row");
    // _T_exam_sptrain 0x609470 (rows read through the raw image)
    CHECK(em::spriteRec(2, 0)[0] == 257 && em::spriteRec(2, 0)[2] == 55 && em::spriteRec(2, 4)[0] == 255 && em::spriteRec(2, 4)[1] == 4, "type 2 records");
    CHECK(em::spriteRec(3, 0)[0] == 258 && em::spriteRec(3, 1)[0] == 267 && em::spriteRec(3, 1)[2] == 78 && em::spriteRec(3, 2)[2] == -74, "type 3 records");
    CHECK(em::spriteRec(4, 0)[0] == 259 && em::spriteRec(4, 2)[2] == -60 && em::spriteRec(4, 5)[0] == 260 && em::spriteRec(4, 5)[4] == 3072, "type 4 records (ELF -60, not the old hand dump -76)");
    // the flag words: the type offset is added twice (row 2 * (type - 2))
    CHECK(em::flagWord(2, 2, 1) == 2 && em::flagWord(2, 2, 2) == 1, "type 2 flags (arrows 266 / 267 = 2 / 1)");
    CHECK(em::flagWord(3, 3, 1) == 2 && em::flagWord(3, 3, 2) == 2, "type 3 reads row 2: flags 2 / 2");
    CHECK(em::flagWord(4, 4, 0) == 444 && em::flagWord(4, 4, 1) == 3 && em::flagWord(4, 4, 3) == -243 && em::flagWord(4, 4, 5) == 3,
          "type 4 reads behind the table (foreign words)");
    // colours: _T_color_examsel
    CHECK(em::colorWord(3, 64) == (86u | (106u << 8) | (100u << 16) | (64u << 24)), "colour word");
    CHECK(emd::kColor[4][3] == 64 && emd::kColor[0][3] == 128 && emd::kColor[2][3] == 0, "colour alphas");
}

static void openingAndFade() {
    em::Machine m; Rec r;
    openAt(m, r, 2);
    CHECK(m.state == 1 && m.conflg == 2 && m.count == 5 && m.pulse == 0x40 && m.frame == 0, "inExamMenu: state 1, exam_conflg = type, exproc_alpha = 0x40");
    CHECK(r.count('E') == 1 && r.first('E')->a == 2, "Entry_ExamMenuSprite(0) once for the row of type 2");
    em::Inputs in; in.type = 2;
    r.clear();
    m.step(in, r);
    CHECK(m.state == 2 && r.ev.empty(), "state 1 lasts one frame and does nothing else");
    // state 2: alpha = (u32)(A * frame * 0.05f), the two boxes with frame * 6, Position_Set (0, 0) on frame 0 only
    for (int f = 0; f < 20; ++f) {
        r.clear();
        m.step(in, r);
        // sprite 0 of type 2 = glyph 257, colour index 5 (A = 128)
        uint32_t a = uint32_t(uint64_t(128.0f * float(f) * 0.0500000007f));
        const auto* first = r.first('p');
        CHECK(first && first->a == 0 && first->w == (96u | (96u << 8) | (96u << 16) | (a << 24)), "state 2 paint of sprite 0");
        const auto* x = r.first('X');
        CHECK(x && x->w == ((uint32_t(f) * 6u << 24) | 0x007d8c5au), "state 2 cross line alpha = 6 * frame");
        CHECK(r.count('P') == (f == 0 ? 1 : 0), "Position_Set only on frame 0");
        if (f == 0) CHECK(r.first('P')->a == 0 && r.first('P')->b == 0, "slide in to (0, 0)");
        CHECK(r.count('p') == 5 + (f == 19 ? 5 : 0), "five paints per frame, five more on the last one (full colours)");
    }
    CHECK(m.state == 3 && m.frame == 0, "state 3 after 20 frames of state 2");
    // the last fade-in frame leaves every sprite at its table colour
    const auto* lastPaint = &r.ev.back();
    (void)lastPaint;
    int full = 0;
    for (const auto& e : r.ev) if (e.kind == 'p' && (e.w >> 24) == uint32_t(emd::kColor[em::spriteRec(2, e.a)[5]][3])) ++full;
    CHECK(full >= 5, "full table alphas painted on the last frame");
}

struct PassCase { int type, noch, brake; uint32_t maxbrake; bool pass; };

static void passTests() {
    static const PassCase cases[] = {
        {2, 0, 9, 0xd8, true}, {2, 0, 8, 0xd8, false}, {2, 1, 9, 0xd8, false}, {2, 0, 0, 0xd8, false},
        {3, 0, 8, 0xd8, true}, {3, 0, 9, 0xd8, false}, {3, 0, 7, 0xd8, false}, {3, 2, 8, 0xd8, false},
        {4, 0, 9, 0xd8, false},                        // the default threshold 0xd8 is a raw analog value: keys never reach it
        {4, 0, 9, 9, true}, {4, 0, 8, 9, false}, {4, 0, 8, 8, true}, {4, 0, 0, 0, true}, {4, 1, 9, 9, false},
        {1, 0, 9, 0xd8, false}, {1, 0, 8, 0, false}, {1, 0, 0, 0, false},
    };
    for (const PassCase& c : cases) {
        em::Machine m; Rec r;
        openAt(m, r, c.type, c.maxbrake);
        toSteady(m, r, c.type);
        CHECK(m.state == 3, "steady state reached");
        em::Inputs in; in.type = c.type; in.noch = c.noch; in.brake = c.brake;
        r.clear();
        m.step(in, r);
        char msg[96];
        std::snprintf(msg, sizeof msg, "type %d noch %d brake %d max %u -> %s", c.type, c.noch, c.brake, c.maxbrake, c.pass ? "pass" : "no pass");
        CHECK((m.state == 6) == c.pass, msg);
        CHECK((r.count('S') == 1) == c.pass, "menuSe(2) only on the pass frame");
        if (c.pass) {
            const auto* p = r.first('P');
            CHECK(p && p->a == 600 && p->b == 210, "slide out to (_TP_exam_at[2], [3]) = (600, 210)");
            CHECK(r.first('S')->a == 2, "menuSe(2)");
            CHECK(m.frame == 0, "state 6 starts at frame 0");
        } else {
            CHECK(r.count('P') == 0, "no slide without a pass");
        }
        const auto* x = r.first('X');
        CHECK(x && x->w == 0x807d8c5au, "state 3 cross lines are 0x807d8c5a every frame, also on the pass frame");
    }
}

static void pulseTests() {
    // exproc_alpha: +2 per frame, the direction flips after it passed 0x7f (0x80) and again when it reached 0
    em::Machine m; Rec r;
    openAt(m, r, 2);
    toSteady(m, r, 2);
    em::Inputs in; in.type = 2; in.brake = 5;
    std::vector<int> seq;
    for (int i = 0; i < 0x40 + 0x40 + 2; ++i) { r.clear(); m.step(in, r); seq.push_back(m.pulse); }
    CHECK(seq[0] == 0x42 && seq[0x1f] == 0x80 && seq[0x20] == 0x7e && seq[0x5f] == 0x00 && seq[0x60] == 0x02, "pulse 0x40 -> 0x80 -> 0 -> 2 (steps of 2)");
    // coating of the pulsing sprites: corners 0 / 1 = 0x60808080, corners 2 / 3 = 0x60 | p | p << 8 | p << 16
    r.clear();
    m.step(in, r);
    int coats = 0;
    for (const auto& e : r.ev) if (e.kind == 'c') {
        ++coats;
        CHECK(e.a == 1 || e.a == 2, "type 2: only the arrows (sprites 1, 2) pulse");
        if (e.b < 2) CHECK(e.w == 0x60808080u, "corners 0 / 1 keep 0x60808080");
        else CHECK(e.w == (uint32_t(m.pulse) | 0x60000000u | (uint32_t(m.pulse) << 8) | (uint32_t(m.pulse) << 16)), "corners 2 / 3 take the pulse word");
    }
    CHECK(coats == 8, "two sprites x four corners");
    // the static exp_alpha_add survives an open (inExamMenu resets exproc_alpha only)
    em::Machine m2; Rec r2;
    openAt(m2, r2, 2);
    m2.pulseAdd = -2;   // a previous check left the lever going down
    toSteady(m2, r2, 2);
    // (a fresh Machine models the static as 2; the renderer keeps the Machine's pulseAdd across opens: see enter())
    em::Machine m3 = m2;
    m3.state = 0;
    r2.clear();
    m3.enter(3, 0xd8, r2);
    CHECK(m3.pulseAdd == -2 && m3.pulse == 0x40, "enter() keeps exp_alpha_add and resets exproc_alpha");
    // type 3 and 4 coat their arrows too
    for (int type : {3, 4}) {
        em::Machine mt; Rec rt;
        openAt(mt, rt, type);
        toSteady(mt, rt, type);
        em::Inputs it; it.type = type;
        rt.clear();
        mt.step(it, rt);
        bool seen[6] = {};
        for (const auto& e : rt.ev) if (e.kind == 'c') seen[e.a] = true;
        CHECK(!seen[0] && seen[1] && seen[2] && !seen[3] && !seen[4] && !seen[5], "types 3 and 4 pulse sprites 1 and 2 only");
    }
}

static void fadeOut() {
    em::Machine m; Rec r;
    openAt(m, r, 3);
    toSteady(m, r, 3);
    em::Inputs in; in.type = 3; in.brake = 8;
    m.step(in, r);
    CHECK(m.state == 6, "passed");
    in.brake = 0;
    for (int f = 0; f < 20; ++f) {
        r.clear();
        m.step(in, r);
        const auto* x = r.first('X');
        CHECK(x && x->w == ((uint32_t(20 - f) * 6u << 24) | 0x007d8c5au), "state 6 cross line alpha = 6 * (20 - frame)");
        const auto* p = r.first('p');
        // sprite 0 of type 3 = glyph 258, colour 5 (A = 128): (A * 0.05f) * (20 - frame)
        uint32_t a = uint32_t(uint64_t((128.0f * 0.0500000007f) * float(20 - f)));
        CHECK(p && (p->w >> 24) == a, "state 6 fade-out alpha");
        CHECK(r.count('P') == 0 && r.count('S') == 0, "no new targets in state 6");
    }
    CHECK(m.state == 8 && m.done() && m.frame == 0, "state 8 after 20 frames of state 6");
    r.clear();
    m.step(in, r);
    CHECK(r.ev.empty() && m.state == 8, "state 8: procExamMenu does nothing (exam_play(0) takes the result)");
}

static void typeChange() {
    // 2 -> 3 while waiting: Free_Attach(5), Entry_ExamMenuSprite for the row of type 3, state 1, a full fade in again
    {
        em::Machine m; Rec r;
        openAt(m, r, 2);
        toSteady(m, r, 2);
        em::Inputs in; in.type = 3; in.brake = 0;
        r.clear();
        m.step(in, r);
        CHECK(m.state == 1 && m.conflg == 3 && m.type == 3 && m.count == 5 && m.frame == 0, "type change: rebuilt for type 3, state 1");
        CHECK(r.ev.size() >= 2 && r.ev[0].kind == 'F' && r.ev[0].a == 5 && r.ev[1].kind == 'E' && r.ev[1].a == 3, "Free_Attach(old count), then Entry_ExamMenuSprite");
        const auto* x = r.first('X');
        CHECK(x && x->w == 0x807d8c5au, "the cross lines are still drawn in that frame");
        CHECK(m.pulse == 0x42, "exproc_alpha reset to 0x40, then stepped in the same frame");
        // the rest of the frame runs with the new sprites: type 3 pulses sprites 1 and 2
        CHECK(r.count('c') == 8, "the coating loop runs on the rebuilt sprites in the same frame");
        for (int i = 0; i < 1 + 20; ++i) m.step(in, r);
        CHECK(m.state == 3, "fade in again, then state 3");
    }
    // a change that satisfies the new type's pass test passes in the same frame (state 1 is overwritten by 6)
    {
        em::Machine m; Rec r;
        openAt(m, r, 2);
        toSteady(m, r, 2);
        em::Inputs in; in.type = 3; in.brake = 8;
        r.clear();
        m.step(in, r);
        CHECK(m.state == 6 && r.count('E') == 1 && r.count('S') == 1, "rebuild and pass in one frame");
    }
    // a change to 0 (the keyboard) leaves through state 6 at once, sliding the OLD row out
    {
        em::Machine m; Rec r;
        openAt(m, r, 4);
        toSteady(m, r, 4);
        em::Inputs in; in.type = 0;
        r.clear();
        m.step(in, r);
        CHECK(m.state == 6 && m.conflg == 0 && m.type == 4 && m.frame == 0, "change to 0: state 6, old row kept");
        const auto* p = r.first('P');
        CHECK(p && p->a == 600 && p->b == 210 && r.count('E') == 0 && r.count('F') == 0, "slide the old sprites out, no rebuild");
        for (int i = 0; i < 20; ++i) m.step(in, r);
        CHECK(m.state == 8, "state 8 after the fade out");
    }
    // type 1 builds no sprites, never passes, and leaves only by a type change
    {
        em::Machine m; Rec r;
        openAt(m, r, 1);
        CHECK(m.count == 0, "type 1: no sprites");
        em::Inputs in; in.type = 1; in.brake = 9;
        r.clear();
        for (int i = 0; i < 1 + 20; ++i) m.step(in, r);
        CHECK(m.state == 3 && r.count('p') == 0, "type 1: fade in without sprites");
        CHECK(r.count('X') == 20, "type 1: the cross lines still run through the fade in");
        for (int i = 0; i < 400; ++i) m.step(in, r);
        CHECK(m.state == 3, "type 1 never passes");
        in.type = 2; in.brake = 0;
        r.clear();
        m.step(in, r);
        CHECK(m.state == 1 && m.type == 2 && r.first('F')->a == 0, "type 1 -> 2: Free_Attach(0), rebuild");
    }
}

int main() {
    tables();
    openingAndFade();
    passTests();
    pulseTests();
    fadeOut();
    typeChange();
    if (failures) {
        std::printf("exam_menu_test: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("exam_menu_test: PASS\n");
    return 0;
}
