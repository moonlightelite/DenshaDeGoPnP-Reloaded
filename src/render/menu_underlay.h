// menu_underlay.h - when the legacy menu underlay (writeMenuPackets: a black full-screen quad, the legacy photograph quad at the BgPic fade colour, a 0.25 black
// veil) draws nothing the clear does not already show, so that the three draws are not issued.
//
// The original has no counterpart of the three draws: its menu frames are the clear (glClearColor 0, 0, 0, 0 - the GL recorder of the original and of the
// port record the same clear) and the sprite batch's BgPic records (tools/lane/draw_stream_diff_2d.py over the 47-stop title -> TOP series: 133 port-only
// black records, 0 visible pixels each).  The three are black over the black clear on the screens that draw backdrop-first (the photograph screens and the
// Title) while the legacy BgPic fade colour (bgpicFadeTint, the photograph's tint of the legacy path) is zero; every other case (the navy base of the other
// screens, a non-zero legacy fade colour, StartCheck whose sprite photograph is drawn before them) is left as it was.
#pragma once

namespace dgf {

struct MenuUnderlayInput {
    bool legacy = false;          // DGF_MENU_UNDERLAY_LEGACY=1: always draw (the A/B)
    bool photoScreen = false;     // TopMenu / LineSelect / SubChoose / Options / Museum / Result (the backdrop-first photograph screens)
    bool title = false;           // GameScreen::Title (backdrop-first as well)
    bool titleBgFlow = false;     // the title's BgPic records are the plane's alpha / tint (the base is black on the Title then)
    float fadeTint[3] = {1.0f, 1.0f, 1.0f};   // bgpicFadeTint: the legacy photograph quad's colour
};

inline bool menuBlackUnderlay(const MenuUnderlayInput& in) {
    if (in.legacy) return false;
    if (!(in.photoScreen || in.title)) return false;
    if (!(in.photoScreen || in.titleBgFlow)) return false;   // the Title's base is black only while its BgPic records run (writeMenuPackets: blackBase)
    return in.fadeTint[0] == 0.0f && in.fadeTint[1] == 0.0f && in.fadeTint[2] == 0.0f;
}

}  // namespace dgf
