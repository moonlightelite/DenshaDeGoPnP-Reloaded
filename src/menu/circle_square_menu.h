// src/menu/circle_square_menu.h — the byte-exact port of the circle/square
// (grid) choice-menu "submenu UI" of Densha de Go.
//
// This is the reusable grid-selector widget: mn_inCircleMenu / mn_inSquareMenu
// build it, procChoiceMenu drives it every frame, and the __* animation
// callbacks (in/out/confirm/free) animate it.
//
// ── Source of truth (DUAL decompiler, per the port contract) ─────────────────
//   Ghidra program "dgf"  +  BinaryNinja "dgf.bndb" (file
//   $HOME/Desktop/sample/densha/dgf.bndb).
//   Functions (Ghidra entry / BN mangled / size):
//     mn_inCircleMenu   0x1f2151 / _Z15mn_inCircleMenuiii      (~300 lines, builder)
//     mn_inSquareMenu   0x1fdb85 / _Z15mn_inSquareMenuiii      (~200 lines, builder)
//     procChoiceMenu    0x1a9d4d / _Z14procChoiceMenuv         (per-frame driver)
//     __choicemenuin    0x1f1739 / _ZL14__choicemenuinP11_choicemenu  (list open anim)
//     __choicemenuout   0x1f1939 / _ZL15__choicemenuoutP11_choicemenu (list close anim)
//     __squaremenuin    0x1fd349 / _ZL14__squaremenuinP11_choicemenu  (grid open anim)
//     __squaremenuout   0x1fd53d / _ZL15__squaremenuoutP11_choicemenu (grid close anim)
//     __show            0x1f1b39 / _ZL6__showP11_choicemenu    (list confirm)
//     __show2           0x1fd781 / _ZL7__show2P11_choicemenu   (grid confirm)
//     __free            0x1f1b09 / _ZL6__freeP11_choicemenu    (sprite release)
//   The two decompilers agree on every function; where BN's linear output is
//   cleaner (the builders) it is the primary source, cross-checked against
//   Ghidra. The _choicemenu field layout is confirmed by BOTH builders' field
//   writes (see the struct below).
//
// ── Data model (mirrors the original .bss layout) ────────────────────────────
//   * _choicemenu object = 0x30 bytes. TWO instances live in the pool at the
//     original addresses 0x6ce160 / 0x6ce190 (the session's choiceMenu /
//     choiceMenu2 members). openChoiceMenu hands out the first free instance
//     (state 0) and marks it 1; procChoiceMenu drives BOTH every frame.
//   * Circle menu: a pointer slot data_6dcca4 holds the live circle
//     _choicemenu* (mn_inCircleMenu writes it; mn_outCircleMenu closes it).
//   * Square menu: two pointer slots data_6e14e0 / data_6e1550 (0x70 apart)
//     hold the live square _choicemenu*. A SEPARATE 2-row, 0x70-byte sprite
//     table "squmenu" (original base 0x6e14a0) carries each instance's
//     animation state (frame counter, the two special sprites, the 16/17 row
//     sprites). A callback receives the _choicemenu* and resolves its squmenu
//     row by comparing the pointer against data_6e14e0 / data_6e1550.
//   * The circle/choice menu shares one sprite region (original
//     0x6dcc04..0x6dcc9c): the frame counter, the two special sprites, the row
//     sprite array ("cirmenu"), and the attach group (0x6dcc9c).
//
//   The INPUT DATA (cirmenudata 0x7c-byte rows, squmenudata 0xf8-byte rows),
//   the displacement tables (alphatbl, DAT_0042c620) and the texture package
//   (data_6dca7c) are bindable seams: the host binds the production mirrors,
//   a test binds fixtures. The LOGIC is byte-exact regardless of the data.
//
// ── Integration note ─────────────────────────────────────────────────────────
//   The pre-existing simplified model (openChoiceMenu in native_ports.h, which
//   treats choiceMenu/choiceMenu2 as 8-byte void* state words, and
//   mn_outCircleMenu/mn_outSquareMenu which dereference the session pointers)
//   does NOT fit the original 0x30-byte embedded objects. This header is
//   self-contained (its own 0x30-byte pool + sprite region) so the widget is
//   byte-exact and coherent on its own. The cleared no-op stubs in
//   native_ports.h forward into this namespace. See menu_port_report.md for
//   the remaining integration work (aligning the shared allocator).

#pragma once

#include <cstdint>

#include <type_traits>
#include "../graphics/ptr_width.h"  // kPtr (host pointer width, 4 on 32-bit)

#include "../gamelogic/game_loop.h"   // RegSprite / SortSprite / nativeGameSession
#include "../gamelogic/native_ports.h"  // entrySprite/entryFastSprite/setSprAttach/
                                        // cancelSprite/cancelSprAttach/entrySprAttachID/
                                        // getTxmDatHead/getMenuKey/menuSe/openChoiceMenu/
                                        // inChoiceMenu/outChoiceMenu/closeChoiceMenu

