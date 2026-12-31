// photo_menu.h - the museum's photo ring of the original ("Train introduction" -> decide on a card: SubProc 9 photo_train, mn_photomenu.cpp),
// ported from the original binary (Ghidra and Binary Ninja read side by side for every function below).
//
//   0x1f0490 photo_train (the host's hand-off)      0x1fb23c inPhotoMenu          0x1faff4 Entry_PhotoMenuSprite
//   0x1fb2a8 procPhotoMenu                          0x1fb764 outPhotoMenu         0x1fb78c Destroy_Photomenu
//   0x1fafc0 Photo_Key0 .. 0x1fb1f4 Photo_Key4 (the Photo_Keyproc table 0x42fd20, indexed by getIsDencon())
//   0x1f66e0 set_introphoto_init (the gallery's cursor jumps to the photo the ring ended on)
//
// The page shows one full-screen photograph (BgPic slot 2: com_entryBgPic(2, _T_photo_image[card], 0), tint com_setBgPicRGB(0x80, 0x80, 0x80))
// and, on the right, the card's name plate with its shadow and a second plate (_T_photo_sptrain: four sprites on one attach group that
// slides in from x 760 to x 450 and out again). The decide key steps to the NEXT photograph (the scan skips the cards without a photo),
// the space key (pad bit 0x100) hides / shows the plates (the "zoom": states 10 / 9), cancel (0x40) goes back to the gallery, the aux key
// (0x80) on to the model ring.
//
//   state 1 layout  2 fade in (22 frames)  3 active (Photo_Keyproc[getIsDencon()])  6 close fade (100 frames)  8 done (photo_train routes)
//         9 zoom-return fade (20 frames)  10 zoom-open fade (21 frames)
//   exit reason (photo_states +0xc): 1 cancel -> introduction_train(1), 2 aux key -> model_train(1), 0 -> MMenu_Open(1) (never set by this page)
//
// Keys: the Photo_Key functions read the pad record's EDGE word (denkeyP[0] + 0x34 = d_just, the rising edges DenCopyPadData copied at the start
// of the tick) and, for the master controllers, the F record's (denkeyF + 0x34); on the keyboard (getIsDencon() == 0) only Photo_Key0 runs:
// 0x100 space -> 5, 0x40 cancel -> 7, 0x20 decide -> 2, 0x80 aux -> 8 (checked in this order). The direction keys do nothing here.
//
// Assets: the plates are pages of the US menu pack (DAT_006dca74), the photographs CD files of _FileNameData (ids 29..69 = cddata/2d/bg/*.txm).
#pragma once

#include "intro_menu.h"
#include "../gamelogic/museum_viewer_data.h"

#include <cstdint>
#include <functional>

