// menu_key_pad.h lock tests: the menu key word of the original's pad layer (setGameKey 0x1dbcb8, ttReadPad 0x1a1854, DenTouchJustState 0x1b5f7c).
// A key is held for N frames and the tests count the pulses of the word and their frame positions:
//   * the Evdev route (keyboard / gamepad, the build's route): ONE pulse at the first frame, however long the key is held;
//   * the RawPad route (the original's repeat generator, kept as data): pulses at frame 0, 22, 25, 28, ... (counter limit 0x15, reload -2);
//   * only the direction bits repeat; the decide / cancel bits never do;
//   * the page logic itself (loot_menu.h procLootMenu) moves the chip once per frame in which a bit is set, so the word is the only thing that matters:
//     the same hold fed through the page gives one chip move (Evdev) or the moves at the repeat frames (RawPad).
#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/loot_menu.h"
#include "input/menu_key_pad.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace dgf;
using namespace dgf::menupad;
namespace lm = dgf::lootmenu;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

// The page fixture (as tests/loot_menu_test.cpp): the sprite pools, the head table, the point stations of Yamanote row 1.
static GameState gs;
struct Head { uint16_t pad0, width, height, pad1; uint32_t pad2, pad3; };
static Head heads[0x800];
static int points[5 * 120];
static int player[1 + 78 * 19];
static int names[5 * 100];
static int16_t stars[32];

// Holds `bit` from frame `from` to frame `to` (exclusive) for `frames` frames and returns the frames in which the word has any of `mask`.
static std::vector<int> pulses(MenuKeyPad& pad, uint32_t bit, int from, int to, int frames, uint32_t mask) {
    std::vector<int> out;
    for (int f = 0; f < frames; ++f) {
        const uint32_t level = (f >= from && f < to) ? bit : 0;
        if (pad.tick(level) & mask) out.push_back(f);
    }
    return out;
}

static bool same(const std::vector<int>& a, const std::vector<int>& b) { return a == b; }

