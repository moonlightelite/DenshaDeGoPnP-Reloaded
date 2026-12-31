// Locks the PosToMapArea (0x209601) port against the disassembly.
//
// PosToMapArea is the map-area lookup. For a position `pos` (float, s0) it
// computes intVal = (int32)(pos * 0.8)  [the *0.8 literal at 0x20964c is
// 0x3F4CCCCD = 0.8f; the conversion is vcvt.s32.f32 = truncation toward zero],
// reads the record-table pointer from the _MapHead global (0x6e6cec), and
// walks the fixed 0x10-byte records. The disassembly (28 instructions,
// 0x209600-0x20964c) fixes the exact op sequence and the RETURN:
//
//   r0 = index, returned via `bx lr` (0x20964a). The decompiler wrongly
//   reports the function as `void` and drops the result; the disassembly and
//   the callers (MapSet stores r0 to 0x6f0430 right after the call) prove it
//   returns the found record INDEX.
//
// Per-record comparisons (records sorted ascending; midpoint=(upper+lower)/2
// so upper < midpoint < lower; terminator = upper < 0):
//   FOUND    : record[i].upper < intVal < record[i].midpoint  -> return i
//   ADVANCE  : intVal <= record[i].upper  ||  intVal >= record[i].midpoint
//   TERMINATE: next record's upper < 0  -> return (last valid index)
//   EARLY    : record[0].upper < 0  -> return -1
//
// Out-of-range fallback (both directions) walks to the terminator and returns
// the LAST valid index, not 0.
//
// The fixture table (each midpoint = (upper+lower)/2, ascending):
//   R[0]: upper=10  lower=30  midpoint=20   area (10,20)
//   R[1]: upper=20  lower=40  midpoint=30   area (20,30)   <- the "middle"
//   R[2]: upper=30  lower=50  midpoint=40   area (30,40)
//   R[3]: upper=-1  lower=0   midpoint=0    TERMINATOR
// so the last valid index is 2.
#include <cstdint>
#include <cstdio>

#include "graphics/pos_to_map_area.h"
using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg)                                                     \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
      ++failures;                                                            \
    }                                                                        \
  } while (0)

namespace pm = dgf::postomaparea_detail;
using pm::MapRecord;

// ── Fixtures (bound to the p_mapHead seam) ──────────────────────────────────
// Main table: 3 valid records (ascending) + a negative terminator.
static const MapRecord g_table[4] = {
    {10, 30, 20, 0},   // R[0] area (10,20)
    {20, 40, 30, 0},   // R[1] area (20,30)
    {30, 50, 40, 0},   // R[2] area (30,40)
    {-1,  0,  0, 0},   // R[3] terminator (upper < 0)
};
// Table whose FIRST record is already a terminator -> the early-exit path.
static const MapRecord g_termTable[2] = {
    {-1, 0, 0, 0},   // R[0] terminator
    {10, 30, 20, 0}, // R[1] (never reached)
};

// The value the _MapHead global (0x6e6cec) holds: a pointer to the table.
static const MapRecord* g_mapHead = g_table;

