// menu_underlay_test - the rule that drops the legacy menu underlay (src/render/menu_underlay.h).
//
// The underlay (black full-screen quad, legacy photograph quad at the BgPic fade colour, 0.25 black veil) is black over the black clear on the screens that
// draw backdrop-first while the legacy fade colour is zero; the original draws none of the three (2D draw-stream diff: 133 port-only black records over the
// title -> TOP series, 0 visible pixels).  Every case where one of the three can change a pixel must keep it.
#include <cstdio>

#include "render/menu_underlay.h"

using dgf::MenuUnderlayInput;
using dgf::menuBlackUnderlay;

static int fails = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++fails;
}

int main() {
    MenuUnderlayInput photo;
    photo.photoScreen = true;
    photo.fadeTint[0] = photo.fadeTint[1] = photo.fadeTint[2] = 0.0f;
    check(menuBlackUnderlay(photo), "a photograph screen with the legacy fade colour at zero: the three draws are dropped");

    MenuUnderlayInput legacy = photo;
    legacy.legacy = true;
    check(!menuBlackUnderlay(legacy), "DGF_MENU_UNDERLAY_LEGACY=1 keeps them");

    MenuUnderlayInput tinted = photo;
    tinted.fadeTint[1] = 0.627f;
    check(!menuBlackUnderlay(tinted), "a non-zero legacy fade colour (the legacy photograph is visible): kept");

    MenuUnderlayInput title;
    title.title = true;
    title.titleBgFlow = true;
    title.fadeTint[0] = title.fadeTint[1] = title.fadeTint[2] = 0.0f;
    check(menuBlackUnderlay(title), "the Title while its BgPic records run (black base): dropped");

    MenuUnderlayInput titleLegacyBase = title;
    titleLegacyBase.titleBgFlow = false;
    check(!menuBlackUnderlay(titleLegacyBase), "the Title without the BgPic flow keeps the navy base: kept");

    MenuUnderlayInput other;   // e.g. StartCheck / SaveLoad / RouteComplete: neither a photograph screen nor the Title
    other.titleBgFlow = true;
    other.fadeTint[0] = other.fadeTint[1] = other.fadeTint[2] = 0.0f;
    check(!menuBlackUnderlay(other), "any other screen: kept even while the title flow lingers");

    std::printf("%s\n", fails ? "FAILED" : "PASS");
    return fails ? 1 : 0;
}
