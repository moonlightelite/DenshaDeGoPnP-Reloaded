// map_anim_stage_test.cpp - graphics/map_anim_stage.h: the stage's MAP_OKI_ANIM_TAG list bound to MapAnimModAll (0x1ef094) and GetAnimOkiID (0x1ef0f9).
//
// Source of the expected values: the ELF's tables (`_MapOkiAnimTable_Tokaido` 0x50f1d8: models 9559 / 9560; `_MapOkiAnimTable_Chuo` 0x556f4c: 443 444 445 446 447 449 450 451 453 456 457),
// every record's sequence table {-1,30} {n,30} {-1,-1}: MapAnimMod advances when frame_index + 1 > limit, i.e. sequence 0 for 31 calls, sequence 1 for 31 calls, then the negative limit of
// the third record wraps to sequence 0 (a period of 62 calls). The coverage census (local/research/coverage_census_2026-11-12.md) found that the port never bound the list: every flagged
// model (the blinking crossing lamps, gate01_a <-> gate02_a on the Tokaido) was drawn as its base entry for ever.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "graphics/map_anim_stage.h"

using namespace dgf;

static int g_failures = 0;
#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if (!(cond)) {                                                   \
            ++g_failures;                                                \
            std::printf("[FAIL] %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        } else {                                                         \
            std::printf("[PASS] %s\n", msg);                             \
        }                                                                \
    } while (0)

int main() {
    GameState st;
    nativeGameSession() = &st;
    mapanimstage::bind();   // what the inline variable does when DGF_MAPANIM=1

    // the stage rows: Tokaido diagram 44 (day) and Chuo diagram 13 carry the lists, Yamanote diagram 1 none
    st.diagramIndex = 44;
    st.bgMapTimeMode = 0;
    const int16_t* tok = mapanimstage::currentModelList();
    CHECK(tok != nullptr && tok[0] == 9559 && tok[1] == 9560 && tok[2] < 0, "Tokaido diagram 44: the list is {9559, 9560}");
    CHECK(mapanimstage::seqIndexFor(9559) == 0 && mapanimstage::seqIndexFor(9560) == 0, "the static tags start in sequence 0");
    CHECK(mapanimstage::seqIndexFor(1234) == -1, "a model without a tag answers -1 (GetAnimOkiID: the base model)");

    // 30 calls: still sequence 0 (frame 30 > 30 is false); the 31st call advances to sequence 1
    for (int i = 0; i < 30; ++i) impl_MapAnimModAll();
    CHECK(mapanimstage::seqIndexFor(9559) == 0, "after 30 MapAnimModAll calls: sequence 0");
    impl_MapAnimModAll();
    CHECK(mapanimstage::seqIndexFor(9559) == 1 && mapanimstage::seqIndexFor(9560) == 1, "the 31st call: sequence 1 (frame_index + 1 > 30)");
    for (int i = 0; i < 30; ++i) impl_MapAnimModAll();
    CHECK(mapanimstage::seqIndexFor(9559) == 1, "calls 32 .. 61: still sequence 1");
    impl_MapAnimModAll();
    CHECK(mapanimstage::seqIndexFor(9559) == 0, "the 62nd call: the third record's negative limit wraps to sequence 0");
    for (int i = 0; i < 31; ++i) impl_MapAnimModAll();
    CHECK(mapanimstage::seqIndexFor(9559) == 1, "the period is 62 calls (call 93: sequence 1 again)");

    // the Chuo list is its own static list: its state does not move with the Tokaido's calls while the Tokaido stage is current
    st.diagramIndex = 13;
    const int16_t* chu = mapanimstage::currentModelList();
    CHECK(chu != nullptr && chu[0] == 443 && chu[10] == 457 && chu[11] < 0, "Chuo diagram 13: the list is 443 .. 457");
    CHECK(mapanimstage::seqIndexFor(443) == 0 && mapanimstage::seqIndexFor(9559) == -1, "the Chuo tags are untouched by the Tokaido's calls");
    st.diagramIndex = 44;
    CHECK(mapanimstage::seqIndexFor(9559) == 1, "returning to the Tokaido stage keeps its tag state (static data in the original)");

    st.diagramIndex = 1;
    CHECK(mapanimstage::currentModelList() == nullptr && mapanimstage::seqIndexFor(9559) == -1, "Yamanote diagram 1: no map-animation list");
    CHECK(mapanimstage::getStageMapAnimList() == nullptr, "GetStageMapAnimList answers null there");

    std::printf("%s\n", g_failures == 0 ? "ALL PASS" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
