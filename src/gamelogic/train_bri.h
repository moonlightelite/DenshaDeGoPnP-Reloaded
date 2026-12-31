// src/gamelogic/train_bri.h - the other trains' per-car brightness / distance fade / LOD-category state machine, ported from the
// original (pure state, no globals, no GL). Source of truth: the Ghidra + Binary Ninja decompilations of the `dgf` ELF; every
// literal carries its address. Data tables come from train_bri_data.h (tools/extract_bri_templates.py, read from the ELF).
//
// What the original does, per frame, for a train that has a _britrain (trainsys+0x28):
//   TaikouControl 0x1bf5d4 -> setTaikouBri 0x1c0f38 -> setBriTrain 0x1ed0c4   per-car windowType (briNo) from the roof-band events
//   procTrainModel 0x1b4a8c tail: __setdiststatus 0x1b2d58 (status / category hide bits / fadeAlphaA,B) -> _lightscale -> procBriTrain 0x1b2250
//   __rendobj 0x201478 + DALObjectExecCommand 0x19a454: obj rgb/128 (bn x0.25 on the day zone) x LightColor -> the GL uColor.
// Verified against the original's GL traces (frame 4498 of tk1, orig_gld5 frame 2100) in tests/train_bri_test.cpp; the damping, the
// event walk, the category table and the zone rules are decompile-only (see the notes at each function).
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "train_bri_data.h"

