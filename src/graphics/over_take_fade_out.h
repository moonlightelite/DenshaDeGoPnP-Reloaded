// Ported from the original binary — byte-exact logic, C++ types.
//
// OverTake_FadeOut (0x1ca494, 198 bytes) — the overtake letterbox fade.
// One-shot: called when the overtake event starts. Arms the fade machine,
// then (if the fade is not yet running) issues TWO black letterbox bars
// (top + bottom) via entryFastBox1, writing the BlackMaskTopBottom rp
// (the shared 0x4c-byte _regpoly at 0x6d4368) in the original store order.
//
//   1. r5 = fadeOutMap(0)                        (arm the fade machine)
//   2. if (r5 == 0) { fadeInMap(-1); OverTakeFlg = 3; freeTaikou_select(0); }
//   3. (main path) fill the BlackMaskTopBottom rp:
//        rp[0]=0x1000, rp[1]=0x28, rp[2]=0xffffffb5, rp[3]=0,
//        rp[4]=0x80000000, rp[5]=0x2a2, rp[6]=0, rp[7]=0x80000000,
//        rp[8]=0xffffffb5, rp[9]=0x4f, rp[10]=0x80000000, rp[11]=0x2a2,
//        rp[12]=0x4f, rp[13]=0x80000000.
//   4. entryFastBox1(nullptr, &rp)               (the first bar, y=0..0x4f)
//   5. rp[3]=0x156, rp[6]=0x156, rp[9]=0x1a5, rp[12]=0x1a5.
//   6. entryFastBox1(nullptr, &rp)               (the second bar, y=0x156..0x1a5)
//   7. return 0.
//
// Parameter: none (the original takes no arguments).
//
// Global data seams:
//   * The BlackMaskTopBottom rp (0x4c bytes, 19 words) @ 0x6d4368 — the shared
//     _regpoly the letterbox bars write into.
//
// Call sites: OverTake() 0x1ca71c dispatches OverTakeFunc[OverTakeFlg] (table at 0x4296b8: OverTake_Init 0x1ca3fc, OverTake_Train 0x1ca344,
// OverTake_FadeOut 0x1ca494, OverTake_End 0x1ca260, OverTake_End2 0x1ca280); startMapFunc 0x1e9968 mode 10 calls it (the other callers of this
// function: none, it is only reached through that table at 0x4296c0). The rest of the overtake scene (Init / Train / End / End2 / OverTake) is below.
//
// Integration (native_ports.h): replace the no-op OverTake_FadeOut stub
// (0x1ca495, native_ports.h) with the impl_OverTake_FadeOut below.
//
#ifndef DENSHE_GRAPHICS_OVER_TAKE_FADE_OUT_H
#define DENSHE_GRAPHICS_OVER_TAKE_FADE_OUT_H

#include <cstdint>

#include "gamelogic/native_ports.h"  // nativeGameSession, fadeOutMap, fadeInMap
// Forward decls: proc_model_menu.h (below) calls these native_ports.h
// stubs, which are defined LATER in that header. native_ports.h is
// #pragma-once (already being parsed — it included us), so re-including
// it here is a no-op; declare the eight seams instead (the "forward
// decl first, definition last" pattern).
namespace dgf {
void Paint_Color(void* p, unsigned long c);
int  getIsDencon();
void Position_Set(void* cmd, int x, int y);
int  checkTrainReady(int i);
void freeTrainModel(int i);
void set_init_uflg(int v);
void Free_Attach(void* p, int n);
void set_introphoto_init(int p);
int  fadeOutMap(int v);
int  fadeInMap(int v);
void InCarLight();
void freeTaikou_select(int param);
}  // namespace dgf
#include "graphics/proc_model_menu.h"  // RegPoly, s_entryFastBox1

