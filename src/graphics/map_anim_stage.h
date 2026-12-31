// src/graphics/map_anim_stage.h - the stage's MAP_OKI_ANIM_TAG list (the blinking crossing lamps), bound to the byte-exact MapAnimModAll port.
//
// Coverage census 2026-11-12 (local/research/coverage_census_2026-11-12.md). The original keeps one static list of 16-byte MAP_OKI_ANIM_TAG records per line
// (`_MapOkiAnimTable_Tokaido` 0x50f1d8: 2 tags, models 9559 / 9560; `_MapOkiAnimTable_Chuo` 0x556f4c: 11 tags, models 443 .. 457), GetStageMapAnimList 0x1a1050 returns the list of
// the current stage row, MapAnimModAll 0x1ef094 (end of RendMap 0x209784: one call per drawn frame) advances every tag (MapAnimMod 0x1ef050) and trRilRendOki 0x206ff4 draws a
// flagged record (bit 11, `GetStageMapAnimList` hit) as the model entry + GetAnimOkiID(model) * 8 (GetAnimOkiID 0x1ef0f9 = the tag's sequence_index).
// Every shipped tag (tools: ELF dump of both lists) has the same two-state sequence table: {payload -1, limit 30}, {payload n, limit 30}, {-1, -1}: sequence 0 for 31 calls, sequence 1 for
// 31 calls, then the negative limit of the third record wraps to sequence 0 (MapAnimMod: frame_index + 1 > limit advances). The payload word (+0) is never read. The tag state is static
// in the original (it advances only while its list is the current stage's and keeps its value across stage loads): the lists below are keyed by the stage's list pointer.
//
// The port had no binding (native_ports.h GetAnimOkiID read a never-set pointer and returned -1, MapAnimModAll's list seam was null): every flagged model was drawn as its base entry for ever.
#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "map_anim_mod.h"
#include "map_anim_mod_all.h"
#include "../assets/stage_oki_lists.h"
#include "../gamelogic/game_loop.h"
#include "oki_stage_flags.h"

namespace dgf {
namespace mapanimstage {

// The shared sequence table of the shipped tags (ELF 0x5570fc ... and 0x50f220 ...: {-1,30} {n,30} {-1,-1}; the payload n is the authored word MapAnimMod never reads).
inline MapOkiAnimSequence* sequenceTable() {
    static MapOkiAnimSequence t[3] = {{-1, 30}, {0, 30}, {-1, -1}};
    return t;
}

struct TagList {
    std::vector<MAP_OKI_ANIM_TAG> tags;   // the records, terminated by a negative model id
};

// One list per stage list pointer (the original's lists are static data: the state survives a stage reload and is shared by the rows that share the list).
inline TagList& listFor(const int16_t* modelIds) {
    static std::map<const int16_t*, TagList> lists;
    auto it = lists.find(modelIds);
    if (it == lists.end()) {
        TagList L;
        for (const int16_t* m = modelIds; m != nullptr && *m >= 0; ++m) {
            MAP_OKI_ANIM_TAG t;
            t.modelId = *m;
            t.sequenceTable = sequenceTable();
            t.sequenceIndex = 0;   // static initial state of the ELF's records
            t.frameIndex = 0;
            L.tags.push_back(t);
        }
        MAP_OKI_ANIM_TAG end;
        end.modelId = -1;
        end.sequenceTable = nullptr;
        end.sequenceIndex = 0;
        end.frameIndex = 0;
        L.tags.push_back(end);
        it = lists.emplace(modelIds, std::move(L)).first;
    }
    return it->second;
}

// The map-anim model list of the stage row the session plays (GetStageMapAnimList 0x1a1050: the row's +0x20 list), or null.
inline const int16_t* currentModelList() {
    GameState* s = nativeGameSession();
    if (!s) return nullptr;
    const int row = okiStageRow(s->diagramIndex, s->bgMapTimeMode);
    if (row < 0 || row >= kStageDataTableCount) return nullptr;
    return kStageOkiLists[row].mapAnim;
}

// GetStageMapAnimList bound for MapAnimModAll.
inline MAP_OKI_ANIM_TAG* getStageMapAnimList() {
    const int16_t* ids = currentModelList();
    if (ids == nullptr || *ids < 0) return nullptr;
    return listFor(ids).tags.data();
}

// DGF_MAPANIM=0 opts out (default on only after the census proof; see the note).
inline bool enabled() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_MAPANIM");
        return e != nullptr && e[0] == '1' && e[1] == '\0';
    }();
    return on;
}

