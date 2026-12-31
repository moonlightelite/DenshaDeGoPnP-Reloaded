// loot_train_model_test.cpp - the 3D train of the route-select page (graphics/loot_train_model.h): the car chain (linkTrainSuper 0x1b395c,
// __maptrain 0x1b2790) and procMenuTrainModel 0x1fef98 (state machine + camera) against the original's GL command stream of the settled page
// (Yamanote A01, the E231-500: 11 cars, the MVP of every car body in frame 1 of the local nm02 trace) and against the decompiles.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "graphics/loot_train_model.h"
#include "render/scene_camera.h"

using namespace dgf;
namespace lm = dgf::lootmodel;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } } while (0)
#define NEAR(a, b, tol, msg) do { const double va = (a), vb = (b); if (!(std::fabs(va - vb) <= (tol))) { std::printf("FAIL %s: %.6f vs %.6f (%s:%d)\n", msg, va, vb, __FILE__, __LINE__); ++failures; } } while (0)

// the settled camera of the E231-500 page: ldef = {20.2, 0.01, -2.8875051}, look-at height = half the 'b' extent of Yam15_1 + the box margin
static lm::View settle(lm::Clock& c, float halfHeight, int frames) {
    lm::Env env;
    env.ready = true;
    env.halfHeight = halfHeight;
    lm::View v;
    for (int i = 0; i < frames; ++i) v = lm::step(c, env);
    return v;
}

