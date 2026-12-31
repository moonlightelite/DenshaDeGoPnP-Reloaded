// rail_lag_test.cpp - the emission history of DGF_RAIL_LAG (src/render/rail_lag.h).
//   (1) parseRailLags: "1,3" -> {1, 3}; "0" -> {0}; junk / out of range entries stop or are dropped.
//   (2) RailEmitHistory::record keeps DISTINCT states only (a frozen sim state recorded again does not flush the history), lagged(n) is the state n distinct states before the newest and clamps
//       to the oldest kept (8 states), and an empty history has no lagged state.
#include <cstdio>
#include <cstring>

#include "../src/render/rail_lag.h"

using namespace dgf;

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; std::printf("[FAIL] " __VA_ARGS__); std::printf("\n"); } } while (0)

static RailEmitState st(float x) {
    RailEmitState s;
    s.valid = true;
    s.pos[0] = x;
    s.base[0] = x;
    return s;
}

int main() {
    {
        const auto a = parseRailLags("1,3");
        CHECK(a.size() == 2 && a[0] == 1 && a[1] == 3, "1,3 parses to {1, 3}");
        const auto b = parseRailLags("0");
        CHECK(b.size() == 1 && b[0] == 0, "0 parses to {0}");
        const auto c = parseRailLags("2,x,3");
        CHECK(c.size() == 1 && c[0] == 2, "a malformed entry ends the list");
        const auto d = parseRailLags("9,1");
        CHECK(d.size() == 1 && d[0] == 1, "9 is out of range and dropped");
        CHECK(parseRailLags(nullptr).empty() && parseRailLags("").empty(), "no variable, no lags");
    }
    {
        RailEmitHistory h;
        CHECK(h.size() == 0 && h.lagged(0) == nullptr, "an empty history has no state");
        CHECK(h.record(st(1.0f)) && h.size() == 1, "the first state is recorded");
        CHECK(!h.record(st(1.0f)) && h.size() == 1, "the same state again is not recorded (frozen sim)");
        CHECK(h.record(st(2.0f)) && h.record(st(3.0f)) && h.size() == 3, "distinct states are recorded");
        CHECK(!h.record(st(3.0f)) && !h.record(st(3.0f)), "repeats of the newest state do not flush");
        CHECK(h.lagged(0)->pos[0] == 3.0f && h.lagged(1)->pos[0] == 2.0f && h.lagged(2)->pos[0] == 1.0f, "lagged(n) walks back through distinct states");
        CHECK(h.lagged(5)->pos[0] == 1.0f, "lagged beyond the oldest clamps to the oldest");
        for (int i = 4; i <= 20; ++i) h.record(st(static_cast<float>(i)));
        CHECK(h.size() == RailEmitHistory::kCap, "the history keeps kCap states");
        CHECK(h.lagged(0)->pos[0] == 20.0f && h.lagged(3)->pos[0] == 17.0f, "after wrap-around lagged(3) is 17 with the newest 20");
        CHECK(h.lagged(7)->pos[0] == 13.0f && h.lagged(30)->pos[0] == 13.0f, "the oldest kept state is 13 (20 - 7)");
        RailEmitState v = st(20.0f);
        v.view.m[0][3] = 0.5f;
        CHECK(h.record(v), "a changed view matrix alone makes a distinct state");
    }
    if (g_fail) { std::printf("rail_lag_test: %d failure(s)\n", g_fail); return 1; }
    std::printf("rail_lag_test: OK\n");
    return 0;
}
