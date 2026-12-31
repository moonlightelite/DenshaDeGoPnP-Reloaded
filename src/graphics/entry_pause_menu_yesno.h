#pragma once
// NOTE (2026-11-05): the game's pause menu is graphics/pause_menu.h. It builds the same sprites as this entry (checked against Binary Ninja and
// Ghidra again, tables from the ELF) on the live sprite pool with void* records; this header stays as the locked uint32 lane port exercised by
// its unit test and is not on the draw path.
// -- entryPauseMenuYesNo (0x1ea739) - the pause "Yes/No" confirmation entry ---
//
// Byte-exact port of the pause-menu Yes/No confirmation dialog (Thumb-2, 224
// instructions, 0x1ea738-0x1eaa06; sibling of entryPauseMenuMain/Sound).
// Decompiled from Ghidra program "dgf" 2026-09-03; the raw disassembly is the
// ground truth (instruction-by-instruction verified).
//
// A menu-table-driven sprite builder. The current menu number lives at
// M[0x6d7988] (the same word the plate/text handle stores are offset from);
// the 0-based index is M[0x6d7988]-1. index > 4 takes a fixed fallback
// (y=0x1c3, plate/text texId index = 0); otherwise the fields come from the
// menu table at 0x42c378 + index*4: y = +0x50, plate texId index = +0x20,
// text texId index = +0x38. Each texId is a nested lookup:
//   texId = M[0x42c378 + index2*4 + 0x68].
//
// Decode facts (disassembly-verified):
//  - Cancel loop: 50 slots, M[0x6d79b4]..M[0x6d7a78] step 4 (pauseSpm base
//    0x6d79b0 = M[0x1eaa10]). cancelSprite(0x1b15cc) only when slot != 0.
//  - Menu number 0x6d7988 (r8). index = M[0x6d7988]-1; bhi.w (index > 4)
//    jumps the fallback (0x1ea9f2): r3=0x1c3 (y), r2=r5=0 (texId idxs),
//    r6=0x1b9 (y-10), then falls through at 0x1ea77e.
//  - Menu table 0x42c378 (r4). y = M[base+0x50], plateIdx = M[base+0x20],
//    textIdx = M[base+0x38]; texId = M[0x42c378 + idx*4 + 0x68].
//  - Pos struct 0x6057c8 (= 0x605798 + 0x30, the entrySprite 3rd arg for
//    EVERY sprite here); x at +8, y at +0xc.
//      plate: x = y,        y = 0x78.
//      text : x = y - 10,   y = 0x9e.
//      loop : x = y-0x28-10*i, y = 0x110+0x26*i.
//  - Handle base 0x6d7988 (r8): plate h1 -> +0x2c, text h2 -> +0x30 (the
//    menu-number word is the base at +0; the handle stores overlap it).
//  - Loop: 2 iterations, r11 in {0,4}. texId = M[0x42c3e0 + r11 + 0x14]
//    (loop texId table 0x42c3e0 = M[0x1eaa14]). Label painted 0x769047,
//    value 0xc4ff (+0x08 = 0x28). Loop handle stores go to the pauseSpm base
//    (0x6d79b0) at +r11+0x0c (label) / +r11+0x28 (value), NOT the pos struct.
//  - Loop colour M64[0x1eaa08] = (0x00769047, 0).
//  - Every handle gets +0x54 = +0x20; only the loop value h2 gets +0x08 = 0x28.
//
// Seams (the production host binds the real targets; the lock test binds
// fixtures): cancelSprite / getTxmDatHead / entrySprite (callees) + the global
// slot pointers (menuNum+handleBase / menuTbl / pos / gamespman / pauseSpm /
// loop texId table).

#include <cstdint>

