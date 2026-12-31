// tests/gfx_station_int_test.cpp — the DispStationInt (0x1d8218) byte-exact
// logic locks: the state machine (0 -> return, the 0x34 counter transition,
// the fade ramps + the color packing), the draw path (the slot fields, the
// substate -0x5a, the pool color), the completion marker formula, the
// rect-pass images, and the item walk (the mod-30 dispatch arms, the
// geometry variant, the sentinel/terminator exits).
#include "../src/graphics/station_int.h"

#include <cstring>
#include <cstdio>
#include <vector>

static int g_checks = 0;
static int g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL: %s\n", what); }
}

using namespace dgf::gfx;

struct DrawRec { uint32_t zero; void* sprite; StationSpriteDesc desc; };
struct RectRec { uint32_t zero; uint32_t tag; std::vector<uint32_t> w; };
static std::vector<DrawRec> g_draws;
static std::vector<RectRec> g_rects;
static std::vector<uint32_t> g_fetches;
static void* g_fetchReturn = nullptr;

static void* FakeFetch(uint32_t h) { g_fetches.push_back(h); return g_fetchReturn; }
static void FakeDraw(uint32_t zero, void* sprite, const void* desc) {
    DrawRec r{zero, sprite, *static_cast<const StationSpriteDesc*>(desc)};
    g_draws.push_back(r);
}
static void FakeRect(uint32_t zero, uint32_t tag, const void* desc) {
    RectRec r{zero, tag};
    auto* w = static_cast<const uint32_t*>(desc);
    r.w.assign(w, w + 14);
    g_rects.push_back(r);
}

static void ResetSeams() {
    g_draws.clear(); g_rects.clear(); g_fetches.clear();
    g_fetchReturn = nullptr;
    // The station item-token registry is NOT reset here: the per-case
    // slot.items tokens must stay resolvable across the mid-case
    // ResetSeams calls (the registry grows; the reset is only for the
    // init/teardown cycles).
    s_stationFetch = FakeFetch;
    s_stationDraw = FakeDraw;
    s_stationRect = FakeRect;
}

