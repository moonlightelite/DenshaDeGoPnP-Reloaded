#pragma once
// NOTE (2026-11-05): the game's pause menu is graphics/pause_menu.h. It builds the same sprites as this entry (checked against Binary Ninja and
// Ghidra again, tables from the ELF) on the live sprite pool with void* records; this header stays as the locked uint32 lane port exercised by
// its unit test and is not on the draw path.
// -- entryPauseMenuSound (0x1ea45d) - the pause "Sound" menu entry ----------
//
// Byte-exact port of the pause-menu Sound entry (Thumb-2, 204 instructions,
// 0x1ea45c-0x1ea71e; sibling of entryPauseMenuMain/entryPauseMenuYesNo).
// Decompiled from Ghidra program "dgf" 2026-09-03; the raw disassembly is the
// ground truth (instruction-by-instruction verified).
//
// This is a pure sprite-builder: it cancels the 50 stale pause-sprite slots,
// builds two "plate" sprites (a 0x136 plate at x=0x1a8,y=0x78 and a 0x137 text
// plate at x=0x19e,y=0x9e, both painted 0xc4ff), then a 2-iteration loop that
// builds a (label,value) sprite pair from texIds {0x138,0x139} (M[0x42c390]),
// each pair at (x,y) = (0x180-10*i, 0x110+0x26*i), the label painted with the
// loop colour 0x769047 and the value painted 0xc4ff.
//
// Decode facts (disassembly-verified):
//  - Cancel loop: 50 slots, M[0x6d79b4] .. M[0x6d7a78] step 4 (pauseSpm base
//    0x6d79b0 = M[0x1ea730]; end = base + 0xc8). cancelSprite(0x1b15cc) is
//    called only when the slot word != 0.
//  - Gamespman holder 0x6d4b94 (a literal, stored to [sp+0x24] at 0x1ea48c);
//    *p_gamespman is the gamespman passed to getTxmDatHead/entrySprite.
//  - Pos struct 0x605798 (r10); x at +0x08, y at +0x0c. The entrySprite 3rd
//    arg is the pos struct base itself (r2 = 0x605798).
//  - Handle base 0x6d7988 (r7): the plate h1 -> +0x2c, the text h2 -> +0x30.
//  - Loop handle stores are in the pauseSpm region (0x6d79b0 = M[0x1ea730],
//    the same base as the cancel loop): label h -> +r11+0x0c, value h2 ->
//    +r11+0x28, r11 in {0,4}. The pos x/y stay in the pos struct (0x605798).
//  - Loop colour M64[0x1ea728] = (0x00769047, 0): the label paint ORs the low
//    24 bits (after & 0xff000000) with 0x769047; the high 32 of each colour
//    word pair is unchanged. The value paint ORs with 0xc4ff (high unchanged).
//  - Every handle gets +0x54 = +0x20; only the loop value h2 gets +0x08 = 0x28.
//  - The colour words are the 4 low32s at +0x30,+0x38,+0x40,+0x48; their
//    high32 siblings at +0x34,+0x3c,+0x44,+0x4c.
//
// Seams (the production host binds the real targets; the lock test binds
// fixtures): cancelSprite / getTxmDatHead / entrySprite (callees) + the global
// slot pointers (pauseSpm / pos / handleBase / gamespman / loop texId table).

#include <cstdint>

namespace dgf {

namespace pause_menu_sound_detail {

// -- The callee seams (the original 0x addresses) ---------------------------
// cancelSprite(0x1b15cc): frees one pause-sprite slot.
inline void (*cancelSprite)(void* slot) = nullptr;
// getTxmDatHead(0x213ffc): resolves a texture id to a txm data head.
inline void* (*getTxmDatHead)(void* gamespman, int texId) = nullptr;
// entrySprite(0x1b1724): creates a sprite; returns the handle (a 32-bit record
// base). The 3rd arg is the pos struct (x at +8, y at +0xc).
inline uint32_t* (*entrySprite)(int win, void* txd, uint32_t* pos) = nullptr;

// -- Global slot pointers (the original fixed addresses) --------------------
inline uint32_t* p_pauseSpm = nullptr;      // 0x6d79b0 (the cancel-loop base).
inline uint32_t* p_pos = nullptr;           // 0x605798 (the pos struct base).
inline uint32_t* p_handleBase = nullptr;    // 0x6d7988 (h1 +0x2c, h2 +0x30).
inline void** p_gamespman = nullptr;        // 0x6d4b94 (the gamespman holder).
inline const uint32_t* p_texLoop = nullptr; // 0x42c390 ({0x138, 0x139}).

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

} // namespace pause_menu_sound_detail

inline void impl_entryPauseMenuSound() {
    using namespace pause_menu_sound_detail;

    // 1. Cancel loop: 50 slots at pauseSpm + 4*i for i = 1..50 (offsets +4 ..
    //    +0xc8). cancelSprite only when the slot word is non-zero.
    for (int i = 1; i <= 50; ++i) {
        if (W(p_pauseSpm, i * 4) != 0) cancelSprite(p_pauseSpm + i);
    }

    // 2. Plate sprite (texId 0x136): x = 0x1a8, y = 0x78; painted 0xc4ff.
    W(p_pos, 8) = 0x1a8;
    W(p_pos, 0xc) = 0x78;
    void* txd1 = getTxmDatHead(*p_gamespman, 0x136);
    uint32_t* h1 = entrySprite(0, txd1, p_pos);
    W(p_handleBase, 0x2c) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(h1));
    paintLow(h1, 0xc4ff, true);

    // 3. Text sprite (texId 0x137): x = 0x19e, y = 0x9e; painted 0xc4ff.
    W(p_pos, 8) = 0x19e;
    W(p_pos, 0xc) = 0x9e;
    void* txd2 = getTxmDatHead(*p_gamespman, 0x137);
    uint32_t* h2 = entrySprite(0, txd2, p_pos);
    W(p_handleBase, 0x30) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(h2));
    paintLow(h2, 0xc4ff, true);

    // 4. Loop (2 iterations, r11 = 0, 4): a (label,value) pair each.
    //    label texId = p_texLoop[r11>>2] (0x138,0x139); pos x = 0x180-10*i,
    //    y = 0x110+0x26*i (in the pos struct); label painted 0x769047, value
    //    0xc4ff (+0x08 = 0x28). The label/value HANDLE stores go to the
    //    pauseSpm base (0x6d79b0) at +r11+0x0c / +r11+0x28, not the pos struct.
    uint32_t loopX = 0x180;
    uint32_t loopY = 0x110;
    for (int r11 = 0; r11 < 8; r11 += 4) {
        const uint32_t texId = p_texLoop[r11 >> 2];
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
