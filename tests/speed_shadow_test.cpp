// speed_shadow_test.cpp - TrainState::speedKmh(): the original's Speed register (0x6d2470) is a km/h float that ttTrainGo integrates in place.
//
// The clean room keeps TrainState::speed in m/s, and the step used to convert km/h -> m/s (/ 3.6f) -> km/h (* 3.6f) every frame: two float roundings per tick, a +-1e-4 km/h random
// walk against the original over 10 000 ticks (RunDist 1.4 .. 4.7 mm per leg on the natural-drive census holds). The step now leaves its own km/h result in the state next to
// the m/s value it handed out; the next step reads it back while `speed` is still that value. Measured against the original (tools/lane/nat_pair.py + the [nat2] line,
// Windows sim-only, Yamanote 01 natural drive, DGF_LEVER_REPLAY): Speed and _RunMove bit-identical on all 20 098 live ticks of both legs.
#include <cstdio>

#include "gamelogic/core_types.h"
#include "gamelogic/physics.h"

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__); ++failures; } else std::printf("PASS %s\n", msg); } while (0)

int main() {
    // a km/h value whose m/s round trip is not the identity (most are)
    float kmh = 0.0f;
    float mps = 0.0f;
    for (int i = 1; i < 4000; ++i) {
        const float x = 40.0f + static_cast<float>(i) * 0.0137f;
        const float m = x / kKmhPerMps;
        if (m * kKmhPerMps != x) { kmh = x; mps = m; break; }
    }
    CHECK(kmh != 0.0f, "found a km/h value that the m/s round trip changes");
    TrainState t;
    t.speed = mps;
    CHECK(t.speedKmh() == mps * kKmhPerMps, "without a shadow speedKmh() is the converted m/s value");
    CHECK(t.speedKmh() != kmh, "...which is not the km/h value the step produced (the old round trip)");
    t.speedKmhShadow = kmh;
    t.speedKmhShadowMps = mps;
    CHECK(t.speedKmh() == kmh, "with the step's shadow speedKmh() is the step's own km/h result, bit for bit");
    t.speed = mps + 1.0e-3f;   // any other writer (a teleport, a replay restore, the autopilot) invalidates the shadow
    CHECK(t.speedKmh() == t.speed * kKmhPerMps, "a changed m/s value invalidates the shadow");
    TrainState u;
    CHECK(u.speedKmh() == 0.0f, "a standing train reads 0 km/h");
    std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
