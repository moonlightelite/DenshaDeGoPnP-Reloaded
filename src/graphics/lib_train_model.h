// src/graphics/lib_train_model.h - the camera of the museum's 3D train viewer (the model ring), GL-free logic: the camera part of
// __debugtraindispmove 0x1f6880 (procLibTrainModel 0x1f77cc calls it every menu tick while the model page is up) and __setcamerapos 0x1f67a0.
// Source of truth: the Ghidra and Binary Ninja decompilations of the `dgf` ELF (they agree); every literal carries its address.
//
// What the viewer does (statics of __debugtraindispmove: ldef 0x60b54c (dist, pitch, yaw, then the offset vector the rotation chain makes at
// +0xc), POS 0x6de92c, LPOS 0x6de940, LGTPOS 0x6de954, LGTLPOS 0x6de968, LGTPOS2 0x6de97c, LGTLPOS2 0x6de990, plusz 0x6de9a0, trno 0x6de9a4):
//   * when the first train slot becomes ready the statics are initialised (the `param_1 != 0` call): ldef = (18.0, -0.0259, -2.8),
//     POS = LGTPOS = LGTPOS2 = (-2.1511, 2.3099, -8.2842), plusz = 0, trno = 0.
//   * the pad level word (denkeyP[0] + 0x2c) steers: up / down turn the pitch by -+0.075, left / right the yaw by -+0.075 (one direction at a
//     time, in that priority); with the Return level (0x800) held up / down zoom by -+0.2 instead. The S key edge (denkeyP[0] + 0x34 bit 4)
//     steps `trno` to the next car, resets the distance (20.0) and the pitch and puts the yaw back to +-2.8 on the side it was on.
//   * the camera looks at car `trno`'s root (+ half the height of car 0's body bound box, + plusz) from root + Rot_y(yaw) * Rot_x(pitch) * (0, 0, dist).
//     A step is tried up to eight times, halving the three deltas whenever the new eye would lie inside the (4.5 widened) bound box of any
//     car; after eight failures the step is dropped.
//   * the angles wrap at 3.14 / 6.28 (rotateInfinity 0x1b1c44), the pitch is held in [-1.0, 0], the distance in [18.0, 40.0].
//   * the window camera eases toward the target at 0.45 per tick: WinSetView(win, POS, LPOS, 0.0).
#pragma once

#include <cstdint>
#include <cstring>

#include "math.h"