// DGF_MAPANIM_SIM=1 (default off until the lamp-phase law is proven on the original's registers, see local/research/event_system_2026-11-12.md): advance the tag counters per sim frame.
inline bool simDriven() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_MAPANIM_SIM");
        return e != nullptr && e[0] == '1' && e[1] == '\0';
    }();
    return on;
}
// The original's counter law (Chuo 13 hold of 2026-11-12, tools/lane/lamp_law.py over 38 655 logic ticks, the intro rows (mmm 1) and the live rows (mmm 2), two tags x two list words): the phase
// p = 31 * sequence_index + frame_index advances by exactly +1 per logic tick (one RendMap call with _MapRendFlag set per GameTask frame), mod 62, with no skipped tick. The phase at the first
// frame of the start sequence (departureState.morimoriWait == 1, the timeline's row 0, sys 640) is 28: the counter was 0 at sys 612, 28 flagged ticks earlier (the stage's own pre-start frames). The
// port's pre-start phase is 635 loop frames of its loading display, so the counter is PRESET at that first start-sequence frame instead of counted from the process start: kPreRoll - 1 before the
// frame's step, i.e. p = 28 after it. (Measured for Chuo diagram 13 only, once per process: the lists are static in the original and keep their state across stage loads.)
inline constexpr int kPreRoll = 28;
// DGF_MAPANIM_PRE=<n> (default kPreRoll, debug): the phase p after the first start-sequence frame. The Chuo 13 hold measured 28; the Tokaido 45 ring frames (pictures, local/research/event_system_2026-11-12.md
// section 5) reject 28 there, so the pre-start flagged frame count depends on the stage (or its load) and is not one constant for every line.
inline int preRoll() {
    static const int v = [] {
        const char* e = std::getenv("DGF_MAPANIM_PRE");
        return e != nullptr ? std::atoi(e) : kPreRoll;
    }();
    return v;
}
// One RendMap call of the original (0x209784: `_MapRendFlag == 0` returns at once; MapAnimModAll at its end): called once per sim frame after the frame's event pass. startWait = the start
// sequence's frame counter (departureState.morimoriWait, 0 outside the sequence).
inline void simStep(int startWait = 0) {
    if (!enabled() || !simDriven()) return;
    GameState* s = nativeGameSession();
    if (!s) return;
    static bool preset = false;
    if (!preset && startWait == 1 && s->mapRendFlag != 0) {
        preset = true;
        const int16_t* ids = currentModelList();
        if (ids != nullptr && *ids >= 0) {
            for (MAP_OKI_ANIM_TAG& t : listFor(ids).tags) {
                if (t.modelId < 0) break;
                const int q = ((preRoll() - 1) % 62 + 62) % 62;   // p before the frame's step
                t.sequenceIndex = q / 31;
                t.frameIndex = q % 31;
            }
        }
    }
    if (s->mapRendFlag == 0) return;
    mapanimmodall_detail::g_inSimStep = true;
    MapAnimModAll();
    mapanimmodall_detail::g_inSimStep = false;
}

// Bind GetStageMapAnimList once (the seam of impl_MapAnimModAll); harmless without a list.
inline void bind() {
    static bool done = false;
    if (done) return;
    done = true;
    mapanimmodall_detail::bindGetStageMapAnimList(&getStageMapAnimList);
}

// Trace helper (main.cpp [nat4], DGF_NAT_TRACE): the model id / sequence_index / frame_index of tag k of the current stage list, false when there is no such tag.
inline bool traceTag(int k, int& model, int& seq, int& frame) {
    const int16_t* ids = currentModelList();
    if (ids == nullptr || *ids < 0 || k < 0) return false;
    const TagList& L = listFor(ids);
    if (k >= static_cast<int>(L.tags.size()) || L.tags[k].modelId < 0) return false;
    model = L.tags[k].modelId;
    seq = L.tags[k].sequenceIndex;
    frame = L.tags[k].frameIndex;
    return true;
}

// GetAnimOkiID 0x1ef0f9 on the host list: the tag's sequence_index for the raw model slot `slot`, -1 when the model has no tag.
inline int seqIndexFor(int slot) {
    const int16_t* ids = currentModelList();
    if (ids == nullptr || *ids < 0) return -1;
    for (const MAP_OKI_ANIM_TAG& t : listFor(ids).tags) {
        if (t.modelId < 0) break;
        if (t.modelId == slot) return t.sequenceIndex;
    }
    return -1;
}

// Bound at program start when the feature is on (an inline variable: one initialisation for the whole program).
inline const bool kBound = [] { if (enabled()) { bind(); mapanimmodall_detail::g_simDriven = simDriven(); } return true; }();

}  // namespace mapanimstage
}  // namespace dgf
