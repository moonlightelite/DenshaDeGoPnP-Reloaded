// drawf_partsinit.h lock test - __drawF_partsinit (0x224598, 40 instr).
// Locks: the 6-slot dispatch (slots 1-6 at +0x4..+0x18, slot 0 at +0x00
// skipped), the (token, N, 1) callback shape, the strict 1..6 call order,
// the instance mapping (0x706748 -> instance 0 at arena 0x85dc, 0x6fe16c
// -> instance 1 at arena 0x0000), null-slot skipping, the unknown-token
// no-op (host safety), the unbound-slot skip, and the end-to-end wiring
// through the entryWordMenu close pass (close cb + partsinit + 320x
// cancelKanji + the _34384 clear + the RE-INIT tail).
#include "graphics/drawf_partsinit.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace dgf;

static int g_checks = 0;
static int g_fails = 0;
static int Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_fails; std::printf("FAIL %s\n", what); }
    return ok;
}

namespace wm = dgf::gfx::wordmenu;

// One dispatch record, in call order.
struct Call {
    uint32_t tok;
    int32_t part;
    int32_t flag;
    int inst;
    int slot;
};
static std::vector<Call> g_calls;

#define GEN_REC(inst, slot) \
    static int32_t rec_##inst##_##slot(uint32_t a, int32_t b, int32_t c) { \
        g_calls.push_back(Call{a, b, c, inst, slot}); return 0; }
GEN_REC(0, 0)
GEN_REC(0, 1)
GEN_REC(0, 2)
GEN_REC(0, 3)
GEN_REC(0, 4)
GEN_REC(0, 5)
GEN_REC(0, 6)
GEN_REC(1, 0)
GEN_REC(1, 1)
GEN_REC(1, 2)
GEN_REC(1, 3)
GEN_REC(1, 4)
GEN_REC(1, 5)
GEN_REC(1, 6)

static int32_t (*const kRec[2][7])(uint32_t, int32_t, int32_t) = {
    {rec_0_0, rec_0_1, rec_0_2, rec_0_3, rec_0_4, rec_0_5, rec_0_6},
    {rec_1_0, rec_1_1, rec_1_2, rec_1_3, rec_1_4, rec_1_5, rec_1_6},
};

static void bindAll() {
    wm::resetHost();
    g_calls.clear();
    auto& h = wm::host();
    for (int i = 0; i < 2; ++i)
        for (int s = 0; s < 7; ++s) h.slotCb[i][s] = kRec[i][s];
}

static void w32(std::byte* p, std::size_t o, uint32_t v) { std::memcpy(p + o, &v, 4); }

// Seed the 32-bit slot tokens of instance `inst` (slot 0..6). `tok(n)` gives
// the word for slot n (0 = null slot).
static void seedSlots(std::byte* W, int inst, uint32_t (*tok)(int)) {
    const std::size_t base = (inst == 0) ? wm::K_CB0 : 0x0000;
    for (int n = 0; n < 7; ++n) w32(W, base + static_cast<std::size_t>(n) * 4, tok(n));
}

