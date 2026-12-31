// hud_noch_brake.h - the notch / brake gauge of the original HUD (the two
// half-ring gauges with the "setsu" and "kaijo" labels under the dial), ported
// from the original binary (Ghidra + BN).
//
//   0x1d5428 setNochBrakeInfo  0x1d5438 initNochBrake  0x1d57f0 inNochBrake
//   0x1d58f4 outNochBrake      0x1d5920 freeNochBrake  0x1d5958 procNochBrake
//   0x1d505c __update_drawparts   data nochbraketbl @0x5bdde0 (5 skins x 44 ints)
//   0x4306e0 nochMaxData / 0x4306f8 brakeMaxData / 0x430710 DbrakeMaxData
//
// State block (.bss 0x6d4cec..0x6d4d3b): nochbrake (skin 0..4, selected from
// getIsDencon()/optiondata+0x44), +0x04 state, +0x08 displayed notch (damped
// +-1/frame), +0x0c displayed brake, +0x10 &Dnoch, +0x14 &Dbrake, +0x18 fade,
// +0x1c blink counter (0x80, counts down 4/frame at the last brake step), +0x20
// skin row, +0x24 attach, +0x28 move, +0x2c.. sprite[6], +0x4c count (6).
// Sprites (crop path, top-left pivot): [0],[1] the dark left/right half rings
// (depth 0x43, colour 0x282828, alpha 0x50/0x60), [2],[3] the coloured notch /
// brake fill rings (depth 0x42, height from the skin table), [4] notch labels
// (vram 0xc strip, 26 px window) and [5] brake labels (vram 9 strip).
// alphatbl (.data 0x5bddc8) = {0x60,0x60,0x70,0x70,0x70,0x70}; __update_drawparts
// rewrites [0],[1] (0x50 / 0x60) every frame.
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

// nochbraketbl (0x5bdde0): 5 skins, 44 ints each (0xb0 bytes)
inline const int32_t (*nochBrakeTbl())[44] {
    static const int32_t t[5][44] = {
        {0,1,0,0,0,0,0,0,0,22,44,66,90,112,0,98,84,70,56,42,28,14,0,0,0,0,0,0,0,0,14,28,42,56,70,84,98,112,112,112,112,112,112,112},
        {1,2,0,0,0,0,0,0,0,22,44,66,90,112,0,98,84,70,56,42,28,14,0,0,0,0,0,0,0,0,14,28,42,56,70,84,98,112,112,112,112,112,112,112},
        {2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,8,16,24,32,40,48,56,64,80,80,80,80,80,0,64,56,48,40,32,24,16,8,16,8,14,20,26,32,0},
        {1,16,0,0,0,0,0,0,0,22,44,66,90,112,0,94,76,56,40,26,12,0,0,0,0,0,0,0,0,0,18,36,56,72,86,100,112,112,112,112,112,112,112,112},
        {0,15,0,0,0,0,0,0,0,22,48,82,112,112,0,94,74,54,36,18,0,0,0,0,0,0,0,0,0,0,18,38,58,76,94,112,112,112,112,112,112,112,112,112}};
    return t;
}

struct NochBrakeHud {
    int skin = 0;                       // nochbrake (0x6d4cec)
    int state = 0;                      // 0x6d4cf0
    int noch = 0;                       // 0x6d4cf4 displayed notch
    int brake = 0;                      // 0x6d4cf8 displayed brake
    const int* pNoch = nullptr;         // 0x6d4cfc &Dnoch
    const int* pBrake = nullptr;        // 0x6d4d00 &Dbrake
    int fade = 0;                       // 0x6d4d04
    int blink = 0;                      // 0x6d4d08
    const int32_t* row = nullptr;       // 0x6d4d0c nochbraketbl + skin*0xb0
    void* attach = nullptr;             // 0x6d4d10
    void* move = nullptr;               // 0x6d4d14
    void* sp[8] = {};                   // 0x6d4d18..0x6d4d34
    int nsp = 0;                        // 0x6d4d38
    int alpha[8] = {0x60, 0x60, 0x70, 0x70, 0x70, 0x70, 0, 1};   // .data 0x5bddc8
};
inline NochBrakeHud& nbh() {
    static NochBrakeHud m;
    return m;
}

// 0x1d5428 setNochBrakeInfo(int* Dnoch, int* Dbrake)
inline void setNochBrakeInfoHud(const int* dnoch, const int* dbrake) {
    auto& m = nbh();
    m.pNoch = dnoch;
    m.pBrake = dbrake;
}

