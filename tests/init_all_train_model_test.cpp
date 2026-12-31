// tests/init_all_train_model_test.cpp — Locks the initAllTrainModel (0x1b38a1)
// port against the disassembly (39 instructions, entry 0x1b38a0, body to
// 0x1b3912).
//
// The port under test (src/graphics/init_all_train_model.h):
//   Phase 1 — for i in 0..getTrainMdlMax()-1: the float length field of
//             trainmdl record i (getTrainMdl(0) + 0x20 + i*0xb4) is set to
//             10.0f (0x41200000) when it is exactly 0.0f.
//   Phase 2 — for k in 0..2: WgpEntry(-1, 1, 8) -> slot; trainsys[k*0x2ac
//             + 0x1b8] = slot; WinSetClearType(WgpGetWin0(slot->group), 0).
//   Tail    — initBriTrain(-1) exactly once.
//
// The fixtures below record every seam call (arg values + call order) and
// provide the two memory regions the original's literals address
// (the 514-record trainmdl table and the 3 × 0x2ac _trainsys array).

#include "graphics/init_all_train_model.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;
using namespace dgf::initalltrainmodel_detail;

static int failures = 0;

static void CHECK(bool ok, const char* msg) {
    if (!ok) {
        std::printf("FAIL: %s\n", msg);
        ++failures;
    }
}

namespace {

constexpr int kMdlCount = 514;             // getTrainMdlMax's stub value
constexpr unsigned kMdlStride = 0xb4;      // bytes per trainmdl record
constexpr int kTrainsysSlots = 3;          // the walk is EXACTLY 3 slots
constexpr unsigned kTrainsysStride = 0x2ac;

// ── trainmdl fixture (0x5715f4 in the original) ─────────────────────────────
// 514 records, 0xb4 stride; the length float is at +0x20. The rest of each
// record is pattern-filled so a stray write is detected.
alignas(float) uint8_t g_mdl[kMdlCount * kMdlStride];

void mdlPattern() {
    std::memset(g_mdl, 0x5A, sizeof(g_mdl));
    for (int i = 0; i < kMdlCount; ++i) {
        float* len =
            reinterpret_cast<float*>(g_mdl + i * kMdlStride + 0x20);
        *len = 1.0f;  // default: unchanged by the port
    }
}
float* mdlLen(int i) {
    return reinterpret_cast<float*>(g_mdl + i * kMdlStride + 0x20);
}

int g_mdlMaxCalls = 0;
int g_mdlMaxVal = kMdlCount;
int g_mdlCalls = 0;
int g_mdlLastArg = 12345;
bool g_mdlNull = false;

int fxMdlMax() {
    ++g_mdlMaxCalls;
    return g_mdlMaxVal;
}
void* fxMdl(int i) {
    ++g_mdlCalls;
    g_mdlLastArg = i;
    return g_mdlNull ? nullptr : g_mdl;
}

// ── window-group fixtures ────────────────────────────────────────────────────
// WgpSlot — the host 64-bit layout (map_init.h convention): a full pointer
// at +0x00 (the original 32-bit H_WINGROUP*), kind at +0x0c. The port reads
// the group as a pointer-sized load from +0x00, so the fixture must match.
struct WgpSlot {
    void* group;    // +0x00 (64-bit host pointer; the original 32-bit token)
    uint8_t pad[4];
    uint32_t kind;  // +0x0c on the host (+0x08 in the 32-bit original)
};

WgpSlot g_slot[3];
constexpr uintptr_t kGroupBase = 0xA0000000u;

int g_wgpEntryCalls = 0;
int g_wgpIdx[3] = {0, 0, 0};
int g_wgpKind[3] = {0, 0, 0};
int g_wgpCount[3] = {0, 0, 0};

void* fxWgpEntry(int idx, int kind, int count) {
    const int k = g_wgpEntryCalls;
    ++g_wgpEntryCalls;
    if (k < 3) {
        g_wgpIdx[k] = idx;
        g_wgpKind[k] = kind;
        g_wgpCount[k] = count;
        g_slot[k].group =
            reinterpret_cast<void*>(kGroupBase + static_cast<uintptr_t>(k) * 0x100);
        g_slot[k].kind = static_cast<uint32_t>(kind);
        return &g_slot[k];
    }
    return nullptr;
}

int g_win0Calls = 0;
uintptr_t g_win0Group[3] = {0, 0, 0};

// The original WgpGetWin0 does the double indirection INSIDE the callee
// (group->winArray[0]); the seam therefore receives the group pointer and
// returns the first window token. The fixture makes the token a function of
// the group so the pass-through is asserted exactly.
void* fxWin0(const void* grp) {
    const int k = g_win0Calls;
    ++g_win0Calls;
    if (k < 3) g_win0Group[k] = reinterpret_cast<uintptr_t>(grp);
    return reinterpret_cast<void*>(
        reinterpret_cast<uintptr_t>(grp) + 0x100);
}

int g_winSetCalls = 0;
uintptr_t g_winSetWin[3] = {0, 0, 0};
int g_winSetType[3] = {-999, -999, -999};

void fxWinSet(void* win, int type) {
    const int k = g_winSetCalls;
    ++g_winSetCalls;
    if (k < 3) {
        g_winSetWin[k] = reinterpret_cast<uintptr_t>(win);
        g_winSetType[k] = type;
    }
}

int g_briCalls = 0;
int g_briArg[1] = {12345};

void fxBri(int i) {
    ++g_briCalls;
    if (g_briCalls == 1) g_briArg[0] = i;
}

// ── trainsys fixture (0x6d0ce8 in the original) ─────────────────────────────
alignas(uint32_t) uint8_t g_trainsys[kTrainsysSlots * kTrainsysStride];
void* g_trainsysBase = g_trainsys;

void trainsysPattern() {
    std::memset(g_trainsys, 0xAA, sizeof(g_trainsys));
}
uint32_t tsWord(int slot, unsigned off) {
    return reinterpret_cast<uint32_t*>(g_trainsys)[slot * (kTrainsysStride / 4) +
                                                  off / 4];
}

void unbindAll() {
    bindGetTrainMdlMax(nullptr);
    bindGetTrainMdl(nullptr);
    bindWgpEntry(nullptr);
    bindWgpGetWin0(nullptr);
    bindWinSetClearType(nullptr);
    bindInitBriTrain(nullptr);
    bindTrainsys(nullptr);
}
void bindAll() {
    bindGetTrainMdlMax(fxMdlMax);
    bindGetTrainMdl(fxMdl);
    bindWgpEntry(fxWgpEntry);
    bindWgpGetWin0(fxWin0);
    bindWinSetClearType(fxWinSet);
    bindInitBriTrain(fxBri);
    bindTrainsys(&g_trainsysBase);
}
void resetCounters() {
    g_mdlMaxCalls = 0;
    g_mdlMaxVal = kMdlCount;
    g_mdlCalls = 0;
    g_mdlLastArg = 12345;
    g_mdlNull = false;
    g_wgpEntryCalls = 0;
    std::memset(g_wgpIdx, 0, sizeof(g_wgpIdx));
    std::memset(g_wgpKind, 0, sizeof(g_wgpKind));
    std::memset(g_wgpCount, 0, sizeof(g_wgpCount));
    g_win0Calls = 0;
    std::memset(g_win0Group, 0, sizeof(g_win0Group));
    g_winSetCalls = 0;
    std::memset(g_winSetWin, 0, sizeof(g_winSetWin));
    g_winSetType[0] = g_winSetType[1] = g_winSetType[2] = -999;
    g_briCalls = 0;
    g_briArg[0] = 12345;
}

}  // namespace

