// src/graphics/map_cancel.h — the byte-exact port of Map_Cancel (0x1edc2d),
// the map/anim data cancellation driver: it selects the active (p==0) or the
// next (p!=0) pair of ReadMapData / ReadAnimData slots, cancels the queued
// file (CdCancelQueueFileByID) for whichever slot still holds a live data
// handle, and clears the two data IDs. When p==0 AND the anim slot was
// cancelled, the _MapAnimModDatTag flag is also cleared.
//
// Source of truth: Ghidra program `dgf` — Map_Cancel @ 0x1edc2d (Thumb; the
// disassembly lists the entry at 0x1edc2c, 30 instructions, body to 0x1edc72).
// Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   001edc2c: push {r3,r4,r5,lr}
//   001edc2e: mov r5, r0              r5 = p (the parameter)
//   001edc30: cbz r0, 0x001edc6e      if p == 0, goto LABEL_then
//   001edc32: ldr r1, [0x001edc74]  ┐ r1 = 0x6d8b10 = &ReadAnimData_Next
//   001edc34: adds r3, r1, #0x4     │ r3 = 0x6d8b14 = &ReadMapData_Next   (ELSE)
//   001edc36: ldr r2, [r3,#0x0]       r2 = *ReadMapDataP (via the selected ptr)
//   001edc38: movw r4, #0x8b00     ┐
//   001edc3c: movt r4, #0x6d        │ r4 = 0x6d8b00 (struct base)
//   001edc40: str r1, [r4,#0x18]    ReadAnimDataP (0x6d8b18) = r1
//   001edc42: str r3, [r4,#0x1c]    ReadMapDataP (0x6d8b1c) = r3
//   001edc44: cbz r2, 0x001edc50    if *ReadMapDataP == 0, goto skip_map
//   001edc46: mov r1, r3            r1 = ReadMapDataP (the selected slot addr)
//   001edc48: ldr r0, [r4,#0x20]    r0 = MapDataID (0x6d8b20)
//   001edc4a: bl 0x001acca8         CdCancelQueueFileByID(MapDataID, ReadMapDataP)
//   001edc4e: ldr r1, [r4,#0x18]   skip_map: r1 = ReadAnimDataP
//   001edc50: ldr r3, [r1,#0x0]     r3 = *ReadAnimDataP (the anim data handle)
//   001edc52: cbz r3, 0x001edc66    if *ReadAnimDataP == 0, goto clear_ids
//   001edc54: ldr r0, [r4,#0x24]    r0 = AnimDataID (0x6d8b24)
//   001edc56: bl 0x001acca8         CdCancelQueueFileByID(AnimDataID, ReadAnimDataP)
//   001edc5a: cbnz r5, 0x001edc66   if p != 0, goto clear_ids (skip the tag store)
//   001edc5c: movw r3, #0x510     ┐
//   001edc60: movt r3, #0x6f        │ r3 = 0x6f0510 = _MapAnimModDatTag
//   001edc64: str r5, [r3,#0x0]     _MapAnimModDatTag = r5 (== 0, since p==0 here)
//   001edc66: movs r3, #0x0       clear_ids:
//   001edc68: str r3, [r4,#0x20]    MapDataID = 0
//   001edc6a: str r3, [r4,#0x24]    AnimDataID = 0
//   001edc6c: pop {r3,r4,r5,pc}
//   001edc6e: ldr r1, [0x001edc78]  LABEL_then: r1 = 0x6d8b0c = &ReadAnimData
//   001edc70: subs r3, r1, #0x4     r3 = 0x6d8b08 = &ReadMapData
//   001edc72: b 0x001edc36          fall into the common path
//
// Literal pool (read from the .text tail): 0x1edc74 = 0x006d8b10
// (&ReadAnimData_Next); 0x1edc78 = 0x006d8b0c (&ReadAnimData).
//
// Decompiler output — the tail is merged into a comma-operator, which HIDES the
// true branch layout. The disassembly shows the real control flow: the
// _MapAnimModDatTag store (0x1edc64) is gated by BOTH *ReadAnimDataP != 0 (the
// cbz at 0x1edc52) AND p == 0 (the cbnz at 0x1edc5a). Faithful reconstruction:
//
//   void Map_Cancel(int p)
//   {
//     if (p == 0) {
//       ReadAnimDataP = &ReadAnimData;       // 0x6d8b0c
//       ReadMapDataP  = &ReadMapData;        // 0x6d8b08
//     } else {
//       ReadAnimDataP = &ReadAnimData_Next;  // 0x6d8b10
//       ReadMapDataP  = &ReadMapData_Next;   // 0x6d8b14
//     }
//     if (*ReadMapDataP != 0)
//       CdCancelQueueFileByID(MapDataID, ReadMapDataP);
//     if (*ReadAnimDataP != 0) {
//       CdCancelQueueFileByID(AnimDataID, ReadAnimDataP);
//       if (p == 0) _MapAnimModDatTag = 0;   // gated by BOTH checks
//     }
//     MapDataID  = 0;
//     AnimDataID = 0;
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   struct @ 0x6d8b00 (r4 base):
//     +0x08  0x6d8b08  ReadMapData         ptr  — the CURRENT map data handle
//     +0x0c  0x6d8b0c  ReadAnimData        ptr  — the CURRENT anim data handle
//     +0x10  0x6d8b10  ReadAnimData_Next   ptr  — the NEXT anim data handle
//     +0x14  0x6d8b14  ReadMapData_Next    ptr  — the NEXT map data handle
//     +0x18  0x6d8b18  ReadAnimDataP       ptr  — points at ReadAnimData or
//                                                 ReadAnimData_Next (active slot)
//     +0x1c  0x6d8b1c  ReadMapDataP        ptr  — points at ReadMapData or
//                                                 ReadMapData_Next (active slot)
//     +0x20  0x6d8b20  MapDataID           u32  — file ID of the current map data
//     +0x24  0x6d8b24  AnimDataID          u32  — file ID of the current anim data
//   0x6f0510  _MapAnimModDatTag            u32  — anim mod-dat tag flag
//
// The data handles (ReadMapData / ReadAnimData / *_Next) are 32-bit heap
// pointers in the original (CdCancelQueueFileByID XfreeN's one of them on the
// no-match path — see the callee notes below). In the 64-bit host they are
// host pointers (void*). The ReadMapDataP / ReadAnimDataP slots hold 32-bit
// ADDRESSES (0x6d8b08/0x6d8b0c or 0x6d8b10/0x6d8b14) in the original; in the
// host they hold host pointers to the mirror handle words. The port writes the
// host mirror address into the slot, dereferences *slot to read the data handle,
// and passes the slot address to CdCancelQueueFileByID (which nulls the handle
// on cancel).
//
// ── Callee side-effects (verified against the 0x1acca8 disassembly) ──────────
//   CdCancelQueueFileByID(uint file_id, void** out) @ 0x1acca8 (100 instrs):
//   walks _FileQueueTable (base 0x6ce5c0; _FileQueueNumber at +0x04; record
//   stride 0x28; file_id at +0x20; state at +0x24). On a matching record
//   (state & ~4 != 0): state==3 → mark cancel-pending (state 4) and, if
//   *out != 0, *out = 0, return -1; else clear this record (state 0, and for
//   the chained state==2 case promote the next state==1 entry to 2), XfreeN the
//   record buffer (+0x08), and if *out != 0, *out = 0, return 1. On no match:
//   XfreeN(out) (frees + nulls *out), return 0. In EVERY path *out ends up 0
//   when it was non-zero. Map_Cancel IGNORES the return value (no use of r0
//   after the bl).
//
// ── Porting conventions (matching object_exec.h / map_free.h) ───────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control flow
//    + the exact sequence of operations and their arguments).
//  * CdCancelQueueFileByID is a STATIC function: a SEAM — a bindable function
//    pointer (the map_free.h pattern). The host binds it to the real
//    native_ports.h target; the byte-exact test binds a recording fixture. An
//    unbound seam is skipped (the original always calls; the bindings are the
//    port's wiring).
//  * The 9 process-globals are SEAMS: file-static inline slot pointers the host
//    binds to the real mirrors and the test binds to fixtures.
//
// ── UNBOUND in the host (not a live renderer) ───────────────────────────────
//  The stub dgf::Map_Cancel(int) in native_ports.h is replaced by a forwarder
//  to impl_Map_Cancel at integration; the seams are bound there (the real
//  CdCancelQueueFileByID in native_ports.h, and the session mirrors for the
//  globals). Until then the byte-exact test (tests/map_cancel_test.cpp) is the
//  only consumer; it supplies a recording fixture for every seam.

