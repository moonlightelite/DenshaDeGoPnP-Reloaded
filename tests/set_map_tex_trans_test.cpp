// Locks the SetMapTexTrans (0x1ef30d) port against the disassembly
// (src/graphics/set_map_tex_trans.h carries the instruction-by-instruction
// audit trail).
//
// The contract (from the raw disassembly):
//   CLEAR pass (UNCONDITIONAL, 10 slots of 0xc bytes, 0x6dc9e8..0x6dca5f):
//     do { r0 = p; p += 0xc; cancelTxmTrans(r0); } while (p != base + 0x78);
//     — exactly 10 calls with the PRE-increment slot addresses
//       (base+0x0, base+0xc, ..., base+0x6c), in order. The sentinel
//       (&menuinfo at base+0x78) is compared, never passed.
//   RE-ARM pass (gated on GetStageTransTexNum() > 0, SIGNED — `ble` skips
//     negative too):
//     for (i = 0; i < count; i++) {
//       head = *(0x6f0568);                    // RE-READ every iteration
//       *(u32*)(base + i*0xc) =
//           entryTxmTransDAT(head, i);         // ONE word per slot
//     }
//     — the slot's other 8 bytes are never touched.
//
// How each part is observed:
//  * the clear pass: 10 cancelTxmTrans calls in address order, each with the
//    exact slot offset (0x0, 0xc, ..., 0x6c); the 11th address (0x78) never
//    appears;
//  * the signed gate: count <= 0 (zero AND negative) → zero entryTxmTransDAT
//    calls, but the clear pass still runs;
//  * the re-arm store: the exact returned u32 lands in slot i's first word
//    for i < count, and slots i >= count keep their clear-time values;
//  * the one-word store: the pre-loaded bytes +0x4..+0xb of every slot are
//    bit-identical after the run;
//  * the head RE-READ: the fixture flips the 0x6f0568 mirror mid-loop; the
//    per-call head argument must show the flip from the next iteration on;
//  * unbound table: no seam calls at all;
//  * unbound entry seam: the slot word is stored 0 (the seam-skip default).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/set_map_tex_trans.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Layout locks: the table constants must match the disassembly ──────────
namespace st = set_map_tex_trans_detail;
static_assert(st::kSlotCount == 10, "ten 12-byte slots");
static_assert(st::kSlotStride == 0xc, "0xc stride");
static_assert(st::kTableBytes == 0x78, "0x6dc9e8 + 0x78 == &menuinfo");

// ── Fixtures ──────────────────────────────────────────────────────────────
static uint8_t g_table[st::kTableBytes];
static void* g_headValue = reinterpret_cast<void*>(0x6f1111);  // 0x6f0568
static void* g_headSlotValue = g_headValue;  // the slot (bound by address)

// cancelTxmTrans recorder.
static int g_cancelN = 0;
static ptrdiff_t g_cancelOff[16];
static void f_cancelTxmTrans(void* p) {
    if (g_cancelN < 16) g_cancelOff[g_cancelN] = (uint8_t*)p - g_table;
    ++g_cancelN;
}

// GetStageTransTexNum: a fixture-controlled signed count.
static int32_t g_stageCount = 0;
static int32_t f_getStageTransTexNum() { return g_stageCount; }

// entryTxmTransDAT recorder: returns a distinct word per call; the FLIP
// scenario mutates the head mirror from inside.
static int g_entryN = 0;
static void* g_entryHead[16];
static int g_entryI[16];
static bool g_flipHeadOnFirstCall = false;
static uint32_t f_entryTxmTransDat(void* head, int i) {
    if (g_entryN < 16) {
        g_entryHead[g_entryN] = head;
        g_entryI[g_entryN] = i;
    }
    ++g_entryN;
    if (g_flipHeadOnFirstCall && g_entryN == 1)
        g_headSlotValue = reinterpret_cast<void*>(0x6f2222);  // flip mid-loop
    return 0xA0000000u + static_cast<uint32_t>(i);
}

static void reset(int32_t count) {
    // Each slot: w0 = 0x11000000 + i, bytes +0x4..+0xb = a distinct pattern.
    for (uint32_t i = 0; i < st::kSlotCount; ++i) {
        uint32_t w0 = 0x11000000u + static_cast<uint32_t>(i);
        std::memcpy(g_table + i * st::kSlotStride, &w0, 4);
        uint8_t pat[8];
        for (int b = 0; b < 8; ++b)
            pat[b] = static_cast<uint8_t>(0xC0 + i * 0x01 + b);
        std::memcpy(g_table + i * st::kSlotStride + 4, pat, 8);
    }
    g_cancelN = 0;
    g_entryN = 0;
    g_stageCount = count;
    g_flipHeadOnFirstCall = false;
    g_headSlotValue = g_headValue;
}

static void bindAll() {
    st::bindMapTexTransData(g_table);
    st::bindSectionTextureDatHead(&g_headSlotValue);
    st::bindCancelTxmTrans(f_cancelTxmTrans);
    st::bindGetStageTransTexNum(f_getStageTransTexNum);
    st::bindEntryTxmTransDat(f_entryTxmTransDat);
}
static uint32_t slotWord(int i) {
    return *reinterpret_cast<uint32_t*>(g_table + i * st::kSlotStride);
}

