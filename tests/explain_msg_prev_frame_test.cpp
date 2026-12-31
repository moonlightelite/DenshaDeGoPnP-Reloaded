// The explain message ticker keeps the previous tick's frame (graphics/explain_msg.h prevFrame): the renderer draws the strips whose draw node key {texture, source x, width} is not reused this tick
// one more time (the original's DALSpriteExecCommand retained nodes: the two edge strips of the scrolling ticker). Checks the bookkeeping: prevFrame == the frame of the previous step, a vanished ticker
// leaves its last frame as prevFrame once, and the keys of the middle strips are constant while the edge strips' keys change every tick.
#include <cstdio>

#include "graphics/explain_msg.h"

struct Sess {
    int explmsg = 0, explmsgX = 0, explmsgY = 0;
    void* explmsgDataBase = nullptr;
};

static int g_fails = 0, g_checks = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
}

int main() {
    using namespace dgf;
    Sess s;
    initExplainMsgState(s, 75);
    enterExplainMsgState(s, 0);              // data row 0: 7 strips of pack 0
    check(menuExplainState().prevFrame.count == 0, "init: no previous frame");
    s.explmsg = 3;                           // scrolling
    s.explmsgY = 0;
    menuExplainState().alpha = 128;
    menuExplainState().textAlpha = 128;
    s.explmsgX = 700;                        // strip 0 scrolls out at the left edge (x 590 - 700 < 10), strips 1 .. 4 are whole, strip 5 enters at the right edge
    stepExplainMsgState(s);                  // tick 1 draws the frame for X = 700
    const ExplainMsgFrame f1 = menuExplainState().frame;
    check(f1.visible && f1.count >= 2, "tick 1: strips visible");
    check(menuExplainState().prevFrame.count == 0, "tick 1: the previous frame was empty");
    stepExplainMsgState(s);                  // tick 2: X advanced by one
    const ExplainMsgFrame f2 = menuExplainState().frame;
    check(menuExplainState().prevFrame.count == f1.count, "tick 2: prevFrame is tick 1's frame");
    check(menuExplainState().prevFrame.strips[0].x == f1.strips[0].x, "tick 2: prevFrame geometry kept");
    // the first (left edge) strip's source x / width change every tick while it scrolls out; the middle strips keep their key
    bool leftKeyChanged = f1.strips[0].sourceX != f2.strips[0].sourceX || f1.strips[0].width != f2.strips[0].width;
    check(leftKeyChanged, "the left edge strip's key changes every tick");
    bool middleStable = true;
    for (int i = 1; i + 1 < f2.count; ++i) {
        const auto& a = f1.strips[i];
        const auto& b = f2.strips[i];
        if (a.glyph != b.glyph || a.sourceX != b.sourceX || a.width != b.width) middleStable = false;
    }
    check(middleStable, "the middle strips keep their key (a reused node: no ghost)");
    // the ticker leaves (cancelExplainMsg -> explmsg 1): the last frame survives one step as prevFrame, then nothing
    s.explmsg = 1;
    stepExplainMsgState(s);
    check(!menuExplainState().frame.visible && menuExplainState().prevFrame.count == f2.count, "vanished ticker: the last frame is the previous frame once");
    stepExplainMsgState(s);
    check(menuExplainState().prevFrame.count == 0, "then nothing");

    // procExplainMsg 0x1ab978 (both decompilers): state 4 = __msgput, THEN alpha -= 8 (< 0 -> 0 and state 1). From alpha 128 the draws run 128 .. 8, 0: the draw at alpha 0 is the LAST one and
    // the update after it ends the state, so the frame carries msgState 4 although the live word is 1 by then. The original's `footer bar` record at alpha 0 comes in pairs on consecutive ticks
    // (a2 lo_ ev 1952 + 1953): the last draw plus one repeat of the box (explain_msg.h boxRepeat); a cancel on an idle ticker (alpha 0) gives the same pair.
    Sess t;
    initExplainMsgState(t, 75);
    enterExplainMsgState(t, 0);
    t.explmsg = 3;
    menuExplainState().alpha = 128;
    menuExplainState().textAlpha = 128;
    t.explmsg = 4;                           // cancelExplainMsg()
    int draws = 0, lastAlpha = -1, ticks = 0;
    bool sawRepeat = false;
    for (; ticks < 40; ++ticks) {
        stepExplainMsgState(t);
        const auto& st = menuExplainState();
        if (st.frame.visible) { ++draws; lastAlpha = st.frame.boxAlpha; check(st.frame.msgState == 4, "fade: every draw is a state-4 draw"); }
        if (st.boxRepeat) { sawRepeat = true; check(!st.frame.visible && lastAlpha == 0, "the repeat tick follows the draw at alpha 0 and draws nothing live"); }
        if (!st.frame.visible && !st.boxRepeat && draws > 0) break;
    }
    check(draws == 17, "alpha 128 .. 8 and 0: seventeen draws");
    check(lastAlpha == 0, "the last draw is the one at box alpha 0");
    check(sawRepeat, "the box repeats once after the draw at alpha 0");
    check(t.explmsg == 1, "the ticker ends in state 1");
    Sess u;                                  // an idle ticker cancelled: state 4 at alpha 0
    initExplainMsgState(u, 75);
    enterExplainMsgState(u, 0);
    u.explmsg = 1;
    menuExplainState().alpha = 0;
    u.explmsg = 4;
    stepExplainMsgState(u);
    check(menuExplainState().frame.visible && menuExplainState().frame.boxAlpha == 0 && menuExplainState().frame.msgState == 4, "idle cancel: one draw at alpha 0");
    stepExplainMsgState(u);
    check(!menuExplainState().frame.visible && menuExplainState().boxRepeat, "idle cancel: the repeat on the next tick");
    stepExplainMsgState(u);
    check(!menuExplainState().frame.visible && !menuExplainState().boxRepeat, "idle cancel: then nothing");
    std::printf("explain_msg_prev_frame_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