namespace dgf {
namespace tkrun {

constexpr int kBriMaxCars = 32;                      // _britrain tables are 32 wide (windowType +0x604, fadeA +0x684, fadeB +0x704)
constexpr int kBriWords = 12;                        // windowData block: 12 ints (0x30 bytes) at bri + 4 + 0x30 * car

// _trainsys.flags (+0x00) bits the state machine reads
constexpr uint32_t kBriSysOff = 0x80000000u;         // offTrain 0x1b4808 sets, onTrain 0x1b47a8 clears: every car status 0
constexpr uint32_t kBriSysNightTex = 0x40000000u;    // queueTrainModelTime 0x1b3a64: GetBgTrainTimeMode == 1 (also the 0x4000 link-flag gray rule)
constexpr uint32_t kBriSysSorted = 0x20000000u;      // setTrainAttr 0x1b4a28 (entryRilTrain 0x1b5774 passes it): the sorted-LOD path + the fade window
constexpr uint32_t kBriSysCycle = 0x10000000u;       // __setdiststatus: status toggles on prevDistStatus (no audited setter)
constexpr uint32_t kBriSysNoZZ = 0x08000000u;        // category 4 (zz decals) hidden
constexpr uint32_t kBriSysNoLamp = 0x04000000u;      // category 5 (lamps) hidden

constexpr float kBriRendPow = 0.75f;                 // RendMap 0x209784 / SetRendPow 0x209d5c: _RendPow = 0.75 (0x3f400000)
constexpr int kBriLodFarZ = 40000;                   // __maptrain 0x1b2790: trainsys+0x20 = 0x9c40
constexpr int kBriHideDistMaptrain = 10000;          // __maptrain 0x1b2790: trainsys+0x1c = 0x2710 (overwritten every frame by RendMap)

// A route event of the train's path (setTrainEventTbl_sub 0x1c0a60 normalized EVENT_TAG: type @+0x08, pos @+0x18). The host list is
// sorted by ascending pos (setTrainEventTbl 0x1c0c30 sorts that way); pos is the distance from the trigger along the travel direction
// (negative = behind). Selector 0x15 and 0xb4..0xb7 are the only ones the original keeps.
struct BriEvent { int selector; float pos; };

// ------------------------------------------------------------------------------------------------------------------------------
// small leaf ports

// getTrainBriNo 0x1ed0ac: CSWTCH.4449 {1,1,1,0}; anything outside 0xb4..0xb7 -> -1 (unsigned compare as in the original)
inline int getTrainBriNo(int selector) {
    const unsigned u = (unsigned)selector - 0xb4u;
    return u < 4u ? kBriNoOfTrainEvent[u] : -1;
}

// GetBgUnitenv 0x1a4fc4: index = bg_light_no, 0 -> 7. (The original does not bound the index; out-of-range maps to 7 here.)
inline int briUnitenvIndex(int bgLightNo) {
    if (bgLightNo == 0 || bgLightNo < 0 || bgLightNo >= 15) return 7;
    return bgLightNo;
}
inline const BriUnitenvRow& briUnitenv(int bgLightNo) { return kBriUnitenv[briUnitenvIndex(bgLightNo)]; }

// GetLineDir 0x20ecdc: 0 -> -1, else +1
inline int briLineDir(int d) { return d == 0 ? -1 : 1; }

// hideDistSetTrain 0x1b4614 (trainsys+0x1c). ViewType is compared unsigned (`cmp r2,#1; bls`): 0/1 -> the 24000 ramp, 2.. -> the 4000 ramp.
//   rp <= 0.5 -> 15000; rp >= 1.0 -> 3000 (ViewType<2) / 13000; else 15000 - trunc(max(rp-0.5, 0) * 24000.0 or 4000.0).
// RendMap calls it every frame with _RendPow = 0.75 -> 15000 - 6000 = 9000 for the cab view (TSYS word 7 = 0x2328 in the trace).
inline int hideDistSetTrain(int viewType, float rp) {
    const bool lt2 = (uint32_t)viewType <= 1u;
    if (!(rp > 0.5f)) return 15000;
    if (!(rp < 1.0f)) return lt2 ? 3000 : 13000;
    volatile float t = rp - 0.5f;
    if (t < kHideClampLow) t = kHideClampLow;
    volatile float m = t * (lt2 ? kHideMulViewLt2 : kHideMulViewGe2);
    return 15000 - (int)m;                           // vcvt.s32.f32: truncation
}
inline int briHideDist(int viewType) { return hideDistSetTrain(viewType, kBriRendPow); }

// LOD category of a link-record typeTag (CSWTCH.1130 0x4235b0); tags above 0x10 are the 'other' class (7), which __setdiststatus
// treats together with category 3 in its default branch.
constexpr int kBriCatOther = 7;
inline int briCategoryOfTypeTag(int tag) { return (tag >= 0 && tag <= 0x10) ? kBriCategoryOfTypeTag[tag] : kBriCatOther; }

// ------------------------------------------------------------------------------------------------------------------------------
// the projected Z (_objctl +0xb8)

struct BriZConsts { float m22, m23; };
// WinUpdateView 0x196420, the local_a0.m[2][2] / m[2][3] terms with the original's operand order (asm 0x19645e..0x19650a):
//   inv = 1.0f/(far-near); m23 = (far*zmin - zmax*near) * inv; m22 = ((zmax-zmin) * inv) * (far*near)
// with WinDefaultClipVolume (0x4cedac) zmin = 0.0, zmax = 1.0e6 (0x49742400), near = 0.1 (0x3dcccccd), far = 30000 (0x46ea6000).
// vmls is the non-fused multiply-subtract, so every step is rounded to float (volatile keeps the host compiler from contracting).
inline const BriZConsts& briZConsts() {
    static const BriZConsts c = [] {
        volatile float zmin = kWinClipVolume[2], zmax = kWinClipVolume[3], nr = kWinClipVolume[4], fr = kWinClipVolume[5];
        volatile float diff = fr - nr;
        volatile float inv = 1.0f / diff;
        volatile float t11 = fr * zmin;
        volatile float t1 = zmax * nr;
        volatile float t15 = t11 - t1;
        volatile float t30 = zmax - zmin;
        volatile float t29 = fr * nr;
        volatile float m23v = t15 * inv;
        volatile float t30b = t30 * inv;
        volatile float m22v = t30b * t29;
        BriZConsts r;
        r.m22 = m22v;
        r.m23 = m23v;
        return r;
    }();
    return c;
}

// objCalcCoord 0x200ff0 + sceVu0RotTransPers 0x199774 (param_4 == 0) for the car root's local point (0,0,0): with d = the view depth of
// the car anchor (the GL clip w), screen z'' = m22 + m23*d and w'' = d (the screen matrix applied to a perspective (fx,fy,1,d));
// Z = trunc(16 * (z'' * (1.0f/d))); a result < 0 or > 0xffffff (cars behind the camera, d < 0) is clamped to 0xffffff.
// Model note: the original multiplies the full matrix chain (screen * proj * camera * world) with VU0 operand order; this evaluates the
// algebraically reduced row, which can differ by one ulp of z'' (about 0.2 Z units) at an exact integer boundary.
inline int32_t briProjectedZ(float d) {
    const BriZConsts& k = briZConsts();
    volatile float md = k.m23 * d;
    volatile float zs = k.m22 + md;
    if (d != 0.0f) {
        volatile float inv = 1.0f / d;
        zs = zs * inv;
    }
    volatile float z16 = zs * 16.0f;
    float v = z16;
    int64_t z;
    if (v != v) z = 0;
    else if (v >= 2147483647.0f) z = 2147483647;
    else if (v <= -2147483648.0f) z = -2147483647 - 1;
    else z = (int64_t)(int32_t)v;
    if (z < 0 || z > 0xffffff) z = 0xffffff;
    return (int32_t)z;
}

// ------------------------------------------------------------------------------------------------------------------------------
// event list walks (the cursor is an index into the host's list; events.size() is the original's end sentinel)

// searchTrainEvent_Top 0x1c0df8: advance the cursor to the first event with pos >= p - off, where off becomes `len` once a 0xb7 event
// has been looked at in this call and then stays (fVar5 is never reset). Stops at the sentinel.
inline int briSearchTrainEventTop(const std::vector<BriEvent>& ev, int cursor, float p, float len) {
    const int n = (int)ev.size();
    if (cursor < 0 || cursor >= n) return cursor;
    float off = 0.0f;
    int cur = cursor;
    for (;;) {
        if (ev[cur].selector == 0xb7) off = len;
        if (p - off <= ev[cur].pos) break;
        ++cur;
        if (cur >= n) return cur;
    }
    return cur;
}

// searchTrainBriNo_back 0x1c0e58: the briNo a car at position p already has when the walk starts, from the events behind/at the cursor.
// dirArg is GetLineDir's argument (makeTaikouList 0x1bedd0 passes 0 -> -1): dir -1 scans backward from cursor-1 for the first event with
// pos <= p - (len if 0xb7) that maps to a briNo; dir +1 scans forward for pos >= p + (len if 0xb7). No match -> 0.
inline int briSearchTrainBriNoBack(const std::vector<BriEvent>& ev, int cursor, int dirArg, float p, float len) {
    const int dir = briLineDir(dirArg);
    const int n = (int)ev.size();
    int q = cursor + dir;
    if (q >= 0 && q < n) {
        if (dir < 1) {
            do {
                const BriEvent& e = ev[q];
                q += dir;
                const float off = e.selector == 0xb7 ? len : 0.0f;
                if (e.pos <= p - off) {
                    const int b = getTrainBriNo(e.selector);
                    if (b != -1) return b;
                }
            } while (q >= 0 && q < n);
        } else {
            do {
                const BriEvent& e = ev[q];
                q += dir;
                const float off = e.selector == 0xb7 ? len : 0.0f;
                if (off + p <= e.pos) {
                    const int b = getTrainBriNo(e.selector);
                    if (b != -1) return b;
                }
            } while (q >= 0 && q < n);
        }
    }
    return 0;
}

// ------------------------------------------------------------------------------------------------------------------------------
// the host-facing result

struct BriEnv {
    float lightColor[3] = {121.0f / 128.0f, 117.0f / 128.0f, 83.0f / 128.0f};  // the global LightColor read by DALObjectExecCommand 0x19a454
    int zone = 1;                  // gameStatus+0x354: 0 morning, 1 day, 2 evening, 3 night
    int viewType = 0;              // ViewType (0/1 cab views)
    bool convTextureUse16 = true;  // ALTextureImp::ConvTextureUse16 (true in the traces: the uColor carries the LightColor factor)
};

struct BriClass {
    bool draw = false;     // not hidden by the LOD category bit (attr 0x20000000); the host still ANDs the first/last-car link-flag rules
    float rgb[3] = {0, 0, 0};  // the GL uColor.rgb
    float alpha = 0;           // the GL uColor.a
};

struct BriCarOut {
    BriClass body;      // b (tag 1) and bsh (tag 0): category 1
    BriClass bn;        // bn (tag 10): category 1, attr 0x40000, link flags 0x8000
    BriClass zz;        // zz00..: category 4, link flags 0x28000
    BriClass markers;   // mb/mf (tag 7), lb/lf (tag 9): category 3, drawn with the body colour
    BriClass lamps;     // fb0/fb1/ff0/ff1 (tag 8): category 5, attr 0x8000000
    BriClass bre;       // bre (tag 11): category 6, attr 0x10000 (additive pass, program 13)
    int distStatus = 0;
    int fadeA = 0, fadeB = 0;
    int windowType = 0;
    int32_t z = 0;
};

// ------------------------------------------------------------------------------------------------------------------------------
// the train state (_britrain + the _trainsys / _trainobj fields the three functions read)

struct BriTrain {
    // _britrain
    int index = -1;                                  // +0x00: -1 = inactive (initBriTrainLocal 0x1b1eec / freeBriTrain), else the train slot
    int wd[kBriMaxCars][kBriWords] = {};             // +0x04 + 0x30*car
    int windowType[kBriMaxCars] = {};                // +0x604
    int fadeA[kBriMaxCars] = {};                     // +0x684
    int fadeB[kBriMaxCars] = {};                     // +0x704
    int tmplGroup = 0;                               // templatePtr (+0x784): 0 day / 1 night (kBriTemplates), see tmplDefault
    bool tmplDefault = false;                        // templatePtr = the initBriTrain(-1) group 0x568090 (kBriTemplatesDefault)
    // _trainsys
    uint32_t sysFlags = kBriSysSorted;               // +0x00
    int carCount = 0;                                // +0x08
    int hideDist = kBriHideDistMaptrain;             // +0x1c
    int lodFarZ = kBriLodFarZ;                       // +0x20
    int loadState = 2;                               // +0x294 (procBriTrain walks the objects only at 2)
    // _trainobj (0x60 stride)
    int distStatus[kBriMaxCars] = {};                // +0x50
    int prevDistStatus[kBriMaxCars] = {};            // +0x4c (set by __maptrain: 0 iff the car type has a typeTag-3 record)
    uint8_t hid[kBriMaxCars] = {};                   // per-category 0x20000000 hide bits (bit = category 0..7, 7 = other)
    bool objOff[kBriMaxCars] = {};                   // the object at renderObjPtr[3] has attr bit 0 set (__setdiststatus forces status 0)
    float halfLen[kBriMaxCars] = {};                 // *(carTypeDef+0x20) (trainmdl +0x20; 10.0 for the E231 cars)
    int32_t z[kBriMaxCars] = {};                     // the projected Z of each car root (last setDistStatus)
    // events
    std::vector<BriEvent> events;
    int cursor[kBriMaxCars] = {};                    // the per-car working cursors (_taikou_info +0x94..)
    int briNoInit[kBriMaxCars] = {};                 // briNoArray (makeTaikouList 0x1bedd0)

