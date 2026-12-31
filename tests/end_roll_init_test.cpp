// Locks the initEndRoll (0x1b8221) port against the disassembly.
//
// initEndRoll (152 instructions, 0x1b8220-0x1b83c8, no callees other than
// __aeabi_idiv) is a pure-memory schedule builder over the 143-entry
// endrolltbl table (0x10 bytes each: w0 +0x0, w1 +0x4 = weight, w2 +0x8,
// w3 +0xc = trigger frame) plus the 3-word state block at 0x6d23a8
// ({playend, maxfrm, playfrm}). Its observable operations:
//   (a) total = sum of the w1 word of all 143 entries (NEON loop over
//       entries 0..139 + scalar tail over 140..142);
//   (b) per-entry w3 := (w1 * maxFrames) / total (signed, truncated) for
//       maxFrames >= 0 — or w3 := w1 for maxFrames < 0, where the copy
//       covers entries 0..141 ONLY (entry 142's w3 stays untouched);
//   (c) running cumulative sum: entry i (1..141) w3 := prev entry's
//       updated w3 + own w3 (i.e. sum of original w3 of entries 0..i);
//       entries 0 and 142 keep their (b) values;
//   (d) state block: playend = 0, maxfrm = maxFrames, playfrm = 1.
// The phases:
//   1. exact division (w1 = i+1, maxFrames = 10*total): every entry's
//      exact final w3 + sentinels + state.
//   2. truncation toward zero (w1 = 3,5,0..0; total 8; maxFrames 10).
//   3. single non-zero weight (locks the tail entries 140..142 in total).
//   4. negative maxFrames (copy path; entry 142's sentinel w3 must
//      SURVIVE — the copy loop stops one entry short).
//   5. total == 0 (all weights 0; the SDIV-by-zero guard yields 0).
//   6. maxFrames == 0 (all w3 zero).
//   7. negative-quotient truncation (-130/17 = -7, not floor -8).
//   8. 32-bit mul wrap (0x80000000 * 3 wraps to INT_MIN; division of the
//      wrapped low word, not of the 64-bit product).
//   9. null table / null state (hardening returns, nothing touched).
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/end_roll_init.h"
using namespace dgf;

static int failures = 0;
static int checks = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    ++checks;                                                                \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static const int N = 143;
static uint32_t g_tbl[N * 4];
static uint32_t g_state[4];