int main() {
    // ── 1. constants of the original ───────────────────────────────────────
    Check(kRepeatLimit == 0x15 && kRepeatReload == 2, "ttReadPad constants: counter + 1 > 0x15, reload counter - 2");
    Check(kRepeatFirstTicks == 22 && kRepeatPeriod == 3, "derived: first repeat 22 ticks after the edge, period 3");
    Check(mnkeyWord(0x2020, 0x4000) == 0x6020 && mnkeyWord(0, 0x2000) == 0x2000 && mnkeyWord(0x20, 0x20) == 0x20,
          "setGameKey: direction bits take edge | repeat, the other bits the edge only");

    // ── 2. Evdev route: a hold of 90 frames is ONE pulse ───────────────────
    for (uint32_t bit : {kLeft, kRight, kUp, kDown}) {
        MenuKeyPad pad(Source::Evdev);
        Check(same(pulses(pad, bit, 5, 95, 140, bit), {5}), "evdev: Left / Right / Up / Down held 90 frames = one pulse, at the first frame");
    }
    {
        MenuKeyPad pad(Source::Evdev);
        Check(same(pulses(pad, kDecide, 0, 120, 130, kDecide), {0}), "evdev: decide held 120 frames = one pulse");
    }
    {   // a release and a new press are two pulses
        MenuKeyPad pad(Source::Evdev);
        std::vector<int> out;
        for (int f = 0; f < 40; ++f) {
            const uint32_t level = (f >= 3 && f < 10) || (f >= 12 && f < 30) ? kRight : 0;
            if (pad.tick(level) & kRight) out.push_back(f);
        }
        Check(same(out, {3, 12}), "evdev: press, release, press = pulses at the two key-downs");
    }
    {   // a tap inside one frame (no level) still pulses once through the host's event edge; a held key plus the OS autorepeat events does not repeat
        MenuKeyPad pad(Source::Evdev);
        Check((pad.tick(0, kRight) & kRight) != 0, "evdev: a press and release inside one frame pulses through the event edge");
        Check((pad.tick(0) & kRight) == 0, "evdev: and only once");
    }

    // ── 3. RawPad route: the original's repeat generator ───────────────────
    {
        MenuKeyPad pad(Source::RawPad);
        std::vector<int> want;
        for (int f = 0; f < 90; f += (f == 0 ? kRepeatFirstTicks : kRepeatPeriod)) want.push_back(f);
        Check(!want.empty() && want[0] == 0 && want[1] == 22 && want[2] == 25 && want[3] == 28, "expected list starts 0, 22, 25, 28");
        std::vector<int> got = pulses(pad, kRight, 0, 90, 100, kRight);
        Check(same(got, want), "rawpad: Right held 90 frames = pulses at 0, 22, 25, 28, ... (first delay 22, period 3)");
        Check(got.size() == 1 + (89 - 22) / 3 + 1, "rawpad: number of pulses in 90 frames");
    }
    {   // the counter restarts on a release: a second hold repeats on the same schedule
        MenuKeyPad pad(Source::RawPad);
        std::vector<int> out;
        for (int f = 0; f < 120; ++f) {
            const uint32_t level = (f >= 0 && f < 30) || (f >= 40 && f < 100) ? kLeft : 0;
            if (pad.tick(level) & kLeft) out.push_back(f);
        }
        const std::vector<int> want = {0, 22, 25, 28, 40, 62, 65, 68, 71, 74, 77, 80, 83, 86, 89, 92, 95, 98};
        Check(same(out, want), "rawpad: release restarts the delay (0,22,25,28 | 40,62,65,...)");
    }
    {   // only the direction bits repeat
        MenuKeyPad pad(Source::RawPad);
        Check(same(pulses(pad, kDecide, 0, 90, 100, kDecide), {0}), "rawpad: decide held 90 frames = one pulse");
        MenuKeyPad pad2(Source::RawPad);
        Check(same(pulses(pad2, kCancel, 0, 90, 100, kCancel), {0}), "rawpad: cancel held 90 frames = one pulse");
    }
    {   // the original's quirk (ttReadPad tests the whole old word shifted by the bit): Up (bit 12) rising while Left (bit 15) is held counts from 1
        MenuKeyPad pad(Source::RawPad);
        std::vector<int> up;
        for (int f = 0; f < 60; ++f) {
            const uint32_t level = kLeft | (f >= 10 ? kUp : 0);
            if (pad.tick(level) & kUp) up.push_back(f);
        }
        Check(up.size() >= 3 && up[0] == 10 && up[1] == 10 + (kRepeatFirstTicks - 1) && up[2] == up[1] + kRepeatPeriod,
              "rawpad: a bit rising while a higher bit is held fires one tick earlier (+21)");
    }

    // ── 4. through the route-select page: the chip moves once per frame in which the word has the bit ──
    {
        for (int i = 0; i < 0x800; ++i) heads[i] = Head{0, 40, 16, 0, 0, 0};
        auto& h = lm::hooks();
        h.usHead = [](int id) -> void* { return id >= 0 && id < 0x800 ? &heads[id] : nullptr; };
        h.sePlay = [](int) {};
        h.inTitPut = [](int) {};
        h.entryExplainMsg = [](int) {};
        h.cancelExplainMsg = [] {};
        h.modelInit = [](int) {};
        h.modelReenter = [] {};
        h.modelExit = [](bool) {};
        h.modelBusy = [] { return false; };
        for (int i = 0; i < 32; ++i) stars[i] = static_cast<int16_t>(i % 5 + 1);
        std::memset(points, 0, sizeof(points));
        points[1 * 6 + 0] = 4; points[1 * 6 + 1] = 301; points[1 * 6 + 2] = 302; points[1 * 6 + 3] = 303; points[1 * 6 + 4] = 304;   // 3 legs + the whole route
        for (int i = 0; i < 100; ++i) names[i] = 700 + i;
        auto holdRight = [](Source src, int frames, std::vector<int>& moves) {
            std::memset(&gs, 0, sizeof(gs));                 // fresh sprite pools for every page (as tests/loot_menu_test.cpp)
            nativeGameSession() = &gs;
            initSprPool(0x400);
            initSprAttach(0x40, 0x40);
            initSprMove(0x80);
            initSprShade(0x40);
            lm::Env& e = lm::env();
            e = lm::Env{};
            e.menuType = 0xb;
            e.menuSel = 1;
            e.trainNo = 0;
            e.pointStation = points;
            e.entryName = names;
            e.player = player;
            e.starCount = stars;
            lm::state() = lm::State{};
            lm::setTrainStates(names, 0, 1);
            lm::inLootMenu();
            for (int g = 0; g < 60 && lm::state().st != 3; ++g) { e.menuKey = 0; lm::procLootMenu(); }
            MenuKeyPad pad(src);
            int last = lm::state().chip;
            for (int f = 0; f < frames; ++f) {
                e.menuKey = static_cast<int>(pad.tick(kRight) & kRight);   // Right held for the whole run
                lm::procLootMenu();
                if (lm::state().chip != last) { moves.push_back(f); last = lm::state().chip; }
            }
        };
        std::memset(player, 0, sizeof(player));
        std::vector<int> evdev, raw;
        holdRight(Source::Evdev, 90, evdev);
        holdRight(Source::RawPad, 90, raw);
        Check(lm::state().cmax == 3, "page: three legs + the whole route = cmax 3");
        Check(same(evdev, {0}), "page, evdev: Right held 90 frames moves the chip once (frame 0)");
        Check(same(raw, {0, 22, 25}), "page, rawpad: the chip moves at the repeat frames 0, 22, 25 and stops at the last chip");
    }

    std::printf("menu_key_pad_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