namespace dgf {
namespace photomenu {

namespace mvd = dgf::museum_viewer_data;
namespace im = dgf::intromenu;

// -- seams to the host --------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> usHead;                  // getTxmDatHead(DAT_006dca74, id)
    std::function<void(int)> sePlay;                   // SePlay (0x20185c)
    std::function<void(int, int, int)> entryBgPic;     // com_entryBgPic(slot, file id, proc row)
    std::function<void(int, int, int)> setBgPicRGB;    // com_setBgPicRGB(r, g, b)
    std::function<void(int)> cancelBgPic;              // com_cancelBgPic(slot)
    std::function<void()> onBgWord;                    // onBgWord (0x1aa8cd)
    std::function<void()> autoBgPicMenu;               // _com_autobgpic_menu (0x1aa728)
    std::function<void()> initMenuPadPut;              // the pad prompt family (initMenuPadPut 0x1efbec / entryMenuPadPut 0x1efcb8 / cancelMenuPadPut 0x1efd9c)
    std::function<void(int)> entryMenuPadPut;
    std::function<void()> cancelMenuPadPut;
};
inline Hooks& hooks() {
    static Hooks h;
    return h;
}

inline void menuSe(int id) {
    if (im::menuSeCode(id) != 0 && hooks().sePlay) hooks().sePlay(im::menuSeCode(id));
}

// -- the host inputs of one tick ----------------------------------------------------------------------------------------------
struct Env {
    uint32_t keyP = 0;       // denkeyP[0] + 0x34: the pad record's rising edges of this tick (0x20 decide, 0x40 cancel, 0x80 aux, 0x100 space ...)
    uint32_t keyF = 0;       // denkeyF[0] + 0x34 (the master controllers' fallback; equal to keyP on the keyboard route)
    int dencon = 0;          // getIsDencon()
};
inline Env& env() {
    static Env e;
    return e;
}

// -- the state ------------------------------------------------------------------------------------------------------------------
struct State {
    // photo_states 0x6df3c8
    int st = 0;              // +0x00: 0 off, 1 layout, 2 fade in, 3 active, 6 close fade, 8 done, 9 zoom-return fade, 10 zoom-open fade
    int zoomSub = 0;         // +0x04: 0 normal, 1 zoomed (the plates hidden)
    int latch = 0;           // +0x08: the space key's toggle latch
    int exitReason = 0;      // +0x0c
    int index = 0;           // +0x10: the card whose photograph is shown (Get_Photono() at the open)
    int navFlag = 0;         // +0x14 (cleared by a step; never read)
    int procTime = 0;        // procPhotoMenu()::proc_time 0x6df3e0
    im::Block attach;        // photo_attach 0x6df32c (+0x10.. the four sprites, +0x90 the sprite count)
    bool opened = false;     // a page is live (between inPhotoMenu and outPhotoMenu)
};
inline State& state() {
    static State s;
    return s;
}

// -- set_introphoto_init (0x1f66e0): the gallery's cursor words follow the card the viewer ended on ---------------------------------
inline void setIntroPhotoInit(int p) {
    im::State& g = im::state();
    int32_t row = p;                              // r1 = p for p >= 0 (the carry of `asr #32`), p + 3 for a negative p
    if (p < 0) row = p + 3;
    g.photono = p;                                // DAT_006dce5c
    int32_t scroll = p - 0xc;                     // DAT_006dce4c
    const bool neg = scroll < 0;
    if (!neg) scroll >>= 2;
    if (neg) scroll = 0;
    g.row = row >> 2;                             // DAT_006dce58
    if (!neg) scroll += 1;
    g.col = p % 4;                                // DAT_006dce54
    g.scroll = scroll;                            // DAT_006dce4c
    g.prevScroll = scroll;                        // DAT_006dce50
}

// -- Photo_Key0..4 (0x1fafc0, 0x1faff0, 0x1fb16c, 0x1fb1b0, 0x1fb1f4): the pad words -> the page's command ------------------------------
inline int photoKey(int dencon, uint32_t p, uint32_t f) {
    const auto has = [](uint32_t w, uint32_t bit) { return (w & bit) != 0; };
    switch (dencon) {
    case 0:   // the keyboard
        if (has(p, 0x100)) return 5;
        if (has(p, 0x40)) return 7;
        if (has(p, 0x20)) return 2;
        if (has(p, 0x80)) return 8;
        return 0;
    case 1:
        return 0;
    case 2:
        if (has(p, 0x100)) return 5;
        if (has(p, 0x80)) return 8;
        if (has(p, 0x40)) return 7;
        if (has(p, 0x20)) return 2;
        return has(f, 0x20) ? 2 : 0;
    case 3:
        if (has(p, 0x100)) return 5;
        if (has(p, 0x40)) return 7;
        if (has(p, 0x20)) return 2;
        if (has(p, 0x80)) return 8;
        return has(f, 0x20) ? 2 : 0;
    case 4:
        if (has(p, 0x100)) return 5;
        if (has(p, 0x40)) return 7;
        if (has(p, 0x20)) return 2;
        if ((p & 0xc) != 0) return 8;
        return has(f, 0x40) ? 2 : 0;
    default:
        return 0;   // Photo_Keyproc has five entries; the original would jump through a stray word
    }
}

// -- Entry_PhotoMenuSprite (0x1faff4): the four sprites of the plate group --------------------------------------------------------
// The colour words are written only when the toggle latch is not 1; a rebuild while the plates are hidden inherits the previous sprite's
// words (0 for the first).
inline void entryPhotoMenuSprite() {
    State& s = state();
    im::Block& b = s.attach;
    RegSprite rs{};
    rs.flags = 0x8000;
    rs.field04 = 0;
    rs.field08 = 1000;
    rs.field0c = -100;
    rs.field10 = 0;
    rs.field14 = 0;
    rs.cropWidth = 0;
    rs.cropHeight = 0;
    rs.field20 = 0x1001;
    rs.field24 = 0x1001;
    rs.field28 = 0;
    const int count = mvd::kPhotoAt[4];
    b.count = count;
    for (void*& p : b.spr) p = nullptr;
    b.attach = entrySprAttachID(-1, mvd::kPhotoAt[2], mvd::kPhotoAt[3], count);
    auto* g = static_cast<dgf::gfx::SprAttachGroup*>(b.attach);
    b.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;   // 0x3e4ccccd
    for (int i = 0; i < count && i < 4; ++i) {
        const int32_t* sp = mvd::kPhotoSp[i];
        rs.field04 = sp[1];
        int texId;
        if (sp[0] == 0) {
            if (s.latch != 1) {
                rs.field10 = int32_t(0x80808080u);
                rs.field14 = 0;
                if ((i & ~2) == 1) {
                    rs.field10 = 0x60404040;
                    rs.field14 = 0;
                }
            }
            texId = mvd::kTrainPhoto[s.index];
        } else {
            if (s.latch != 1) {
                rs.field10 = int32_t(0x80808080u);
                rs.field14 = 0;
                if ((i & ~2) == 1) {
                    rs.field10 = 0x30404040;
                    rs.field14 = 0;
                }
            }
            texId = sp[0];
        }
        void* head = hooks().usHead ? hooks().usHead(texId) : nullptr;
        void* spr = head ? entrySprite(nullptr, head, &rs) : nullptr;
        im::attachSprite(b, i, spr, sp[2], sp[3]);
    }
}

// -- inPhotoMenu (0x1fb23c) ---------------------------------------------------------------------------------------------------------
inline void inPhotoMenu() {
    State& s = state();
    if (hooks().initMenuPadPut) hooks().initMenuPadPut();
    if (hooks().entryMenuPadPut) hooks().entryMenuPadPut(0x11);
    s.index = im::state().photono;                       // Get_Photono()
    if (s.index < 0 || s.index >= 44) s.index = 0;       // (the original indexes the table unchecked)
    if (hooks().entryBgPic) hooks().entryBgPic(2, mvd::kPhotoImage[s.index], 0);
    if (hooks().setBgPicRGB) hooks().setBgPicRGB(0x80, 0x80, 0x80);
    s.zoomSub = 0;
    s.latch = 0;
    entryPhotoMenuSprite();
    s.st = 1;
    s.opened = true;
}

// -- outPhotoMenu (0x1fb764) / Destroy_Photomenu (0x1fb78c) --------------------------------------------------------------------------
inline void outPhotoMenu() {
    State& s = state();
    im::freeAttach(s.attach, mvd::kPhotoAt[4]);
    s.st = 0;
    s.opened = false;
}
// the page leaves before the original frees it (a forced screen change)
inline void freePage() {
    State& s = state();
    if (!s.opened) return;
    im::freeAttach(s.attach, mvd::kPhotoAt[4]);
    s.st = 0;
    s.opened = false;
}

// the plate colours: sprite i of the group takes colour record _TP_photo_sp[i * 0x18 + 0x14], bytes (r, g, b) of the record's first three words,
// the alpha byte comes from the or'd counter word (the multiplication wraps: 6 * n mod 256 in the top byte)
inline void paintAll(const State& s, uint32_t alphaWord) {
    for (int i = 0; i < s.attach.count && i < 4; ++i) {
        const int32_t* c = mvd::kColorPhotosel[mvd::kPhotoSp[i][5]];
        const uint32_t col = (uint32_t(c[2]) << 16) | (uint32_t(c[1]) << 8) | uint32_t(c[0]) | alphaWord;
        im::paint(s.attach.spr[i], col);
    }
}

// the next / previous card that has a photograph (the scan wraps unconditionally: the card it lands on after the wrap is never checked)
inline int scanPrev(int idx) {
    for (;;) {
        idx -= 1;
        if (idx < 0) return 0x2b;
        if (mvd::kTrainPhoto[idx] != 0) return idx;
    }
}
inline int scanNext(int idx) {
    for (;;) {
        idx += 1;
        if (0x2b < idx) return 0;
        if (mvd::kTrainPhoto[idx] != 0) return idx;
    }
}

// -- procPhotoMenu (0x1fb2a8): one menu tick; returns 0 ----------------------------------------------------------------------------------
inline int procPhotoMenu() {
    State& s = state();
    const Env& e = env();
    if (s.st == 0) return 0;
    switch (s.st) {
    case 1:
    nav_reposition:   // 0x1fb3ca (also the target of the next-step command)
        im::positionSet(s.attach, mvd::kPhotoAt[0], mvd::kPhotoAt[1]);
        s.st = 2;
        return 0;
    case 2: {   // fade in
        if (s.latch != 1 && 0 < s.attach.count) paintAll(s, uint32_t(s.procTime) * 0x6000000u);
        const int t = s.procTime;
        s.procTime = t + 1;
        if (0x14 < t) {
            s.st = 3;
            s.procTime = 0;
        }
        return 0;
    }
    case 3: {   // active
        switch (photoKey(e.dencon, e.keyP, e.keyF)) {
        case 1: {   // previous photograph
            menuSe(2);
            s.navFlag = 0;
            s.index = scanPrev(s.index);
            if (hooks().entryBgPic) hooks().entryBgPic(2, mvd::kPhotoImage[s.index], 0);
            if (hooks().setBgPicRGB) hooks().setBgPicRGB(0x80, 0x80, 0x80);
            im::freeAttach(s.attach, mvd::kPhotoAt[4]);
            entryPhotoMenuSprite();
            im::positionSet(s.attach, mvd::kPhotoAt[0], mvd::kPhotoAt[1]);
            return 0;
        }
        case 2:   // next photograph: the plates are rebuilt at their start position and slide in again (state 2)
            menuSe(2);
            s.navFlag = 0;
            s.index = scanNext(s.index);
            if (hooks().entryBgPic) hooks().entryBgPic(2, mvd::kPhotoImage[s.index], 0);
            if (hooks().setBgPicRGB) hooks().setBgPicRGB(0x80, 0x80, 0x80);
            im::freeAttach(s.attach, mvd::kPhotoAt[4]);
            entryPhotoMenuSprite();
            goto nav_reposition;
        case 5:   // the space key
            if (s.latch != 0) {
                int next = s.zoomSub;
                if (s.zoomSub == 1) next = 9;
                s.latch = 0;
                if (s.zoomSub == 1) {
                    s.zoomSub = 0;
                    s.st = next;
                }
                if (hooks().initMenuPadPut) hooks().initMenuPadPut();
                if (hooks().entryMenuPadPut) hooks().entryMenuPadPut(0x11);
                return 0;
            }
            s.latch = 1;
            if (s.zoomSub == 0) {
                s.zoomSub = 1;
                s.st = 10;
            }
            if (hooks().cancelMenuPadPut) hooks().cancelMenuPadPut();
            return 0;
        case 7:   // cancel
            menuSe(3);
            setIntroPhotoInit(s.index);
            im::positionSet(s.attach, mvd::kPhotoAt[2], mvd::kPhotoAt[3]);
            s.exitReason = 1;
            s.st = 6;
            if (hooks().cancelBgPic) hooks().cancelBgPic(2);
            if (hooks().cancelMenuPadPut) hooks().cancelMenuPadPut();
            if (hooks().onBgWord) hooks().onBgWord();
            if (hooks().autoBgPicMenu) hooks().autoBgPicMenu();
            return 0;
        case 8:   // the aux key
            menuSe(2);
            setIntroPhotoInit(s.index);
            im::positionSet(s.attach, mvd::kPhotoAt[2], mvd::kPhotoAt[3]);
            s.exitReason = 2;
            s.st = 6;
            if (hooks().cancelBgPic) hooks().cancelBgPic(2);
            if (hooks().cancelMenuPadPut) hooks().cancelMenuPadPut();
            return 0;
        default:
            return 0;
        }
    }
    case 6: {   // close fade (100 frames)
        if (s.latch != 1 && 0 < s.attach.count) paintAll(s, uint32_t(100 - s.procTime) * 0x6000000u);
        if (s.procTime + 1 < 100) {
            s.procTime = s.procTime + 1;
            return 0;
        }
        s.st = 8;
        s.procTime = 0;
        return 0;
    }
    case 9: {   // zoom-return fade
        if (0 < s.attach.count) paintAll(s, uint32_t(s.procTime) * 0x6000000u);
        if (0x13 < s.procTime + 1) {
            s.st = 3;
            s.procTime = 0;
            return 0;
        }
        s.procTime = s.procTime + 1;
        return 0;
    }
    case 10: {  // zoom-open fade
        if (0 < s.attach.count) paintAll(s, uint32_t(0x14 - s.procTime) * 0x6000000u);
        const int t1 = s.procTime + 1;
        s.procTime = t1;
        if (0x14 < t1) {
            s.st = 3;
            s.procTime = 0;
        }
        return 0;
    }
    default:
        return 0;   // states 4, 5, 7, 8: nothing
    }
}

// photo_train (0x1f0490) param_1 == 0, once per menu tick before the chain: at state 8 the page is freed and the exit reason says where to go.
// Returns -1 while the page runs, else the exit reason (0 -> MMenu_Open(1), 1 -> introduction_train(1), 2 -> model_train(1)).
inline int pollHandoff() {
    State& s = state();
    if (s.st != 8) return -1;
    const int reason = s.exitReason;
    outPhotoMenu();
    return reason;
}

}  // namespace photomenu
}  // namespace dgf
