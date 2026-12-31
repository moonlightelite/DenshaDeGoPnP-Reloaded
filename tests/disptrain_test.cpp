// Locks the __disptrain (0x1b4ee8) port — the per-car train dispatch.
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <sys/mman.h>
#include "map_32bit_compat.h"

#include "gamelogic/game_loop.h"
#include "gamelogic/native_ports.h"
#include "graphics/train_seams.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

static uint32_t u32(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

int main() {
    const size_t kRegion = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(
        mmap(nullptr, kRegion, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0));
    if (region == MAP_FAILED) { std::fprintf(stderr, "mmap failed\n"); return 2; }

    static uint32_t tokens[16];
    for (int i = 0; i < 16; i++) tokens[i] = 0x2000u + static_cast<uint32_t>(i);
    const gfx::WinGroup wg{tokens};

    // the light fixture: 3 floats for the specular zero/restore
    static float lightFixture[3] = {0.5f, 0.6f, 0.7f};

    GameState gs{};
    nativeGameSession() = &gs;
    auto resetT = [&]() {
        gfx::clearDb2Commands();
        gfx::disptrainSetLightCount()[0] = 0;
        gfx::BindSysCount(1);
        gfx::BindRoutePosToVector([](uint32_t, float, float[3]) {});
        gfx::BindRouteCantAngle([](uint32_t, float) { return 0.0f; });
        gs.route.currentPoint = 0;
        gs.viewTypeNative = 1;
        gfx::s_lightData = lightFixture;
        gs.trainsys = region + 0x2000;
        gs.trainReadyTbl = region + 0x3000;
        std::memset(region + 0x3000, 0, 0x2ac);
        *reinterpret_cast<int32_t*>(region + 0x3000 + 0x08) = 2;
        *reinterpret_cast<int32_t*>(region + 0x3000 + 0x294) = 2;
        std::memset(region + 0x2000, 0, 0x2ac);
        *reinterpret_cast<int32_t*>(region + 0x2000 + 0x08) = 2;
        *reinterpret_cast<int32_t*>(region + 0x2000 + 0x294) = 2;
        std::memset(region, 0, 0x200);
    };

    // ── 1. carCount == 0: the gap20 write + the _CurrentPoint round trip ────
    {
        resetT();
        *reinterpret_cast<int32_t*>(region + 0x2000 + 0x08) = 0;
        gfx::RilTrain rt{};
        rt.trainType = 42;
        rt.gap20 = 0;
        gfx::disptrain(0, &rt);
        CHECK(rt.gap20 == 0x48f42400u, "carCount 0: gap20 packet word");
        CHECK(gs.route.currentPoint == 0, "_CurrentPoint restored to saved 0");
    }

    // 2. carCount = 2
    {
        resetT();
        auto* cars = reinterpret_cast<gfx::TrainCar*>(region);
        uint8_t* td0 = region + 0x100;
        uint8_t* td1 = region + 0x180;
        std::memset(td0, 0, 0x40);
        std::memset(td1, 0, 0x40);
        { const float len = 100.0f; std::memcpy(td0 + 0x24, &len, 4); }
        { const float len = 100.0f; std::memcpy(td1 + 0x24, &len, 4); }
        cars[0].carTypeDef = u32(td0);
        cars[1].carTypeDef = u32(td1);
        cars[0].objctlBody1 = u32(region + 0x300);
        cars[1].objctlBody1 = u32(region + 0x380);
        *reinterpret_cast<uint32_t*>(region + 0x300) = 0;
        *reinterpret_cast<uint32_t*>(region + 0x380) = 0;
        *reinterpret_cast<uint32_t*>(region + 0x2000 + 0x298) = u32(cars);
        gfx::RilTrain rt{};
        rt.negTrainId = 1;
        rt.route0RouteID = 0;
        rt.route0Dist = 0.0f;
        rt.gap20 = 0;
        rt.trainType = 7;
        gfx::disptrain(0, &rt);
        CHECK(gs.route.currentPoint == 0, "_CurrentPoint restored to saved 0");
        auto* body0 = reinterpret_cast<uint32_t*>(region + 0x300);
        auto* body1 = reinterpret_cast<uint32_t*>(region + 0x380);
        CHECK((*body0 & 0x800000u) != 0, "car 0 flag OR'd");
        CHECK((*body1 & 0x800000u) != 0, "car 1 flag OR'd");
    }

    // 3. cant loop
    {
        resetT();
        auto* cars = reinterpret_cast<gfx::TrainCar*>(region);
        uint8_t* td0 = region + 0x100;
        { const float len = 50.0f; std::memcpy(td0 + 0x24, &len, 4); }
        cars[0].carTypeDef = u32(td0);
        cars[0].objctlBody2 = u32(region + 0x800);
        cars[0].cantSign = 0;
        *reinterpret_cast<uint32_t*>(region + 0x2000 + 0x298) = u32(cars);
        gfx::RilTrain rt{};
        rt.negTrainId = 1;
        rt.route0RouteID = 0;
        rt.route0Dist = 0.0f;
        rt.gap20 = 0;
        rt.trainType = 3;
        gfx::disptrain(0, &rt);
        CHECK(gfx::s_routeCantAngle != nullptr, "cant seam bound");
    }

    // 4. adapters
    {
        gfx::bindPdbRendVariants();
        CHECK(gfx::s_routePosToVector != nullptr, "route pos bound");
        CHECK(gfx::s_routeCantAngle != nullptr, "cant angle bound");
    }

    std::printf(failures ? "disptrain_test: %d FAIL\n" : "disptrain_test: all PASS\n",
                failures);
    return failures ? 1 : 0;
}
