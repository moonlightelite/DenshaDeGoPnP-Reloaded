// sun_flare_run.h - the sun flare of a run (InitSunFlare 0x210cd4 / DispSunFlare 0x211110 of the original; Ghidra and Binary Ninja read for both).
//
// The flare is an indicator drawn when the sun stands in the view: the original keeps one table per diagram (SunFlarTbl 0x430d98, extracted into
// sun_flare_data.h) with
//   * the zone lists (SunflgDispInf): along the rail tags (_MainRailTagID) the sun is visible (FlareTrig 1) or not (0), one list per (segment,
//     view): index segment * 2 + (ViewType == 3); the walk is direction aware (_RunDir) and keeps its cursor between frames;
//   * the SunPoly colour (a full screen box the original registers with entryFastBox at priority 0x78 and whose alpha DispSunFlare rewrites each
//     frame: the veil that lifts the whole frame toward the flare colour when the sun is near the screen centre);
//   * the flare sprite list (the "ghost" sprites on the line through the screen centre) and the three flare objects (the sun's own models).
// The sun position SunPos (SunPosTbl 0x431890, per time_zone_policy_04) is an object position: the object's screen coordinates
// (objCalcCoord 0x200ff0: sceVu0RotTransPers, x = (X >> 4) - 0x6c0, y = (Y >> 3) - 0xf20, i.e. 0..640 by 0..448 with the centre at (320, 224); z the
// GS depth) feed DispSunFlare one frame late (the object is projected while it is drawn). The port projects eye + SunPos with the frame's camera
// (gl_renderer.h sunScreen()) and hands (A, B, C) to frame().
//
// This file ports the state machine and the SunPoly. FlareAlpha:
//   (C > 49999) || (A + 0x1f) > 0x2b6 || (B + 0x1f) > 0x202 (unsigned compares)       -> 0 (off screen / behind)
//   x = A - 0x10: x <= 0: 0x80 + x * 0x80 / 0x30; x >= 600: 0x80 - (A - 0x268) * 0x80 / 0x30, clamped 0..0x80;
//   else y = B - 0x10: y <= 0: 0x80 + y * 0x80 / 0x30; y < 0x1a4: 0x80; else 0x80 - (B - 0x1b4) * 0x80 / 0x30, clamped 0..0x80
//   forced 0 when GameCondition bit 10 (short replay), FlarDispFlg == 0 or FlareTrig != 1
//   FlareAlphaTrace = ((FlareAlpha - FlareAlphaTrace) * 4) / 10 + FlareAlphaTrace
//   SunPoly alpha byte = FlareAlphaTrace * (((0x32000 - min(dx^2 + dy'^2, 0x32000)) * 0x18) / 0x32000) / 128, dx = |A - 0x13c|,
//   dy' = |B - 0xe2| * 300 / 0xd2 (written into the four vertex colours' high byte)
#pragma once

#include <cstdint>
#include <cstdlib>

#include "sun_flare_data.h"

