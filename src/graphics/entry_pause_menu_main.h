#pragma once
// NOTE (2026-11-05): the game's pause menu is graphics/pause_menu.h. It builds the same sprites as this entry (checked against Binary Ninja and
// Ghidra again, tables from the ELF) on the live sprite pool with void* records; this header stays as the locked uint32 lane port exercised by
// its unit test and is not on the draw path.
// -- entryPauseMenuMain (0x1eaba9) - the pause "Main" menu entry -------------
//
// Byte-exact port of the pause-menu Main entry (Thumb-2, 195 instructions,
// 0x1eaba8-0x1eae54; the sibling that opens the full pause menu). Decompiled
// from Ghidra program "dgf" 2026-09-03; the raw disassembly (ground truth) +
// the fresh decompile (cross-check) agree on the structure.
//
// Structure (disassembly + decompile verified):
//  1. Cancel loop: 50 slots at pauseSpm + 4*i for i = 1..50, pauseSpm base
//     0x6d79b0 = M[0x1eae8c] (start = end - 0xc8, end = M[0x1eae80] = 0x6d7a78);
//     cancelSprite(0x1b15cc) only when the slot word != 0.
//  2. Setup: pos base 0x605798 (sp+0x20), gamespman holder 0x6d4b94 (sp+0x18),
//     texId table M[0x1eae84] = 0x42c3fc (sp+0x1c), handle store base
//     r8 = M[0x1eae8c] = 0x6d79b0, entrySprite pos base M[0x1eae88] = 0x6057f8,
//     loop colour ldrd [0x1eae78] = (0x00769047, 0) -> r10/r11, result pointer
//     = 0x1c3d50() (the decompiler names it getGameStatus) -> sp+0x24. The item
//     count is *result (r1, re-read per body via [r7], r7 = the sprite's +0x34
//     which entrySprite aliases to the result pointer).
//  3. Item loop (r9 = 0..5, exactly 6 iterations). Body position: pos = base + r9 * step, per 32-bit INTEGER lane (
//       vmov d17, d10; vdup.32 d16, r9; vmla.i32 d17, d16, d11; vstr.64 d17,
//       [posBase, #0x68]). The 32-byte VFP pool at 0x1eae58 (freshly
//       hexdump-verified) holds exactly the four doubles: 0x1eae58 =
//       (0x00404080, 0), 0x1eae60 = (0x00404080, 0), 0x1eae68 =
//       (0xfffffff6, 38), 0x1eae70 = (0x196, 0x78). The decompile pins the
//       paint constant 0x404080 (d8 = d9) and the step 0x26fffffff6 (d11),
//       so d10 = (406, 120) -> posLo = 406 - 10*r9, posHi = 120 + 38*r9
//       (32-bit wrap; the four vldr.64 targets are 0x10/0x8 apart per
//       shared-immediate consistency).
//         texId = *texTbl; texTbl += 4 (post-indexed ldr.w [r6, #4]!). The
//         value sprite reuses the SAME texId (mov r1, r4 in the continue).
//         txd = getTxmDatHead(0x213ffc); h = entrySprite(0, txd, esPos)
//         (0x1b1724). Label paint: the four low words at +0x30/0x38/0x40/0x48
//         = (orig & 0xff000000) | r10; the four high words (+0x34/0x3c/0x44/
//         0x4c) = orig | r11; +0x54 = +0x20. Handle stored at [r8, #4].
//       Item check (after the body):
//         count - 1 (unsigned) > 1  (i.e. count >= 3, or count == 0 which wraps):
//           count == 3 and r9 in {3,5}: special paint A on the label.
//           r9 == 5: call 0x201814() (the decompiler: getOptionData); if
//             M[result + 0x48] == 1, special paint B on the label.
//         else (count in {1,2}): r9 in {3,4,5}: special paint A on the label.
//       Continue:
//         r9 += 1; r8 += 4; txd = getTxmDatHead(same texId);
//         hv = entrySprite(0, txd, esPos). Value paint: the four low words =
//         (orig & 0xff000000) | 0xc4ff; the four high words = orig; +0x54 =
//         +0x20; +0x08 = 0x28. Handle stored at [r8, #0x1c].
//     Handle offsets (base B = 0x6d79b0): label i -> B + 4 + i*4; value i ->
//     B + 0x20 + i*4.
//  4. Special paint A (the label, the block at 0x1eadc0 / 0x1ead6c - identical
//     logic, different scratch slots): the four low words = (orig & 0xff000000)
//     | 0x00404080 (the decompile's constant; the pool doubles at 0x1eae58/
//     0x1eae60 = (0x00404080, 0) = the d8/d9 VFP pair the blocks vorr in); the
//     four high words = orig (d8_hi = d9_hi = 0). No +0x54/+0x08 writes.
//  5. Special paint B (the label, 0x1eae1c..0x1eae50, 128-bit vorr/vand over
//     q4 = (d8, d9)): ALL EIGHT colour words = orig & 0xff000000; the four low
//     words (+0x30/0x38/0x40/0x48) additionally | 0x00404080. No +0x54/+0x08.
//
// Seams (the production host binds the real targets; the lock test binds
// fixtures): cancelSprite / getTxmDatHead / entrySprite / getResult (0x1c3d50)
// / getOptionData (0x201814) (callees); the global slot pointers (pauseSpm /
// texTbl / posBase / esPos / gamespman / handleBase); the loop colour; the
// VFP position constants (posBaseLo/Hi, posStepLo/Hi); the paint-A/B colour
// (paintColorLo/Hi).