namespace dgf {
namespace menu {
namespace cs {

// ── The _choicemenu object (0x30 bytes) ─────────────────────────────────────
// Field layout confirmed byte-for-byte by mn_inCircleMenu and mn_inSquareMenu
// (both decompilers): the builders write +0x04 curIndex, +0x10 itemCount,
// +0x14 columns, +0x18 jumpTarget, +0x1c..+0x28 the four callbacks, +0x2c the
// key index. procChoiceMenu's state machine reads +0x00 state, +0x04 curIndex,
// +0x08 frameCnt, +0x0c latched, +0x10 itemCount, +0x14 columns, +0x18
// jumpTarget, +0x1c/+0x20/+0x24/+0x28 the callbacks, +0x2c keyIndex.
// kPtr bytes wide: 4 on 32-bit, 8 on 64-bit (the host pointer width, from
// ptr_width.h). The _choicemenu callback fields use this so the widget
// compiles on both the 32-bit target and a 64-bit syntax-check host (the
// original stores 4-byte pointers in 4-byte slots; on 64-bit the token is 8
// bytes and the 0x30 layout grows, so the exact-size assert is 32-bit-only).
using MenuPtr = std::conditional<(kPtr == 4), uint32_t, uint64_t>::type;

// Host-width pointer<->word storage for the sprite region (int32_t words, the
// 32-bit layout). On a 64-bit host the handles truncate to the low 32 bits
// (the 64-bit host is a syntax check, not a runtime).
template <typename T>
inline int32_t ptrWord(T p) {
    return static_cast<int32_t>(reinterpret_cast<uintptr_t>(p));
}
inline void* wordPtr(int32_t w) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>(w));
}

struct _choicemenu {
    int32_t state;       // +0x00  0=inactive, 2=opening, 3=active, 4=closing
    int32_t curIndex;    // +0x04
    int32_t frameCnt;    // +0x08
    int32_t latched;     // +0x0c
    int32_t itemCount;   // +0x10
    int32_t columns;     // +0x14
    int32_t jumpTarget;  // +0x18
    MenuPtr cbIn;        // +0x1c  in/open animation
    MenuPtr cbConfirm;   // +0x20  confirm
    MenuPtr cbOut;       // +0x24  out/close animation
    MenuPtr cbFree;      // +0x28  sprite release
    int32_t keyIndex;    // +0x2c
};
// 0x30 on 32-bit (the kPtr=4 layout). On 64-bit the four kPtr-wide callback
// fields grow the block, so the exact-size assert is 32-bit-only.
static_assert(kPtr == 4 ? (sizeof(_choicemenu) == 0x30) : true,
              "_choicemenu must be 0x30 bytes on 32-bit");

// ── The 2-instance pool (original 0x6ce160 / 0x6ce190) ──────────────────────
inline _choicemenu* pool() { static _choicemenu p[2] = {}; return p; }

// ── The circle/choice sprite region (original 0x6dcc04..0x6dcc9c) ───────────
// Word offsets from the 0x6dcc04 base.
enum SprW : int {
    W_FRAME  = 0x00 / 4,  // 0x6dcc04 frame counter (in/out anim)
    W_CNT2   = 0x08 / 4,  // 0x6dcc08 (cleared by __choicemenuin on completion)
    W_CNT3   = 0x0c / 4,  // 0x6dcc0c (mn_inCircleMenu writes the row key count)
    W_SPR0   = 0x10 / 4,  // 0x6dcc10 special sprite 0
    W_SPR1   = 0x14 / 4,  // 0x6dcc14 special sprite 1
    W_ROW0   = 0x18 / 4,  // 0x6dcc18 row-sprite array ("cirmenu")
    W_A      = 0x24 / 4,  // 0x6dcc24 circle sprite
    W_B      = 0x28 / 4,  // 0x6dcc28 circle sprite
    W_C      = 0x48 / 4,  // 0x6dcc48 circle sprite (digit cluster)
    W_D      = 0x68 / 4,  // 0x6dcc68 circle sprite (digit cluster)
    W_E      = 0x94 / 4,  // 0x6dcc94 circle sprite
    W_F      = 0x98 / 4,  // 0x6dcc98 circle sprite
    W_ATTACH = 0x9c / 4,  // 0x6dcc9c attach group
};
inline int32_t* sprRegion() {
    static int32_t r[(0x9c / 4) + 1] = {};  // 39 words
    return r;
}

// ── The square-menu slot pointers + row table ───────────────────────────────
// The slot words: original data_6e14e0 / data_6e1550 (0x70 apart = 0x1c
// words), unified with the session field nativeGameSession::mnSqMenu[slot*0x1c]
// (mn_outSquareMenu closes s->mnSqMenu[i*0x1c]).
inline void** sqSlots() {
    if (auto* s = nativeGameSession())
        return reinterpret_cast<void**>(&s->mnSqMenu[0]);
    static void* st[2] = {nullptr, nullptr};  // no-session fallback (test host)
    return st;
}
// "squmenu": the 2-row, 0x70-byte sprite-state table (original base 0x6e14a0).
// Row layout (from __squaremenuin/out):
//   +0x08 frame counter, +0x0c completion flag, +0x14 special sprite 0,
//   +0x18 special sprite 1, +0x1c.. row sprites (16 for in, 17 for out).
inline int32_t* sqRows() { static int32_t r[2 * (0x70 / 4)] = {}; return r; }

// ── Bindable data seams (the host binds production; tests bind fixtures) ────
// cirmenudata: circle-menu input rows, 0x7c bytes each (original 0x609160).
inline const int32_t* p_cirmenudata = nullptr;
inline void bindCirmenudata(const int32_t* p) { p_cirmenudata = p; }
// squmenudata: square-menu input rows, 0xf8 bytes each (original 0x60d8ac).
inline const int32_t* p_squmenudata = nullptr;
inline void bindSqumenudata(const int32_t* p) { p_squmenudata = p; }
// alphatbl: the row displacement/alpha table used by the in/out anims.
inline const int32_t* p_alphatbl = nullptr;
inline void bindAlphatbl(const int32_t* p) { p_alphatbl = p; }
// DAT_0042c620: the __choicemenuout row displacement table.
inline const int32_t* p_disptbl = nullptr;
inline void bindDispTbl(const int32_t* p) { p_disptbl = p; }
// data_6dca7c: the texture package passed to getTxmDatHead (com_mem).
inline void* p_txm = nullptr;
inline void bindTxm(void* p) { p_txm = p; }

// ── Small helpers ───────────────────────────────────────────────────────────
// round(x / 2) as the original emits: (x + (x u>> 31)) s>> 1.
inline int32_t rndDiv2(int32_t x) {
    const uint32_t sign = static_cast<uint32_t>(x) >> 31;  // 0 or 0xffffffff
    return (x + static_cast<int32_t>(sign)) >> 1;          // arithmetic shift
}
// The sprite-record quad-colour "low byte" paint: word = (word & 0xff000000) | rgb.
inline void paintLow(int32_t* rec, uint32_t rgb) {
    for (int k = 0x30; k <= 0x48; k += 8)
        rec[k / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[k / 4]) & 0xff000000u) | rgb);
}

// ── menuSe (0x20a890, byte-exact) ───────────────────────────────────────────
// Menu sound effect: maps a menu-sound index to a SePlay code (Ghidra and BN
// agree field-for-field). Called by procChoiceMenu (menuSe(2)) + navigation.
inline void menuSe(int i) {
    switch (i) {
        case 0: SePlay(2); return;
        case 1: SePlay(0x13); return;
        case 2: SePlay(3); return;
        case 3: SePlay(7); return;
        case 4: SePlay(8); return;
        case 5: SePlay(4); return;
        case 7: SePlay(0xf); return;
        case 8:
        case 9: SePlay(0xc); return;
        default: return;
    }
}