    const BriTemplate& tmpl(int briNo) const {
        if (tmplDefault) return kBriTemplatesDefault[briNo < 0 ? 0 : (briNo > 5 ? 5 : briNo)];
        return kBriTemplates[tmplGroup & 1][briNo < 0 ? 0 : (briNo > 1 ? 1 : briNo)];
    }

    // chgMapTrain 0x1eca98 -> initBriTrainLocal 0x1b1eec(bg_unitenv[bgLightNo] +0x10): the stage template table, windowType 0, fadeA 0,
    // windowData = template 0, index = -1.
    void initLocal(int bgLightNo) {
        tmplGroup = briUnitenv(bgLightNo).tmplGroup;
        tmplDefault = false;
        index = -1;
        for (int c = 0; c < kBriMaxCars; ++c) {
            windowType[c] = 0;
            fadeA[c] = 0;
            for (int k = 0; k < kBriWords; ++k) wd[c][k] = tmpl(0).w[k];
        }
    }

    // entryBriTrain 0x1b21c4 (queueTrainModelTime 0x1b3a64 passes briNoArray[0]): activate the slot, windowType of ALL 32 cars = briNo,
    // fadeA 0, windowData = template[briNo].
    void entry(int trainIdx, int briNo) {
        index = trainIdx;
        for (int c = 0; c < kBriMaxCars; ++c) {
            windowType[c] = briNo;
            fadeA[c] = 0;
            for (int k = 0; k < kBriWords; ++k) wd[c][k] = tmpl(briNo).w[k];
        }
    }