// getNochMax / getDrawBrakeMax (0x2005c5/0x2005d1): nochMax.nochMax / .DbrakeMax set
// by setNochBrakeMax (0x2005f8) from nochMaxData / DbrakeMaxData[getIsDencon()].
inline int nbNochMax(int dencon) {
    static const int t[6] = {5, 0, 5, 13, 4, 0};      // 0x4306e0
    return (dencon >= 0 && dencon < 6) ? t[dencon] : 0;
}
inline int nbDrawBrakeMax(int dencon) {
    static const int t[6] = {9, 0, 9, 8, 7, 0};       // 0x430710
    return (dencon >= 0 && dencon < 6) ? t[dencon] : 0;
}

// the skin selection shared by initNochBrake / inNochBrake / procNochBrake (case 3)
inline int nbSelectSkin() {
    auto* s = nativeGameSession();
    if (!s) return 0;
    const int dencon = getIsDencon();
    const int opt44 = s->save.options.unk_44;          // optiondata + 0x44
    int skin;
    if ((s->gameStatus0 == 3 && s->gameStatus1 == 0) || dencon == 0) {
        skin = 0;
        if (opt44 != 0) skin = (opt44 == 1) ? 1 : 2;
    } else if (static_cast<unsigned>(dencon - 1) < 2u) {
        skin = 0;
    } else if (dencon == 3) {
        skin = 3;
    } else if (dencon == 4) {
        skin = 4;
    } else {
        skin = -1;
    }
    return skin;
}

inline void nbCancelAll(NochBrakeHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    for (int i = 0; i < 8; ++i)
        if (m.sp[i]) cancelSprite(&m.sp[i]);
}

inline void nbApplySkin(NochBrakeHud& m, int skin) {
    m.skin = skin;
    m.row = (skin >= 0 && skin < 5) ? nochBrakeTbl()[skin] : nochBrakeTbl()[0];
    m.blink = 0x80;
    m.brake = 0;
    m.noch = 0;
}

inline void nbSetTex(void* rec, void* head) {
    if (rec) WU(rec, 0x50, spRegisterHandle(head));
}

// 0x1d5438 initNochBrake
inline void nbInit(NochBrakeHud& m) {
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, 0, 0, 0x1000, 0x1000, 0};   // .data 0x5be150
    nbCancelAll(m);
    m.state = 0;
    nbApplySkin(m, nbSelectSkin());
    m.nsp = 6;
    m.fade = 0;
    m.state = 1;
    m.attach = entrySprAttachID(-1, -0xdd, 0x108, 6);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
    const int ringId = m.row[1];
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    sp.flags = 0;
    sp.field04 = 0x43;
    void* s0 = entrySprite(nullptr, headBig(ringId), &sp);
    m.sp[0] = s0;
    setSprAttach(m.attach, 0, s0, -0x32, 0);
    if (s0) {
        WU(s0, 0x28, 0); WU(s0, 0x20, 0x40);
        for (uint32_t off : kOff) WU(s0, off, (RU(s0, off) & 0xff000000u) | 0x282828u);
        WU(s0, 0x2c, 0x70); WU(s0, 0x24, 0x70);
    }
    void* s1 = entrySprite(nullptr, headBig(ringId), &sp);
    m.sp[1] = s1;
    setSprAttach(m.attach, 1, s1, 0x32, 0);
    if (s1) {
        WU(s1, 0x28, 0x40); WU(s1, 0x20, 0x40);
        for (uint32_t off : kOff) WU(s1, off, (RU(s1, off) & 0xff000000u) | 0x282828u);
        WU(s1, 0x2c, 0x70); WU(s1, 0x24, 0x70);
    }
    sp.field04 = 0x42;
    sp.flags = 0;
    void* s2 = entrySprite(nullptr, headBig(ringId), &sp);
    m.sp[2] = s2;
    setSprAttach(m.attach, 2, s2, -0x32, 0);
    if (s2) { WU(s2, 0x28, 0); WU(s2, 0x20, 0x40); WU(s2, 0x2c, 0); WU(s2, 0x24, 0); }
    void* s3 = entrySprite(nullptr, headBig(ringId), &sp);
    m.sp[3] = s3;
    setSprAttach(m.attach, 3, s3, 0x32, 0);
    if (s3) { WU(s3, 0x28, 0x40); WU(s3, 0x20, 0x40); WU(s3, 0x2c, 0); WU(s3, 0x24, 0); }
    sp.field04 = 0x41;
    sp.flags = 0;
    void* s4 = entrySprite(nullptr, headBig(0xc), &sp);
    m.sp[4] = s4;
    setSprAttach(m.attach, 4, s4, -0x1c, 0x68);
    if (s4) { WU(s4, 0x2c, 0); WU(s4, 0x24, 0x1a); }
    void* s5 = entrySprite(nullptr, headBig(9), &sp);
    m.sp[5] = s5;
    setSprAttach(m.attach, 5, s5, 0x1c, 0x68);
    if (s5) { WU(s5, 0x2c, 0); WU(s5, 0x24, 0x1a); }
}