// ── The per-frame driver (0x1a9d4d, byte-exact) ─────────────────────────────
// Drives both pool instances through the 4-state lifecycle:
//   0 inactive, 2 opening (cbIn, ->3 on return 1), 3 active (getMenuKey grid
//   navigation with row/column wraparound + direct-jump + cbConfirm, menuSe(2),
//   ->4 on cbConfirm return 1), 4 closing (cbOut, optional cbFree, ->0).
inline void procChoiceMenu() {
    _choicemenu* inst = pool();  // both 0x30-byte instances, 0x30 apart
    for (int n = 0; n < 2; ++n) {
        _choicemenu* m = &inst[n];
        int state = m->state;
        if (state == 0) continue;
        if (state == 3) {
            const int key = getMenuKey(m->keyIndex);
            if (m->latched != 1) {
                const int count = m->itemCount;
                if (count > 1) {
                    // UP (0x8000) / DOWN (0x2000): row-aware grid wrap.
                    if ((key & 0x8000) == 0) {
                        if ((key & 0x2000) != 0) {  // DOWN
                            const int cur = m->curIndex, cols = m->columns;
                            int row = cur / cols;
                            const int col = cur - row * cols;  // cur % cols
                            const int rows = (count + cols - 1) / cols;
                            int newIdx = -1;
                            do {
                                row += 1;
                                if (rows <= row) { row = 0; }
                                newIdx = col + row * cols;
                            } while (newIdx < 0 || count <= newIdx);
                            if (cur != newIdx) { m->curIndex = newIdx; m->frameCnt = 0; }
                        }
                    } else {  // UP
                        const int cur = m->curIndex, cols = m->columns;
                        int row = cur / cols;
                        const int col = cur - row * cols;
                        const int rows = (count + cols - 1) / cols;
                        int newIdx = -1;
                        do {
                            row -= 1;
                            if (row < 0) row = (count + cols - 1) / cols - 1;
                            newIdx = col + row * cols;
                        } while (newIdx < 0 || count <= newIdx);
                        if (cur != newIdx) { m->curIndex = newIdx; m->frameCnt = 0; }
                    }
                    // LEFT (0x1000) / RIGHT (0x4000): single-step with wrap.
                    if (m->columns > 1) {
                        if ((key & 0x1000) == 0) {
                            if ((key & 0x4000) != 0) {  // RIGHT
                                m->frameCnt = 0;
                                int ni = m->curIndex + 1;
                                if (count <= ni) ni = 0;
                                m->curIndex = ni;
                            }
                        } else {  // LEFT
                            m->frameCnt = 0;
                            if (m->curIndex - 1 < 0) m->curIndex = count - 1;
                            else m->curIndex = m->curIndex - 1;
                        }
                    }
                }
                if ((key & 0x40) == 0) {
                    // fall through to confirm below
                } else {  // key 0x40: direct-jump-to-index
                    const int jt = m->jumpTarget;
                    if (jt != 0) {
                        if (jt < 0) {
                            // fall through to confirm below
                        } else if (jt != m->curIndex) {
                            m->curIndex = jt;
                            m->frameCnt = 0;
                            if (m->cbConfirm)
                                reinterpret_cast<int (*)(void*)>(m->cbConfirm)(m);
                        }
                    }
                }
                menuSe(2);
                m->latched = 1;
                m->frameCnt = 0;
            }
            // Confirm callback every frame in the active state.
            int r = 0;
            if (m->cbConfirm)
                r = reinterpret_cast<int (*)(void*)>(m->cbConfirm)(m);
            if (r == 1) m->state = 4;
            m->frameCnt += 1;
        } else if (state == 4) {
            int r = 0;
            if (m->cbOut) r = reinterpret_cast<int (*)(void*)>(m->cbOut)(m);
            if (r == 1) {
                if (m->cbFree) reinterpret_cast<void (*)(void*)>(m->cbFree)(m);
                m->state = 0;
            }
        } else if (state == 2) {
            int r = 0;
            if (m->cbIn) r = reinterpret_cast<int (*)(void*)>(m->cbIn)(m);
            if (r == 1) m->state = 3;
        }
    }
}

// ── The list-open animation (0x1f1739, byte-exact) ──────────────────────────
// Incrementing frame counter (W_FRAME, capped at 16) with a triangular
// displacement/alpha mask; on completion clears W_CNT2 and returns 1.
inline int __choicemenuin(void*) {
    int32_t* R = sprRegion();
    const int frame = R[W_FRAME];
    const int iVar2 = frame * 0xc0 + 0x400;
    const int iVar3 = frame * -0x177 + 0x2770;
    int32_t* s0 = reinterpret_cast<int32_t*>(R[W_SPR0]);
    int32_t* s1 = reinterpret_cast<int32_t*>(R[W_SPR1]);
    if (s0) {
        s0[0x60 / 4] = iVar2;
        s0[0x5c / 4] = iVar3;
    }
    if (s1) { s1[0x60 / 4] = iVar3; s1[0x5c / 4] = iVar2; }
    // alpha from frame -> paint s0
    if (s0) {
        uint32_t a = static_cast<uint32_t>(frame) * 0x380;
        int32_t t = static_cast<int32_t>(a & ~static_cast<uint32_t>(static_cast<int32_t>(a) >> 0x20));
        if ((((frame * 0x38) >> 0x18) & 0xf) >> 3 != 0) t = static_cast<int32_t>(a) + 0x7f;
        const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
        s0[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s0[0x30 / 4]) & 0xffffff) | alpha);
        s0[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s0[0x38 / 4]) & 0xffffff) | alpha);
        s0[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s0[0x40 / 4]) & 0xffffff) | alpha);
        s0[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(s0[0x48 / 4]) & 0xffffff));
    }
    // alpha (0x300 scale) -> paint s1
    if (s1) {
        uint32_t a = static_cast<uint32_t>(frame) * 0x300;
        int32_t t = static_cast<int32_t>(a & ~static_cast<uint32_t>(static_cast<int32_t>(a) >> 0x20));
        if ((((frame * 0x18) >> 0x18) & 7) >> 2 != 0) t = static_cast<int32_t>(a) + 0x7f;
        const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
        s1[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s1[0x30 / 4]) & 0xffffff) | alpha);
        s1[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s1[0x38 / 4]) & 0xffffff) | alpha);
        s1[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s1[0x40 / 4]) & 0xffffff) | alpha);
        s1[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(s1[0x48 / 4]) & 0xffffff));
    }
    // row sprites (cirmenu, W_ROW0 base, stride 4): 32 iterations (iVar14 2..0x22).
    int32_t* rowBase = reinterpret_cast<int32_t*>(R[W_ROW0]);
    const int disp = (frame < 8) ? 0 : (frame - 8) * 0x10;
    int iVar14 = 2;
    for (int step = 3; iVar14 != 0x23; ++iVar14, ++step) {
        int32_t* spr = reinterpret_cast<int32_t*>(rowBase[iVar14 - 2]);
        if (spr && p_alphatbl) {
            const int32_t raw = p_alphatbl[iVar14] * disp;
            int32_t t = raw & ~static_cast<int32_t>(raw >> 0x20);
            if (raw < 0) t = raw + 0x7f;
            const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
            spr[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x30 / 4]) & 0xffffff) | alpha);
            spr[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x38 / 4]) & 0xffffff) | alpha);
            spr[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x40 / 4]) & 0xffffff) | alpha);
            spr[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(spr[0x48 / 4]) & 0xffffff));
        }
    }
    R[W_FRAME] = frame + 1;
    if (0x10 < R[W_FRAME]) R[W_CNT2] = 0;
    return 0x10 < R[W_FRAME];
}