#pragma once

#include <cstdint>

namespace dgf {

namespace mapcancel_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// CdCancelQueueFileByID(uint file_id, void** out) @ 0x1acca8. Returns uint32
// (1 matched / 0 not / -1 loading-cancel); Map_Cancel discards it.
using CdCancelQueueFileByIDFn = uint32_t (*)(uint32_t file_id, void** out);
inline CdCancelQueueFileByIDFn s_cdCancelQueueFileByID = nullptr;  // 0x1acca8
inline void bindCdCancelQueueFileByID(CdCancelQueueFileByIDFn f) {
    s_cdCancelQueueFileByID = f;
}

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// The four data handles are host pointers (32-bit heap pointers in the original).
inline void**    p_readMapData      = nullptr;      // 0x6d8b08
inline void**    p_readAnimData     = nullptr;      // 0x6d8b0c
inline void**    p_readAnimDataNext = nullptr;      // 0x6d8b10
inline void**    p_readMapDataNext  = nullptr;      // 0x6d8b14
// The two pointer slots hold a host pointer to the active handle word.
inline void**    p_readAnimDataP    = nullptr;      // 0x6d8b18
inline void**    p_readMapDataP     = nullptr;      // 0x6d8b1c
inline uint32_t* p_mapDataID        = nullptr;      // 0x6d8b20
inline uint32_t* p_animDataID       = nullptr;      // 0x6d8b24
inline uint32_t* p_mapAnimModDatTag = nullptr;      // 0x6f0510

}  // namespace mapcancel_detail

