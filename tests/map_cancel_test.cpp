// Locks the Map_Cancel (0x1edc2d) port against the disassembly.
//
// Map_Cancel selects the active (p==0) or next (p!=0) ReadMapData/ReadAnimData
// slot pair, cancels the queued file for whichever slot still holds a live data
// handle, and clears the two data IDs. The original's disassembly (30
// instructions, 0x1edc2c-0x1edc72) fixes:
//
//   1. slot selection (the two str's at 0x1edc40/42, always executed):
//        p==0 : ReadAnimDataP=&ReadAnimData (0x6d8b0c),
//               ReadMapDataP =&ReadMapData  (0x6d8b08)
//        p!=0 : ReadAnimDataP=&ReadAnimData_Next (0x6d8b10),
//               ReadMapDataP =&ReadMapData_Next  (0x6d8b14)
//   2. if *ReadMapDataP != 0:  CdCancelQueueFileByID(MapDataID, ReadMapDataP)
//        (0x1edc36 read, 0x1edc44 cbz, 0x1edc4a bl)
//   3. if *ReadAnimDataP != 0:  CdCancelQueueFileByID(AnimDataID, ReadAnimDataP)
//        (0x1edc50 read, 0x1edc52 cbz, 0x1edc56 bl)
//        and — ONLY when p == 0 — _MapAnimModDatTag = 0   (0x1edc5a cbnz,
//        0x1edc64 str). The tag store is gated by BOTH *ReadAnimDataP != 0 AND
//        p == 0 (the decompiler's comma-operator hides this; the disassembly
//        shows the two separate branches).
//   4. MapDataID = 0; AnimDataID = 0   (0x1edc68/6a, always)
//
// CdCancelQueueFileByID @ 0x1acca8 nulls the data handle (*out) in every path;
// the fixture replays that side-effect so the end state of the active handles
// is locked too. The 32-bit globals: struct @0x6d8b00 {+0x08 ReadMapData,
// +0x0c ReadAnimData, +0x10 ReadAnimData_Next, +0x14 ReadMapData_Next,
// +0x18 ReadAnimDataP, +0x1c ReadMapDataP, +0x20 MapDataID, +0x24 AnimDataID}
// plus _MapAnimModDatTag @ 0x6f0510.
//
// The test drives the full (p, mapLive, animLive) decision matrix and locks:
// the two slot pointers after the call, the CdCancelQueueFileByID call order +
// exact (id, slot) args (only when the pointed-to handle is non-null), the
// _MapAnimModDatTag store (only p==0 && animLive), and the zeroing of both
// data IDs in every case.
#include <cstdint>
#include <cstdio>

#include "graphics/map_cancel.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── CdCancelQueueFileByID recording fixture ──────────────────────────────────
struct CdCall {
    uint32_t id;     // file_id passed (r0)
    void**   out;    // the slot address passed (r1) — the handle word the callee
                     // nulls
};
static CdCall g_cdCalls[8];
static int    g_cdCallsN = 0;
// The real callee (0x1acca8) nulls *out in every path when it was non-zero
// (match: *out = 0 directly; no-match: XfreeN(out)); return value is ignored by
// Map_Cancel, so the fixture returns 1.
static uint32_t f_cdCancel(uint32_t id, void** out) {
    if (g_cdCallsN < 8) g_cdCalls[g_cdCallsN] = {id, out};
    ++g_cdCallsN;
    if (out && *out) *out = nullptr;
    return 1;
}

// Sequence check: compare g_cdCalls[0..n) against the expected array.
static void checkCdCalls(const CdCall* exp, int n, const char* phase) {
    if (g_cdCallsN != n) {
        std::printf("FAIL %s: cdCancel count %d != %d\n", phase, g_cdCallsN, n);
        ++failures;
        return;
    }
    for (int i = 0; i < n; ++i) {
        if (g_cdCalls[i].id != exp[i].id || g_cdCalls[i].out != exp[i].out) {
            std::printf("FAIL %s cdCancel %d: got (0x%x,%p) want (0x%x,%p)\n",
                        phase, i, g_cdCalls[i].id, (void*)g_cdCalls[i].out,
                        exp[i].id, (void*)exp[i].out);
            ++failures;
            return;
        }
    }
}

// ── Fixtures (bound to the seams), mirroring the 32-bit layout ───────────────
static uint8_t g_mapBuf[8], g_animBuf[8];   // sentinel buffers the handles point to
static void*   g_readMapData      = nullptr;  // 0x6d8b08
static void*   g_readAnimData     = nullptr;  // 0x6d8b0c
static void*   g_readMapDataNext  = nullptr;  // 0x6d8b14
static void*   g_readAnimDataNext = nullptr;  // 0x6d8b10
static void*   g_readMapDataP     = nullptr;  // 0x6d8b1c (pointer slot)
static void*   g_readAnimDataP    = nullptr;  // 0x6d8b18 (pointer slot)
static uint32_t g_mapDataID        = 0;       // 0x6d8b20
static uint32_t g_animDataID       = 0;       // 0x6d8b24
static uint32_t g_mapAnimModDatTag = 0;       // 0x6f0510

