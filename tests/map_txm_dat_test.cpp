// Locks the mapTxmDat (0x213f51) port against the disassembly
// (src/graphics/map_txm_dat.h carries the instruction-by-instruction
// audit trail).
//
// The contract (from the raw disassembly):
//   if (packMode != 1) return;                      // NO flush on this path
//   count = *(*(p + 0x4) + 0x4);                    // re-read each iteration
//   if (count != 0)
//     do {
//       entryCount = *(p + 0x18);                   // re-read each pass
//       t = NULL;
//       if (entryCount > i) {
//         packMode = *(p + 0x14);                   // re-read each pass
//         t = (packMode == 1)
//             ? headPtrArray[i]                     // 4-byte elements (32-bit)
//             : headArray + i*0x10;                 // TXM_HEAD stride
//       }
//       TxmAddTransPacket(getDefault2DWin(), t, (i16)t[+6], (i16)t[+0xe], 0);
//       i++;
//     } while (i < count);
//   WinAddTexFlushF(getDefault2DWin());             // tail, packMode==1 only
//
// How each part is observed:
//  * the packMode gate: packMode != 1 → zero seam calls of any kind;
//  * the count source: the stream's +0x4 word (not the struct);
//  * count == 0: no per-iteration work, but exactly ONE getDefault2DWin +
//    ONE WinAddTexFlushF (the flush epilogue is unconditional);
//  * per-iteration work: the exact t pointer (ptr-array element or
//    0x10-strided headArray offset), the sign-extended int16 texIDs, the
//    constant 5th arg 0, and the per-iteration getDefault2DWin value;
//  * the NULL-t path (i >= entryCount): t == null with 0/0 texIDs (the
//    port's hardening; the original would fault on the unconditional
//    ldrsh pair);
//  * the per-iteration RE-READS: fixtures mutate entryCount / packMode /
//    the stream count from inside the TxmAddTransPacket callback; the
//    observed per-call t / texIDs / iteration count must reflect each
//    mutation from the next pass;
//  * the flush: exactly one, after the loop, with the window returned by
//    the LAST getDefault2DWin call.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/map_txm_dat.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace tx = map_txm_dat_detail;

// Layout locks: the host record must expose the original field semantics.
static_assert(sizeof(tx::TxdTex) == 0x10, "TXM_HEAD is 0x10 bytes");
static_assert(offsetof(tx::TxdTex, texID0) == 6, "texID0 at +0x06");
static_assert(offsetof(tx::TxdTex, state) == 9, "state at +0x09");
static_assert(offsetof(tx::TxdTex, texID1) == 14, "texID1 at +0x0e");
static_assert(offsetof(tx::TxmDat, streamHandle) == 8, "streamHandle slot");
static_assert(offsetof(tx::TxmDat, headPtrArray) == 0x10, "headPtrArray slot");
static_assert(offsetof(tx::TxmDat, headArray) == 0x18, "headArray slot");
static_assert(offsetof(tx::TxmDat, packMode) == 0x20, "packMode slot");
static_assert(offsetof(tx::TxmDat, entryCount) == 0x24, "entryCount slot");

// ── Fixtures ──────────────────────────────────────────────────────────────
// The stream: [w0][count] — count at +0x4 (the original's source).
struct FixtureStream {
    uint32_t w0;
    uint32_t count;
};
static FixtureStream g_stream;

static tx::TxdTex g_tex[8];   // the texture pool (distinct texIDs)
static tx::TxdTex* g_ptrArray[8];  // the packMode-1 pointer array
static tx::TxdTex g_headArray[8];  // the packMode-0 contiguous array

static tx::TxmDat g_dat;

// The 5th-arg constant and the per-call window sentinel.
enum { KWIN_BASE = 0x1000 };
static int g_winN = 0;
static void* f_getDefault2DWin() {
    return reinterpret_cast<void*>(KWIN_BASE + g_winN++);
}

static int g_pktN = 0;
struct Pkt {
    void* win;
    tx::TxdTex* t;
    int texID0;
    int texID1;
    int fifth;
};
static Pkt g_pkt[16];
static void f_txmAddTransPacket(void* win, tx::TxdTex* t, int texID0,
                                int texID1, int fifth) {
    if (g_pktN < 16) g_pkt[g_pktN] = Pkt{win, t, texID0, texID1, fifth};
    ++g_pktN;
}

static int g_flushN = 0;
static void* g_flushWin = nullptr;
static void f_winAddTexFlushF(void* win) {
    ++g_flushN;
    g_flushWin = win;
}

static void bindAll() {
    tx::bindGetDefault2DWin(f_getDefault2DWin);
    tx::bindTxdTxmAddTransPacket(f_txmAddTransPacket);
    tx::bindTxdWinAddTexFlushF(f_winAddTexFlushF);
}

