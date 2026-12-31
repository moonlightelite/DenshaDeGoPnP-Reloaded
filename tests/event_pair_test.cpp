// event_pair_test.cpp - the limit-end pairing pass of trEvInitMainEventTable 0x1c1adc (evtsys::pairLimitEnds).
// Synthetic lists in run order; the expected types are the decompile's rules (Ghidra and Binary Ninja read side by side):
//   pending = -2; posted limit (0x35..0x4d): pending = link; limit-end (0x4e): with no pending limit (-2 / -1) and link 0, or with a pending limit and link -1,
//   the entry becomes 0x436; otherwise pending = -2 when pending == link.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/assets/map_data.h"
#include "../src/assets/route_loader.h"
#include "../src/gamelogic/event_system.h"

using namespace dgf;

static int g_checks = 0;
static void check(bool cond, const char* what) {
    ++g_checks;
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
    std::printf("[PASS] %s\n", what);
}

static evtsys::EventTag mk(int type, int link) {
    evtsys::EventTag t;
    std::memset(&t, 0, sizeof t);
    t.type = static_cast<int16_t>(type);
    t.auxTriggerId = link;
    return t;
}

static int run(std::vector<evtsys::EventTag>& v) {
    std::vector<evtsys::EventTag*> order;
    for (auto& t : v) order.push_back(&t);
    return evtsys::pairLimitEnds(order);
}

int main() {
    {   // the Tokaido 44 start: a posted limit (65, 0x41), its end, then a second end with no limit to end: the second becomes 0x436
        std::vector<evtsys::EventTag> v = {mk(0x41, 7), mk(0x4e, 7), mk(0x4e, 0)};
        const int n = run(v);
        check(n == 1, "Tokaido-44 shape: one limit-end retyped");
        check(v[0].type == 0x41 && v[1].type == 0x4e && v[2].type == 0x436, "the paired end stays 0x4e, the orphan end is 0x436");
    }
    {   // the orphan with a non-zero link id and no pending limit is NOT retyped (pending -2: link != 0 goes to the match test)
        std::vector<evtsys::EventTag> v = {mk(0x4e, 5)};
        check(run(v) == 0 && v[0].type == 0x4e, "no pending limit, link 5: kept");
    }
    {   // a pending limit with an end whose link is -1: retyped
        std::vector<evtsys::EventTag> v = {mk(0x40, 3), mk(0x4e, -1)};
        check(run(v) == 1 && v[1].type == 0x436, "pending limit, end link -1: retyped");
    }
    {   // pending -1 (a limit without an id) behaves like no pending limit: an end with link 0 is retyped, link -1 matches and clears
        std::vector<evtsys::EventTag> v = {mk(0x40, -1), mk(0x4e, 0), mk(0x4e, -1)};
        check(run(v) == 1 && v[1].type == 0x436 && v[2].type == 0x4e, "pending -1: link 0 retyped; link -1 kept (and it consumes the limit)");
    }
    {   // a limit whose end carries another link stays pending: the next end with the matching link clears it
        std::vector<evtsys::EventTag> v = {mk(0x40, 3), mk(0x4e, 9), mk(0x4e, 3), mk(0x4e, 0)};
        check(run(v) == 1 && v[1].type == 0x4e && v[2].type == 0x4e && v[3].type == 0x436, "non-matching end keeps the limit pending; the matching end clears it; the next is an orphan");
    }
    {   // events outside 0x35..0x4e are not touched
        std::vector<evtsys::EventTag> v = {mk(0x24, 0), mk(0x4f, 0), mk(0x34, 0), mk(0x4e, 0)};
        check(run(v) == 1 && v[0].type == 0x24 && v[1].type == 0x4f && v[2].type == 0x34 && v[3].type == 0x436, "only 0x35..0x4e take part");
    }
    {   // the dispatch tables do not know 0x436: no group lists it
        for (int g = 0; g < 4; ++g) check(evtsys::selectorToId(g, 0x436) < 0, "selector 0x436 is in no group table");
    }
    std::printf("%d checks passed\n", g_checks);
    return 0;
}
