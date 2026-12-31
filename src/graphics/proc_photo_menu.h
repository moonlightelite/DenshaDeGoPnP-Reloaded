// src/graphics/proc_photo_menu.h — procPhotoMenu (0x1fb2a8) — the photo-gallery
// viewer: a 10-state machine browsing up to 44 images through the BgPic
// 6-slot crossfade, with a rainbow vertex-color highlight over the thumbnail
// sprites and 20/100-frame proc_time fade windows.
//
// Source of truth: Ghidra program `dgf`, full 226-line decompile + the raw
// Thumb-2 disassembly (357 instrs) cross-checked instruction-by-instruction.
// Brief: local/research/layer_briefs/procPhotoMenu.md. Where the brief and the
// decompile disagreed, the decompile won; the two discrepancies are flagged
// inline below (next-nav -> state 2, and the exact fade thresholds).
//
// Structure (0x6df32c-based globals; r4 = 0x6df32c in the original):
//   photo_states @ 0x6df3c8 (5 words):
//     +0x00 state   0=off, 1=layout, 2=fade-in, 3=active nav, 6=close fade,
//                   8=close-done (terminal here), 9=zoom-return fade,
//                   10=zoom-open fade; 4/5/7 fall to the outer default.
//     +0x04 zoom substate (0=normal, 1=zoomed)
//     +0x08 cmd-5 edge latch (zoom toggle guard)
//     +0x0c exit reason written before state 6 (1 = menuSe(3) path,
//                   2 = menuSe(2) path)
//     +0x10 current photo index 0..0x2b, wrap-around
//     +0x14 nav flag, cleared to 0 on every nav move
//   proc_time (function-local static) @ 0x6df3e0 — fade/transition counters.
//   DAT_006df3bc — highlight sprite count; DAT_006df338 — sprite-handle table.
//   _TP_photo_sp @ 0x6df3c4 — per-sprite palette index at i*0x18+0x14.
//   _T_color_photosel — rainbow palette: entry k at k*0x10, ints +0/+4/+8 =
//     B/G/R of the cycle (base 0x42f9f0, reads at +0x2f0+k*0x10 => 0x432ce0).
//   _T_photo_image — int[44] photo image ids; _T_train_photo (0x42fa20) —
//     44 records of 0xc bytes, the nav flag lives in the +8 word.
//   _TP_photo_at @ 0x6df3c0 — layout ints [0]/[1] default arrow pos,
//     [2]/[3] zoomed arrow pos, [4] Free_Attach count.
//   photo_attach @ 0x6df32c — the attach command object.
//   Photo_Keyproc[getIsDencon()] @ 0x432d20 — key dispatch fn-ptr table.
//
// Decompile-verified quirks locked by the test:
//   * ALL FOUR paint loops (states 2/6/9/10) walk the handle table with a
//     PRE-increment: first Paint_Color target is DAT_006df338+4, i.e.
//     handles[1..count], while the palette walk runs sp[0..count-1]
//     (literal at 0x1fb688 = 0x6df338; state 2/6 compute the same base via
//     0x6df32c+0xc — identical semantics).
//   * Nav wrap (prev: idx<0 -> 0x2b, next: idx>0x2b -> 0) breaks out
//     UNCONDITIONALLY: the wrapped-to photo's flag is never checked.
//   * Next-nav (cmd 2) falls into the case-1 reposition block -> state = 2
//     (a fresh fade-in). THE BRIEF SAYS STATE STAYS 3 — decompile wins.
//   * Fade thresholds (t = proc_time on entry to the frame):
//       state 2 : transition when t > 0x14 (old value; 22 frames from 0)
//       state 9 : transition when t+1 > 0x13 (t >= 0x13; 20 frames)
//       state 10: transition when t+1 > 0x14 (t >= 0x14; 21 frames)
//       state 6 : transition when t+1 >= 100 (t >= 99; 100 frames) -> state 8
//     and the store order is proc_time = t+1 FIRST, then overwritten with 0
//     on transition (invisible in the mirror, kept in the comments).
//   * The latch gate (cmd5Latch != 1) applies ONLY to states 2 and 6; states
//     9/10 paint unconditionally.
//   * Alpha is (value * 0x6000000) mod 2^32 — state 6 at t=0 yields
//     100*0x6000000 = 0x58000000 (truncated), NOT a full-bright frame.
//   * cmd 7 calls cancelMenuPadPut itself and returns; cmd 8 falls into the
//     shared tail cancelMenuPadPut — exactly one cancel on both paths. cmd 7
//     additionally runs onBgWord + _com_autobgpic_menu; cmd 8 does not.
//
// Callee seams (contract rule 2): getIsDencon / set_introphoto_init /
// Position_Set / Paint_Color / Free_Attach / _com_autobgpic_menu /
// Entry_PhotoMenuSprite (landed stub) / menuSe / com_entryBgPic /
// com_setBgPicRGB / com_cancelBgPic / onBgWord are landed — called directly.
// initMenuPadPut (0x1efbec) / entryMenuPadPut (0x1efcb8) / cancelMenuPadPut
// (0x1efd9c) are not ported anywhere (grep-verified) -> bindable function
// pointers + BindMenuPadPut. Photo_Keyproc is an unported fn-ptr table ->
// mirrored as PhotoMenuState::keyprocTab[getIsDencon()].

