// item_system.h - the ENJOY-MODE item runtime of the original (the two-slot consumable items the player picks on
// item_choice / item_choice2 before the run and fires with two pad buttons during it).
//
// Ported from the original ELF (Ghidra and Binary Ninja pseudo-C read side by side; the BN text of these functions is garbled by
// aliasing (`*(datItem + 4)`), so every literal below was checked against the raw Thumb-2 disassembly 0x1c5b50..0x1c5ee0 as well):
//
//   0x1c5b50 funcItemWScore       0x1c5b7c funcItemRescue      0x1c5ba4 funcItemJustTime
//   0x1c5be8 funcItemBrakeUp      0x1c5c30 funcItemSpeedChange 0x1c5c78 setItem
//   0x1c5cc4 initItem             0x1c5d08 getUseItemNow       0x1c5d34 whichUseItemNow
//   0x1c5d78 controlItem          0x1c5ebc endItemJustTime     0x1c5ee0 checkItemWScore
//
// The Enjoy flag is dia_status+0x20 (game_status+0x358, 0x6d3650; GameState::diaStatus20): 1 = Enjoy, 0 = Normal. controlItem and
// endItemJustTime are gated on it; every other function here only reads state the Enjoy flow sets, so a Normal run (flag 0) is
// untouched. The item words live in dia_status (+0x24 index of slot A, +0x28 its remaining count, +0x2c index of slot B, +0x30 its count
// = GameState::itemSlotA / itemSlotACount / itemSlotB / itemSlotBCount); the run state is the 12-word block datItem at 0x6d4240 (zeroed as
// a whole by initItem): +0x04 funcItemSpeedChange's counter (GameState::itemAccelCount), +0x0c funcItemBrakeUp's (itemBrakeCount), +0x14
// funcItemJustTime's (itemJustTime), +0x18 the double-score flag (itemWScore), +0x1c funcItemWScore's counter (itemWCount), and
// useItem[2] at +0x28 / +0x2c (0x6d4268 / 0x6d426c; GameState::useItem): 1 while the item of slot A / B runs.
//
// Included at the very end of native_ports.h (the forward declarations of the entry points there are defined here), like sound/se_voice.h.
#pragma once

#include "game_loop.h"
#include "native_ports.h"

namespace dgf {
namespace item {

// item_kazu (0x425f30, rd.py: 5 5 5 5 5): how many times each item can be used per run. The word BEFORE it (0x425f2c = 0x175) is what
// setItem reads for the index -1 ("no item"); a Normal run keeps -1 / 0 there and never looks at it.
inline constexpr int kItemKazu[5] = {5, 5, 5, 5, 5};
inline constexpr int kItemKazuBefore = 0x175;
inline constexpr int kItemCount = 5;

// The item indices (the funcItem table 0x425f48, function pointers with the Thumb bit set: 1c5c31 1c5be9 1c5ba5 1c5b51 1c5b7d).
enum Kind : int { kSpeedChange = 0, kBrakeUp = 1, kJustTime = 2, kWScore = 3, kRescue = 4 };

// The durations: the counter is incremented and compared with `> limit`, so a timed item answers "finished" on its limit+1-th call.
inline constexpr int kSpeedChangeLimit = 3600;  // 0xe10, cmp.w r3,#3600 at 0x1c5c42
inline constexpr int kBrakeUpLimit = 3600;      // 0xe10, cmp.w r3,#3600 at 0x1c5bfa
inline constexpr int kJustTimeLimit = 1800;     // 0x708, cmp.w r3,#1800 at 0x1c5bb6; endItemJustTime stores the same 0x708 (0x1c5ed8)
inline constexpr int kWScoreLimit = 1800;       // 0x708, cmp.w r0,#1800 at 0x1c5b66
inline constexpr int kRescueLife = 50;          // 0x32, movs r2,#50 at 0x1c5b8c (also the inKiraStar third argument)

// The sound effects: SePlay(0x57) when a slot starts (0x1c5e3a / 0x1c5eac), SePlay(0xc) when its item is over (0x1c5dea / 0x1c5e5e).
inline constexpr int kSeStart = 0x57;
inline constexpr int kSeEnd = 0xc;

// The play-key bits controlItem reads from getPlayKey_just() (0x1c5d9e lsls #31 / 0x1c5da2 lsls #30): bit 0 = slot A, bit 1 = slot B.
inline constexpr int kKeySlotA = 0x1;
inline constexpr int kKeySlotB = 0x2;

// A seam for the unit tests: the SE call (default: the game's SePlay).
struct Hooks {
    void (*sePlay)(int code) = nullptr;
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}
inline void playSe(int code) {
    if (hooks().sePlay) hooks().sePlay(code);
    else SePlay(code);
}

// item_kazu[index] as the original reads it (no bounds check there): the index -1 hits the word before the table.
inline int kazu(int index) {
    if (index >= 0 && index < kItemCount) return kItemKazu[index];
    if (index == -1) return kItemKazuBefore;
    return 0;  // not reachable from the game (the menus store 0..4 or the zeroed words)
}

}  // namespace item

// ── the five funcItem* handlers (the table 0x425f48) ───────────────────────────────────────────────────────────────────────────────
// Each is called once per frame while its slot runs (controlItem) with the slot index (0 = A, 1 = B) and answers 1 when the item is over.

// 0x1c5c30 funcItemSpeedChange(int slot): the speed-up item (item index 0), 3601 frames.
//   counter == 0 (first call): setAcceleUp(1); inKiraStar(slot, 3, -1).
//   ++counter > 0xe10: counter = 0; setAcceleUp(0); outKiraStar(slot); return 1.   else store, return 0.
inline int funcItemSpeedChange(int slot) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    int c = s->itemAccelCount;  // [0x6d4244]
    if (c == 0) {
        setAcceleUp(1);             // 0x1c5c64
        inKiraStar(slot, 3, -1);    // 0x1c5c70
        c = s->itemAccelCount;      // ldr r3,[r4,#4] again (0x1c5c74)
    }
    c += 1;
    if (c > item::kSpeedChangeLimit) {
        s->itemAccelCount = 0;
        setAcceleUp(0);             // 0x1c5c54
        outKiraStar(slot);          // 0x1c5c5a
        return 1;
    }
    s->itemAccelCount = c;
    return 0;
}