int main() {
    // ══ Scenario A — the full path (max = 514, all seams bound) ════════════
    unbindAll();
    resetCounters();
    mdlPattern();
    trainsysPattern();
    // Zero lengths the port must default to 10.0f (0x41200000):
    *mdlLen(0) = 0.0f;   // first record
    *mdlLen(2) = -0.0f;  // IEEE: -0.0f == 0.0f (vcmpe.f32 vs #0 matches)
    *mdlLen(4) = 0.0f;
    *mdlLen(50) = 0.0f;  // mid-table
    *mdlLen(513) = 0.0f; // last record
    // Non-zero lengths the port must NOT touch:
    const uint32_t kOneBits = 0x3F800000u;  // 1.0f
    const uint32_t kNegOneBits = 0xBF800000u;
    *reinterpret_cast<uint32_t*>(mdlLen(1)) = kNegOneBits;
    bindAll();

    impl_initAllTrainModel();

    // Phase 1: the two mdl accessors, each called exactly once, base = 0.
    CHECK(g_mdlMaxCalls == 1, "getTrainMdlMax called once");
    CHECK(g_mdlCalls == 1, "getTrainMdl called once");
    CHECK(g_mdlLastArg == 0, "getTrainMdl(0) arg");
    // 10.0f written exactly where the length was 0.0f (bit-exact 0x41200000):
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(0)) == 0x41200000u,
          "len(0) 0.0f -> 10.0f");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(2)) == 0x41200000u,
          "len(2) -0.0f -> 10.0f (IEEE equality)");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(4)) == 0x41200000u,
          "len(4) 0.0f -> 10.0f");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(50)) == 0x41200000u,
          "len(50) 0.0f -> 10.0f");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(513)) == 0x41200000u,
          "len(513) 0.0f -> 10.0f (last record)");
    // Non-zero lengths untouched (bit-exact):
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(1)) == kNegOneBits,
          "len(1) -1.0f untouched");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(3)) == kOneBits,
          "len(3) 1.0f untouched");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(512)) == kOneBits,
          "len(512) 1.0f untouched");
    // No write past the last record's length field (record 513 ends at
    // 513*0xb4+0xb4; the +0x20 field is the only one touched per record):
    CHECK(g_mdl[513 * kMdlStride + 0x24] == 0x5A,
          "no write at len(513)+4 (stride boundary)");

    // Phase 2: 3 WgpEntry(-1, 1, 8) calls in order.
    CHECK(g_wgpEntryCalls == 3, "WgpEntry called 3 times");
    for (int k = 0; k < 3; ++k) {
        CHECK(g_wgpIdx[k] == -1, "WgpEntry arg0 = -1");
        CHECK(g_wgpKind[k] == 1, "WgpEntry arg1 = 1");
        CHECK(g_wgpCount[k] == 8, "WgpEntry arg2 = 8");
        CHECK(tsWord(k, 0x1b8) ==
                  static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                      &g_slot[k])),
              "trainsys[k*0x2ac+0x1b8] = slot pointer");
    }
    // Neighbouring words of each slot untouched (pattern 0xAAAAAAAA):
    CHECK(tsWord(0, 0) == 0xAAAAAAAAu, "slot0 +0 untouched");
    CHECK(tsWord(0, 0x1b4) == 0xAAAAAAAAu, "slot0 +0x1b4 untouched");
    CHECK(tsWord(0, 0x1bc) == 0xAAAAAAAAu, "slot0 +0x1bc untouched");
    CHECK(tsWord(1, 0) == 0xAAAAAAAAu, "slot1 first word untouched");
    CHECK(tsWord(2, kTrainsysStride - 4) == 0xAAAAAAAAu,
          "slot2 last word untouched");

    // WinSetClearType: 3 calls, win = WgpGetWin0(slot->group) = group + 0x100,
    // type always 0.
    CHECK(g_win0Calls == 3, "WgpGetWin0 called 3 times");
    CHECK(g_win0Group[0] == kGroupBase + 0x00, "Win0 got group[0]");
    CHECK(g_win0Group[1] == kGroupBase + 0x100, "Win0 got group[1]");
    CHECK(g_win0Group[2] == kGroupBase + 0x200, "Win0 got group[2]");
    CHECK(g_winSetCalls == 3, "WinSetClearType called 3 times");
    for (int k = 0; k < 3; ++k) {
        CHECK(g_winSetWin[k] == kGroupBase + k * 0x100 + 0x100,
              "WinSet win = WgpGetWin0 result");
        CHECK(g_winSetType[k] == 0, "WinSet type = 0");
    }

    // Tail: initBriTrain(-1) exactly once.
    CHECK(g_briCalls == 1, "initBriTrain called once");
    CHECK(g_briArg[0] == -1, "initBriTrain(-1)");

    // ══ Scenario B — max = 0: length loop skipped, walk + tail still run ═══
    unbindAll();
    resetCounters();
    mdlPattern();
    trainsysPattern();
    *mdlLen(0) = 0.0f;
    g_mdlMaxVal = 0;
    bindAll();

    impl_initAllTrainModel();

    CHECK(g_mdlMaxCalls == 1, "B: getTrainMdlMax called");
    CHECK(g_mdlCalls == 1, "B: getTrainMdl(0) still called unconditionally");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(0)) == 0x00000000u,
          "B: no length writes when max == 0");
    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(513)) == kOneBits,
          "B: last length untouched");
    CHECK(g_wgpEntryCalls == 3, "B: window walk still runs");
    CHECK(g_briCalls == 1, "B: tail still runs");
    CHECK(g_briArg[0] == -1, "B: initBriTrain(-1)");

    // ══ Scenario C — max < 0 (negative control): same as max = 0 ═══════════
    resetCounters();
    mdlPattern();
    trainsysPattern();
    *mdlLen(0) = 0.0f;
    g_mdlMaxVal = -3;
    impl_initAllTrainModel();

    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(0)) == 0x00000000u,
          "C: no length writes when max < 0");
    CHECK(g_wgpEntryCalls == 3, "C: window walk still runs");
    CHECK(g_briCalls == 1, "C: tail still runs");

    // ══ Scenario D — null mdl base (hardening: the original would fault) ═══
    resetCounters();
    mdlPattern();
    trainsysPattern();
    *mdlLen(0) = 0.0f;
    g_mdlMaxVal = kMdlCount;
    g_mdlNull = true;
    impl_initAllTrainModel();

    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(0)) == 0x00000000u,
          "D: null base -> no length writes");
    CHECK(g_wgpEntryCalls == 3, "D: window walk still runs");
    CHECK(g_briCalls == 1, "D: tail still runs");

    // ══ Scenario E — every seam unbound: the port completes, no side effects
    unbindAll();
    resetCounters();
    mdlPattern();
    trainsysPattern();
    impl_initAllTrainModel();

    CHECK(*reinterpret_cast<uint32_t*>(mdlLen(0)) == kOneBits,
          "E: unbound -> no mdl access");
    CHECK(tsWord(0, 0x1b8) == 0xAAAAAAAAu, "E: unbound -> no trainsys write");
    CHECK(g_briCalls == 0, "E: unbound -> no tail call");

    if (failures) {
        std::printf("init_all_train_model_test: %d FAIL\n", failures);
    } else {
        std::printf("init_all_train_model_test: all PASS\n");
    }
    return failures ? 1 : 0;
}