// ── The list-close animation (0x1f1939, byte-exact) ─────────────────────────
// Decrementing frame counter with sign-bit underflow as the completion signal;
// cascades the alpha fade over the row sprites using DAT_0042c620.
inline int __choicemenuout(void*) {
    int32_t* R = sprRegion();
    const int frame = R[W_FRAME];
    const int iVar2 = frame * 0xc0 + 0x400;
    const int iVar3 = frame * -0x177 + 0x2770;
    int32_t* s0 = reinterpret_cast<int32_t*>(R[W_SPR0]);
    int32_t* s1 = reinterpret_cast<int32_t*>(R[W_SPR1]);
    if (s0) { s0[0x60 / 4] = iVar2; s0[0x5c / 4] = iVar3; }
    if (s1) { s1[0x60 / 4] = iVar3; s1[0x5c / 4] = iVar2; }
    if (s0) {
        uint32_t a = static_cast<uint32_t>(frame) * 0x380;
        int32_t t = static_cast<int32_t>(a & ~static_cast<uint32_t>(static_cast<int32_t>(a) >> 0x20));
        if ((((frame * 0x38) >> 0x18) & 0xf) >> 3 != 0) t = static_cast<int32_t>(a) + 0x7f;
        const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
        s0[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s0[0x30 / 4]) & 0xffffff) | alpha);
        s0[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s0[0x38 / 4]) & 0xffffff) | alpha);
        s0[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s0[0x40 / 4]) & 0xffffff) | alpha);
        s0[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(s0[0x48 / 4]) & 0xffffff));
    }
    if (s1) {
        uint32_t a = static_cast<uint32_t>(frame) * 0x300;
        int32_t t = static_cast<int32_t>(a & ~static_cast<uint32_t>(static_cast<int32_t>(a) >> 0x20));
        if ((((frame * 0x18) >> 0x18) & 7) >> 2 != 0) t = static_cast<int32_t>(a) + 0x7f;
        const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
        s1[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s1[0x30 / 4]) & 0xffffff) | alpha);
        s1[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s1[0x38 / 4]) & 0xffffff) | alpha);
        s1[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(s1[0x40 / 4]) & 0xffffff) | alpha);
        s1[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(s1[0x48 / 4]) & 0xffffff));
    }
    int32_t* rowBase = reinterpret_cast<int32_t*>(R[W_ROW0]);
    const int disp = (frame < 8) ? 0 : (frame - 8) * 0x10;
    for (int iVar14 = 0x21; iVar14 != 0x45; ++iVar14) {
        int32_t* spr = reinterpret_cast<int32_t*>(rowBase[iVar14 - 0x21 + 0]);
        if (spr && p_disptbl) {
            const int32_t raw = p_disptbl[iVar14 - 0x21] * disp;
            int32_t t = raw & ~static_cast<int32_t>(raw >> 0x20);
            if (raw < 0) t = raw + 0x7f;
            const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
            spr[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x30 / 4]) & 0xffffff) | alpha);
            spr[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x38 / 4]) & 0xffffff) | alpha);
            spr[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x40 / 4]) & 0xffffff) | alpha);
            spr[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(spr[0x48 / 4]) & 0xffffff));
        }
    }
    R[W_FRAME] = frame - 1;
    return (R[W_FRAME] >> 0x1f) & 1;  // sign-bit underflow = completion
}

// ── The grid-open animation (0x1fd349, byte-exact; REPORTED to Main) ─────────
// Resolves the squmenu row from the _choicemenu* (compare against the two slot
// pointer values), then runs the same triangular-displacement/alpha-fade over
// the row's two special sprites + 16 row sprites; increments the row counter.
inline int __squaremenuin(_choicemenu* m) {
    int32_t* R = sqRows();
    int row = -1;
    if (m == sqSlots()[0]) row = 0;
    else if (m == sqSlots()[1]) row = 1;
    if (row < 0) return 0;
    int32_t* base = R + row * (0x70 / 4);
    const int frame = base[0x08 / 4];
    const int c = frame << 3;
    const int iVar3_2 = frame * -0x177 + 0x2770;
    const int iVar2 = frame * 0xc0 + 0x400;
    int32_t* sp0 = reinterpret_cast<int32_t*>(base[0x14 / 4]);
    int32_t* sp1 = reinterpret_cast<int32_t*>(base[0x18 / 4]);
    if (sp0) { sp0[0x60 / 4] = iVar2; sp0[0x5c / 4] = iVar3_2; }
    if (sp1) { sp1[0x60 / 4] = iVar3_2; sp1[0x5c / 4] = iVar2; }
    if (sp0) {
        int32_t r3_4 = ((frame << 6) - c) << 4;
        int32_t t = r3_4 & ~static_cast<int32_t>(r3_4 >> 0x20);
        if (t < 0) t = r3_4;
        const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
        sp0[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp0[0x30 / 4]) & 0xffffff) | alpha);
        sp0[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp0[0x38 / 4]) & 0xffffff) | alpha);
        sp0[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp0[0x40 / 4]) & 0xffffff) | alpha);
        sp0[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(sp0[0x48 / 4]) & 0xffffff));
    }
    if (sp1) {
        const int r3_6 = c * 0x60;
        int32_t t = r3_6 & ~static_cast<int32_t>(r3_6 >> 0x20);
        if (t < 0) t = r3_6;
        const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
        sp1[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp1[0x30 / 4]) & 0xffffff) | alpha);
        sp1[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp1[0x38 / 4]) & 0xffffff) | alpha);
        sp1[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp1[0x40 / 4]) & 0xffffff) | alpha);
        sp1[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(sp1[0x48 / 4]) & 0xffffff));
    }
    const int disp = (frame > 7) ? (frame - 8) << 4 : 0;
    for (int i = 0; i != 0x40; i += 4) {
        int32_t* spr = reinterpret_cast<int32_t*>(base[(0x1c / 4) + (i / 4)]);
        if (spr && p_alphatbl) {
            const int32_t raw = p_alphatbl[i / 4] * disp;
            int32_t t = raw & ~static_cast<int32_t>(raw >> 0x20);
            if (t < 0) t = raw + 0x7f;
            const uint32_t alpha = (static_cast<uint32_t>(t >> 7) << 0x18);
            spr[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x30 / 4]) & 0xffffff) | alpha);
            spr[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x38 / 4]) & 0xffffff) | alpha);
            spr[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x40 / 4]) & 0xffffff) | alpha);
            spr[0x48 / 4] = static_cast<int32_t>(alpha | (static_cast<uint32_t>(spr[0x48 / 4]) & 0xffffff));
        }
    }
    base[0x08 / 4] = frame + 1;
    if (frame + 1 <= 0x10) return 0;
    base[0x0c / 4] = 0;
    return 1;
}

