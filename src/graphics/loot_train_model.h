// src/graphics/loot_train_model.h - the 3D train model of the route-select page ("Normal Mode"), GL-free logic: the car chain of the
// train system slot 0 (linkTrainSuper 0x1b395c + __maptrain 0x1b2790) and the per-frame camera / state machine of
// procMenuTrainModel 0x1fef98. Source of truth: the Ghidra and Binary Ninja decompilations of the `dgf` ELF (they agree); every literal
// carries its address. The renderer (gl_renderer.h, drawLootModel) turns the poses and the view into draws.
//
// What the original does (verified against the GL command stream of the settled page, local nm02 trace, 11 car roots of frame 1):
//   * initMenuTrainModel 0x1fedb4 queues the formation (queueTrainModelTime 0x1b3a64: getTrainFormByID(rec[1]); the car list is
//     copied REVERSED when dir * formSign < 1, and with formSign > 0 every car id gets its 0x206 mirror alias toggled), mntrainmodel = 1.
//   * __maptrain 0x1b2790 (the load callback) builds each car's objects: object[1] of a car is turned by objRotF(0, -3.14, 0) when the
//     car's model flag (trainmdl id >= 0x207) is set; the body object ('b', car+8) feeds PdbGetBoundBox.
//   * linkTrainSuper 0x1b395c (state 2 of procMenuTrainModel): car i's root object gets car i-1's root as its parent and the local
//     translation (0, 0, +-(len_i + len_{i-1})) (negated when dir < 0); car 0's root is turned by objRotF(0, -3.14, 0) when dir < 0.
//     The world matrix of a child is parent.world * local (calccoord 0x200878), so only the root rotation is inherited down the chain.
//   * procMenuTrainModel's per-frame tail aims the window camera at car 0's root + (0, half the 'b' bound-box height, 0) from a point
//     offset by Rot_y(ldef.z) * Rot_x(ldef.y) * (0, 0, ldef.x), both easing 0.2 per frame toward their targets.
#pragma once

#include <cstdint>
#include <cstring>

#include "math.h"

