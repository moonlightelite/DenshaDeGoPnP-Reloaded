// record_ghost.h - the second copy of a pool record that the original's frames show in the ticks in which the code changes the record.
//
// Measured, not decompiled: options0 / mg_tt frames of the Default dialog (dlgIn, dlgEsc, dlgNo, dlgYes, dlgL, dlgR) and of the Options title labels
// (the labels' replay when the list re-opens) show every sprite twice in a tick in which the tick's code changed its colour words (+0x30 .. +0x4f) or
// its scale words (+0x5c, +0x60): once with the record after the change and once with the record as it was before the change; a tick without a
// change draws it once. A rotation-only change (+0x64: the dialog's ring while it closes) draws one copy: the ring's tilt matches the current record.
// The pool dumps of mg_tt (POOL lines at every stop) show no second record for it (the pool count is the same before, during and after the changes) and no
// shade clone (SHADE records of the dialog: none), so the second copy is made on the draw side of the original. The position words do not count (procSprAttach /
// procSprMove rewrite them every tick; the dialog and the labels do not move). A scale word of 0 is drawn unscaled (the phase-0 tick of the labels: the current
// copy and the copy of the tick before are both full width).
//
// The port reproduces the measured frames with a copy of the record in a second pool record, one depth behind (drawn under the sprite).
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "../gamelogic/native_ports.h"
#include "hud_recops.h"

namespace dgf {
namespace recghost {

using hudsp::RU;
using hudsp::WU;

constexpr uint32_t kCorner[4] = {0x30, 0x38, 0x40, 0x48};

struct Ghost {
    uint8_t snap[0x78] = {};    // the record before the tick's changes
    void* rec = nullptr;        // the pool record that carries the copy (allocated on the first change, kept at alpha 0 in the other ticks)
    bool have = false;          // the sprite was already in the pool at the last tick's end (the tick that builds it is not a change)
    bool changed = false;       // the tick changed the record
};

// The record copy is OPT-IN since 2026-11-14 (DGF_RECORD_GHOST=1 restores it): the retained-node ghost of graphics/sprite_batch.h (a node whose draw key {screen, texture, crop, scale} changed is drawn once
// more with its last flush, default ON) already makes the original's second record of every sprite whose scale / crop changes each tick, and stacked with this copy it made a THIRD, older one: hold mcr
// (the priced rows' dialogs, the same circle menu): the pulse sprite 256x14 had 3 records at alpha 0.816 / 0.847 / 0.878 where the original has 2 (0.847 / 0.878), qi_ +14, the open animation's panels
// 344x167 +30, texts 256x15 / 208x12 (alpha-only change: the original has one record) +16 / +56, the decide circle 96x96 +26 per decide; b2 o0x_ ev 1388 .. 1414: the title labels' replay w(t - 2), w(t - 1), w(t)
// against the original's w(t - 1), w(t). With the copy off qi_ / qk_ / ql_ keep their 545 / 269 / 156 exact records and lose the surplus.
inline bool off() {
    static const bool v = std::getenv("DGF_RECORD_GHOST") == nullptr || std::getenv("DGF_GHOST_OFF") != nullptr || std::getenv("DGF_DIALOG_GHOST_OFF") != nullptr;
    return v;
}

// the sprite is gone or the screen changes: the copy goes with it
inline void release(Ghost& g) {
    if (g.rec) cancelSprite(&g.rec);
    g.rec = nullptr;
    g.have = g.changed = false;
}

// before the tick's changes
inline void begin(Ghost& g, void* spr) {
    if (off() || !spr) return;
    std::memcpy(g.snap, spr, 0x78);
}

// after the tick's changes: show the copy (depth + 1) when the tick changed the record, hide it (alpha 0; the pool record stays allocated) when it did not
inline void end(Ghost& g, void* spr) {
    if (off()) return;
    if (!spr) {
        release(g);
        return;
    }
    const bool fresh = !g.have;
    g.have = true;
    g.changed = !fresh && (std::memcmp(g.snap + 0x30, static_cast<const uint8_t*>(spr) + 0x30, 0x20) != 0 ||
                           std::memcmp(g.snap + 0x5c, static_cast<const uint8_t*>(spr) + 0x5c, 0x8) != 0);
    if (g.changed) {
        if (!g.rec) g.rec = getSpMANAGE();
        if (g.rec) {
            std::memcpy(g.rec, g.snap, 0x78);
            WU(g.rec, 0x08, RU(spr, 0x08) + 1);
        }
    } else if (g.rec) {
        for (int k = 0; k < 4; ++k) WU(g.rec, kCorner[k], RU(g.rec, kCorner[k]) & 0x00ffffffu);
    }
}

}  // namespace recghost
}  // namespace dgf