// w1[i] = value; w0/w2/w3 are sentinels to catch stray writes.
static void resetTable(const int32_t w1[N]) {
    for (int i = 0; i < N; ++i) {
        g_tbl[i * 4 + 0] = 0xA0000000u + (uint32_t)i;
        g_tbl[i * 4 + 1] = (uint32_t)w1[i];
        g_tbl[i * 4 + 2] = 0xB0000000u + (uint32_t)i;
        g_tbl[i * 4 + 3] = 0xC0000000u + (uint32_t)i;
    }
}
static void resetState(uint32_t a = 0, uint32_t b = 0, uint32_t c = 0) {
    g_state[0] = a;
    g_state[1] = b;
    g_state[2] = c;
    g_state[3] = 0xDDDDDDDDu;
}
static int32_t w(int i) { return (int32_t)g_tbl[i * 4 + 3]; }
static char g_msg[96];
static const char* sentinelMsg(const char* name, const char* field, int i) {
    std::snprintf(g_msg, sizeof g_msg, "%s: %s sentinel @%d", name, field, i);
    return g_msg;
}
static void checkSentinels(const char* name) {
    for (int i = 0; i < N; ++i) {
        CHECK(g_tbl[i * 4 + 0] == 0xA0000000u + (uint32_t)i,
              sentinelMsg(name, "w0", i));
        CHECK(g_tbl[i * 4 + 2] == 0xB0000000u + (uint32_t)i,
              sentinelMsg(name, "w2", i));
    }
}
int main() {
    end_roll_init_detail::p_endrolltbl = g_tbl;
    end_roll_init_detail::p_endRollState = g_state;

    // ── 1. exact division ─────────────────────────────────────────────────
    // w1[i] = i+1 -> total = 143*144/2 = 10296. maxFrames = 102960 =
    // 10*total -> w3[i] = (i+1)*10 exactly; cumulative: entry i (0..141)
    // = 10*(i+1)(i+2)/2; entry 142 = 1430 (NOT cumulative-summed).
    {
        int32_t w1[N];
        for (int i = 0; i < N; ++i) w1[i] = i + 1;
        resetTable(w1);
        resetState();
        impl_initEndRoll(102960);
        for (int i = 0; i < N - 1; ++i) {
            const int32_t expect = 10 * (i + 1) * (i + 2) / 2;
            CHECK(w(i) == expect, "A: entry w3");
        }
        CHECK(w(142) == 1430, "A: entry 142 w3 (untouched by cumulative)");
        checkSentinels("A");
        CHECK(g_state[0] == 0, "A: playend");
        CHECK(g_state[1] == 102960, "A: maxfrm");
        CHECK(g_state[2] == 1, "A: playfrm");
    }

    // ── 2. truncation toward zero ─────────────────────────────────────────
    // w1 = {3, 5, 0, ...} -> total = 8. maxFrames = 10:
    //   e0 = 30/8 = 3 (3.75 truncated), e1 = 50/8 = 6 (6.25 truncated),
    //   e_i (i>=2) = 0. Cumulative: e1 = 9, e2..e141 = 9, e142 = 0.
    {
        int32_t w1[N] = {0};
        w1[0] = 3;
        w1[1] = 5;
        resetTable(w1);
        resetState();
        impl_initEndRoll(10);
        CHECK(w(0) == 3, "B: e0 truncation 30/8");
        CHECK(w(1) == 9, "B: e1 = 3 + 6");
        CHECK(w(2) == 9, "B: e2 = 9 + 0");
        CHECK(w(50) == 9, "B: e50");
        CHECK(w(141) == 9, "B: e141");
        CHECK(w(142) == 0, "B: e142 (0/8, untouched by cumulative)");
        checkSentinels("B");
        CHECK(g_state[0] == 0 && g_state[1] == 10 && g_state[2] == 1,
              "B: state");
    }

    // ── 3. single non-zero weight (tail entries 140..142 in total) ────────
    // w1 = {1000, 0, ...} -> total = 1000. maxFrames = 3333:
    //   e0 = 3333000/1000 = 3333; e_i (1..141) cumulative to 3333;
    //   e142 = 0 (the 0-weight division; NOT cumulative-summed).
    {
        int32_t w1[N] = {0};
        w1[0] = 1000;
        resetTable(w1);
        resetState();
        impl_initEndRoll(3333);
        CHECK(w(0) == 3333, "C: e0");
        CHECK(w(1) == 3333, "C: e1");
        CHECK(w(139) == 3333, "C: e139");
        CHECK(w(140) == 3333, "C: e140");
        CHECK(w(141) == 3333, "C: e141");
        CHECK(w(142) == 0, "C: e142");
        checkSentinels("C");
        CHECK(g_state[1] == 3333, "C: maxfrm");
    }

    // ── 4. negative maxFrames (copy path) ─────────────────────────────────
    // w1[i] = i, maxFrames = -1. Copy: e_i.w3 = i for i = 0..141; entry
    // 142's w3 is the untouched 0xDEADBEEF (the copy loop's bound r3 <
    // 0x589d60 stops at r3 = 0x589d50 = entry 141's copy). Cumulative:
    // e_i (1..141) = i(i+1)/2; e0 = 0; e142 = 0xDEADBEEF.
    {
        int32_t w1[N];
        for (int i = 0; i < N; ++i) w1[i] = i;
        resetTable(w1);
        g_tbl[142 * 4 + 3] = 0xDEADBEEFu;  // distinctive survivor sentinel
        resetState();
        impl_initEndRoll(-1);
        CHECK(w(0) == 0, "D: e0");
        CHECK(w(1) == 1, "D: e1");
        CHECK(w(2) == 3, "D: e2");
        CHECK(w(5) == 15, "D: e5");
        CHECK(w(10) == 55, "D: e10");
        CHECK(w(50) == 1275, "D: e50");
        CHECK(w(100) == 5050, "D: e100");
        CHECK(w(141) == 10011, "D: e141 = 141*142/2");
        CHECK(w(142) == (int32_t)0xDEADBEEFu,
              "D: e142 untouched (copy path stops short)");
        checkSentinels("D");
        CHECK(g_state[0] == 0, "D: playend");
        CHECK(g_state[1] == 0xFFFFFFFFu, "D: maxfrm = -1");
        CHECK(g_state[2] == 1, "D: playfrm");
    }

    // ── 5. total == 0 (SDIV-by-zero guard) ────────────────────────────────
    {
        int32_t w1[N] = {0};
        resetTable(w1);
        resetState();
        impl_initEndRoll(100);
        CHECK(w(0) == 0 && w(70) == 0 && w(141) == 0 && w(142) == 0,
              "E: all w3 zero when total == 0");
        checkSentinels("E");
        CHECK(g_state[1] == 100, "E: maxfrm");
    }

    // ── 6. maxFrames == 0 ─────────────────────────────────────────────────
    {
        int32_t w1[N];
        for (int i = 0; i < N; ++i) w1[i] = 143;
        resetTable(w1);
        resetState();
        impl_initEndRoll(0);
        CHECK(w(0) == 0 && w(142) == 0, "F: all w3 zero (0 * w1 / total)");
        checkSentinels("F");
        CHECK(g_state[1] == 0, "F: maxfrm = 0");
    }

    // ── 7. negative-quotient truncation (toward zero, not floor) ──────────
    // w1 = {-13, 30, 0, ...} -> total = 17 (positive). maxFrames = 10:
    //   e0 = -130/17 = -7 (truncation toward zero; floor would be -8),
    //   e1 = 300/17 = 17 (17.65 truncated), e_i (i>=2) = 0. Cumulative:
    //   e0 stays -7; e1 = -7 + 17 = 10; e2..e141 = 10; e142 = 0.
    {
        int32_t w1[N] = {0};
        w1[0] = -13;
        w1[1] = 30;
        resetTable(w1);
        resetState();
        impl_initEndRoll(10);
        CHECK(w(0) == -7, "G: e0 truncation toward zero");
        CHECK(w(1) == 10, "G: e1 = -7 + 17");
        CHECK(w(2) == 10, "G: e2");
        CHECK(w(141) == 10, "G: e141");
        CHECK(w(142) == 0, "G: e142");
        checkSentinels("G");
        CHECK(g_state[1] == 10, "G: maxfrm");
    }

    // ── 8. 32-bit mul wrap (low word only, like ARM "mul") ────────────────
    // w1 = {0x80000000, 0x40000000, 0, ...} -> total = 0xC0000000
    // = -1073741824 (32-bit wrap of the sum). maxFrames = 3:
    //   num0 = 0x80000000 * 3 = 0x180000000 -> low 32 bits 0x80000000 =
    //         INT_MIN -> e0 = INT_MIN / -1073741824 = 2 (64-bit math would
    //         give -6442450944 / -1073741824 = 6, so this locks the wrap);
    //   num1 = 0x40000000 * 3 = 0xC0000000 = -1073741824 -> e1 = 1;
    //   e_i (i>=2) = 0. Cumulative: e0 = 2; e1 = 3; e2..e141 = 3; e142 = 0.
    {
        int32_t w1[N] = {0};
        w1[0] = 0x80000000;
        w1[1] = 0x40000000;
        resetTable(w1);
        resetState();
        impl_initEndRoll(3);
        CHECK(w(0) == 2, "H: e0 after 32-bit mul wrap");
        CHECK(w(1) == 3, "H: e1 = 2 + 1");
        CHECK(w(141) == 3, "H: e141");
        CHECK(w(142) == 0, "H: e142");
        checkSentinels("H");
    }

    // ── 9. null controls ──────────────────────────────────────────────────
    {
        int32_t w1[N] = {0};
        w1[0] = 7;
        resetTable(w1);
        resetState(0x11111111, 0x22222222, 0x33333333);
        uint32_t savedTbl = g_tbl[0];
        end_roll_init_detail::p_endrolltbl = nullptr;
        impl_initEndRoll(123);
        CHECK(g_state[0] == 0x11111111 && g_state[1] == 0x22222222 &&
                  g_state[2] == 0x33333333,
              "I: null table -> state untouched");
        CHECK(g_tbl[0] == savedTbl, "I: null table -> table untouched");
        end_roll_init_detail::p_endrolltbl = g_tbl;
        end_roll_init_detail::p_endRollState = nullptr;
        impl_initEndRoll(123);
        CHECK(g_tbl[0] == savedTbl, "I: null state -> table untouched");
        end_roll_init_detail::p_endRollState = g_state;
    }

    std::printf("initEndRoll test: %d checks, %d failures\n", checks,
                failures);
    return failures;
}
