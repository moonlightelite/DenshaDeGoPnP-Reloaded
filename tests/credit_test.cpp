// procCredit (0x1aaf98) lock tests — the staff-credits odometer screen.
// Locks: the creditput gate, the fade-in/fade-out ramps (+-8 alpha, the
// (0x10-f)*0x80 / f*0x300 slide laws on the +0x64 manage slot, the fadeFrame==1
// shade claim, the odd 4->3 return), the 99999999/0 target clamp, the
// power-of-ten catch-up in BOTH directions (exact per-frame step sequence),
// the digit peel with leading-zero suppression (and the stuck old glyph on
// hidden slots), the stagger block (base = stagger+8, per-slot clamp laws,
// the >0x1a freeze), and the trailing alpha pass: FIXED 10 entries, odd color
// words ZEROED, even words (w & 0x00ffffff) | alpha<<24, entry 1 (the second
// manage) at alpha*3/4, the shadeAlpha(shadow, alpha, 1) tail.
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/proc_credit.h"
#include <cstdint>
#include <cstdio>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

static int rd(void* p, int off) {
    return *reinterpret_cast<int*>(static_cast<char*>(p) + off);
}
static uint32_t rdu(void* p, int off) {
    return *reinterpret_cast<uint32_t*>(static_cast<char*>(p) + off);
}

// 0x80-byte fake sprite/manages records, zero-initialised.
struct Buf {
    uint8_t b[0x80];
    void* p() { return b; }
};

static const int VIS = 0x20, GLY = 0x28, OX = 0x5c, OY = 0x60;

struct Rig {
    GameState s;
    CreditState st;
    Buf main, second, dig[8], shade;
    int target = 0;
    void reset(int put) {
        s = GameState{};
        nativeGameSession() = &s;
        st = CreditState{};
        main = Buf{}; second = Buf{}; shade = Buf{};
        for (int i = 0; i < 8; ++i) dig[i] = Buf{};
        clearCreditLog();
        s.creditput = put;
        st.mainManage = main.p();
        st.secondManage = second.p();
        for (int i = 0; i < 8; ++i) st.digit[i] = dig[i].p();
        st.targetPtr = &target;
        BindEntrySprShade(entrySprShade);
        BindShadeAlpha(shadeAlpha);
        BindShadeEqualParent(shadeEqualParent);
    }
    // slot visibility/glyph/offset view
    int vis(int i)   { return rd(st.digit[i], VIS); }
    int gly(int i)   { return rd(st.digit[i], GLY); }
    int ox(int i)    { return rd(st.digit[i], OX); }
    int oy(int i)    { return rd(st.digit[i], OY); }
};