int main() {
    auto& h = wm::host();
    std::byte* W = h.arena;

    // ── 1. Instance 0, all 6 slots set: strict 1..6 dispatch ──────────────
    {
        bindAll();
        seedSlots(W, 0, [](int n) { return n == 0 ? 0 : 0xC000u + static_cast<uint32_t>(n); });
        impl_drawF_partsinit(0x706748);
        Check(g_calls.size() == 6, "inst0: 6 callbacks dispatched");
        bool ordered = true, shape = true;
        for (int i = 0; i < static_cast<int>(g_calls.size()); ++i) {
            const Call& c = g_calls[i];
            if (c.inst != 0 || c.slot != i + 1 || c.part != i + 1) ordered = false;
            if (c.tok != 0x706748 || c.flag != 1) shape = false;
        }
        Check(ordered, "inst0: slots 1..6 in order, part == slot index");
        Check(shape, "inst0: each call is (0x706748, N, 1)");
    }

    // ── 2. Instance 1, all 6 slots set: the W-token dispatch ───────────────
    {
        bindAll();
        seedSlots(W, 1, [](int n) { return n == 0 ? 0 : 0xD000u + static_cast<uint32_t>(n); });
        impl_drawF_partsinit(0x6fe16c);
        Check(g_calls.size() == 6, "inst1: 6 callbacks dispatched");
        bool ordered = true, shape = true;
        for (int i = 0; i < static_cast<int>(g_calls.size()); ++i) {
            const Call& c = g_calls[i];
            if (c.inst != 1 || c.slot != i + 1 || c.part != i + 1) ordered = false;
            if (c.tok != 0x6fe16c || c.flag != 1) shape = false;
        }
        Check(ordered, "inst1: slots 1..6 in order, part == slot index");
        Check(shape, "inst1: each call is (0x6fe16c, N, 1)");
    }

    // ── 3. Null slots are skipped (only slots 2 and 5 set) ─────────────────
    {
        bindAll();
        seedSlots(W, 0, [](int n) { return (n == 2 || n == 5) ? 0x42u : 0u; });
        impl_drawF_partsinit(0x706748);
        Check(g_calls.size() == 2, "null-skip: exactly 2 dispatches");
        Check(g_calls.size() == 2 && g_calls[0].slot == 2 && g_calls[0].part == 2 &&
              g_calls[1].slot == 5 && g_calls[1].part == 5,
              "null-skip: slot 2 then slot 5, part numbers preserved");
    }

    // ── 4. Slot 0 (at +0x00) is never dispatched ───────────────────────────
    {
        bindAll();
        seedSlots(W, 0, [](int) { return 0xBEEFu; });  // ALL 7 words set
        impl_drawF_partsinit(0x706748);
        Check(g_calls.size() == 6, "slot0-skip: only 6 of the 7 set words dispatch");
        bool noZero = true;
        for (const Call& c : g_calls) if (c.slot == 0) noZero = false;
        Check(noZero, "slot0-skip: slot 0 never called");
    }

    // ── 5. Unknown token -> no-op (host safety, no OOB read) ───────────────
    {
        bindAll();
        seedSlots(W, 0, [](int) { return 0x77u; });
        seedSlots(W, 1, [](int) { return 0x77u; });
        impl_drawF_partsinit(0x00000000);
        impl_drawF_partsinit(0x12345678);
        impl_drawF_partsinit(0x70674c);  // 4 below the inst-0 base
        Check(g_calls.empty(), "unknown-token: no dispatch, no crash");
    }

    // ── 6. Set token but unbound callback -> silent skip ───────────────────
    {
        bindAll();
        seedSlots(W, 0, [](int n) { return (n == 3) ? 0x99u : 0u; });
        h.slotCb[0][3] = nullptr;
        impl_drawF_partsinit(0x706748);
        Check(g_calls.empty(), "unbound-slot: no call, no crash");
    }

    // ── 7. End-to-end: the entryWordMenu close pass through the real port ──
    {
        bindAll();
        static std::byte* kanjiSeen[512];
        static int kanjiCount = 0;
        kanjiCount = 0;
        auto& hh = wm::host();
        hh.drawFPartsInit = impl_drawF_partsinit;
        hh.cancelKanji = [](void* p) {
            if (kanjiCount < 512) kanjiSeen[kanjiCount] = static_cast<std::byte*>(p);
            ++kanjiCount;
        };
        w32(W, wm::K_OPEN, 6);      // open (the close-pass gate)
        w32(W, wm::K_STATE, 2);     // old _116 = 2 -> RE-INIT after close
        w32(W, wm::K_CB0, 0x1111);  // the close cb gate (slot 0, W+0x85dc)
        for (int n = 1; n <= 6; ++n)  // slots 1-6 (W+0x85e0..W+0x85f4)
            w32(W, wm::K_CB0 + static_cast<std::size_t>(n) * 4, 0x5000u + static_cast<uint32_t>(n));
        std::byte def[wm::kDefmenuSize];
        w32(def, 0x00, 0xA000);  // defmenu words so the changed check -> RE-INIT
        w32(def, 0x7c, 0xB000);
        w32(def, 0x80, 0xC000);
        std::memcpy(hh.defmenu, def, sizeof(def));

        char msg[] = "close me";
        impl_entryWordMenu(msg);

        // Close cb (slot 0) first, then the 6 part callbacks, in order.
        Check(g_calls.size() == 7, "e2e: close cb + 6 part dispatches");
        bool seq = true;
        for (int i = 0; i < static_cast<int>(g_calls.size()); ++i) {
            const Call& c = g_calls[i];
            if (c.tok != 0x706748 || c.flag != 1 || c.inst != 0) seq = false;
            if (i == 0) {
                if (c.slot != 0 || c.part != 0) seq = false;
            } else if (c.slot != i || c.part != i) seq = false;
        }
        Check(seq, "e2e: (0,0,1) close cb then (N,N,1) parts 1..6 in order");
        Check(kanjiCount == 320, "e2e: 320x cancelKanji after partsinit");
        // (2026-11-03) The walk targets the put engine's message-slot storage
        // (wmsg::host().kanji[1]) — the impl's cells for the ORIG's
        // wordmenu+0x106b8 array.
        Check(kanjiCount == 320 &&
                  kanjiSeen[0] == reinterpret_cast<std::byte*>(&dgf::gfx::wmsg::host().kanji[1][0]),
              "e2e: first cancelKanji slot = the engine's message slot 0");
        Check(wm::rd32(W, wm::K_OPEN) == 6, "e2e: RE-INIT tail _34384 = 6 (old _116 = 2)");
        Check(wm::rd32(W, wm::K_STATE) == 1, "e2e: RE-INIT tail _116 = 1");
    }

    std::printf("\ndrawf_partsinit: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails;
}