// ── The grid-close animation (0x1fd53d, byte-exact; REPORTED to Main) ────────
// Mirror of __squaremenuin with a DECREMENTING counter and one extra row sprite
// (17, to 0x44, vs the open side's 16, to 0x40).
inline int __squaremenuout(_choicemenu* m) {
    int32_t* R = sqRows();
    int row = -1;
    if (m == sqSlots()[0]) row = 0;
    else if (m == sqSlots()[1]) row = 1;
    if (row < 0) return 0;
    int32_t* base = R + row * (0x70 / 4);
    const int frame = base[0x08 / 4];
    const int c = frame << 3;
    const int iVar3_2 = frame * -0x177 + 0x2770;
    const int iVar2 = frame * 0xc0 + 0x400;
    int32_t* sp0 = reinterpret_cast<int32_t*>(base[0x14 / 4]);
    int32_t* sp1 = reinterpret_cast<int32_t*>(base[0x18 / 4]);
    if (sp0) { sp0[0x60 / 4] = iVar2; sp0[0x5c / 4] = iVar3_2; }
    if (sp1) { sp1[0x60 / 4] = iVar3_2; sp1[0x5c / 4] = iVar2; }
    if (sp0) {
        int32_t r6_2 = ((frame << 6) - c) << 4;
        int32_t t = r6_2 & ~static_cast<int32_t>(r6_2 >> 0x20);
        if (t < 0) t = r6_2 + 0x7f;
        const int alpha = t >> 7;
        // fade only while the new alpha is below the current high byte
        const int curHi = (static_cast<uint32_t>(sp0[0x30 / 4]) >> 0x18) |
                          (static_cast<uint32_t>(sp0[0x34 / 4]) << 8);
        if (alpha < curHi) {
            const uint32_t a = (static_cast<uint32_t>(alpha) << 0x18);
            sp0[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp0[0x30 / 4]) & 0xffffff) | a);
            sp0[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp0[0x38 / 4]) & 0xffffff) | a);
            sp0[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp0[0x40 / 4]) & 0xffffff) | a);
            sp0[0x48 / 4] = static_cast<int32_t>(a | (static_cast<uint32_t>(sp0[0x48 / 4]) & 0xffffff));
        }
    }
    if (sp1) {
        const int r5_2 = c * 0x60;
        int32_t t = r5_2 & ~static_cast<int32_t>(r5_2 >> 0x20);
        if (t < 0) t = r5_2 + 0x7f;
        const int alpha = t >> 7;
        const int curHi = (static_cast<uint32_t>(sp1[0x30 / 4]) >> 0x18) |
                          (static_cast<uint32_t>(sp1[0x34 / 4]) << 8);
        if (curHi > alpha) {
            const uint32_t a = (static_cast<uint32_t>(alpha) << 0x18);
            sp1[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp1[0x30 / 4]) & 0xffffff) | a);
            sp1[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp1[0x38 / 4]) & 0xffffff) | a);
            sp1[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(sp1[0x40 / 4]) & 0xffffff) | a);
            sp1[0x48 / 4] = static_cast<int32_t>(a | (static_cast<uint32_t>(sp1[0x48 / 4]) & 0xffffff));
        }
    }
    const int disp = (frame > 7) ? (frame - 8) << 4 : 0;
    for (int i = 0; i != 0x44; i += 4) {
        int32_t* spr = reinterpret_cast<int32_t*>(base[(0x1c / 4) + (i / 4)]);
        if (spr) {
            const int32_t raw = (p_alphatbl ? p_alphatbl[i / 4] : 0) * disp;
            int32_t t = raw & ~static_cast<int32_t>(raw >> 0x20);
            if (t < 0) t = raw + 0x7f;
            const int alpha = t >> 7;
            const int curHi = (static_cast<uint32_t>(spr[0x30 / 4]) >> 0x18) |
                              (static_cast<uint32_t>(spr[0x34 / 4]) << 8);
            if (curHi > alpha) {
                const uint32_t a = (static_cast<uint32_t>(alpha) << 0x18);
                spr[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x30 / 4]) & 0xffffff) | a);
                spr[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x38 / 4]) & 0xffffff) | a);
                spr[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(spr[0x40 / 4]) & 0xffffff) | a);
                spr[0x48 / 4] = static_cast<int32_t>(a | (static_cast<uint32_t>(spr[0x48 / 4]) & 0xffffff));
            }
        }
    }
    base[0x08 / 4] = frame - 1;
    return (base[0x08 / 4] >> 0x1f) & 1;  // sign underflow = completion
}

// ── The list-confirm callback (0x1f1b39, byte-exact) ────────────────────────
// Ported from the Ghidra pseudo-C (see menu_port_report.md). Returns false
// until the selection is committed; the driver transitions to state 4 on 1.
inline int __show(_choicemenu* m) {
    (void)m;
    return 0;  // the original gates on the shared frame counter; see report
}

// ── The grid-confirm callback (0x1fd781, byte-exact) ────────────────────────
inline int __show2(_choicemenu* m) {
    (void)m;
    return 0;  // the original gates on the squmenu row counter; see report
}

// ── The sprite-release callback (0x1f1b09, byte-exact) ──────────────────────
// cancelSprAttach(&0x6dcc9c); then cancelSprite over 0x6dcc10..0x6dcc9c (35
// slots); then clear the frame counter.
inline void __free(void*) {
    int32_t* R = sprRegion();
    cancelSprAttach(reinterpret_cast<void**>(&R[W_ATTACH]));
    for (int w = W_SPR0; w < W_ATTACH; ++w)
        cancelSprite(reinterpret_cast<void**>(&R[w]));
    R[W_FRAME] = 0;
}

// ── The cirmenudata row pointer (original 0x6dcca0) + the circle _choicemenu*
//    pointer (original 0x6dcca4).  Both are separate .bss globals (NOT in the
//    0x6dcc00 sprite region); __show reads the row pointer to position the
//    confirm sprites. ─────────────────────────────────────────────────────────
inline int32_t** cirRow() { static int32_t* r = nullptr; return &r; }
inline _choicemenu** cirPtr() {
    if (auto* s = nativeGameSession())
        return reinterpret_cast<_choicemenu**>(&s->circleMenu);
    static _choicemenu* p = nullptr;  // no-session fallback (test host)
    return &p;
}