    // changeBriTrain1Frm 0x1b207c: one car, copy without damping
    void changeFrm(int car, int briNo) {
        windowType[car] = briNo;
        fadeA[car] = 0;
        for (int k = 0; k < kBriWords; ++k) wd[car][k] = tmpl(briNo).w[k];
    }

    // setBriTrainRgbA 0x1b21b4: the event-driven switch (damped afterwards), only on an active slot
    void setRgbA(int car, int briNo) {
        if (index >= 0) windowType[car] = briNo;
    }

    // RendMap 0x209784 (every frame): hideDistSetTrain(slot, _RendPow = 0.75)
    void setHideDist(int viewType) { hideDist = briHideDist(viewType); }

    // onTrain 0x1b47a8 / offTrain 0x1b4808
    void onTrain() {
        sysFlags &= 0x7fffffffu;
        for (int c = 0; c < kBriMaxCars; ++c) hid[c] = 0;
    }
    void offTrain() {
        sysFlags |= kBriSysOff;
        for (int c = 0; c < kBriMaxCars; ++c) hid[c] = 0xff;
    }

    // makeTaikouList 0x1bedd0 (per entry) + the spawn half of TaikouControl 0x1bf5d4: build the per-car cursors and initial briNos from the
    // events (positions relative to the trigger; car i sits at -sum_{j<i} 2*len_j), then entryRilTrain's entryBriTrain(slot, briNo[0]) and
    // the post-spawn changeBriTrain1Frm(i, briNo[i]) loop. halfLens: trainmdl +0x20 of each car. carMask: per car flag "type has a tag-3 record".
    void spawn(int trainIdx, int bgLightNo, int cars, const float* halfLens, const std::vector<BriEvent>& ev,
               const bool* farLodType = nullptr, uint32_t flags = kBriSysSorted) {
        initLocal(bgLightNo);
        events = ev;
        carCount = cars > kBriMaxCars ? kBriMaxCars : cars;
        sysFlags = flags;
        float p = 0.0f;
        for (int i = 0; i < carCount; ++i) {
            const float len = halfLens[i];
            halfLen[i] = len;
            const int top = briSearchTrainEventTop(events, 0, p, len);
            cursor[i] = top;
            briNoInit[i] = briSearchTrainBriNoBack(events, top, 0, p, len);
            p = p - (len + len);
            prevDistStatus[i] = (farLodType && farLodType[i]) ? 0 : 1;   // __maptrain 0x1b2790
            distStatus[i] = 0;
            hid[i] = 0;
        }
        entry(trainIdx, carCount > 0 ? briNoInit[0] : 0);
        for (int i = 0; i < carCount; ++i) changeFrm(i, briNoInit[i]);
    }