// the label texture assignment of inNochBrake / procNochBrake (skin change)
inline void nbAssignTextures(NochBrakeHud& m) {
    void* ring = headBig(m.row[1]);
    nbSetTex(m.sp[3], ring);
    nbSetTex(m.sp[2], ring);
    nbSetTex(m.sp[1], ring);
    nbSetTex(m.sp[0], ring);
    if (m.row[0] != 0) {
        nbSetTex(m.sp[4], headBig(9));
        nbSetTex(m.sp[5], headBig(0xc));
    } else {
        nbSetTex(m.sp[4], headBig(0xc));
        nbSetTex(m.sp[5], headBig(9));
    }
}

// 0x1d57f0 inNochBrake: slide in to (-21, 264) and re-select the skin
inline void nbIn(NochBrakeHud& m) {
    if (m.state != 1 && m.state != 4) return;
    if (m.move) setSprMoveTo(m.move, -21, 0x108);
    m.state = 2;
    nbApplySkin(m, nbSelectSkin());
    nbAssignTextures(m);
}

// 0x1d58f4 outNochBrake: slide out to (-221, 264)
inline void nbOut(NochBrakeHud& m) {
    if (static_cast<unsigned>(m.state - 2) < 2u) {
        if (m.move) setSprMoveTo(m.move, -0xdd, 0x108);
        m.state = 4;
    }
}

// 0x1d5920 freeNochBrake
inline void nbFree(NochBrakeHud& m) {
    nbCancelAll(m);
    m.state = 0;
}