namespace dgf {
namespace sunflare {

// FlareAlpha from the flare object's screen coordinates (DispSunFlare 0x211232..0x21128a). A = +0xb0, B = +0xb4, C = +0xb8.
inline int flareAlphaOf(int32_t A, int32_t B, int32_t C) {
    if (C > 49999 || static_cast<uint32_t>(A + 0x1f) > 0x2b6u || static_cast<uint32_t>(B + 0x1f) > 0x202u) return 0;
    const int32_t x = A - 0x10;
    const int32_t y = B - 0x10;
    int32_t v;
    if (x < 1) {
        v = 0x80 - (x * -0x80) / 0x30;
        if (v > 0x7f) v = 0x80;
        return v;
    }
    if (x < 600) {
        if (y < 1) {
            v = 0x80 - (y * -0x80) / 0x30;
            if (v > 0x7f) v = 0x80;
            return v;
        }
        if (y < 0x1a4) return 0x80;
        v = 0x80 - ((B - 0x1b4) * 0x80) / 0x30;
    } else {
        v = 0x80 - ((A - 0x268) * 0x80) / 0x30;
    }
    if (v < 0) return 0;
    if (v > 0x7f) return 0x80;
    return v;
}

// The SunPoly alpha byte (DispSunFlare 0x211290..0x2112d4): the veil strength grows toward the screen centre (0x13c, 0xe2).
inline int polyAlphaOf(int trace, int32_t A, int32_t B) {
    int32_t dy = B - 0xe2;
    int32_t dx = A - 0x13c;
    if (dy < 0) dy = -dy;
    if (dx < 0) dx = -dx;
    dy = (dy * 300) / 0xd2;
    uint32_t d2 = static_cast<uint32_t>(dx * dx + dy * dy);
    if (static_cast<int32_t>(d2) > 0x31fff) d2 = 0x32000u;
    const int32_t falloff = (static_cast<int32_t>(0x32000u - d2) * 0x18) / 0x32000;
    return (trace * falloff) / 128;
}

// One step of FlareAlphaTrace (the 40 percent low pass).
inline int traceStep(int trace, int alpha) { return ((alpha - trace) * 4) / 10 + trace; }

// The zone walk (DispSunFlare 0x211198..0x211260): `cur` is the persistent cursor into the list starting at `top`; a node is {flag, tag}, the list ends
// with a node whose flag is -1. Returns true and the flag in *trig when a node covers `tag`, false when the walk found nothing (FlareTrig keeps its value).
inline bool zoneWalk(const ZoneNode* top, const ZoneNode*& cur, int runDir, int tag, int* trig) {
    int32_t flag = cur->flag;
    const ZoneNode* c = cur;
    const ZoneNode* keep = cur;
    if (runDir <= 0) {
        for (;;) {
            if (flag == -1) { cur = keep; return false; }
            const int32_t nextFlag = c[1].flag;
            if (nextFlag != -1) {
                const int32_t t0 = c[0].tag;
                if (tag <= t0) {
                    if (tag > c[1].tag) break;
                    if (tag < t0) { flag = nextFlag; ++c; keep = c; continue; }
                }
            } else if (tag <= c[0].tag) {
                break;
            }
            if (top == c) { cur = keep; return false; }
            flag = c[-1].flag;
            --c;
            keep = c;
        }
    } else {
        for (;;) {
            if (flag != -1) {
                const int32_t nextFlag = c[1].flag;
                if (nextFlag != -1) {
                    const int32_t t0 = c[0].tag;
                    if (tag >= t0) {
                        if (tag < c[1].tag) break;
                        flag = nextFlag;
                        if (tag > t0) { ++c; keep = c; continue; }
                    }
                } else if (c[0].tag <= tag) {
                    break;
                }
                if (top != c) {
                    flag = c[-1].flag;
                    --c;
                    keep = c;
                    continue;
                }
            }
            cur = keep;
            return false;
        }
    }
    cur = keep;
    *trig = flag;
    return true;
}

// The per-run state (the 0x6ec218.. block of the original).
struct Run {
    uint32_t serial = 0xffffffffu;   // the GameState::runSerial this state was initialised for
    bool flareFlg = false;           // FlareFlg: InitSunFlare ran for a diagram that carries a flare
    int diagram = -1;
    int set = -1;                    // kFlareSets index
    int objCount = 0;                // flareObjMax
    int objDef[3] = {-1, -1, -1};
    int trig = 0;                    // FlareTrig
    int alpha = 0;                   // FlareAlpha
    int alphaTrace = 0;              // FlareAlphaTrace
    int dispFlg = 0;                 // FlarDispFlg
    int saveViewType = -1;           // saveViewType (-1 = 0xffffffff)
    const ZoneNode* zoneTop = nullptr;   // TopSunflgAddr
    const ZoneNode* zoneCur = nullptr;   // SunflgDispInf
    float sunDir[3] = {0.0f, 0.0f, 0.0f};   // SunPos_X/Y/Z
    int objAlphaOf[3] = {128, 0, 0};     // objAlpha of the flare objects (object 0 keeps the InitSunFlare value)
    int polyAlpha = 0;               // the SunPoly alpha byte
    uint32_t polyColour = 0;         // SunPoly colour word (b << 16 | g << 8 | r)
    int sunA = 0, sunB = 0, sunC = 0xffffff;   // the flare object's screen coordinates of the frame before
};

// InitSunFlare (0x210cd4). `policy04` = getGameData()->time_zone_policy_04 (the line family index into SunPosTbl).
inline void init(Run& r, uint32_t serial, int diagram, int policy04) {
    r = Run{};
    r.serial = serial;
    r.diagram = diagram;
    if (diagram < 0 || diagram >= 78) return;
    const DiagramFlare& d = kDiagramFlare[diagram];
    if (!d.init) return;   // *(SunFlarTbl + dia * 0x24 + 0x18) == 0: InitSunFlare returns before FlareFlg = 1
    r.flareFlg = true;
    r.set = d.set;
    for (int k = 0; k < 3; ++k) {
        r.objDef[k] = d.obj[k];
        if (d.obj[k] < 0) break;
        r.objCount = k + 1;
    }
    if (policy04 < 0 || policy04 > 3) policy04 = 0;
    for (int k = 0; k < 3; ++k) r.sunDir[k] = kSunPos[policy04][k];
    if (d.set >= 0) {
        const FlareSet& s = kFlareSets[d.set];
        r.polyColour = (static_cast<uint32_t>(s.colour[2]) << 16) | (static_cast<uint32_t>(s.colour[1]) << 8) | static_cast<uint32_t>(s.colour[0]);
    }
    for (int k = 0; k < 3; ++k) r.objAlphaOf[k] = d.obj[k] >= 0 ? kFlareObjDefs[d.obj[k]].alpha : 0;   // objAlpha(obj, def[1]) at InitSunFlare
    r.alpha = 0;
    r.alphaTrace = 0;
    r.trig = 0;
    r.dispFlg = 0;          // FlarDispFlg = 0 until the map fade-in starts (mapFade 0x1e7f40: SetFlareDispFlg(1))
    r.saveViewType = -1;
}

// The per-frame inputs of DispSunFlare.
struct Inputs {
    int viewType = 0;        // ViewType (3 = the exterior view)
    int segment = 0;         // getStationStatus()+4 (the game-data segment)
    int runDir = 1;          // _RunDir
    bool replay = false;     // GameCondition bit 10 (short replay)
    int mainRailTag = 0;     // _MainRailTagID
};

// DispSunFlare (0x211110) without the sprite / object drawing. Returns the SunPoly alpha byte (r.polyAlpha too).
inline int frame(Run& r, const Inputs& in) {
    if (!r.flareFlg) return 0;
    if (!in.replay) {
        if (r.saveViewType != in.viewType) {
            const int sel = in.segment * 2 + (in.viewType == 3 ? 1 : 0);
            const DiagramFlare& d = kDiagramFlare[r.diagram];
            const ZoneNode* head = nullptr;
            if (sel >= 0 && sel < 4 && d.zoneLen[sel] > 0) head = &kZoneNodes[d.zoneOff[sel]];
            r.zoneCur = head;
            r.zoneTop = head;
        }
        if (r.zoneCur == nullptr) {
            r.trig = 0;
        } else {
            int trig = r.trig;
            if (zoneWalk(r.zoneTop, r.zoneCur, in.runDir, in.mainRailTag, &trig)) r.trig = trig;
            r.saveViewType = in.viewType;
        }
    }
    int a = flareAlphaOf(r.sunA, r.sunB, r.sunC);
    if (in.replay || r.dispFlg == 0 || r.trig != 1) a = 0;
    r.alpha = a;
    r.alphaTrace = traceStep(r.alphaTrace, a);
    if (r.objCount > 1) {
        int v = ((r.alphaTrace * 0x50) / 128) + 0x30;
        for (int i = 1; i < r.objCount; ++i) {
            v = (kFlareObjDefs[r.objDef[i]].alpha * v) / 128;
            r.objAlphaOf[i] = v;
        }
    }
    r.polyAlpha = polyAlphaOf(r.alphaTrace, r.sunA, r.sunB);
    return r.polyAlpha;
}

}  // namespace sunflare
}  // namespace dgf
