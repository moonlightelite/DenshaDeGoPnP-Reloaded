// tests/train_bri_test.cpp - the other trains' brightness / fade / LOD-category state machine (src/gamelogic/train_bri.h) against the
// original's GL traces and the decompile.
//
// Ground truth (the traces, uColor of the atlas draws; scratchpad/tk1 frame 4498 = the original at the Osaki standstill, orig_gld5
// frame 2100 = the older capture), LightColor = (121,117,83)/128 in both:
//   near cars (shade, template 1):  body (0.531738281, 0.514160156, 0.37487793, 1)   = (72,72,74)/128 x LightColor
//   far cars  (light, template 0):  body (0.708984375, 0.685546875, 0.486328125, 1) = (96,96,96)/128 x LightColor
//   bn   (0.3545, 0.3428, 0.2432, 1) = 48/128 x LightColor      zz00 (1.418, 1.3711, 0.9727, 1) = 192/128 x LightColor
//   lamps (0.9453, 0.9141, 0.6484, 1) = LightColor              bre (near, shade) = body rgb with a = 0.125 (program 13, 216/192 indices)
//   fade cars (orig_gld5): a = 0.594 at w = 147.55 and 0.164 at w = 167.34, 1.0 at w = 127.7 and below
//   tk1: the bre draws exist for the cars with w <= 8.7 and not for w >= 28.5
// Decompile-only checks are marked [D] (damping, event walk order, category table, zone rules).
#include "../src/gamelogic/train_bri.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace dgf;
using namespace dgf::tkrun;

static int g_fails = 0, g_checks = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
static bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }
static bool Rgb(const BriClass& c, float r, float g, float b, float tol) {
    return Near(c.rgb[0], r, tol) && Near(c.rgb[1], g, tol) && Near(c.rgb[2], b, tol);
}

// a train of `cars` identical 10 m-half-length cars, spawned with the given events
static BriTrain MakeTrain(int cars, int bgLightNo, const std::vector<BriEvent>& ev) {
    BriTrain t;
    float len[kBriMaxCars];
    for (int i = 0; i < kBriMaxCars; ++i) len[i] = 10.0f;
    t.spawn(1, bgLightNo, cars, len, ev);
    t.onTrain();
    return t;
}

