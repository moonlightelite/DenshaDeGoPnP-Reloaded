// src/graphics/pos_to_map_area.h — the byte-exact port of PosToMapArea
// (0x209601), the map-area lookup: given a position (a float in s0), it
// computes intVal = (int32)(pos * 0.8) and walks the fixed 0x10-byte map
// record table to find the record whose area contains intVal.
//
// Source of truth: Ghidra program `dgf` — PosToMapArea @ 0x209601 (Thumb; the
// disassembly lists the entry at 0x209600, 28 instructions, body to 0x20964c).
// Raw disassembly (GROUND TRUTH), verified instruction-by-instruction:
//
//   00209600: movw r3, #0x6cec   ┐
//   00209604: push {r4}          │
//   00209606: movt r3, #0x6e     │ r3 = 0x6e6cec  (the _MapHead global)
//   0020960a: vldr.32 s15,[pc,#0x40]  s15 = 0.8f (literal @ 0x20964c:
//                                │        cd cc 4c 3f = 0x3F4CCCCD = 0.8f)
//   0020960e: ldr r4, [r3,#0x0]   r4 = *_MapHead  (the record-table pointer)
//   00209610: vmul.f32 s0, s0, s15  s0 = param_1 * 0.8
//   00209614: ldr r3, [r4,#0x0]   r3 = record[0].upper
//   00209616: cmp r3, #0x0
//   00209618: vcvt.s32.f32 s0, s0  s0 = (int32)(param_1 * 0.8)  [toward 0]
//   0020961c: it lt
//   0020961e: mov.lt.w r0, #0xffffffff  if (record[0].upper < 0) r0 = -1
//   00209622: blt 0x00209646      if (record[0].upper < 0) EXIT  (return -1)
//   00209624: vmov r1, s0         r1 = intVal
//   00209628: add.w r2, r4, #0x10 r2 = &record[1]
//   0020962c: movs r0, #0x0       r0 = idx = 0
//   0020962e: cmp r1, r3          intVal vs record[i].upper
//   00209630: ble 0x00209638      if (intVal <= upper) ADVANCE
//   00209632: ldr r3, [r4,#0x8]   r3 = record[i].midpoint
//   00209634: cmp r1, r3
//   00209636: blt 0x00209646      if (intVal < midpoint) EXIT  (return idx) [FOUND]
//   00209638: mov r4, r2          next record becomes current
//   0020963a: ldr.w r3, [r2],#0x10 r3 = record[i+1].upper; r2 = &record[i+2]
//   0020963e: adds r0, #0x1       idx++
//   00209640: cmp r3, #0x0
//   00209642: bge 0x0020962e      if (record[i+1].upper >= 0) LOOP
//   00209644: subs r0, #0x1       idx--  (back off to the last valid record)
//   00209646: pop.w r4
//   0020964a: bx lr               RETURN r0   (the found record INDEX)
//
// ── RETURN-TYPE FINDING (the decompiler is wrong here) ─────────────────────
// The decompiler reports `void PosToMapArea(float)` and discards the walk
// result. That is incorrect. The disassembly proves the function RETURNS the
// found record INDEX in r0: r0 is initialised to 0 (0020962c), incremented on
// every advance (0020963e), decremented when the walk reaches a record whose
// .upper < 0 (00209644), and set to -1 in the "first record is already a
// terminator" early-exit (0020961e). The function ends with `bx lr`
// (0020964a) with r0 holding the index. All three callers consume r0: MapSet
// (0x1ed966 / 0x1edaaa / 0x1eda08) stores it to global 0x6f0430 immediately
// after the call (`str r0, [r3]` @ 0x1ed974). So impl_PosToMapArea RETURNS
// the index as int32_t.
//
// ── _MapHead and the record table (32-bit ARM, verified) ────────────────────
//   0x6e6cec  _MapHead  u32 — holds a POINTER P to the record table.
//     The function reads P = *_MapHead (ldr r4,[r3,#0]) and walks records
//     starting at P. (One level of indirection; the decompiler muddles this by
//     treating _MapHead as the table itself. setMapData @ 0x1ed7e8 confirms
//     the same shape: it loads _MapHead as a base and indexes [base + i*0x10].)
//
//   Record layout (fixed 0x10 bytes = 4 int32; per setMapData's field map):
//     +0x00  upper    — used in EVERY comparison here; < 0 marks the
//                       TERMINATOR record (first record's upper < 0 => -1).
//     +0x04  lower    — NOT read by PosToMapArea (setMapData uses it only to
//                       derive midpoint: midpoint = (upper + lower) / 2).
//     +0x08  midpoint — the upper bound of the record's "area".
//     +0x0c  (pad)    — NOT read by PosToMapArea (no +0x0c load exists).
//   The walk advances 0x10 bytes (one record) per step. Because
//   midpoint = (upper + lower) / 2, every real record has upper < midpoint <
//   lower, so the found interval (upper, midpoint) is non-empty, and the
//   records are sorted ascending so larger intVal walks to higher indices.
//
// ── The contract (byte-exact, from the disassembly) ─────────────────────────
//   intVal = (int32)(param_1 * 0.8f)   // truncation toward zero (vcvt.s32)
//   P = *_MapHead
//   if (P[0].upper < 0)  return -1;    // first record is a terminator
//   i = 0
//   for each record i (while P[i].upper >= 0):
//     if (intVal > P[i].upper  &&  intVal < P[i].midpoint)
//         return i;                    // FOUND: record i's area holds intVal
//     // else (intVal <= P[i].upper  ||  intVal >= P[i].midpoint): advance
//   // the walk ends when the next record's upper < 0 (the terminator):
//   return (index of the last record with upper >= 0);
//
//   Note the OUT-OF-RANGE fallback: a position below the first record's upper
//   (intVal <= P[0].upper) OR above the last record's midpoint
//   (intVal >= P[last].midpoint) both walk to the terminator and return the
//   LAST valid index (not 0). This is the original's behaviour and is locked
//   by the test.
//
// ── Porting conventions (matching object_exec.h / map_free.h) ───────────────
//  * 32-bit ARM original; the 32-bit addresses above are the audit trail. The
//    record struct below is the 64-bit reimplementation; the 32-bit field
//    offsets are kept in comments. The port accesses struct MEMBERS (never
//    raw 32-bit offsets).
//  * What is preserved byte-exactly is the BEHAVIOUR (control flow + the
//    exact sequence of operations and their arguments), including the float
//    multiply (pos * 0.8f) and the int32 truncation (vcvt.s32.f32). The
//    comparison order is preserved: the `intVal > upper` test short-circuits
//    the `intVal < midpoint` test, exactly as the `ble`/`blt` sequence does.
//  * The _MapHead global is a SEAM: a bindable slot pointer the host binds to
//    its real mirror and the byte-exact test binds to a fixture. An unbound
//    seam / null table returns -1 (a host-safety guard; the original always
//    has a valid, non-null table when called — a null P would crash it).
//
// ── UNBOUND in the host (not live yet) ──────────────────────────────────────
//  The stub in native_ports.h is replaced by a forwarder to impl_PosToMapArea
//  at integration; the seam is bound there (the session mirror of _MapHead).
//  Until then the byte-exact test (tests/pos_to_map_area_test.cpp) is the
//  only consumer; it supplies the record-table fixture.