int main() {
    // ---- Case 1: state 0 -> return. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 0;
        dispStationInt(st, nullptr, 0);
        Check(g_draws.empty() && g_rects.empty() && g_fetches.empty(),
              "case 1: state 0 -> no-op");
        Check(st.state == 0 && st.counter == 0, "case 1: the state untouched");
    }

    // ---- Case 2: state 2 -> the pool color draw + the state-2 rects. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 2;
        st.substate = 0;
        st.counter = 5;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        slot.f280 = 0x111;
        slot.f290 = 0x222;
        slot.f2a0 = 0;
        dispStationInt(st, &slot, 0);
        Check(st.counter == 5, "case 2: the counter untouched (state 2)");
        Check(g_draws.size() == 1, "case 2: one draw");
        Check(g_draws[0].desc.f08 == 0x111, "case 2: desc.f08 = slot+0x280");
        Check(g_draws[0].desc.f0c == 0x222, "case 2: desc.f0c = slot+0x290 (substate 0)");
        Check(g_draws[0].desc.f04 == 0x28, "case 2: desc.f04 = 0x28");
        Check(g_draws[0].desc.color[0] == 0x80646464u && g_draws[0].desc.color[1] == 0,
              "case 2: the pool color pair");
        Check(g_rects.size() == 2, "case 2: the two rect passes");
        Check(g_rects[0].w[9] == 0x4f && g_rects[0].w[12] == 0x4f,
              "case 2: the state-2 rect edges 0x4f");
        Check(g_rects[0].w[3] == 0 && g_rects[1].w[3] == 0x156,
              "case 2: the pass-1 x base 0 / the pass-2 0x156");
        Check(g_rects[1].w[9] == 0x1a5 && g_rects[1].w[12] == 0x1a5,
              "case 2: the pass-2 0x1a5 fields");
    }

    // ---- Case 3: state 2, substate 2 -> the -0x5a offset; {2,3} -> no rects. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 2;
        st.substate = 2;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        slot.f290 = 0x222;
        dispStationInt(st, &slot, 0);
        Check(g_draws.size() == 1 && g_draws[0].desc.f0c == 0x222 - 0x5a,
              "case 3: the substate-2 -0x5a offset");
        Check(g_rects.size() == 2, "case 3: the state-2 null record -> the rects (the item tail is direct)");
    }

    // ---- Case 4: state 1, the counter transition at 0x34. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 1;
        st.counter = 0x32;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        dispStationInt(st, &slot, 0);
        Check(st.counter == 0x33 && st.state == 1,
              "case 4: the counter increments to 0x33 (the state holds)");
        Check(g_draws.size() == 1, "case 4: the hold frame draws the fade");
        ResetSeams();
        dispStationInt(st, &slot, 0);
        Check(st.state == 2 && st.counter == 0,
              "case 4: the 1 -> 2 transition + the counter reset");
        Check(g_draws.size() == 1, "case 4: the transition frame draws immediately");
        Check(g_draws[0].desc.color[0] == 0x80646464u, "case 4: the pool color");
    }

    // ---- Case 5: state 1, the fade ramp. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 1;
        st.counter = 20;                        // old = 20 -> a = 4
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        dispStationInt(st, &slot, 0);
        Check(g_draws.size() == 1, "case 5: the fade frame draws");
        Check(g_draws[0].desc.color[0] == (0x6464u | (4u << 24)),
              "case 5: the fade color 0x6464|(a<<24)");
        Check(g_draws[0].desc.color[1] == 0, "case 5: the fade pair high word 0");
        st.counter = 0x32;                      // a = (0x32-0x13)<<2 = 0x7c
        ResetSeams();
        dispStationInt(st, &slot, 0);
        Check(g_draws.size() == 1 &&
              g_draws[0].desc.color[0] == (0x6464u | (0x7cu << 24)),
              "case 5: the a = 0x7c ramp end (the old 0x33 hits the transition)");
    }

    // ---- Case 6: state 1, old <= 0x14 -> the rect passes. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 1;
        st.counter = 10;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        dispStationInt(st, &slot, 0);
        Check(g_draws.empty(), "case 6: no sprite draw on the walk path");
        Check(g_rects.size() == 2, "case 6: the two rect passes");
        const uint32_t v = st.counter * 3u;    // the walk reads the POST-increment counter
        Check(g_rects[0].w[9] == v - 1, "case 6: the state-1 edge counter*3 - 1");
        Check(g_rects[0].w[3] == 0 && g_rects[1].w[3] == 0x1a6u - v,
              "case 6: the pass-1 0 / the pass-2 0x1a6-counter*3");
        st.counter = 0x20;                      // 0x60 clamps to 0x50
        ResetSeams();
        dispStationInt(st, &slot, 0);
        Check(g_rects[0].w[9] == 0x4f, "case 6: the 0x50 clamp (r2 = 0x4f)");
        Check(g_rects[1].w[3] == 0x1a6u - 0x50u, "case 6: the clamped pass-2 base");
    }

    // ---- Case 7: the completion marker formula. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 2;
        st.substate = 5;
        st.counter = 100;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        static uint32_t rec[64] = {};
        rec[2] = 10;                            // v: the limit = (10+8)*30-2 = 538
        rec[5] = 539;                           // the cursor 539 >= 538
        g_fetchReturn = rec;
        slot.items = stationItemsRegister(&rec[7]);
        dispStationInt(st, &slot, 0);
        Check(rec[5] == 0xffffffffu, "case 7: the cursor marker -1");
        Check(rec[7] == 1, "case 7: the +0x1c increment");
        Check(g_rects.size() == 2, "case 7: the completion -> the rects directly");
    }

    // ---- Case 8: the completion below the limit -> the item walk (no marker). ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 2;
        st.substate = 5;
        st.counter = 100;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        static uint32_t rec[64] = {};
        rec[2] = 10;                            // the limit 538
        rec[5] = 100;                           // the cursor 100 < 538
        rec[1] = 1;                             // the gate != 0
        g_fetchReturn = rec;
        slot.items = stationItemsRegister(&rec[7]);
        rec[7] = 0xffffffffu;                   // the items terminator immediately
        dispStationInt(st, &slot, 0);
        Check(rec[5] == 101, "case 8: the cursor post-increment below the limit");
        Check(g_rects.size() == 2, "case 8: the terminator -> the substate gate -> the rects");
    }

    // ---- Case 9: the item walk — the variant + the gray + the terminator. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 2;
        st.substate = 5;
        st.counter = 100;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        static uint32_t rec[64] = {};
        rec[1] = 1;                             // the gate != 0
        rec[5] = 0;                             // the cursor 0 -> rem 0
        g_fetchReturn = rec;
        slot.items = stationItemsRegister(&rec[7]);
        auto setItem = [&](uint32_t idx, uint32_t w00, uint32_t y, uint32_t x,
                           uint32_t width, uint32_t color) {
            uint32_t* base = rec + 7 + idx * 7;
            base[0] = w00; base[3] = y; base[4] = x; base[5] = width;
            base[6] = color;
        };
        setItem(0, 0x305, 0x40, 0x50, 4, 0);    // w-0x303 = 2 <= 3 -> the variant 2
        setItem(1, 0x2e1, 0x60, 0x70, 6, 0);    // w-0x2e0 = 1 <= 1 -> the variant 2
        setItem(2, 0x400, 0, 0, 0, 0);          // out -> the variant 0
        setItem(3, 0xffffffffu, 0, 0, 0, 0);    // the terminator (the -1 word)
        dispStationInt(st, &slot, 0);
        Check(g_fetches.size() >= 3, "case 9: the fetch per item (the state handle)");
        Check(g_fetches[0] == 0 && g_fetches[1] == 2, "case 9: the main fetch handle 0, the item fetch = the state word");
        Check(g_draws.size() == 4, "case 9: the main draw + three item draws");
        Check(g_draws[1].desc.f04 == 0x28 - 4, "case 9: the item 0 width 0x28-4");
        Check(g_draws[1].desc.f08 == 0x40 - 2, "case 9: the item 0 y - the variant 2");
        Check(g_draws[2].desc.f08 == 0x60 - 2, "case 9: the item 1 y - the variant 2 (the OR arm)");
        Check(g_draws[3].desc.f08 == 0, "case 9: the item 2 y - the variant 0");
        Check(g_draws[1].desc.color[0] == 0x80808080u,
              "case 9: the rem-0 gray color");
        Check(g_rects.size() == 2, "case 9: the terminator -> the gate -> the rects");
    }

    // ---- Case 9b: the q source discriminator — the Site-B arm is only
    // reachable when q = the fetched cursor/30 exceeds the bound; with the
    // q sourced from view14/30 (63) the same item would stay gray. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 2;
        st.substate = 5;
        st.counter = 100;
        st.view14 = 1900;                      // view14/30 = 63 (the wrong-source probe)
        st.bound = 30;
        st.bound28 = 0;
        st.view24 = 0;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        static uint32_t rec[64] = {};
        rec[1] = 1;                            // the gate != 0
        rec[5] = 929;                          // +1 in the tail -> 930: rem 0, q = 31 > the bound
        g_fetchReturn = rec;
        slot.items = stationItemsRegister(&rec[7]);
        auto setItem = [&](uint32_t idx, uint32_t w00, uint32_t y, uint32_t x,
                           uint32_t width, uint32_t color) {
            uint32_t* base = rec + 7 + idx * 7;
            base[0] = w00; base[3] = y; base[4] = x; base[5] = width;
            base[6] = color;
        };
        setItem(0, 0x300, 0x40, 0x50, 4, 100); // 100 > q(31) and > bound(30) -> Site B
        setItem(1, 0xffffffffu, 0, 0, 0, 0);   // the terminator
        dispStationInt(st, &slot, 0);
        // The Site-B alpha = (view14 - 30*bound)/60 = (1900-900)/60 = 16.
        Check(g_draws.size() == 2, "case 9b: the Site-B item draws");
        Check(g_draws[1].desc.color[0] == (0x8080u | (16u << 24)),
              "case 9b: the Site-B alpha 16 proves q = the cursor/30");
    }

    // ---- Case 10: the rem!=0 dispatch arms. ----
    {
        ResetSeams();
        StationIntState st;
        st.state = 2;
        st.substate = 5;
        st.counter = 100;
        static StationSlot slot;
        std::memset(&slot, 0, sizeof(slot));
        static uint32_t rec[64] = {};
        rec[1] = 1; rec[5] = 1;                 // the cursor 1 -> rem 1
        g_fetchReturn = rec;
        slot.items = stationItemsRegister(&rec[7]);
        auto setItem = [&](uint32_t idx, uint32_t w00, uint32_t y, uint32_t x,
                           uint32_t width, uint32_t color) {
            uint32_t* base = rec + 7 + idx * 7;
            base[0] = w00; base[3] = y; base[4] = x; base[5] = width;
            base[6] = color;
        };
        setItem(0, 0x300, 0x40, 0x50, 4, 900);  // 900 > bound28(0) -> skip
        setItem(1, 0xffffffffu, 0, 0, 0, 0);    // the terminator (the -1 word)
        dispStationInt(st, &slot, 0);
        Check(g_draws.size() == 1, "case 10: the bound28 skip draws nothing");
        // The in-bound -> the gray draw.
        ResetSeams();
        g_fetchReturn = rec;                   // the mid-case reset cleared it
        rec[5] = 1;                            // the cursor 1 -> rem 1 again
        st.view24 = 1000; st.bound28 = 1000;
        dispStationInt(st, &slot, 0);
        Check(g_draws.size() == 2, "case 10: the in-bound item draws");
        Check(g_draws[1].desc.color[0] == 0x80808080u, "case 10: the gray color");
    }

    std::printf("gfx_station_int_test: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