// 0x1c5be8 funcItemBrakeUp(int slot): the stronger-brake item (item index 1), 3601 frames. EmergencyBrakeMode (setEmergencyBrake
// 0x1b9114) doubles the brake force in getBrakePower; the star kind is 4.
inline int funcItemBrakeUp(int slot) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    int c = s->itemBrakeCount;  // [0x6d424c]
    if (c == 0) {
        setEmergencyBrake(1);       // 0x1c5c1c
        inKiraStar(slot, 4, -1);    // 0x1c5c28
        c = s->itemBrakeCount;
    }
    c += 1;
    if (c > item::kBrakeUpLimit) {
        s->itemBrakeCount = 0;
        setEmergencyBrake(0);       // 0x1c5c0c
        outKiraStar(slot);          // 0x1c5c12
        return 1;
    }
    s->itemBrakeCount = c;
    return 0;
}

// 0x1c5ba4 funcItemJustTime(int slot): the time-stop item (item index 2), 1801 frames. StopTimeCtl (TimeCtlMode = 1) freezes the game
// clock (TimeCtl 0x2137ec), MoveTimeCtl releases it; the star kind is 2.
inline int funcItemJustTime(int slot) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    int c = s->itemJustTime;  // [0x6d4254]
    if (c == 0) {
        StopTimeCtl();              // 0x1c5bd4
        inKiraStar(slot, 2, -1);    // 0x1c5be0
        c = s->itemJustTime;
    }
    c += 1;
    if (c > item::kJustTimeLimit) {
        s->itemJustTime = 0;
        MoveTimeCtl();              // 0x1c5bc6
        outKiraStar(slot);          // 0x1c5bcc
        return 1;
    }
    s->itemJustTime = c;
    return 0;
}

// 0x1c5b50 funcItemWScore(int): the double-score item (item index 3), 1801 frames: the flag (checkItemWScore) is up from the first call
// to the 1801st (which clears it and answers 1). The first call answers 0 right after raising the flag and starting the counter at 1.
// The handler takes no slot (no star effect: the star of this item is drawn by setBonusScore's inKiraStar when a bonus is doubled).
inline int funcItemWScore(int) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    if (s->itemWCount == 0) {       // ldr r0,[r3,#28]; cbnz
        s->itemWScore = 1;          // str r2,[r3,#24]
        s->itemWCount = 1;          // str r2,[r3,#28]
        return 0;                   // r0 is still the 0 it was loaded as
    }
    const int c = s->itemWCount + 1;
    if (c > item::kWScoreLimit) {
        s->itemWCount = 0;
        s->itemWScore = 0;
        return 1;
    }
    s->itemWCount = c;
    return 0;
}

