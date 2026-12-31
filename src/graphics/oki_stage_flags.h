// oki_stage_flags.h - the per-record OKI_TAG pass of GameMappingDataMap (0x1eeabc, tail loop at
// 0x1eee84..0x1eef04), applied to the clean room's placement list.
//
// The original walks the whole OkiTable once per area load. For every record it takes the RAW model slot
// u = modelIndex & 0x7fff (the OkiModelTable slot, not the remapped catalog id) and tests
// SpecialModel[u] (CheckSpecialModel 0x1ef279: u is in one of the stage lists). A marked record is
//   * DELETED when RilOkiCheckDeleteModel(u) (the stage's delete list: the day row removes the night-only
//     glow plates such as R14_st07hm91s / bl_st07_00006s): modelIndex becomes 0x7fff (0xffff when bit 15,
//     the span terminator, was set), so trRilRendOki skips it (`uVar10 != 0x7fff`), or
//   * kept with distanceScaleClass clamped to 0x1fff and these bits ORed into the record's flag word:
//       0x800  GetStageMapAnimList hit        0x200  GetSigAnimTbl hit (the signal animation id lookup)
//       0x101  RilOkiCheckMoveModel hit       0x1000 RilOkiCheckHumanModel hit
//       0x2000 RilOkiCheckReflectionModel hit 0x4000 RilOkiCheckScrollModel hit
// trRilRendOki (0x206ff4) then tests bit 12 (human: skipped when earlyLatelyCheck() != 0 or ViewType == 4,
// otherwise culled against the human window group HwgpHuman and submitted like any other model: the original
// does NOT billboard it - the crowd blocks such as bl_hu_st07_00 carry per-person quads authored at their own
// angles). The stage lists come from the ELF (tools/extract_oki_lists.py -> assets/stage_oki_lists.h).
//
// The clean room's placement list carries the raw slot as OkiPlacement::rawModelIndex.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include "assets/map_data.h"
#include "assets/stage_oki_lists.h"
#include "gamelogic/stage_data.h"