// ── Map_Cancel (0x1edc2d) — the byte-exact port ─────────────────────────────
// Original: void Map_Cancel(int p). p selects the active (p==0) or next (p!=0)
// data-slot pair. Reads/writes only process-globals (never the session), so the
// impl takes just the original int p (the native_ports.h forwarder calls
// impl_Map_Cancel(p) as-is).
inline void impl_Map_Cancel(int p) {
    namespace mc = mapcancel_detail;

    // ── Step 1: select the slot pair ────────────────────────────────────────
    // 0x1edc30: cbz r0 → LABEL_then (p==0). The two str's (0x1edc40/42) write
    // ReadAnimDataP then ReadMapDataP. The original computes the selected
    // addresses in r1/r3; here the seam pointers ARE the selected addresses, so
    // the slot receives the host mirror address (a void** → void* cast).
    if (p == 0) {
        // 0x1edc6e: r1 = &ReadAnimData (0x6d8b0c); 0x1edc70: r3 = r1 - 4
        //            = &ReadMapData (0x6d8b08)
        if (mc::p_readAnimDataP) *mc::p_readAnimDataP = mc::p_readAnimData;
        if (mc::p_readMapDataP)  *mc::p_readMapDataP  = mc::p_readMapData;
    } else {
        // 0x1edc32: r1 = &ReadAnimData_Next (0x6d8b10); 0x1edc34: r3 = r1 + 4
        //            = &ReadMapData_Next (0x6d8b14)
        if (mc::p_readAnimDataP) *mc::p_readAnimDataP = mc::p_readAnimDataNext;
        if (mc::p_readMapDataP)  *mc::p_readMapDataP  = mc::p_readMapDataNext;
    }

    // ── Step 2: map-data cancel ─────────────────────────────────────────────
    // 0x1edc36: r2 = *ReadMapDataP (read via the selected pointer);
    // 0x1edc44: cbz r2 → skip_map. If non-zero: r1 = r3 (ReadMapDataP),
    // r0 = MapDataID, bl CdCancelQueueFileByID.
    {
        void* mapP = mc::p_readMapDataP ? *mc::p_readMapDataP : nullptr;  // = r3
        if (mapP) {
            void* mapHandle = *reinterpret_cast<void**>(mapP);  // = r2 (the handle)
            if (mapHandle != nullptr) {
                if (mc::s_cdCancelQueueFileByID && mc::p_mapDataID)
                    mc::s_cdCancelQueueFileByID(*mc::p_mapDataID,  // r0
                                                reinterpret_cast<void**>(mapP));  // r1
            }
        }
    }

    // ── Step 3: anim-data cancel + tag clear ────────────────────────────────
    // 0x1edc4e: r1 = ReadAnimDataP; 0x1edc50: r3 = *ReadAnimDataP;
    // 0x1edc52: cbz r3 → clear_ids (skips BOTH the anim cancel and the tag).
    // If non-zero: r0 = AnimDataID, bl CdCancelQueueFileByID;
    // 0x1edc5a: cbnz r5 → clear_ids (skip the tag when p != 0); else
    // _MapAnimModDatTag = r5 (== 0).
    {
        void* animP = mc::p_readAnimDataP ? *mc::p_readAnimDataP : nullptr;  // = r1
        if (animP) {
            void* animHandle = *reinterpret_cast<void**>(animP);  // = r3 (the handle)
            if (animHandle != nullptr) {
                if (mc::s_cdCancelQueueFileByID && mc::p_animDataID)
                    mc::s_cdCancelQueueFileByID(*mc::p_animDataID,  // r0
                                                reinterpret_cast<void**>(animP));  // r1
                // 0x1edc5a: the tag store is reached ONLY when p == 0. The
                // original stores r5 (== 0 at this point); the observable store
                // is _MapAnimModDatTag = 0.
                if (p == 0) {
                    if (mc::p_mapAnimModDatTag) *mc::p_mapAnimModDatTag = 0;
                }
            }
        }
    }

    // ── Step 4: clear both data IDs ─────────────────────────────────────────
    // 0x1edc66: r3 = 0; 0x1edc68: MapDataID = 0; 0x1edc6a: AnimDataID = 0.
    if (mc::p_mapDataID)  *mc::p_mapDataID  = 0;
    if (mc::p_animDataID) *mc::p_animDataID = 0;
}

}  // namespace dgf
