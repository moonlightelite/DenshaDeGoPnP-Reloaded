// src/graphics/map_free_2.h — the byte-exact port of Map_Free (0x1edc7d),
// the map/anim DATA free: it releases whichever ReadMapData / ReadAnimData slot
// pair is active (the CURRENT pair when p == 0, the NEXT pair when p != 0),
// and — only for p == 0 — tears down the rest of the map data: it nulls 10
// data fields, destroys the MapAar object through its vtable, destroys every
// MapTexList element through its vtable (last → first), and collapses the
// MapTexList. For p != 0 it frees only the two NEXT data slots and clears the
// two data IDs.
//
// This is a DIFFERENT function from MapFree (0x1ed761, ported in map_free.h),
// the map-teardown DRIVER that calls Map_Free(0). Map_Free (here) is the data
// free that driver calls.
//
// Source of truth: Ghidra program `dgf` — Map_Free @ 0x1edc7d (Thumb; the
// disassembly lists the entry at 0x1edc7c, 75 instructions, body to 0x1edd47).
// Raw disassembly (GROUND TRUTH) verified instruction-by-instruction:
//
//   001edc7c: push {r3,r4,r5,r6,r7,lr}
//   001edc7e: mov  r4, r0             r4 = p (the parameter)
//   001edc80: cmp  r0, #0x0
//   001edc82: bne  0x001edd1e         p != 0 → the NEXT-slot branch (ELSE)
//
//   ── THEN branch (p == 0): the full map/anim data teardown ─────────────────
//   001edc84: movw r6, #0x8b00   ┐
//   001edc88: movw r7, #0x570    │ r6 = 0x6d8b00 (struct base)
//   001edc8c: movt r6, #0x6d     │ r7 = 0x6f0570 (TextureDatHead)
//   001edc90: movw r5, #0x594    │ r5 = 0x6f0594 (RailModelDatTag)
//   001edc94: add.w r3, r6, #0x8 │ r3 = 0x6d8b08 = &ReadMapData
//   001edc98: add.w r2, r6, #0xc │ r2 = 0x6d8b0c = &ReadAnimData
//   001edc9c: mov  r0, r3        │ r0 = 0x6d8b08
//   001edc9e: str  r2, [r6,#0x18]  ReadAnimDataP (0x6d8b18) = &ReadAnimData
//   001edca0: str  r3, [r6,#0x1c]  ReadMapDataP  (0x6d8b1c) = &ReadMapData
//   001edca2: movt r7, #0x6f
//   001edca6: bl   0x001ad340       XfreeN(r0=&ReadMapData)     [DIRECT]
//   001edcaa: ldr  r0, [r6,#0x18]   r0 = ReadAnimDataP = &ReadAnimData
//   001edcac: movt r5, #0x6f
//   001edcb0: bl   0x001ad340       XfreeN(r0=ReadAnimDataP)    [via the slot]
//   001edcb4: ldr  r0, [r6,#0x2c]   r0 = MapAar (0x6d8b2c)
//   001edcb6: movw lr, #0x598  ┐   lr = 0x6f0598 (RailModelDatHead)
//   001edcba: movw r1, #0x56c  │   r1 = 0x6f056c (TextureDatTag)
//   001edcbe: movw r2, #0x510  │   r2 = 0x6f0510 (MapAnimModDatTag)
//   001edcc2: movw r3, #0x50c  │   r3 = 0x6f050c (MapAnimTexDatTag)
//   001edcc6: movt lr, #0x6f   │
//   001edcca: movt r1, #0x6f   │
//   001edcce: movt r2, #0x6f   │
//   001edcd2: movt r3, #0x6f   ┘
//   001edcd6: str  r4, [r6,#0x8]   ReadMapData      (0x6d8b08) = r4 (= p == 0)
//   001edcd8: str  r4, [r6,#0x20]  MapDataID        (0x6d8b20) = r4
//   001edcda: str  r4, [r6,#0x24]  AnimDataID       (0x6d8b24) = r4
//   001edcdc: str  r4, [r6,#0x28]  CurrentStage     (0x6d8b28) = r4
//   001edcde: str.w r4, [lr,#0x0]  RailModelDatHead (0x6f0598) = r4
//   001edce2: str  r4, [r7,#0x0]   TextureDatHead   (0x6f0570) = r4
//   001edce4: str  r4, [r5,#0x0]   RailModelDatTag  (0x6f0594) = r4
//   001edce6: str  r4, [r1,#0x0]   TextureDatTag    (0x6f056c) = r4
//   001edce8: str  r4, [r2,#0x0]   MapAnimModDatTag (0x6f0510) = r4
//   001edcea: str  r4, [r3,#0x0]   MapAnimTexDatTag (0x6f050c) = r4
//   001edcec: cbz  r0, 0x001edcf6  MapAar == 0 → skip the destroy+null
//   001edcee: ldr  r3, [r0,#0x0]   r3 = *MapAar (vtable)
//   001edcf0: ldr  r3, [r3,#0x8]   r3 = vtable[2]
//   001edcf2: blx  r3               MapAar->vtbl[2](MapAar)   [vtable destroy]
//   001edcf4: str  r4, [r6,#0x2c]  MapAar (0x6d8b2c) = 0
//   001edcf6: ldr  r3, [r6,#0x30]  r3 = MapTexList.start (0x6d8b30)
//   001edcf8: ldr  r5, [r6,#0x34]  r5 = MapTexList.end   (0x6d8b34)
//   001edcfa: subs r5, r5, r3       r5 = end - start
//   001edcfc: asrs r5, r5, #0x2     r5 = count = (end - start) / 4
//   001edcfe: subs r4, r5, #0x1     r4 = count - 1
//   001edd00: bmi  0x001edd1a       count - 1 < 0 (count == 0) → skip loop
//   001edd02: add.w r5, r5, #0x40000000  ┐
//   001edd06: subs r5, #0x1             │ 32-bit idiom: r5 = (count-1)*4
//   001edd08: lsls r5, r5, #0x2         ┘ (the LAST element's byte offset)
//   001edd0a: ldr  r0, [r3,r5]       r0 = elem = start[(count-1)]  [LAST]
//   001edd0c: subs r5, #0x4           offset -= 4
//   001edd0e: ldr  r3, [r0,#0x0]     r3 = *elem (vtable)
//   001edd10: ldr  r3, [r3,#0x8]     r3 = vtable[2]
//   001edd12: blx  r3                 elem->vtbl[2](elem)          [vtable destroy]
//   001edd14: subs r4, #0x1           counter--
//   001edd16: ldr  r3, [r6,#0x30]     r3 = start (reloaded)
//   001edd18: bpl  0x001edd0a         counter >= 0 → loop (next, one earlier)
//   001edd1a: str  r3, [r6,#0x34]    MapTexList.end = start  [collapse the list]
//   001edd1c: pop  {r3,r4,r5,r6,r7,pc}
//
//   ── ELSE branch (p != 0): release the NEXT data slots ─────────────────────
//   001edd1e: movw r4, #0x8b00   ┐
//   001edd22: movt r4, #0x6d     │ r4 = 0x6d8b00 (struct base)
//   001edd26: add.w r3, r4, #0x14│ r3 = 0x6d8b14 = &ReadMapData_Next
//   001edd2a: add.w r2, r4, #0x10│ r2 = 0x6d8b10 = &ReadAnimData_Next
//   001edd2e: mov  r0, r3        │ r0 = 0x6d8b14
//   001edd30: str  r3, [r4,#0x1c] ReadMapDataP  (0x6d8b1c) = &ReadMapData_Next
//   001edd32: str  r2, [r4,#0x18] ReadAnimDataP (0x6d8b18) = &ReadAnimData_Next
//   001edd34: bl   0x001ad340     XfreeN(r0=&ReadMapData_Next)     [DIRECT]
//   001edd38: ldr  r0, [r4,#0x18] r0 = ReadAnimDataP = &ReadAnimData_Next
//   001edd3a: bl   0x001ad340     XfreeN(r0=ReadAnimDataP)         [via the slot]
//   001edd3e: movs r3, #0x0
//   001edd40: str  r3, [r4,#0x20]  MapDataID  (0x6d8b20) = 0
//   001edd42: str  r3, [r4,#0x24]  AnimDataID (0x6d8b24) = 0
//   001edd44: pop  {r3,r4,r5,r6,r7,pc}
//
// Decompiler output — the 10-field nulling stores appear in the original's
// assembly order (they are independent, so the decompiler preserves them), but
// the decompiler SCRAMBLES the field NAMES against those addresses (it calls
// 0x6f0598 "_MapAnimTexDatTag" etc.). The GROUND-TRUTH name→address mapping,
// taken from the repo's zero-init block (map_init.h) and native_globals.h, is
// the one used here. Faithful reconstruction (names corrected):
//
//   void Map_Free(int p)
//   {
//     if (p == 0) {
//       ReadAnimDataP = &ReadAnimData;   // 0x6d8b18 = 0x6d8b0c
//       ReadMapDataP  = &ReadMapData;    // 0x6d8b1c = 0x6d8b08
//       XfreeN(&ReadMapData);            // 0x6d8b08 (direct)
//       XfreeN(ReadAnimDataP);           // 0x6d8b0c (via the slot)
//       ReadMapData      = 0;  // 0x6d8b08   ┐
//       MapDataID        = 0;  // 0x6d8b20   │
//       AnimDataID       = 0;  // 0x6d8b24   │ the 10-field nulling, in
//       CurrentStage     = 0;  // 0x6d8b28   │ assembly store order
//       RailModelDatHead = 0;  // 0x6f0598   │
//       TextureDatHead   = 0;  // 0x6f0570   │
//       RailModelDatTag  = 0;  // 0x6f0594   │
//       TextureDatTag    = 0;  // 0x6f056c   │
//       MapAnimModDatTag = 0;  // 0x6f0510   │
//       MapAnimTexDatTag = 0;  // 0x6f050c   ┘
//       if (MapAar) {                       // 0x6d8b2c
//         MapAar->vtbl[2](MapAar);          // vtable destroy
//         MapAar = 0;
//       }
//       for (i = MapTexList.count - 1; i >= 0; i--)
//         MapTexList[i]->vtbl[2](MapTexList[i]);  // LAST → FIRST
//       MapTexList.end = MapTexList.start;         // collapse
//     } else {
//       ReadMapDataP  = &ReadMapData_Next;  // 0x6d8b1c = 0x6d8b14
//       ReadAnimDataP = &ReadAnimData_Next; // 0x6d8b18 = 0x6d8b10
//       XfreeN(&ReadMapData_Next);          // 0x6d8b14 (direct)
//       XfreeN(ReadAnimDataP);              // 0x6d8b10 (via the slot)
//       MapDataID  = 0;   // 0x6d8b20
//       AnimDataID = 0;   // 0x6d8b24
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   struct @ 0x6d8b00 (r6/r4 base):
//     +0x08  0x6d8b08  ReadMapData         ptr  — CURRENT map data handle
//     +0x0c  0x6d8b0c  ReadAnimData        ptr  — CURRENT anim data handle
//     +0x10  0x6d8b10  ReadAnimData_Next   ptr  — NEXT anim data handle
//     +0x14  0x6d8b14  ReadMapData_Next    ptr  — NEXT map data handle
//     +0x18  0x6d8b18  ReadAnimDataP       ptr  — → ReadAnimData or _Next
//     +0x1c  0x6d8b1c  ReadMapDataP        ptr  — → ReadMapData or _Next
//     +0x20  0x6d8b20  MapDataID           u32  — current map data file ID
//     +0x24  0x6d8b24  AnimDataID          u32  — current anim data file ID
//     +0x28  0x6d8b28  CurrentStage        i32  — the current stage index
//     +0x2c  0x6d8b2c  MapAar              ptr  — map AAR object (vtable[2] dtor)
//     +0x30  0x6d8b30  MapTexList.start    ptr  — first MapTexList element
//     +0x34  0x6d8b34  MapTexList.end      ptr  — one past the last element
//   0x6f050c  MapAnimTexDatTag     i32  — anim texture-dat tag  (null @p==0)
//   0x6f0510  MapAnimModDatTag     i32  — anim mod-dat tag      (null @p==0)
//   0x6f056c  TextureDatTag        i32  — texture-dat tag       (null @p==0)
//   0x6f0570  TextureDatHead       i32  — texture-dat head      (null @p==0)
//   0x6f0594  RailModelDatTag      i32  — rail model-dat tag    (null @p==0)
//   0x6f0598  RailModelDatHead     i32  — rail model-dat head   (null @p==0)
//
// The data handles (ReadMapData / ReadAnimData / *_Next) and the MapAar /
// MapTexList element pointers are 32-bit heap pointers in the original; in the
// 64-bit host they are host pointers (void*). The ReadMapDataP / ReadAnimDataP
// slots hold 32-bit ADDRESSES (0x6d8b08/0c or 0x6d8b10/14) in the original; in
// the host they hold host pointers to the mirror handle words. The six
// 0x6f0xxx data fields and CurrentStage are 32-bit words; the port stores 0 to
// them (the original stores r4 == p == 0 in the p==0 branch, and 0 explicitly in
// the p!=0 branch).
//
// ── Callee side-effects (verified against the 0x1ad340 disassembly) ──────────
//   XfreeN @ 0x1ad340: void XfreeN(void** p) { void* q = *p;
//                       if (q) { free(q); *p = 0; } }   // nulls *p only when
//                       it was non-zero; the end state is 0 either way
//   MapAar / MapTexList element destroy @ (obj): the object's first word is a
//   vtable; the original does  ldr r3,[r0]; ldr r3,[r3,#8]; blx r3  — i.e.
//   obj->vtbl[2](obj) (a C++ virtual call, obj as 'this'). The port's single
//   vtableDestroy seam performs exactly that (obj->vtbl[2](obj)); the host
//   binds it to the real object dtor, the test to a recording fixture.
//
// ── Porting conventions (matching map_free.h / map_cancel.h / map_init.h) ────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control flow
//    + the exact sequence of operations and their arguments).
//  * The two sub-calls (XfreeN, the vtable destroy) are STATIC/virtual
//    functions: SEAMS — bindable function pointers (the map_free.h pattern).
//    An unbound seam is skipped (the original always calls; the bindings are
//    the port's wiring).
//  * The process-globals are SEAMS: file-static inline slot pointers the host
//    binds to the real mirrors and the test binds to fixtures. The MapTexList
//    record is re-implemented 64-bit (two host pointers) with static_asserts;
//    the port accesses its MEMBERS (->start / ->end), never raw 32-bit offsets.
//
// ── UNBOUND in the host (not wired yet) ──────────────────────────────────────
// The stub dgf::Map_Free(int) in native_ports.h:6537 is replaced by a forwarder
// to impl_Map_Free(p) at integration; the seams are bound there (the real
// native_ports.h XfreeN, the object vtable destroy, and the session mirrors for
// the globals). Until then the byte-exact test (tests/map_free_2_test.cpp) is
// the only consumer; it supplies recording fixtures for every seam.