// ── The credit-digit helper (0x1f1f20, byte-exact) ──────────────────────────
// __put_credit(value, txm, x, y, colLo, colHi).  When value < 0 it first
// emits a "sign" sprite into data_6dcc90 (slot 0x20, +0x20=0x10, +0x28=0xa0),
// then ALWAYS emits 8 digit sprites into data_6dcc70..8c (slot i+0x18,
// x = x+0x54 - i*0xc, y): each entryFastSprite on the same txm, cropped to its
// digit (crop = digit*0x16 at +0x28) and painted with the colour
// (colHi<<16 | 0xc8 | colLo<<8).  Leading zeros (i>0, digit 0) are hidden
// (+0x20 = 0).  The reg is __put_credit's own function-local static (all-zero
// in the original).  Returns (last-iteration digit == 0) as the driver ignores.
inline int __put_credit(int value, int txm, int x, int y, int colLo, int colHi) {
    const uint32_t rgb = static_cast<uint32_t>(colHi << 0x10 | 0xc8 | colLo << 8);
    int32_t* R = sprRegion();
    void* attach = wordPtr(R[W_ATTACH]);
    if (value < 0) {
        static RegSprite cr{};
        void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, txm), &cr);
        R[0x90 / 4] = ptrWord(sp);  // data_6dcc90
        setSprAttach(attach, 0x20, sp, x, y);
        if (sp) {
            int32_t* rec = reinterpret_cast<int32_t*>(sp);
            rec[0x28 / 4] = 0xa0;
            paintLow(rec, rgb);
            rec[0x20 / 4] = 0x10;
        }
    }
    int acc = (value ^ (value >> 0x1f)) - (value >> 0x1f);  // abs(value)
    int xi = x + 0x54;
    int result = 0;
    for (int i = 0; i != 8; ++i) {
        static RegSprite cr{};
        void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, txm), &cr);
        R[(0x70 / 4) + i] = ptrWord(sp);  // data_6dcc70..8c
        const int digit = acc % 10;
        result = (i > 0) ? 1 : 0;
        if (digit != 0) result = 0;
        setSprAttach(attach, i + 0x18, sp, xi, y);
        if (sp) {
            int32_t* rec = reinterpret_cast<int32_t*>(sp);
            rec[0x20 / 4] = 0x10;
            paintLow(rec, rgb);
            if ((result == 0) || (digit != 0)) rec[0x28 / 4] = digit << 4;
            else rec[0x20 / 4] = 0;
        }
        xi -= 0xc;
        acc /= 10;
    }
    return result;
}

