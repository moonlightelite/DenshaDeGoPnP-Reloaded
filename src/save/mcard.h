// mcard.h — Memory-card save/load (clean-room reimplementation of BLOCK_A
// PLATFORM.md A5: the McmSave* wizard, checkMCard* family, save/load data).
// Spec addresses: AEGetSaveRegistry 0x225504, getSaveData 0x209f9c, putSaveData
// 0x209fec, saveGameData 0x1ad604, loadGameData, McmSaveAsk 0x1ada34,
// McmSaveDir 0x1adda0, McmSaveIcon 0x1add0c, McmSave 0x1adcc4,
// getMCardStatus 0x1ad3f8, checkMCardExist 0x1ad430, checkMCard 0x1ad450,
// checkMCardDir 0x1ad480.
// NEW code written against the spec, not decompiled C.
//
// The original's memory-card hardware check is stubbed in the arcade binary
// itself: checkMCardExist/checkMCard/checkMCardDir are one-frame fake-delay
// state machines that commit hardcoded success statuses to the backing global
// (DAT_006cf44c) — no real card I/O. The McmSave wizard still sequences the
// four steps and saveGameData persists the 0x1b44-byte payload as Base64 in
// SaveReg.xml under the "SaveData" key. This module keeps the same shape:
// status codes and timings per spec, real file I/O to saveGameData/loadGameData
// (path injectable for tests; default the spec path /var/lib/save/SaveReg.xml).

#pragma once
#include "save.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace dgf {

// MCardStatus / CardCheckState / SaveCardState (memory-card state) live in
// core_types.h — see SaveCardState.wiz (McmSave wizard step) there.

inline bool stepCardCheck(CardCheckState& c) {
    if (c.mde == 0) { c.mde = 1; return false; }   // one-frame delay
    if (c.mde == 1) { c.mde = 0; return true; }    // commit (status pre-set)
    return false;
}

// ── Save wizard ──
// stepSaveWizard drives Ask → Dir → Icon → Save. `askYes` is the player's
// answer at the Ask step (the original: declining leaves status Removed and
// aborts; accepting proceeds). Returns true when the wizard completes.
inline bool stepSaveWizard(SaveCardState& s, bool askYes) {
    s.wizTicks++;
    switch (s.wiz) {
        case SaveCardState::WizStep::None:
            s.wiz = SaveCardState::WizStep::Ask;
            return false;
        case SaveCardState::WizStep::Ask:
            if (!askYes) {
                s.status = MCardStatus::Removed;   // card removed / declined
                s.wiz = SaveCardState::WizStep::None;
                return false;
            }
            s.wiz = SaveCardState::WizStep::Dir;
            return false;
        case SaveCardState::WizStep::Dir:
            // create the save directory if missing (makeMCardDir("/"))
            s.checkDir.reset(); s.checkDir.mde = 3;
            s.wiz = SaveCardState::WizStep::Icon;
            return false;
        case SaveCardState::WizStep::Icon:
            s.wiz = SaveCardState::WizStep::Save;
            return false;
        case SaveCardState::WizStep::Save: {
            // final step: persist
            s.status = MCardStatus::Ok;
            s.wiz = SaveCardState::WizStep::Done;
            return true;
        }
        case SaveCardState::WizStep::Done:
            return true;
    }
    return false;
}

// ── Full wizard entry (McmSaveAsk + steps), convenience for the UI ──
inline void entryMcmSaveAsk(SaveCardState& s) {
    s.wiz = SaveCardState::WizStep::Ask;
    s.wizTicks = 0;
}

// ── getMCardStatus ──
inline MCardStatus getMCardStatus(const SaveCardState& s) {
    return s.status;
}

// ── Serialization: getSaveData/putSaveData (0x209f9c/0x209fec) ──
// getSaveData: builds the 0x1b44 payload from options + continueGs +
// playerData (the SavePayload IS that layout — save.h).
// putSaveData: restores into the same three sections.
inline void stackSaveData(const SavePayload& src, uint8_t out[kSavePayloadSize]) {
    std::memcpy(out, &src, kSavePayloadSize);
}

inline bool checkSaveData(const SavePayload& a, const SavePayload& b) {
    return std::memcmp(&a, &b, kSavePayloadSize) == 0;
}

// ── saveGameData / loadGameData (0x1ad604 / load side) ──
// Real persistence: writes/reads the SaveReg.xml registry file at path.
// The payload is exactly kSavePayloadSize bytes (optiondata 0x4c +
// continueGs 0x36c + playerdata 0x178c), Base64-wrapped per save.h.
// Returns the card status the original's saveGameData sets (3 = OK).
inline bool saveGameDataTo(SaveCardState& s, const SavePayload& payload) {
    std::ofstream f(s.savePath, std::ios::trunc);
    if (!f) return false;
    f << encodeSaveReg(payload);
    f.close();
    s.status = MCardStatus::Ok;
    return true;
}

inline bool loadGameDataFrom(const SaveCardState& s, SavePayload& out) {
    std::ifstream f(s.savePath, std::ios::binary);
    if (!f) return false;
    std::string xml((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto payload = decodeSaveReg(xml);
    if (payload.size() != kSavePayloadSize) return false;
    std::memcpy(&out, payload.data(), kSavePayloadSize);
    return true;
}

}  // namespace dgf