// Drive one (p, mapLive, animLive) combination and lock the full contract.
static void runCase(int p, bool mapLive, bool animLive, const char* phase) {
    namespace mc = mapcancel_detail;

    // Reset every global to a known state; the tag starts LIVE (non-zero) so a
    // missing store is detectable.
    g_readMapData      = nullptr;
    g_readAnimData     = nullptr;
    g_readMapDataNext  = nullptr;
    g_readAnimDataNext = nullptr;
    g_readMapDataP     = nullptr;
    g_readAnimDataP    = nullptr;
    g_mapDataID        = 0;
    g_animDataID       = 0;
    g_mapAnimModDatTag = 0x9999;
    g_cdCallsN         = 0;

    // Distinct (id) values per case so the (id, slot) args are auditable.
    const uint32_t mapId  = 0x1000u + (uint32_t)p * 16u + (mapLive  ? 1u : 2u);
    const uint32_t animId = 0x2000u + (uint32_t)p * 16u + (animLive ? 1u : 2u);
    g_mapDataID  = mapId;
    g_animDataID = animId;

    // Seed the ACTIVE pair's data handles.
    if (p == 0) {
        g_readMapData  = mapLive  ? (void*)&g_mapBuf[0]  : nullptr;
        g_readAnimData = animLive ? (void*)&g_animBuf[0] : nullptr;
    } else {
        g_readMapDataNext  = mapLive  ? (void*)&g_mapBuf[0]  : nullptr;
        g_readAnimDataNext = animLive ? (void*)&g_animBuf[0] : nullptr;
    }

    impl_Map_Cancel(p);

    char msg[96];

    // (1) the two slot pointers after the call.
    const void* expMapSlot  = (p == 0) ? (void*)&g_readMapData  : (void*)&g_readMapDataNext;
    const void* expAnimSlot = (p == 0) ? (void*)&g_readAnimData : (void*)&g_readAnimDataNext;
    std::snprintf(msg, sizeof(msg), "%s: ReadMapDataP", phase);
    CHECK(g_readMapDataP == expMapSlot, msg);
    std::snprintf(msg, sizeof(msg), "%s: ReadAnimDataP", phase);
    CHECK(g_readAnimDataP == expAnimSlot, msg);

    // (2) CdCancelQueueFileByID call order + exact (id, slot) args — only for
    // the slots whose handle was non-null.
    static CdCall exp[2];
    int n = 0;
    if (mapLive)  exp[n++] = {mapId,  (void**)expMapSlot};
    if (animLive) exp[n++] = {animId, (void**)expAnimSlot};
    checkCdCalls(exp, n, phase);

    // (3) the callee nulled every live handle: the active pair ends null, the
    // inactive pair is untouched (still null from the reset).
    std::snprintf(msg, sizeof(msg), "%s: active map handle nulled", phase);
    CHECK((p == 0 ? g_readMapData : g_readMapDataNext) == nullptr, msg);
    std::snprintf(msg, sizeof(msg), "%s: active anim handle nulled", phase);
    CHECK((p == 0 ? g_readAnimData : g_readAnimDataNext) == nullptr, msg);
    if (p == 0) {
        std::snprintf(msg, sizeof(msg), "%s: inactive _Next untouched", phase);
        CHECK(g_readMapDataNext == nullptr && g_readAnimDataNext == nullptr, msg);
    } else {
        std::snprintf(msg, sizeof(msg), "%s: inactive current untouched", phase);
        CHECK(g_readMapData == nullptr && g_readAnimData == nullptr, msg);
    }

    // (4) the _MapAnimModDatTag store fires ONLY when (animLive && p == 0).
    const uint32_t expTag = (animLive && p == 0) ? 0u : 0x9999u;
    std::snprintf(msg, sizeof(msg), "%s: _MapAnimModDatTag gating", phase);
    CHECK(g_mapAnimModDatTag == expTag, msg);

    // (5) both data IDs zeroed in every case.
    std::snprintf(msg, sizeof(msg), "%s: MapDataID zeroed", phase);
    CHECK(g_mapDataID == 0, msg);
    std::snprintf(msg, sizeof(msg), "%s: AnimDataID zeroed", phase);
    CHECK(g_animDataID == 0, msg);
}

int main() {
    namespace mc = mapcancel_detail;

    // Bind every seam: the function seam to the recording fixture, the data
    // seams to the fixture slots (mirroring the 32-bit layout above).
    mc::bindCdCancelQueueFileByID(f_cdCancel);
    mc::p_readMapData      = &g_readMapData;
    mc::p_readAnimData     = &g_readAnimData;
    mc::p_readMapDataNext  = &g_readMapDataNext;
    mc::p_readAnimDataNext = &g_readAnimDataNext;
    mc::p_readMapDataP     = &g_readMapDataP;
    mc::p_readAnimDataP    = &g_readAnimDataP;
    mc::p_mapDataID        = &g_mapDataID;
    mc::p_animDataID       = &g_animDataID;
    mc::p_mapAnimModDatTag = &g_mapAnimModDatTag;

    // The full (p, mapLive, animLive) decision matrix.
    runCase(0, true,  true,  "p0 map+anim");
    runCase(0, true,  false, "p0 map-only");
    runCase(0, false, true,  "p0 anim-only");
    runCase(0, false, false, "p0 none");
    runCase(1, true,  true,  "p1 map+anim");
    runCase(1, true,  false, "p1 map-only");
    runCase(1, false, true,  "p1 anim-only");
    runCase(1, false, false, "p1 none");

    if (failures == 0)
        std::printf("map_cancel: all checks passed\n");
    return failures ? 1 : 0;
}