static int16_t mkID(int v) {
    // Store a bit pattern that is the two's-complement int16 of v.
    int16_t r;
    uint16_t u = static_cast<uint16_t>(v);
    std::memcpy(&r, &u, 2);
    return r;
}

static void reset(int packMode, uint32_t count, uint32_t entryCount) {
    for (int i = 0; i < 8; ++i) {
        g_tex[i].texID0 = mkID(1000 + i);
        g_tex[i].texID1 = mkID(-1000 - i);
        g_tex[i].state = 0;
        g_ptrArray[i] = &g_tex[i];
        g_headArray[i].texID0 = mkID(2000 + i);
        g_headArray[i].texID1 = mkID(-2000 - i);
        g_headArray[i].state = 0;
    }
    g_stream.w0 = 0;
    g_stream.count = count;
    g_dat.w0 = 0;
    g_dat.streamHandle.value = &g_stream;
    g_dat.headPtrArray.value = g_ptrArray;
    g_dat.headArray.value = g_headArray;
    g_dat.packMode = static_cast<uint32_t>(packMode);
    g_dat.entryCount = entryCount;
    g_winN = 0;
    g_pktN = 0;
    g_flushN = 0;
    g_flushWin = nullptr;
}

int main() {
    bindAll();

    // ── Case 1: packMode != 1 — the early return (no flush!) ──────────────
    reset(2, 3, 3);
    impl_mapTxmDat(&g_dat);
    CHECK(g_winN == 0, "packMode!=1: no getDefault2DWin calls");
    CHECK(g_pktN == 0, "packMode!=1: no TxmAddTransPacket calls");
    CHECK(g_flushN == 0, "packMode!=1: NO WinAddTexFlushF (gate is outer)");

    // ── Case 2: packMode = 1, count = 0 — clear to the flush only ─────────
    reset(1, 0, 3);
    impl_mapTxmDat(&g_dat);
    CHECK(g_pktN == 0, "count=0: no per-iteration work");
    CHECK(g_winN == 1, "count=0: exactly one getDefault2DWin (the flush)");
    CHECK(g_flushN == 1, "count=0: exactly one flush");
    CHECK(g_flushWin == reinterpret_cast<void*>(KWIN_BASE),
          "count=0: the flush window is the sole getDefault2DWin value");

    // ── Case 3: packMode = 1, count = 3, entryCount = 5 — the normal run ──
    reset(1, 3, 5);
    impl_mapTxmDat(&g_dat);
    CHECK(g_pktN == 3, "count=3: three packets");
    for (int i = 0; i < 3; ++i) {
        CHECK(g_pkt[i].t == &g_tex[i],
              "packMode=1: t = headPtrArray[i] (the exact element)");
        CHECK(g_pkt[i].texID0 == 1000 + i, "texID0 sign-extended (positive)");
        CHECK(g_pkt[i].texID1 == -1000 - i, "texID1 sign-extended (negative)");
        CHECK(g_pkt[i].fifth == 0, "the constant 5th arg is 0");
        CHECK(g_pkt[i].win == reinterpret_cast<void*>(KWIN_BASE + i),
              "per-iteration getDefault2DWin value");
    }
    CHECK(g_flushN == 1, "exactly one flush after the loop");
    CHECK(g_flushWin == reinterpret_cast<void*>(KWIN_BASE + 3),
          "flush window = the 4th (post-loop) getDefault2DWin value");

    // ── Case 4: packMode = 0 at entry — the OUTER gate (early return) ────
    // The headArray path is NOT reachable at packMode 0: the entry gate
    // (cmp r3, #1) returns before any stream read. See case 8 for the
    // mid-loop flip that actually reaches the headArray path.
    reset(0, 2, 2);
    impl_mapTxmDat(&g_dat);
    CHECK(g_winN == 0, "packMode=0 at entry: no getDefault2DWin calls");
    CHECK(g_pktN == 0, "packMode=0 at entry: no packets");
    CHECK(g_flushN == 0, "packMode=0 at entry: NO flush (the gate is outer)");

    // ── Case 5: count > entryCount — the NULL-t iterations ────────────────
    reset(1, 4, 2);
    impl_mapTxmDat(&g_dat);
    CHECK(g_pktN == 4, "count>entryCount: the loop runs count times");
    CHECK(g_pkt[0].t == &g_tex[0], "i=0: the texture");
    CHECK(g_pkt[1].t == &g_tex[1], "i=1: the texture");
    CHECK(g_pkt[2].t == nullptr, "i=2: t is NULL (entryCount <= i)");
    CHECK(g_pkt[2].texID0 == 0 && g_pkt[2].texID1 == 0,
          "i=2: the NULL-t hardening (0/0; the original would fault)");
    CHECK(g_pkt[3].t == nullptr, "i=3: t is NULL");
    CHECK(g_flushN == 1, "the flush still runs");

    // ── Case 6: the entryCount RE-READ (mutated mid-loop) ─────────────────
    reset(1, 5, 5);
    // The fixture callback below mutates g_dat.entryCount after the first
    // packet; wire a recording callback that does exactly that.
    static int mutateEntry = 0;
    auto f_mutate = [](void* win, tx::TxdTex* t, int, int, int) {
        (void)win; (void)t;
        if (mutateEntry == 0) {
            mutateEntry = 1;
            g_dat.entryCount = 1;  // from the next pass on: only i=0 has a tex
        }
    };
    tx::bindTxdTxmAddTransPacket(f_mutate);
    mutateEntry = 0;
    g_winN = 0;
    impl_mapTxmDat(&g_dat);
    tx::bindTxdTxmAddTransPacket(f_txmAddTransPacket);
    CHECK(g_winN == 5 + 1, "entryCount reload: 5 packets + 1 flush window");
    CHECK(g_flushN == 1, "entryCount reload: the flush");

    // ── Case 7: the stream-count RE-READ (mutated mid-loop) ───────────────
    reset(1, 3, 5);
    static int mutateCount = 0;
    auto f_mutateCount = [](void* win, tx::TxdTex* t, int, int, int) {
        (void)win; (void)t;
        if (mutateCount == 0) {
            mutateCount = 1;
            g_stream.count = 1;  // the loop exits after the first pass
        }
    };
    tx::bindTxdTxmAddTransPacket(f_mutateCount);
    mutateCount = 0;
    g_winN = 0;
    impl_mapTxmDat(&g_dat);
    tx::bindTxdTxmAddTransPacket(f_txmAddTransPacket);
    CHECK(g_winN == 1 + 1,
          "count reload: one packet, then the re-read count (1) ends the loop");
    CHECK(g_flushN == 1, "count reload: the flush");

    // ── Case 8: the packMode RE-READ (flipped 1 → 0 mid-loop) ────────────
    // The inner `cmp #1; itete` re-reads packMode every pass; only a flip
    // from 1 (the entry gate) to non-1 mid-loop reaches the 0x10-strided
    // headArray path. The recording callback does both.
    reset(1, 2, 2);
    static int g_modeFlip = 0;
    static Pkt g_modePkt[4];
    static int g_modePktN = 0;
    auto f_mutateMode = [](void* win, tx::TxdTex* t, int texID0,
                           int texID1, int fifth) {
        if (g_modePktN < 4)
            g_modePkt[g_modePktN++] = Pkt{win, t, texID0, texID1, fifth};
        if (g_modeFlip == 0) {
            g_modeFlip = 1;
            g_dat.packMode = 0;  // the next pass takes the headArray path
        }
    };
    tx::bindTxdTxmAddTransPacket(f_mutateMode);
    g_modeFlip = 0;
    g_modePktN = 0;
    g_winN = 0;
    impl_mapTxmDat(&g_dat);
    tx::bindTxdTxmAddTransPacket(f_txmAddTransPacket);
    CHECK(g_modePktN == 2, "packMode reload: two packets");
    CHECK(g_modePkt[0].t == &g_tex[0],
          "pass 0: the ptr-array path (packMode still 1)");
    CHECK(g_modePkt[0].texID0 == 1000 && g_modePkt[0].texID1 == -1000,
          "pass 0: the ptr-array texIDs");
    CHECK(g_modePkt[1].t == &g_headArray[1],
          "pass 1: the headArray path (headArray + 1*0x10)");
    CHECK(g_modePkt[1].texID0 == 2001, "headArray texID0");
    CHECK(g_modePkt[1].texID1 == -2001, "headArray texID1 (negative)");
    CHECK(g_winN == 2 + 1, "packMode reload: two packets + flush window");
    CHECK(g_flushN == 1, "packMode reload: the flush");

    // ── Case 9: null parameter — hardening, no fault ──────────────────────
    reset(1, 3, 3);
    g_winN = 0;
    g_flushN = 0;
    impl_mapTxmDat(nullptr);
    CHECK(g_winN == 0, "null param: no calls");
    CHECK(g_flushN == 0, "null param: no flush");

    // ── Case 10: null streamHandle — the hardening (count 0 → flush only) ─
    reset(1, 3, 3);
    g_dat.streamHandle.value = nullptr;
    g_winN = 0;
    g_flushN = 0;
    g_pktN = 0;
    impl_mapTxmDat(&g_dat);
    CHECK(g_pktN == 0, "null stream: no packets");
    CHECK(g_flushN == 1, "null stream: the flush still runs (count 0 path)");

    if (failures == 0) std::printf("map_txm_dat_test: all PASS\n");
    return failures;
}