// 0x1c5b7c funcItemRescue(int slot): the life-recovery item (item index 4). One call: life += 0x32, capped at getMaxLife() (the
// `cmp r3,r0; it ge` keeps the cap on equality too), the star kind 1 with the amount 0x32, answers 1 at once (so the slot starts and ends
// in the same controlItem call: SePlay(0x57) then SePlay(0xc)).
inline int funcItemRescue(int slot) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    int life = s->score.life + item::kRescueLife;        // [getScoreStatus()+0] + 50
    const int maxLife = getMaxLife();
    if (life >= maxLife) life = maxLife;
    s->score.life = life;
    inKiraStar(slot, 1, item::kRescueLife);             // 0x1c5b9c
    return 1;
}

// The table 0x425f48 (funcItem), index = the item index.
using FuncItem = int (*)(int);
inline FuncItem funcItemTable(int index) {
    static const FuncItem t[item::kItemCount] = {&funcItemSpeedChange, &funcItemBrakeUp, &funcItemJustTime, &funcItemWScore, &funcItemRescue};
    return (index >= 0 && index < item::kItemCount) ? t[index] : nullptr;
}

// ── the accessors ───────────────────────────────────────────────────────────────────────────────────────────────────────────────────

// 0x1c5c78 setItem(int slot, int item): the menus' item picks (item_choice / item_choice2) and endMapFunc's refresh.
//   item == -1: both counts are re-read from item_kazu (dia+0x28 = item_kazu[dia+0x24], dia+0x30 = item_kazu[dia+0x2c]);
//   slot != 0: slot B = item, its count = item_kazu[item];   slot == 0: slot A = item, its count = item_kazu[item].
inline void setItem(int slot, int itemIndex) {
    auto* s = nativeGameSession();
    if (!s) return;
    if (itemIndex == -1) {
        const int a = item::kazu(s->itemSlotA);  // both loads happen before either store (0x1c5ca8..0x1c5cbc)
        const int b = item::kazu(s->itemSlotB);
        s->itemSlotACount = a;
        s->itemSlotBCount = b;
        return;
    }
    if (slot != 0) {
        s->itemSlotB = itemIndex;
        s->itemSlotBCount = item::kazu(itemIndex);
    } else {
        s->itemSlotA = itemIndex;
        s->itemSlotACount = item::kazu(itemIndex);
    }
}

// 0x1c5d08 getUseItemNow(int slot): the item index of the slot while it RUNS (useItem[slot] == 1), else -1. No Enjoy-flag gate.
inline int getUseItemNow(int slot) {
    auto* s = nativeGameSession();
    if (!s) return -1;
    const int idx = (slot != 0) ? 1 : 0;
    if (s->useItem[idx] != 1) return -1;
    return idx ? s->itemSlotB : s->itemSlotA;
}

// 0x1c5d34 whichUseItemNow(int itemIndex): which slot runs that item: 1 (slot B, checked last, so it wins), 0 (slot A), -1 (none).
inline int whichUseItemNow(int itemIndex) {
    auto* s = nativeGameSession();
    if (!s) return -1;
    int r = -1;
    if (s->itemSlotA == itemIndex && s->useItem[0] == 1) r = 0;  // adds r0,r0,#-1 on useItem[0]: 0 only when it is 1
    if (s->itemSlotB == itemIndex && s->useItem[1] == 1) r = 1;
    return r;
}

// 0x1c5ee0 checkItemWScore(): the double-score flag (datItem+0x18).
inline int checkItemWScore() {
    auto* s = nativeGameSession();
    return s ? s->itemWScore : 0;
}