int main() {
    const BriEnv env;   // LightColor (121,117,83)/128, day zone, ViewType 0

    // ---- the ELF tables ----------------------------------------------------------------------------------------------------
    Check(kBriTemplates[0][0].w[0] == 96 && kBriTemplates[0][0].w[7] == 48 && kBriTemplates[0][0].w[9] == 24 && kBriTemplates[0][0].w[10] == 192,
          "day T0 = 96,96,96,128 / 96,96,96,48 / 128,24,192 (0x567d88)");
    Check(kBriTemplates[0][1].w[0] == 72 && kBriTemplates[0][1].w[2] == 74 && kBriTemplates[0][1].w[7] == 16 && kBriTemplates[0][1].w[9] == 12,
          "day T1 = 72,72,74,128 / 72,72,74,16 / 128,12,192 (0x567db8)");
    Check(kBriTemplates[1][0].w[0] == 48 && kBriTemplates[1][1].w[0] == 36 && kBriTemplates[1][1].w[2] == 37 && kBriTemplates[1][1].w[9] == 6,
          "night T0 = 48.., T1 = 36,36,37 (0x567d28 / 0x567d58)");
    Check(kBriNoOfTrainEvent[0] == 1 && kBriNoOfTrainEvent[1] == 1 && kBriNoOfTrainEvent[2] == 1 && kBriNoOfTrainEvent[3] == 0, "CSWTCH.4449 = {1,1,1,0}");
    Check(getTrainBriNo(0xb4) == 1 && getTrainBriNo(0xb6) == 1 && getTrainBriNo(0xb7) == 0 && getTrainBriNo(0x15) == -1 && getTrainBriNo(0xb8) == -1 &&
              getTrainBriNo(0) == -1, "getTrainBriNo");
    {
        const int want[17] = {1, 1, 2, 2, 6, 2, 3, 3, 5, 3, 1, 6, 2, 2, 4, 4, 4};
        bool ok = true;
        for (int i = 0; i < 17; ++i) ok = ok && kBriCategoryOfTypeTag[i] == want[i];
        Check(ok, "CSWTCH.1130 category table");
        Check(briCategoryOfTypeTag(0) == 1 && briCategoryOfTypeTag(1) == 1 && briCategoryOfTypeTag(10) == 1 && briCategoryOfTypeTag(11) == 6 &&
                  briCategoryOfTypeTag(4) == 6 && briCategoryOfTypeTag(14) == 4 && briCategoryOfTypeTag(8) == 5 && briCategoryOfTypeTag(7) == 3 &&
                  briCategoryOfTypeTag(9) == 3 && briCategoryOfTypeTag(0x11) == kBriCatOther,
              "E231 part tags: bsh/b/bn cat 1, bre/bsp cat 6, zz cat 4, lamps cat 5, mb/mf/lb/lf cat 3");
    }
    Check(kWinClipVolumeBits[2] == 0 && kWinClipVolumeBits[3] == 0x49742400u && kWinClipVolumeBits[4] == 0x3dcccccdu && kWinClipVolumeBits[5] == 0x46ea6000u,
          "WinDefaultClipVolume zmin 0, zmax 1e6, near 0.1, far 30000");
    Check(briUnitenvIndex(0) == 7 && briUnitenvIndex(5) == 5 && briUnitenvIndex(14) == 14, "GetBgUnitenv: 0 -> 7");
    {
        bool night[15] = {};
        night[5] = night[10] = night[11] = night[14] = true;
        bool ok = true;
        for (int i = 0; i < 15; ++i) ok = ok && (kBriUnitenv[i].tmplGroup == 1) == night[i] && (kBriUnitenv[i].trainTimeMode == 1) == night[i];
        Check(ok, "bg_unitenv: records 5,10,11,14 select the night table and trainTimeMode 1");
        Check(briUnitenv(0).tmplGroup == 0 && briUnitenv(5).tmplGroup == 1, "bgLightNo 0 -> record 7 (day), 5 -> night");
    }

    // ---- hideDistSetTrain 0x1b4614 --------------------------------------------------------------------------------------------
    Check(hideDistSetTrain(0, 0.75f) == 9000 && hideDistSetTrain(1, 0.75f) == 9000 && briHideDist(0) == 9000, "hideDist 9000 at _RendPow 0.75, cab view (TSYS word 7 = 0x2328)");
    Check(hideDistSetTrain(2, 0.75f) == 14000 && hideDistSetTrain(3, 0.75f) == 14000, "[D] ViewType >= 2: 15000 - 0.25*4000");
    Check(hideDistSetTrain(0, 1.0f) == 3000 && hideDistSetTrain(2, 1.0f) == 13000 && hideDistSetTrain(0, 0.5f) == 15000 && hideDistSetTrain(2, 0.2f) == 15000,
          "[D] hideDist clamps");

    // ---- the projected Z -------------------------------------------------------------------------------------------------------
    {
        const BriZConsts& k = briZConsts();
        Check(Near(k.m22, 100000.328125f, 0.01f) && Near(k.m23, -3.33334422f, 1e-5f), "Z constants m22 = 100000.33, m23 = -3.33334");
        Check(briProjectedZ(-3.0f) == 0xffffff && briProjectedZ(-100.0f) == 0xffffff, "behind the camera -> 0xffffff");
        Check(briProjectedZ(26.63f) >= 60000 && briProjectedZ(26.66f) < 60000, "Z crosses 60000 at w = 26.64 (bre first shown)");
        Check(briProjectedZ(22.83f) > 69999 && briProjectedZ(22.85f) <= 69999, "Z crosses 70000 at w = 22.84 (bre ramp end)");
        Check(briProjectedZ(176.6f) >= 9000 && briProjectedZ(176.9f) < 9000, "Z crosses hideDist 9000 at w = 176.73");
        Check(briProjectedZ(132.7f) > 11999 && briProjectedZ(132.8f) <= 11999, "Z crosses hideDist + 2999 at w = 132.75");
    }

    // ---- colours: near (shade) / far (light) cars --------------------------------------------------------------------------------
    {
        BriTrain t = MakeTrain(1, 3, {});             // no events: car 0 starts at template 0 (light)
        const float depth[1] = {8.6f};
        t.stepFrame(0.0f, depth, 0);
        BriCarOut far0 = t.carOut(0, env);
        Check(Rgb(far0.body, 0.708984375f, 0.685546875f, 0.486328125f, 1e-7f) && far0.body.alpha == 1.0f, "far body = (96,96,96)/128 x LightColor, a = 1 [trace]");
        Check(far0.windowType == 0 && far0.distStatus == 2 && far0.fadeA == 128 && far0.fadeB == 128, "status 2, fades 128");
        Check(Rgb(far0.bn, 0.3544921875f, 0.342773438f, 0.2431640625f, 1e-7f) && far0.bn.alpha == 1.0f, "bn = 48/128 x LightColor on the day zone [trace]");
        Check(Rgb(far0.zz, 1.41796875f, 1.37109375f, 0.97265625f, 1e-7f) && far0.zz.alpha == 1.0f, "zz00 = 192/128 x LightColor [trace]");
        Check(Rgb(far0.lamps, 0.9453125f, 0.9140625f, 0.6484375f, 1e-7f) && far0.lamps.alpha == 1.0f, "lamps = LightColor, a = 1 [trace]");
        Check(far0.bre.draw && Rgb(far0.bre, 0.708984375f, 0.685546875f, 0.486328125f, 1e-7f) && Near(far0.bre.alpha, 0.375f, 1e-7f),
              "bre in the light = body rgb, a = 48/128 = 0.375 (t7 of template 0)");
        Check(far0.body.draw && far0.bn.draw && far0.zz.draw && far0.markers.draw && far0.lamps.draw, "status 2 shows categories 1, 3, 4, 5");

        t.changeFrm(0, 1);                            // shade (copies template 1 without damping, zeroes fadeA until the next setDistStatus)
        t.setDistStatus(depth, 0);
        BriCarOut near0 = t.carOut(0, env);
        Check(Rgb(near0.body, 0.531738281f, 0.514160156f, 0.37487793f, 1e-7f), "near body = (72,72,74)/128 x LightColor [trace]");
        Check(Rgb(near0.markers, 0.531738281f, 0.514160156f, 0.37487793f, 1e-7f), "mb/mf/lb/lf draw with the body colour (trace: 6 / 24 index draws)");
        Check(Near(near0.bre.alpha, 0.125f, 1e-7f) && Rgb(near0.bre, 0.531738281f, 0.514160156f, 0.37487793f, 1e-7f), "bre in the shade: a = 16/128 = 0.125, rgb = body [trace prog 13]");
        Check(Rgb(near0.bn, 0.3544921875f, 0.342773438f, 0.2431640625f, 1e-7f) && Rgb(near0.zz, 1.41796875f, 1.37109375f, 0.97265625f, 1e-7f),
              "bn and zz do not depend on the template (same near and far) [trace]");
        Check(Near(near0.body.rgb[0] / far0.body.rgb[0], 0.75f, 1e-6f), "near/far = 0.5625/0.75 = 0.75");

        // the zone rules [D]
        BriEnv ev2 = env; ev2.zone = 2;
        BriCarOut evening = t.carOut(0, ev2);
        Check(Rgb(evening.bn, 1.41796875f, 1.37109375f, 0.97265625f, 1e-7f), "[D] bn x0.25 only on the day zone: zone 2 gives 1.5 x LightColor");
        BriEnv ev3 = env; ev3.zone = 3;
        BriCarOut night = t.carOut(0, ev3);
        Check(Near(night.body.rgb[0], 0.5625f, 1e-7f) && Near(night.bn.rgb[0], 1.5f, 1e-7f) && Near(night.zz.rgb[0], 1.5f, 1e-7f),
              "[D] zone 3: LightColor is skipped (rgb = word/128)");
    }

    // ---- the night template pair is selected by bgLightNo [D] -------------------------------------------------------------------
    {
        BriTrain t = MakeTrain(1, 5, {});
        const float depth[1] = {8.6f};
        t.stepFrame(0.0f, depth, 0);
        BriCarOut o = t.carOut(0, env);
        Check(Near(o.body.rgb[0], 48.0f / 128.0f * env.lightColor[0], 1e-7f), "[D] bgLightNo 5: night T0 = 48/128");
        t.changeFrm(0, 1);
        Check(Near(t.carOut(0, env).body.rgb[2], 37.0f / 128.0f * env.lightColor[2], 1e-7f), "[D] night T1 blue = 37/128");
    }

    // ---- damping: +-2 per frame ----------------------------------------------------------------------------------------------
    {
        BriTrain t = MakeTrain(1, 3, {});
        const float depth[1] = {8.6f};
        t.stepFrame(0.0f, depth, 0);                  // damping toward T0: already there
        t.windowType[0] = 1;                          // an event switches the target; the words move 2 per frame
        for (int f = 1; f <= 12; ++f) {
            t.procDamp();
            if (f == 1) Check(t.wd[0][0] == 94 && t.wd[0][2] == 94, "[D] frame 1: 96 -> 94");
            if (f == 11) Check(t.wd[0][0] == 74 && t.wd[0][1] == 74 && t.wd[0][2] == 74, "[D] frame 11: 74 (the blue word has arrived, 96 -> 74)");
            if (f == 12) Check(t.wd[0][0] == 72 && t.wd[0][1] == 72 && t.wd[0][2] == 74, "[D] frame 12: (72,72,74): 12 frames for 96 -> 72");
        }
        Check(t.wd[0][3] == 128 && t.wd[0][10] == 192 && t.wd[0][7] == 24 && t.wd[0][9] == 12, "[D] after 12 frames t7 (bre alpha factor) is 24 (48 -> 16 needs 16 frames), t9 24 -> 12 is done");
        for (int f = 0; f < 4; ++f) t.procDamp();
        Check(t.wd[0][7] == 16 && t.wd[0][9] == 12 && t.wd[0][8] == 128, "[D] t7 48 -> 16 after 16 frames");
        t.procDamp();
        Check(t.wd[0][0] == 72 && t.wd[0][7] == 16, "[D] no overshoot once at the target");
        t.windowType[0] = 0;                          // back into the light: 72 -> 96
        for (int f = 0; f < 12; ++f) t.procDamp();
        Check(t.wd[0][0] == 96 && t.wd[0][2] == 96 && t.wd[0][7] == 40 && t.wd[0][9] == 24, "[D] upward ramp 72 -> 96 in 12 frames (blue 74 -> 96 in 11), t7 16 -> 40 after 12");
    }

    // ---- the distance fade [V: the three trace points] -------------------------------------------------------------------------
    {
        // orig_gld5 frame 2100: the near car and the cars at w = 28..128 are opaque, the two farthest at 147.55 and 167.34 fade
        const float w[10] = {-3.0f, 8.45f, 28.3f, 48.2f, 68.2f, 88.0f, 107.8f, 127.7f, 147.55f, 167.34f};
        BriTrain t = MakeTrain(10, 3, {});
        t.stepFrame(0.0f, w, 0);
        bool allOpaque = true;
        for (int i = 0; i < 8; ++i) allOpaque = allOpaque && t.fadeA[i] == 128 && t.distStatus[i] == 2;
        Check(allOpaque, "cars at w <= 127.7: fade 128, status 2 [trace a = 1.0]");
        Check(t.fadeA[8] == 76 && t.fadeB[8] == 76, "w = 147.55: fade 76 [trace a = 0.594]");
        Check(t.fadeA[9] == 21 && t.fadeB[9] == 21, "w = 167.34: fade 21 [trace a = 0.164]");
        BriCarOut f8 = t.carOut(8, env), f9 = t.carOut(9, env);
        Check(Near(f8.body.alpha, 0.594f, 1e-3f) && Near(f9.body.alpha, 0.164f, 1e-3f), "uColor.a of the fade cars = fade/128");
        Check(Near(f8.bn.alpha, 0.594f, 1e-3f) && Near(f8.zz.alpha, 0.594f, 1e-3f), "bn and zz fade with the car (trace: all four parts a = 0.594)");
        Check(Rgb(f8.body, 0.708984375f, 0.685546875f, 0.486328125f, 1e-7f), "fade cars keep the far body colour [trace]");
        // bre: first shown at w <= 26.64, so only the first two cars (trace: 5 bre draws on the w <= 8.7 cars, none at w >= 28.5)
        Check(t.carOut(0, env).bre.draw && t.carOut(1, env).bre.draw && !t.carOut(2, env).bre.draw && !t.carOut(7, env).bre.draw,
              "bre drawn for w <= 26.6 only [trace]");
        Check(t.carOut(0, env).bre.alpha > 0.0f && t.carOut(1, env).fadeB == 128, "full fadeB for w < 22.84");
        // beyond hideDist (w > 176.73): status 0, everything hidden, fades 0
        const float far1[1] = {176.9f};
        BriTrain f = MakeTrain(1, 3, {});
        f.stepFrame(0.0f, far1, 0);
        BriCarOut fo = f.carOut(0, env);
        Check(fo.distStatus == 0 && !fo.body.draw && !fo.bn.draw && !fo.zz.draw && !fo.markers.draw && !fo.lamps.draw && !fo.bre.draw && fo.fadeA == 0 &&
                  fo.fadeB == 0, "w > 176.73: status 0, all categories hidden, fades 0");
    }

    // ---- bre first shown / ramp end [V on the first-shown w, D on the ramp] -----------------------------------------------------
    {
        const float d0[1] = {26.66f}, d1[1] = {26.63f}, d2[1] = {22.80f}, d3[1] = {22.90f}, d4[1] = {24.0f};
        BriTrain t = MakeTrain(1, 3, {});
        t.stepFrame(0.0f, d0, 0);
        Check(!t.carOut(0, env).bre.draw, "bre hidden at w = 26.66 (Z < 60000)");
        t.stepFrame(0.0f, d1, 0);
        BriCarOut a = t.carOut(0, env);
        Check(a.bre.draw && t.fadeB[0] == 0 && t.fadeA[0] == 128, "bre first shown at w = 26.63 (Z = 60029): fadeB = trunc((Z-60000)*0.0128) = 0 on the B table only");
        t.stepFrame(0.0f, d4, 0);
        Check(t.fadeB[0] == 84 && t.fadeA[0] == 128, "[D] w = 24.0: fadeB 84 on the B table only");
        t.stepFrame(0.0f, d3, 0);
        Check(t.fadeB[0] == 125, "[D] w = 22.90: fadeB 125 (still ramping)");
        t.stepFrame(0.0f, d2, 0);
        Check(t.fadeB[0] == 128 && t.carOut(0, env).bre.draw, "ramp ends at w = 22.84: fadeB 128 at w = 22.80");
        // ViewType 2: category 6 follows Z > 0x4650 instead and the ramp is gone [D]
        const float d5[1] = {26.70f}, d6[1] = {100.0f};
        t.stepFrame(0.0f, d5, 2);
        Check(t.carOut(0, env).bre.draw && t.fadeB[0] == 128, "[D] ViewType 2: bre shown at w = 26.7 (Z > 18000), no ramp");
        t.stepFrame(0.0f, d6, 2);
        Check(!t.carOut(0, env).bre.draw, "[D] ViewType 2: bre hidden at w = 100 (Z = 15946 <= 18000)");
    }

    // ---- the sorted LOD path [D] -------------------------------------------------------------------------------------------------
    {
        // cars at w = 100, 8, 50, 150, 30, 200 with the far-LOD flag (prevDistStatus 0): Z = 15946, 189296, 31946, 10613, 53280, 7946
        const float w[6] = {100.0f, 8.0f, 50.0f, 150.0f, 30.0f, 200.0f};
        bool farLod[6] = {true, true, true, true, true, true};
        BriTrain t;
        float len[6] = {10, 10, 10, 10, 10, 10};
        t.spawn(1, 3, 6, len, {}, farLod);
        t.onTrain();
        t.stepFrame(0.0f, w, 0);
        Check(t.distStatus[1] == 2 && t.distStatus[4] == 2 && t.distStatus[2] == 2, "nearest 3 cars (w = 8, 30, 50) get status 2");
        Check(t.distStatus[0] == 1 && t.distStatus[3] == 1, "w = 100 / 150 (Z <= 40000, hideDist <= Z): status 1 for a type with a far-LOD record");
        Check(t.distStatus[5] == 0, "w = 200: Z < hideDist -> status 0");
        BriCarOut s1 = t.carOut(0, env);
        Check(!s1.body.draw && !s1.bn.draw && !s1.bre.draw && s1.markers.draw && s1.zz.draw && s1.lamps.draw,
              "status 1 hides categories 0, 1, 6 and shows 2, 3 (4, 5 by the flags)");
        // without the far-LOD flag (E231: no typeTag-3 record, prevDistStatus 1) the same cars are all status 2
        BriTrain e;
        e.spawn(1, 3, 6, len, {});
        e.onTrain();
        e.stepFrame(0.0f, w, 0);
        Check(e.distStatus[0] == 2 && e.distStatus[3] == 2 && e.distStatus[5] == 0, "E231-type cars (no tag-3 record): status 2 down to hideDist, 0 beyond");
        // > 40000 rule with fewer cars than the top-3 cutoff
        const float w4[5] = {8.0f, 20.0f, 25.0f, 30.0f, 100.0f};     // Z = 186k, 79k, 63k, 53k, 15.9k
        BriTrain g;
        float len5[5] = {10, 10, 10, 10, 10};
        bool far5[5] = {true, true, true, true, true};
        g.spawn(1, 3, 5, len5, {}, far5);
        g.onTrain();
        g.stepFrame(0.0f, w4, 0);
        Check(g.distStatus[3] == 2 && g.distStatus[4] == 1, "4th car at Z = 53k > 40000 -> status 2 outside the nearest 3; Z = 15.9k -> status 1");
        // single car: nearest 1
        const float w1[1] = {100.0f};
        BriTrain h;
        float len1[1] = {10};
        bool far1[1] = {true};
        h.spawn(1, 3, 1, len1, {}, far1);
        h.onTrain();
        h.stepFrame(0.0f, w1, 0);
        Check(h.distStatus[0] == 2, "a one-car train: the nearest 1 car is status 2");
        // Z given directly: 60000 shows bre (59999 would hide it), 8999 < hideDist 9000 is status 0, 0xffffff (behind the camera) is full
        BriTrain zt;
        float len3[3] = {10, 10, 10};
        zt.spawn(1, 3, 3, len3, {});
        zt.onTrain();
        zt.setHideDist(0);
        const int32_t zin[3] = {0xffffff, 60000, 8999};
        zt.setDistStatusZ(zin, 0);
        Check(zt.distStatus[0] == 2 && zt.distStatus[1] == 2 && zt.distStatus[2] == 0, "setDistStatusZ: statuses 2, 2, 0");
        Check(zt.carOut(1, env).bre.draw && zt.fadeB[1] == 0 && !zt.carOut(2, env).body.draw, "Z = 60000: bre shown with fadeB 0; Z = 8999: hidden");
        const int32_t zin2[3] = {0xffffff, 59999, 12000};
        zt.setDistStatusZ(zin2, 0);
        Check(!zt.carOut(1, env).bre.draw && zt.fadeA[2] == 128 && zt.fadeA[1] == 128, "Z = 59999: bre hidden; Z = 12000 = hideDist + 3000: fade 128");
        const int32_t zin3[3] = {0xffffff, 11999, 9000};
        zt.setDistStatusZ(zin3, 0);
        Check(zt.fadeA[1] == 127 && zt.fadeA[2] == 0 && zt.distStatus[2] == 2, "Z = 11999: fade 127; Z = 9000 (= hideDist): status 2, fade 0");
        // the bit-31 off flag: every car status 0
        BriTrain o;
        o.spawn(1, 3, 2, len, {});
        o.offTrain();
        const float w2[2] = {8.0f, 20.0f};
        o.stepFrame(0.0f, w2, 0);
        Check(o.distStatus[0] == 0 && !o.carOut(0, env).body.draw && o.fadeA[0] == 0, "offTrain (flags bit 31): status 0, hidden, fade 0");
        o.onTrain();
        o.stepFrame(0.0f, w2, 0);
        Check(o.distStatus[0] == 2 && o.carOut(0, env).body.draw, "onTrain: visible again");
    }

    // ---- the event walk [D] ----------------------------------------------------------------------------------------------------
    {
        // initial per-car window types from the events behind each car (cars at p = 0, -20, -40; half length 10)
        std::vector<BriEvent> ev = {{0xb6, -30.0f}, {0xb7, -5.0f}};
        BriTrain t = MakeTrain(3, 3, ev);
        Check(t.briNoInit[0] == 1 && t.briNoInit[1] == 1 && t.briNoInit[2] == 0, "spawn: cars past the 0xb6 entry start in the shade, the third (centre at -40 < -30) in the light");
        Check(t.windowType[0] == 1 && t.windowType[1] == 1 && t.windowType[2] == 0, "changeBriTrain1Frm per car after entryBriTrain");
        Check(t.wd[0][0] == 72 && t.wd[0][2] == 74 && t.wd[2][0] == 96, "windowData copied from the template, no damping at spawn");
        Check(t.cursor[0] == 1 && t.cursor[1] == 1 && t.cursor[2] == 0, "searchTrainEvent_Top cursors (pos >= p - off, sticky off after a 0xb7)");

        // the 0xb7 half-length reduction: the pending exit at -5 is consumed by car 0 once cum - 10 > -5, i.e. cum > 5
        t.setTaikouBri(4.9f);
        Check(t.windowType[0] == 1 && t.cursor[0] == 1, "cum = 4.9: exit not yet (4.9 - 10 < -5)");
        t.setTaikouBri(5.1f);
        Check(t.windowType[0] == 0 && t.cursor[0] == 2, "cum = 5.1: exit consumed -> briNo 0 (0xb7 reduced by the half length)");

        // one event per call per car: three events pending, a huge cum
        std::vector<BriEvent> ev2 = {{0xb6, 10.0f}, {0xb7, 30.0f}, {0x15, 35.0f}};
        BriTrain u = MakeTrain(1, 3, ev2);
        Check(u.cursor[0] == 0 && u.windowType[0] == 0, "start before the entry");
        u.setTaikouBri(5.0f);
        Check(u.windowType[0] == 0 && u.cursor[0] == 0, "cum 5: nothing");
        u.setTaikouBri(100.0f);
        Check(u.windowType[0] == 1 && u.cursor[0] == 1, "first call consumes only the 0xb6 (briNo 1)");
        u.setTaikouBri(100.0f);
        Check(u.windowType[0] == 0 && u.cursor[0] == 2, "second call consumes the 0xb7 (briNo 0)");
        u.setTaikouBri(100.0f);
        Check(u.windowType[0] == 0 && u.cursor[0] == 3, "third call consumes the 0x15 (no brightness change) and reaches the sentinel");
        u.setTaikouBri(1000.0f);
        Check(u.cursor[0] == 3, "sentinel: nothing more");

        // 0xb7 shifted by exactly the half length
        BriTrain v = MakeTrain(1, 3, {{0xb6, 10.0f}, {0xb7, 30.0f}});
        v.setTaikouBri(10.5f);
        Check(v.windowType[0] == 1, "entry at 10 consumed at cum 10.5");
        v.setTaikouBri(39.9f);
        Check(v.windowType[0] == 1 && v.cursor[0] == 1, "exit at 30 not consumed at cum 39.9 (29.9 < 30)");
        v.setTaikouBri(40.1f);
        Check(v.windowType[0] == 0 && v.cursor[0] == 2, "exit at 30 consumed at cum 40.1 (30.1 > 30)");

        // the reference-position quirk: the 2*halfLen step only happens for cars whose cursor is live
        BriTrain w = MakeTrain(3, 3, {{0xb6, 5.0f}});
        w.setTaikouBri(6.0f);
        Check(w.windowType[0] == 1 && w.cursor[0] == 1 && w.windowType[1] == 0 && w.windowType[2] == 0, "cum 6: only car 0 passed the entry at 5 (cars 1, 2 sit 20 / 40 m behind)");
        w.setTaikouBri(24.0f);
        Check(w.windowType[1] == 1 && w.windowType[2] == 0, "cum 24: car 0 is exhausted so no 2*len is subtracted for it; car 1 sees p = 24 > 5 (a naive 24 - 20 = 4 would not)");

        // setBriTrainRgbA needs an active slot
        BriTrain idle;
        idle.initLocal(3);
        idle.setRgbA(0, 1);
        Check(idle.windowType[0] == 0, "setBriTrainRgbA is a no-op while index < 0");
        // searchTrainBriNo_back with no brightness event behind: 0; selector 0x15 events are skipped
        std::vector<BriEvent> ev3 = {{0x15, -50.0f}, {0xb6, -40.0f}, {0x15, -10.0f}};
        Check(briSearchTrainBriNoBack(ev3, 3, 0, 0.0f, 10.0f) == 1, "back scan skips 0x15 and finds the 0xb6");
        Check(briSearchTrainBriNoBack(ev3, 1, 0, 0.0f, 10.0f) == 0, "nothing behind the cursor: 0");
    }

    std::printf("train_bri_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
