// lib_train_model_test.cpp - the camera of the museum's 3D train viewer (graphics/lib_train_model.h: the camera part of __debugtraindispmove
// 0x1f6880 and __setcamerapos 0x1f67a0) against the original's behaviour as read from the decompiles (Ghidra and Binary Ninja agree): the
// statics' initial values, the arrow keys (pitch / yaw by 0.075), the Return level (zoom by 0.2), the clamps (pitch in [-1, 0], distance
// in [18, 40]), the S key (next car, reset), the bound box collision (the step is halved up to eight times, then dropped) and the 0.45 easing.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/lib_train_model.h"
using namespace dgf;
namespace lm = dgf::libmodel;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)
static bool near(float a, float b, float tol = 1e-4f) { return std::fabs(a - b) <= tol; }
static const float kY0 = lm::bitsToFloat(0xc0346d72u);   // the initial yaw (-2.8192), and its mirror
static const float kYp = lm::bitsToFloat(0x40346d72u);
static const float kP0 = lm::bitsToFloat(0xbcd47beeu);   // the initial pitch (-0.02606)

struct World {
    float root[lm::kMaxCars][3] = {};
    float halfLen[lm::kMaxCars] = {};
    float bmin[lm::kMaxCars][3] = {};
    float bmax[lm::kMaxCars][3] = {};
    lm::Env env;
    World(int cars, float len) {
        // car i's root at z = i * 2 * len (the chain of linkTrainSuper with equal cars), body box 3 wide, 3.5 high, 2 * len long
        for (int i = 0; i < cars; ++i) {
            root[i][2] = float(i) * 2.0f * len;
            halfLen[i] = len;
            bmin[i][0] = -1.5f; bmin[i][1] = 0.0f; bmin[i][2] = -len;
            bmax[i][0] = 1.5f;  bmax[i][1] = 3.5f; bmax[i][2] = len;
        }
        env.cars = cars;
        env.root = root;
        env.halfLen = halfLen;
        env.halfHeight = 1.75f;
        env.boxMin = bmin;
        env.boxMax = bmax;
    }
};