// 0x1c5ebc endItemJustTime(): judgePassStationTime / judgePassTime end a running time-stop at the station: the counter jumps to its
// limit, so funcItemJustTime finishes (MoveTimeCtl + outKiraStar) on its next call. Enjoy only.
inline void endItemJustTime() {
    auto* s = nativeGameSession();
    if (!s) return;
    if (s->diaStatus20 == 1 && s->itemJustTime != 0) {
        if (std::getenv("DGF_ITEM_DBG")) std::fprintf(stderr, "[item] endItemJustTime: the time-stop counter %d jumps to its limit\n", s->itemJustTime);
        s->itemJustTime = item::kJustTimeLimit;
    }
}

// 0x1c5cc4 initItem(): the run's item state is thrown away (eventStopLine / eventDeadLine overrun path, gmOverInit, initMapStationStop):
// all twelve words of datItem are zeroed (counters, double-score flag, useItem[]), both slots' HUD status goes to 0, both stars go out.
// It does NOT touch the dia_status counts, the effects (AcceleUp / EmergencyBrakeMode / TimeCtlMode) or the slot indices.
inline void initItem() {
    auto* s = nativeGameSession();
    if (!s) return;
    s->itemAccelCount = 0;   // +0x04
    s->itemBrakeCount = 0;   // +0x0c
    s->itemJustTime = 0;     // +0x14
    s->itemWScore = 0;       // +0x18
    s->itemWCount = 0;       // +0x1c
    s->useItem[0] = 0;       // +0x28
    s->useItem[1] = 0;       // +0x2c
    // (+0x00, +0x08, +0x10, +0x20, +0x24 have no reader in the binary: only the item functions reference 0x6d4240..0x6d426f)
    changeGameItemStatus(0, 0);  // 0x1c5cea
    changeGameItemStatus(1, 0);  // 0x1c5cf2
    outKiraStar(0);              // 0x1c5cf8
    outKiraStar(1);              // 0x1c5cfe (tail call)
}

// 0x1c5d78 controlItem(): called every Run frame by runMapFunc (0x1e940c). Enjoy only (dia_status+0x20 == 1).
//   1. The start: getPlayKey_just() bit 0 tries slot A, else bit 1 tries slot B (an if / else-if: with both keys in one frame only A is
//      considered). A slot starts when it is idle (useItem == 0), its count is > 0 and the OTHER slot is not running the same item
//      (the other slot's item index counts as -1 unless useItem[other] == 1). Start = useItem = 1; changeGameItemStatus(slot, 1);
//      SePlay(0x57); count - 1.
//   2. The run: the item indices are read (A then B) after the start, so an item started in this frame already runs its first
//      funcItem call now. For each running slot (A first) funcItem[index](slot); a 1 ends it: SePlay(0xc); useItem = 0;
//      changeGameItemStatus(slot, 0).
inline void controlItem() {
    auto* s = nativeGameSession();
    if (!s) return;
    if (s->diaStatus20 != 1) return;  // 0x1c5d80
    const int key = getPlayKey_just();  // 0x1c5d9a
    if (key & item::kKeySlotA) {
        const int other = (s->useItem[1] == 1) ? s->itemSlotB : -1;
        if (s->itemSlotA != other && s->useItem[0] == 0 && s->itemSlotACount > 0) {
            s->useItem[0] = 1;
            changeGameItemStatus(0, 1);
            item::playSe(item::kSeStart);
            s->itemSlotACount -= 1;
        }
    } else if (key & item::kKeySlotB) {
        const int other = (s->useItem[0] == 1) ? s->itemSlotA : -1;
        if (s->itemSlotB != other && s->useItem[1] == 0 && s->itemSlotBCount > 0) {
            s->useItem[1] = 1;
            changeGameItemStatus(1, 1);
            item::playSe(item::kSeStart);
            s->itemSlotBCount -= 1;
        }
    }
    const int idxA = s->itemSlotA;  // 0x1c5dac: r3 = dia[0x24], r1 = dia[0x2c]
    const int idxB = s->itemSlotB;
    if (s->useItem[0] != 0) {
        if (FuncItem f = funcItemTable(idxA)) {
            if (f(0) == 1) {
                item::playSe(item::kSeEnd);
                s->useItem[0] = 0;
                changeGameItemStatus(0, 0);
            }
        }
    }
    if (s->useItem[1] != 0) {
        if (FuncItem f = funcItemTable(idxB)) {
            if (f(1) == 1) {
                item::playSe(item::kSeEnd);
                s->useItem[1] = 0;
                changeGameItemStatus(1, 0);
            }
        }
    }
}

}  // namespace dgf