#pragma once

#include "../gamelogic/native_ports.h"  // getIsDencon, set_introphoto_init,
                                        // Position_Set, Paint_Color,
                                        // Free_Attach, _com_autobgpic_menu,
                                        // Entry_PhotoMenuSprite (stub)
#include "../render/bg_renderer.h"      // com_entryBgPic/com_setBgPicRGB/
                                        // com_cancelBgPic/onBgWord
#include "../sound/sound.h"             // menuSe
#include <cstdint>
#include <cstring>

namespace dgf {

// State mirrors for procPhotoMenu (contract rule 3: no new GameState fields
// this pass). All fields below would fold into GameState later — see the
// port report.
struct PhotoMenuState {
    // photo_states @ 0x6df3c8
    int state = 0;        // +0x00 _0_4_
    int zoomSub = 0;      // +0x04 _4_4_ (0=normal, 1=zoomed)
    int cmd5Latch = 0;    // +0x08 _8_4_ (cmd-5 edge latch)
    int exitReason = 0;   // +0x0c _12_4_ (1=menuSe(3) exit, 2=menuSe(2) exit)
    int photoIndex = 0;   // +0x10 _16_4_ (0..0x2b)
    int navFlag = 0;      // +0x14 _20_4_ (cleared on nav)
    // _ZZ13procPhotoMenuvE9proc_time @ 0x6df3e0
    int procTime = 0;
    // Highlight-sprite machinery: DAT_006df3bc / DAT_006df338 / _TP_photo_sp /
    // _T_color_photosel. The original handle words are 4-byte sprite pointers
    // walked with a +4 stride from DAT_006df338+4; mirrored as a native
    // pointer array (one entry per slot, walked [1..count]).
    int spriteCount = 0;                       // DAT_006df3bc
    void* const* spriteHandles = nullptr;      // DAT_006df338 (walked [1..count])
    const unsigned char* photoSp = nullptr;    // _TP_photo_sp (int at i*0x18+0x14)
    const unsigned char* colorPhotosel = nullptr; // _T_color_photosel (ints at k*0x10+{0,4,8} = B/G/R)
    // _T_photo_image (int[44])
    int photoImage[44] = {};
    // _T_train_photo: 44 records of 0xc bytes; procPhotoMenu only ever reads
    // the +8 word of each record (prev scan [ptr-4], next scan [ptr+0x14]),
    // so the mirror keeps just that flag word per photo.
    int trainPhotoFlag[44] = {};
    // _TP_photo_at @ 0x6df3c0
    int at[5] = {};
    // photo_attach @ 0x6df32c — the _commandattach object; +0x08 sprattach
    // slot, +0x0c sprmove slot (the move entry also carries the Position_Set
    // target fields +0x24/+0x28/+0x34).
    unsigned char photoAttach[0x40] = {};
    // Photo_Keyproc[getIsDencon()] @ 0x432d20 — unported key dispatch; the
    // port indexes it by getIsDencon() exactly like the original.
    int (*keyprocTab[8])() = {};
};

// ps2-sdk-style menu-pad prompt controls (0x1efbec / 0x1efcb8 / 0x1efd9c) —
// not ported anywhere; bindable seams. Null guards are port-side seam hygiene;
// the original calls them unconditionally.
inline void (*menuPadInitPutFn)()   = nullptr;
inline void (*menuPadEntryPutFn)(int) = nullptr;
inline void (*menuPadCancelPutFn)() = nullptr;
inline void BindMenuPadPut(void (*initFn)(), void (*entryFn)(int), void (*cancelFn)()) {
    menuPadInitPutFn = initFn;
    menuPadEntryPutFn = entryFn;
    menuPadCancelPutFn = cancelFn;
}

// _TP_photo_sp[i*0x18 + 0x14] — the palette-type index of sprite i (int read).
inline int photoMenuSpPalIdx(const PhotoMenuState& st, int i) {
    int v = 0;
    std::memcpy(&v, st.photoSp + i * 0x18 + 0x14, 4);
    return v;
}

// Paint_Color word for palette byte-offset poff:
//   (w[+8] << 16) | (w[+4] << 8) | w[+0] | alpha   (all 32-bit, ARM lsl/orr)
inline uint32_t photoMenuSelColor(const PhotoMenuState& st, int poff, uint32_t alpha) {
    uint32_t b = 0, g = 0, r = 0;
    std::memcpy(&b, st.colorPhotosel + poff, 4);
    std::memcpy(&g, st.colorPhotosel + poff + 4, 4);
    std::memcpy(&r, st.colorPhotosel + poff + 8, 4);
    return (r << 16) | (g << 8) | b | alpha;
}

// The shared highlight loop (DAT_006df3bc iterations): sprite handle from
// DAT_006df338 walked with the pre-increment (handles[1..count]), palette
// index from _TP_photo_sp[i*0x18+0x14] * 0x10.
inline void photoMenuPaintAll(PhotoMenuState& st, uint32_t alpha) {
    if (!(0 < st.spriteCount)) return;
    int i = 0;
    do {
        const int poff = photoMenuSpPalIdx(st, i) * 0x10;
        Paint_Color(static_cast<char*>(st.spriteHandles[i + 1]) + 0x18,
                    photoMenuSelColor(st, poff, alpha));
        ++i;
    } while (i < st.spriteCount);
}

// ── procPhotoMenu (0x1fb2a8) — the photo-gallery viewer ─────────────────────
inline void procPhotoMenu(PhotoMenuState& st) {
    if (st.state == 0) return;                       // 0x1fb2b4/0x1fb2b8
    switch (st.state) {                              // 0x1fb2bc tbh dispatch
    case 1:
    nav_reposition:                                  // 0x1fb3ca (next-nav goto target)
        Position_Set(st.photoAttach, st.at[0], st.at[1]);
        st.state = 2;
        return;
    case 2:                                          // fade-in
        if (st.cmd5Latch != 1)
            photoMenuPaintAll(st, static_cast<uint32_t>(st.procTime) * 0x6000000u);
        {   // shared 0x14 tail (state-2 variant: compares the OLD proc_time)
            const int t = st.procTime;
            st.procTime = t + 1;
            if (0x14 < t) { st.state = 3; st.procTime = 0; }
        }
        return;
    case 3: {                                        // active nav
        const int cmd = st.keyprocTab[getIsDencon()]();   // 0x1fb47c blx r3
        switch (cmd) {
        case 1: {                                    // prev
            menuSe(2);
            st.navFlag = 0;
            int idx = st.photoIndex;
            for (;;) {
                idx -= 1;
                if (idx < 0) { idx = 0x2b; break; }  // wrap: taken unconditionally
                if (st.trainPhotoFlag[idx] != 0) break;
            }
            st.photoIndex = idx;
            com_entryBgPic(2, st.photoImage[idx], 0);
            com_setBgPicRGB(0x80, 0x80, 0x80);
            Free_Attach(st.photoAttach, st.at[4]);
            Entry_PhotoMenuSprite(0);
            Position_Set(st.photoAttach, st.at[0], st.at[1]);
            return;
        }
        case 2: {                                    // next
            menuSe(2);
            st.navFlag = 0;
            int idx = st.photoIndex;
            for (;;) {
                idx += 1;
                if (0x2b < idx) { idx = 0; break; }  // wrap: taken unconditionally
                if (st.trainPhotoFlag[idx] != 0) break;
            }
            st.photoIndex = idx;
            com_entryBgPic(2, st.photoImage[idx], 0);
            com_setBgPicRGB(0x80, 0x80, 0x80);
            Free_Attach(st.photoAttach, st.at[4]);
            Entry_PhotoMenuSprite(0);
            goto nav_reposition;                 // falls into the case-1 block:
        }                                        // state = 2 (decompile-verified)
        case 5:                                  // zoom toggle
            if (st.cmd5Latch != 0) {             // second press
                st.cmd5Latch = 0;
                if (st.zoomSub == 1) { st.zoomSub = 0; st.state = 9; }
                if (menuPadInitPutFn) menuPadInitPutFn();
                if (menuPadEntryPutFn) menuPadEntryPutFn(0x11);
                return;
            }
            st.cmd5Latch = 1;                    // first press
            if (st.zoomSub == 0) { st.zoomSub = 1; st.state = 10; }
            if (menuPadCancelPutFn) menuPadCancelPutFn();
            return;
        case 7:                                  // exit, cancel-style
            menuSe(3);
            set_introphoto_init(st.photoIndex);
            Position_Set(st.photoAttach, st.at[2], st.at[3]);
            st.exitReason = 1;
            st.state = 6;
            com_cancelBgPic(2);
            if (menuPadCancelPutFn) menuPadCancelPutFn();
            onBgWord();
            _com_autobgpic_menu();
            return;
        case 8:                                  // exit, decide-style
            menuSe(2);
            set_introphoto_init(st.photoIndex);
            Position_Set(st.photoAttach, st.at[2], st.at[3]);
            st.exitReason = 2;
            st.state = 6;
            com_cancelBgPic(2);
            if (menuPadCancelPutFn) menuPadCancelPutFn();   // shared tail
            return;
        default:
            return;
        }
    }
    case 6:                                          // close fade-out
        if (st.cmd5Latch != 1)
            photoMenuPaintAll(st, static_cast<uint32_t>(100 - st.procTime) * 0x6000000u);
        if (st.procTime + 1 < 100) { st.procTime = st.procTime + 1; return; }
        st.state = 8;
        st.procTime = 0;
        return;
    case 9:                                          // zoom-return fade-in
        photoMenuPaintAll(st, static_cast<uint32_t>(st.procTime) * 0x6000000u);
        if (0x13 < st.procTime + 1) { st.state = 3; st.procTime = 0; return; }
        st.procTime = st.procTime + 1;
        return;
    case 10:                                         // zoom-open fade-out
        photoMenuPaintAll(st, static_cast<uint32_t>(0x14 - st.procTime) * 0x6000000u);
        {   // shared 0x14 tail (state-10 variant: compares t+1)
            const int t = st.procTime;
            st.procTime = t + 1;
            if (0x14 < t + 1) { st.state = 3; st.procTime = 0; }
        }
        return;
    default:                                         // states 4/5/7/11.. never run
        return;
    }
}

}  // namespace dgf