namespace dgf {

namespace pause_menu_yesno_detail {

// -- The callee seams (the original 0x addresses) ---------------------------
// cancelSprite(0x1b15cc): frees one pause-sprite slot.
inline void (*cancelSprite)(void* slot) = nullptr;
// getTxmDatHead(0x213ffc): resolves a texture id to a txm data head.
inline void* (*getTxmDatHead)(void* gamespman, int texId) = nullptr;
// entrySprite(0x1b1724): creates a sprite; returns the handle (a 32-bit record
// base). The 3rd arg is the pos struct (x at +8, y at +0xc).
inline uint32_t* (*entrySprite)(int win, void* txd, uint32_t* pos) = nullptr;

// -- Global slot pointers (the original fixed addresses) --------------------
inline uint32_t* p_menuNum = nullptr;    // 0x6d7988 (menu number + handle base).
inline uint32_t* p_menuTbl = nullptr;    // 0x42c378 (the menu table base).
inline uint32_t* p_pos = nullptr;        // 0x6057c8 (pos struct; x +8, y +0xc).
inline void** p_gamespman = nullptr;     // 0x6d4b94 (the gamespman holder).
inline uint32_t* p_pauseSpm = nullptr;   // 0x6d79b0 (cancel loop + loop handle stores).
inline uint32_t* p_loopTexTbl = nullptr; // 0x42c3e0 (loop texId table; +r11+0x14).

inline void bindCancelSprite(void (*f)(void*)) { cancelSprite = f; }
inline void bindGetTxmDatHead(void* (*f)(void*, int)) { getTxmDatHead = f; }
inline void bindEntrySprite(uint32_t* (*f)(int, void*, uint32_t*)) { entrySprite = f; }

// A 32-bit word at byte offset `off` of a handle/global base.
static inline uint32_t& W(uint32_t* base, int off) { return base[off >> 2]; }

// Paint the 4 low colour words (+0x30/0x38/0x40/0x48) of a handle: the top
// byte of each is kept (& 0xff000000) and the low 24 bits are OR'd with
// `color`; the high 32 siblings are untouched. `copy20` also stores +0x54 =
// +0x20 (every handle in this function does).
static inline void paintLow(uint32_t* h, uint32_t color, bool copy20) {
    const uint32_t mask = 0xff000000u;
    W(h, 0x30) = (W(h, 0x30) & mask) | color;
    W(h, 0x38) = (W(h, 0x38) & mask) | color;
    W(h, 0x40) = (W(h, 0x40) & mask) | color;
    W(h, 0x48) = (W(h, 0x48) & mask) | color;
    if (copy20) W(h, 0x54) = W(h, 0x20);
}

} // namespace pause_menu_yesno_detail

inline void impl_entryPauseMenuYesNo() {
    using namespace pause_menu_yesno_detail;

    // 1. Cancel loop: 50 slots at pauseSpm + 4*i for i = 1..50.
    for (int i = 1; i <= 50; ++i) {
        if (W(p_pauseSpm, i * 4) != 0) cancelSprite(p_pauseSpm + i);
    }

    // 2. Menu number -> (y, plateIdx, textIdx). index > 4 = the fallback.
    const uint32_t index = W(p_menuNum, 0) - 1;
    uint32_t y, plateIdx, textIdx;
    if (index > 4) {
        y = 0x1c3;
        plateIdx = 0;
        textIdx = 0;
    } else {
        uint32_t* menu = p_menuTbl + index; // menu_base = tbl + index*4.
        y = W(menu, 0x50);
        plateIdx = W(menu, 0x20);
        textIdx = W(menu, 0x38);
    }

    // 3. Plate sprite (h1): x = y, y = 0x78; painted 0xc4ff.
    W(p_pos, 8) = y;
    W(p_pos, 0xc) = 0x78;
    void* txd1 = getTxmDatHead(*p_gamespman, (int)W(p_menuTbl + plateIdx, 0x68));
    uint32_t* h1 = entrySprite(0, txd1, p_pos);
    W(p_menuNum, 0x2c) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(h1));
    paintLow(h1, 0xc4ff, true);

    // 4. Text sprite (h2): x = y - 10, y = 0x9e; painted 0xc4ff.
    W(p_pos, 8) = y - 10;
    W(p_pos, 0xc) = 0x9e;
    void* txd2 = getTxmDatHead(*p_gamespman, (int)W(p_menuTbl + textIdx, 0x68));
    uint32_t* h2 = entrySprite(0, txd2, p_pos);
    W(p_menuNum, 0x30) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(h2));
    paintLow(h2, 0xc4ff, true);

    // 5. Loop (2 iterations, r11 = 0, 4): a (label,value) pair each.
    //    pos x = y-0x28-10*i, y = 0x110+0x26*i; label painted 0x769047, value
    //    0xc4ff (+0x08 = 0x28). The label/value HANDLE stores go to the
    //    pauseSpm base (0x6d79b0) at +r11+0x0c / +r11+0x28, not the pos struct.
    uint32_t loopX = y - 0x28;
    uint32_t loopY = 0x110;
    for (int r11 = 0; r11 < 8; r11 += 4) {
        const uint32_t texId = W(p_loopTexTbl, r11 + 0x14);
        W(p_pos, 8) = loopX;
        W(p_pos, 0xc) = loopY;
        // Label sprite (painted with the loop colour 0x769047).
        void* txdL = getTxmDatHead(*p_gamespman, (int)texId);
        uint32_t* h = entrySprite(0, txdL, p_pos);
        W(p_pauseSpm, r11 + 0xc) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(h));
        paintLow(h, 0x769047, true);
        // Value sprite (painted 0xc4ff; +0x08 = 0x28).
        void* txdV = getTxmDatHead(*p_gamespman, (int)texId);
        uint32_t* hv = entrySprite(0, txdV, p_pos);
        W(p_pauseSpm, r11 + 0x28) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hv));
        paintLow(hv, 0xc4ff, true);
        W(hv, 8) = 0x28;
        // The x/y update for the NEXT iteration (the current pos is frozen).
        loopX -= 10;
        loopY += 0x26;
    }
}

} // namespace dgf
