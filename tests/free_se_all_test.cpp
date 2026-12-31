// Locks the freeSeAll (0x20d505) port against the disassembly.
//
// freeSeAll is the full SE (sound-event) slot release (52 instructions,
// 0x20d504-0x20d59b, no parameter). It walks the 8 SE slots; for each ACTIVE
// slot (freeA != 0) it keys off the voices bound to it (sechan[v] == slotIndex),
// frees one data buffer (freeA when flag2 == 0, else freeB — and only when
// flag1 != 0xFFFFFFFF), then resets flag1/field3 to 0xFFFFFFFF and
// freeB/freeA/other to 0. Unconditionally per slot (when ptr != 0) it frees the
// main pointer and resets the 3 words before it to 0xFFFFFFFF.
//
// TWO STRIDES (verified against the ADVANCE block `r7 += 0x10; r9 += 0x1c;
// r11 += 0x1c`): the ptr lives at the slot base (stride 0x10, register r7);
// the Part A fields (freeA/flag1/flag2/field3/other/freeB) advance at stride
// 0x1c (registers r9 = base-0x19c+i*0x1c, r11 = base-0x194+i*0x1c). Deriving
// the Part A fields from the 0x10 slot stride (the naive reading) would make
// adjacent slots' fields overlap — the 0x1c stride is what keeps them apart.
//
// The XfreeN / SeManVoiceKeyOff fixtures RECORD ONLY (the real XfreeN frees +
// nulls the slot; the real SeManVoiceKeyOff keys off the sound voice).
// Leaving the fields untouched is deliberate: the impl's own stores are the
// only writes in the run, so the end state is proof of the impl's stores, not
// of the seams' side effects.
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "graphics/free_se_all.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

// ── Operation logs ───────────────────────────────────────────────────────────
static int    g_keyoffLog[64];
static int    g_keyoffN = 0;
static void** g_freeSlot[16];
static int    g_freeN = 0;

// SeManVoiceKeyOff @ 0x20ccb8 — RECORD ONLY.
static void f_keyoff(int32_t v) {
    if (g_keyoffN < 64)
        g_keyoffLog[g_keyoffN] = v;
    ++g_keyoffN;
}
// XfreeN @ 0x1ad340 — RECORD ONLY (the real one frees + nulls the slot).
static void f_xfreeN(void** p) {
    if (g_freeN < 16)
        g_freeSlot[g_freeN] = p;
    ++g_freeN;
}

// ── Fixture buffer (the SE region) ───────────────────────────────────────────
// base = g_se + 0x200 (the loaded base 0x6ec0a4). The lowest field accessed is
// slot0's flag1 (base - 0x1ac = g_se + 0x54); the highest is slot7's ptr
// (base + 0x70 = g_se + 0x270). sechan is at base - 0xcc = g_se + 0x134 (24
// entries, stride 8).
static uint8_t  g_se[0x400];
static uint8_t* base() { return g_se + 0x200; }
// Part A fields (stride 0x1c); `off` is relative to a11 = base - 0x194 + i*0x1c.
static int32_t& fldA(int slot, int off) {
    return *reinterpret_cast<int32_t*>(base() + slot * 0x1c - 0x194 + off);
}
static uint32_t ufldA(int slot, int off) {
    return *reinterpret_cast<uint32_t*>(base() + slot * 0x1c - 0x194 + off);
}
// Part B / ptr fields (stride 0x10); `off` is relative to slotB = base + i*0x10.
static int32_t& fldB(int slot, int off) {
    return *reinterpret_cast<int32_t*>(base() + slot * 0x10 + off);
}
static uint32_t ufldB(int slot, int off) {
    return *reinterpret_cast<uint32_t*>(base() + slot * 0x10 + off);
}
// sechan[v] = the SE slot index bound to voice v (fixed base, stride 8).
static int32_t& chan(int v) {
    return *reinterpret_cast<int32_t*>(base() - 0xcc + v * 8);
}
// The exact XfreeN slot addresses the impl passes (r9 / r11 / r7).
static void** freeAAddr(int slot) {
    return reinterpret_cast<void**>(base() + slot * 0x1c - 0x19c);  // r9
}
static void** freeBAddr(int slot) {
    return reinterpret_cast<void**>(base() + slot * 0x1c - 0x194);  // r11
}
static void** ptrAddr(int slot) {
    return reinterpret_cast<void**>(base() + slot * 0x10);          // r7
}

