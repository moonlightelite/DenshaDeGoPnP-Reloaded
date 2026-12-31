// options.h — Options screen (disp_play) incl. display adjustment + sound
// sliders (clean-room reimplementation of BLOCK_C_MENU.md C1 subproc 1 and
// BLOCK_A_PLATFORM.md's dispAdjust/optiondata field map).
// Spec addresses: disp_play 0x1eff88, dispAdjust 0x1b79b0, soundDispAdjust,
// default_choice 0x1eff08, initOptionData, getBgmVolume 0x201820.
// NEW code written against the spec, not decompiled C.
//
// The options screen edits DGF_OptionData (SavePayload.options):
//   +0x18/+0x1c  screen X/Y display-position offset (dispAdjust) — read at
//                entry into a live copy + a backup (cancel/revert pattern);
//                dispadjustman._16_4_/_24_4_ = live, _20_4_/_28_4_ = backup.
//   +0x20        voice announcements disabled flag (1 = off).
//   +0x24/+0x26/+0x28/+0x2A/+0x2C  BGM / PCM / driver-SFX / SE / mytrain
//                volume cluster, each uint16 on a 0..0x3FFF scale. The UI
//                slider is 0..20 steps (20*819 = 16380 = 0x3FFF-3), giving
//                live BgmSetVolume feedback while moving.
//   +0x48        autosave_enabled (0 = off by default).
// default_choice resets every field via initOptionData() and re-applies the
// PCM volume (PcmChangeVolume) — the returned defaults come from the field
// map: offsets 0, volumes 0x3000 (75%), compat flags 1, brake curve
// 40/100/137/216 at +0x34/+0x38/+0x3C/+0x40, autosave off.

#pragma once
#include "../save/save.h"
#include <algorithm>
#include <cstdint>