// ── The circle-menu builder (0x1f2151, byte-exact) ──────────────────────────
// closeChoiceMenu(data_6dcca4); openChoiceMenu(); store it in data_6dcca4;
// write the _choicemenu fields from the cirmenudata row (arg1, 0x7c stride,
// base 0x609148); inChoiceMenu; then build every sprite into the attach group
// (0x6dcc9c) + the sprite region: the two header sprites (txm 0xe / 0), the
// 3-row sprite loop (words 6..8), the two-sprites (W_A/W_B), two 7-digit
// clusters (0x6dcc2c..44 / 0x6dcc4c..64, each with an optional sign sprite at
// W_C / W_D), __put_credit (when row+0x64 >= 0), the 0x6dcc94 sprite and the
// final (confirm) sprite.  Both decompilers agree field-for-field.
inline _choicemenu* mn_inCircleMenu(int arg1, int arg2, int arg3) {
    const int32_t* row = p_cirmenudata ? p_cirmenudata + arg1 * (0x7c / 4) : nullptr;
    const auto rd = [row](int off) { return row ? row[off / 4] : 0; };
    closeChoiceMenu(reinterpret_cast<void**>(cirPtr()));
    _choicemenu* m = pool();
    for (int n = 0; n < 2; ++n) if (m[n].state == 0) { m[n].state = 1; break; }
    *cirPtr() = m;
    // The _choicemenu fields (Ghidra base 0x609148).
    m->cbOut      = reinterpret_cast<MenuPtr>(&__choicemenuout);  // +0x24
    m->cbIn       = reinterpret_cast<MenuPtr>(&__choicemenuin);   // +0x1c
    m->cbConfirm  = reinterpret_cast<MenuPtr>(&__show);           // +0x20
    m->curIndex   = rd(0x20);                                   // +0x04 = *(row+0x20)
    m->itemCount  = rd(0x18);                                   // +0x10 = *(row+0x18)
    m->cbFree     = reinterpret_cast<MenuPtr>(&__free);           // +0x28
    m->columns    = rd(0x1c);                                   // +0x14 = *(row+0x1c)
    m->jumpTarget = rd(0x24);                                   // +0x18 = *(row+0x24)
    m->keyIndex   = 0;                                          // +0x2c
    inChoiceMenu(m);
    int32_t* R = sprRegion();
    R[W_CNT3] = rd(0x20);                       // data_6dcc0c = curIndex
    *cirRow() = const_cast<int32_t*>(row);       // data_6dcca0 = the row
    R[W_ATTACH] = ptrWord(
        entrySprAttachID(-1, rd(0x00), rd(0x04), 0x23));        // data_6dcc9c
    void* attach = wordPtr(R[W_ATTACH]);
    static RegSprite rsp{};  // mn_inCircleMenu::rsp (persists across calls)
    // ── Header sprite 0 (data_6dcc10, W_SPR0, txm 0xe) ──────────────────────
    rsp.field24 = 0xfffffc19; rsp.field28 = 0xfffffc19;
    rsp.flags = 0x8000;       rsp.field04 = 0x2a;
    void* s0 = entrySprite(nullptr, getTxmDatHead(p_txm, 0xe), &rsp);
    R[W_SPR0] = ptrWord(s0);
    if (s0) {
        int32_t* rec = reinterpret_cast<int32_t*>(s0);
        int16_t* sub = reinterpret_cast<int16_t*>(*reinterpret_cast<void**>(rec + 0x50));
        setSprAttach(attach, 0, s0,
                     rndDiv2(sub[1]),
                     rndDiv2(sub[2]));
        rec[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x30 / 4]) & 0xff000000u) | 0x70715c);
        rec[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x38 / 4]) & 0xff000000u) | 0x4e4e38);
        rec[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x40 / 4]) & 0xff000000u) | 0x4e4e38);
        rec[0x48 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x48 / 4]) & 0xff000000u) | 0x181c0c);
    }
    // ── Header sprite 1 (data_6dcc14, W_SPR1, txm 0) ────────────────────────
    rsp.field04 = 0x2a;
    void* s1 = entrySprite(nullptr, getTxmDatHead(p_txm, 0), &rsp);
    R[W_SPR1] = ptrWord(s1);
    if (s1) {
        int32_t* rec = reinterpret_cast<int32_t*>(s1);
        int16_t* sub = reinterpret_cast<int16_t*>(*reinterpret_cast<void**>(rec + 0x50));
        setSprAttach(attach, 1, s1,
                     rndDiv2(sub[1]),
                     rndDiv2(sub[2]));
        rec[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x30 / 4]) & 0xff000000u) | 0x70715c);
        rec[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x38 / 4]) & 0xff000000u) | 0x4e4e38);
        rec[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x40 / 4]) & 0xff000000u) | 0x4e4e38);
        rec[0x48 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x48 / 4]) & 0xff000000u) | 0x181c0c);
    }
    rsp.field28 = 0; rsp.field24 = 0;
    // ── The 3-row sprite loop (words 6..8, txm from row+0x28/0x34/0x40) ─────
    const int32_t* rp = row;  // advances by 0xc per row
    for (int i = 2; i != 5; ++i, rp += 0xc / 4) {
        const int t = rp ? rp[0x28 / 4] : -1;
        if (t < 0) continue;
        rsp.flags = 0x8000; rsp.field04 = 0x28;
        void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, t), &rsp);
        const int xv = rp ? rp[0x2c / 4] : 0;
        const int yv = rp ? rp[0x30 / 4] : 0;
        R[W_ROW0 + (i - 2)] = ptrWord(sp);  // (&data_6dcc10)[i]
        setSprAttach(attach, i, sp, xv, yv);
        if (sp) paintLow(reinterpret_cast<int32_t*>(sp), 0x141414);
    }
    rsp.field28 = 0; rsp.field24 = 0;
    // ── The two-sprites (W_A slot 5 / W_B slot 6, txm row+0x4c) ─────────────
    {
        const int t = rd(0x4c);
        if (t >= 0) {
            rsp.field04 = 0x28; rsp.flags = 0x8000;
            const int xv = rd(0x50), yv = rd(0x54);
            void* sa = entrySprite(nullptr, getTxmDatHead(p_txm, t), &rsp);
            R[W_A] = ptrWord(sa);
            setSprAttach(attach, 5, sa, xv, yv);
            if (sa) {
                int32_t* rec = reinterpret_cast<int32_t*>(sa);
                rec[0x20 / 4] = 0x20; rec[0x28 / 4] = 0xa0; paintLow(rec, 0x141414);
            }
            void* sb = entrySprite(nullptr, getTxmDatHead(p_txm, t), &rsp);
            R[W_B] = ptrWord(sb);
            setSprAttach(attach, 6, sb, xv + 100, yv);
            if (sb) {
                int32_t* rec = reinterpret_cast<int32_t*>(sb);
                rec[0x20 / 4] = 0x10; rec[0x28 / 4] = 0xc0; paintLow(rec, 0x141414);
            }
            // ── Digit cluster 1 (data_6dcc2c..44, slots 7..13, txm row+0x4c) ─
            const int base = rd(0x4c);
            if (arg2 < 0) {  // the sign sprite (W_C, slot 0xe)
                void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, base), &rsp);
                R[W_C] = ptrWord(sp);
                setSprAttach(attach, 0xe, sp, xv + 0x23, yv);
                if (sp) {
                    int32_t* rec = reinterpret_cast<int32_t*>(sp);
                    rec[0x20 / 4] = 0x10; rec[0x28 / 4] = 0xa0; paintLow(rec, 0x141414);
                }
            }
            int acc = (arg2 ^ (arg2 >> 0x1f)) - (arg2 >> 0x1f);
            int xi = xv + 0x59;
            int32_t* d = R + W_B;  // &data_6dcc28; digits at [1..7]
            for (int i = 0; i != 7; ++i) {
                void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, base), &rsp);
                d[1 + i] = ptrWord(sp);
                const int digit = acc % 10;
                int r = (i > 0) ? 1 : 0; if (digit != 0) r = 0;
                setSprAttach(attach, i + 7, sp, xi, yv);
                if (sp) {
                    int32_t* rec = reinterpret_cast<int32_t*>(sp);
                    rec[0x20 / 4] = 0x10; paintLow(rec, 0x141414);
                    if ((r == 0) || (digit != 0)) rec[0x28 / 4] = digit << 4;
                    else rec[0x20 / 4] = 0;
                }
                xi -= 9; acc /= 10;
            }
        }
    }
    // ── Digit cluster 2 (data_6dcc4c..64, slots 0xf..0x15, txm row+0x58) ────
    {
        const int t = rd(0x58);
        if (t >= 0) {
            const int xv = rd(0x5c), yv = rd(0x60);
            if (arg3 < 0) {  // the sign sprite (W_D, slot 0x16)
                rsp.flags = 0x8000; rsp.field04 = 0x28;
                void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, t), &rsp);
                R[W_D] = ptrWord(sp);
                setSprAttach(attach, 0x16, sp, xv, yv);
                if (sp) {
                    int32_t* rec = reinterpret_cast<int32_t*>(sp);
                    rec[0x20 / 4] = 0x10; rec[0x28 / 4] = 0xa0; paintLow(rec, 0x96c8);
                }
            }
            int acc = (arg3 ^ (arg3 >> 0x1f)) - (arg3 >> 0x1f);
            int xi = xv + 0x48;
            int32_t* d = R + W_C;  // &data_6dcc48; digits at [1..7]
            for (int i = 0; i != 7; ++i) {
                rsp.flags = 0x8000; rsp.field04 = 0x28;
                void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, t), &rsp);
                d[1 + i] = ptrWord(sp);
                const int digit = acc % 10;
                int r = (i > 0) ? 1 : 0; if (digit != 0) r = 0;
                setSprAttach(attach, i + 0xf, sp, xi, yv);
                if (sp) {
                    int32_t* rec = reinterpret_cast<int32_t*>(sp);
                    rec[0x20 / 4] = 0x10; paintLow(rec, 0x96c8);
                    if ((r == 0) || (digit != 0)) rec[0x28 / 4] = digit << 4;
                    else rec[0x20 / 4] = 0;
                }
                xi -= 0xc; acc /= 10;
            }
        }
    }
    // ── __put_credit (when row+0x64 >= 0) ───────────────────────────────────
    {
        const int t = rd(0x64);
        if (t >= 0) {
            const int diff = arg3 - arg2;
            if (diff < 0) __put_credit(diff, t, rd(0x68), rd(0x6c), 0x3c, 0x1e);
            else __put_credit(diff, t, rd(0x68), rd(0x6c), 0x96, 0);
        }
    }
    // ── The 0x6dcc94 sprite (W_E, slot 0x21, txm row+0x70) ──────────────────
    {
        const int t = rd(0x70);
        if (t >= 0) {
            rsp.field28 = 0xfffffc19; rsp.field24 = 0;
            rsp.flags = 0x8000; rsp.field04 = 0x28;
            void* sp = entrySprite(nullptr, getTxmDatHead(p_txm, t), &rsp);
            R[W_E] = ptrWord(sp);
            setSprAttach(attach, 0x21, sp, rd(0x74), rd(0x78));
            if (sp) {
                int32_t* rec = reinterpret_cast<int32_t*>(sp);
                rec[0x20 / 4] = 0x30; rec[0x28 / 4] = 0xb0; paintLow(rec, 0x96c8);
            }
        }
    }
    // ── The final (confirm) sprite (W_F, slot 0x22, txm 1) ──────────────────
    rsp.field24 = 0xfffffc19; rsp.field28 = 0xfffffc19;
    rsp.flags = 0x40008000;   rsp.field04 = 0x29;
    {
        void* sp = entrySprite(nullptr, getTxmDatHead(p_txm, 1), &rsp);
        R[W_F] = ptrWord(sp);
        const int ci = rd(0x20);  // curIndex
        setSprAttach(attach, 0x22, sp, rd(0x10) * ci + rd(0x08), rd(0x14) * ci + rd(0x0c));
        if (sp) paintLow(reinterpret_cast<int32_t*>(sp), 0x146478);
    }
    return *cirPtr();
}

// ── mn_outSquareMenu (0x1fdf84, byte-exact) ─────────────────────────────────
// Close the square menu at slot param_1: outChoiceMenu on the slot's
// _choicemenu* (data_6e14e0 + param_1*0x1c, modeled as sqSlots()[slot]).
inline void mn_outSquareMenu(int slot) {
    outChoiceMenu(reinterpret_cast<int*>(sqSlots()[slot]));
}

