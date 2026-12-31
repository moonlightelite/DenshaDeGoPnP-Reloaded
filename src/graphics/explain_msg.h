#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace dgf {
// Ghidra + Binary Ninja: init/entry/procExplainMsg and __msgput,
// 0x1ab804/0x1ab92c/0x1ab978/0x1ab694. Table bytes at 0x567f30.
struct ExplainMsgData { int pack, first, last, count; };
inline constexpr ExplainMsgData explainMsgData[] = {
    {0,0x4c,0x52,7}, {0,0x56,0x5a,5}, {0,0x60,0x68,9},
    {0,0x6a,0x70,7}, {0,0x74,0x78,5}, {0,0x7e,0x86,9},
    {0,0x88,0x8b,4}, {0,0x92,0x96,5}, {0,0x9c,0xa1,6},
    {0,0xa6,0xab,6}, {0,0xb0,0xb4,5}, {0,0xba,0xbe,5},
    {0,0xc4,0xc6,3}, {0,0xce,0xd2,5}, {0,0xd8,0xde,7}
};
struct ExplainMsgStrip { int pack, glyph, x, sourceX, width; };
struct ExplainMsgFrame {
    bool visible = false;
    int depth = 0, boxAlpha = 0, textAlpha = 0, count = 0;
    int msgState = 0;   // explmsg (0x6ce548) at the draw: 2 fade in, 3 scroll, 4 fade out. The update that follows may leave 4 for 1 (the draw at alpha 0 is the last one), so a host gate that asks "is the ticker leaving" must read this, not the live word
    std::array<ExplainMsgStrip, 9> strips{};
};
struct ExplainMsgState {
    int depth = 0;      // 0x6ce54c
    int alpha = 0;      // 0x6ce550
    int textAlpha = 0;  // 0x6ce554
    ExplainMsgFrame frame{}; // draw-before-update snapshot for packet replay
    bool boxRepeatNext = false;    // this tick's draw was state 4 at alpha 0 (procExplainMsg's last draw): the box record shows once more on the next tick (see boxRepeat)
    bool boxRepeat = false;        // this tick draws that repeat (the tick after a state-4 draw at alpha 0, when nothing else queued a box)
    int boxRepeatDepth = 0;
    ExplainMsgFrame prevFrame{};   // the previous tick's frame: the strips whose draw node (key {texture, source x, width}) is not reused this tick are drawn once more (DALSpriteExecCommand's retained nodes)
};
inline ExplainMsgState& menuExplainState() { static ExplainMsgState st; return st; }

template<class Session> void initExplainMsgState(Session& s, int depth) {
    menuExplainState().depth = depth;
    menuExplainState().frame = {};
    menuExplainState().prevFrame = {};
    s.explmsgDataBase = const_cast<ExplainMsgData*>(&explainMsgData[1]);
    s.explmsg = 1;
}
template<class Session> void enterExplainMsgState(Session& s, int index) {
    // Original callers use 0..14; reject invalid host inputs safely.
    if (index < 0 || index >= 15) return;
    s.explmsg = 2;
    s.explmsgX = 580;
    s.explmsgY = 120; // pause counter, NOT a screen Y coordinate
    s.explmsgDataBase = const_cast<ExplainMsgData*>(&explainMsgData[index]);
    menuExplainState().textAlpha = 0;
}
template<class Session> void drawExplainMsgState(const Session& s) {
    auto& st = menuExplainState();
    auto& frame = st.frame;
    frame = {};
    if (!s.explmsgDataBase) return;
    const auto& data = *static_cast<const ExplainMsgData*>(s.explmsgDataBase);
    frame.visible = true;
    frame.msgState = s.explmsg;
    frame.depth = st.depth;
    frame.boxAlpha = st.alpha * 96 / 128;
    frame.textAlpha = st.alpha * st.textAlpha / 128;
    for (int i = 0; i < data.count && i < 9; ++i) {
        int x = 590 + i * 128 - s.explmsgX;
        int width = data.pack == 0 && data.first + i == 0x5a ? 48 : 128;
        if (x >= 590) continue;
        const int sourceX = std::max(0, 10 - x);
        if (sourceX >= width) continue;
        width = std::min(width - sourceX, 590 - std::max(x, 10));
        frame.strips[frame.count++] = {data.pack, data.first + i,
                                      std::max(x, 10), sourceX, width};
    }
}
template<class Session> void stepExplainMsgState(Session& s) {
    auto& st = menuExplainState();
    st.prevFrame = st.frame;
    st.frame = {};
    // The box of the ticker's last draw (state 4, alpha 0) is on screen for one tick more than procExplainMsg's code draws it: every `footer bar` record at alpha 0.000 of the original's holds comes in
    // PAIRS on consecutive ticks (the TOP -> list hand-over's natural end of the fade: orig a2 lo_ ev 1952 + 1953; a ticker that was idle at the cancel: the draw at alpha 0 and the same record again,
    // a2 ln_ 2405 + 2406, rs_ 3564 + 3565, tc_ 1626 ...: about 25 `orig-only footer bar` records), while the strips (retained sprite nodes) only ghost their previous key (ghosts: gl_renderer.h
    // topMenuFooterDraws). Mechanism not decoded (procExplainMsg 0x1ab978 has no second draw, Ghidra + Binary Ninja): the fast box queue (entryFastBox1) keeps its last entry for the next frame when
    // no new one is queued. DGF_FOOTER_BOX_REPEAT=0 draws the box once.
    static const bool repeatOff = std::getenv("DGF_FOOTER_BOX_REPEAT") && std::getenv("DGF_FOOTER_BOX_REPEAT")[0] == '0';
    st.boxRepeat = st.boxRepeatNext && !repeatOff;
    st.boxRepeatNext = false;
    if (s.explmsg < 2 || s.explmsg > 4) return;
    drawExplainMsgState(s);
    if (s.explmsg == 4 && st.alpha == 0 && st.frame.visible) { st.boxRepeatNext = true; st.boxRepeatDepth = st.frame.depth; }
    if (s.explmsg == 2) {
        st.alpha += 8;
        if (st.alpha > 128) { st.alpha = 128; s.explmsg = 3; }
    } else if (s.explmsg == 4) {
        st.alpha -= 8;
        if (st.alpha < 0) { st.alpha = 0; s.explmsg = 1; }
    } else {
        st.textAlpha = std::min(128, st.textAlpha + 8);
        if (s.explmsgY != 0) { --s.explmsgY; return; }
        ++s.explmsgX;
        const auto* data = static_cast<const ExplainMsgData*>(s.explmsgDataBase);
        if (data && s.explmsgX > data->count * 128 + 579) {
            s.explmsgX = 0;
            st.textAlpha = 0;
        }
    }
}
} // namespace dgf