namespace dgf {
namespace libmodel {

inline float bitsToFloat(uint32_t b) {
    float f;
    std::memcpy(&f, &b, sizeof f);
    return f;
}

constexpr int kMaxCars = 32;                 // the train system's car array (trainsys +0x294 .. 0x20 entries of 0x60 bytes)
constexpr float kBoxMargin = 4.5f;           // the bound box widening of the collision test (literal 0x40900000)
constexpr float kEase = 0.45f;               // POS / LPOS (literal 0x3ee66666)

struct Cam {
    bool inited = false;
    float ldef[3] = {30.0f, 0, 0};           // dist, pitch (x rotation), yaw (y rotation); the data image of 0x60b54c holds 0x41f00000 (30.0) before the first init
    float off[3] = {0, 0, 0};                // ldef + 0xc
    float pos[3] = {0, 0, 0};                // POS
    float lpos[3] = {0, 0, 0};               // LPOS
    float lgtpos[3] = {0, 0, 0};             // LGTPOS
    float lgtlpos[3] = {0, 0, 0};            // LGTLPOS
    float lgtpos2[3] = {0, 0, 0};            // LGTPOS2
    float lgtlpos2[3] = {0, 0, 0};           // LGTLPOS2
    float plusz = 0.0f;
    int trno = 0;
    float light1[3] = {0, 0, 0};             // getLightInfo()[0..2] = LGTLPOS - LGTPOS
    float light2[3] = {0, 0, 0};             // getLightInfo()[4..6] = LGTLPOS2 - LGTPOS2
};

// The seam the camera reads (the train system slot 0): the cars and their placement.
struct Env {
    int cars = 0;                                      // trainsys + 8
    const float (*root)[3] = nullptr;                  // the world translation of each car's root object (+0x8c / +0x9c / +0xac)
    const float* halfLen = nullptr;                    // trainmdl +0x20 of each car (the bound box shift of the cars behind the first)
    float halfHeight = 0.0f;                           // (box[+4] - box[+0x44]) * 0.5 of car 0's body bound box (__setcamerapos)
    const float (*boxMin)[3] = nullptr;                // the extents of each car's body bound box (x lateral, y up, z along), model space
    const float (*boxMax)[3] = nullptr;
};

// The inputs of one tick.
struct Input {
    uint32_t level = 0;                                // denkeyP[0] + 0x2c
    uint32_t edge = 0;                                 // denkeyP[0] + 0x34
    int dencon = 0;                                    // getIsDencon()
};

struct View {
    bool valid = false;
    float eye[3] = {0, 0, 0};
    float look[3] = {0, 0, 0};
};

// rotateInfinity 0x1b1c44
inline void rotateInfinity(float& v) {
    if (3.14f < v) v = v - 6.28f;
    if (v < -3.14f) v = v + 6.28f;
}

// __debugtraindispmove(1, ..): the statics are set when the first train slot is ready
inline void init(Cam& c) {
    c.inited = true;
    c.ldef[0] = bitsToFloat(0x41900000u);              // 18.0
    c.ldef[1] = bitsToFloat(0xbcd47beeu);              // -0.025906
    c.ldef[2] = bitsToFloat(0xc0346d72u);              // -2.8 (-2.80...)
    c.pos[0] = c.lgtpos[0] = c.lgtpos2[0] = bitsToFloat(0xc009afcdu);   // -2.151355
    c.pos[1] = c.lgtpos[1] = c.lgtpos2[1] = bitsToFloat(0x4013d7dcu);   // 2.310050
    c.pos[2] = c.lgtpos[2] = c.lgtpos2[2] = bitsToFloat(0xc1048b30u);   // -8.283981
    c.plusz = 0.0f;
    c.trno = 0;
}

// __setcamerapos 0x1f67a0: the look-at point (car trno's root + (0, halfHeight, plusz)) and the eye (look + offset)
inline void setCameraPos(const Cam& c, const Env& e, const float* off, float* look, float* eye) {
    const int t = (c.trno >= 0 && c.trno < e.cars) ? c.trno : 0;
    const float* r = e.root[t];
    look[0] = r[0];
    eye[0] = r[0] + off[0];
    look[1] = r[1] + e.halfHeight;
    eye[1] = off[1] + look[1];
    look[2] = r[2] + c.plusz;
    eye[2] = look[2] + off[2];
}

// the offset vector Rot_y(yaw) * Rot_x(pitch) * (0, 0, dist) (sceVu0UnitMatrix, sceVu0RotMatrixX, sceVu0RotMatrixY, sceVu0ApplyMatrix)
inline void cameraOffset(float dist, float pitch, float yaw, float* out) {
    namespace g = gfx;
    g::ALVector d{0.0f, 0.0f, dist};
    g::ALMatrix m0, m1, m2;
    g::sceVu0UnitMatrix(m0);
    g::sceVu0RotMatrixX(pitch, m1, m0);
    g::sceVu0RotMatrixY(yaw, m2, m1);
    g::ALVector o;
    g::sceVu0ApplyMatrix(o, m2, d);
    out[0] = o.x;
    out[1] = o.y;
    out[2] = o.z;
}

// the eye lies inside the bound box of car i (widened by 4.5; the cars behind the first are shifted along z by twice the half lengths in front)
inline bool eyeInCarBox(const Env& e, int i, const float* eye) {
    const float* lo = e.boxMin[i];
    const float* hi = e.boxMax[i];
    float minZ = lo[2], maxZ = hi[2];   // every corner's z gets `+ len + len` per car in front (a monotone map: it carries the extremes)
    for (int j = 0; j < i; ++j) {
        minZ = minZ + e.halfLen[j] + e.halfLen[j];
        maxZ = maxZ + e.halfLen[j] + e.halfLen[j];
    }
    return eye[0] < hi[0] + kBoxMargin && lo[0] - kBoxMargin <= eye[0] && eye[1] < hi[1] + kBoxMargin && lo[1] - kBoxMargin <= eye[1] &&
           eye[2] < maxZ + kBoxMargin && minZ - kBoxMargin <= eye[2];
}

// The camera part of __debugtraindispmove for one tick (the train slot 0 is ready): input, the collision loop, the clamps, the targets and the easing.
inline View step(Cam& c, const Input& in, const Env& e) {
    namespace g = gfx;
    View v;
    if (!c.inited || e.cars < 1 || e.root == nullptr) return v;
    float dPitch = 0.0f, dYaw = 0.0f, dDist = 0.0f;
    const unsigned dc = static_cast<unsigned>(in.dencon);
    if (dc < 5 && ((1u << (dc & 0xffu)) & 0x1du) != 0) {
        if ((in.level & 0x800) == 0) {
            if (in.level & 0x1000) dPitch = -0.075f;
            else if (in.level & 0x4000) dPitch = 0.075f;
            else if (in.level & 0x8000) dYaw = -0.075f;
            else if (in.level & 0x2000) dYaw = 0.075f;
        } else {
            if (in.level & 0x1000) dDist = -0.2f;
            else if (in.level & 0x4000) dDist = 0.2f;
        }
    }
    bool reset = false;
    float resetDist = 0.0f;
    if (in.dencon >= 0) {
        if (in.dencon < 4) {
            if ((in.edge & 0x10) != 0) {
                reset = true;
                resetDist = bitsToFloat(0x41a00000u);      // 20.0
            }
        } else if (in.dencon == 4 && (in.edge & 0x10) != 0) {
            reset = true;
            resetDist = bitsToFloat(0x41900000u);          // 18.0
        }
    }
    if (reset) {
        c.trno = c.trno + 1;
        if (e.cars <= c.trno) c.trno = 0;
        const bool right = 0.0f < c.ldef[2];
        c.ldef[2] = bitsToFloat(0xc0346d72u);              // -2.8, +2.8 on the side the yaw was on
        if (right) c.ldef[2] = bitsToFloat(0x40346d72u);
        c.ldef[1] = bitsToFloat(0xbcd47beeu);
        c.ldef[0] = resetDist;
    } else if (40.0f < c.ldef[0]) {
        c.ldef[0] = bitsToFloat(0x42200000u);              // 40.0
    }
    // the collision loop: up to eight tries, the deltas halved after each blocked one
    int tries = 8;
    do {
        float off[3], look[3], eye[3];
        cameraOffset(dDist + c.ldef[0], dPitch + c.ldef[1], dYaw + c.ldef[2], off);
        setCameraPos(c, e, off, look, eye);
        bool blocked = false;
        for (int i = 0; i < e.cars && !blocked; ++i) blocked = eyeInCarBox(e, i, eye);
        if (!blocked) {
            c.ldef[1] = c.ldef[1] + dPitch;
            c.ldef[2] = c.ldef[2] + dYaw;
            c.ldef[0] = c.ldef[0] + dDist;
            break;
        }
        --tries;
        dPitch = dPitch * 0.5f;
        dYaw = dYaw * 0.5f;
        dDist = dDist * 0.5f;
    } while (tries != 0);
    rotateInfinity(c.ldef[1]);
    rotateInfinity(c.ldef[2]);
    const float p = c.ldef[1];
    if (p < -1.0f) c.ldef[1] = -1.0f;
    else if (0.0f < p) c.ldef[1] = 0.0f;
    if (c.ldef[0] < 18.0f) c.ldef[0] = bitsToFloat(0x41900000u);
    cameraOffset(c.ldef[0], c.ldef[1], c.ldef[2], c.off);
    float look[3], eye[3];
    setCameraPos(c, e, c.off, look, eye);
    // the light state follows the camera (setLight): the primary light eases at 0.05 / 0.25, the second at 0.5 / 0.8
    for (int k = 0; k < 3; ++k) {
        c.lgtpos[k] = c.lgtpos[k] + (eye[k] - c.lgtpos[k]) * 0.05f;
        c.lgtlpos[k] = c.lgtlpos[k] + (look[k] - c.lgtlpos[k]) * 0.25f;
        c.light1[k] = c.lgtlpos[k] - c.lgtpos[k];
    }
    for (int k = 0; k < 3; ++k) {
        c.lgtlpos2[k] = c.lgtlpos2[k] + (look[k] - c.lgtlpos2[k]) * 0.8f;
        c.lgtpos2[k] = c.lgtpos2[k] + (eye[k] - c.lgtpos2[k]) * 0.5f;
        c.light2[k] = c.lgtlpos2[k] - c.lgtpos2[k];
    }
    for (int k = 0; k < 3; ++k) {
        c.pos[k] = c.pos[k] + (eye[k] - c.pos[k]) * kEase;
        c.lpos[k] = c.lpos[k] + (look[k] - c.lpos[k]) * kEase;
    }
    v.valid = true;
    for (int k = 0; k < 3; ++k) {
        v.eye[k] = c.pos[k];
        v.look[k] = c.lpos[k];
    }
    return v;
}

}  // namespace libmodel
}  // namespace dgf
