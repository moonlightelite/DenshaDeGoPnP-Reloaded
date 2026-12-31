// model_menu.h - the museum's model ring of the original ("Train introduction" -> aux key on a card: SubProc 10 model_train, mn_modelmenu.cpp), the 2D
// page of the 3D train model viewer, ported from the original binary (Ghidra and Binary Ninja read side by side for every function below).
//
//   0x1f03fc model_train (the host's hand-off)       0x1fa8f4 inModelMenu          0x1fa6dc Entry_ModelMenuSprite
//   0x1fa964 procModelMenu                           0x1faee8 outModelMenu
//   0x1fa6a8 Model_Key0 .. 0x1fa8ac Model_Key4 (the Model_Keyproc table 0x42f960, indexed by getIsDencon())
//   0x1f77cc procLibTrainModel (the turntable: __debugtraindispmove 0x1f6880, the host's `turntable` hook) / 0x1f77f8 set_init_uflg
//
// The page: the card's name plate with its shadow and a second plate (_T_model_sptrain: four sprites on one attach group that slides in from x 760 to
// x 420 and out again) over the 3D train of the card (two train slots, queueTrainModelTime(0 / 1, _T_denstates[card].form, 1, 0, 0), drawn by the
// host), and a black curtain (entryFastBox1, 600 x 440, depth 0xf0) that clears in the opening fade and closes in the exit fade. The decide key steps
// to the NEXT model (the scan skips the cards without a model), the space key hides / shows the plates (states 10 / 9), cancel (0x40) goes back to the
// gallery, the aux key (0x80) on to the photo ring. The state-3 input is blocked until BOTH train slots are ready (checkTrainReady(0) == 1 and (1) == 1).
//
//   state 1 layout  2 fade in (21 frames)  3 active (Model_Keyproc[getIsDencon()])  6 exit fade (20 frames)  8 done (model_train routes)
//         9 zoom-return fade (20 frames)  10 zoom-open fade (21 frames)
//   exit reason (model_states +0xc): 1 cancel -> introduction_train(1), 2 aux key -> photo_train(1), 0 -> MMenu_Open(1) (never set by this page)
//
// Keys: like the photo ring the keyboard route (getIsDencon() == 0) runs Model_Key0 on the pad record's edge word (denkeyP[0] + 0x34): 0x100 space -> 5,
// 0x20 decide -> 2 (NEXT), 0x40 cancel -> 7, 0x80 aux -> 8, checked in this order (decide before cancel, unlike Photo_Key0).
#pragma once

#include "photo_menu.h"
#include "../gamelogic/museum_viewer_data.h"

#include <cstdint>
#include <functional>