#include <cstdint>

namespace dgf {

namespace pause_menu_main_detail {

// -- The callee seams (the original 0x addresses) ---------------------------
inline void (*cancelSprite)(void* slot) = nullptr;                    // 0x1b15cc.
inline void* (*getTxmDatHead)(void* gamespman, int texId) = nullptr;  // 0x213ffc.
inline uint32_t* (*entrySprite)(int win, void* txd, uint32_t* pos) = nullptr; // 0x1b1724.
// getResult(0x1c3d50, decompiler: getGameStatus): the item count is *result.
inline uint32_t* (*getResult)() = nullptr;
// getOptionData(0x201814): the special-B gate is M[*result + 0x48] == 1.
inline uint32_t* (*getOptionData)() = nullptr;

// -- Global slot pointers (the original fixed addresses) --------------------
inline uint32_t* p_pauseSpm = nullptr;    // 0x6d79b0 (the cancel-loop base).
inline uint32_t* p_texTbl = nullptr;      // 0x42c3fc (the texId table; +4 per label).
inline uint32_t* p_posBase = nullptr;     // 0x605798 (the position base; +0x68).
inline uint32_t* p_esPos = nullptr;       // 0x6057f8 (the entrySprite pos base).
inline void** p_gamespman = nullptr;      // 0x6d4b94 (the gamespman holder).
inline uint32_t* p_handleBase = nullptr;  // 0x6d79b0 (the handle store base r8).

// The loop colour (ldrd [0x1eae78] = (0x00769047, 0)): r10/r11.
inline uint32_t loopColorLo = 0x00769047u;
inline uint32_t loopColorHi = 0x00000000u;
// The VFP position constants (vmov d17, d10; vmla.i32 d17, d16, d11):
// posLo = posBaseLo + r9 * posStepLo; posHi = posBaseHi + r9 * posStepHi (32-bit).
inline uint32_t posBaseLo = 0x196u, posBaseHi = 0x78u;    // 406, 120 (pool 0x1eae70).
inline uint32_t posStepLo = 0xfffffff6u, posStepHi = 0x26u; // -10, 38 (pool 0x1eae68).
// The paint-A/B colour (d8/d9 = pool 0x1eae58/0x1eae60 = (0x00404080, 0)).
inline uint32_t paintColorLo = 0x00404080u;
inline uint32_t paintColorHi = 0x00000000u;

inline void bindCancelSprite(void (*f)(void*)) { cancelSprite = f; }
inline void bindGetTxmDatHead(void* (*f)(void*, int)) { getTxmDatHead = f; }
inline void bindEntrySprite(uint32_t* (*f)(int, void*, uint32_t*)) { entrySprite = f; }
inline void bindResult(uint32_t* (*f)()) { getResult = f; }
inline void bindOptionData(uint32_t* (*f)()) { getOptionData = f; }

// A 32-bit word at byte offset `off` of a base.
static inline uint32_t& W(uint32_t* base, int off) { return base[off >> 2]; }

// The 4-pair colour paint (the label/value paint): the low words at
// +0x30/0x38/0x40/0x48 = (orig & 0xff000000) | lo; the high words (+0x34/
// 0x3c/0x44/0x4c) = orig | hi; +0x54 = +0x20; `set8` also stores +0x08 = 0x28
// (the value sprites only).
static inline void paint4(uint32_t* h, uint32_t lo, uint32_t hi, bool set8) {
    const uint32_t mask = 0xff000000u;
    for (int off = 0x30; off <= 0x48; off += 8) {
        W(h, off) = (W(h, off) & mask) | lo;
        W(h, off + 4) = W(h, off + 4) | hi;
    }
    W(h, 0x54) = W(h, 0x20);
    if (set8) W(h, 8) = 0x28;
}

// Special paint A: the low words = (orig & 0xff000000) | paintColorLo; the
// high words = orig | paintColorHi (the d8/d9 pair; the high word is untouched
// for the pool default hi = 0).
static inline void paintA(uint32_t* h) {
    const uint32_t mask = 0xff000000u;
    for (int off = 0x30; off <= 0x48; off += 8) {
        W(h, off) = (W(h, off) & mask) | paintColorLo;
        W(h, off + 4) = W(h, off + 4) | paintColorHi;
    }
}

// Special paint B: ALL EIGHT colour words = orig & 0xff000000; the four low
// words additionally | paintColorLo.
static inline void paintB(uint32_t* h) {
    const uint32_t mask = 0xff000000u;
    for (int off = 0x30; off <= 0x48; off += 8) {
        W(h, off + 4) = W(h, off + 4) & mask;
        W(h, off) = (W(h, off) & mask) | paintColorLo;
    }
}

} // namespace pause_menu_main_detail

inline void impl_entryPauseMenuMain() {
    using namespace pause_menu_main_detail;

    // 1. Cancel loop: 50 slots at pauseSpm + 4*i for i = 1..50.
    for (int i = 1; i <= 50; ++i) {
        if (W(p_pauseSpm, i * 4) != 0) cancelSprite(p_pauseSpm + i);
    }

    // 2. Setup: the item count comes from the 0x1c3d50 result pointer.
    const uint32_t* result = getResult();
    const uint32_t count = *result;

    uint32_t* r8 = p_handleBase;   // the handle store base (+4 per item).
    uint32_t* tex = p_texTbl + 1;  // the first texId is at table +4.

    // 3. The item loop: exactly 6 iterations (r9 = 0..5).
    for (int r9 = 0; r9 != 6; ++r9) {
        // Body: the position (the VFP vmla.i32, 32-bit lanes, 32-bit wrap).
        W(p_posBase, 0x68) = posBaseLo + static_cast<uint32_t>(r9) * posStepLo;
        W(p_posBase, 0x6c) = posBaseHi + static_cast<uint32_t>(r9) * posStepHi;
        // Label sprite: texId = next table word (the value reuses it).
        const uint32_t texId = *tex++;
        void* txd = getTxmDatHead(*p_gamespman, static_cast<int>(texId));
        uint32_t* h = entrySprite(0, txd, p_esPos);
        paint4(h, loopColorLo, loopColorHi, false);
        W(r8, 4) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(h));
        // Item check: the special paints (the decompiler's if/else-if chain).
        if (count - 1u > 1u) {  // unsigned: count >= 3 (count == 0 wraps here).
            if (count == 3) {
                if (r9 == 3 || r9 == 5) paintA(h);
            } else if (r9 == 5) {
                const uint32_t* opt = getOptionData();
                if (opt[0x48 >> 2] == 1) paintB(h);
            }
        } else if (r9 >= 3 && r9 <= 5) {  // count in {1,2}: paint A on 3,4,5.
            paintA(h);
        }
        // Continue: advance r8, then the value sprite reuses the label texId.
        r8 = r8 + 1;  // +4 bytes.
        void* txdV = getTxmDatHead(*p_gamespman, static_cast<int>(texId));
        uint32_t* hv = entrySprite(0, txdV, p_esPos);
        paint4(hv, 0x0000c4ffu, 0, true);
        W(r8, 0x1c) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hv));
    }
}

} // namespace dgf
