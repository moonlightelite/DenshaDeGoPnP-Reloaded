// menu_key_pad.h - the menu navigation keys as the original's pad layer delivers them (docs/ORIGINAL_MENU_NAVIGATION_RE.md section 11).
//
// The menu pages read ONE word, mnkey[p] (0x6d5580 + 4p, getMenuKey 0x1dbbf0), and move once per frame in which a bit is set; none of them
// (MMenu_Main 0x219bb0, procLootMenu 0x1f9214, procChoiceMenu 0x1a9d4c, __exec(_dispadjman) 0x1b72c4 ...) has a repeat counter of its own.  Whether a held
// key repeats is therefore decided by how the pad layer builds that word, once per logic tick (motherTask 0x1ffa18):
//
//   setGameKey 0x1dbcb8:   mnkey = ((edge | repeat) & 0xf000) | (edge & 0xfff)      edge = F[0x34], repeat = F[0x38], F = denkeyF[p] (0x6d1e00)
//
// the four direction bits (0x1000 up, 0x2000 right, 0x4000 down, 0x8000 left) take edge | repeat, every other bit (0x20 decide, 0x40 cancel ...) the edge only.
// (The function has one more clause, not modelled: when F[0x34] has bit 0x40 and denkeyP[p][0x34] has not, the word becomes (word & ~0x40) | 0x20, cancel read
// as decide; it never fires on the evdev route, where P and F take the same ALPad bits.)
//   * Evdev route (the keyboard / gamepad of this build): ALPadImpUnix::ProcessDeviceImpl 0x395078 reads EVIOCGKEY, ReadControl 0x1b633c ORs the level into the pad
//     record, DenTouchJustState 0x1b5f7c turns its rising edges into F[0x34]; F[0x38] is the repeat word of the raw pad record (ttReadPad 0x1a1854), which
//     nothing feeds on this build (rec[0x20] = 0: the record is cleared every tick): the repeat word is 0.  A held key gives ONE pulse.
//   * Raw pad route (the PS2-format receive buffer ttReadPad parses; unreachable for a keyboard): per bit, a counter that restarts at 0 on the edge, counts one
//     per held tick and fires the repeat bit when `counter + 1 > 0x15` (reloaded as counter - 2): the first repeat 22 ticks after the edge tick, then every 3 ticks.
//     (Quirk of the original: the test is on the whole old word shifted by the bit index, `old >> b != 0`, not on the old bit, so a bit that rises while a HIGHER
//     bit is held counts from 1 and fires one tick earlier.)
//
// MenuKeyPad is the host's side of that: tick() takes the keys held this frame (and the key-downs the host saw this frame, which a tap shorter than a frame
// leaves no level for) and returns the mnkey word.  The Evdev route is the default and the one the original's keyboard takes; the RawPad route is the original's
// repeat generator kept as data (kRepeatLimit / kRepeatReload) for a pad that would feed it (DGF_MENU_KEY_REPEAT=1 in the host).
#pragma once

#include <cstdint>

namespace dgf {
namespace menupad {

// setGameKey 0x1dbcb8 / the menu pages: the bits of mnkey.
constexpr uint32_t kDecide = 0x20;      // __MM_menuselready 0x21921c: keyinfo << 0x1a < 0; Return = ALPad X + Enter = 0x20 | 0x800 (the shim's MK_DECIDE 0x820)
constexpr uint32_t kCancel = 0x40;
constexpr uint32_t kUp = 0x1000;
constexpr uint32_t kRight = 0x2000;
constexpr uint32_t kDown = 0x4000;
constexpr uint32_t kLeft = 0x8000;
constexpr uint32_t kDirectionMask = 0xf000;   // the bits that take the repeat word (setGameKey: `& 0xf000`)

// ttReadPad 0x1a1854 second loop (and the USB loops of ReadControl 0x1b633c, same constants): counter + 1 > 0x15 fires, the counter is reloaded as counter - 2.
constexpr int kRepeatLimit = 0x15;
constexpr int kRepeatReload = 2;
// Derived (docs section 11.3): the first repeat fires this many ticks after the edge tick, then every kRepeatPeriod ticks.
constexpr int kRepeatFirstTicks = kRepeatLimit + 1;                       // 22: counter 0 at the edge, kRepeatLimit after kRepeatLimit ticks, fires on the next
constexpr int kRepeatPeriod = kRepeatReload + 1;                          // 3: reloaded to limit - 2 (= 19), 20, 21, fires

// setGameKey 0x1dbcb8: ((F[0x34] | F[0x38]) & 0xf000) | (F[0x34] & 0xfff).
constexpr uint32_t mnkeyWord(uint32_t edge, uint32_t repeat) {
    return ((edge | repeat) & kDirectionMask) | (edge & 0xfff);
}

enum class Source {
    Evdev,     // keyboard / gamepad: edge only (this build's route)
    RawPad,    // ttReadPad's raw pad word: edge + the repeat counters
};

class MenuKeyPad {
public:
    explicit MenuKeyPad(Source s = Source::Evdev) : source_(s) {}

    void setSource(Source s) { source_ = s; }
    Source source() const { return source_; }

    // One logic tick.  level: the mnkey bits of the keys held now; evEdge: the bits whose key-down the host saw during this tick (a press and release inside
    // one frame leaves no level).  Returns the mnkey word of the tick.
    uint32_t tick(uint32_t level, uint32_t evEdge = 0) {
        const uint32_t edge = (level & ~old_) | evEdge;
        uint32_t repeat = 0;
        if (source_ == Source::RawPad) {
            // ttReadPad: per bit b, `new bit set && (old >> b) != 0` counts, anything else restarts at 0; the repeat bits are or-ed into the word.
            for (int b = 0; b < 16; ++b) {
                int c = 0;
                if (((level >> b) & 1u) != 0 && (old_ >> b) != 0) {
                    c = cnt_[b] + 1;
                    if (c > kRepeatLimit) {
                        repeat |= 1u << b;
                        c = cnt_[b] - kRepeatReload;
                    }
                }
                cnt_[b] = c;
            }
        } else {
            for (int b = 0; b < 16; ++b) cnt_[b] = 0;
        }
        old_ = level;
        return mnkeyWord(edge, repeat);
    }

private:
    Source source_;
    uint32_t old_ = 0;       // the level of the previous tick (rec[0x2c])
    int cnt_[16] = {};       // the repeat counters (rec[0x3c + 4 * bit])
};

}  // namespace menupad
}  // namespace dgf