namespace dgf {

// Membership in a negative-terminated s16 list (RilOkiCheckDeleteModel / Human / Reflection shape).
inline bool okiStageListHas(const int16_t* l, int id) {
    if (!l) return false;
    for (; *l >= 0; ++l)
        if (*l == id) return true;
    return false;
}

// RilOkiCheckMoveModel: (id, moving flag) pairs, -1 terminated; the first match decides (flag != 0).
inline bool okiStageMoveHas(const int16_t* l, int id) {
    if (!l) return false;
    for (; *l != -1; l += 2)
        if (*l == id) return l[1] != 0;
    return false;
}

// The stage row (kStageDataTables index) the original reads at this diagram and time mode:
// readGameDataAddr[mode + 3] of the diagram's DGF_GameData record. -1 when out of range.
inline int okiStageRow(int diagramGlobalIndex, int timeMode) {
    if (diagramGlobalIndex < 0 || diagramGlobalIndex >= kDiagramCountStage) return -1;
    const GameDataRec& gd = kGameDataRecs[kGameDataRoot[diagramGlobalIndex]];
    return stageRowFor(gd, timeMode);
}

constexpr uint32_t kOkiFlagMove = 0x101u;
constexpr uint32_t kOkiFlagSigAnim = 0x200u;
constexpr uint32_t kOkiFlagMapAnim = 0x800u;
constexpr uint32_t kOkiFlagHuman = 0x1000u;
constexpr uint32_t kOkiFlagReflection = 0x2000u;
constexpr uint32_t kOkiFlagScroll = 0x4000u;

// RilOkiCheckFlareModel (0x2091ed): the stage's flare-model list membership.
// trRilRendOki's EMIT_A/EMIT_B walk the same list per record and set the model
// command's blend-mode word (+0x4C) to 1 for these models; DALModelExecCommand
// (0x19be54) turns mode 1 into ALDraw::UseAlpha + draw prio -0x400 and the
// material's packet 0x40 runs ALMaterialImpGLES::SetBlend(1) = FUNC_ADD +
// glBlendFunc(SRC_ALPHA, ONE) — the street-lamp light-cone glow class.
inline bool okiStageFlareHas(int stageRow, int slot) {
    if (stageRow < 0 || stageRow >= kStageDataTableCount) return false;
    return okiStageListHas(kStageOkiLists[stageRow].flare, slot);
}

// The flag bits the original ORs into a record whose raw slot is `slot` (0 when unmarked).
inline uint32_t okiStageSlotFlags(const StageOkiLists& L, int slot) {
    uint32_t f = 0;
    if (okiStageListHas(L.mapAnim, slot)) f |= kOkiFlagMapAnim;
    if (okiStageListHas(L.sigAnim, slot)) f |= kOkiFlagSigAnim;
    if (okiStageMoveHas(L.move, slot)) f |= kOkiFlagMove;
    if (okiStageListHas(L.human, slot)) f |= kOkiFlagHuman;
    if (okiStageListHas(L.refl, slot)) f |= kOkiFlagReflection;
    if (okiStageListHas(L.scroll, slot)) f |= kOkiFlagScroll;
    return f;
}

// earlyLatelyCheck (0x213990): `switch (game_status + 0x33c)` - the status word is the current GLOBAL DIAGRAM index
// (endMapFunc / copyJoinGameData / getNewDiaListNo read the same slot as a diagram id). The early-morning and
// late-night diagrams - Yamanote A02 A03 A08 A10 (2 3 8 10), Chuo B17 (28), Osaka C01 C06 (31 36) - have no
// passengers: trRilRendOki skips every bit-12 (human) record there. (Schedule evidence: A02 departs 04:33, A03 01:15,
// A08 04:26, A10 00:15; the diagrams that keep their crowd run in the daytime, e.g. A01 at 14:31.)
inline bool okiEarlyLately(int diagramGlobalIndex) {
    switch (diagramGlobalIndex) {
        case 2: case 3: case 8: case 10: case 0x1c: case 0x1f: case 0x24: return true;
        default: return false;
    }
}

// Apply the pass to a placement list: delete the stage's delete-list models, set the flag bits on the rest, and
// (hideHumans) drop the human-flagged records the way trRilRendOki's earlyLatelyCheck() branch does. Returns the
// number of removed placements. stageRow < 0 leaves the list untouched.
inline size_t applyStageOkiFlags(std::vector<OkiPlacement>& places, int stageRow, bool hideHumans = false) {
    if (stageRow < 0 || stageRow >= kStageDataTableCount) return 0;
    const StageOkiLists& L = kStageOkiLists[stageRow];
    size_t deleted = 0;
    size_t w = 0;
    for (size_t r = 0; r < places.size(); ++r) {
        OkiPlacement p = places[r];
        const int slot = p.rawModelIndex;
        if (slot >= 0 && okiStageListHas(L.del, slot)) {
            ++deleted;
            continue;
        }
        if (slot >= 0) {
            // Only SpecialModel-marked records enter the original's processing branch (a record whose slot is in
            // none of the lists is skipped untouched: `while (SpecialModel[u] == 0) continue`). A non-deleted
            // marked record always ends up with at least one flag bit, so "marked" == "flags != 0" here.
            const uint32_t f = okiStageSlotFlags(L, slot);
            if (f != 0) {
                p.flags |= f;
                // the +0x16 halfword clamp (raw values above 0x1fff exist: CY21A, CE11A ... carry high bits)
                if (p.distanceScaleClass > 0x1fffu) p.distanceScaleClass = 0x1fffu;
                if (hideHumans && (f & kOkiFlagHuman)) {
                    ++deleted;
                    continue;
                }
            }
        }
        places[w++] = p;
    }
    places.resize(w);
    return deleted;
}

}  // namespace dgf