    // setBriTrain 0x1ed0c4 for one car (dir = +1 as setTaikouBri passes it): consumes the car's next event if its pos < p, applying CSWTCH.4449.
    void setBriTrain(int car, float p) {
        const int cur = cursor[car];
        if (cur < 0 || cur >= (int)events.size()) return;
        const BriEvent& e = events[cur];
        if (!(e.pos < p)) return;
        const unsigned u = (unsigned)e.selector - 0xb4u;
        if (u < 4u && kBriNoOfTrainEvent[u] != -1) setRgbA(car, kBriNoOfTrainEvent[u]);
        cursor[car] = cur + 1;
    }

    // setTaikouBri 0x1c0f38: one event per car per call. The car's reference position is cum minus 2*halfLen of every earlier car whose cursor
    // is still live (the subtraction sits inside the `cursor != sentinel` branch), and a pending 0xb7 event shifts it by the car's halfLen.
    void setTaikouBri(float cum) {
        if (carCount <= 0) return;
        float p = cum;
        for (int i = 0; i < carCount; ++i) {
            const int cur = cursor[i];
            if (cur >= 0 && cur < (int)events.size()) {
                const float len = halfLen[i];
                const float off = events[cur].selector == 0xb7 ? len : 0.0f;
                setBriTrain(i, p - off);
                p = p - (len + len);
            }
        }
    }