#pragma once

#include <cstddef>
#include <cstdint>
#include "ptr_width.h"

namespace dgf {

namespace mapfree2_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// XfreeN(void** p) @ 0x1ad340 — frees and nulls *p when non-zero.
using XfreeNFn = void (*)(void**);
inline XfreeNFn s_xfreeN = nullptr;                  // 0x1ad340
inline void bindXfreeN(XfreeNFn f) { s_xfreeN = f; }

// The vtable destroy @ (obj): obj->vtbl[2](obj). The original's raw sequence
// is  ldr r3,[r0]; ldr r3,[r3,#8]; blx r3. The seam performs exactly that
// (read the object's vtable — its first word — and call slot 2 with the
// object as the first argument / 'this'). Used for BOTH MapAar and every
// MapTexList element (both are vtable objects whose dtor is vtbl[2]).
inline void vtableDestroy2(void* obj) {
    // vtbl[0] is at *(void**)obj; slot 2 is the third word.
    using Slot2 = void (*)(void*);
    void* vtbl = *static_cast<void**>(obj);
    Slot2 fn = reinterpret_cast<Slot2>(static_cast<void**>(vtbl)[2]);
    fn(obj);
}
using VtableDestroyFn = void (*)(void*);
inline VtableDestroyFn s_vtableDestroy = vtableDestroy2;  // the real dtor idiom
inline void bindVtableDestroy(VtableDestroyFn f) { s_vtableDestroy = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// The four data handles are host pointers (32-bit heap pointers in the original).
inline void**    p_readMapData      = nullptr;       // 0x6d8b08
inline void**    p_readAnimData     = nullptr;       // 0x6d8b0c
inline void**    p_readAnimDataNext = nullptr;       // 0x6d8b10
inline void**    p_readMapDataNext  = nullptr;       // 0x6d8b14
// The two pointer slots hold a host pointer to the active handle word.
inline void**    p_readAnimDataP    = nullptr;       // 0x6d8b18
inline void**    p_readMapDataP     = nullptr;       // 0x6d8b1c
inline uint32_t* p_mapDataID        = nullptr;       // 0x6d8b20
inline uint32_t* p_animDataID       = nullptr;       // 0x6d8b24
inline int32_t*  p_currentStage     = nullptr;       // 0x6d8b28
inline void**    p_mapAar           = nullptr;       // 0x6d8b2c
// The six 0x6f0xxx data fields (all 32-bit words in the original; null @p==0).
inline int32_t*  p_mapAnimTexDatTag = nullptr;       // 0x6f050c
inline int32_t*  p_mapAnimModDatTag = nullptr;       // 0x6f0510
inline int32_t*  p_textureDatTag    = nullptr;       // 0x6f056c
inline int32_t*  p_textureDatHead   = nullptr;       // 0x6f0570
inline int32_t*  p_railModelDatTag  = nullptr;       // 0x6f0594
inline int32_t*  p_railModelDatHead = nullptr;       // 0x6f0598

// ── The MapTexList record (32-bit offsets in comments; 64-bit re-impl) ──────
// @ 0x6d8b30 (start) / 0x6d8b34 (end): a pointer pair over an array of vtable
// objects (each element's first word is a vtable). In the original (32-bit)
// the elements are 4-byte pointers and count = (end-start)/4 on raw byte
// pointers; on the host the elements are 8-byte void*, so the typed pointer
// difference (end - start) already yields the element count. ->start / ->end.
struct MapTexList {
    void* start;   // @0x6d8b30 (32-bit: +0x30 from the 0x6d8b00 base)
    void* end;     // @0x6d8b34 (32-bit: +0x34)
};
static_assert(offsetof(MapTexList, start) == 0x0,
              "MapTexList.start offset drift");
static_assert(offsetof(MapTexList, end) == kPtr,
              "MapTexList.end @ kPtr offset drift");
static_assert(sizeof(MapTexList) == 2 * kPtr,
              "MapTexList is exactly two host pointers (2*kPtr)");

inline MapTexList* p_mapTexList = nullptr;            // 0x6d8b30

}  // namespace mapfree2_detail

// ── Map_Free (0x1edc7d) — the byte-exact port ───────────────────────────────
// Original: void Map_Free(int p). p selects the active (p==0) or next (p!=0)
// data-slot pair. Reads/writes only process-globals (never the session), so the
// impl takes just the original int p (the native_ports.h forwarder calls
// impl_Map_Free(p) as-is).
inline void impl_Map_Free(int p) {
    namespace mf = mapfree2_detail;

    if (p == 0) {
        // ── Step 1: select the CURRENT slot pair ────────────────────────────
        // 0x1edc9e: ReadAnimDataP = &ReadAnimData (0x6d8b0c); 0x1edca0:
        // ReadMapDataP = &ReadMapData (0x6d8b08). NOTE the order: Anim first.
        // The seam pointers ARE the selected host-mirror addresses.
        if (mf::p_readAnimDataP) *mf::p_readAnimDataP = mf::p_readAnimData;
        if (mf::p_readMapDataP)  *mf::p_readMapDataP  = mf::p_readMapData;

        // ── Step 2: free the CURRENT data handles ───────────────────────────
        // 0x1edca6: XfreeN(&ReadMapData) [direct, r0 = r3 = &ReadMapData];
        // 0x1edcaa/cb0: r0 = ReadAnimDataP (reloaded), XfreeN(ReadAnimDataP).
        if (mf::s_xfreeN) mf::s_xfreeN(mf::p_readMapData);
        if (mf::s_xfreeN && mf::p_readAnimDataP)
            mf::s_xfreeN(reinterpret_cast<void**>(*mf::p_readAnimDataP));

        // ── Step 3: the 10-field nulling (assembly store order) ─────────────
        // The original stores r4 (= p == 0, so 0) to each; the observable store
        // is 0. 0x1edcd6/8: ReadMapData, MapDataID, AnimDataID, CurrentStage.
        if (mf::p_readMapData)  *mf::p_readMapData  = nullptr;  // 0x6d8b08
        if (mf::p_mapDataID)    *mf::p_mapDataID    = 0;        // 0x6d8b20
        if (mf::p_animDataID)   *mf::p_animDataID   = 0;        // 0x6d8b24
        if (mf::p_currentStage) *mf::p_currentStage = 0;        // 0x6d8b28
        // 0x1edcde/ce: the six 0x6f0xxx data fields.
        if (mf::p_railModelDatHead) *mf::p_railModelDatHead = 0;  // 0x6f0598
        if (mf::p_textureDatHead)   *mf::p_textureDatHead   = 0;  // 0x6f0570
        if (mf::p_railModelDatTag)  *mf::p_railModelDatTag  = 0;  // 0x6f0594
        if (mf::p_textureDatTag)    *mf::p_textureDatTag    = 0;  // 0x6f056c
        if (mf::p_mapAnimModDatTag) *mf::p_mapAnimModDatTag = 0;  // 0x6f0510
        if (mf::p_mapAnimTexDatTag) *mf::p_mapAnimTexDatTag = 0;  // 0x6f050c

        // ── Step 4: destroy MapAar (vtable[2]) and null it ──────────────────
        // 0x1edcb4: r0 = MapAar; 0x1edcec: cbz → skip; else vtbl[2](MapAar),
        // 0x1edcf4: MapAar = 0.
        if (mf::p_mapAar) {
            void* mapAar = *mf::p_mapAar;
            if (mapAar != nullptr) {
                if (mf::s_vtableDestroy) mf::s_vtableDestroy(mapAar);
                *mf::p_mapAar = nullptr;
            }
        }

        // ── Step 5: destroy every MapTexList element, LAST → FIRST ──────────
        // 0x1edcf6/fa..1c: count = element count; the loop visits
        // start[count-1] ... start[0], calling each element's vtbl[2]; then
        // end = start collapses the list.
        if (mf::p_mapTexList) {
            void** start = static_cast<void**>(mf::p_mapTexList->start);
            void** end   = static_cast<void**>(mf::p_mapTexList->end);
            // The original (32-bit) does count = (end-start)/4 on raw byte
            // pointers. On the host the elements are 8-byte void*, so the typed
            // pointer difference (end - start) already yields the element count.
            const ptrdiff_t count = end - start;
            if (count > 0) {
                for (ptrdiff_t i = count - 1; i >= 0; --i) {
                    if (mf::s_vtableDestroy)
                        mf::s_vtableDestroy(start[i]);
                }
            }
            mf::p_mapTexList->end = mf::p_mapTexList->start;  // 0x1edd1a
        }
    } else {
        // ── ELSE branch: release the NEXT data slots ────────────────────────
        // 0x1edd30: ReadMapDataP = &ReadMapData_Next (0x6d8b14); 0x1edd32:
        // ReadAnimDataP = &ReadAnimData_Next (0x6d8b10). NOTE the order: Map
        // first (opposite of the p==0 branch).
        if (mf::p_readMapDataP)  *mf::p_readMapDataP  = mf::p_readMapDataNext;
        if (mf::p_readAnimDataP) *mf::p_readAnimDataP = mf::p_readAnimDataNext;

        // 0x1edd34: XfreeN(&ReadMapData_Next) [direct]; 0x1edd38/3a:
        // r0 = ReadAnimDataP (reloaded), XfreeN(ReadAnimDataP).
        if (mf::s_xfreeN) mf::s_xfreeN(mf::p_readMapDataNext);
        if (mf::s_xfreeN && mf::p_readAnimDataP)
            mf::s_xfreeN(reinterpret_cast<void**>(*mf::p_readAnimDataP));

        // 0x1edd40/42: MapDataID = 0; AnimDataID = 0.
        if (mf::p_mapDataID)  *mf::p_mapDataID  = 0;
        if (mf::p_animDataID) *mf::p_animDataID = 0;
    }
}

}  // namespace dgf