namespace dgf {
namespace modelmenu {

namespace mvd = dgf::museum_viewer_data;
namespace im = dgf::intromenu;

// -- seams to the host --------------------------------------------------------------------------------------------------
struct Hooks {
    std::function<void*(int)> usHead;                  // getTxmDatHead(DAT_006dca74, id)
    std::function<void(int)> sePlay;                   // SePlay (0x20185c)
    std::function<void()> initMenuPadPut;              // the pad prompt family (initMenuPadPut 0x1efbec / entryMenuPadPut 0x1efcb8 / cancelMenuPadPut 0x1efd9c)
    std::function<void(int)> entryMenuPadPut;
    std::function<void()> cancelMenuPadPut;
    std::function<void(uint32_t)> curtain;             // entryFastBox1: the black box (0, 0) .. (600, 440), depth 0xf0, the word (alpha << 24) on every corner
    std::function<void()> turntable;                   // procLibTrainModel 0x1f77cc: one tick of the 3D train viewer (__debugtraindispmove)
    std::function<int(int)> trainReady;                // checkTrainReady(slot) 0x1b3918: 1 ready, 0 empty, -1 loading
    std::function<void(int)> freeTrainModel;           // freeTrainModel(slot) 0x1b42c8
    std::function<void(int)> setInitUflg;              // set_init_uflg(n) 0x1f77f8: train_uno = n, init_uflg = 0 (the viewer reloads the train of card n - 1)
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
    uint32_t keyP = 0;       // denkeyP[0] + 0x34: the pad record's rising edges of this tick
    uint32_t keyF = 0;       // denkeyF[0] + 0x34
    int dencon = 0;          // getIsDencon()
};
inline Env& env() {
    static Env e;
    return e;
}

// -- the state ------------------------------------------------------------------------------------------------------------------
struct State {
    // model_states 0x6df304
    int st = 0;              // +0x00: 0 off, 1 layout, 2 fade in, 3 active, 6 exit fade, 8 done, 9 zoom-return fade, 10 zoom-open fade
    int zoomSub = 0;         // +0x04
    int latch = 0;           // +0x08: the space key's toggle latch
    int exitReason = 0;      // +0x0c
    int index = 0;           // +0x10: the card (Get_Photono() at the open)
    int procTime = 0;        // procModelMenu()::proc_time 0x6df31c
    int conCheckNo = 0;      // con_check_no 0x6df318
    im::Block attach;        // model_attach 0x6df270 (+0x10.. the four sprites, +0x90 the sprite count at 0x6df2f8)
    bool opened = false;
};
inline State& state() {
    static State s;
    return s;
}

// -- Model_Key0..4 (0x1fa6a8, 0x1fa6d8, 0x1fa824, 0x1fa868, 0x1fa8ac) -------------------------------------------------------------------
inline int modelKey(int dencon, uint32_t p, uint32_t f) {
    const auto has = [](uint32_t w, uint32_t bit) { return (w & bit) != 0; };
    switch (dencon) {
    case 0:   // the keyboard
        if (has(p, 0x100)) return 5;
        if (has(p, 0x20)) return 2;
        if (has(p, 0x40)) return 7;
        if (has(p, 0x80)) return 8;
        return 0;
    case 1:
        return 0;
    case 2:
    case 3:
        if (has(p, 0x100)) return 5;
        if (has(p, 0x40)) return 7;
        if (has(p, 0x80)) return 8;
        if (has(p, 0x20)) return 2;
        return has(f, 0x20) ? 2 : 0;
    case 4:
        if (has(p, 0x100)) return 5;
        if (has(p, 0x40)) return 7;
        if (has(p, 0x20)) return 2;
        if ((p & 0xc) != 0) return 8;
        return has(f, 0x40) ? 2 : 0;
    default:
        return 0;
    }
}

// -- Entry_ModelMenuSprite (0x1fa6dc): the four sprites of the plate group ---------------------------------------------------------------
// The colour words are written only when the toggle latch is not 1 (a rebuild while the plates are hidden inherits the previous sprite's words).
inline void entryModelMenuSprite() {
    State& s = state();
    im::Block& b = s.attach;
    RegSprite rs{};
    rs.flags = 0x8000;
    rs.field04 = 0;
    rs.field08 = 700;
    rs.field0c = -100;
    rs.field10 = 0;
    rs.field14 = 0;
    rs.cropWidth = 0;
    rs.cropHeight = 0;
    rs.field20 = 0x1001;
    rs.field24 = 0x1001;
    rs.field28 = 0;
    const int count = mvd::kModelAt[4];
    b.count = count;
    for (void*& p : b.spr) p = nullptr;
    b.attach = entrySprAttachID(-1, mvd::kModelAt[2], mvd::kModelAt[3], count);
    auto* g = static_cast<dgf::gfx::SprAttachGroup*>(b.attach);
    b.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f) : nullptr;   // 0x3e4ccccd
    for (int i = 0; i < count && i < 4; ++i) {
        const int32_t* sp = mvd::kModelSp[i];
        rs.field04 = sp[1];
        int texId;
        if (sp[0] == 0) {
            if (s.latch != 1) {
                rs.field10 = 0x20404040;
                rs.field14 = 0;
            }
            texId = mvd::kTrainModel[s.index];
        } else {
            if (s.latch != 1) {
                rs.field10 = int32_t(0x80808080u);
                rs.field14 = 0;
            }
            texId = sp[0];
        }
        void* head = hooks().usHead ? hooks().usHead(texId) : nullptr;
        void* spr = head ? entrySprite(nullptr, head, &rs) : nullptr;
        im::attachSprite(b, i, spr, sp[2], sp[3]);
    }
}

// -- inModelMenu (0x1fa8f4) ---------------------------------------------------------------------------------------------------------
inline void entryPadForDencon(int d) {
    if (d == 0 || d == 1) {
        if (hooks().entryMenuPadPut) hooks().entryMenuPadPut(0x12);
    } else if (d >= 2 && d <= 4) {
        if (hooks().entryMenuPadPut) hooks().entryMenuPadPut(0x13);
    }
}
inline void inModelMenu() {
    State& s = state();
    if (hooks().initMenuPadPut) hooks().initMenuPadPut();
    s.conCheckNo = env().dencon;
    entryPadForDencon(s.conCheckNo);
    s.index = im::state().photono;                       // Get_Photono()
    if (s.index < 0 || s.index >= 44) s.index = 0;       // (the original indexes the tables unchecked)
    if (hooks().setInitUflg) hooks().setInitUflg(s.index + 1);
    s.zoomSub = 0;
    s.latch = 0;
    entryModelMenuSprite();
    s.st = 1;
    s.opened = true;
}

// -- outModelMenu (0x1faee8) ---------------------------------------------------------------------------------------------------------
inline void freeTrains() {
    if (hooks().freeTrainModel) {
        hooks().freeTrainModel(0);
        hooks().freeTrainModel(1);
    }
}
inline void outModelMenu() {
    State& s = state();
    im::freeAttach(s.attach, mvd::kModelAt[4]);
    freeTrains();
    s.st = 0;
    s.opened = false;
}
// the page leaves before the original frees it (a forced screen change)
inline void freePage() {
    State& s = state();
    if (!s.opened) return;
    im::freeAttach(s.attach, mvd::kModelAt[4]);
    freeTrains();
    s.st = 0;
    s.opened = false;
}

// the plate colours: sprite i takes colour record _TP_model_sp[i * 0x18 + 0x14]; the alpha byte comes from the or'd counter word
inline void paintAll(const State& s, uint32_t alphaWord) {
    for (int i = 0; i < s.attach.count && i < 4; ++i) {
        const int32_t* c = mvd::kColorModelsel[mvd::kModelSp[i][5]];
        const uint32_t col = (uint32_t(c[2]) << 16) | (uint32_t(c[1]) << 8) | uint32_t(c[0]) | alphaWord;
        im::paint(s.attach.spr[i], col);
    }
}
inline void drawCurtain(uint32_t alphaWord) {
    if (hooks().curtain) hooks().curtain(alphaWord);
}

inline int scanPrev(int idx) {
    for (;;) {
        idx -= 1;
        if (idx < 0) return 0x2b;
        if (mvd::kTrainModel[idx] != 0) return idx;
    }
}
inline int scanNext(int idx) {
    for (;;) {
        idx += 1;
        if (0x2b < idx) return 0;
        if (mvd::kTrainModel[idx] != 0) return idx;
    }
}

// -- procModelMenu (0x1fa964): one menu tick; returns 0 -----------------------------------------------------------------------------------
inline int procModelMenu() {
    State& s = state();
    const Env& e = env();
    if (s.st == 0) return 0;
    if (e.dencon != s.conCheckNo) {
        s.conCheckNo = e.dencon;
        entryPadForDencon(e.dencon);
    }
    if (hooks().turntable) hooks().turntable();            // procLibTrainModel()
    const int t0 = s.procTime;                              // iVar1 = proc_time at the top
    switch (s.st) {
    case 1:
    nav_reposition:   // switchD_001fa9b4_caseD_1 (also the target of the next-step command)
        im::positionSet(s.attach, mvd::kModelAt[0], mvd::kModelAt[1]);
        s.st = 2;
        return 0;
    case 2: {   // fade in: the plates, then the curtain clearing
        if (s.latch != 1 && 0 < s.attach.count) paintAll(s, uint32_t(s.procTime) * 0x6000000u);
        drawCurtain(uint32_t(0x14 - s.procTime) * 0x6000000u);
        s.procTime = s.procTime + 1;
        if (0x14 < s.procTime) {
            s.st = 3;
            s.procTime = 0;
        }
        return 0;
    }
    case 3: {   // active: input waits for both train slots
        if (!hooks().trainReady || hooks().trainReady(0) != 1) return 0;
        if (hooks().trainReady(1) != 1) return 0;
        switch (modelKey(e.dencon, e.keyP, e.keyF)) {
        case 1:   // previous model
            menuSe(2);
            s.index = scanPrev(s.index);
            freeTrains();
            if (hooks().setInitUflg) hooks().setInitUflg(s.index + 1);
            im::freeAttach(s.attach, mvd::kModelAt[4]);
            entryModelMenuSprite();
            im::positionSet(s.attach, mvd::kModelAt[0], mvd::kModelAt[1]);
            return 0;
        case 2:   // next model
            menuSe(2);
            s.index = scanNext(s.index);
            freeTrains();
            if (hooks().setInitUflg) hooks().setInitUflg(s.index + 1);
            im::freeAttach(s.attach, mvd::kModelAt[4]);
            entryModelMenuSprite();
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
                entryPadForDencon(e.dencon);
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
            photomenu::setIntroPhotoInit(s.index);
            im::positionSet(s.attach, mvd::kModelAt[2], mvd::kModelAt[3]);
            s.exitReason = 1;
            s.st = 6;
            if (hooks().cancelMenuPadPut) hooks().cancelMenuPadPut();
            return 0;
        case 8:   // the aux key
            menuSe(2);
            photomenu::setIntroPhotoInit(s.index);
            im::positionSet(s.attach, mvd::kModelAt[2], mvd::kModelAt[3]);
            s.exitReason = 2;
            s.st = 6;
            if (hooks().cancelMenuPadPut) hooks().cancelMenuPadPut();
            return 0;
        default:
            return 0;
        }
    }
    case 6: {   // exit fade: the curtain closing first (t * 6), then the plates ((0x14 - t) * 6)
        drawCurtain(uint32_t(t0) * 0x6000000u);
        if (s.latch != 1 && 0 < s.attach.count) paintAll(s, uint32_t(0x14 - s.procTime) * 0x6000000u);
        s.procTime = s.procTime + 1;
        if (0x13 < s.procTime) {
            s.procTime = 0;
            s.st = 8;
            freeTrains();
        }
        return 0;
    }
    case 9: {   // zoom-return fade (no curtain)
        if (0 < s.attach.count) paintAll(s, uint32_t(s.procTime) * 0x6000000u);
        if (s.procTime + 1 < 0x14) {
            s.procTime = s.procTime + 1;
            return 0;
        }
        s.st = 3;
        s.procTime = 0;
        return 0;
    }
    case 10: {  // zoom-open fade (no curtain)
        if (0 < s.attach.count) paintAll(s, uint32_t(0x14 - s.procTime) * 0x6000000u);
        s.procTime = s.procTime + 1;
        if (0x14 < s.procTime) {
            s.st = 3;
            s.procTime = 0;
        }
        return 0;
    }
    default:
        return 0;
    }
}

// model_train (0x1f03fc) param_1 == 0, once per menu tick before the chain: at state 8 the page is freed and the exit reason says where to go.
// Returns -1 while the page runs, else the exit reason (0 -> MMenu_Open(1), 1 -> introduction_train(1), 2 -> photo_train(1)).
inline int pollHandoff() {
    State& s = state();
    if (s.st != 8) return -1;
    const int reason = s.exitReason;
    outModelMenu();
    return reason;
}

}  // namespace modelmenu
}  // namespace dgf