static void resetSE() {
    std::memset(g_se, 0, sizeof(g_se));
    for (int v = 0; v < 0x18; v++)
        chan(v) = -1;  // no voice bound
    g_keyoffN = 0;
    g_freeN = 0;
}

int main() {
    namespace d = free_se_all_detail;
    d::bindSeManVoiceKeyOff(f_keyoff);
    d::bindXfreeN(f_xfreeN);
    d::p_seBase = base();

    // ── Phase 1: slot 0 fully active (flag2==0 -> free freeA; voice 5 bound;
    //    ptr live). The full Part A + Part B sequence in the original's order.
    resetSE();
    fldA(0, -0x8) = 0x1234;  // freeA (the active gate)
    fldA(0, -0x4) = 0x5678;  // other
    fldA(0, 0) = 0x9abc;     // freeB
    fldA(0, -0x18) = 0;      // flag1 (!= 0xFFFFFFFF -> buffer free runs)
    fldA(0, -0x14) = 0;      // flag2 (== 0 -> free freeA, not freeB)
    fldA(0, -0x10) = 0x77;   // field3
    fldB(0, 0) = 0xdead;     // ptr (live -> Part B)
    fldB(0, -0xc) = 0x1111;
    fldB(0, -0x8) = 0x2222;
    fldB(0, -0x4) = 0x3333;
    chan(5) = 0;             // voice 5 bound to slot 0
    impl_freeSeAll();

    CHECK(g_keyoffN == 1, "phase1: exactly 1 keyoff");
    CHECK(g_keyoffLog[0] == 5, "phase1: voice 5 keyed off (sechan[5]==0)");
    CHECK(g_freeN == 2, "phase1: 2 XfreeN calls (freeA slot, then ptr slot)");
    CHECK(g_freeSlot[0] == freeAAddr(0), "phase1: XfreeN #1 = freeA slot (r9)");
    CHECK(g_freeSlot[1] == ptrAddr(0), "phase1: XfreeN #2 = ptr slot (r7)");
    // The 5 Part A stores (0x20d556-0x20d566), in the original's order:
    CHECK(ufldA(0, -0x18) == 0xFFFFFFFFu, "phase1: flag1 -> 0xFFFFFFFF");
    CHECK(ufldA(0, -0x10) == 0xFFFFFFFFu, "phase1: field3 -> 0xFFFFFFFF");
    CHECK(ufldA(0, 0) == 0, "phase1: freeB -> 0");
    CHECK(ufldA(0, -0x8) == 0, "phase1: freeA -> 0");
    CHECK(ufldA(0, -0x4) == 0, "phase1: other -> 0");
    // The 3 Part B stores (0x20d574-0x20d57c):
    CHECK(ufldB(0, -0xc) == 0xFFFFFFFFu, "phase1: slot-0xc -> 0xFFFFFFFF");
    CHECK(ufldB(0, -0x8) == 0xFFFFFFFFu, "phase1: slot-0x8 -> 0xFFFFFFFF");
    CHECK(ufldB(0, -0x4) == 0xFFFFFFFFu, "phase1: slot-0x4 -> 0xFFFFFFFF");
    // Slots 1 and 7 were inactive (freeA==0, ptr==0) -> untouched.
    CHECK(ufldA(1, -0x8) == 0, "phase1: slot1 freeA untouched (==0)");
    CHECK(ufldB(7, 0) == 0, "phase1: slot7 ptr untouched (==0)");

    // ── Phase 2: slot 1 active with flag2 != 0 -> free freeB (not freeA) ───
    resetSE();
    fldA(1, -0x8) = 0x1234;  // freeA (the active gate)
    fldA(1, -0x18) = 0;      // flag1 (buffer free runs)
    fldA(1, -0x14) = 1;      // flag2 (== 1 -> free freeB)
    fldA(1, 0) = 0xbeef;     // freeB (the buffer freed)
    impl_freeSeAll();
    CHECK(g_keyoffN == 0, "phase2: no keyoff (no voice bound to slot 1)");
    CHECK(g_freeN == 1, "phase2: 1 XfreeN call (freeB slot only)");
    CHECK(g_freeSlot[0] == freeBAddr(1), "phase2: XfreeN = freeB slot (r11)");
    CHECK(ufldA(1, 0) == 0, "phase2: freeB -> 0");
    CHECK(ufldA(1, -0x8) == 0, "phase2: freeA -> 0 (the 5 Part A stores)");
    CHECK(ufldA(1, -0x18) == 0xFFFFFFFFu, "phase2: flag1 -> 0xFFFFFFFF");

    // ── Phase 3: slot 2 active with flag1 == 0xFFFFFFFF -> NO buffer free ──
    // (the 5 Part A stores still run; only the XfreeN is skipped)
    resetSE();
    fldA(2, -0x8) = 0x1234;  // freeA (the active gate)
    fldA(2, -0x18) = 0xFFFFFFFF;  // flag1 (== 0xFFFFFFFF -> skip buffer free)
    fldB(2, 0) = 0xcafe;     // ptr (live -> Part B still runs)
    impl_freeSeAll();
    CHECK(g_keyoffN == 0, "phase3: no keyoff");
    CHECK(g_freeN == 1, "phase3: 1 XfreeN call (ptr slot only; buffer free skipped)");
    CHECK(g_freeSlot[0] == ptrAddr(2), "phase3: XfreeN = ptr slot (r7)");
    CHECK(ufldA(2, -0x8) == 0, "phase3: freeA -> 0 (the 5 Part A stores run)");
    CHECK(ufldA(2, -0x4) == 0, "phase3: other -> 0");
    CHECK(ufldB(2, -0x4) == 0xFFFFFFFFu, "phase3: slot-0x4 -> 0xFFFFFFFF (Part B)");

    // ── Phase 4: slot 3 active with a voice bound -> keyoff fires ──────────
    resetSE();
    fldA(3, -0x8) = 0x1234;  // freeA (the active gate)
    fldA(3, -0x18) = 0;      // flag1 (buffer free runs)
    fldA(3, -0x14) = 0;      // flag2 (== 0 -> free freeA)
    chan(0) = 3;             // voice 0 bound to slot 3
    chan(11) = 3;            // voice 11 also bound to slot 3
    impl_freeSeAll();
    CHECK(g_keyoffN == 2, "phase4: 2 keyoffs (voices 0 and 11 bound to slot 3)");
    CHECK(g_keyoffLog[0] == 0, "phase4: voice 0 keyed off");
    CHECK(g_keyoffLog[1] == 11, "phase4: voice 11 keyed off (in v order)");
    CHECK(g_freeN == 1, "phase4: 1 XfreeN (freeA slot; ptr==0 so no Part B)");
    CHECK(g_freeSlot[0] == freeAAddr(3), "phase4: XfreeN = freeA slot (r9)");

    // ── Phase 5 (negative): all slots inactive -> nothing happens ──────────
    resetSE();
    impl_freeSeAll();
    CHECK(g_keyoffN == 0, "phase5: no keyoff (all inactive)");
    CHECK(g_freeN == 0, "phase5: no XfreeN (all inactive)");

    if (failures == 0)
        std::printf("free_se_all: all checks passed\n");
    return failures ? 1 : 0;
}