    // __setdiststatus 0x1b2d58. depth[i] = the view depth (GL clip w) of car i's root anchor. Computes the projected Z, the distStatus of every
    // car, the per-category hide bits and fadeAlphaA/B. (The original reads the Z objCalcCoord stored on the previous frame.)
    void setDistStatus(const float* depth, int viewType) {
        const int n = carCount;
        if (n <= 0) return;
        for (int i = 0; i < n; ++i) z[i] = briProjectedZ(depth[i]);
        setDistStatusFromZ(viewType);
    }
    // the same with the cars' projected Z (_objctl +0xb8, 0..0xffffff) given directly
    void setDistStatusZ(const int32_t* zIn, int viewType) {
        const int n = carCount;
        if (n <= 0) return;
        for (int i = 0; i < n; ++i) z[i] = zIn[i];
        setDistStatusFromZ(viewType);
    }
    // the body of __setdiststatus on the stored z[]
    void setDistStatusFromZ(int viewType) {
        const int n = carCount;
        if (n <= 0) return;
        const uint32_t f = sysFlags;
        if ((int32_t)f < 0) {
            for (int i = 0; i < n; ++i) distStatus[i] = 0;
        } else if ((f & kBriSysSorted) == 0) {
            if ((f & kBriSysCycle) == 0) {
                for (int i = 0; i < n; ++i) distStatus[i] = 2;
            } else {
                for (int i = 0; i < n; ++i) distStatus[i] = prevDistStatus[i] == 1 ? 2 : 1;
            }
        } else {
            // sortbuff = {index, Z}; the original's shell sort (descending Z), gaps n/2, n/4, ... with the swap-and-walk-back inner loop
            int idx[kBriMaxCars];
            int32_t key[kBriMaxCars];
            for (int i = 0; i < n; ++i) { idx[i] = i; key[i] = z[i]; }
            for (int g = (n + (n >> 31)) >> 1; g > 0; g >>= 1) {
                if (n > g) {
                    for (int j = 0; j != n - g; ++j) {
                        if (key[j] < key[j + g]) {
                            int k = j;
                            for (;;) {
                                const int ti = idx[k]; const int32_t tk = key[k];
                                idx[k] = idx[k + g]; key[k] = key[k + g];
                                idx[k + g] = ti; key[k + g] = tk;
                                if (k - g < 0) break;
                                k -= g;
                                if (!(key[k] < key[k + g])) break;
                            }
                        }
                    }
                }
            }
            const int top = n == 1 ? 1 : 3;
            int nearCount = 0;
            for (int s = 0; s < n; ++s) {
                const int c = idx[s];
                if (objOff[c]) { distStatus[c] = 0; continue; }
                const int32_t zc = z[c];
                if (zc < hideDist) distStatus[c] = 0;
                else if (top > nearCount) { distStatus[c] = 2; ++nearCount; }
                else if (zc > lodFarZ) distStatus[c] = 2;
                else distStatus[c] = prevDistStatus[c] != 1 ? 1 : 2;
            }
        }
        const bool sorted = (f & kBriSysSorted) != 0;
        for (int i = 0; i < n; ++i) {
            const int st = distStatus[i];
            const int32_t zc = z[i];
            uint8_t& h = hid[i];
            auto cat = [&](int c, bool hide) { if (hide) h |= (uint8_t)(1u << c); else h &= (uint8_t)~(1u << c); };
            auto dflt = [&](bool hide) { cat(3, hide); cat(kBriCatOther, hide); };      // the switch's default branch: category 3 and tags > 0x10
            auto zzLamp = [&]() { cat(4, (f & kBriSysNoZZ) != 0); cat(5, (f & kBriSysNoLamp) != 0); };
            auto fadeWindow = [&]() {
                if (!sorted || zc < hideDist || zc > hideDist + 0xbb7) { fadeA[i] = fadeB[i] = 0x80; }
                else { fadeA[i] = fadeB[i] = ((zc - hideDist) * 0x80) / 3000; }          // sdiv 3000 (0xbb8)
            };
            if (st == 1) {
                cat(0, true); cat(1, true); cat(6, true); cat(2, false); dflt(false); zzLamp();
                fadeWindow();
            } else if (st == 2) {
                cat(0, true); cat(1, false);
                if (viewType >= 2) {                               // ViewType > 1: category 6 by the Z > 0x4650 rule (or always shown without the sorted flag)
                    if (!sorted) cat(6, false);
                    else cat(6, !(zc > 0x4650));
                }
                cat(2, true); dflt(false); zzLamp();
                fadeWindow();
                if (viewType < 2) {
                    cat(6, false);                                 // shown first ...
                    if (sorted) {
                        if (zc <= 0xea5f) cat(6, true);            // ... then hidden below Z = 60000 (0xea60)
                        else if (zc <= 0x1116f) {                  // ramp 60000..69999 on the B table only
                            volatile float fz = (float)(zc - 0xea60);
                            volatile float fm = fz * kBriRampMul;
                            fadeB[i] = (int)fm;                    // vcvt.s32.f32 truncation
                        }
                    }
                }
            } else if (st == 0) {
                cat(0, true); cat(1, true); cat(6, true); cat(2, true); dflt(true); cat(4, true); cat(5, true);
                fadeA[i] = fadeB[i] = 0;
            }
        }
    }

