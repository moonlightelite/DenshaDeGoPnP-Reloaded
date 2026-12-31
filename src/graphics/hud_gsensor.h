// hud_gsensor.h - the G-sensor gauge (the slanted black bar with the letter G
// at the lower left) of the original HUD, ported from the original binary
// (Ghidra + BN, the colour/width law of __update_shockgauge checked against the
// disassembly).
//
//   0x1cf0ec setGSensorInfo  0x1cf100 initGSensor  0x1cf210 inGSensor
//   0x1cf240 outGSensor      0x1cf26c freeGSensor  0x1cf2a4 procGSensor
//   0x1cee38 __update_shockgauge
//
// State block (.bss 0x6d4958..0x6d4987): +0x00 state (`gsensor`)  +0x04 fade
// +0x08 pulse counter  +0x0c &GSensePower  +0x10 threshold 1 (70.0)  +0x14
// threshold 2 (90.0)  +0x18 attach  +0x1c move  +0x20 frame  +0x24 "G" label
// +0x28 gradient fill  +0x2c count (3). The sprites use the crop path with the
// default pivot (cropWidth/Height -999 -> centre), so the attach position is the
// CENTRE of each part: frame vram 0x13 (248x30, depth 0x43) at (0,0), the "G"
// label vram 0x12 (depth 0x41) at (0x70,5), the gradient fill vram 0x11
// (216x21, depth 0x42) at (-10,-2) whose width is (int)(g * 2.1f).
#pragma once

#include "hud_common.h"

namespace dgf {
namespace hudsp {

struct GSensorHud {
    int state = 0;                  // 0x6d4958 gsensor
    int fade = 0;                   // 0x6d495c
    int pulse = 0;                  // 0x6d4960
    const float* pG = nullptr;      // 0x6d4964
    float thr1 = 0.0f;              // 0x6d4968
    float thr2 = 0.0f;              // 0x6d496c
    void* attach = nullptr;         // 0x6d4970
    void* move = nullptr;           // 0x6d4974
    void* frame = nullptr;          // 0x6d4978
    void* label = nullptr;          // 0x6d497c
    void* fill = nullptr;           // 0x6d4980
    int nsp = 0;                    // 0x6d4984
};
inline GSensorHud& gsh() {
    static GSensorHud m;
    return m;
}

// 0x1cf0ec setGSensorInfo(float*, float, float)
inline void setGSensorInfoHud(const float* g, float t1, float t2) {
    auto& m = gsh();
    m.pG = g;
    m.thr1 = t1;
    m.thr2 = t2;
}

inline void gsCancelAll(GSensorHud& m) {
    cancelSprAttach(&m.attach);
    cancelSprMove(&m.move);
    if (m.frame) cancelSprite(&m.frame);
    if (m.label) cancelSprite(&m.label);
    if (m.fill) cancelSprite(&m.fill);
}

// 0x1cf100 initGSensor
inline void gsInit(GSensorHud& m) {
    static RegSprite sp = {0, 0, 0, 0, 0x808080, 0, -999, -999, 0x1000, 0x1000, 0};   // .data 0x5bc760
    gsCancelAll(m);
    m.nsp = 3;
    m.state = 1;
    m.fade = 0;
    m.pulse = 0;
    m.attach = entrySprAttachID(-1, -0x47, 0x210, 3);
    auto* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)
               : nullptr;
    sp.field04 = 0x43;
    sp.flags = 0;
    m.frame = entrySprite(nullptr, headBig(0x13), &sp);
    setSprAttach(m.attach, 0, m.frame, 0, 0);
    sp.field04 = 0x41;
    sp.flags = 0;
    m.label = entrySprite(nullptr, headBig(0x12), &sp);
    setSprAttach(m.attach, 1, m.label, 0x70, 5);
    sp.field04 = 0x42;
    sp.flags = 0;
    m.fill = entrySprite(nullptr, headBig(0x11), &sp);
    setSprAttach(m.attach, 2, m.fill, -10, -2);
    if (m.fill) WU(m.fill, 0x20, 0);
}

// 0x1cf210 inGSensor: slide in to (57, 400)
inline void gsIn(GSensorHud& m) {
    if (m.state != 1 && m.state != 4) return;
    if (m.move) setSprMoveTo(m.move, 0x39, 400);
    m.state = 2;
}

// 0x1cf240 outGSensor: slide out to (-71, 528)
inline void gsOut(GSensorHud& m) {
    if (static_cast<unsigned>(m.state - 2) < 2u) {
        if (m.move) setSprMoveTo(m.move, -0x47, 0x210);
        m.state = 4;
    }
}

// 0x1cf26c freeGSensor
inline void gsFree(GSensorHud& m) {
    gsCancelAll(m);
    m.state = 0;
}

// 0x1cee38 __update_shockgauge(g)
inline void gsUpdateShock(GSensorHud& m, float g) {
    if (!m.fill || !m.label) return;
    static const uint32_t kOff[4] = {0x30, 0x38, 0x40, 0x48};
    auto setRgb = [](void* rec, uint32_t rgb) {
        for (uint32_t off : kOff) WU(rec, off, (RU(rec, off) & 0xff000000u) | rgb);
    };
    WI(m.fill, 0x20, static_cast<int>(g * 2.1f));
    int pulse = m.pulse;
    if (g < m.thr1) {                          // normal: grey fill, label 0x68754a
        m.pulse = 0;
        setRgb(m.label, 0x68754a);
        setRgb(m.fill, 0x808080);
        return;
    }
    if (g < m.thr2) {                          // caution: label yellow 0x6060, free-run +4
        pulse += 4;
        m.pulse = pulse;
        setRgb(m.label, 0x6060);
        setRgb(m.fill, 0x808080);
    } else {                                   // danger: label orange 0x3060, fill pulses
        const int v = 0x80 - pulse;
        pulse += 2;
        m.pulse = pulse;
        setRgb(m.label, 0x3060);
        const uint32_t rgb = (static_cast<uint32_t>(v) << 16) | (static_cast<uint32_t>(v) << 8) | 0x80u;
        setRgb(m.fill, rgb);
    }
    if (pulse > 0x80) m.pulse = 0;
}

// 0x1cf2a4 procGSensor
inline void gsProc(GSensorHud& m) {
    auto* s = nativeGameSession();
    if (!s) return;
    switch (m.state) {
    case 1:
        if (moveDone(m.move)) m.state = 4;
        [[fallthrough]];
    case 4:
        m.fade -= 8;
        if (m.fade < 0) m.fade = 0;
        break;
    case 2:
        if (moveDone(m.move)) m.state = 3;
        [[fallthrough]];
    case 3:
        m.fade += 8;
        if (m.fade > 0x80) m.fade = 0x80;
        gsUpdateShock(m, m.pG ? *m.pG : 0.0f);
        break;
    default:
        break;
    }
    const int master = r128(s->gameSpAnim * m.fade);
    if (m.nsp > 0 && m.frame) {
        const uint32_t aFrame = static_cast<uint32_t>(r128(master * 0x60)) << 24;
        setAlphaWords(m.frame, aFrame);
        if (m.nsp > 1 && m.label)
            setAlphaWords(m.label, static_cast<uint32_t>(r128(master * 0x80)) << 24);
        if (m.nsp > 2 && m.fill) setAlphaWords(m.fill, aFrame);
    }
}

}  // namespace hudsp
}  // namespace dgf
