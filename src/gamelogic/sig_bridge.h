// sig_bridge.h - the signal animation bridge of the original: the glue between the ATS signal records (setSigEventPointTop 0x1bc740,
// controlAts 0x1bd220, changeStartSignalGo 0x1bcf28) and the signal heads the scene draws (trRilRendOki 0x206ff4).
//
// The original keeps 64 bridge slots {sigtrig record pointer, animation number} (siganim 0x6f26b4; InitSigAnimData 0x213b68 clears them and aliases
// sigtrig = _MapTrigMdlRinkData, the map.dat entry-7 table of 0x1c-byte records {event type, route, dist, model, x, y, z}):
//   * SetSigAnimData (0x213b88): slot i <- the sigtrig record whose type, route and 100 * dist equal the signal event's (Ghidra and Binary Ninja);
//   * SetSigAnim (0x213c08): the animation number of slot i, when the slot holds a record (native_ports.h SetSigAnim, same storage);
//   * GetSigAnimNo (0x213c20): for a drawn OKI record, the first slot whose record has the record's exact XYZ; its animation number (-1 when 0) when the
//     stage's signal table (GetSigAnimTbl) lists the record's model, else -1.
// trRilRendOki (the oki_render.h port; EMIT_B) then draws the model entry assembleTable[model] + (animNo << 3) in place of the model: the head's lit-lamp
// variant. In the port's token tables (assets/ams_oki.h) that entry is the model token + 8 * animNo of the line's Model.aar.
//
// Storage: GameState::sigAnimSlot[0x80] = 64 pairs {sigtrig token (index + 1; 0 = empty), animation number}. The sigtrig table is the loaded map's.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../assets/map_data.h"
#include "../assets/stage_sig_variants.h"

namespace dgf {
namespace sigbridge {

constexpr int kSlots = 0x40;   // SetSigAnimData 0x213b88 (`0x3f < slot` -> 0), InitSigAnimData 0x213b68 (memset 0x200 bytes = 64 entries of 8)

// sigtrig (0x6f26b0): the loaded map's trigger table, set by initSigAnimData.
inline const std::vector<SigTriggerEntry>*& triggers() {
    static const std::vector<SigTriggerEntry>* t = nullptr;
    return t;
}

// InitSigAnimData 0x213b68: sigtrig = the map's table, memset(siganim, 0, 0x200). `slots` = GameState::sigAnimSlot (0x80 ints).
inline void initSigAnimData(int* slots, const std::vector<SigTriggerEntry>* trig) {
    triggers() = trig;
    if (slots) std::memset(slots, 0, sizeof(int) * 2 * kSlots);
}

// SetSigAnimData 0x213b88: slot <- the sigtrig record matching the event (type == EVENT_TAG.type, route == the source RAIL_TRIG's routeID,
// (int)(dist * 100) equal); the scan stops at the record whose type is -1. Returns 1 on a match, else 0.
inline int setSigAnimData(int* slots, int slot, int eventType, int routeId, float routeDist) {
    const std::vector<SigTriggerEntry>* t = triggers();
    if (!slots || slot > kSlots - 1 || !t) return 0;
    const int target = static_cast<int>(routeDist * 100.0f);
    for (size_t i = 0; i < t->size(); ++i) {
        const SigTriggerEntry& e = (*t)[i];
        if (e.eventType == -1) break;
        if (e.eventType == eventType && e.routeId == routeId && static_cast<int>(e.routeDistance * 100.0f) == target) {
            slots[slot * 2] = static_cast<int>(i) + 1;
            return 1;
        }
    }
    return 0;
}

// SetSigAnim 0x213c08 (the same storage as native_ports.h SetSigAnim): the animation number of a slot that holds a record.
inline void setSigAnim(int* slots, int slot, int animNo) {
    if (slots && slot < kSlots && slots[slot * 2] != 0) slots[slot * 2 + 1] = animNo;
}

// DGF_SIG_ANIM_FORCE=N (A/B and test aid, default off): every signal head that has a sigtrig record draws its variant N (0 = the base model), as if
// the bridge slots held N; the ATS side that fills the slots (setSigEventPointTop) is not needed to look at a variant.
inline int forcedAnimNo() {
    static const int v = [] {
        const char* e = std::getenv("DGF_SIG_ANIM_FORCE");
        return e ? std::atoi(e) : -1;
    }();
    return v;
}

// GetSigAnimNo 0x213c20: `stageSig` = the stage row's GetSigAnimTbl model list (kOkiLists sigAnim, -1 terminated; nullptr = no table -> -1).
// Returns the animation number of the first slot whose sigtrig record sits exactly at (x, y, z), -1 when that number is 0 or the record's model is not
// in the stage list, and -1 when no slot matches.
inline int getSigAnimNo(const int* slots, const int16_t* stageSig, float x, float y, float z) {
    const std::vector<SigTriggerEntry>* t = triggers();
    if (!t || !stageSig) return -1;
    const auto listed = [&](int model) {
        for (const int16_t* m = stageSig; *m != -1; ++m)
            if (*m == model) return true;
        return false;
    };
    const int force = forcedAnimNo();
    if (force >= 0) {
        for (const SigTriggerEntry& e : *t) {
            if (e.eventType == -1) break;
            if (e.triggerPosX == x && e.triggerPosY == y && e.triggerPosZ == z && listed(e.modelId)) return force == 0 ? -1 : force;
        }
        return -1;
    }
    if (!slots) return -1;
    for (int i = 0; i < kSlots; ++i) {
        const int tok = slots[i * 2];
        if (tok <= 0 || static_cast<size_t>(tok) > t->size()) continue;
        const SigTriggerEntry& e = (*t)[static_cast<size_t>(tok) - 1];
        if (e.triggerPosX != x || e.triggerPosY != y || e.triggerPosZ != z) continue;
        const int animNo = slots[i * 2 + 1];
        if (animNo == 0) return -1;
        return listed(e.modelId) ? animNo : -1;
    }
    return -1;
}

// The number of lit-lamp variants of the signal head with raw oki model slot `rawModel` on stage row `stageRow` (the GetSigAnimTbl record's non-zero
// halfwords; 0 = not a signal head of that row).
inline int variantCount(int stageRow, int rawModel) {
    if (stageRow < 0 || stageRow >= 14 || !kStageSigVariants[stageRow]) return 0;
    for (const SigVariantRec* r = kStageSigVariants[stageRow]; r->model >= 0; ++r)
        if (r->model == rawModel) return r->count;
    return 0;
}

// Does the sigtrig table hold a record at exactly (x, y, z)? (GetSigAnimNo's match criterion: a head without one never animates.)
inline bool hasTriggerAt(float x, float y, float z) {
    const std::vector<SigTriggerEntry>* t = triggers();
    if (!t) return false;
    for (const SigTriggerEntry& e : *t) {
        if (e.eventType == -1) break;
        if (e.triggerPosX == x && e.triggerPosY == y && e.triggerPosZ == z) return true;
    }
    return false;
}

// Which variant object of a signal head placement is drawn: trRilRendOki draws the model entry + animNo * 8 for an animNo >= 0 (the base model for -1
// and 0, since GetSigAnimNo returns -1 for a zero number). `objectAnimK` is the variant a built object carries (-1 = the base model, k >= 1 = animNo k).
inline bool variantVisible(int objectAnimK, int animNo) {
    const int wanted = animNo > 0 ? animNo : 0;
    return (objectAnimK > 0 ? objectAnimK : 0) == wanted;
}

}  // namespace sigbridge
}  // namespace dgf