    // procBriTrain 0x1b2250, first half: every car's windowData words 0..10 step by 2 toward template[windowType[car]] (clamped, never overshooting).
    void procDamp() {
        for (int c = 0; c < carCount; ++c) {
            const BriTemplate& t = tmpl(windowType[c]);
            for (int k = 0; k < 11; ++k) {
                int& cur = wd[c][k];
                const int tg = t.w[k];
                if (cur == tg) continue;
                if (tg <= cur) { cur -= 2; if (cur < tg) cur = tg; }
                else { cur += 2; if (tg < cur) cur = tg; }
            }
        }
    }

    // One game frame in the original's order: RendMap's hideDistSetTrain, TaikouControl's setTaikouBri (cum = the train's cumDist), then
    // procTrainModel's tail (__setdiststatus, procBriTrain's damping). Query carOut() afterwards for the draw state.
    void stepFrame(float cum, const float* depth, int viewType) {
        setHideDist(viewType);
        setTaikouBri(cum);
        setDistStatus(depth, viewType);
        procDamp();
    }

    // procBriTrain 0x1b2250, per-object colour. (attr, linkFlags) of the object; returns whether procBriTrain writes rgb (the lamp/bsp
    // branches leave the object's own colour, 128 from openObject 0x200bbc) and the object's rgb words (0..128) and alpha word (0..128).
    // alpha = (fade * factor) >> 7 with the original's round-toward-zero for negatives.
    static int alphaMul(int fade, int factor) { const int v = fade * factor; return v >= 0 ? (v >> 7) : ((v + 0x7f) >> 7); }
    bool objectWords(int car, uint32_t attr, uint32_t linkFlags, int viewType, int rgb[3], int& alpha) const {
        const int* w = wd[car];
        if (attr & 0x10000u) {                                    // bre
            rgb[0] = w[4]; rgb[1] = w[5]; rgb[2] = w[6];
            alpha = alphaMul(viewType < 2 ? fadeB[car] : fadeA[car], w[7]);
            return true;
        }
        if (attr & 0x20000u) {                                    // bsp (never drawn: no model bound for typeTag 4, __settrainobjlink 0x1b2478)
            alpha = alphaMul(fadeB[car], w[9]);
            return false;
        }
        if (attr & 0x8000000u) {                                  // lamps
            alpha = alphaMul(fadeA[car], w[8]);
            return false;
        }
        if (linkFlags & 0x8000u) {                                // bn / zz: gray = t10
            rgb[0] = rgb[1] = rgb[2] = w[10];
            alpha = fadeA[car];
            return true;
        }
        if ((linkFlags & 0x4000u) && (sysFlags & kBriSysNightTex)) {
            rgb[0] = rgb[1] = rgb[2] = 0xc0;
            alpha = fadeA[car];
            return true;
        }
        rgb[0] = w[0]; rgb[1] = w[1]; rgb[2] = w[2];
        alpha = alphaMul(fadeA[car], w[3]);
        return true;
    }

