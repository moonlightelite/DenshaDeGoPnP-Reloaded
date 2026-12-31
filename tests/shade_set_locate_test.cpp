// shadeSetLocate (0x20e4f5) on the host's shade group layout: the head pointer and the 24 clone-record slots are host-pointer wide, so
// the slots start at +0x78 + kPtr and `count` at +0x78 + 25 * kPtr (0x7c / 0xdc on ARM, 0x80 / 0x140 on a 64-bit host). The group below is
// laid out like shade_detail::Group (gamelogic/native_ports.h). Every clone record takes (x, y) at +0x18 / +0x1c; nothing else changes.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/ptr_width.h"
#include "graphics/texture_brightness.h"

struct HostGroup {
    uint8_t pad[0x78];
    void* head;
    void* rec[24];
    int32_t count;
    int32_t count2;
};
static_assert(sizeof(HostGroup) == 0x78 + 25 * dgf::kPtr + 8, "the _sprshade host group layout");
static_assert(offsetof(HostGroup, rec) == 0x78 + dgf::kPtr, "clone slots start after the head pointer");
static_assert(offsetof(HostGroup, count) == 0x78 + 25 * dgf::kPtr, "count follows the 24 slots (0xdc on ARM)");

static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL %s (%s:%d)\n", m, __FILE__, __LINE__); ++failures; } } while (0)

int main() {
    static int32_t recs[5][0x78 / 4];
    for (auto& r : recs) for (auto& w : r) w = 0x1111;
    HostGroup g;
    std::memset(&g, 0, sizeof g);
    g.head = &g;                       // claimed (the parent sprite pointer)
    g.count = 3;
    g.count2 = 3;
    for (int k = 0; k < 3; ++k) g.rec[k] = recs[k];
    g.rec[3] = recs[3];                // beyond count: untouched
    dgf::gfx::shadeSetLocate(&g, 123, -45);
    for (int k = 0; k < 3; ++k) {
        CHECK(recs[k][0x18 / 4] == 123, "x of a clone");
        CHECK(recs[k][0x1c / 4] == -45, "y of a clone");
        CHECK(recs[k][0x14 / 4] == 0x1111 && recs[k][0x20 / 4] == 0x1111, "neighbouring words untouched");
    }
    CHECK(recs[3][0x18 / 4] == 0x1111 && recs[3][0x1c / 4] == 0x1111, "slot beyond count untouched");
    CHECK(recs[4][0x18 / 4] == 0x1111, "unrelated record untouched");

    // count 0: nothing happens (ble at 0x20e4fa); null group: hardening
    g.count = 0;
    dgf::gfx::shadeSetLocate(&g, 7, 7);
    CHECK(recs[0][0x18 / 4] == 123, "count 0 leaves the clones alone");
    dgf::gfx::shadeSetLocate(nullptr, 1, 1);

    // all 24 slots
    static int32_t big[24][0x78 / 4];
    HostGroup h;
    std::memset(&h, 0, sizeof h);
    h.count = 24;
    for (int k = 0; k < 24; ++k) h.rec[k] = big[k];
    dgf::gfx::shadeSetLocate(&h, 9, 10);
    bool all = true;
    for (int k = 0; k < 24; ++k) all = all && big[k][0x18 / 4] == 9 && big[k][0x1c / 4] == 10;
    CHECK(all, "24 clones relocated");

    std::printf("%s (%d failures)\n", failures ? "FAILED" : "PASS", failures);
    return failures ? 1 : 0;
}
