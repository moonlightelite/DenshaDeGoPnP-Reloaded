// title_shadow.h lock tests against the original's per-tick capture (tools/lane/orig_submenu_capture.sh MODE title, stops tt_n / ti_n / cTop_n; RE note section 16):
//   * the decide state runs 61 ticks (tm 9 for the first 60, tm 11 counter 0 on the 61st), tomenu counts 0 .. 83, the queue hook fires once at counter 0x3c,
//   * checkTxmDat first succeeds on the tick whose counter is 63 (kTxmReadyCounter): S3 = counter - 63, done at S3 = 21 (counter 83): 144 ticks after the first decide tick,
//   * a title restarted from the TOP menu idles kTitleReturnLead ticks before its first state-7 step (returning = true).
#include "gamelogic/title_shadow.h"

#include <cstdio>

using namespace dgf::titleshadow;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

static int g_queueCalls = 0;
static int g_queueAtCounter = -1;
static const Shadow* g_sh = nullptr;

int main() {
    // the boot: state 7 for 30 ticks (counter > 30), state 8 until the key
    Shadow sh;
    observe(sh, true);
    g_sh = &sh;
    bgHooks().toMenu = [] { ++g_queueCalls; g_queueAtCounter = g_sh->counter; };
    int steps = 0;
    while (sh.titleman != 8 && steps < 100) { step(sh, false, false, 0, false); ++steps; }
    Check(sh.titleman == 8 && steps == 31, "state 7 -> 8 after 31 steps (counter > 30)");
    for (int i = 0; i < 5; ++i) step(sh, false, false, 0, false);
    Check(sh.titleman == 8, "the push-start wait holds without a key");

    // the key tick: state 8 -> 9; then the decide ticks j = 0 ..
    step(sh, true, false, 0, false);
    Check(sh.titleman == 9, "the Enter key starts the decide state");
    int j = 0;
    int firstTm11 = -1, done = -1;
    int s3One = -1;
    for (; j < 400 && done < 0; ++j) {
        const bool txmReady = sh.titleman == 11 && sh.counter >= kTxmReadyCounter;   // the host's rule (menu packs resident)
        step(sh, false, false, 0, txmReady);
        if (sh.titleman == 11 && firstTm11 < 0) firstTm11 = j;
        if (sh.S3 == 1 && s3One < 0) s3One = j;
        if (sh.done) done = j;
    }
    // j = 0 is the first decide call (the capture's tt_0: tm 9, counter 1)
    Check(firstTm11 == 60, "tm 11 (counter 0) is entered by the 61st decide call (tt_60 in the capture)");
    Check(g_queueCalls == 1 && g_queueAtCounter == 60, "the BgPic hand-over hook fires once, on the tick whose counter is 60");
    Check(s3One == 124, "S3 = 1 after the tick whose counter was 63 (tt_124 in the capture)");
    Check(done == 144, "done on the tick whose counter is 83 (S3 = 21): tt_144 in the capture");
    Check(sh.counter == 83 && sh.S3 == 21, "the counter stops at 83");

    // the TOP Escape's restart: the lead ticks
    Shadow rs;
    observe(rs, true, kTitleReturnLead);
    Check(rs.returning && rs.lead == kTitleReturnLead, "a restart carries the lead");
    for (int i = 0; i < kTitleReturnLead; ++i) {
        step(rs, false, false, 0, false);
        Check(rs.frame == 0 && rs.titleman == 7 && rs.counter == 0, "the lead ticks run nothing of the shadow");
    }
    step(rs, false, false, 0, false);
    Check(rs.frame == 1 && rs.counter == 1 && rs.titleman == 7, "the first state-7 call follows the lead");
    Shadow boot;
    observe(boot, true);
    Check(!boot.returning && boot.lead == 0, "the boot has no lead");

    bgHooks().toMenu = nullptr;
    std::printf("title_shadow_test: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