// 0x1d505c __update_drawparts
inline void nbUpdateParts(NochBrakeHud& m) {
    auto* s = nativeGameSession();
    if (!s || !m.row) return;
    const int dencon = getIsDencon();
    const int brakeMaxD = nbDrawBrakeMax(dencon);
    const int32_t* tbl = m.row;
    SprSub* subs = grpSubs(m.attach);
    if (!subs) return;
    const bool notPaused = (s->gameCondition & 0x2) == 0;
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    const int mode = tbl[0];
    if (mode != 2) {
        int iLabelBrake, iLabelNoch, iPieBrake, subBrake, iPieNoch, subNoch;
        if (mode == 0) {
            iLabelBrake = 5; iLabelNoch = 4; iPieBrake = 3; subBrake = 0x30; iPieNoch = 2; subNoch = 0x20;
        } else if (mode == 1) {
            iLabelBrake = 4; iLabelNoch = 5; iPieBrake = 2; subBrake = 0x20; iPieNoch = 3; subNoch = 0x30;
        } else {
            iLabelBrake = 3; iPieNoch = 2; iPieBrake = 1; subNoch = 0x20; iLabelNoch = 4; subBrake = 0x10;
        }
        void* labelNoch = m.sp[iLabelNoch];
        const int yLabel = m.noch * 0x1a;
        void* pieBrake = m.sp[iPieBrake];
        const int v6 = tbl[m.noch + 2];
        const int h10 = tbl[m.noch + 8];
        const int v18 = tbl[m.brake + 0xe];
        const int h4 = tbl[m.brake + 0x1d];
        void* pieNoch = m.sp[iPieNoch];
        void* labelBrake = m.sp[iLabelBrake];
        subs[subNoch / 0x10].dy = v6;
        if (pieNoch) { WI(pieNoch, 0x2c, v6); WI(pieNoch, 0x24, h10); }
        subs[subBrake / 0x10].dy = v18;
        if (pieBrake) { WI(pieBrake, 0x24, h4); WI(pieBrake, 0x2c, v18); }
        if (labelNoch) { WI(labelNoch, 0x2c, yLabel); WU(labelNoch, 0x24, 0x1a); }
        if (labelBrake) WU(labelBrake, 0x24, 0x1a);
        uint32_t brakeRgb;
        if (m.brake == brakeMaxD) {
            if (labelBrake) WU(labelBrake, 0x2c, 0xea);
            if (notPaused) m.blink -= 4;
            if (m.blink < 0x40) {
                brakeRgb = 0x808080u;
                m.blink = 0x80;
            } else {
                const uint32_t u = (static_cast<uint32_t>(m.blink) << 16) | (static_cast<uint32_t>(m.blink) << 8);
                brakeRgb = u | 0x80u;
            }
        } else {
            brakeRgb = 0x808080u;
            m.blink = 0x80;
            if (labelBrake) WI(labelBrake, 0x2c, m.brake * 0x1a);
        }
        if (pieNoch)
            for (uint32_t off : kOff) WU(pieNoch, off, (RU(pieNoch, off) & 0xff000000u) | 0x808080u);
        m.alpha[1] = 0x50;
        m.alpha[0] = 0x50;
        if (pieBrake)
            for (uint32_t off : kOff) WU(pieBrake, off, (RU(pieBrake, off) & 0xff000000u) | brakeRgb);
        return;
    }
    // mode 2 (one combined axis)
    int idx;
    bool atEnd = false;
    if (m.noch < 1) {
        if (m.brake < 1) {
            idx = 8;
        } else {
            idx = 8 - m.brake;
            if (idx < 0) { idx = 0; atEnd = true; }
        }
    } else {
        idx = m.noch + 8;
    }
    if (brakeMaxD == m.brake) {
        if (notPaused) m.blink -= 4;
        if (m.blink < 0x40) m.blink = 0x80;
    } else {
        m.blink = 0x80;
    }
    int subOff = 0x20;
    int k = 1;                           // piVar14 = &sprites[1]
    for (;;) {
        void* rec = m.sp[k + 1];
        void* label = m.sp[k + 3];
        const uint32_t rgb = (static_cast<uint32_t>(m.blink) << 16) | (static_cast<uint32_t>(m.blink) << 8) | 0x80u;
        const int v4 = tbl[idx + 0xe];
        const int h8 = tbl[idx + 0x1d];
        if (rec) {
            WI(rec, 0x2c, v4);
            for (uint32_t off : kOff) WU(rec, off, (RU(rec, off) & 0xff000000u) | rgb);
            WI(rec, 0x24, h8);
        }
        subs[subOff / 0x10].dy = v4;
        if (idx < 8) {
            nbSetTex(label, headBig(9));
            if (label) WI(label, 0x2c, atEnd ? 0xea : (8 - idx) * 0x1a);
        } else {
            nbSetTex(label, headBig(0xc));
            if (label) WI(label, 0x2c, (idx - 8) * 0x1a);
        }
        if (subOff == 0x30) break;
        subOff += 0x10;
        ++k;
    }
    m.alpha[1] = 0x60;
    m.alpha[0] = 0x60;
}

// 0x1d5958 procNochBrake
inline void nbProc(NochBrakeHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    const int dencon = getIsDencon();
    switch (m.state) {
    case 1:
        if (moveDone(m.move)) m.state = 4;
        [[fallthrough]];
    case 4:
        m.fade -= 2;
        if (m.fade < 0) m.fade = 0;
        break;
    case 2:
        if (moveDone(m.move)) m.state = 3;
        nbUpdateParts(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    case 3: {
        const int want = nbSelectSkin();
        if (m.skin != want) {
            nbApplySkin(m, nbSelectSkin());
            nbAssignTextures(m);
        }
        const int dbrake = m.pBrake ? *m.pBrake : 0;
        const int dnoch = m.pNoch ? *m.pNoch : 0;
        if (dnoch < m.noch) m.noch -= 1;
        else if (m.noch < dnoch) m.noch += 1;
        if (dbrake < m.brake) {
            m.brake -= 1;
        } else if (m.brake < dbrake) {
            if (dbrake == nbDrawBrakeMax(dencon)) m.brake = nbDrawBrakeMax(dencon);
            else m.brake += 1;
        }
        if (m.noch < 0) m.noch = 0;
        else if (m.noch > nbNochMax(dencon)) m.noch = nbNochMax(dencon);
        if (m.brake < 0) m.brake = 0;
        else if (m.brake > nbDrawBrakeMax(dencon)) m.brake = nbDrawBrakeMax(dencon);
        nbUpdateParts(m);
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        break;
    }
    default:
        break;
    }
    const int master = r128(s->gameSpAnim * m.fade);
    for (int i = 0; i < m.nsp && i < 8; ++i) {
        void* rec = m.sp[i];
        if (!rec) continue;
        setAlphaWords(rec, static_cast<uint32_t>(r128(m.alpha[i] * master)) << 24);
    }
}

}  // namespace hudsp
}  // namespace dgf