// Verify the clear pass ran exactly right: 10 calls, offsets 0,0xc,...,0x6c.
static void checkClearPass() {
    CHECK(g_cancelN == 10, "clear pass: exactly 10 cancelTxmTrans calls");
    for (int i = 0; i < 10 && i < 16; ++i)
        CHECK(g_cancelOff[i] == i * 0xc,
              "clear pass: slot address order (pre-increment offsets)");
}

// Verify the untouched tail bytes of every slot (+0x4..+0xb).
static void checkTailBytes() {
    for (uint32_t i = 0; i < st::kSlotCount; ++i) {
        uint8_t pat[8];
        for (int b = 0; b < 8; ++b)
            pat[b] = static_cast<uint8_t>(0xC0 + i * 0x01 + b);
        CHECK(std::memcmp(g_table + i * st::kSlotStride + 4, pat, 8) == 0,
              "slot tail bytes +0x4..+0xb untouched");
    }
}

int main() {
    bindAll();

    // ── Case 1: count = 3 — the normal re-arm ─────────────────────────────
    reset(3);
    impl_SetMapTexTrans();
    checkClearPass();
    CHECK(g_entryN == 3, "count=3: three entryTxmTransDAT calls");
    for (int i = 0; i < 3; ++i) {
        CHECK(g_entryI[i] == i, "re-arm: the i argument (0,1,2)");
        CHECK(g_entryHead[i] == g_headValue, "re-arm: head argument");
    }
    for (int i = 0; i < 3; ++i)
        CHECK(slotWord(i) == 0xA0000000u + static_cast<uint32_t>(i),
              "re-arm: the returned word stored in slot i");
    for (int i = 3; i < 10; ++i)
        CHECK(slotWord(i) == 0x11000000u + static_cast<uint32_t>(i),
              "slots i >= count keep their values");
    checkTailBytes();

    // ── Case 2: count = 0 — clear only ────────────────────────────────────
    reset(0);
    impl_SetMapTexTrans();
    checkClearPass();
    CHECK(g_entryN == 0, "count=0: no entryTxmTransDAT calls");
    for (int i = 0; i < 10; ++i)
        CHECK(slotWord(i) == 0x11000000u + static_cast<uint32_t>(i),
              "count=0: no slot word changed");
    checkTailBytes();

    // ── Case 3: count = -5 — the SIGNED gate skips negatives ──────────────
    reset(-5);
    impl_SetMapTexTrans();
    checkClearPass();
    CHECK(g_entryN == 0, "count<0: no entryTxmTransDAT calls (ble gate)");
    for (int i = 0; i < 10; ++i)
        CHECK(slotWord(i) == 0x11000000u + static_cast<uint32_t>(i),
              "count<0: no slot word changed");

    // ── Case 4: count = 10 — every slot re-armed ──────────────────────────
    reset(10);
    impl_SetMapTexTrans();
    checkClearPass();
    CHECK(g_entryN == 10, "count=10: ten entryTxmTransDAT calls");
    for (int i = 0; i < 10; ++i) {
        CHECK(g_entryI[i] == i, "count=10: the i argument");
        CHECK(slotWord(i) == 0xA0000000u + static_cast<uint32_t>(i),
              "count=10: slot i re-armed");
    }
    checkTailBytes();

    // ── Case 5: the head RE-READ (the ldr is inside the loop) ─────────────
    reset(3);
    g_flipHeadOnFirstCall = true;  // flip after the FIRST entry call
    impl_SetMapTexTrans();
    CHECK(g_entryHead[0] == reinterpret_cast<void*>(0x6f1111),
          "head reload: iteration 0 sees the pre-flip head");
    CHECK(g_entryHead[1] == reinterpret_cast<void*>(0x6f2222),
          "head reload: iteration 1 sees the flipped head");
    CHECK(g_entryHead[2] == reinterpret_cast<void*>(0x6f2222),
          "head reload: iteration 2 sees the flipped head");

    // ── Case 6: unbound entry seam — the stored word is the skip default ──
    reset(2);
    st::bindEntryTxmTransDat(nullptr);
    impl_SetMapTexTrans();
    checkClearPass();
    CHECK(slotWord(0) == 0, "unbound entry seam: slot 0 stored 0");
    CHECK(slotWord(1) == 0, "unbound entry seam: slot 1 stored 0");
    CHECK(slotWord(2) == 0x11000002u,
          "unbound entry seam: slot 2 (i >= count) untouched");
    st::bindEntryTxmTransDat(f_entryTxmTransDat);

    // ── Case 7: unbound table — nothing runs ──────────────────────────────
    reset(3);
    st::bindMapTexTransData(nullptr);
    impl_SetMapTexTrans();
    CHECK(g_cancelN == 0, "unbound table: no cancelTxmTrans calls");
    CHECK(g_entryN == 0, "unbound table: no entryTxmTransDAT calls");
    st::bindMapTexTransData(g_table);

    if (failures == 0) std::printf("set_map_tex_trans_test: all PASS\n");
    return failures;
}