int main() {
    // Bind the seam: _MapHead (0x6e6cec) -> g_mapHead (the table pointer).
    pm::p_mapHead = &g_mapHead;

    // ── 1. BEFORE the first record ──────────────────────────────────────────
    // intVal=5 < R[0].upper(10): every record takes the `intVal <= upper`
    // advance branch (00209630 ble); the walk reaches the terminator R[3] and
    // backs off (00209644 subs r0,#1) -> last valid index 2.
    {
        CHECK(impl_PosToMapArea(6.25f) == 2, "before-first (5) -> last idx 2");
    }

    // ── 2. INSIDE a middle record ───────────────────────────────────────────
    // intVal=25 in R[1].area (20,30): R[0] advances (25 >= R[0].midpoint 30?
    // no, 25 < 30 -> wait, 25 > R[0].upper 10 and 25 >= R[0].midpoint 20 ->
    // advance); at R[1]: 25 > upper 20 and 25 < midpoint 30 -> FOUND, return 1.
    {
        CHECK(impl_PosToMapArea(31.25f) == 1, "inside-middle (25) -> idx 1");
    }

    // ── 3. AFTER the last record ────────────────────────────────────────────
    // intVal=45 > R[2].midpoint(40): every record takes the `intVal >=
    // midpoint` advance branch (00209636 blt not taken); the walk reaches the
    // terminator and backs off -> last valid index 2.
    {
        CHECK(impl_PosToMapArea(56.25f) == 2, "after-last (45) -> last idx 2");
    }

    // ── 4. PAST a terminating negative boundary ─────────────────────────────
    // Same terminator mechanism as (3) but stated explicitly: the walk advances
    // past R[2] because 45 >= R[2].midpoint, then reads R[3].upper = -1 < 0
    // (00209640 cmp / 00209642 bge not taken) and returns R[3].index-1 = 2.
    // And the EARLY path: when the FIRST record is the terminator the function
    // returns -1 before walking (0020961c it lt / 00209622 blt).
    {
        CHECK(impl_PosToMapArea(56.25f) == 2, "past-terminator (45) -> idx 2");
        g_mapHead = g_termTable;
        CHECK(impl_PosToMapArea(6.25f) == -1, "first-is-terminator -> -1");
        g_mapHead = g_table;
    }

    // ── Exact boundary comparisons (strictness locked) ──────────────────────
    // intVal == R[0].upper (10): `intVal > upper` is false (ble taken) so R[0]
    // is NOT the found record; the walk goes on to the terminator -> 2.
    {
        CHECK(impl_PosToMapArea(12.5f) == 2, "intVal==R0.upper(10) -> not found, 2");
    }
    // intVal == R[0].midpoint == R[1].upper (20): `intVal < midpoint` false for
    // R[0] (blt not taken) AND `intVal > upper` false for R[1] (ble taken) ->
    // neither record owns the shared boundary; walk to terminator -> 2.
    {
        CHECK(impl_PosToMapArea(25.0f) == 2, "intVal==R0.midpoint/R1.upper(20) -> 2");
    }
    // intVal == R[2].midpoint (40), the last record's upper bound: `intVal <
    // midpoint` false -> advance to terminator -> 2 (not found in R[2]).
    {
        CHECK(impl_PosToMapArea(50.0f) == 2, "intVal==R2.midpoint(40) -> 2");
    }

    // ── Inside the first and last records (found at each index) ─────────────
    {
        CHECK(impl_PosToMapArea(18.75f) == 0, "inside-first (15 in 10,20) -> 0");
        CHECK(impl_PosToMapArea(43.75f) == 2, "inside-last (35 in 30,40) -> 2");
    }

    // ── int32 truncation (vcvt.s32.f32), not rounding ───────────────────────
    // pos=25.625 -> 25.625*0.8 = 20.5 (single precision). Truncation gives
    // intVal=20 -> 2 (per the R0.midpoint/R1.upper case above). Naive
    // round-half-up would give 21 -> 1, so this distinguishes the conversion.
    {
        CHECK(impl_PosToMapArea(25.625f) == 2, "trunc 20.5 -> 20 -> 2");
    }

    // ── Negative position ───────────────────────────────────────────────────
    // pos=-12.5 -> intVal=(int)(-10.0) = -10 < every upper: advance at every
    // record to the terminator -> last valid index 2.
    {
        CHECK(impl_PosToMapArea(-12.5f) == 2, "negative (-10) -> last idx 2");
    }

    // ── Host-safety guards (unbound / null table) ───────────────────────────
    {
        pm::p_mapHead = nullptr;
        CHECK(impl_PosToMapArea(6.25f) == -1, "unbound seam -> -1");
        pm::p_mapHead = &g_mapHead;
        const MapRecord* nullTable = nullptr;
        g_mapHead = nullTable;
        CHECK(impl_PosToMapArea(6.25f) == -1, "null table -> -1");
        g_mapHead = g_table;
    }

    if (failures == 0)
        std::printf("pos_to_map_area: all checks passed\n");
    return failures ? 1 : 0;
}