namespace dgf {
namespace otfo {

// -- The BlackMaskTopBottom rp (0x4c bytes, 19 words) @ 0x6d4368 ------------
// The shared _regpoly the letterbox bars write into. The original keeps it
// at a fixed address (0x6d4368); the port mirrors it as a global.
inline RegPoly s_blackMaskRp = {};

// -- The freeTaikou_select seam ---------------------------------------------
// The original's freeTaikou_select(int) (0x1bf200) — releases every other train of the map (13 sweeps over _TaikouList, tkrun::freeSelect). Unbound
// (nullptr, the unit tests' fake aside) it calls dgf::freeTaikou_select (native_ports.h), which is that sweep on the run's other-train system.
typedef void (*FreeTaikouSelectFn)(int);
inline FreeTaikouSelectFn s_freeTaikouSelect = nullptr;
inline void bindFreeTaikouSelect(FreeTaikouSelectFn f) { s_freeTaikouSelect = f; }
inline void callFreeTaikouSelect(int param) {
    if (s_freeTaikouSelect) s_freeTaikouSelect(param);
    else dgf::freeTaikou_select(param);
}

// -- OverTake_FadeOut (0x1ca494) — the byte-exact port -----------------------
// See the header comment for the step-by-step logic.
inline int impl_OverTake_FadeOut() {
    using namespace dgf;
    // 0x1ca4a0: r5 = fadeOutMap(0)
    int r5 = fadeOutMap(0);
    // 0x1ca4a6: cbnz r5 -> main path (skip the init)
    if (r5 == 0) {
        // 0x1ca4b0: fadeInMap(-1)
        fadeInMap(-1);
        // 0x1ca4bc: OverTakeFlg = 3
        if (auto* s = nativeGameSession()) s->overTakeFlg = 3;
        // 0x1ca4be: freeTaikou_select(r5=0)
        callFreeTaikouSelect(0);
    }
    // 0x1ca4c2: main path — fill the BlackMaskTopBottom rp (store order)
    RegPoly& rp = s_blackMaskRp;
    rp.w[0] = 0x1000;      // 0x1ca4de: *(r4+8) = ip=0x1000
    rp.w[1] = 0x28;        // 0x1ca4e2: *(r4+0xc) = lr=0x28
    rp.w[13] = 0x80000000; // 0x1ca4e6
    rp.w[10] = 0x80000000; // 0x1ca4e8
    rp.w[7]  = 0x80000000; // 0x1ca4ea
    rp.w[4]  = 0x80000000; // 0x1ca4ec
    rp.w[9]  = 0x4f;       // 0x1ca4ee: *(r4+0x2c) = r2=0x4f
    rp.w[12] = 0x4f;       // 0x1ca4f0: *(r4+0x38) = r2=0x4f
    rp.w[3]  = 0;          // 0x1ca4f2: *(r4+0x14) = r5=0
    rp.w[6]  = 0;          // 0x1ca4f4: *(r4+0x20) = r5=0
    rp.w[2]  = 0xffffffb5; // 0x1ca4f6: *(r4+0x10) = r7=0xffffffb5
    rp.w[8]  = 0xffffffb5; // 0x1ca4f8: *(r4+0x28) = r7=0xffffffb5
    rp.w[5]  = 0x2a2;      // 0x1ca4fa: *(r4+0x1c) = r6=0x2a2
    rp.w[11] = 0x2a2;      // 0x1ca4fc: *(r4+0x34) = r6=0x2a2
    // 0x1ca4fe: entryFastBox1(nullptr, &rp) — the first bar
    if (s_entryFastBox1) s_entryFastBox1(nullptr, &rp);
    // 0x1ca502-51c: update the rp for the second bar (store order)
    rp.w[2]  = 0xffffffb5; // 0x1ca50e
    rp.w[5]  = 0x2a2;      // 0x1ca510
    rp.w[8]  = 0xffffffb5; // 0x1ca512
    rp.w[11] = 0x2a2;      // 0x1ca514
    rp.w[3]  = 0x156;      // 0x1ca516: *(r4+0x14) = r2=0x156
    rp.w[6]  = 0x156;      // 0x1ca518: *(r4+0x20) = r2=0x156
    rp.w[9]  = 0x1a5;      // 0x1ca51a: *(r4+0x2c) = r3=0x1a5
    rp.w[12] = 0x1a5;      // 0x1ca51c: *(r4+0x38) = r3=0x1a5
    // 0x1ca51e: entryFastBox1(nullptr, &rp) — the second bar
    if (s_entryFastBox1) s_entryFastBox1(nullptr, &rp);
    // 0x1ca524: return 0
    return 0;
}

// -- overtaketbl (0x5bbba8): 14 records of 3 words {diagram, station ID, seconds} -------------------------------------------------------------------
// Read from the ELF (BN memory dump of 0x5bbba8..0x5bbc4c; the last record is the {-1, -1, 0} sentinel). CheckOverTakeDiaStation 0x1ca52c walks the
// first words in order and stops at the first -1; ot_inf (0x6d43a0, set by OverTake_Init) points at record OverTakeTblNo and OverTake_Train reads
// its third word (the scene's length in seconds, x 60 frames).
inline constexpr int kOverTakeTbl[14][3] = {
    {13, 19, 25}, {13, 26, 17}, {17, 23, 25}, {17, 19, 17}, {38, 11, 20}, {44, 13, 20}, {44, 19, 20},
    {46, 5, 25},  {48, 13, 20}, {50, 19, 20}, {51, 19, 16}, {56, 12, 20}, {56, 13, 20}, {-1, -1, 0},
};

// getMenuKey(0) & 0x20 (the decide key) of the frame that runs OverTake(): the host's pad edge, the same sample startMapFunc reads at its other
// getMenuKey(0) sites (departure.h departureDecideEdge). Set by impl_OverTake(); OverTake_Train 0x1ca344 reads it (`getMenuKey(0) << 0x1a < 0`).
inline bool s_decideEdge = false;

// The two letterbox bars of the overtake scene, shared by OverTake_Init / OverTake_Train / OverTake_End2 (and OverTake_FadeOut above): BlackMaskTopBottom's
// _regpoly @0x6d4368 written word by word and handed to entryFastBox1 twice. Bar 1 spans y 0 .. bar1Bottom, bar 2 spans y bar2Top .. 0x1a5, both x
// -0x4b .. 0x2a2, colour words 0x80000000 (the Ghidra output of every one of the four functions writes exactly these values).
inline void drawLetterbox(int bar1Bottom, int bar2Top) {
    RegPoly& rp = s_blackMaskRp;
    rp.w[0] = 0x1000;
    rp.w[1] = 0x28;
    rp.w[4] = rp.w[7] = rp.w[10] = rp.w[13] = 0x80000000;
    rp.w[2] = rp.w[8] = 0xffffffb5;
    rp.w[5] = rp.w[11] = 0x2a2;
    rp.w[3] = rp.w[6] = 0;
    rp.w[9] = rp.w[12] = static_cast<uint32_t>(bar1Bottom);
    if (s_entryFastBox1) s_entryFastBox1(nullptr, &rp);
    rp.w[2] = 0xffffffb5;
    rp.w[5] = 0x2a2;
    rp.w[8] = 0xffffffb5;
    rp.w[11] = 0x2a2;
    rp.w[3] = rp.w[6] = static_cast<uint32_t>(bar2Top);
    rp.w[9] = rp.w[12] = 0x1a5;
    if (s_entryFastBox1) s_entryFastBox1(nullptr, &rp);
}

// -- OverTake_Init (0x1ca3fc, Ghidra and Binary Ninja agree) --------------------------------------------------------------------------------------
// OverTakeFlg = 1; ot_inf = &overtaketbl[OverTakeTblNo]; the two bars at full size; InCarLight(); return 0.
inline int impl_OverTake_Init() {
    auto* s = nativeGameSession();
    if (!s) return 0;
    s->overTakeFlg = 1;
    drawLetterbox(0x4f, 0x156);
    InCarLight();
    return 0;
}

// -- OverTake_Train (0x1ca344) --------------------------------------------------------------------------------------------------------------------
// The decide key (getMenuKey(0) bit 0x20): OverTakeFlg = 2 and fadeOutMap(-1) (arms the fade-out machine: mode 0 -> outGameSp, mode 1). Every frame:
// OverTakeTime += 1, the bars at full size; OverTakeTime == ot_inf[2] * 60 sets OverTakeFlg = 4 (End2) - after the key test, so it also wins over a key
// pressed on that very frame. Returns 0.
inline int impl_OverTake_Train() {
    auto* s = nativeGameSession();
    if (!s) return 0;
    if (s_decideEdge) {
        s->overTakeFlg = 2;
        fadeOutMap(-1);
    }
    s->overTakeTime += 1;
    const int tbl = s->overTakeTblNo;
    const int secs = (tbl >= 0 && tbl < 14) ? kOverTakeTbl[tbl][2] : 0;
    if (s->overTakeTime == secs * 0x3c) s->overTakeFlg = 4;
    drawLetterbox(0x4f, 0x156);
    return 0;
}

// -- OverTake_End (0x1ca260): the fade-in after the key path finished -> OverTakeFlg = -1, return 1 -------------------------------------------------
inline int impl_OverTake_End() {
    auto* s = nativeGameSession();
    if (!s) return 0;
    if (fadeInMap(0) != 0) return 0;
    s->overTakeFlg = -1;
    return 1;
}

// -- OverTake_End2 (0x1ca280): the time-out path, the bars retract 6 px a frame (MaskCnt: 0 after InitOverTake) -----------------------------------
//   MaskCnt == -1: bar 1 bottom 0x4f, bar 2 top 0x156, iVar2 = 0x50
//   else: iVar2 = 0x50 - 6 * MaskCnt; iVar2 < 0 -> OverTakeFlg = -1, return 1 (nothing drawn);
//         bar 1 bottom = 0x4f - 6 * MaskCnt, bar 2 top = 0x156 + 6 * MaskCnt
//   both bars drawn; iVar2 == 0 -> OverTakeFlg = -1, return 1; else MaskCnt += 1, return 0.
inline int impl_OverTake_End2() {
    auto* s = nativeGameSession();
    if (!s) return 0;
    int bar1Bottom, bar2Top, iVar2;
    if (s->maskCnt == -1) {
        bar1Bottom = 0x4f;
        bar2Top = 0x156;
        iVar2 = 0x50;
    } else {
        iVar2 = s->maskCnt * -6 + 0x50;
        if (iVar2 < 0) {
            s->overTakeFlg = -1;
            return 1;
        }
        bar1Bottom = s->maskCnt * -6 + 0x4f;
        bar2Top = s->maskCnt * 6 + 0x156;
    }
    drawLetterbox(bar1Bottom, bar2Top);
    if (iVar2 == 0) {
        s->overTakeFlg = -1;
        return 1;
    }
    s->maskCnt += 1;
    return 0;
}

// -- OverTake (0x1ca71c): OverTakeFunc[OverTakeFlg]() != 0 (the table @0x4296b8 holds Init, Train, FadeOut, End, End2) ---------------------------------
// The original indexes the table with the raw flag; -1 (ClearOverTake) is never dispatched (startMapFunc mode 10 only runs after InitOverTake).
inline int impl_OverTake(bool decideEdge) {
    auto* s = nativeGameSession();
    if (!s) return 0;
    s_decideEdge = decideEdge;
    int r = 0;
    switch (s->overTakeFlg) {
        case 0: r = impl_OverTake_Init(); break;
        case 1: r = impl_OverTake_Train(); break;
        case 2: r = impl_OverTake_FadeOut(); break;
        case 3: r = impl_OverTake_End(); break;
        case 4: r = impl_OverTake_End2(); break;
        default: break;
    }
    return r != 0 ? 1 : 0;
}

}  // namespace otfo
}  // namespace dgf

#endif  // DENSHE_GRAPHICS_OVER_TAKE_FADE_OUT_H