namespace dgf {

// ── OptionData defaults (initOptionData, BLOCK_A_PLATFORM.md field map) ──
inline void initOptionDataDefaults(OptionData& opt) {
    opt = OptionData{};
    initOptionDataFields(opt);   // the one initOptionData (0x2017bc): flags 1 (flag_14 too), the volumes, the brake curve
}

// ── Slider mapping: 0..20 UI steps → 0..16380 volume ──
// (20*819 = the documented full-scale constant, one tick shy of 0x3FFF.)
inline int sliderToVolume(int slider) {
    slider = std::clamp(slider, 0, 20);
    return std::min(slider * 819, 0x3FFF);
}
inline int volumeToSlider(int volume) {
    if (volume <= 0) return 0;
    if (volume >= 0x3FFF) return 20;
    return (volume + 409) / 819;   // nearest step
}

// ── Options screen state (disp_play) ──
// Rows walk: display X/Y offsets, voice flag, five volume sliders, autosave.
// Bound for the display-position offset (clean-room: the original clamps
// to the screen-adjust domain; 128 keeps the overlay on a 320-wide screen).
inline constexpr int kDispAdjMax = 128;

// ── Clean-room menu-flow bridge ──
// The app's menu screen owns only a (row, value) pair; these helpers map
// that pair onto the disp_play live copies (single source of truth).
inline int optionRowValue(const OptionsState& s, int row) {
    switch (row) {
        case static_cast<int>(OptionRow::DispX): return s.dispX + kDispAdjMax;
        case static_cast<int>(OptionRow::DispY): return s.dispY + kDispAdjMax;
        case static_cast<int>(OptionRow::Voice): return s.voiceDisabled ? 1 : 0;
        case static_cast<int>(OptionRow::Bgm):   return s.sliderBgm;
        case static_cast<int>(OptionRow::Pcm):   return s.sliderPcm;
        case static_cast<int>(OptionRow::Driver):return s.sliderDriver;
        case static_cast<int>(OptionRow::Se):    return s.sliderSe;
        case static_cast<int>(OptionRow::Mytrain): return s.sliderMytrain;
        case static_cast<int>(OptionRow::Autosave): return s.autosave ? 1 : 0;
        default: return 0;
    }
}

inline void setOptionRowValue(OptionsState& s, int row, int v) {
    switch (row) {
        case static_cast<int>(OptionRow::DispX): s.dispX = v - kDispAdjMax; break;
        case static_cast<int>(OptionRow::DispY): s.dispY = v - kDispAdjMax; break;
        case static_cast<int>(OptionRow::Voice): s.voiceDisabled = v != 0; break;
        case static_cast<int>(OptionRow::Bgm):   s.sliderBgm = std::clamp(v, 0, 20); break;
        case static_cast<int>(OptionRow::Pcm):   s.sliderPcm = std::clamp(v, 0, 20); break;
        case static_cast<int>(OptionRow::Driver):s.sliderDriver = std::clamp(v, 0, 20); break;
        case static_cast<int>(OptionRow::Se):    s.sliderSe = std::clamp(v, 0, 20); break;
        case static_cast<int>(OptionRow::Mytrain): s.sliderMytrain = std::clamp(v, 0, 20); break;
        case static_cast<int>(OptionRow::Autosave): s.autosave = v != 0; break;
        default: break;
    }
    s.dirty = true;
}


// disp_play entry (menu_subprocF[1]): snapshot optiondata into the live
// copies + backups (cancel/revert contract), read rows, arm the preview.
inline void entryOptionsScreen(OptionsState& s, const OptionData& opt) {
    s.active = true;
    s.row = static_cast<int>(OptionRow::DispX);
    s.dispX = s.dispXBk = opt.dispOffsetX;
    s.dispY = s.dispYBk = opt.dispOffsetY;
    s.sliderBgm  = volumeToSlider(opt.bgmVolume);
    s.sliderPcm  = volumeToSlider(opt.pcmAnnounceVolume);
    s.sliderDriver = volumeToSlider(opt.driverSfxVolume);
    s.sliderSe   = volumeToSlider(opt.seVolume);
    s.sliderMytrain = volumeToSlider(opt.mytrainSfxVolume);
    s.voiceDisabled = opt.voiceAnnounceDisabled != 0;
    s.autosave = opt.autosave_enabled != 0;
    s.dirty = false;
    s.previewArmed = true;
}

// One step: left/right adjust the current row (or toggle), up/down move the
// row cursor, cancel reverts the display offsets to the backing copies,
// confirm commits live values into optiondata. Returns true when the screen
// closes (confirm), false while active. Column values are clamped as the
// original does for each row kind.
inline bool stepOptionsScreen(OptionsState& s, OptionData& opt,
                              bool up, bool down, bool left, bool right,
                              bool confirm, bool cancel) {
    if (up) s.row = std::max(0, s.row - 1);
    if (down) s.row = std::min(static_cast<int>(OptionRow::Count) - 1, s.row + 1);

    if (left || right) {
        const int dir = right ? 1 : -1;
        s.dirty = true;
        switch (s.row) {
            case static_cast<int>(OptionRow::DispX):
                s.dispX = std::clamp(s.dispX + dir, -kDispAdjMax, kDispAdjMax);
                break;
            case static_cast<int>(OptionRow::DispY):
                s.dispY = std::clamp(s.dispY + dir, -kDispAdjMax, kDispAdjMax);
                break;
            case static_cast<int>(OptionRow::Voice):
                s.voiceDisabled = !s.voiceDisabled;
                break;
            case static_cast<int>(OptionRow::Autosave):
                s.autosave = !s.autosave;
                break;
            case static_cast<int>(OptionRow::Bgm):
                s.sliderBgm = std::clamp(s.sliderBgm + dir, 0, 20);
                break;
            case static_cast<int>(OptionRow::Pcm):
                s.sliderPcm = std::clamp(s.sliderPcm + dir, 0, 20);
                break;
            case static_cast<int>(OptionRow::Driver):
                s.sliderDriver = std::clamp(s.sliderDriver + dir, 0, 20);
                break;
            case static_cast<int>(OptionRow::Se):
                s.sliderSe = std::clamp(s.sliderSe + dir, 0, 20);
                break;
            case static_cast<int>(OptionRow::Mytrain):
                s.sliderMytrain = std::clamp(s.sliderMytrain + dir, 0, 20);
                break;
            default:
                s.dirty = false;
                break;
        }
    }

    if (cancel) {
        // dispAdjust cancel: revert offsets to the backups; live copies
        // restored, optiondata untouched.
        s.dispX = s.dispXBk;
        s.dispY = s.dispYBk;
        s.dirty = false;
        return false;
    }
    if (confirm) {
        opt.dispOffsetX = s.dispX;
        opt.dispOffsetY = s.dispY;
        opt.voiceAnnounceDisabled = s.voiceDisabled ? 1 : 0;
        opt.bgmVolume = static_cast<uint16_t>(sliderToVolume(s.sliderBgm));
        opt.pcmAnnounceVolume = static_cast<uint16_t>(sliderToVolume(s.sliderPcm));
        opt.driverSfxVolume = static_cast<uint16_t>(sliderToVolume(s.sliderDriver));
        opt.seVolume = static_cast<uint16_t>(sliderToVolume(s.sliderSe));
        opt.mytrainSfxVolume = static_cast<uint16_t>(sliderToVolume(s.sliderMytrain));
        opt.autosave_enabled = s.autosave ? 1 : 0;
        s.active = false;
        return true;
    }
    return false;
}

// default_choice (menu_subprocF[2]): initOptionData + re-apply the PCM
// volume — resets every option field to its documented default.
inline void resetOptionsToDefault(OptionData& opt) {
    initOptionDataDefaults(opt);
}

}  // namespace dgf
