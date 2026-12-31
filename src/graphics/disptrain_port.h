// ── __disptrain (0x1b4ee8) — the per-car train dispatch/physics ────────────
// Byte-exact over the promoted RilTrain and TrainsysSlot, the 0x60-stride
// TrainCar records, and the landed helpers. The route-position and cant-angle
// resolvers are bindable seams (the clean-room AreaRouteBinding equivalents).
// The light block uses the landed pushLight/getLightInfo/setLight/popLight;
// setLight is a counted seam (the light re-apply, distinct from push/pop).
#pragma once

#include <cstring>
#include <cstdint>
#include <cmath>

#include "riltrain.h"
#include "window_train.h"
#include "train_objcalc.h"
#include "tdb_render.h"
#include "math.h"
#include "../render/bg_renderer.h"

namespace gfx {


// ── the bindable route-position / cant-angle seams ─────────────────────────
// The production binds AreaRouteBinding::samplePosition and
// AreaRouteBinding::sampleCantDegrees (the clean-room equivalents of
// trRilRoutePosToVector 0x208128 and trRilGetRouteCantAngle 0x200d74).
using RoutePosFn = void (*)(uint32_t routeId, float dist, float out[3]);
inline RoutePosFn s_routePosToVector = nullptr;
inline void BindRoutePosToVector(RoutePosFn f) { s_routePosToVector = f; }

using CantAngleFn = float (*)(uint32_t routeId, float dist);
inline CantAngleFn s_routeCantAngle = nullptr;
inline void BindRouteCantAngle(CantAngleFn f) { s_routeCantAngle = f; }

// ── setLight (0x1e2cb0) — the light re-apply after the specular zeroing ────
// Counted so the tests can lock the call order (after the light writes,
// before popLight). The light re-apply body is [REVISIT] (reviewed 2026-09-12) — the ARM port's
// packet path is dead, so the observable effect is the lightinfoData writes

// wgpGetWin (0x196d38) — resolved by camera.h's inline (the single definition).

// sceVu0SubVector: out = a - b (componentwise).
inline void subVector3(float out[3], const float a[3], const float b[3]) {
    out[0] = a[0] - b[0]; out[1] = a[1] - b[1]; out[2] = a[2] - b[2];
}
// (which the caller performs directly through getLightInfo()).
inline int (&disptrainSetLightCount())[1] {
    static int c[1] = {0};
    return c;
}
inline void disptrainSetLight(void* /*win*/) { ++disptrainSetLightCount()[0]; }

// The light-colour source for the __disptrain light block (a bindable seam;
// the original reads *(env+0xc) through the BgLightEnvSlot, whose 32-bit
// layout doesn't map to the 64-bit host). Set to a 3-float array to enable.
inline const float* s_lightData = nullptr;

// ── objMatrix (0x200f98) — the 3x4 ALMatrix into the objctl local slot ─────
inline void objMatrix(void* objctl, const ALMatrix& m) {
    auto* o = static_cast<TrainObjCtl*>(objctl);
    for (int i = 0; i < 12; i++)
        o->localMatrix[i] = m.m[i / 4][i % 4];
}

// ── the byte-exact __disptrain body ─────────────────────────────────────────
inline void disptrain(int index, RilTrain* rt) {
    auto* s = nativeGameSession();
    if (!s) return;
    const int savedCurrentPoint = s->route.currentPoint;

    // the three zeroed work vectors (ALVector::Zero)
    float b0[3] = {0, 0, 0}, a0[3] = {0, 0, 0}, l90[3] = {0, 0, 0};

    // the checkTrainReady gate (0x1b3918)
    if (checkTrainReady(index) != 1) return;

    // _CurrentPoint = trainType (0x1b4f2e: ldr [r11,#0x70] -> 0x6ec208)
    s->route.currentPoint = rt->trainType;

    // trainsys = getTrainSys(index) (0x1b3948)
    auto* ts = static_cast<TrainsysSlot*>(getTrainSys(index));
    if (!ts) { s->route.currentPoint = savedCurrentPoint; return; }

    // gap20 = the packet word '$','$',-0x0c,'H' (0x1b4f52)
    rt->gap20 = 0x48f42400;

    // the per-car loop (0x1b4f5c..0x1b50ca, carCount > 0)
    if (ts->carCount > 0 && ts->objctlListBase != 0) {
        auto* cars = reinterpret_cast<TrainCar*>(
            static_cast<uintptr_t>(ts->objctlListBase));
        const float dirF = static_cast<float>(rt->negTrainId);
        int32_t svInt = 0;
        std::memcpy(&svInt, reinterpret_cast<const uint8_t*>(ts) + 0x10, 4);
        const float sv = static_cast<float>(svInt);
        int carIdx = 0;
        float dist = 0.0f;
        do {
            TrainCar& car = cars[carIdx];
            float len0 = 0.0f, c28 = 0.0f, c2c = 0.0f;
            const uint32_t td0 = cars[0].carTypeDef;
            const uint32_t tdCur = car.carTypeDef;
            if (td0 != 0)
                std::memcpy(&len0, reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(td0)) + 0x24, 4);
            if (tdCur != 0) {
                std::memcpy(&c28, reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(tdCur)) + 0x28, 4);
                std::memcpy(&c2c, reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(tdCur)) + 0x2c, 4);
            }
            const float mid = (c28 + c2c) * 0.5f;
            const float half = c2c - mid;
            dist = dirF * len0 - sv * dirF * half;
            if (carIdx == 0) {
                if (s_routePosToVector) {
                    s_routePosToVector(rt->route0RouteID,
                        dist + (rt->route0Dist - mid), b0);
                    trRilVec2BaseVec(b0, b0);
                    const float d0 = rt->route0Dist;
                    rt->frontX = b0[0]; rt->frontY = b0[1]; rt->frontZ = b0[2];
                    s_routePosToVector(rt->route0RouteID,
                        dist + mid + d0, a0);
                    trRilVec2BaseVec(a0, a0);
                    rt->rearX = a0[0]; rt->rearY = a0[1]; rt->rearZ = a0[2];
                }
            } else {
                for (int w = 0; w < carIdx; w++) {
                    const uint32_t tdW = cars[w].carTypeDef;
                    const uint32_t tdN = cars[w + 1].carTypeDef;
                    float lenW = 0.0f, lenN = 0.0f;
                    if (tdW) std::memcpy(&lenW, reinterpret_cast<const uint8_t*>(
                        static_cast<uintptr_t>(tdW)) + 0x24, 4);
                    if (tdN) std::memcpy(&lenN, reinterpret_cast<const uint8_t*>(
                        static_cast<uintptr_t>(tdN)) + 0x24, 4);
                    dist = dist + (lenW + lenN) * dirF;
                }
                if (s_routePosToVector) {
                    s_routePosToVector(rt->route0RouteID,
                        dist + (rt->route0Dist - mid), b0);
                    trRilVec2BaseVec(b0, b0);
                    s_routePosToVector(rt->route0RouteID,
                        dist + mid + rt->route0Dist, a0);
                    trRilVec2BaseVec(a0, a0);
                }
            }
            carIdx++;
            // the frame basis: a0 - b0 -> ZVectorToMatrix
            float sub[3];
            subVector3(sub, a0, b0);
            ALVector zvec;
            zvec.x = sub[0]; zvec.y = sub[1]; zvec.z = sub[2];
            ALMatrix basis;
            zVectorToMatrix(zvec, basis);
            // l90: the midpoint route position
            if (s_routePosToVector) {
                s_routePosToVector(rt->route0RouteID,
                    dist + rt->route0Dist, l90);
                trRilVec2BaseVec(l90, l90);
            }
            // the gap20 min-distance tracking
            const float mx = (a0[0] + b0[0]) * 0.5f;
            const float mz = (a0[2] + b0[2]) * 0.5f;
            const float my = (a0[1] + b0[1]) * 0.5f;
            float dist2 = mx * mx + mz * mz + my * my * 4.0f;
            float gap20f;
            std::memcpy(&gap20f, &rt->gap20, 4);
            if (dist2 < gap20f) std::memcpy(&rt->gap20, &dist2, 4);
            // the body objctl: the 0x800000 visibility flag OR + objMatrix
            const uint32_t body = car.objctlBody1;
            if (body != 0) {
                auto* o = reinterpret_cast<uint32_t*>(
                    static_cast<uintptr_t>(body));
                *o |= 0x800000u;
                objMatrix(o, basis);
            }
        } while (carIdx < ts->carCount);

        // the cant loop (0x1b50e0..0x1b514e, carCount > 0)
        if (ts->carCount > 0) {
            int ci = 0, cnt = 0;
            float len0 = 0.0f;
            if (cars[0].carTypeDef != 0)
                std::memcpy(&len0, reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(cars[0].carTypeDef)) + 0x24, 4);
            float cantDist = dirF * len0;
            do {
                float cantDeg = 0.0f;
                if (s_routeCantAngle)
                    cantDeg = s_routeCantAngle(rt->route0RouteID,
                                               cantDist + rt->route0Dist);
                int cant = static_cast<int>(cantDeg * 11.377778f);
                if (cars[ci].cantSign == 0) cant = -cant;
                if (cant < 0) cant += 0x1000;
                const uint32_t rot = cars[ci].objctlBody2;
                if (rot != 0) objRotAbsI(reinterpret_cast<void*>(
                    static_cast<uintptr_t>(rot)), 0, 0, cant);
                for (int w = 0; w < ci; w++) {
                    const uint32_t tdW = cars[w].carTypeDef;
                    const uint32_t tdN = cars[w + 1].carTypeDef;
                    float lenW = 0.0f, lenN = 0.0f;
                    if (tdW) std::memcpy(&lenW, reinterpret_cast<const uint8_t*>(
                        static_cast<uintptr_t>(tdW)) + 0x24, 4);
                    if (tdN) std::memcpy(&lenN, reinterpret_cast<const uint8_t*>(
                        static_cast<uintptr_t>(tdN)) + 0x24, 4);
                    cantDist = cantDist + (lenW + lenN) * dirF;
                }
                ci++;
                cnt++;
            } while (cnt < ts->carCount);
        }
    }

    // the light block: GetBgUnity -> the 3-word save -> pushLight -> the
    // lightInfo writes -> setLight(0) -> popLight
    {
        // the light-colour source: the s_lightData seam (the original reads
        // *(env+0xc) through the BgLightEnvSlot; the 32-bit layout doesn't
        // map to the 64-bit host, so the host/test sets s_lightData instead)
        if (::dgf::GetBgUnity() != nullptr && s_lightData != nullptr) {
            float saved[3];
            std::memcpy(saved, s_lightData, 12);
            pushLight();
            auto* li = static_cast<uint8_t*>(getLightInfo());
            if (li) {
                std::memcpy(li + 0x60, saved, 12);
                std::memset(li + 0x6c, 0, 12);
                std::memset(li + 0x78, 0, 12);
            }
            disptrainSetLight(nullptr);
            popLight();
        }
    }

    // the window group block: WgpGetWin(wgpGroup, 0) +
    // WinAddPacketDBCommonInfo + _lightscale
    if (ts != nullptr && ts->wgpGroup != 0) {
        const uint32_t win = wgpGetWin(
            reinterpret_cast<const uint32_t*>(
                static_cast<uintptr_t>(ts->wgpGroup)), 0);
        winAddPacketDBCommonInfo(win);
        _lightscale(ts);
    }

    // ViewType < 3: the ST-offset loop / else specsSetTrain
    if (s->viewTypeNative < 3) {
        if (ts == nullptr || ts->carCount < 1 || ts->objctlListBase == 0) {
            s->route.currentPoint = savedCurrentPoint;
            return;
        }
        auto* cars = reinterpret_cast<TrainCar*>(
            static_cast<uintptr_t>(ts->objctlListBase));
        const auto* wgBase = reinterpret_cast<const uint32_t*>(
            static_cast<uintptr_t>(ts->wgpGroup));
        int carIdx = 0;
        int iter = 0;
        do {
            iter++;
            float camY = 0.0f, camX = 0.0f;
            if (wgBase != nullptr) {
                const uint32_t w0 = wgpGetWin(wgBase, 0);
                const auto* win = reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(w0));
                if (win != nullptr) {
                    const uint32_t innerPtr =
                        *reinterpret_cast<const uint32_t*>(win + 0x14);
                    if (innerPtr != 0) {
                        const auto* inner = reinterpret_cast<const uint8_t*>(
                            static_cast<uintptr_t>(innerPtr));
                        std::memcpy(&camY, inner + 0x20, 4);
                        std::memcpy(&camX, inner + 0x28, 4);
                    }
                }
            }
            float o8c = 0.0f, oac = 0.0f;
            const uint32_t bodyPtr = cars[carIdx].objctlBody1;
            if (bodyPtr != 0) {
                std::memcpy(&o8c, reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(bodyPtr)) + 0x8c, 4);
                std::memcpy(&oac, reinterpret_cast<const uint8_t*>(
                    static_cast<uintptr_t>(bodyPtr)) + 0xac, 4);
            }
            float angle = std::atan2(o8c - camY, oac - camX);
            angle = (angle * 0.33333334f + 1.0f) * 0.5f;
            if (cars[carIdx].stPair0 != 0) {
                auto* o = reinterpret_cast<TrainObjCtl*>(
                    static_cast<uintptr_t>(cars[carIdx].stPair0));
                objSTOffsetSet(o, angle, 0.0f);
            }
            if (cars[carIdx].stPair1 != 0) {
                auto* o = reinterpret_cast<TrainObjCtl*>(
                    static_cast<uintptr_t>(cars[carIdx].stPair1));
                objSTOffsetSet(o, angle, 0.0f);
            }
            carIdx++;
        } while (iter < ts->carCount);
    } else {
        if (ts != nullptr && ts->wgpGroup != 0) {
            const uint32_t w0 = wgpGetWin(
                reinterpret_cast<const uint32_t*>(
                    static_cast<uintptr_t>(ts->wgpGroup)), 0);
            float dist = 0.0f;
            const auto* win = reinterpret_cast<const uint8_t*>(
                static_cast<uintptr_t>(w0));
            if (win != nullptr) {
                const uint32_t innerPtr =
                    *reinterpret_cast<const uint32_t*>(win + 0x14);
                if (innerPtr != 0) {
                    const auto* inner = reinterpret_cast<const uint8_t*>(
                        static_cast<uintptr_t>(innerPtr));
                    std::memcpy(&dist, inner + 0x10, 4);
                }
            }
            specsSetTrain(index, std::fabs(dist));
        }
    }

    // the objCalcCoord walk (the per-car objctl list, count at +0x44)
    if (ts != nullptr && ts->carCount > 0 && ts->objctlListBase != 0) {
        auto* cars = reinterpret_cast<TrainCar*>(
            static_cast<uintptr_t>(ts->objctlListBase));
        for (int ci = 0; ci < ts->carCount; ci++) {
            if (cars[ci].objctlList == 0) continue;
            const uint32_t count = static_cast<uint32_t>(cars[ci].objctlCount);
            auto* list = reinterpret_cast<TrainObjCtl**>(
                static_cast<uintptr_t>(cars[ci].objctlList));
            for (uint32_t j = 0; j < count && list[j]; j++)
                objCalcCoord(*list[j]);
        }
    }

    s->route.currentPoint = savedCurrentPoint;
}

}  // namespace gfx