int main() {
    // ---- the car chain ----
    {
        lm::CarPose p[4];
        const bool flipped[4] = {true, false, false, false};
        const float half[4] = {10.0f, 10.0f, 10.0f, 10.0f};
        lm::buildChain(+1, 4, flipped, half, p);
        for (int i = 0; i < 4; ++i) {                          // dir > 0: the chain runs along +z, 20 m per car (len + len of the parent)
            NEAR(p[i].origin[0], 0.0, 1e-5, "chain x");
            NEAR(p[i].origin[2], 20.0 * i, 1e-4, "chain z");
        }
        // the flagged car is turned by objRotF(0, -3.14, 0) about its root, the others keep the identity
        NEAR(p[1].basis[0], 1.0, 1e-6, "car 1 x axis");
        NEAR(p[1].basis[8], 1.0, 1e-6, "car 1 z axis");
        NEAR(p[0].basis[0], -1.0, 1e-5, "car 0 x axis is turned half a turn");
        NEAR(p[0].basis[8], -1.0, 1e-5, "car 0 z axis is turned half a turn");
        NEAR(p[0].basis[4], 1.0, 1e-6, "car 0 keeps its up axis");
        // the quantised rotation (sceVu0RotMatrixY: 65536 steps per turn): -3.14 rad is -32752 steps = -3.1399628 rad
        NEAR(p[0].basis[2], std::sin(-3.1399628) * -1.0, 2e-5, "car 0 residual of the -3.14 literal");
    }
    {
        lm::CarPose p[3];
        const float half[3] = {10.0f, 9.0f, 10.0f};
        lm::buildChain(-1, 3, nullptr, half, p);              // dir < 0: the root is turned, the children inherit it and step -(len + len)
        NEAR(p[1].origin[2], 19.0, 1e-3, "dir<0 chain z (len 10 + 9)");
        NEAR(p[2].origin[2], 38.0, 1e-3, "dir<0 chain z");
        NEAR(p[0].basis[0], -1.0, 1e-5, "dir<0: every car is turned with the root");
        NEAR(p[2].basis[8], -1.0, 1e-5, "dir<0: the last car too");
    }

    // ---- the settled camera against the original's MVPs ----
    {
        lm::Clock c;
        c.mntrainmodel = 1;
        const float halfHeight = 1.96165f + lm::kBoundBoxMargin;                // decoded 'b' extent 0.1711 .. 4.0944 of Yam15_1, + the margin
        lm::Env env;
        env.ready = true;
        env.halfHeight = halfHeight;
        lm::View v = lm::step(c, env);
        CHECK(c.mntrainmodel == 2 && c.counter == 0, "state 1 -> 2 in the frame the train is ready");
        CHECK(v.valid, "the tail runs in the transition frame");
        NEAR(v.eye[0], v.look[0], 1e-6, "transition frame: ldef is still zero, eye == look (x)");
        NEAR(v.eye[2], v.look[2], 1e-6, "transition frame: eye == look (z)");
        v = lm::step(c, env);                                                   // state 2 init: ldef, POS
        CHECK(c.mode == 1 && c.counter == 1, "state 2 init");
        NEAR(c.ldef[0], 20.2, 1e-5, "ldef.x");
        NEAR(c.ldef[1], 0.01, 1e-7, "ldef.y");
        NEAR(c.ldef[2], -2.8875051, 1e-6, "ldef.z");
        for (int i = 0; i < 7; ++i) lm::step(c, env);
        CHECK(c.mntrainmodel == 2, "still settling after 8 counted frames");
        lm::step(c, env);
        CHECK(c.mntrainmodel == 3 && c.counter == 0, "state 3 after 9 counted frames");
        v = settle(c, halfHeight, 120);
        NEAR(v.look[1], halfHeight, 1e-4, "look-at height");
        NEAR(v.eye[0], -5.0768, 2e-3, "settled eye x");
        NEAR(v.eye[1], halfHeight - 0.2014, 2e-3, "settled eye y");
        NEAR(v.eye[2], -19.5506, 2e-3, "settled eye z");

        // the body quantisation centre of the last car (identity pose, 200 m down the chain; law offset of Yam15_1's `b`) in view space is the
        // translation column of the original's MVP for that draw: (50.0634, -1.8705, -213.7967) (nm02 frame 1, draw 42)
        lm::CarPose pose[11];
        bool flipped[11] = {true};
        float half[11];
        for (int i = 0; i < 11; ++i) half[i] = 10.0f;
        lm::buildChain(+1, 11, flipped, half, pose);
        SceneCameraPose cam = sceneCameraPoseFromView(v.eye, v.look, 0.0f, 0.0f, 0.0f);
        const Mat4 view = mat4LookAt(cam.eye, cam.center, cam.up);
        const float law[3] = {0.2047427f, 2.0314422f, -0.0263359f};         // file (lateral, up, along)
        auto toView = [&](const lm::CarPose& cp, float out[3]) {
            const float* b = cp.basis;
            float w[3];
            for (int k = 0; k < 3; ++k) w[k] = cp.origin[k] + b[k] * law[0] + b[3 + k] * law[1] + b[6 + k] * law[2];
            out[0] = view.m[0] * w[0] + view.m[4] * w[1] + view.m[8] * w[2] + view.m[12];
            out[1] = view.m[1] * w[0] + view.m[5] * w[1] + view.m[9] * w[2] + view.m[13];
            out[2] = view.m[2] * w[0] + view.m[6] * w[1] + view.m[10] * w[2] + view.m[14];
        };
        float v10[3], v0[3];
        toView(pose[10], v10);
        toView(pose[0], v0);
        NEAR(v10[0], 50.06343789, 4e-3, "last car body centre, view x");
        NEAR(v10[1], -1.87054822, 4e-3, "last car body centre, view y");
        NEAR(v10[2], -213.79666138, 4e-3, "last car body centre, view z");
        NEAR(v0[0], 0.20483247, 4e-3, "first car body centre, view x");
        NEAR(v0[1], 0.0600864, 4e-3, "first car body centre, view y");
        NEAR(v0[2], -20.17495728, 4e-3, "first car body centre, view z");
    }

    // ---- the swoop: POS starts at (-2.151355, 2.310050, -8.283981) and eases 0.2 per frame ----
    {
        lm::Clock c;
        c.mntrainmodel = 1;
        lm::Env env;
        env.ready = true;
        env.halfHeight = 1.97165f;
        lm::step(c, env);                                       // transition frame
        const float lposA[3] = {c.lpos[0], c.lpos[1], c.lpos[2]};
        NEAR(lposA[1], 0.2 * 1.97165, 1e-5, "LPOS eases from zero in the transition frame");
        const lm::View first = lm::step(c, env);                // the first frame with the cars on: POS reset, then one ease step
        const double offY = c.off[1];
        NEAR(first.eye[0], -2.151355 + (c.off[0] - -2.151355) * 0.2, 1e-3, "first visible frame: eye x = POS0 + 0.2 * (target - POS0)");
        NEAR(first.eye[1], 2.310050 + (1.97165 + offY - 2.310050) * 0.2, 1e-3, "first visible frame: eye y");
        NEAR(first.look[1], lposA[1] + (1.97165 - lposA[1]) * 0.2, 1e-5, "first visible frame: look y");
    }

    // ---- leaving: the counter drift and the end of the animation ----
    {
        lm::Clock c;
        c.mntrainmodel = 1;
        lm::Env env;
        env.ready = true;
        env.halfHeight = 1.97165f;
        settle(c, env.halfHeight, 40);
        c.mntrainmodel = 5;                                     // exitMenuTrainModel
        c.counter = 0;
        double xx = 0.0;
        lm::View v;
        for (int k = 1; k <= 0x20; ++k) {
            v = lm::step(c, env);
            xx += 0.1 * k;                                      // xx += (float)counter * 0.1 every frame of mode 2
            CHECK(c.mode == 2, "leaving: mode 2");
            NEAR(c.xx, xx, 1e-3, "leaving: the drift");
        }
        CHECK(c.mntrainmodel == 5 && !c.freed, "frame 0x20 is still the animation");
        v = lm::step(c, env);                                   // counter 0x21: freeTrainModel, no tail
        CHECK(c.mntrainmodel == 0 && c.freed && !c.on && !v.valid, "state 5 frees the train after 0x21 frames");
    }
    {
        lm::Clock c;
        c.mntrainmodel = 1;
        lm::Env env;
        env.ready = true;
        env.halfHeight = 1.97165f;
        settle(c, env.halfHeight, 40);
        c.mntrainmodel = 4;                                     // exitMenuTrainModel_nofree
        c.counter = 0;
        for (int k = 0; k < 0x21; ++k) lm::step(c, env);
        CHECK(c.mntrainmodel == 0 && !c.freed && !c.on, "state 4 turns the cars off and keeps the train");
        const lm::View v = lm::step(c, env);                    // the idle tail still runs (checkTrainReady == 1) but the cars stay off
        CHECK(v.valid && !c.on, "idle tail after state 4");
    }
    {
        lm::Clock c;                                            // a train that is not ready: state 1 waits, the tail returns early
        c.mntrainmodel = 1;
        lm::Env env;
        const lm::View v = lm::step(c, env);
        CHECK(c.mntrainmodel == 1 && c.counter == 1 && !v.valid, "state 1 waits for the train");
    }

    if (failures == 0) std::printf("loot_train_model_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