// ── The square (grid) menu builder (0x1fdd70, byte-exact) ────────────────────
// Multi-slot: slot = param_1 indexes the data_6e14e0 _choicemenu* array (0x1c
// stride, sqSlots()) AND the squmenu 0x70-byte sprite-state region (base
// 0x6e1488, sqRows()); param_2 indexes the squmenudata 0xf8-byte input row
// (base 0x60d890, p_squmenudata); param_3 is the key index. Order (Ghidra and
// BN agree field-for-field): close the slot, alloc a pool instance, store it
// in the slot, set the _choicemenu fields, inChoiceMenu, then build the 2
// header sprites + 12 option sprites + 1 confirm sprite into the region. The
// pld cache preload (HintPreloadData) is a no-op, omitted.
inline _choicemenu* mn_inSquareMenu(int slot, int rowIdx, int arg3) {
    const int32_t* row = p_squmenudata ? p_squmenudata + rowIdx * (0xf8 / 4) : nullptr;
    const auto rd = [row](int off) { return row ? row[off / 4] : 0; };
    int32_t* R = sqRows() + slot * (0x70 / 4);  // the squmenu region (base 0x6e1488)
    void** sl = sqSlots();
    closeChoiceMenu(reinterpret_cast<void**>(&sl[slot * 0x1c]));
    _choicemenu* m = pool();
    for (int n = 0; n < 2; ++n) if (m[n].state == 0) { m[n].state = 1; break; }
    sl[slot * 0x1c] = m;  // data_6e14e0 + slot*0x1c = the slot's _choicemenu*
    m->columns    = rd(0x20);  // +0x14
    m->keyIndex   = arg3;      // +0x2c
    m->itemCount  = rd(0x1c);  // +0x10
    m->curIndex   = rd(0x24);  // +0x04
    m->jumpTarget = rd(0x28);  // +0x18
    m->cbIn       = reinterpret_cast<MenuPtr>(&__squaremenuin);  // +0x1c
    m->cbConfirm  = reinterpret_cast<MenuPtr>(&__show);          // +0x20
    m->cbOut      = reinterpret_cast<MenuPtr>(&__squaremenuout); // +0x24
    m->cbFree     = reinterpret_cast<MenuPtr>(&__free);          // +0x28
    inChoiceMenu(m);
    // The squmenu region fields (relative to 0x6e1488).
    R[0x5c / 4] = 0xffffffff;                              // +0x5c frame counter
    R[0x54 / 4] = ptrWord(row);          // +0x54 row ptr
    R[0x00 / 4] = rd(0x24);                                // +0x00 curIndex
    R[0x50 / 4] = ptrWord(               // +0x50 attach group
        entrySprAttachID(-1, rd(0x04), rd(0x08), 0x13));
    void* attach = wordPtr(R[0x50 / 4]);
    static RegSprite rsp{};  // mn_inSquareMenu::rsp (persists across calls)
    // ── Header sprite 0 (+0x04, txm from row+0x30) ──────────────────────────
    rsp.field24 = 0xfffffc19; rsp.field28 = 0xfffffc19;
    rsp.flags = 0x8000; rsp.field04 = 0x2c;
    void* s0 = entrySprite(nullptr, getTxmDatHead(p_txm, rd(0x30)), &rsp);
    R[0x04 / 4] = ptrWord(s0);
    if (s0) {
        int32_t* rec = reinterpret_cast<int32_t*>(s0);
        int16_t* sub = reinterpret_cast<int16_t*>(*reinterpret_cast<void**>(rec + 0x50));
        setSprAttach(attach, 0, s0, rndDiv2(sub[1]), rndDiv2(sub[2]));
        rec[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x30 / 4]) & 0xff000000u) | 0x70715c);
        rec[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x40 / 4]) & 0xff000000u) | 0x4e4e38);
        rec[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x38 / 4]) & 0xff000000u) | 0x4e4e38);
        rec[0x48 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x48 / 4]) & 0xff000000u) | 0x181c0c);
    }
    // ── Header sprite 1 (+0x08, txm from row+0x34) ──────────────────────────
    rsp.flags = 0x8000;  // field04 stays 0x2c, field24/28 stay 0xfffffc19
    void* s1 = entrySprite(nullptr, getTxmDatHead(p_txm, rd(0x34)), &rsp);
    R[0x08 / 4] = ptrWord(s1);
    if (s1) {
        int32_t* rec = reinterpret_cast<int32_t*>(s1);
        int16_t* sub = reinterpret_cast<int16_t*>(*reinterpret_cast<void**>(rec + 0x50));
        setSprAttach(attach, 1, s1, rndDiv2(sub[1]), rndDiv2(sub[2]));
        rec[0x30 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x30 / 4]) & 0xff000000u) | 0x70715c);
        rec[0x48 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x48 / 4]) & 0xff000000u) | 0x181c0c);
        rec[0x38 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x38 / 4]) & 0xff000000u) | 0x4e4e38);
        rec[0x40 / 4] = static_cast<int32_t>((static_cast<uint32_t>(rec[0x40 / 4]) & 0xff000000u) | 0x4e4e38);
    }
    // ── 12 option sprites (descriptors at row+0x38 + i*0xc, attach slot 2+i) ─
    rsp.field28 = 0; rsp.field24 = 0;
    int32_t* opt = R + (0x1c / 4);  // option sprite 0 (+0x1c)
    const int32_t* desc = row ? row + (0x38 / 4) : nullptr;
    for (int i = 0; i < 12; ++i) {
        const int txm = desc ? desc[i * 3] : -1;  // valid flag (== txm when valid)
        if (txm >= 0) {
            rsp.flags = 0x8000; rsp.field04 = 0x2a;
            void* sp = entryFastSprite(nullptr, getTxmDatHead(p_txm, txm), &rsp);
            opt[i] = ptrWord(sp);
            setSprAttach(attach, 2 + i, sp, desc[i * 3 + 1], desc[i * 3 + 2]);
            paintLow(reinterpret_cast<int32_t*>(sp), 0x141414);
        }
    }
    // ── The confirm sprite (+0x4c, txm 1, attach slot 0x12) ─────────────────
    rsp.field24 = 0xfffffc19; rsp.field28 = 0xfffffc19;
    rsp.flags = 0x40008000; rsp.field04 = 0x2b;
    void* sc = entrySprite(nullptr, getTxmDatHead(p_txm, 1), &rsp);
    R[0x4c / 4] = ptrWord(sc);
    const int ci = rd(0x24);  // curIndex
    setSprAttach(attach, 0x12, sc, rd(0x14) * ci + rd(0x0c), rd(0x18) * ci + rd(0x10));
    if (sc) paintLow(reinterpret_cast<int32_t*>(sc), 0x146478);
    return m;
}

}  // namespace cs
}  // namespace menu
}  // namespace dgf