    // __rendobj 0x201478 + DALObjectExecCommand 0x19a454: obj words -> the GL uColor. attr bit 0x40000 (bn) multiplies rgb by 0.25 when
    // !ConvTextureUse16 || zone == 1 (day); the command colour is word * 0.0078125f; rgb *= LightColor when ConvTextureUse16 && zone != 3.
    BriClass makeClass(int car, uint32_t attr, uint32_t linkFlags, int cat, const BriEnv& env) const {
        BriClass o;
        o.draw = (hid[car] & (1u << cat)) == 0;
        int rgbw[3] = {128, 128, 128};
        int a = 128;
        const bool set = objectWords(car, attr, linkFlags, env.viewType, rgbw, a);
        (void)set;
        float r[3] = {(float)rgbw[0], (float)rgbw[1], (float)rgbw[2]};
        if ((attr & 0x40000u) && (!env.convTextureUse16 || env.zone == 1)) {
            for (int k = 0; k < 3; ++k) { volatile float q = r[k] * 0.25f; r[k] = q; }
        }
        for (int k = 0; k < 3; ++k) {
            volatile float c = r[k] * 0.0078125f;
            float v = c;
            if (env.convTextureUse16 && env.zone != 3) { volatile float m = v * env.lightColor[k]; v = m; }
            o.rgb[k] = v;
        }
        volatile float al = (float)a * 0.0078125f;
        o.alpha = al;
        return o;
    }

    BriCarOut carOut(int car, const BriEnv& env) const {
        BriCarOut o;
        o.body = makeClass(car, 0, 0x1u, 1, env);              // b: link flags 0x1 (bsh 0x2000 gives the same colour)
        o.bn = makeClass(car, 0x40000u, 0x8000u, 1, env);
        o.zz = makeClass(car, 0, 0x28000u, 4, env);
        o.markers = makeClass(car, 0, 0x2u, 3, env);           // mf 0x2 / lf 0x2 / mb 0x4 / lb 0x4: plain
        o.lamps = makeClass(car, 0x8000000u, 0x804u, 5, env);
        o.bre = makeClass(car, 0x10000u, 0x8u, 6, env);
        o.distStatus = distStatus[car];
        o.fadeA = fadeA[car];
        o.fadeB = fadeB[car];
        o.windowType = windowType[car];
        o.z = z[car];
        return o;
    }
};

}  // namespace tkrun
}  // namespace dgf
