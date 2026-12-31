// oki_stage_flags_test.cpp - locks graphics/oki_stage_flags.h (GameMappingDataMap's OKI_TAG pass, 0x1eeabc tail loop)
// against the authored stage lists extracted from the ELF (tools/extract_oki_lists.py -> assets/stage_oki_lists.h):
//  - the day row (0) deletes the night-only glow plates (raw slots 9503 R14_st07hm91s, 12924 bl_st07_00006s), the night
//    row (1) keeps them (it carries a flare list instead);
//  - the human list (11527..11549, 11573..) flags the station crowd blocks bl_hu_st07_00..02 (11599..11601) with 0x1000
//    and nothing else near them (smo00 11556 is not a human);
//  - only SpecialModel-marked records enter the branch: an unmarked record keeps its raw distance class (CY21A slot 8444
//    carries high bits 0xE7D8), a marked one is clamped to 0x1fff;
//  - earlyLatelyCheck (0x213990) hides humans on the early-morning / late-night diagrams and only there.
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <vector>
#include "graphics/oki_stage_flags.h"

using namespace dgf;

static int g_checks = 0;
#define CHECK(c)                                                                                    \
    do {                                                                                            \
        ++g_checks;                                                                                 \
        if (!(c)) {                                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                       \
            throw std::runtime_error("check failed");                                               \
        }                                                                                           \
    } while (0)

static OkiPlacement mk(int slot, uint16_t dsc = 100) {
    OkiPlacement p;
    p.rawModelIndex = slot;
    p.distanceScaleClass = dsc;
    return p;
}

static int listLen(const int16_t* l) {
    int n = 0;
    while (l && l[n] >= 0) ++n;
    return n;
}

int main() {
    // Yamanote B rows
    CHECK(okiStageRow(1, 0) == 0);
    CHECK(okiStageRow(1, 1) == 1);
    CHECK(okiStageRow(-1, 0) == -1);
    CHECK(okiStageRow(78, 0) == -1);

    const StageOkiLists& day = kStageOkiLists[0];
    const StageOkiLists& night = kStageOkiLists[1];
    CHECK(day.del != nullptr && listLen(day.del) == 84);
    CHECK(night.del == nullptr && night.flare != nullptr);
    CHECK(okiStageListHas(day.del, 9503) && okiStageListHas(day.del, 12924) && okiStageListHas(day.del, 11570));
    CHECK(!okiStageListHas(day.del, 9491));      // the platform top is never deleted
    CHECK(listLen(day.human) == 140);
    CHECK(okiStageListHas(day.human, 11599) && okiStageListHas(day.human, 11601));
    CHECK(!okiStageListHas(day.human, 11556) && !okiStageListHas(day.human, 11550));
    CHECK(!okiStageMoveHas(day.move, 9491));     // empty move list on the Yamanote rows
    CHECK(day.mapAnim == nullptr && day.sigAnim == nullptr && day.scroll == nullptr && day.refl == nullptr);

    // day row: delete + flag + clamp
    std::vector<OkiPlacement> v = {mk(9503), mk(12924), mk(11599, 0xE005), mk(8444, 0xE7D8), mk(9491), mk(11556)};
    auto a = v;
    CHECK(applyStageOkiFlags(a, 0, false) == 2);
    CHECK(a.size() == 4);
    CHECK(a[0].rawModelIndex == 11599 && a[0].flags == kOkiFlagHuman && a[0].distanceScaleClass == 0x1fff);
    CHECK(a[1].rawModelIndex == 8444 && a[1].flags == 0 && a[1].distanceScaleClass == 0xE7D8);   // unmarked: untouched
    CHECK(a[2].rawModelIndex == 9491 && a[2].flags == 0 && a[2].distanceScaleClass == 100);
    CHECK(a[3].rawModelIndex == 11556 && a[3].flags == 0);

    // night row: no delete list, humans still flagged
    auto n = v;
    CHECK(applyStageOkiFlags(n, 1, false) == 0);
    CHECK(n.size() == 6 && n[2].flags == kOkiFlagHuman && n[0].flags == 0);

    // early-morning / late-night diagrams hide the human records, the daytime A01 does not
    const int hidden[] = {2, 3, 8, 10, 28, 31, 36};
    for (int d = 0; d < 78; ++d) {
        bool want = false;
        for (int h : hidden) want = want || (d == h);
        CHECK(okiEarlyLately(d) == want);
    }
    auto e = v;
    CHECK(applyStageOkiFlags(e, okiStageRow(2, 0), okiEarlyLately(2)) == 3);   // 2 deleted + the crowd block
    CHECK(e.size() == 3);
    auto f = v;
    CHECK(applyStageOkiFlags(f, okiStageRow(1, 0), okiEarlyLately(1)) == 2);
    CHECK(f.size() == 4);

    // out-of-range stage row leaves the list alone
    auto g = v;
    CHECK(applyStageOkiFlags(g, -1, true) == 0 && g.size() == 6);

    // other lines carry their own lists (Chuo day row 4: map-anim + sig-anim + scroll present)
    const StageOkiLists& chuo = kStageOkiLists[4];
    CHECK(chuo.mapAnim != nullptr && chuo.sigAnim != nullptr && chuo.scroll != nullptr && chuo.human != nullptr);
    CHECK(okiStageListHas(chuo.human, 14930));

    std::printf("oki_stage_flags_test: %d checks passed\n", g_checks);
    return 0;
}