int main() {
    // 1. Gate: creditput == 0 -> zero side effects.
    {
        Rig r; r.reset(0);
        r.main.b[0x64] = 0x77; r.second.b[0x64] = 0x77;
        r.dig[0].b[VIS] = 0x5a; r.dig[0].b[GLY] = 0x33;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x40) = 0xDDDDDDDDu;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x44) = 0xEEEEEEEEu;
        r.st.alpha = 0x12; r.st.fadeFrame = 3; r.st.stagger = 5; r.st.displayed = 7;
        procCredit(r.s, r.st);
        Check(r.st.alpha == 0x12 && r.st.fadeFrame == 3 && r.st.stagger == 5 &&
              r.st.displayed == 7, "gate: state words untouched");
        Check(r.main.b[0x64] == 0x77 && r.second.b[0x64] == 0x77,
              "gate: +0x64 fade slots untouched");
        Check(r.dig[0].b[VIS] == 0x5a && r.dig[0].b[GLY] == 0x33,
              "gate: digit fields untouched");
        Check(rdu(r.dig[0].p(), 0x40) == 0xDDDDDDDDu &&
              rdu(r.dig[0].p(), 0x44) == 0xEEEEEEEEu,
              "gate: no alpha pass (color words untouched)");
        Check(creditShadeLog().empty(), "gate: no shade claim");
    }

    // 2. Fade-in: slide (0x10-f)*0x80, shade claim exactly on fadeFrame==1,
    //    alpha +8/frame, state -> 3 after fadeFrame > 0x10.
    {
        Rig r; r.reset(2);
        r.st.fadeFrame = 0; r.st.alpha = 0; r.target = 0; r.st.displayed = 0;
        r.st.stagger = 0x40;   // freeze the tally so only the fade is observed
        procCredit(r.s, r.st);
        Check(rd(r.main.p(), 0x64) == (0x10 - 0) * 0x80 &&
              rd(r.second.p(), 0x64) == (0x10 - 0) * 0x80,
              "fade-in: frame 0 slide (0x10-0)*0x80 = 0x800 on both manages");
        Check(creditShadeLog().empty(), "fade-in: no claim on fadeFrame 0");
        procCredit(r.s, r.st);   // fadeFrame == 1
        Check(rd(r.main.p(), 0x64) == 0x780 && rd(r.second.p(), 0x64) == 0x780,
              "fade-in: frame 1 slide (0x10-1)*0x80 = 0x780");
        Check(creditShadeLog().size() == 1 &&
              creditShadeLog()[0].manage == r.st.mainManage &&
              creditShadeLog()[0].tag == 5,
              "fade-in: entrySprShade(mainManage, 5) exactly on fadeFrame 1");
        Check(r.st.shadow == nullptr, "fade-in: stub seam yields a null shade");
        Check(r.st.fadeFrame == 2 && r.s.creditput == 2,
              "fade-in: counter/state after 2 frames");
        Check(r.dig[0].b[VIS] == 0 && r.dig[0].b[GLY] == 0,
              "fade-in: tally untouched (stagger frozen)");
        // fade-in alpha pass: two frames ran, so the top byte is alpha 0x10.
        Check(rdu(r.dig[0].p(), 0x40) == (0x10u << 24),
              "fade-in: alpha pass ran (alpha 0x10 after two frames)");
        // 15 more frames: fadeFrame 2..16; the fadeFrame==0x10 frame flips
        // state to 3.
        for (int i = 0; i < 15; ++i) procCredit(r.s, r.st);
        Check(r.s.creditput == 3, "fade-in: state -> 3 after fadeFrame 0x10");
        Check(r.st.alpha == 0x80, "fade-in: alpha ramped to the 0x80 cap");
        Check(creditShadeLog().size() == 1,
              "fade-in: exactly one shade claim across the whole fade");
        Check(rd(r.main.p(), 0x64) == (0x10 - 0x10) * 0x80,
              "fade-in: last slide (0x10-0x10)*0x80 = 0");
    }

    // 3. Fade-out: slide f*0x300, alpha -8 floored 0, the odd 4 -> 3 return.
    {
        Rig r; r.reset(4);
        r.st.fadeFrame = 0; r.st.alpha = 0x80;
        procCredit(r.s, r.st);
        Check(r.st.alpha == 0x78, "fade-out: alpha 0x80 - 8");
        Check(r.main.b[0x64] == 0 && r.second.b[0x64] == 0,
              "fade-out: frame 0 slide 0*0x300");
        r.st.fadeFrame = 5;
        procCredit(r.s, r.st);
        Check(rd(r.main.p(), 0x64) == 5 * 0x300 && rd(r.second.p(), 0x64) == 5 * 0x300,
              "fade-out: slide 5*0x300 = 0xF00 on both manages");
        r.st.alpha = 0x14; r.st.fadeFrame = 0;
        procCredit(r.s, r.st);   // 0x14-8 = 0xC
        procCredit(r.s, r.st);   // 0xC-8 = 4
        Check(r.st.alpha == 4, "fade-out: alpha 4 before the floor");
        procCredit(r.s, r.st);   // 4-8 < 0 -> 0
        procCredit(r.s, r.st);
        Check(r.st.alpha == 0, "fade-out: alpha floored at 0 (no wrap)");
        r.st.fadeFrame = 0x10;
        procCredit(r.s, r.st);
        Check(r.s.creditput == 3, "fade-out: the odd 4 -> 3 return at fadeFrame > 0x10");
    }

    // 4. Target clamp: >= 99999999 -> 99999999 (cmp ge); negative -> 0.
    {
        Rig r; r.reset(3);
        r.target = 100000000; r.st.displayed = 0; r.st.stagger = 0;
        procCredit(r.s, r.st);
        Check(r.st.displayed == 90000000,
              "clamp: target 1e8 clamps to 99999999; first step 9e7");
        r.reset(3);
        r.target = -5; r.st.displayed = 1000; r.st.stagger = 0;
        procCredit(r.s, r.st);
        Check(r.st.displayed == 0,
              "clamp: negative target -> 0; gap 1000 -> downward step 1000");
        r.reset(3);
        r.target = 99999999; r.st.displayed = 99999999; r.st.stagger = 0;
        procCredit(r.s, r.st);
        Check(r.st.displayed == 99999999,
              "clamp: target == 99999999 is kept exactly (cmp ge)");
    }

    // 5. Fast catch-up DOWNWARD: exact per-frame power-of-ten steps.
    {
        Rig r; r.reset(3);
        r.target = 999; r.st.displayed = 12345678; r.st.stagger = 0;
        const int want[] = {2345678, 345678, 45678, 5678, 1678, 999};
        for (int i = 0; i < 5; ++i) {
            procCredit(r.s, r.st);
            char msg[80];
            std::snprintf(msg, 80, "catch-up down: step %d -> %d", i + 1, want[i]);
            Check(r.st.displayed == want[i], msg);
        }
        procCredit(r.s, r.st);
        Check(r.st.displayed == 999, "catch-down: gap <= 999 settles directly");
        Check(r.st.stagger == 1, "catch-down: stagger = 1 after the settle");
        // After settle: peel of 999 + base-8 stagger offsets.
        Check(r.vis(0) == 0x10 && r.gly(0) == 9 * 0x10, "peel: 999 units digit");
        Check(r.vis(1) == 0x10 && r.gly(1) == 9 * 0x10, "peel: 999 tens digit");
        Check(r.vis(2) == 0x10 && r.gly(2) == 9 * 0x10, "peel: 999 hundreds digit 9 shown");
        for (int i = 3; i < 8; ++i)
            Check(r.vis(i) == 0, "peel: 999 leading slots hidden");
        Check(r.ox(0) == 8 << 8 && r.oy(0) == (0x14 - 8) * 0x400,
              "stagger: base 8 -> slot0 t=8 (0x800, 0x3000)");
        Check(r.ox(1) == 7 << 8 && r.oy(1) == (0x14 - 7) * 0x400,
              "stagger: slot1 t=7");
        Check(r.ox(7) == 1 << 8 && r.oy(7) == (0x14 - 1) * 0x400,
              "stagger: slot7 t=1");
    }

    // 6. Fast catch-up UPWARD: exact per-frame steps toward 99999999.
    {
        Rig r; r.reset(3);
        r.target = 99999999; r.st.displayed = 0; r.st.stagger = 0;
        const long long want[] = {90000000LL, 99000000LL, 99900000LL,
                                  99990000LL, 99999000LL, 99999999LL};
        for (int i = 0; i < 6; ++i) {
            procCredit(r.s, r.st);
            char msg[80];
            std::snprintf(msg, 80, "catch-up up: step %d -> %lld", i + 1, want[i]);
            Check(r.st.displayed == want[i], msg);
        }
    }

    // 7. Leading-zero suppression + the stuck old glyph on hidden slots.
    {
        Rig r; r.reset(3);
        r.target = 42; r.st.displayed = 42; r.st.stagger = 0;
        for (int i = 2; i < 8; ++i)
            *reinterpret_cast<int*>(r.dig[i].b + GLY) = -1;   // sentinel
        procCredit(r.s, r.st);
        Check(r.vis(0) == 0x10 && r.gly(0) == 2 * 0x10, "peel 42: slot0 visible glyph 2");
        Check(r.vis(1) == 0x10 && r.gly(1) == 4 * 0x10, "peel 42: slot1 visible glyph 4");
        for (int i = 2; i < 8; ++i) {
            char msg[48];
            std::snprintf(msg, 48, "peel 42: slot%d hidden with glyph stuck", i);
            Check(r.vis(i) == 0 && r.gly(i) == -1, msg);
        }
        for (int i = 0; i < 8; ++i) {
            const int t = 8 - i;   // the base-8 stagger block ran after the peel
            char msg[48];
            std::snprintf(msg, 48, "peel 42: slot%d offsets = base-8 stagger", i);
            Check(r.ox(i) == (t << 8) && r.oy(i) == (0x14 - t) * 0x400, msg);
        }
    }
    {
        Rig r; r.reset(3);
        r.target = 0; r.st.displayed = 0; r.st.stagger = 0;
        procCredit(r.s, r.st);
        Check(r.vis(0) == 0x10 && r.gly(0) == 0, "peel 0: slot0 visible glyph 0");
        for (int i = 1; i < 8; ++i)
            Check(r.vis(i) == 0, "peel 0: slots 1-7 hidden (no leading zeros)");
    }
    {
        Rig r; r.reset(3);
        r.target = 12345678; r.st.displayed = 12345678; r.st.stagger = 0;
        procCredit(r.s, r.st);
        for (int i = 0; i < 8; ++i) {
            const int d = 8 - i;
            char msg[48];
            std::snprintf(msg, 48, "peel 12345678: slot%d visible glyph %d", i, d);
            Check(r.vis(i) == 0x10 && r.gly(i) == d * 0x10, msg);
        }
    }
    {
        // 100: the interior zero digit still SHOWS (rem==0 but q!=0).
        Rig r; r.reset(3);
        r.target = 100; r.st.displayed = 100; r.st.stagger = 0;
        procCredit(r.s, r.st);
        Check(r.gly(0) == 0 && r.vis(0) == 0x10, "peel 100: units 0 visible");
        Check(r.gly(1) == 0 && r.vis(1) == 0x10, "peel 100: tens 0 visible");
        Check(r.gly(2) == 1 * 0x10 && r.vis(2) == 0x10, "peel 100: hundreds 1 visible");
        Check(r.vis(3) == 0, "peel 100: thousands hidden");
    }

    // 8. Stagger progression: base = stagger+8, clamp at 0x10, freeze > 0x1a.
    {
        Rig r; r.reset(3);
        r.target = 500; r.st.displayed = 500; r.st.stagger = 0;
        procCredit(r.s, r.st);   // settle: peel, base 8, stagger -> 1
        Check(r.ox(0) == 0x800 && r.oy(0) == 0x3000, "stagger: settle frame base 8");
        r.st.stagger = 0x19;     // jump near the freeze
        procCredit(r.s, r.st);   // base = 0x21 -> all t clamp to 0x10
        Check(r.st.stagger == 0x1a, "stagger: counter incremented to 0x1a");
        Check(r.ox(0) == 0x10 << 8 && r.oy(0) == (0x14 - 0x10) * 0x400,
              "stagger: base > 0x10 clamps every slot to t=0x10");
        Check(r.ox(7) == 0x10 << 8, "stagger: slot7 also clamped to 0x10");
        const int ox7 = r.ox(7), oy7 = r.oy(7), ox0 = r.ox(0);
        procCredit(r.s, r.st);   // stagger 0x1a -> 0x1b: still active
        Check(r.st.stagger == 0x1b, "stagger: 0x1a is still an active frame");
        procCredit(r.s, r.st);   // stagger > 0x1a: frozen
        Check(r.st.stagger == 0x1b, "stagger: frozen above 0x1a (no increment)");
        Check(r.ox(7) == ox7 && r.oy(7) == oy7 && r.ox(0) == ox0,
              "stagger: frozen frame leaves the slide offsets untouched");
        Check(r.vis(0) == 0x10 && r.gly(0) == 0, "stagger: frozen frame does not re-peel");
    }

    // 9. Trailing alpha pass: odd words ZEROED, even masked|alpha, entry 1
    //    (second manage) at alpha*3/4, fixed 10 entries, nulls skipped,
    //    shadeAlpha(shadow, alpha, 1) tail.
    {
        Rig r; r.reset(3);
        r.target = 7; r.st.displayed = 7; r.st.stagger = 0x40;   // frozen tally
        r.st.alpha = 0x80;
        r.dig[0].b[0x40] = 0xDD; r.dig[0].b[0x41] = 0xCC;
        r.dig[0].b[0x42] = 0xBB; r.dig[0].b[0x43] = 0xAA;        // 0xDDCCBBAA
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x44) = 0x11223344u;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x48) = 0xCAFEBABEu;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x4c) = 0xFFFFFFFFu;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x30) = 0xAABBCCDDu;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x34) = 0x55667788u;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x38) = 0x0A0B0C0Du;
        *reinterpret_cast<uint32_t*>(r.dig[0].b + 0x3c) = 0x13572468u;
        procCredit(r.s, r.st);
        Check(rdu(r.dig[0].p(), 0x40) == (0x00BBCCDDu | (0x80u << 24)),
              "alpha: even word = (w & 0x00ffffff) | alpha<<24 (0x80BBCCDD)");
        Check(rdu(r.dig[0].p(), 0x44) == 0, "alpha: odd word +0x44 ZEROED");
        Check(rdu(r.dig[0].p(), 0x48) == (0x00FEBABEu | (0x80u << 24)),
              "alpha: +0x48 masked with the current alpha (0x80FEBABE)");
        Check(rdu(r.dig[0].p(), 0x4c) == 0, "alpha: odd word +0x4c ZEROED");
        Check(rdu(r.dig[0].p(), 0x30) == (0x00BBCCDDu | (0x80u << 24)),
              "alpha: +0x30 vertex colours also blended");
        Check(rdu(r.dig[0].p(), 0x34) == 0 && rdu(r.dig[0].p(), 0x3c) == 0,
              "alpha: +0x34/+0x3c odd words zeroed");
        Check(rdu(r.dig[0].p(), 0x38) == (0x000B0C0Du | (0x80u << 24)),
              "alpha: +0x38 blended");
        // Entry 1 (second manage) uses alpha*3/4 = 0x60.
        Check(rdu(r.second.p(), 0x40) == (0x60u << 24),
              "alpha: entry 1 (second manage) gets (alpha*3/4)<<24 = 0x60<<24");
        Check(rdu(r.main.p(), 0x40) == (0x80u << 24),
              "alpha: entry 0 (main manage) gets alpha<<24");
        Check(rdu(r.dig[7].p(), 0x40) == (0x80u << 24),
              "alpha: entry 9 (digit 7) gets alpha<<24 (fixed 10-entry walk)");
    }
    {
        // Null entries skipped; alpha*3/4 round-toward-zero at low alphas.
        Rig r; r.reset(3);
        r.target = 7; r.st.displayed = 7; r.st.stagger = 0x40;
        r.st.alpha = -1;         // the +8 ramp precedes the pass: alpha 7;
                                 // 7*3/4 = 21/4 = 5 (signed round-toward-zero)
        r.dig[3].b[GLY] = 0x5a;
        void* saved = r.st.digit[3];
        r.st.digit[3] = nullptr;
        procCredit(r.s, r.st);
        r.st.digit[3] = saved;
        Check(r.dig[3].b[GLY] == 0x5a, "alpha: null entry skipped (no write/crash)");
        Check(rdu(r.second.p(), 0x40) == (5u << 24),
              "alpha: 7*3/4 truncates to 5 (signed round-toward-zero law)");
        Check(rdu(r.dig[0].p(), 0x40) == (7u << 24), "alpha: plain entries get 7<<24");
    }
    {
        // The shadeAlpha tail: only when the shadow is non-null. The check
        // binds a MOCK shadeAlpha (a flag) — the real shadeAlpha walks the
        // _sprshade group's clone list (count at +0xdc, the rec pointers),
        // and the raw zeroed buffer has count 0 so the real function's
        // early return would make the old +0x4c probe meaningless. The
        // procCredit contract under test = "the tail fires only with the
        // non-null shadow, passing (shadow, alpha, ramp=1)".
        static int shadeCalls = 0;
        static void* shadeLastP = nullptr;
        static int shadeLastAlpha = -1;
        static int shadeLastRamp = -1;
        Rig r; r.reset(3);   // the reset binds the REAL port first
        BindShadeAlpha([](void* p, int alpha, int ramp) {
            ++shadeCalls;
            shadeLastP = p; shadeLastAlpha = alpha; shadeLastRamp = ramp;
        });
        r.target = 7; r.st.displayed = 7; r.st.stagger = 0x40; r.st.alpha = 0x40;
        const int before = shadeCalls;
        procCredit(r.s, r.st);
        Check(shadeCalls == before,
              "alpha: null shadow -> no shadeAlpha");
        r.st.shadow = r.shade.p();
        procCredit(r.s, r.st);
        // The tail's call = the LAST one (the earlier site passes
        // (shadow, 0, 0)); the signature check = the (p, alpha, ramp)
        // triple of the final invocation.
        // The tail passes st.alpha AFTER the fade-in ramp (the += 8
        // increments at the procCredit's 180/202): the 0x40 base + two
        // increments = 0x50 in this flow.
        Check(shadeCalls >= before + 1 && shadeLastP == r.shade.p() &&
              shadeLastAlpha == 0x50 && shadeLastRamp == 1,
              "alpha: shadeAlpha(shadow, alpha, 1) ran on the non-null shadow");
        BindShadeAlpha(shadeAlpha);   // restore the real port
    }

    // 10. State 2/4 frames also run the alpha pass (all states blend).
    {
        Rig r; r.reset(2);
        r.st.fadeFrame = 0; r.st.alpha = 0x10;
        procCredit(r.s, r.st);
        Check(rdu(r.dig[0].p(), 0x40) == (0x18u << 24),
              "state 2 runs the alpha pass with the post-ramp alpha 0x18");
    }
    {
        Rig r; r.reset(4);
        r.st.fadeFrame = 0; r.st.alpha = 0x80;
        procCredit(r.s, r.st);
        Check(rdu(r.dig[0].p(), 0x40) == (0x78u << 24),
              "state 4 runs the alpha pass with the post-ramp alpha 0x78");
    }

    std::printf("credit_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}

// REGISTER: add_executable(dgf_credit_test tests/credit_test.cpp) + gfx_fp_flags + link dgf_gamelogic + add_test