namespace dgf {
namespace lootmodel {

// a float given as the bit pattern the decompilers print (0x41a1999a ...)
inline float bitsToFloat(uint32_t b) {
    float f;
    std::memcpy(&f, &b, sizeof f);
    return f;
}

// the objRotF literal of linkTrainSuper 0x1b395c and __maptrain 0x1b2790 (both decompilers print -3.14)
constexpr float kFlipRad = -3.14f;
// The look-at height above car 0's root is half the vertical extent of its `b` body's bound box (PdbGetBoundBox). The box data is not decoded
// (the PDB `trm` files are not in the data set); the AMS `b` part's vertex extent is used, widened by this margin on each side. MEASURED, not
// read: with the camera / chain model below, the 11 car-body MVPs of the original's settled page (E231-500, Yamanote A01, local nm02 trace frame
// 1) fix the look-at height at 1.9716 m, the decoded `b` extent of Yam15_1 gives 1.96165 m: the difference is 0.00995 m (0.01 to the trace's
// precision). One model measured: the margin is OPEN for the other trains.
constexpr float kBoundBoxMargin = 0.01f;

// the ease factor of the camera / look-at points (procMenuTrainModel 0x1fef98, literal 0x3e4ccccd)
constexpr float kEase = 0.2f;
// the exit drift step (procMenuTrainModel: xx += (float)counter * 0.1f, literal 0x3dcccccd)
constexpr float kExitDrift = 0.1f;

// ---- the car chain ------------------------------------------------------------------------------------------------------------
// One car of the train: the world pose of its parts. `origin` is the root object's world translation; `basis` holds the world
// directions of the model file's axes (x = lateral, y = up, z = along) as three consecutive triples (the layout drawCarMesh's
// `basis` argument uses): world = origin + basis[0..2] * x + basis[3..5] * y + basis[6..8] * z.
struct CarPose {
    float origin[3] = {0, 0, 0};
    float basis[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
};

// ids: the car list as the train system holds it (queueTrainModelTime has already reversed / toggled it). flags[i]: the model flag of
// car i (getTrainMdlByID 0x1b5bd0 reports 1 for ids >= 0x207). halfLen[i]: trainmdl +0x20 of car i (carTypeDef+0x20).
inline void buildChain(int dir, int cars, const bool* flipped, const float* halfLen, CarPose* out) {
    namespace g = gfx;
    g::ALMatrix world;
    g::sceVu0UnitMatrix(world);
    if (dir < 0) g::sceVu0RotMatrixY(kFlipRad, world, world);    // linkTrainSuper 0x1b395c: objRotF(car0 root, 0, -3.14, 0) when dir < 0
    for (int i = 0; i < cars; ++i) {
        if (i > 0) {
            float s = halfLen[i] + halfLen[i - 1];               // linkTrainSuper: carTypeDef+0x20 of the car and of its parent
            if (dir < 0) s = -s;                                 // objTransAbs(child, 0, 0, +-s)
            g::ALMatrix local, next;
            g::sceVu0UnitMatrix(local);
            local.m[2][3] = s;
            g::sceVu0MulMatrix(next, world, local);              // calccoord 0x200878: world = parent.world * local
            world = next;
        }
        g::ALMatrix part = world;
        if (flipped != nullptr && flipped[i]) {                  // __maptrain 0x1b2790: objRotF(object[1], 0, -3.14, 0) for a flagged car
            g::ALMatrix r;
            g::sceVu0UnitMatrix(r);
            g::sceVu0RotMatrixY(kFlipRad, r, r);
            g::sceVu0MulMatrix(part, world, r);
        }
        CarPose& p = out[i];
        for (int r = 0; r < 3; ++r) p.origin[r] = world.m[r][3];
        for (int c = 0; c < 3; ++c)
            for (int r = 0; r < 3; ++r) p.basis[c * 3 + r] = part.m[r][c];
    }
}

// ---- the per-frame state machine and camera -------------------------------------------------------------------------------------
// The statics of procMenuTrainModel (__traindispmove(int,int)::ldef / POS / LPOS / mode / xx / trno, 0x6e1770.., guard-initialised to
// zero) and the two globals it counts with (mntrainmodel 0x6e16c8, 0x6e16cc).
struct Clock {
    int mntrainmodel = 0;     // 0 idle, 1 wait for the train, 2 settle (9 frames), 3 steady, 4 / 5 leaving (0x21 frames; 5 frees the train)
    int counter = 0;          // DAT_006e16cc
    float ldef[3] = {0, 0, 0};    // {dist, tilt (x rotation), yaw (y rotation)}; the state-2 init writes 0x41a1999a, 0x3c23d70a, 0xc038cce2 (20.2, 0.01, -2.8875051)
    float off[3] = {0, 0, 0};     // ldef + 0xc: the camera offset the rotation chain produces
    float xx = 0;
    int mode = 0;             // 1 entering, 2 leaving
    float pos[3] = {0, 0, 0};     // POS (0x6e16f8..)
    float lpos[3] = {0, 0, 0};    // LPOS (0x6e170c..)
    // the effects of the train-system calls the machine makes (setBriTrainPattern, linkTrainSuper, onTrain / offTrain, freeTrainModel)
    bool linked = false;      // linkTrainSuper ran (the chain exists)
    bool on = false;          // onTrain 0x1b47a8 ran and offTrain 0x1b4808 has not (the cars are shown)
    bool freed = false;       // freeTrainModel 0x1b42c8 ran (state 5 finished): the train is gone
};

// The camera of one frame: WinSetView(win0, &eye, &look, 0.0).
struct View {
    bool valid = false;
    float eye[3] = {0, 0, 0};
    float look[3] = {0, 0, 0};
};

// The seam the machine reads (the train system): checkTrainReady(0) == 1, the world translation of car 0's root (object +0x8c / +0x9c /
// +0xac) and the 'b' bound box of car 0 ((box[+4] - box[+0x44]) * 0.5).
struct Env {
    bool ready = false;
    float root[3] = {0, 0, 0};
    float halfHeight = 0;
};

// The tail of procMenuTrainModel (label joined_r0x001ff282): runs after every state's own work, draws nothing itself.
inline View tail(Clock& c, const Env& env) {
    namespace g = gfx;
    View v;
    if (!env.ready) return v;                                // checkTrainReady(0) != 1
    if (c.mode == 2) c.xx = c.xx + static_cast<float>(c.counter) * kExitDrift;   // xx += VectorSignedToFloat(0x6e16cc) * 0.1
    if (c.xx < -20.0f) c.xx = -20.0f;                        // literal 0xc1a00000 (never reached: the drift is positive)
    g::ALVector dist{0.0f, 0.0f, c.ldef[0]};                 // __getcamerapos(..)::dist = {0, 0, ldef.x}
    g::ALMatrix m0, m1, m2;
    g::sceVu0UnitMatrix(m0);
    g::sceVu0RotMatrixX(c.ldef[1], m1, m0);
    g::sceVu0RotMatrixY(c.ldef[2], m2, m1);
    g::ALVector off;
    g::sceVu0ApplyMatrix(off, m2, dist);                     // -> ldef + 0xc
    c.off[0] = off.x; c.off[1] = off.y; c.off[2] = off.z;
    const float lookX = env.root[0];
    const float lookY = env.halfHeight + env.root[1];        // local_90.y = (box[+4] - box[+0x44]) * 0.5 + root.y
    const float lookZ = env.root[2];
    const float eyeX = lookX + c.off[0];
    const float eyeY = lookY + c.off[1];
    const float eyeZ = c.off[2] + lookZ;
    c.lpos[2] = c.lpos[2] + (lookZ - c.lpos[2]) * kEase;
    c.pos[0] = c.pos[0] + (eyeX - c.pos[0]) * kEase;
    c.lpos[0] = c.lpos[0] + (lookX - c.lpos[0]) * kEase;
    c.pos[1] = c.pos[1] + (eyeY - c.pos[1]) * kEase;
    c.lpos[1] = c.lpos[1] + (lookY - c.lpos[1]) * kEase;
    c.pos[2] = c.pos[2] + (eyeZ - c.pos[2]) * kEase;
    v.valid = true;
    v.eye[0] = c.pos[0] + c.xx;
    v.eye[1] = c.pos[1];
    v.eye[2] = c.pos[2];
    v.look[0] = c.lpos[0] + c.xx + c.xx;                     // the look-at point drifts twice as far as the eye
    v.look[1] = c.lpos[1];
    v.look[2] = c.lpos[2];
    return v;
}

// procMenuTrainModel (0x1fef98) for one menu tick: the five states, then the tail. `env.ready` is checkTrainReady(0) == 1.
inline View step(Clock& c, const Env& env) {
    switch (c.mntrainmodel) {
    case 1:                                                  // wait for the train
        if (c.counter == 0) c.counter = 1;
        if (env.ready) {
            c.mntrainmodel = 2;
            c.counter = 0;
        }
        break;                                               // the tail runs in this very frame (stale POS / LPOS: the cars are still off)
    case 2:                                                  // settle: link the chain, onTrain, the camera statics, 9 frames
        if (c.counter == 0) {
            c.linked = true;                                 // setBriTrainPattern(r6, -1); linkTrainSuper(0)
            c.on = true;                                     // onTrain(0)
            c.mode = 1;
            c.ldef[1] = bitsToFloat(0x3c23d70au);            // tilt  0.01
            c.ldef[2] = bitsToFloat(0xc038cce2u);            // yaw  -2.8875051
            c.ldef[0] = bitsToFloat(0x41a1999au);            // dist 20.2
            c.xx = 0.0f;
            c.pos[0] = bitsToFloat(0xc009afcdu);             // POS = (-2.151355, 2.310050, -8.283981)
            c.pos[1] = bitsToFloat(0x4013d7dcu);
            c.pos[2] = bitsToFloat(0xc1048b30u);
        }
        c.counter = c.counter + 1;
        if (c.counter > 8) {
            c.mntrainmodel = 3;
            c.counter = 0;
        }
        break;
    case 3:                                                  // steady: only the tail
        break;
    case 4:                                                  // leaving, the train stays loaded
        if (c.counter == 0) c.mode = 2;
        c.counter = c.counter + 1;
        if (c.counter > 0x20) {
            c.on = false;                                    // setBriTrainPatternLocal; offTrain(0); unlinkTrainSuper(0)
            c.linked = false;
            c.mntrainmodel = 0;
            c.counter = 0;
            return View{};
        }
        break;
    case 5:                                                  // leaving, the train is freed
        if (c.counter == 0) c.mode = 2;
        c.counter = c.counter + 1;
        if (c.counter > 0x20) {
            c.on = false;                                    // freeTrainModel(0); initBriTrain(-1)
            c.linked = false;
            c.freed = true;
            c.mntrainmodel = 0;
            c.counter = 0;
            return View{};
        }
        break;
    default:                                                 // mntrainmodel 0 (or out of range): the tail
        break;
    }
    return tail(c, env);
}

}  // namespace lootmodel
}  // namespace dgf