#pragma once

#include <cstdint>

namespace dgf {

namespace postomaparea_detail {

// A fixed 0x10-byte map record (32-bit field offsets in the comments). Only
// .upper (+0x00) and .midpoint (+0x08) are read by PosToMapArea; .lower
// (+0x04) and the trailing word (+0x0c) are not.
struct MapRecord {
    int32_t upper;    // +0x00 — boundary used in all comparisons; <0 = terminator
    int32_t lower;    // +0x04 — not read by PosToMapArea
    int32_t midpoint; // +0x08 — upper bound of the record's area
    int32_t pad;      // +0x0c — not read by PosToMapArea
};

// _MapHead (32-bit global @ 0x6e6cec) holds a pointer to the record table.
// Seam: a pointer to the host mirror of that pointer. The impl reads
// `*p_mapHead` to obtain the table base (mirrors `ldr r4, [0x6e6cec, #0]`).
inline const MapRecord** p_mapHead = nullptr;   // 0x6e6cec
inline void bindMapHead(const MapRecord** h) { p_mapHead = h; }

}  // namespace postomaparea_detail

// ── PosToMapArea (0x209601) — the byte-exact port ──────────────────────────
// Returns the found record index (r0 in the original), or -1 when the first
// record is a terminator (or the table is unbound/null — host-safety guard).
inline int32_t impl_PosToMapArea(float pos) {
    namespace pm = postomaparea_detail;
    using pm::MapRecord;

    // 00209610 vmul.f32 s0,s0,s15 ; 00209618 vcvt.s32.f32 s0,s0 ;
    // 00209624 vmov r1,s0  ->  r1 = (int32)(pos * 0.8f)  [truncation toward 0]
    const int32_t intVal = static_cast<int32_t>(pos * 0.8f);

    // 0020960e ldr r4,[r3,#0] (r3 = 0x6e6cec) — read the table pointer.
    // Host-safety guard: an unbound seam / null table has no records to walk
    // (the original would null-deref; -1 = "no area" matches the terminator).
    if (!pm::p_mapHead) return -1;
    const MapRecord* table = *pm::p_mapHead;   // r4 = table base (record 0)
    if (!table) return -1;

    // 00209614 ldr r3,[r4,#0] ; 00209616 cmp r3,#0 ; 0020961c it lt ;
    // 0020961e mov.lt r0,#-1 ; 00209622 blt exit
    //   if (record[0].upper < 0) return -1;
    //   NOTE: the +0x00 word is NAMED `upper` here but is the record's LOWER
    //   rail boundary (0 at record 0, ascending, <0 at the terminator) — the
    //   same word map_data.h's MapHeadRecord calls lowerBound. It is the
    //   boundary the walk compares against (see the 0x20962e note below).
    if (table[0].upper < 0) return -1;

    // 0020962c movs r0,#0 — idx = 0; walk from record 0.
    int32_t idx = 0;
    while (true) {
        // 0020962e cmp r1,r3 ; 00209630 ble advance
        //   (intVal <= table[idx].upper) -> advance. r3 holds the +0x00 word
        //   (the record's lower rail boundary) on every loop entry, so the
        //   compare is against that boundary. The short-circuit `&&` mirrors
        //   the `ble` branch, which skips the midpoint load entirely when
        //   intVal <= that boundary.
        // 00209632 ldr r3,[r4,#0x8] ; 00209634 cmp r1,r3 ; 00209636 blt exit
        //   else if (intVal < table[idx].midpoint) return idx   [FOUND]
        if (intVal > table[idx].upper && intVal < table[idx].midpoint)
            return idx;
        // (intVal <= upper  ||  intVal >= midpoint) -> advance:
        // 00209638/0020963a/0020963e: move to the next record; idx++
        idx += 1;
        // 00209640 cmp r3,#0 ; 00209642 bge loop ; 00209644 subs r0,#1
        //   if (table[idx].upper < 0) return idx-1   [TERMINATOR: last valid]
        if (table[idx].upper < 0)
            return idx - 1;
        // else loop back at record idx
    }
}

}  // namespace dgf