int main() {
    // -- 1. the initial statics --
    lm::Cam c;
    CHECK(c.ldef[0] == 30.0f && c.ldef[1] == 0.0f && c.ldef[2] == 0.0f, "before the first init ldef = (30.0, 0, 0): the data image of 0x60b54c (the original's timeline rows before the train is ready)");
    lm::init(c);
    CHECK(near(c.ldef[0], 18.0f, 1e-6f) && near(c.ldef[1], kP0, 1e-5f) && near(c.ldef[2], kY0, 2e-3f), "ldef = (18.0, -0.0259, -2.8)");
    CHECK(near(c.pos[0], -2.151355f, 1e-5f) && near(c.pos[1], 2.310050f, 1e-5f) && near(c.pos[2], -8.283981f, 1e-5f), "POS init");
    CHECK(c.trno == 0 && c.plusz == 0.0f, "trno, plusz");

    // -- 2. an idle step: the targets and the 0.45 easing --
    World w1(1, 10.0f);
    lm::Input in;
    const lm::View v1 = lm::step(c, in, w1.env);
    {
        // target: look = (0, 1.75, 0), eye = look + Rot_y(-2.8) Rot_x(-0.0259) (0, 0, 18)
        float off[3];
        lm::cameraOffset(18.0f, c.ldef[1], c.ldef[2], off);
        const float eye[3] = {0 + off[0], 1.75f + off[1], 0 + off[2]};
        CHECK(near(off[0], 18.0f * std::sin(kY0) * std::cos(-0.0259f), 0.02f) && off[2] < -16.0f, "the offset: yaw -2.8 puts the eye behind (z < 0)");
        CHECK(v1.valid && near(v1.eye[0], -2.151355f + (eye[0] + 2.151355f) * 0.45f, 1e-3f) && near(v1.eye[1], 2.310050f + (eye[1] - 2.310050f) * 0.45f, 1e-3f) &&
                  near(v1.eye[2], -8.283981f + (eye[2] + 8.283981f) * 0.45f, 1e-3f),
              "POS eases 0.45 toward the eye target");
        CHECK(near(v1.look[0], 0.0f * 0.45f) && near(v1.look[1], 1.75f * 0.45f) && near(v1.look[2], 0.0f), "LPOS eases 0.45 from the zero start toward the look-at point");
    }
    // converges
    lm::View v;
    for (int i = 0; i < 60; ++i) v = lm::step(c, in, w1.env);
    CHECK(near(v.look[1], 1.75f, 1e-3f), "LPOS reaches the look-at point");

    // -- 3. the arrow keys: one direction at a time, 0.075 per tick --
    {
        lm::Cam k; lm::init(k);
        in = lm::Input{};
        in.level = 0x2000;   // right
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[2], kY0 + 0.075f, 3e-3f) && near(k.ldef[1], kP0, 1e-5f), "right: yaw + 0.075");
        in.level = 0x8000;   // left
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[2], kY0, 3e-3f), "left: yaw - 0.075");
        in.level = 0x1000;   // up
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[1], kP0 - 0.075f, 1e-4f), "up: pitch - 0.075");
        in.level = 0x4000;   // down: back to -0.0259, then 0.049 -> held at 0 by the clamp
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[1], kP0, 1e-4f), "down: pitch + 0.075");
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[1], 0.0f, 1e-6f), "pitch is held at 0");
        in.level = 0x1000 | 0x2000;   // up wins over right
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[1], -0.075f, 1e-4f) && near(k.ldef[2], kY0, 3e-3f), "up before right in the priority");
        // pitch floor
        in.level = 0x1000;
        for (int i = 0; i < 30; ++i) lm::step(k, in, w1.env);
        CHECK(near(k.ldef[1], -1.0f, 1e-6f), "pitch is held at -1.0");
        // the master controller type 1 has no camera keys (the mask 0x1d)
        lm::Cam k1; lm::init(k1);
        in = lm::Input{};
        in.dencon = 1;
        in.level = 0x2000;
        lm::step(k1, in, w1.env);
        CHECK(near(k1.ldef[2], kY0, 3e-3f), "getIsDencon() == 1: no camera keys");
    }

    // -- 4. Return (level 0x800) + up / down zoom by 0.2; the distance is held in [18, 40] --
    {
        lm::Cam k; lm::init(k);
        in = lm::Input{};
        in.level = 0x800 | 0x4000;   // Return + down: out
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[0], 18.2f, 1e-4f) && near(k.ldef[1], kP0, 1e-5f), "Return + down: distance + 0.2, the pitch stays");
        in.level = 0x800 | 0x1000;   // Return + up: in
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[0], 18.0f, 1e-4f), "Return + up: distance - 0.2");
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[0], 18.0f, 1e-6f), "the distance is held at 18.0");
        in.level = 0x800 | 0x4000;
        for (int i = 0; i < 200; ++i) lm::step(k, in, w1.env);
        CHECK(near(k.ldef[0], 40.2f, 1e-3f) || near(k.ldef[0], 40.0f, 1e-3f), "the distance stops near 40 (clamped at the start of each step)");
        CHECK(k.ldef[0] <= 40.2001f, "never past 40.2");
        in.level = 0x800 | 0x2000;   // Return + right: not a zoom, nothing
        const float before = k.ldef[2];
        lm::step(k, in, w1.env);
        CHECK(near(k.ldef[2], before, 1e-6f), "Return + right: nothing");
    }

    // -- 5. the S key: next car, reset (20.0, -0.0259, +-2.8 on the side it was on) --
    {
        World w3(3, 10.0f);
        lm::Cam k; lm::init(k);
        in = lm::Input{};
        in.level = 0x800 | 0x4000;
        for (int i = 0; i < 10; ++i) lm::step(k, in, w3.env);
        in = lm::Input{};
        in.level = 0x1000;
        for (int i = 0; i < 5; ++i) lm::step(k, in, w3.env);
        in = lm::Input{};
        in.edge = 0x10;
        lm::step(k, in, w3.env);
        CHECK(k.trno == 1, "S: trno 1");
        CHECK(near(k.ldef[0], 20.0f, 1e-5f) && near(k.ldef[1], kP0, 1e-5f) && near(k.ldef[2], kY0, 3e-3f), "S: distance 20, pitch -0.0259, yaw -2.8 (the side it was on)");
        lm::step(k, in, w3.env);
        lm::step(k, in, w3.env);
        CHECK(k.trno == 0, "S wraps after the last car");
        k.ldef[2] = 1.0f;
        lm::step(k, in, w3.env);
        CHECK(near(k.ldef[2], kYp, 1e-4f), "S: a yaw on the positive side resets to +2.8");
        // the camera follows car trno's root
        lm::Cam k2; lm::init(k2);
        in = lm::Input{};
        in.edge = 0x10;
        lm::step(k2, in, w3.env);
        lm::View vv;
        in = lm::Input{};
        for (int i = 0; i < 80; ++i) vv = lm::step(k2, in, w3.env);
        CHECK(near(vv.look[2], w3.root[1][2], 1e-3f) && near(vv.look[1], 1.75f, 1e-3f), "the look-at point is car 1's root (+ half the height)");
        // dencon 4: the reset distance is 18.0
        lm::Cam k4; lm::init(k4);
        in = lm::Input{};
        in.dencon = 4;
        in.edge = 0x10;
        lm::step(k4, in, w3.env);
        CHECK(near(k4.ldef[0], 18.0f, 1e-5f), "getIsDencon() == 4: reset distance 18.0");
        // dencon >= 5: no key handling at all
        lm::Cam k5; lm::init(k5);
        in = lm::Input{};
        in.dencon = 5;
        in.level = 0x2000;
        in.edge = 0x10;
        lm::step(k5, in, w3.env);
        CHECK(k5.trno == 0 && near(k5.ldef[2], kY0, 1e-4f), "getIsDencon() == 5: ignored");
    }

    // -- 6. the collision test: the eye inside a (4.5 widened) car box --
    {
        World w(1, 10.0f);
        float eye[3] = {0, 1, 0};
        CHECK(lm::eyeInCarBox(w.env, 0, eye), "inside the box");
        eye[0] = 1.5f + 4.5f - 0.01f;
        CHECK(lm::eyeInCarBox(w.env, 0, eye), "inside the widened box (x just under 6.0)");
        eye[0] = 6.0f;
        CHECK(!lm::eyeInCarBox(w.env, 0, eye), "x = max + 4.5 is outside (strict)");
        eye[0] = -6.0f;
        CHECK(lm::eyeInCarBox(w.env, 0, eye), "x = min - 4.5 is inside (non-strict)");
        World w2(3, 10.0f);
        float e2[3] = {0, 1, 41.0f};   // car 2: z shift 2 * (10 + 10) = 40, box z [30, 50]
        CHECK(lm::eyeInCarBox(w2.env, 2, e2), "the box of the third car is shifted along z by twice the half lengths in front");
        e2[2] = 24.0f;                 // 30 - 4.5 = 25.5 > 24
        CHECK(!lm::eyeInCarBox(w2.env, 2, e2), "and not before its widened start");
        // every try blocked: the step is dropped (the angles stay)
        World wb(1, 40.0f);   // a huge box (z -40 .. 40, x +-1.5, widened 4.5): the eye at z -16.9, x -6.0 is at the edge
        wb.bmin[0][0] = -20.0f; wb.bmax[0][0] = 20.0f;
        lm::Cam k; lm::init(k);
        lm::Input in2;
        in2.level = 0x2000;
        lm::View vb = lm::step(k, in2, wb.env);
        CHECK(near(k.ldef[2], kY0, 3e-3f) && near(k.ldef[1], kP0, 1e-5f), "blocked on all eight tries: the step is dropped");
        CHECK(vb.valid, "the window camera still eases");
        // a blocked first try, free after halving: the delta is the halved one
        World wc(1, 10.0f);
        lm::Cam kc; lm::init(kc);
        // eye (yaw -2.8): x = -6.0 .. ; shrink the box so that exactly the half step is free: find the x of the eye at yaw -2.725 and -2.7625
        float offA[3], offB[3];
        lm::cameraOffset(18.0f, kP0, kY0 + 0.075f, offA);
        lm::cameraOffset(18.0f, kP0, kY0 + 0.0375f, offB);
        // a box whose widened lower z edge lies between the two eyes' z (the eye moves along z as the yaw turns toward 3.14 / 0)
        wc.bmin[0][2] = 0.5f * (offA[2] + offB[2]) + 4.5f;
        wc.bmax[0][2] = 50.0f;
        wc.bmin[0][0] = -50.0f; wc.bmax[0][0] = 50.0f; wc.bmin[0][1] = -50.0f; wc.bmax[0][1] = 50.0f;
        lm::Input in3;
        in3.level = 0x2000;
        const bool aBlocked = [&] { float e[3]; float look[3]; lm::setCameraPos(kc, wc.env, offA, look, e); return lm::eyeInCarBox(wc.env, 0, e); }();
        const bool bBlocked = [&] { float e[3]; float look[3]; lm::setCameraPos(kc, wc.env, offB, look, e); return lm::eyeInCarBox(wc.env, 0, e); }();
        lm::step(kc, in3, wc.env);
        if (aBlocked && !bBlocked) CHECK(near(kc.ldef[2], kY0 + 0.0375f, 3e-3f), "the first try blocked, the halved one free: yaw + 0.0375");
        else std::printf("note: collision geometry did not separate the tries (%d %d)\n", aBlocked, bBlocked);
    }

    // -- 7. rotateInfinity --
    {
        float a = 3.2f, b = -3.2f, d = 3.0f;
        lm::rotateInfinity(a);
        lm::rotateInfinity(b);
        lm::rotateInfinity(d);
        CHECK(near(a, 3.2f - 6.28f) && near(b, -3.2f + 6.28f) && near(d, 3.0f), "rotateInfinity wraps at 3.14 with 6.28");
    }

    std::printf(failures ? "lib_train_model_test: %d FAILED\n" : "lib_train_model_test: all passed\n", failures);
    return failures ? 1 : 0;
}
